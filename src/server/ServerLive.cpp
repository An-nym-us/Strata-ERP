// Open screens that follow what others save (README, "Live screens"). A screen asks its questions with {"live": true} and gets,
// with each answer, a sealed note of what the answer was made from (FBasis). Every second or so it sends the notes of what it shows to
// POST /api/live. A question whose records were changed since is asked again, as the person, by the code that answers it
// always; the screen is told only when the answer came out different, so nobody learns of a change to what they may not see.
// Nothing waits on the server, and nothing is remembered of a screen but which record it has open.
#include "Strata/Sdk.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "basics/Asker.h"
#include "basics/Crypto.h"
#include "basics/KeptToTheEnd.h"
#include "basics/OutsideJson.h"
#include "basics/Secrets.h"
#include "basics/Values.h"
#include "basics/WorkMeasure.h"
#include "live/ChangeLog.h"
#include "live/Presence.h"
#include "login/Auth.h"
#include "models/ModelClass.h"
#include "models/Registry.h"
#include "records/Connections.h"
#include "records/Database.h"
#include "server/HttpEdge.h"
#include "server/LongAnswer.h"
#include "server/ServerActions.h"
#include "server/ServerInput.h"
#include "server/ServerLive.h"
#include "server/ServerOutput.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"
#include "settings/Settings.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Server
{

	namespace
	{

		constexpr const char* Purpose = "live, 2"; // what the notes are sealed for, and which kind of note it is
		constexpr size_t MostRecords = 500;        // of one model an answer remembers by number; made from more, any change counts
		constexpr size_t MostQuestions = 60;       // of one screen
		constexpr int64_t TotalsEvery = 10'000;    // milliseconds between two countings of the same total

		struct FQuestion
		{
			std::string Model, Action;
			FJson In; // the request's body
			[[nodiscard]] bool IsCall() const noexcept
			{
				return Action.starts_with("call/");
			}
			// Whether it counts or adds up, rather than show records.
			[[nodiscard]] bool IsTotal() const noexcept
			{
				return Action == "count" || Action == "read_group" || Action == "linked_counts";
			}
			// What tells it from every other question, in whatever order its body names things.
			[[nodiscard]] std::string Mark() const
			{
				return Core::Crypto::Sha256Hex(nlohmann::json::array({Model, Action, nlohmann::json(In)}).dump());
			}
		};

		// What an answer was made from.
		struct FBasis
		{
			st_id Person = 0;
			std::string Place{};  // in the log of changes, before anything was read
			std::string Rights{}; // which state of everybody's rights it was asked under (RightsNow)
			std::string Hash{};   // of the answer
			int64_t When = 0;     // milliseconds of the calendar's clock: a note outlives its server, and any server reads it
			// The records it read, by model, linked ones and those behind worked out values too. Nothing: too many to name.
			std::map<std::string, std::optional<std::vector<st_id>>> Records{};
			// Of which question it is the note (FQuestion::Mark). Handed in with another one, whose answer is always different, it
			// would tell of every change to the model, also of records the person may not see (494).
			std::string Question{};

			[[nodiscard]] std::string Seal(const std::string& Key) const
			{
				FJson Models = FJson::object();
				for (const auto& [Model, Ids] : Records)
				{
					Models[std::string_view(Model)] = Ids ? FJson(*Ids) : FJson();
				}
				return SealWith(Key, Purpose, FJson::array({Person, Place, Rights, Hash, When, std::move(Models), Question}).dump());
			}
			// Throws when it is none of this database's, another person's or another question's.
			static FBasis Open(const std::string& Key, const std::string& Sealed, st_id Person, const FQuestion& Asked)
			{
				const FJson Kept = Core::ReadOutsideJson(OpenWith(Key, Purpose, Sealed), true); // not a body: sealed by a server of this database; OpenWith throws for whatever none of them sealed
				FBasis Out{.Person = Kept.at(0).get<st_id>(), .Place = Kept.at(1).get<std::string>(), .Rights = Kept.at(2).get<std::string>(), .Hash = Kept.at(3).get<std::string>(), .When = Kept.at(4).get<int64_t>(), .Records = {}};
				if (Out.Person != Person)
				{
					throw FError("this is a note of somebody else's screen");
				}
				Out.Question = Kept.at(6).get<std::string>();
				if (Out.Question != Asked.Mark())
				{
					throw FError("this is the note of another question");
				}
				for (const auto& [Model, Ids] : Kept.at(5).items())
				{
					Out.Records.emplace(Model, Ids.is_null() ? std::nullopt : std::optional(Ids.get<std::vector<st_id>>()));
				}
				return Out;
			}
		};

		int64_t MillisecondsNow() noexcept
		{
			return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
		}

		// Whether a total made then is to be counted again now. One from a moment still to come, of a clock put back or of
		// another server's, is: else it would stand until that moment is reached.
		bool IsTotalDue(int64_t Made) noexcept
		{
			const int64_t Now = MillisecondsNow();
			return Made > Now || Now - Made >= TotalsEvery; // untested (> as >=; >= as >): a millisecond either way
		}

		bool IsSwitchedOn(Core::FEnv* Env)
		{
			return Core::ReadSetting(Env, MakePermanentName("live_screens")).IntValue != 0;
		}

		// What the request's environment loaded to give its answer.
		std::map<std::string, std::optional<std::vector<st_id>>> RecordsRead(const FRequest& ClientRequest, const std::string& Asked)
		{
			std::map<std::string, std::optional<std::vector<st_id>>> Out;
			Out[Asked] = std::vector<st_id>(); // new ones of it can matter, whether it found any or not
			for (const auto& Cache : ClientRequest.Env()->Caches)
			{
				if (Cache)
				{
					Out[Cache->ModelClass->NameText] = Cache->Ids.size() > MostRecords ? std::nullopt : std::optional(Cache->Ids);
				}
			}
			for (const std::string& Model : ClientRequest.ModelsOfManyRead())
			{
				Out[Model] = std::nullopt;
			}
			return Out;
		}

		const std::string& KeyOfNotes(Core::FEnv* Env)
		{
			// access: a secret of the database for host code alone, which no model reaches
			Core::FEnv& Asking = RequirePointed(Env);
			return Asking.OwningDatabase->KeyOfLiveNotes(Asking.Store());
		}

		// Tells one state of everybody's rights from another: what was changed through this server, and what the database had noted
		// of changes through any other when the request began (603).
		std::string RightsNow(Core::FEnv* InEnv)
		{
			Core::FEnv& Env = RequirePointed(InEnv);
			return std::to_string(Env.OwningDatabase->Access.Generation()) + " " + Env.Transaction.NotedChanges();
		}

		struct FAnswer
		{
			FJson Out{};
			FBasis Basis{};
			std::string Key{}; // what the note of it is sealed with
			bool bLive = true; // false: the settings have live screens off, or it was no question: it changed something
		};

		// What decides who may see what: a database that is only read from may have answered by what it was before. All of it, as a
		// change that is kept already may be told of only later.
		void AddRights(const FRequest& ClientRequest, FBasis& Basis)
		{
			for (const auto& Model : ClientRequest.Env()->ModelRegistry->AllModels())
			{
				if (Model->bAccessTable || Model->NameText == "ir.setting")
				{
					Basis.Records[Model->NameText] = std::nullopt;
				}
			}
		}

		// Answers a question as any request, in a transaction of its own, and notes what from. `bAgain`: nobody asked just now, so
		// a method that changes something is taken back, and the main database is asked, which has whatever was the reason to ask.
		// review: an answer from a database that is only read from may lack what was saved a moment ago: its basis is from before
		// that, so that the screen asks once more, and has it
		FAnswer Ask(const Core::Auth::FWho& Who, const FQuestion& Question, bool bAgain = true)
		{
			Live::Changes().Listen(); // from the first question on: before that, nothing is kept
			FAnswer Answer;
			Answer.Basis.Person = Who.Uid;
			Answer.Basis.Question = Question.Mark();
			const std::string Place = Live::Changes().Place();
			const std::string PlaceBefore = Live::Changes().PlaceBefore();
			// What is asked again is the main database's: word of a change comes from there, and an answer without that change would stay on the screen.
			WorkInRequest(Who, !bAgain && OnlyReads(Question.Action), [&](FRequest& ClientRequest)
			{
				Answer.Basis.Place = ClientRequest.IsAtReader() ? PlaceBefore : Place;
				Answer.Key = KeyOfNotes(ClientRequest.Env());
				Answer.Basis.Rights = RightsNow(ClientRequest.Env());
				ClientRequest.Env()->bOnlyLooks = bAgain;
				FModelClass* Model = FindModel(ClientRequest, Question.Model);
				const uint64_t Before = ClientRequest.Env()->ChangeCount();
				{
					const Core::FAskedFor Asked(AskerOfReading(Question.Action));
					Answer.Out = RunActionInContext(ClientRequest, Model, Question.Action, Question.In);
				}
				const bool bChanged = ClientRequest.Env()->ChangeCount() != Before;
				if (bChanged && bAgain)
				{
					RefuseRequest(400, "'" + NameForMessage(Question.Action) + "' changes something: it is not a question");
				}
				FLongAnswer* const Long = FLongAnswer::Current();
				Answer.Basis.Hash = (Long != nullptr) ? Long->HashOf(Answer.Out.dump()) : Core::Crypto::Sha256Hex(Answer.Out.dump());
				Answer.Basis.When = MillisecondsNow();
				Answer.Basis.Records = RecordsRead(ClientRequest, Question.Model);
				if (ClientRequest.IsAtReader())
				{
					AddRights(ClientRequest, Answer.Basis);
				}
				Answer.bLive = !bChanged && IsSwitchedOn(ClientRequest.Env());
				ClientRequest.KeepChanges();
			});
			return Answer;
		}

		// Whether the search finds one of these records now.
		bool FindsOneOf(const Core::Auth::FWho& Who, const FQuestion& Question, const std::vector<st_id>& Ids)
		{
			FQuestion Narrower{.Model = Question.Model, .Action = "search", .In = FJson::object()};
			for (const char* Key : {"domain", "active_test", "context"})
			{
				if (Question.In.contains(Key))
				{
					Narrower.In[Key] = Question.In[Key];
				}
			}
			Narrower.In["domain"].push_back(FJson::array({"id", "in", Ids})); // no domain becomes a list of this one condition
			Narrower.In["limit"] = 1;                                         // untested: one is enough to know, and more finds the same
			return !Ask(Who, Narrower).Out["ids"].empty();
		}

		// Whether something saved since may have made the answer another one.
		bool MayDiffer(const Core::Auth::FWho& Who, const FQuestion& Question, const FBasis& Basis)
		{
			for (const auto& [Model, Read] : Basis.Records)
			{
				const std::optional<std::vector<int64_t>> Changed = Live::Changes().Since(Basis.Place, Model);
				if (Changed && Changed->empty())
				{
					continue;
				}
				if (!Changed || !Read)
				{
					return true;
				}
				const std::set<st_id> Held(Read->begin(), Read->end());
				if (std::any_of(Changed->begin(), Changed->end(), [&](st_id Id)
				{ return Held.contains(Id); }))
				{
					return true;
				}
				// untested (without "Changed->size() > MostRecords"; > as >=): past so many, asking again is quicker than looking for them, and tells the same
				if (Model == Question.Model && Question.Action != "read" && (Question.IsTotal() || Question.IsCall() || Changed->size() > MostRecords || FindsOneOf(Who, Question, *Changed)))
				{
					return true;
				}
			}
			return false;
		}

		FQuestion QuestionFrom(const FJson& In)
		{
			RefuseUnknownKeys(In, {"model", "action", "body", "basis"}, "a question");
			FQuestion Out{.Model = In.at("model").get<std::string>(), .Action = In.at("action").get<std::string>(), .In = In.value("body", FJson::object())};
			if (!CanBeLive(Out.Action) || !Out.In.is_object())
			{
				RefuseRequest(400, "only questions can be asked again, not '" + NameForMessage(Out.Action) + "'");
			}
			return Out;
		}

		// An answer is only ever given to the person whose note it is, by the rights they have now, and a question is never a way
		// to change something.
		// What became of one question: {"basis"}, with "answer" when it has another one now; {"gone": true} when it has none any more.
		// "mine": the person themselves changed something it was made from. Nothing is said of what others did: it may be hidden.
		FJson LookAgain(const Core::Auth::FWho& Who, const std::string& Key, const FJson& In, const std::string& Rights, std::set<std::string>& Different)
		{
			const FQuestion Question = QuestionFrom(In);
			FJson Out = FJson::object();
			const size_t AnsweredBefore = Core::FWorkMeasure::Answer(); // of the questions before this one
			const FReply Got = AnswerOrProblem("POST /api/live", [&]
			{
				Core::FWorkMeasure::AnswerIs(AnsweredBefore); // a try before this one, which a clash ended, is held no more
				FBasis Basis = FBasis::Open(Key, In.at("basis").get<std::string>(), Who.Uid, Question);
				const std::string Place = Live::Changes().Place();
				const bool bRights = Basis.Rights != Rights;
				if (!bRights && !MayDiffer(Who, Question, Basis))
				{
					Basis.Place = Place; // untested: what was saved before is not looked at again, where it would only be found to change nothing again
				}
				else if (bRights || !Question.IsTotal() || Different.contains(Question.Model) || IsTotalDue(Basis.When))
				{
					FAnswer Fresh = Ask(Who, Question);
					if (Fresh.Basis.Hash != Basis.Hash)
					{
						Out["answer"] = PutBy(std::move(Fresh.Out));
						Out["mine"] = std::ranges::any_of(Basis.Records, [&](const auto& Read)
						{ return Live::Changes().HasFrom(Who.Uid, Basis.Place, Read.first); });
						Different.insert(Question.Model);
					}
					Basis = std::move(Fresh.Basis);
				}
				Out["basis"] = Basis.Seal(Key);
				Core::FWorkMeasure::AnswerIs(AnsweredBefore); // what was asked is counted once, and only what goes out of it
				CountAnswer(Out);
				return FReply();
			});
			if (Got.Status == 503 || Got.Body == DatabaseLost().Body)
			{ // the server is busy, or the connection to the database broke under a question that only reads, which says nothing of
				// the question: the screen keeps it and looks again later
				throw FProblem(503, Core::NoTurnCame, "busy");
			}
			return Got.Status == 200 ? Out : FJson{{"gone", true}};
		}

		// Who has which record open, by number and time.
		Live::FPresence& Presence()
		{
			static Core::TKeptToTheEnd<Live::FPresence> const There;
			return *There; // numbers and times
		}

		// What tells one state of the views from another, whichever server is asked: a screen somebody changed on the screen
		// itself has a new line in its history, and any other change writes, adds or takes away a view. It says nothing of what
		// changed, or how much there is: it is sealed with a secret of the database, so nobody finds that by trying.
		std::string VersionOfViews(Core::FEnv* Env)
		{
			const Strata::FEnv System = Strata::FEnv(RequirePointed(Env).Raw()).Sudo(); // access: none; only a mark that one thing or another is new gets out
			const FRecordset Change = Base::Search(System["ir.ui.view.change"], FDomain().OrderBy("id desc").Limit(1));
			const FRecordset Last = Base::Search(System["ir.ui.view"], FDomain().WithArchived().OrderBy("write_date desc, id desc").Limit(1));
			const int64_t Views = Base::SearchCount(System["ir.ui.view"], FDomain().WithArchived());
			const auto IdOf = [](const FRecordset& One)
			{ return One.IsEmpty() ? std::string() : std::to_string(One.Id()); };
			const std::string Key = Core::Crypto::SealBytes(KeyOfNotes(Env), "the mark of the screens");
			return Core::Crypto::Sealed(Key, IdOf(Change) + "," + std::to_string(Views) + "," + IdOf(Last) + "," + std::to_string(Last.Get("write_date").AsInt())).substr(0, 16);
		}

		// The same of the classes: whether the models or their fields were changed, by an app that came or went or by what one
		// declares in records, and nothing of what. Asks the database nothing.
		std::string VersionOfClasses(Core::FEnv* Env)
		{
			const std::string Key = Core::Crypto::SealBytes(KeyOfNotes(Env), "the mark of the classes");
			return Core::Crypto::Sealed(Key, std::to_string(RequirePointed(Env).ModelRegistry->NumberInDatabase())).substr(0, 16);
		}

		Live::FPace& Pace()
		{
			static Core::TKeptToTheEnd<Live::FPace> const Kept;
			return *Kept;
		}

		// The others who have the record open, as far as the person may see both: [{"id", "name"}]. `Rights`: RightsNow.
		FJson OthersAt(FRequest& ClientRequest, const FJson& Open, const std::string& Rights)
		{
			RefuseUnknownKeys(Open, {"model", "id"}, "open");
			FJson Out = FJson::array();
			const Live::FOpened Record{Open.at("model").get<std::string>(), Open.at("id").get<int64_t>()};
			const Live::FMoment Now = std::chrono::steady_clock::now();
			const st_id Person = ClientRequest.Env()->Who.Uid;
			// Just opened, or a while ago, or somebody's rights changed since: only whoever may read the record is there, and is told of others.
			if (!Presence().Renew(Record, Person, Rights, Now)) // untested (always so): asking every time whether they may read it only takes longer
			{
				FModelClass* Model = FindModel(ClientRequest, Record.first);
				if (Base::Search(ClientRequest.All(Model), FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = Record.second}}.WithArchived()).IsEmpty())
				{
					return Out;
				}
				Presence().Add(Record, Person, Rights, Now);
			}
			const std::vector<st_id> Others = Presence().Others(Record, Person, Now);
			if (!Others.empty()) // untested (always so): nobody is found among none, without asking the database
			{
				FModelClass* People = FindModel(ClientRequest, "res.users");
				for (const FRecordset&& One : Base::Search(ClientRequest.All(People), FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Others)}}.OrderBy("id")))
				{
					Out.push_back(FJson{{"id", One.Id()}, {"name", ClientRequest.DisplayName(People, One.Id())}});
				}
			}
			return Out;
		}

	} // namespace

	bool CanBeLive(const std::string& Action) noexcept
	{
		return Action == "search" || Action == "search_read" || Action == "read" || Action == "count" || Action == "read_group" || Action == "linked_counts" || (Action.starts_with("call/") && Action.size() > 5);
	}

	std::function<bool()> AskerOfReading(const std::string& Action)
	{
		const bool bReads = Action == "name_search" || (CanBeLive(Action) && !Action.starts_with("call/"));
		return bReads ? AskerOfThisThread() : nullptr;
	}

	std::string MarkOfScreens(Core::FEnv* Env)
	{
		if (!IsSwitchedOn(Env))
		{
			return {};
		}
		Live::Changes().Listen();
		const std::string Place = Live::Changes().Place(); // before the views are read: what is saved meanwhile is seen next time
		return VersionOfViews(Env) + "." + VersionOfClasses(Env) + "@" + Place;
	}

	namespace
	{
		// Whether any view is another one than when `Mark` was given, or the classes are; it becomes the mark of now. As long as
		// this server saw nothing change it asks the database nothing.
		// review: a transaction only begins with the classes the database is worked with, so every server says the same of them
		bool AreScreensNew(Core::FEnv* Env, std::string& Mark)
		{
			const size_t At = Mark.find('@');
			if (At != std::string::npos && Mark.substr(0, At).ends_with("." + VersionOfClasses(Env)))
			{
				const std::string Place = Live::Changes().Place();
				const auto Changed = Live::Changes().Since(Mark.substr(At + 1), "ir.ui.view");
				if (Changed && Changed->empty()) // untested (always so): then the views are asked every time, and are the same
				{
					Mark = Mark.substr(0, At + 1) + Place;
					return false;
				}
			}
			const std::string Before = Mark.substr(0, At);
			Mark = MarkOfScreens(Env);
			return Mark.substr(0, Mark.find('@')) != Before;
		}
	} // namespace

	std::optional<FReply> AnswerAsLive(const Core::Auth::FWho& Who, const std::vector<std::string>& Parts, const std::string& Body)
	{
		std::string Action;
		if (Parts.size() == 5 && Parts.at(3) == "call")
		{
			Action = "call/" + Parts.at(4);
		}
		else if (Parts.size() == 4)
		{
			Action = Parts.at(3);
		}
		if (!CanBeLive(Action) || !Strata::HasPart(Body, "\"live\"")) // untested (without "Body.find): then every body is read twice
		{
			return std::nullopt;
		}
		FJson In = ParseBody(Body);
		if (!In.contains("live"))
		{
			return std::nullopt;
		}
		if (!In["live"].is_boolean())
		{
			RefuseRequest(400, "\"live\" is true for an answer that can be followed");
		}
		const bool bAsked = In["live"].get<bool>();
		In.erase("live");
		FAnswer Answer = Ask(Who, {.Model = Parts.at(2), .Action = Action, .In = std::move(In)}, false);
		if (bAsked && Answer.bLive)
		{
			Answer.Out["live"] = Answer.Basis.Seal(Answer.Key);
		}
		return Reply(Answer.Out);
	}

	FReply AnswerLive(const Core::Auth::FWho& Who, const std::string& Body, int64_t Looker)
	{
		const FJson In = ParseBody(Body);
		RefuseUnknownKeys(In, {"open", "questions", "screens"}, "live");
		FJson Out = FJson::object();
		std::string Rights;
		std::string Key;
		{
			FRequest ClientRequest(Who);
			if (!IsSwitchedOn(ClientRequest.Env()))
			{
				return Reply(FJson{{"off", true}});
			}
			Key = KeyOfNotes(ClientRequest.Env());
			Rights = RightsNow(ClientRequest.Env());
			Out["wait"] = Pace().Next(std::chrono::steady_clock::now(), Looker);
			Out["others"] = In.contains("open") && !Who.bKey ? OthersAt(ClientRequest, In["open"], Rights) : FJson::array();
			if (In.contains("screens"))
			{
				std::string Mark = In["screens"].get<std::string>();
				Out["screens_new"] = AreScreensNew(ClientRequest.Env(), Mark);
				Out["screens"] = std::move(Mark);
			}
		}
		const FJson Questions = In.value("questions", FJson::array());
		if (!Questions.is_array() || Questions.size() > MostQuestions)
		{
			RefuseRequest(400, "\"questions\" is a list of " + std::to_string(MostQuestions) + " at the most");
		}
		// Those that show records go first: a total is counted again at once when one of them came out different.
		std::vector<size_t> Order;
		Order.reserve(Questions.size());
		for (size_t At = 0; At < Questions.size(); ++At)
		{
			Order.push_back(At);
		}
		std::ranges::stable_partition(Order, [&](size_t At)
		{ return !QuestionFrom(Questions[At]).IsTotal(); });
		std::vector<FJson> Answers(Questions.size());
		std::set<std::string> Different; // models of which an answer came out different
		for (const size_t At : Order)
		{
			Answers.at(At) = LookAgain(Who, Key, Questions[At], Rights, Different);
		}
		Out["answers"] = std::move(Answers);
		return Reply(Out);
	}

} // namespace Strata::Server
