// What each role sees. Somebody who holds one role alone asks for every model in every way there is: what one way keeps from
// them no other gives, and what one shows them all show. And a picture of it, read and accepted like the other snapshots.
#include "worlds/EveryWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "basics/Values.h"
#include "records/Environment.h"
#include "worlds/LoginWorld.h"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace Everything;

namespace
{
	// The records of a model somebody may see, by one way: all of them, archived too.
	std::set<st_id> SeenBy(const FWhoAsks& One, const std::string& Model, const FJsonDoc& More = FJsonDoc::object())
	{
		FJsonDoc Body = {{"domain", FJsonDoc::array()}, {"fields", {"id"}}, {"active_test", false}, {"limit", 0}};
		Body.update(More);
		const FRemote Got = On(One.Who, Model, "search", Body);
		Hold(Got.Status == 200, One.Name + " " + Model + "/search " + Body.dump(), "failed: " + Got.Body.dump());
		return Got.Status == 200 ? IdsOf(Got.Body["records"]) : std::set<st_id>();
	}

	// Asks for one model in every way there is, as somebody who may see `Seen` of all its records and not `Hidden`.
	class FOneModel
	{
	public:
		FOneModel(const FWhoAsks& InOne, const FModelFacts& InModel, std::set<st_id> InSeen, std::set<st_id> InHidden)
			: One(InOne), Model(InModel), Seen(std::move(InSeen)), Hidden(std::move(InHidden)), Where(One.Name + " " + Model.Name)
		{
		}
		FOneModel(const FOneModel&) = delete;
		FOneModel& operator=(const FOneModel&) = delete;
		FOneModel(FOneModel&&) = delete;
		FOneModel& operator=(FOneModel&&) = delete;
		~FOneModel() = default;
		void AskEverything() const
		{
			AskForEach();
			AskForAll();
			for (const FModelFacts::FFieldFacts& Field : Model.Fields)
			{
				if (Field.bStored && !Field.bMany && IsShown(Field.Name))
				{
					AskBy(Field);
				}
			}
		}

	private:
		[[nodiscard]] FRemote Ask(const std::string& Action, const FJsonDoc& Body) const
		{
			return On(One.Who, Model.Name, Action, Body);
		}
		[[nodiscard]] bool IsShown(const std::string& Field) const
		{
			return Told.contains("fields") && Told["fields"].contains(Field);
		}
		// What one action says to one record's number, the number itself left out.
		[[nodiscard]] std::pair<int, std::string> Said(const std::string& Action, st_id Id, st_id Document) const
		{
			FJsonDoc Body = FJsonDoc::object({{"ids", FJsonDoc::array({Id})}});
			if (Action == "print")
			{
				Body["document"] = Document;
			}
			if (Action == "read" || Action == "export")
			{
				Body["fields"] = {"id"};
			}
			if (Action == "write")
			{
				Body["values"] = FJsonDoc::object();
			}
			const FRemote Got = Ask(Action, Body);
			std::string Text = Got.Body.dump();
			const std::string Number = std::to_string(Id);
			for (size_t At = Text.find(Number); At != std::string::npos; At = Text.find(Number, At))
			{
				Text.replace(At, Number.size(), "#");
			}
			return {Got.Status, Text};
		}
		// The first document they are offered to print this model as; none for a model without any.
		[[nodiscard]] st_id DocumentOffered() const
		{
			const std::set<std::string> Printed = []
			{
				std::set<std::string> Out;
				AsSystem([&](FEnv& Env)
				{
					for (const FRecordset&& View : Base::Search(Env["ir.ui.view"], FDomain{{.Field = "type", .OperatorCode = ST_EQ, .Value = "document"}}))
					{
						Out.emplace(View.Get("model").AsStr());
					}
				});
				CHECK(!Out.empty());
				return Out;
			}();
			const FRemote Views = Printed.contains(Model.Name) ? Ask("get_views", {{"views", {{false, "form"}}}}) : FRemote{};
			return Views.Status == 200 && !Views.Body["documents"].empty() ? Views.Body["documents"][0].value("id", st_id{0}) : 0;
		}
		// Each record by its number: to what is hidden everything says the same as to a number no record has.
		void AskForEach() const
		{
			const st_id Document = Hidden.empty() ? 0 : DocumentOffered();
			for (const char* Action : {"read", "print", "export", "copy", "write", "unlink"})
			{
				if (Hidden.empty())
				{
					break;
				}
				if ((Document == 0) && std::string_view(Action) == "print")
				{
					continue;
				}
				const auto Nothing = Said(Action, 987654321, Document);
				Hold(Nothing.first != 400 || std::string_view(Action) != "print", Where + "/print", "is refused before any record is looked for: " + Nothing.second); // (620)
				for (const st_id Id : Hidden)
				{
					const auto This = Said(Action, Id, Document);
					Hold(This == Nothing, Where + "/" + Action, "tells record " + std::to_string(Id) + " from one that is not there: " + std::to_string(This.first) + " " + This.second + " / " + std::to_string(Nothing.first) + " " + Nothing.second);
				}
			}
			std::set<st_id> Both = Seen;
			Both.insert(Hidden.begin(), Hidden.end());
			const FRemote There = Ask("exists", FJsonDoc::object({{"ids", Both}}));
			Hold(There.Status == 200 && IdsOf(There.Body["ids"]) == Seen, Where + "/exists", There.Body.dump());
			if (!Seen.empty())
			{
				const FRemote Read = Ask("read", {{"ids", Seen}, {"fields", {"id"}}});
				Hold(Read.Status == 200 && IdsOf(Read.Body["records"]) == Seen, Where + "/read", "does not give what a search shows: " + Read.Body.dump());
			}
		}
		void AskForAll() const
		{
			const FRemote Count = Ask("count", {{"domain", FJsonDoc::array()}, {"active_test", false}});
			Hold(Count.Status == 200 && Count.Body["count"] == Seen.size(), Where + "/count", Count.Body.dump() + " of " + std::to_string(Seen.size()));
			const FRemote Named = Ask("name_search", {{"name", ""}, {"limit", 0}, {"context", {{"active_test", false}}}});
			Hold(Named.Status == 200, Where + "/name_search", "failed: " + Named.Body.dump());
			if (Named.Status == 200)
			{
				for (const st_id Id : IdsOf(Named.Body["result"]))
				{
					Hold(Seen.contains(Id), Where + "/name_search", "names record " + std::to_string(Id));
				}
			}
			HoldTotal(FJsonDoc::array());
		}
		// Sorted by it, grouped by it, and through it where it is a link.
		void AskBy(const FModelFacts::FFieldFacts& Field) const
		{
			Hold(SeenBy(One, Model.Name, FJsonDoc::object({{"order", Field.Name}})) == Seen, Where + "/search by " + Field.Name, "sorting changes which records there are");
			if (Field.Type == ST_F_CHAR || Field.Type == ST_F_MANY2ONE || Field.Type == ST_F_SELECTION || Field.Type == ST_F_BOOL)
			{
				HoldTotal(FJsonDoc::array({Field.Name}));
			}
		}
		// The groups together count each record once, and no other.
		void HoldTotal(const FJsonDoc& GroupBy) const
		{
			const FRemote Got = Ask("read_group", {{"domain", FJsonDoc::array()}, {"groupby", GroupBy}, {"aggregates", {"__count"}}, {"context", {{"active_test", false}}}});
			size_t Total = 0;
			if (Got.Status == 200)
			{
				for (const FJsonDoc& Group : Got.Body["groups"])
				{
					Total += Group[GroupBy.size()].get<size_t>();
				}
			}
			Hold(Got.Status == 200 && Total == Seen.size(), Where + "/read_group " + GroupBy.dump(), std::to_string(Total) + " of " + std::to_string(Seen.size()) + ": " + Got.Body.dump());
			if (Got.Status == 200 && !GroupBy.empty())
			{
				HoldSets(GroupBy, Got.Body["groups"]);
			}
		}
		// Asked in one pass with the whole as a set of its own, the same groups and the same whole.
		void HoldSets(const FJsonDoc& GroupBy, const FJsonDoc& Groups) const
		{
			const FRemote Got = Ask("read_group", {{"domain", FJsonDoc::array()}, {"groupby", GroupBy}, {"aggregates", {"__count"}}, {"grouping_sets", {FJsonDoc::array(), GroupBy}}, {"context", {{"active_test", false}}}});
			std::multiset<std::string> Own;
			std::multiset<std::string> Asked;
			for (const FJsonDoc& Group : Groups)
			{
				Asked.insert(Group.dump());
			}
			const bool bAnswered = Got.Status == 200 && Got.Body["sets"].size() == 2 && Got.Body["sets"][0].size() == 1;
			for (const FJsonDoc& Group : bAnswered ? Got.Body["sets"][1] : FJsonDoc::array())
			{
				Own.insert(Group.dump());
			}
			Hold(bAnswered && Got.Body["sets"][0][0][0] == Seen.size() && Own == Asked, Where + "/grouping_sets " + GroupBy.dump(), Got.Body.dump());
		}

		const FWhoAsks& One;
		const FModelFacts& Model;
		const std::set<st_id> Seen, Hidden;
		const std::string Where;
		const FJsonDoc Told = AskAs(One.Who, "GET", "/api/models/" + Model.Name).Body;
	};

	// One to-many field of a record somebody may write, and a record it leads to that is kept from them: put into the list by
	// the system, and taken out by them in every way there is.
	class FOneList
	{
	public:
		FOneList(const FWhoAsks& InOne, std::string InModel, st_id InId, FModelFacts::FFieldFacts InField)
			: One(InOne), Model(std::move(InModel)), Id(InId), Field(std::move(InField)), Where(One.Name + " " + Model + "." + Field.Name)
		{
		}
		FOneList(const FOneList&) = delete;
		FOneList& operator=(const FOneList&) = delete;
		FOneList(FOneList&&) = delete;
		FOneList& operator=(FOneList&&) = delete;
		~FOneList() = default;
		// Whether they may take records out of this list of this record at all: asked with a number no record has.
		[[nodiscard]] bool MayTakeOut() const
		{
			return Said("write", WaysOut(NoRecord).at(0)).Status == 200;
		}
		// False when no such record could be put there, or they are shown it once it is.
		[[nodiscard]] bool TakeOut(st_id Hidden) const
		{
			const std::vector<st_id> Before = Held();
			const st_id Parent = ParentOf(Hidden);
			bool bTried = false;
			for (size_t Way = 0; Way < WaysOut(Hidden).size(); ++Way)
			{
				if (!Put(FValue::Ids(&Hidden, 1, ST_IDS_ADD)) || !On(One.Who, Field.Comodel, "exists", {{"ids", {Hidden}}}).Body.at("ids").empty())
				{
					break;
				}
				bTried = true;
				TakeOut(Hidden, WaysOut(Hidden).at(Way), WaysOut(NoRecord).at(Way));
			}
			if (ParentOf(Hidden) != Parent)
			{ // a line goes back to the record it was taken from, as it may not be without one
				Write(Field.Comodel, Hidden, Field.Inverse, (Parent != 0) ? FValue::Ref(Parent) : FValue());
			}
			Put(FValue::Ids(Before));
			Hold(Sorted(Held()) == Sorted(Before) && ParentOf(Hidden) == Parent, Where, "could not be given back what it held, which the roles after this one are tried on");
			return bTried;
		}

	private:
		static constexpr st_id NoRecord = 987654321;
		// By name, and by emptying the list, which names nothing.
		static std::vector<FJsonDoc> WaysOut(st_id Out)
		{
			return {FJsonDoc::object({{"remove", FJsonDoc::array({Out})}}), FJsonDoc::array({FJsonDoc::array({3, Out})}), FJsonDoc::array({FJsonDoc::array({5})}), FJsonDoc()};
		}
		// One way, and the same with a number no record has: neither the form nor the write tells them apart, and the link stays.
		void TakeOut(st_id Hidden, const FJsonDoc& Way, const FJsonDoc& OfNone) const
		{
			for (const char* Action : {"onchange", "write"})
			{
				const FRemote Nothing = Said(Action, OfNone);
				const FRemote This = Said(Action, Way);
				Hold(This.Status == Nothing.Status && This.Body == Nothing.Body, Where + "/" + Action, Way.dump() + " is told from what is not there: " + std::to_string(This.Status) + " " + This.Body.dump() + " / " + std::to_string(Nothing.Status) + " " + Nothing.Body.dump());
			}
			const std::vector<st_id> After = Held();
			Hold(std::ranges::find(After, Hidden) != After.end(), Where, "lost its link to " + std::to_string(Hidden) + ", by " + Way.dump());
		}
		[[nodiscard]] FRemote Said(const std::string& Action, const FJsonDoc& Way) const
		{
			FJsonDoc Body = {{"values", {{Field.Name, Way}}}};
			Body.update(Action == "write" ? FJsonDoc::object({{"ids", {Id}}}) : FJsonDoc::object({{"id", Id}, {"field", Field.Name}}));
			return On(One.Who, Model, Action, Body);
		}
		// What the list holds, whoever may see it.
		[[nodiscard]] std::vector<st_id> Held() const
		{
			std::vector<st_id> Out;
			AsSystem([&](FEnv& Env)
			{
				const FContextScope Every = Env.WithContext({{"active_test", false}});
				Out = Env[Model].Browse({Id}).Related(Field.Name).Ids();
			});
			return Out;
		}
		// Of a list of lines: the record this line belongs to; 0 of any other list.
		[[nodiscard]] st_id ParentOf(st_id Line) const
		{
			st_id Out = 0;
			if (!Field.Inverse.empty())
			{
				AsSystem([&](FEnv& Env)
				{
					const FContextScope Every = Env.WithContext({{"active_test", false}});
					const std::vector<st_id> Ids = Env[Field.Comodel].Browse({Line}).Related(Field.Inverse).Ids();
					Out = Ids.empty() ? 0 : Ids.front();
				});
			}
			return Out;
		}
		bool Put(const FValue& List) const
		{
			return Write(Model, Id, Field.Name, List);
		}
		// Whether the system could write this: a model may have its reasons against it.
		static bool Write(const std::string& Of, st_id Which, const std::string& Name, const FValue& Value)
		{
			bool bPut = false;
			AsSystem([&](FEnv& Env)
			{
				const FContextScope Every = Env.WithContext({{"active_test", false}});
				try
				{
					Base::Write(Env[Of].Browse({Which}), Env.Vals({{Name, Value}}));
					Env.Commit();
					bPut = true;
				}
				catch (const FError&)
				{
					Env.Rollback();
				}
			});
			return bPut;
		}

		const FWhoAsks& One;
		const std::string Model;
		const st_id Id;
		const FModelFacts::FFieldFacts Field;
		const std::string Where;
	};

	// Every record of a model that the system finds.
	std::set<st_id> EveryRecord(const std::string& Model)
	{
		std::set<st_id> Out;
		AsSystem([&](FEnv& Env)
		{ const std::vector<st_id> Ids = Base::Search(Env[Model], FDomain().WithArchived()).Ids(); Out.insert(Ids.begin(), Ids.end()); });
		return Out;
	}

	// What is sent to ask a model in this way: no more than it takes.
	FJsonDoc LeastFor(std::string_view Action)
	{
		if (Action == "read")
		{
			return FJsonDoc::object({{"ids", {1}}});
		}
		if (Action == "read_group")
		{
			return FJsonDoc{{"groupby", FJsonDoc::array()}, {"aggregates", {"__count"}}};
		}
		if (Action == "export")
		{
			return FJsonDoc{{"fields", {"id"}}, {"format", "csv"}};
		}
		return FJsonDoc::object();
	}

	void EveryWayTests()
	{
		Run("every role: no way in gives a record another keeps from them, and all show the same ones", []
		{
			FEveryWorld World;
			std::vector<FHolder> Holders;
			AsSystem([&](FEnv& Env)
			{ Holders = OneOfEachRole(Env, World.Company); });
			const std::vector<FModelFacts> Models = EveryModel();
			std::map<std::string, std::string> Parents; // of a model whose records belong to one of another: the link to it
			{
				const Host::FEnvPtr Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				for (const auto& Model : Core::Owner(Env.Raw())->ModelRegistry->AllModels())
				{
					if (!Model->bAbstract && Model->ThroughLink())
					{
						Parents[Model->NameText] = Core::NameToText(Model->Through) + " " + Model->ThroughLink()->LinkedModel->NameText;
					}
				}
			}
			size_t Hiding = 0;
			for (const FHolder& Holder : Holders)
			{
				const FWhoAsks One{.Name = Holder.Role, .Who = LogIn(Holder.Login, SalPw)};
				std::map<std::string, std::set<st_id>> Seen;
				for (const FModelFacts& Model : Models)
				{
					const FRemote Got = On(One.Who, Model.Name, "count", {{"domain", FJsonDoc::array()}});
					if (Got.Status != 200)
					{ // not for them at all: no way in is
						for (const char* Action : {"search", "read_group", "name_search", "export", "read"})
						{
							const FRemote Other = On(One.Who, Model.Name, Action, LeastFor(Action));
							Hold(Other.Status >= 400 && Other.Status < 500, Holder.Role + " " + Model.Name + "/" + Action, "is answered, and may not even count them: " + Other.Body.dump());
						}
						continue;
					}
					Seen[Model.Name] = SeenBy(One, Model.Name);
					std::set<st_id> Hidden;
					std::ranges::set_difference(EveryRecord(Model.Name), Seen[Model.Name], std::inserter(Hidden, Hidden.end()));
					Hiding += Hidden.size();
					FOneModel(One, Model, Seen[Model.Name], Hidden).AskEverything();
				}
				for (const auto& [Model, Link] : Parents)
				{ // what was said on a record, or is to be done about it, is seen by whoever sees the record
					const std::string Field = Link.substr(0, Link.find(' '));
					const std::string Of = Link.substr(Link.find(' ') + 1);
					for (const st_id Id : Seen.contains(Model) ? Seen[Model] : std::set<st_id>())
					{
						const FJsonDoc Row = On(One.Who, Model, "read", {{"ids", {Id}}, {"fields", {Field}}}).Body.at("records").at(0);
						const st_id Whose = *IdsOf(FJsonDoc::array({Row[Field]})).begin();
						Hold(Seen[Of].contains(Whose), Holder.Role + " " + Model, "is seen on " + Of + " " + std::to_string(Whose) + ", which is not");
					}
				}
			}
			Hold(Hiding > 50, "every role", "only " + std::to_string(Hiding) + " records are hidden from anybody: the test would notice little");
		});
	}

	void EveryListTests()
	{
		Run("every role: no way of taking a record out of a list cuts the link to one kept from them, or tells of it", []
		{
			FEveryWorld World;
			std::vector<FHolder> Holders;
			AsSystem([&](FEnv& Env)
			{ Holders = OneOfEachRole(Env, World.Company); });
			const std::vector<FModelFacts> Models = EveryModel();
			std::set<std::string> Tried; // the lists some role was tried on
			for (const FHolder& Holder : Holders)
			{
				const FWhoAsks One{.Name = Holder.Role, .Who = LogIn(Holder.Login, SalPw)};
				std::map<std::string, std::set<st_id>> Seen;
				std::map<std::string, std::set<st_id>> Hidden; // of the models they may read
				for (const FModelFacts& Model : Models)
				{
					if (On(One.Who, Model.Name, "count", {{"domain", FJsonDoc::array()}}).Status == 200)
					{
						Seen[Model.Name] = SeenBy(One, Model.Name);
						std::ranges::set_difference(EveryRecord(Model.Name), Seen[Model.Name], std::inserter(Hidden[Model.Name], Hidden[Model.Name].end()));
					}
				}
				for (const FModelFacts& Model : Models)
				{
					for (const FModelFacts::FFieldFacts& Field : Model.Fields)
					{
						if (!Field.bMany || Field.bComputed || Seen[Model.Name].empty() || Hidden[Field.Comodel].empty())
						{
							continue;
						}
						const FOneList List(One, Model.Name, *Seen[Model.Name].begin(), Field);
						if (List.MayTakeOut() && List.TakeOut(*Hidden[Field.Comodel].rbegin()))
						{
							Tried.insert(Model.Name + "." + Field.Name);
						}
					}
				}
			}
			std::string Names;
			for (const std::string& Name : Tried)
			{
				Names += Name + " ";
			}
			Hold(Tried.size() > 10, "every role", "only these lists were tried, so the test would notice little: " + Names);
		});
	}

	void WholeRoleSightTestsEach()
	{
		EveryWayTests();
		EveryListTests();
	}
} // namespace

extern const FArea WholeRoleSightTests;
constinit const FArea WholeRoleSightTests("role_sight", {}, WholeRoleSightTestsEach);
