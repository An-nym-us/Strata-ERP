// Every abstract model there is, asked in every way a request can name a model, by a user of each kind, and named by every
// stored value that names a model. Such a model keeps no records, so nothing of it is set up that a record needs, and the
// tests that walk every model leave it out (EveryModel()): here a request about a record of one must be refused, and a stored
// name must lead to nothing, never to a fault and never to the end of the server.
#include "worlds/EveryWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "access/Access.h"
#include "basics/Values.h"
#include "jobs/Jobs.h"
#include "login/Agents.h"
#include "models/Field.h"
#include "records/Environment.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace Everything;

namespace
{

	struct FAbstractModel
	{
		std::string Name;
		std::vector<std::pair<std::string, uint32_t>> Fields;
		std::vector<std::string> Methods; // those a request may name
	};

	std::vector<FAbstractModel> EveryAbstractModel()
	{
		std::vector<FAbstractModel> Out;
		auto Handle = Host::NewEnv();
		const FEnv Env(Handle.get());
		for (const auto& Model : Core::Owner(Env.Raw())->ModelRegistry->AllModels())
		{
			if (!Model->bAbstract)
			{
				continue;
			}
			FAbstractModel One{.Name = Model->NameText, .Fields = {}, .Methods = {}};
			for (const Core::FField& Field : Model->Fields)
			{
				One.Fields.emplace_back(Core::NameToText(Field.Name), Field.Type);
			}
			for (uint32_t Id = 1; Id < Model->Chains.Num(); ++Id)
			{
				if (Model->Chains.Has(Id) && Core::NameToText(Core::MethodName(Id)).at(0) != '_')
				{
					One.Methods.push_back(Core::NameToText(Core::MethodName(Id)));
				}
			}
			Out.push_back(std::move(One));
		}
		return Out;
	}

	// What a field may be given: a value of its kind; for a list every shape a list is written in.
	std::vector<FJsonDoc> ValuesFor(uint32_t Type)
	{
		if (Type == ST_F_ONE2MANY || Type == ST_F_MANY2MANY)
		{
			std::vector<FJsonDoc> Out;
			for (const char* Shape : {"[1]", "[]", "null", R"({"add": [1]})", R"({"remove": [1]})", "[[0, 0, {}]]", "[[1, 1, {}]]", "[[2, 1]]", "[[3, 1]]", "[[4, 1]]", "[[5]]", "[[6, 0, [1]]]"})
			{
				Out.push_back(FJsonDoc::parse(Shape));
			}
			return Out;
		}
		return {1, "x", true, nullptr};
	}

	using FAction = std::pair<std::string, FJsonDoc>;

	// The requests that give one field a value.
	void AddGiving(std::vector<FAction>& Out, const std::string& Field, const FJsonDoc& Value)
	{
		const FJsonDoc One = FJsonDoc::array({1});
		const FJsonDoc Values{{Field, Value}};
		Out.emplace_back("create", FJsonDoc{{"values", Values}});
		Out.emplace_back("check_save", FJsonDoc{{"values", Values}});
		Out.emplace_back("write", FJsonDoc{{"ids", One}, {"values", Values}});
		Out.emplace_back("onchange", FJsonDoc{{"values", Values}, {"field", Field}});
		Out.emplace_back("onchange", FJsonDoc{{"id", 1}, {"values", Values}, {"field", Field}});
		Out.emplace_back("default_get", FJsonDoc{{"fields", FJsonDoc::array({Field})}, {"context", FJsonDoc{{"default_" + Field, Value}}}});
		Out.emplace_back("call/create", FJsonDoc{{"args", FJsonDoc::array({Values})}});
		Out.emplace_back("call/write", FJsonDoc{{"args", FJsonDoc::array({Values})}});
		Out.emplace_back("call/write", FJsonDoc{{"ids", One}, {"args", FJsonDoc::array({Values})}});
	}

	// The requests that look for records by one field, or read it.
	void AddLooking(std::vector<FAction>& Out, const std::string& Field)
	{
		const FJsonDoc One = FJsonDoc::array({1});
		const FJsonDoc Named = FJsonDoc::array({Field});
		for (const char* Condition : {R"(["@", "=", 1])", R"(["@", "!=", false])", R"(["@", "in", [1]])", R"(["@", "child_of", 1])", R"(["@", "any", [["id", "=", 1]]])", R"(["@.name", "=", "x"])"})
		{
			std::string Written = Condition;
			Written.replace(Written.find('@'), 1, Field);
			const FJsonDoc Domain = FJsonDoc::array({FJsonDoc::parse(Written)});
			Out.emplace_back("search", FJsonDoc{{"domain", Domain}, {"order", Field}, {"fields", Named}});
			Out.emplace_back("search_read", FJsonDoc{{"domain", Domain}, {"fields", Named}});
			Out.emplace_back("count", FJsonDoc{{"domain", Domain}});
			Out.emplace_back("name_search", FJsonDoc{{"name", "x"}, {"domain", Domain}});
			Out.emplace_back("read_group", FJsonDoc{{"domain", Domain}, {"groupby", Named}, {"aggregates", FJsonDoc::array({Field + ":sum"})}});
		}
		Out.emplace_back("read", FJsonDoc{{"ids", One}, {"fields", Named}});
		Out.emplace_back("export", FJsonDoc{{"ids", One}, {"fields", Named}});
		Out.emplace_back("export", FJsonDoc{{"domain", FJsonDoc::array()}, {"fields", FJsonDoc::array({Field + "/id"})}});
		Out.emplace_back("resequence", FJsonDoc{{"ids", One}, {"field", Field}});
		Out.emplace_back("linked_counts", FJsonDoc{{"id", 1}, {"links", Named}});
		for (const std::string& Column : {Field, Field + "/id"})
		{
			Out.emplace_back("import", FJsonDoc{{"fields", FJsonDoc::array({Column})}, {"rows", FJsonDoc::array({FJsonDoc::array({"x"})})}, {"mode", "test"}});
		}
	}

	// One person asking about one abstract model.
	struct FAsking
	{
		const FWhoAsks& One;
		std::string Model;
		int& Asked;

		FAsking(const FWhoAsks& InOne, std::string InModel, int& InAsked) noexcept
			: One(InOne), Model(std::move(InModel)), Asked(InAsked)
		{
		}
		FAsking(const FAsking&) = delete;
		FAsking& operator=(const FAsking&) = delete;
		FAsking(FAsking&&) = delete;
		FAsking& operator=(FAsking&&) = delete;
		~FAsking() = default;

		// Refused or answered, but never with a fault, and what is answered holds no record.
		FRemote Ask(const char* Method, const std::string& Path, const FJsonDoc& Body) const
		{
			++Asked;
			FRemote Got = AskAs(One.Who, Method, Path, Body);
			const std::string Where = One.Name + " " + Method + " " + Path + " " + Body.dump();
			const std::string Answered = Got.Body.dump();
			Hold(Got.Status >= 200 && Got.Status < 500 && !Has(Answered, "could not carry out"), Where, "answers " + std::to_string(Got.Status) + " " + Answered);
			for (const char* Holds : {"id", "ids", "records", "groups", "rows"})
			{
				Hold(!Got.Body.is_object() || Got.Body.contains("jsonrpc") || !Got.Body.contains(Holds), Where, "answers with records: " + Answered);
			}
			return Got;
		}

		// An agent has one way in, with tools; for anybody else that way is not there.
		[[nodiscard]] FRemote Use(const std::string& Tool, FJsonDoc Given) const
		{
			Given["model"] = Model;
			return Ask("POST", "/api/mcp", {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"}, {"params", {{"name", Tool}, {"arguments", Given}}}});
		}

		// Whether this person, or their agent, is told of the model.
		[[nodiscard]] bool IsTold() const
		{
			return One.Name == "agent" ? Use("describe_model", FJsonDoc::object()).Body.at("result").at("isError") == false : Ask("GET", "/api/models/" + Model, nullptr).Status == 200;
		}

		// An action asked at its own path, by its name in JSON-RPC, and in a batch that is kept or undone whole; by an agent with
		// the tool that does it, where there is one.
		void Act(const std::string& Action, const FJsonDoc& Body) const
		{
			if (One.Name == "agent")
			{
				static constexpr auto Tools = FixedMap<std::string_view, std::string_view>({{"search_read", "search_records"}, {"read", "read_records"}, {"read_group", "total_records"}, {"create", "create_record"}, {"write", "change_records"}, {"unlink", "delete_records"}, {"call/create", "call_method"}, {"call/write", "call_method"}});
				if (const auto Tool = Tools.find(Action); Tool != Tools.end())
				{
					FJsonDoc Given = Body;
					if (Action.starts_with("call/"))
					{
						Given["method"] = Action.substr(5);
						Given.emplace("ids", FJsonDoc::array());
					}
					Hold(Use(std::string(Tool->second), Given).Body.at("result").at("isError") == true, Model + " " + std::string(Tool->second) + " " + Given.dump(), "is not refused to an agent");
				}
				return;
			}
			Ask("POST", "/api/models/" + Model + "/" + Action, Body);
			const FJsonDoc Call{{"jsonrpc", "2.0"}, {"id", 1}, {"method", Model + "." + (Action.starts_with("call/") ? Action.substr(5) : Action)}, {"params", Body}};
			Ask("POST", "/api/rpc", Call);
			Ask("POST", "/api/rpc/atomic", FJsonDoc::array({Call}));
		}

		// Every path the server says it has that names a model, with nothing and with a record; and those that take its name
		// in what is sent. `Methods`: what is called. Gives the answers, in order.
		std::vector<FRemote> EveryPath(const std::vector<std::string>& Methods) const
		{
			std::vector<FRemote> Out;
			const FJsonDoc Nothing = FJsonDoc::object();
			const FJsonDoc Record{{"ids", FJsonDoc::array({1})}};
			const auto All = [&](const std::string& Path)
			{
				Out.push_back(Ask("GET", Path, nullptr));
				Out.push_back(Ask("POST", Path, Nothing));
				Out.push_back(Ask("POST", Path, Record));
			};
			for (std::string Path : Server::Paths())
			{
				const size_t At = Path.find("<model>");
				if (At == std::string::npos)
				{
					continue;
				}
				Path.replace(At, std::string_view("<model>").size(), Model);
				const size_t Method = Path.find("<method>");
				if (Method == std::string::npos)
				{
					All(Path);
					continue;
				}
				for (const std::string& Name : Methods)
				{
					All(Path.substr(0, Method) + Name);
				}
			}
			Out.push_back(Ask("POST", "/api/debug/screen", {{"model", Model}}));
			Out.push_back(Ask("POST", "/api/debug/record", {{"model", Model}, {"id", 1}}));
			Out.push_back(Ask("POST", "/api/models/" + Model + "/get_views", {{"views", FJsonDoc::array({FJsonDoc::array({false, "form"}), FJsonDoc::array({false, "list"}), FJsonDoc::array({false, "search"})})}}));
			const FJsonDoc First = FJsonDoc::array({1});
			const FJsonDoc Named = FJsonDoc::array({"display_name"});
			for (const auto& [Tool, Given] : std::vector<std::pair<const char*, FJsonDoc>>{{"describe_model", FJsonDoc(FJsonDoc::value_t::object)}, {"search_records", {{"fields", Named}}}, {"read_records", {{"ids", First}, {"fields", Named}}}, {"total_records", {{"groupby", FJsonDoc(FJsonDoc::value_t::array)}}}, {"create_record", {{"values", FJsonDoc(FJsonDoc::value_t::object)}}}, {"change_records", {{"ids", First}, {"values", FJsonDoc(FJsonDoc::value_t::object)}}}, {"delete_records", {{"ids", First}}}, {"call_method", {{"ids", First}, {"method", "display_name"}}}})
			{
				Out.push_back(Use(Tool, Given));
			}
			return Out;
		}
	};

	std::string WithoutName(const FRemote& Got, const std::string& Name)
	{
		std::string Out = std::to_string(Got.Status) + " " + Got.Body.dump();
		for (size_t At = Out.find(Name); At != std::string::npos; At = Out.find(Name, At))
		{
			Out.replace(At, Name.size(), "@");
		}
		return Out;
	}

	// Everybody there is, and an AI agent of the administrator that may do whatever an agent can be given.
	std::vector<FWhoAsks> EverybodyAndAnAgent(const FEveryWorld& World)
	{
		std::vector<FWhoAsks> Out = World.People;
		FJsonDoc Apps = FJsonDoc::array();
		for (const auto& [App, Models] : Core::Auth::Agents::AppsFor(Administrator()))
		{
			Apps.push_back({{"app", App}, {"look", true}, {"change", true}, {"delete", true}});
		}
		const FRemote Made = AskAs(Out.back().Who, "POST", "/api/session/agents", {{"name", "Agent"}, {"password", AdminPw}, {"apps", Apps}});
		CHECK_EQ(Made.Status, 200);
		Out.push_back({.Name = "agent", .Who = {{"Authorization", "Bearer " + Made.Text("key")}}});
		return Out;
	}

	// Every field that names a model as text: in what is stored such a name may be of any model, an abstract one too.
	std::vector<std::pair<std::string, std::string>> FieldsNamingModels()
	{
		std::vector<std::pair<std::string, std::string>> Out;
		for (const FModelFacts& Model : EveryModel())
		{
			for (const FModelFacts::FFieldFacts& Field : Model.Fields)
			{
				const bool bNames = Field.Name == "res_model" || Field.Name == "model" || Field.Name == "model_name" || Field.Name == "model_id";
				if (bNames && Field.bStored && (Field.Type == ST_F_CHAR || Field.Type == ST_F_SELECTION) && Model.Name != "ir.model" && Model.Name != "ir.model.fields" && Model.Name != "ir.model.data")
				{ // those three say what models there are, and are made from the apps at every start
					Out.emplace_back(Model.Name, Field.Name);
				}
			}
		}
		return Out;
	}

	void AskedForTests()
	{
		// Three tests, as each kind of asker is work for minutes under a sanitizer.
		for (const char* const Asker : {"the administrator", "an agent", "anybody else"})
		{
			Run(("every abstract model: a request of " + std::string(Asker) + " about a record of it is refused, whichever way it is asked, and never ends the server").c_str(), [Of = std::string(Asker)]
			{
				const FEveryWorld World;
				const std::vector<FAbstractModel> Models = EveryAbstractModel();
				CHECK(Models.size() > 8);
				int Askers = 0;
				for (const FWhoAsks& One : EverybodyAndAnAgent(World))
				{
					const std::string NoAdministrator = One.Name == "agent" ? "an agent" : "anybody else";
					if (Of != (One.Name == "admin" ? "the administrator" : NoAdministrator))
					{
						continue;
					}
					++Askers;
					int Asked = 0;
					int Known = 0;
					for (const FAbstractModel& Model : Models)
					{
						const FAsking Asking(One, Model.Name, Asked);
						Asking.EveryPath(Model.Methods);
						if (!Asking.IsTold())
						{
							continue; // not there for them: the next test
						}
						++Known;
						for (const auto& [Field, Type] : Model.Fields)
						{
							std::vector<FAction> Actions;
							AddLooking(Actions, Field);
							for (const FJsonDoc& Value : ValuesFor(Type))
							{
								AddGiving(Actions, Field, Value);
							}
							for (const auto& [Action, Body] : Actions)
							{
								Asking.Act(Action, Body);
							}
						}
					}
					const bool bAdministrator = One.Name == "admin" || One.Name == "agent"; // the agent is the administrator's, with every app ticked
					Hold(!bAdministrator || (Known > 4 && Asked > 1000), One.Name, "asked only " + std::to_string(Asked) + " requests about " + std::to_string(Known) + " models, so the test would notice little");
					Hold(bAdministrator || Known < 3, One.Name, "is told of " + std::to_string(Known) + " abstract models, which are the administrators' to know");
				}
				CHECK(Askers > 0);
			});
		}
		Run("every abstract model: whoever is not told of it is answered as for a model that is not there", [&]
		{
			const FEveryWorld World;
			int Compared = 0;
			for (const FWhoAsks& One : EverybodyAndAnAgent(World))
			{
				for (const FAbstractModel& Model : EveryAbstractModel())
				{
					int Asked = 0;
					const FAsking Asking(One, Model.Name, Asked);
					if (Asking.IsTold())
					{
						continue;
					}
					const std::vector<FRemote> Got = Asking.EveryPath({"read", "no_such"});
					const std::vector<FRemote> None = FAsking(One, "zz.none", Asked).EveryPath({"read", "no_such"});
					for (size_t At = 0; At < Got.size() && At < None.size(); ++At)
					{
						++Compared;
						Hold(WithoutName(Got.at(At), Model.Name) == WithoutName(None.at(At), "zz.none"), One.Name + " " + Model.Name + ", request " + std::to_string(At), "tells that the model is there: " + WithoutName(Got.at(At), Model.Name));
					}
				}
			}
			CHECK(Compared > 1000);
		});
	}

	void StoredNameTests()
	{
		Run("every abstract model: a stored value that names one leads to nothing, and stops neither a screen nor a timed job", [&]
		{
			const FEveryWorld World;
			const std::vector<std::pair<std::string, std::string>> Naming = FieldsNamingModels();
			CHECK(Naming.size() > 8);
			for (const char* Abstract : {"mail.thread", "mail.message", "mail.activity", "res.config.settings"})
			{
				for (const auto& [Model, Field] : Naming)
				{
					std::vector<st_id> Ids;
					std::string Table;
					AsSystem([&](FEnv& Env)
					{
						Ids = Base::Search(Env[Model], FDomain().WithArchived()).Ids();
						if (Model == "ir.follow" && Ids.size() > 1)
						{ // two of its lines may not name the same models
							Ids.resize(1);
						}
						Table = Core::Owner(Env.Raw())->ModelRegistry->Get(Core::FindPermanentName(Model))->Table;
					});
					for (const st_id Id : Ids)
					{
						PutRaw(Table.c_str(), Id, Field.c_str(), std::string_view(Abstract));
					}
				}
				for (const FWhoAsks& One : World.People)
				{
					const auto Answers = [&](const char* Method, const std::string& Path, const FJsonDoc& Body)
					{
						const FRemote Got = AskAs(One.Who, Method, Path, Body);
						Hold(Got.Status < 500 && !Has(Got.Body.dump(), "could not carry out"), std::string(Abstract) + " stored; " + One.Name + " " + Method + " " + Path, "answers " + std::to_string(Got.Status) + " " + Got.Body.dump());
					};
					for (const auto& [Model, Field] : Naming)
					{
						Answers("POST", "/api/models/" + Model + "/search_read", FJsonDoc::object());
						Answers("POST", "/api/models/" + Model + "/get_views", FJsonDoc::object());
					}
					Answers("GET", "/api/menus", nullptr);
					Answers("POST", "/api/models/mail.notification/call/inbox", {{"args", {false, 0}}});
					Answers("POST", "/api/models/mail.notification/call/systray", {{"args", {"2026-12-12"}}});
					for (int Id = 1; Id < 40; ++Id)
					{
						Answers("GET", "/api/actions/" + std::to_string(Id), nullptr);
						Answers("GET", "/api/files/" + std::to_string(Id) + "/content", nullptr);
					}
				}
				std::string Problems;
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Base::Search(Env["ir.cron"], FDomain()), Env.Vals({{"nextcall", FValue(FDatetimeValue::Of(2020, 1, 1, 0, 0, 0))}}));
					Env.Commit();
				});
				Host::RunDueJobs(Problems);
				while (const std::optional<Core::Jobs::FTaken> Job = Core::Jobs::TakeNext())
				{
					Core::Jobs::RunTaken(*Job, Problems);
				}
				Hold(!Has(Problems, "database could not"), std::string(Abstract) + " stored, the timed jobs", Problems);
			}
		});
	}

	void StoredRowTests()
	{
		Run("every abstract model: a server action, a right and an activity that name it are kept or refused, and nobody is stopped by them", [&]
		{
			const FEveryWorld World;
			const Server::FHeaders& Admin = World.People.back().Who;
			std::map<std::string, st_id> Rows;
			st_id Everybody = 0;
			AsSystem([&](FEnv& Env)
			{
				for (const FAbstractModel& Model : EveryAbstractModel())
				{
					Rows[Model.Name] = Base::Search(Env["ir.model"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Model.Name}}).Id();
				}
				Everybody = Env.Ref("base.group_user").Id();
			});
			const auto Answers = [&](const FWhoAsks& One, const std::string& Model, const char* Action, const FJsonDoc& Body)
			{
				FRemote Got = On(One.Who, Model, Action, Body);
				Hold(Got.Status < 500 && !Has(Got.Body.dump(), "could not carry out"), One.Name + " " + Model + "/" + Action + " " + Body.dump(), "answers " + std::to_string(Got.Status) + " " + Got.Body.dump());
				return Got;
			};
			const FWhoAsks& Admins = World.People.back();
			int Kept = 0;
			for (const auto& [Name, Row] : Rows)
			{
				for (const FJsonDoc& Does : std::vector<FJsonDoc>{{{"update_path", "create_date"}, {"value", "null"}}, {{"state", "method"}, {"method", "write"}}, {{"state", "multi"}}})
				{
					FJsonDoc Values{{"name", "Of " + Name}, {"model_id", Row}, {"binding_model_id", Row}};
					Values.update(Does);
					const FRemote Made = Answers(Admins, "ir.actions.server", "create", {{"values", Values}});
					if (Made.Status != 200)
					{
						continue;
					}
					++Kept;
					for (const FJsonDoc& Ids : {FJsonDoc::array(), FJsonDoc::array({1})})
					{
						Answers(Admins, Name, "run_action", {{"action", Made.Body["id"]}, {"ids", Ids}});
					}
				}
				Answers(Admins, "ir.model.access", "create", {{"values", {{"name", "Of " + Name}, {"model_id", Row}, {"group_id", Everybody}, {"perm_read", true}, {"perm_write", true}, {"perm_create", true}, {"perm_unlink", true}}}});
				Answers(Admins, "ir.attachment", "create", {{"values", {{"name", "x"}, {"res_model", Name}, {"res_id", 1}}}});
			}
			CHECK(Kept > 0);
			// Everybody may now do anything to records of these models: there are still none, and asking for them stops nothing.
			for (const FWhoAsks& One : World.People)
			{
				CHECK_EQ(AskAs(One.Who, "GET", "/api/models").Status, 200);
				for (const auto& [Name, Row] : Rows)
				{
					Answers(One, Name, "get_views", FJsonDoc::object());
					for (const FJsonDoc& Body : {FJsonDoc::object(), FJsonDoc{{"ids", FJsonDoc::array({1})}, {"fields", FJsonDoc::array({"id"})}}})
					{
						CHECK(Answers(One, Name, "read", Body).Status >= 400);
					}
					CHECK(Answers(One, Name, "search_read", FJsonDoc::object()).Status >= 400);
				}
			}
			CHECK_EQ(AskAs(Admin, "GET", "/api/menus").Status, 200);
		});
	}

	void WhatStaysTests()
	{
		Run("an abstract model: it is described, its methods run without a record, and what needs one says why it is refused", [&]
		{
			const FEveryWorld World;
			const Server::FHeaders& Admin = World.People.back().Who;
			CHECK_EQ(World.People.back().Name, std::string("admin"));
			const FRemote Told = AskAs(Admin, "GET", "/api/models/mail.thread");
			CHECK(Told.Status == 200 && Has(Told.Body["fields"].dump(), "message_ids"));
			for (const char* Model : {"mail.thread", "res.config.settings", "res.users.settings"})
			{
				for (const char* Action : {"fields_get", "get_views", "default_get", "check_save"})
				{
					Hold(On(Admin, Model, Action, std::string_view(Action) == "check_save" ? FJsonDoc::parse(R"({"values": {}})") : FJsonDoc::object()).Status == 200, Model, std::string(Action) + " is not answered");
				}
			}
			// The two settings screens: what they show and what they save, with a record nowhere. They work no value out while one is
			// filled in: that is refused for want of the right to make a record, as it was in the version before.
			struct FScreen
			{
				size_t Who;
				const char *Model, *Setting;
				FJsonDoc Value;
			};
			for (const auto& [Who, Model, Setting, Value] : std::vector<FScreen>{{.Who = World.People.size() - 1, .Model = "res.config.settings", .Setting = "session_days", .Value = 12}, {.Who = 0, .Model = "res.users.settings", .Setting = "theme", .Value = "light"}})
			{
				const Server::FHeaders& Person = World.People.at(Who).Who;
				const FJsonDoc Values{{Setting, Value}};
				CHECK_EQ(On(Person, Model, "onchange", {{"values", Values}, {"field", Setting}}).Status, 403);
				CHECK_EQ(On(Person, Model, "call/set_values", {{"args", FJsonDoc::array({Values})}}).Status, 200);
				CHECK_EQ(On(Person, Model, "call/set_values", {{"ids", FJsonDoc::array()}, {"args", FJsonDoc::array({Values})}}).Status, 200); // of no record: none is named
				CHECK_EQ(On(Person, Model, "call/set_values", {{"ids", {1}}, {"args", FJsonDoc::array({Values})}}).Status, 422);
				CHECK_EQ(On(Person, Model, "default_get").Body.at("values").at(Setting), Value);
			}
			for (const auto& [Action, Body] : std::vector<std::pair<const char*, const char*>>{{"read", R"({"ids": [1]})"}, {"write", R"({"ids": [1], "values": {"message_ids": [1]}})"}, {"create", R"({"values": {}})"}, {"call/display_name", R"({"ids": [1]})"}, {"onchange", R"({"id": 1, "values": {}})"}})
			{
				const FRemote Got = On(Admin, "mail.thread", Action, FJsonDoc::parse(Body));
				CHECK(Got.Status == 422 && Has(Got.Error(), "model 'mail.thread' is abstract and holds no records"));
			}
			for (const auto& [Action, Body] : std::vector<std::pair<const char*, const char*>>{{"call/write", R"({"args": [{"message_ids": [[4, 1]]}]})"}, {"onchange", R"({"values": {"message_ids": [[5]]}})"}})
			{
				const FRemote Got = On(Admin, "mail.thread", Action, FJsonDoc::parse(Body));
				CHECK(Got.Status == 400 && Has(Got.Error(), "is a list of an abstract model, which holds no records"));
			}
			AsSystem([&](FEnv& Env)
			{
				CHECK(Env["mail.thread"].Browse({1, 2}).IsEmpty());
				// The public user, who answers for strangers, is told of none.
				auto Handle = Host::NewEnvAs(Env.Ref("base.user_public").Id());
				const FEnv Public(Handle.get());
				for (const FAbstractModel& Model : EveryAbstractModel())
				{
					Hold(!Core::KnowsModel(Core::Owner(Public.Raw()), Core::Owner(Public.Raw())->ModelRegistry->Get(Core::FindPermanentName(Model.Name))), "the public user", "is told of " + Model.Name);
				}
			});
		});
	}

	void WholeAbstractModelTestsEach()
	{
		AskedForTests();
		StoredNameTests();
		StoredRowTests();
		WhatStaysTests();
	}
} // namespace

extern const FArea WholeAbstractModelTests;
constinit const FArea WholeAbstractModelTests("abstract", {}, WholeAbstractModelTestsEach);
