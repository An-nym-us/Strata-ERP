// Open screens that follow what others save (docs/SCREENS.md, "Live screens"). A screen asks its questions with {"live": true} and gets,
// with each answer, a sealed note of what the answer was made from (FBasis). Every second or so it sends the notes of what it shows to
// POST /api/live. A question whose records were changed since is asked again, as the person, by the code that answers it
// always; the screen is told only when the answer came out different, so nobody learns of a change to what they may not see.
// Nothing waits on the server, and nothing is remembered of a screen but which record it has open.
#include "server/ServerLive.h"
#include "settings/Settings.h"
#include "basics/Crypto.h"
#include "basics/Secrets.h"
#include "live/ChangeLog.h"
#include "live/Presence.h"
#include "mounting/Runtime.h"
#include "server/ServerActions.h"
#include "server/ServerInput.h"
#include "server/ServerRequest.h"

#include <algorithm>
#include <chrono>
#include <map>
#include <numeric>
#include <set>

namespace Strata::Server
{

	namespace
	{

		constexpr const char* Purpose = "live"; // what the notes are sealed for
		constexpr size_t MostRecords = 500;     // of one model an answer remembers by number; made from more, any change counts
		constexpr size_t MostQuestions = 60;    // of one screen
		constexpr int64_t TotalsEvery = 10'000; // milliseconds between two countings of the same total

		struct FQuestion
		{
			std::string Model, Action;
			FJson In; // the request's body
			bool IsCall() const
			{
				return Action.rfind("call/", 0) == 0;
			}
			// Whether it counts or adds up, rather than show records.
			bool IsTotal() const
			{
				return Action == "count" || Action == "read_group";
			}
		};

		// What an answer was made from.
		struct FBasis
		{
			st_id Person = 0;
			std::string Place;   // in the log of changes, before anything was read
			uint64_t Access = 0; // of everybody's rights (FSharedAccess::Generation)
			std::string Hash;    // of the answer
			int64_t When = 0;    // milliseconds
			// The records it read, by model, linked ones and those behind worked out values too. Nothing: too many to name.
			std::map<std::string, std::optional<std::vector<st_id>>> Records;

			std::string Seal() const
			{
				FJson Models = FJson::object();
				for (const auto& [Model, Ids] : Records)
				{
					Models[Model] = Ids ? FJson(*Ids) : FJson();
				}
				return SealSecret(Purpose, FJson::array({Person, Place, Access, Hash, When, std::move(Models)}).dump());
			}
			// Throws when it is none of this server's, or another person's.
			static FBasis Open(const std::string& Sealed, st_id Person)
			{
				// not fuzzed: sealed by this server; OpenSecret throws for whatever it did not seal
				const FJson Kept = FJson::parse(OpenSecret(Purpose, Sealed));
				FBasis Out{Kept.at(0).get<st_id>(), Kept.at(1).get<std::string>(), Kept.at(2).get<uint64_t>(), Kept.at(3).get<std::string>(), Kept.at(4).get<int64_t>(), {}};
				if (Out.Person != Person)
				{
					throw FError("this is a note of somebody else's screen");
				}
				for (const auto& [Model, Ids] : Kept.at(5).items())
				{
					Out.Records.emplace(Model, Ids.is_null() ? std::nullopt : std::optional(Ids.get<std::vector<st_id>>()));
				}
				return Out;
			}
		};

		int64_t MillisecondsNow()
		{
			return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
		}

		bool IsSwitchedOn(Core::FEnv* Env)
		{
			return Core::ReadSetting(Env, MakePermanentName("live_screens")).IntValue != 0;
		}

		// What the request's environment loaded to give its answer.
		std::map<std::string, std::optional<std::vector<st_id>>> RecordsRead(const Core::FEnv& Env, const std::string& Asked)
		{
			std::map<std::string, std::optional<std::vector<st_id>>> Out;
			Out[Asked] = std::vector<st_id>(); // new ones of it can matter, whether it found any or not
			for (const auto& Cache : Env.Caches)
			{
				if (Cache)
				{
					Out[Cache->ModelClass->NameText] = Cache->Ids.size() > MostRecords ? std::nullopt : std::optional(Cache->Ids);
				}
			}
			return Out;
		}

		struct FAnswer
		{
			FJson Out;
			FBasis Basis;
			bool bLive = true; // false: the settings have live screens off, or it was no question: it changed something
		};

		// Answers a question as any request, in a transaction of its own, and notes what from. `bAgain`: nobody asked just now, so
		// a method that changes something is taken back.
		FAnswer Ask(const Core::Auth::FWho& Who, const FQuestion& Question, bool bAgain = true)
		{
			Live::Changes().Listen(); // from the first question on: before that, nothing is kept
			FAnswer Answer;
			Answer.Basis.Person = Who.Uid;
			Answer.Basis.Place = Live::Changes().Place();
			FRequest ClientRequest(Who);
			Answer.Basis.Access = ClientRequest.Env()->OwningDatabase->Access.Generation();
			FModelClass* Model = FindModel(ClientRequest, Question.Model);
			const uint64_t Before = ClientRequest.Env()->ChangeCount();
			Answer.Out = RunActionInContext(ClientRequest, Model, Question.Action, Question.In);
			const bool bChanged = ClientRequest.Env()->ChangeCount() != Before;
			if (bChanged && bAgain)
			{
				RefuseRequest(400, "'" + NameForMessage(Question.Action) + "' changes something: it is not a question");
			}
			Answer.Basis.Hash = Core::Crypto::Sha256Hex(Answer.Out.dump());
			Answer.Basis.When = MillisecondsNow();
			Answer.Basis.Records = RecordsRead(*ClientRequest.Env(), Question.Model);
			Answer.bLive = !bChanged && IsSwitchedOn(ClientRequest.Env());
			ClientRequest.KeepChanges();
			return Answer;
		}

		// Whether the search finds one of these records now.
		bool FindsOneOf(const Core::Auth::FWho& Who, const FQuestion& Question, const std::vector<st_id>& Ids)
		{
			FQuestion Narrower{Question.Model, "search", FJson::object()};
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
				{ return Held.count(Id) > 0; }))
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
			FQuestion Out{In.at("model").get<std::string>(), In.at("action").get<std::string>(), In.value("body", FJson::object())};
			if (!CanBeLive(Out.Action) || !Out.In.is_object())
			{
				RefuseRequest(400, "only questions can be asked again, not '" + NameForMessage(Out.Action) + "'");
			}
			return Out;
		}

		// review: an answer is only ever given to the person whose note it is, by the rights they have now, and a question is never a way
		// to change something.
		// What became of one question: {"basis"}, with "answer" when it has another one now; {"gone": true} when it has none any more.
		// "mine": the person themselves changed something it was made from. Nothing is said of what others did: it may be hidden.
		FJson LookAgain(const Core::Auth::FWho& Who, const FJson& In, uint64_t Access, std::set<std::string>& Different)
		{
			const FQuestion Question = QuestionFrom(In);
			FJson Out = FJson::object();
			const FReply Got = AnswerOrProblem("POST /api/live", [&]
			{
				FBasis Basis = FBasis::Open(In.at("basis").get<std::string>(), Who.Uid);
				const std::string Place = Live::Changes().Place();
				const bool bRights = Basis.Access != Access;
				if (!bRights && !MayDiffer(Who, Question, Basis))
				{
					Basis.Place = Place; // untested: what was saved before is not looked at again, where it would only be found to change nothing again
				}
				else if (bRights || !Question.IsTotal() || Different.count(Question.Model) || MillisecondsNow() - Basis.When >= TotalsEvery) // untested (>= as >): a millisecond either way
				{
					FAnswer Fresh = Ask(Who, Question);
					if (Fresh.Basis.Hash != Basis.Hash)
					{
						Out["answer"] = std::move(Fresh.Out);
						Out["mine"] = std::ranges::any_of(Basis.Records, [&](const auto& Read)
						{ return Live::Changes().HasFrom(Who.Uid, Basis.Place, Read.first); });
						Different.insert(Question.Model);
					}
					Basis = std::move(Fresh.Basis);
				}
				Out["basis"] = Basis.Seal();
				return FReply();
			});
			return Got.Status == 200 ? Out : FJson{{"gone", true}};
		}

		Live::FPresence GPresence;
		Live::FPace GPace;

		// The others who have the record open, as far as the person may see both: [{"id", "name"}].
		FJson OthersAt(FRequest& ClientRequest, const FJson& Open)
		{
			RefuseUnknownKeys(Open, {"model", "id"}, "open");
			const Live::FOpened Record{Open.at("model").get<std::string>(), Open.at("id").get<int64_t>()};
			const Live::FMoment Now = std::chrono::steady_clock::now();
			const st_id Person = ClientRequest.Env()->Who.Uid;
			// Just opened, or a while ago: only whoever may read the record is there, and is told of others.
			if (!GPresence.Renew(Record, Person, Now)) // untested (always so): asking every time whether they may read it only takes longer
			{
				FModelClass* Model = FindModel(ClientRequest, Record.first);
				if (Base::Search(ClientRequest.All(Model), FDomain{{"id", ST_EQ, Record.second}}.WithArchived()).IsEmpty())
				{
					return FJson::array();
				}
				GPresence.Add(Record, Person, Now);
			}
			FJson Out = FJson::array();
			const std::vector<st_id> Others = GPresence.Others(Record, Person, Now);
			if (!Others.empty()) // untested (always so): nobody is found among none, without asking the database
			{
				FModelClass* People = FindModel(ClientRequest, "res.users");
				for (const FRecordset One : Base::Search(ClientRequest.All(People), FDomain{{"id", ST_IN, FValue::Ids(Others)}}.OrderBy("id")))
				{
					Out.push_back(FJson{{"id", One.Id()}, {"name", ClientRequest.DisplayName(People, One.Id())}});
				}
			}
			return Out;
		}

	} // namespace

	bool CanBeLive(const std::string& Action)
	{
		return Action == "search" || Action == "search_read" || Action == "read" || Action == "count" || Action == "read_group" || (Action.rfind("call/", 0) == 0 && Action.size() > 5);
	}

	std::optional<FReply> AnswerAsLive(const Core::Auth::FWho& Who, const std::vector<std::string>& Parts, const std::string& Body)
	{
		const std::string Action = Parts.size() == 5 && Parts[3] == "call" ? "call/" + Parts[4] : Parts.size() == 4 ? Parts[3]
		                                                                                                            : std::string();
		if (!CanBeLive(Action) || Body.find("\"live\"") == std::string::npos) // untested (without "Body.find): then every body is read twice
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
		FAnswer Answer = Ask(Who, {Parts[2], Action, std::move(In)}, false);
		if (bAsked && Answer.bLive)
		{
			Answer.Out["live"] = Answer.Basis.Seal();
		}
		return Reply(Answer.Out);
	}

	FReply AnswerLive(const Core::Auth::FWho& Who, const std::string& Body)
	{
		const FJson In = ParseBody(Body);
		RefuseUnknownKeys(In, {"open", "questions"}, "live");
		FJson Out = FJson::object();
		uint64_t Access = 0;
		{
			FRequest ClientRequest(Who);
			if (!IsSwitchedOn(ClientRequest.Env()))
			{
				return Reply(FJson{{"off", true}});
			}
			Access = ClientRequest.Env()->OwningDatabase->Access.Generation();
			Out["wait"] = GPace.Next(std::chrono::steady_clock::now());
			Out["others"] = In.contains("open") && !Who.bKey ? OthersAt(ClientRequest, In["open"]) : FJson::array();
		}
		const FJson Questions = In.value("questions", FJson::array());
		if (!Questions.is_array() || Questions.size() > MostQuestions)
		{
			RefuseRequest(400, "\"questions\" is a list of " + std::to_string(MostQuestions) + " at the most");
		}
		// Those that show records go first: a total is counted again at once when one of them came out different.
		std::vector<size_t> Order(Questions.size());
		std::iota(Order.begin(), Order.end(), size_t(0));
		std::stable_partition(Order.begin(), Order.end(), [&](size_t At)
		{ return !QuestionFrom(Questions[At]).IsTotal(); });
		std::vector<FJson> Answers(Questions.size());
		std::set<std::string> Different; // models of which an answer came out different
		for (const size_t At : Order)
		{
			Answers[At] = LookAgain(Who, Questions[At], Access, Different);
		}
		Out["answers"] = std::move(Answers);
		return Reply(Out);
	}

} // namespace Strata::Server
