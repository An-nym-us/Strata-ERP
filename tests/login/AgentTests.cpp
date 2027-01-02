// AI agents (Agents.h, ServerMcp.cpp): an agent reaches what its person may and they ticked for it, whatever way it asks;
// stopping it ends it at once; and what it did is written down with it or not done.
#include "login/Agents.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "access/AgentLimits.h"
#include "login/Auth.h"
#include "login/LoginSlowdown.h"
#include "records/Environment.h"
#include "worlds/LoginWorld.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	FJsonDoc Tick(const char* App, bool bChange = false, bool bDelete = false)
	{
		return {{"app", App}, {"look", true}, {"change", bChange}, {"delete", bDelete}};
	}

	struct FMadeAgent
	{
		st_id Id = 0;
		Server::FHeaders Key;
	};

	// Makes an agent for somebody who is logged in.
	FMadeAgent Made(const Server::FHeaders& Who, const char* Password, const FJsonDoc& Apps)
	{
		const FRemote Out = AskAs(Who, "POST", "/api/session/agents", {{"name", "Helper"}, {"password", Password}, {"apps", Apps}});
		CHECK_EQ(Out.Status, 200);
		return {.Id = Out.Body["id"].get<st_id>(), .Key = {{"Authorization", "Bearer " + Out.Body["key"].get<std::string>()}}};
	}

	FRemote Send(const Server::FHeaders& Key, const char* Method, const FJsonDoc& Params = FJsonDoc::object())
	{
		return AskAs(Key, "POST", "/api/mcp", {{"jsonrpc", "2.0"}, {"id", 7}, {"method", Method}, {"params", Params}});
	}

	// What a tool answered: its JSON when it went well, else the text of what went wrong.
	FJsonDoc Use(const Server::FHeaders& Key, const char* Tool, const FJsonDoc& Given = FJsonDoc::object())
	{
		const FRemote Out = Send(Key, "tools/call", {{"name", Tool}, {"arguments", Given}});
		CHECK_EQ(Out.Status, 200);
		if (Out.Body.contains("error"))
		{
			return "error: " + Out.Body["error"]["message"].get<std::string>();
		}
		const std::string Text = Out.Body["result"]["content"][0]["text"];
		return Out.Body["result"]["isError"] == true ? FJsonDoc(Text) : FJsonDoc::parse(Text);
	}
	bool Refuses(const FJsonDoc& Answer, const std::string& Words)
	{
		return Answer.is_string() && Has(Answer.get<std::string>(), Words);
	}

	FStrings ToolsOf(const Server::FHeaders& Key)
	{
		FStrings Out;
		const FRemote Answer = Send(Key, "tools/list");
		for (const FJsonDoc& One : Answer.Body["result"]["tools"])
		{
			Out.push_back(One["name"]);
		}
		return Out;
	}
	FStrings ModelsOf(const Server::FHeaders& Key)
	{
		FStrings Out;
		const FJsonDoc Answer = Use(Key, "list_models");
		for (const FJsonDoc& One : Answer["models"])
		{
			Out.push_back(One["model"]);
		}
		std::ranges::stable_sort(Out);
		return Out;
	}
	// What an agent did, a line each, the latest first.
	FStrings DidOf(const Server::FHeaders& Who, st_id Agent)
	{
		FStrings Out;
		for (const FJsonDoc& One : AskAs(Who, "POST", "/api/session/agents/did", {{"id", Agent}}).Body)
		{
			Out.push_back((One["refused"] == true ? "refused " : "") + One["tool"].get<std::string>() + " " + One["model"].get<std::string>() + " [" + One["ids"].get<std::string>() + "] " + One["fields"].get<std::string>() + " " + One["records"].dump() + "x" + One["times"].dump());
		}
		return Out;
	}
	std::string StoredName(const char* Model, st_id Id)
	{
		std::string Out = "gone";
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Record = Env[Model].Browse({Id}).Exists();
			Out = Record.IsEmpty() ? Out : std::string(Record.Get("name").AsStr());
		});
		return Out;
	}

	void AgentTests()
	{
		Run("agents: it may do with each app what was ticked, and has no tools for what was not", []
		{
			const FLoginWorld World;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const FMadeAgent Looks = Made(Admin, AdminPw, FJsonDoc::array({Tick("sale")}));
			const FMadeAgent Changes = Made(Admin, AdminPw, FJsonDoc::array({Tick("sale", true)}));
			const FMadeAgent Deletes = Made(Admin, AdminPw, FJsonDoc::array({Tick("sale", false, true)}));
			const FMadeAgent Both = Made(Admin, AdminPw, FJsonDoc::array({Tick("sale"), Tick("base", true, true)}));
			CHECK_EQ(ToolsOf(Looks.Key), (FStrings{"list_models", "describe_model", "search_records", "read_records", "total_records"}));
			CHECK_EQ(ToolsOf(Changes.Key), (FStrings{"list_models", "describe_model", "search_records", "read_records", "total_records", "create_record", "change_records", "call_method"}));
			CHECK_EQ(ToolsOf(Deletes.Key), (FStrings{"list_models", "describe_model", "search_records", "read_records", "total_records", "delete_records"}));
			const FJsonDoc Change{{"model", "sale.order"}, {"ids", {World.Own}}, {"values", {{"name", "changed"}}}};
			const FJsonDoc Delete{{"model", "sale.order.line"}, {"ids", {World.OwnLine}}};
			CHECK(Refuses(Use(Looks.Key, "change_records", Change), "error: there is no tool"));
			CHECK(Refuses(Use(Both.Key, "change_records", Change), "you may not write"));
			CHECK(Refuses(Use(Deletes.Key, "change_records", Change), "error: there is no tool"));
			CHECK(Refuses(Use(Changes.Key, "delete_records", Delete), "error: there is no tool"));
			CHECK(Refuses(Use(Both.Key, "delete_records", Delete), "you may not unlink"));
			CHECK(Refuses(Use(Changes.Key, "call_method", {{"model", "sale.order.line"}, {"ids", {World.OwnLine}}, {"method", "unlink"}}), "you may not unlink"));
			CHECK(Refuses(Use(Both.Key, "call_method", {{"model", "sale.order"}, {"ids", {World.Own}}, {"method", "confirm"}}), "you may not write"));
			CHECK(Refuses(Use(Both.Key, "create_record", {{"model", "sale.order"}, {"values", {{"name", "x"}, {"partner_id", World.Partner}}}}), "you may not create"));
			CHECK_EQ(StoredName("sale.order", World.Own), std::string("O-own"));
			CHECK_EQ(Use(Changes.Key, "change_records", Change), (FJsonDoc{{"ok", true}}));
			CHECK_EQ(StoredName("sale.order", World.Own), std::string("changed"));
			CHECK(!Use(Changes.Key, "call_method", {{"model", "sale.order"}, {"ids", {World.Own}}, {"method", "total"}}).is_string());
			CHECK_EQ(Use(Deletes.Key, "delete_records", Delete), (FJsonDoc{{"ok", true}}));
			CHECK_EQ(StoredName("sale.order.line", World.OwnLine), std::string("gone"));
			// What hangs on a record goes with the record: who may only look at orders writes nothing under them either.
			const FJsonDoc Comment{{"model", "sale.order"}, {"ids", {World.Own}}, {"method", "message_post"}, {"args", {"hello", "comment", ""}}};
			const FJsonDoc Message{{"model", "sale.order.message"}, {"values", {{"res_id", World.Own}, {"body", "hello"}}}};
			CHECK(Refuses(Use(Both.Key, "call_method", Comment), "you may not write"));
			CHECK(Refuses(Use(Both.Key, "create_record", Message), "you may not create"));
			const FMadeAgent Contacts = Made(Admin, AdminPw, FJsonDoc::array({Tick("contacts", true, true)}));
			const FMadeAgent Own = Made(Admin, AdminPw, FJsonDoc::array({Tick("base")}));
			CHECK_EQ(ModelsOf(Contacts.Key), FStrings{"res.partner.tag"});
			// What other models are only made from keeps no records, and is not listed.
			const FStrings OfMail = ModelsOf(Made(Admin, AdminPw, FJsonDoc::array({Tick("mail")})).Key);
			CHECK_EQ(std::ranges::count(OfMail, "mail.activity.type"), 1);
			CHECK_EQ(std::ranges::count(OfMail, "mail.thread"), 0);
			CHECK_EQ(ModelsOf(Own.Key), (FStrings{"res.company", "res.currency", "res.currency.rate", "res.partner", "res.partner.activity", "res.partner.message"}));
			const FJsonDoc New = Use(Both.Key, "create_record", {{"model", "res.partner"}, {"values", {{"name", "by agent"}}}});
			CHECK_EQ(StoredName("res.partner", New["id"].get<st_id>()), std::string("by agent"));
		});

		Run("agents: a method another app adds to a model is called only with that app ticked for changes (484)", []
		{
			const FLoginWorld World;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const FMadeAgent Without = Made(Admin, AdminPw, FJsonDoc::array({Tick("base", true, true), Tick("sale", true, true)}));
			const FMadeAgent Reads = Made(Admin, AdminPw, FJsonDoc::array({Tick("base", true), Tick("sale", true), Tick("mail", false, true)}));
			const FMadeAgent Mail = Made(Admin, AdminPw, FJsonDoc::array({Tick("base", true), Tick("sale", true), Tick("mail", true)}));
			const auto MethodsOf = [](const FMadeAgent& Agent, const char* Model)
			{
				std::set<std::string> Names;
				const FJsonDoc Described = Use(Agent.Key, "describe_model", {{"model", Model}});
				for (const FJsonDoc& One : Described["methods"])
				{
					Names.insert(One["name"].get<std::string>());
				}
				return Names;
			};
			const auto Post = [&](const FMadeAgent& Agent, const char* Model, st_id Record, const char* Method, const FJsonDoc& Args)
			{ return Use(Agent.Key, "call_method", {{"model", Model}, {"ids", {Record}}, {"method", Method}, {"args", Args}}); };
			const FJsonDoc Words = {"hello", "comment", ""};
			const FJsonDoc Letter = FJsonDoc::array({R"({"body": "hello", "addresses": ["someone@outside.example"]})"});
			for (const FMadeAgent* Agent : {&Without, &Reads})
			{
				for (const auto& [Model, Record] : {std::pair("res.partner", World.Partner), std::pair("sale.order", World.Own)})
				{
					// Refused in the words of a method that is not there, and not told of.
					const std::string None = Post(*Agent, Model, Record, "no_such_method", FJsonDoc::array()).dump();
					CHECK(Has(None, "has no method 'no_such_method'"));
					for (const auto& [Method, Args] : {std::pair("message_post", Words), std::pair("message_send", Letter)})
					{
						std::string Said = Post(*Agent, Model, Record, Method, Args).dump();
						CHECK(Has(Said, Method));
						Said.replace(Said.find(Method), std::string_view(Method).size(), "no_such_method");
						CHECK_EQ(Said, None);
						CHECK(!MethodsOf(*Agent, Model).contains(Method));
					}
				}
				CHECK(!Post(*Agent, "sale.order", World.Own, "total", FJsonDoc::array()).is_string()); // of an app that is ticked
			}
			CHECK(MethodsOf(Mail, "sale.order").contains("message_post") && MethodsOf(Mail, "sale.order").contains("total"));
			CHECK(!Post(Mail, "sale.order", World.Own, "message_post", Words).is_string());
			// A person's own calls are asked of their rights alone.
			CHECK_EQ(On(Admin, "sale.order", "call/message_post", {{"ids", {World.Own}}, {"args", Words}}).Status, 200);
		});

		Run("agents: of the database's own records it reaches contacts, currencies and companies alone, the administrator's too", []
		{
			const FLoginWorld World;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const FMadeAgent All = Made(Admin, AdminPw, FJsonDoc::array({Tick("base", true, true), Tick("sale", true, true)}));
			CHECK_EQ(ModelsOf(All.Key), (FStrings{"product.pricelist", "product.pricelist.item", "res.company", "res.currency", "res.currency.rate", "res.partner", "res.partner.activity", "res.partner.message", "sale.customer.credit", "sale.customer.pricelist", "sale.order", "sale.order.activity", "sale.order.discount", "sale.order.line", "sale.order.message"}));
			const FJsonDoc Nothing = Use(All.Key, "describe_model", {{"model", "no.such"}});
			for (const char* Closed : {"res.users", "res.groups", "res.users.apikeys", "res.users.agent", "res.users.agent.app", "res.users.agent.deed", "ir.model.access", "ir.setting", "res.config.settings", "ir.module.module", "ir.cron"})
			{
				std::string Says = Use(All.Key, "describe_model", {{"model", Closed}}).get<std::string>();
				std::string const Same = Nothing.get<std::string>();
				CHECK_EQ(Says.replace(Says.find(Closed), std::string(Closed).size(), "no.such"), Same); // as of one there is not
				CHECK(Use(All.Key, "search_records", {{"model", Closed}, {"fields", {"id"}}}).is_string());
				CHECK(Use(All.Key, "change_records", {{"model", Closed}, {"ids", {1}}, {"values", {{"name", "x"}}}}).is_string());
				CHECK(Use(All.Key, "call_method", {{"model", Closed}, {"ids", {2}}, {"method", "display_name"}}).is_string());
			}
			CHECK(Refuses(Use(All.Key, "change_records", {{"model", "res.company"}, {"ids", {World.Company}}, {"values", {{"name", "x"}}}}), "you may not write"));
			// A link is shown by its name, as on the person's own screen; nothing else is told of what it leads to, and none is made.
			CHECK_EQ(Use(All.Key, "read_records", {{"model", "sale.order"}, {"ids", {World.Own}}, {"fields", {"user_id"}}})["records"][0]["user_id"], (FJsonDoc{{"id", World.Sal}, {"name", "sal"}}));
			CHECK(Use(All.Key, "change_records", {{"model", "sale.order"}, {"ids", {World.Own}}, {"values", {{"user_id", World.Sam}}}}).is_string());
			CHECK(!Has(Use(All.Key, "describe_model", {{"model", "res.partner"}}).dump(), "\"user_ids\""));
			CHECK(Use(All.Key, "search_records", {{"model", "sale.order"}, {"fields", {"name"}}, {"domain", FJsonDoc::array({FJsonDoc::array({"user_id.login", "=", "sal"})})}}).is_string());
		});

		Run("agents: it never does more than its person may, and works for nobody else", []
		{
			const FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const FMadeAgent Agent = Made(Sal, SalPw, FJsonDoc::array({Tick("sale", true, true)}));
			const FJsonDoc Orders = Use(Agent.Key, "search_records", {{"model", "sale.order"}, {"fields", {"name"}}});
			CHECK(Has(Orders.dump(), "O-own") && !Has(Orders.dump(), "O-other"));
			CHECK(Refuses(Use(Agent.Key, "read_records", {{"model", "sale.order"}, {"ids", {World.Other}}, {"fields", {"name"}}}), "does not exist, or you may not read it"));
			CHECK(Refuses(Use(Agent.Key, "delete_records", {{"model", "sale.order"}, {"ids", {World.Own}}}), "you may not unlink"));
			CHECK(Refuses(Use(Agent.Key, "search_records", {{"model", "res.partner"}, {"fields", {"name"}}}), "res.partner")); // not ticked
			CHECK_EQ(Use(Agent.Key, "total_records", {{"model", "sale.order"}, {"groupby", FJsonDoc::array()}, {"aggregates", {"__count", "total_amount:sum"}}}).at("groups").size(), size_t{1});
			CHECK(Refuses(Use(Agent.Key, "search_records", {{"model", "sale.order"}, {"fields", {"name"}}, {"companies", {World.Company + 1000}}}), "is not one of the companies"));
			CHECK(Refuses(Use(Agent.Key, "list_models", {{"companies", {World.Company + 1000}}}), "is not one of the companies"));
			CHECK(Refuses(Use(Agent.Key, "search_records", {{"model", "sale.order"}, {"fields", {"name"}}, {"context", {{"uid", 1}}}}), "\"context\" is not something"));
			// What its person loses, it loses.
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"group_ids", FValue::Ids({})}}));
				Env.Commit();
			});
			CHECK(Use(Agent.Key, "search_records", {{"model", "sale.order"}, {"fields", {"name"}}}).is_string());
			const auto Answers = [&](const FMadeAgent& One)
			{ return Send(One.Key, "ping").Status; };
			const auto Person = [&](const char* Field, bool bValue)
			{ AsSystem([&](FEnv& Env)
			  {
				  Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{Field, bValue}}));
				  Env.Commit();
			  }); };
			CHECK_EQ(Answers(Agent), 200);
			Person("must_change_password", true);
			CHECK_EQ(Answers(Agent), 401);
			Person("must_change_password", false);
			Person("active", false);
			CHECK_EQ(Answers(Agent), 401);
		});

		Run("agents: its key opens the agents' door alone, and nothing else opens that", []
		{
			const FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const FMadeAgent Agent = Made(Sal, SalPw, FJsonDoc::array({Tick("sale", true, true)}));
			for (const char* Path : {"/api/models", "/api/session", "/api/session/agents", "/api/menus"})
			{
				CHECK_EQ(AskAs(Agent.Key, "GET", Path).Status, 401);
			}
			CHECK_EQ(On(Agent.Key, "sale.order", "search", FJsonDoc::object()).Status, 401);
			const std::string Key = AskAs(Sal, "POST", "/api/session/apikeys", {{"name", "k"}, {"password", SalPw}}).Body.at("key");
			std::string Wrong = Agent.Key.at(0).second;
			Wrong.back() = Wrong.back() == '0' ? '1' : '0';
			for (const Server::FHeaders& Other : {Sal, Server::FHeaders{{"Authorization", "Bearer " + Key}}, Server::FHeaders{{"Authorization", Wrong}}, Server::FHeaders{{"Authorization", "Bearer agent_"}}, Server::FHeaders{}})
			{
				CHECK_EQ(Send(Other, "ping").Status, 401);
			}
			CHECK_EQ(AskAs(Agent.Key, "GET", "/api/mcp").Status, 405);
			CHECK_EQ(AskAs(Agent.Key, "POST", "/api/mcp/more", FJsonDoc::object()).Status, 401);
			// An API key neither makes nor sees agents.
			CHECK_EQ(AskAs({{"Authorization", "Bearer " + Key}}, "GET", "/api/session/agents").Status, 403);
			// The key is kept as what checks it, and shown to nobody.
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Row = Env["res.users.agent"].Browse({Agent.Id});
				CHECK(!Has(Agent.Key.at(0).second, std::string(Row.Get("key_hash").AsStr())) && Row.Get("key_hash").AsStr().size() == 64);
			});
			CHECK(!Has(On(LogIn("admin", AdminPw), "res.users.agent", "search_read").Body.dump(), "key_hash"));
		});

		Run("agents: the protocol, as its clients speak it", []
		{
			const FLoginWorld World;
			const FMadeAgent Agent = Made(LogIn("sal", SalPw), SalPw, FJsonDoc::array({Tick("sale", true, true)}));
			const auto Speaks = [&](const char* Version)
			{ return Send(Agent.Key, "initialize", {{"protocolVersion", Version}, {"capabilities", FJsonDoc::object()}, {"clientInfo", {{"name", "t"}, {"version", "1"}}}}).Body.at("result"); };
			CHECK_EQ(Speaks("2025-06-18")["protocolVersion"], "2025-06-18");
			CHECK_EQ(Speaks("1999-01-01")["protocolVersion"], "2025-11-25");
			CHECK(Speaks("2025-06-18")["capabilities"].contains("tools") && Speaks("2025-06-18")["serverInfo"]["name"] == "strata");
			const FRemote Ping = Send(Agent.Key, "ping");
			CHECK_EQ(Ping.Body, (FJsonDoc{{"jsonrpc", "2.0"}, {"result", FJsonDoc::object()}, {"id", 7}}));
			const FRemote Told = AskAs(Agent.Key, "POST", "/api/mcp", {{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}});
			CHECK(Told.Status == 202 && Told.Body.is_null());
			CHECK_EQ(Send(Agent.Key, "resources/list").Body.at("error").at("code"), -32601);
			CHECK_EQ(AskAs(Agent.Key, "POST", "/api/mcp", FJsonDoc::array({{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "ping"}}})).Status, 400); // no batches
			const FJsonDoc Listed = Send(Agent.Key, "tools/list").Body.at("result").at("tools");
			for (const FJsonDoc& Tool : Listed)
			{
				const FJsonDoc& Takes = Tool["inputSchema"];
				CHECK(Takes["type"] == "object" && Takes["properties"].contains("companies") && !Tool["description"].get<std::string>().empty());
				for (const FJsonDoc& Name : Takes["required"])
				{
					CHECK(Takes["properties"].contains(Name.get<std::string>()));
				}
				const std::string Name = Tool["name"];
				const bool bLooks = Name.find("create") && Name.find("change") && Name.find("delete") && Name.find("call");
				CHECK_EQ(Tool["annotations"]["readOnlyHint"], bLooks);
				CHECK_EQ(Tool["annotations"]["destructiveHint"], !bLooks && Name != "create_record");
			}
			// What a tool needs and how much it gives.
			CHECK(Refuses(Use(Agent.Key, "read_records", {{"model", "sale.order"}, {"fields", {"name"}}}), "read_records needs \"ids\""));
			CHECK(Refuses(Use(Agent.Key, "describe_model"), "describe_model needs \"model\""));
			CHECK(Refuses(Use(Agent.Key, "search_records", {{"model", "sale.order"}, {"fields", {"name"}}, {"nonsense", 1}}), "nonsense"));
			AsSystem([&](FEnv& Env)
			{
				for (int Nth = 0; Nth < 220; ++Nth)
				{
					Base::Create(Env["sale.order"], Env.Vals({{"name", "many"}, {"partner_id", FValue::Ref(World.Partner)}, {"user_id", FValue::Ref(World.Sal)}, {"company_id", FValue::Ref(World.Company)}}));
				}
				Env.Commit();
			});
			const auto Search = [&](const FJsonDoc& Limit)
			{
				FJsonDoc Given{{"model", "sale.order"}, {"fields", {"name"}}, {"limit", Limit}};
				if (Limit.is_null())
				{
					Given.erase("limit");
				}
				return Use(Agent.Key, "search_records", Given);
			};
			CHECK_EQ(Search(nullptr)["records"].size(), size_t{20});
			CHECK_EQ(Search(1)["records"].size(), size_t{1});
			CHECK_EQ(Search(200)["records"].size(), size_t{200});
			CHECK(Refuses(Search(0), "goes from 1 to 200") && Refuses(Search(201), "goes from 1 to 200"));
			// Of the type it says, and nothing it does not take: one tool never passes for another.
			CHECK(Refuses(Search("all"), "\"limit\" is of type integer"));
			CHECK(Refuses(Use(Agent.Key, "create_record", {{"model", "sale.order"}, {"values", FJsonDoc::array({FJsonDoc::object()})}}), "\"values\" is of type object"));
			CHECK(Refuses(Use(Agent.Key, "change_records", {{"model", "sale.order"}, {"ids", {"a long text"}}, {"values", FJsonDoc::object()}}), "\"ids\" is of type array of integer"));
			CHECK(Refuses(Use(Agent.Key, "change_records", {{"model", "sale.order"}, {"ids", {World.Own}}, {"values", FJsonDoc::object()}, {"method", "confirm"}}), "\"method\" is not something change_records takes"));
			CHECK(Refuses(Use(Agent.Key, "list_models", {{"model", "sale.order"}}), "is not something list_models takes"));
			CHECK(Refuses(Use(Agent.Key, "describe_model", {{"model", 5}}), "\"model\" is of type string"));
			CHECK(Refuses(Use(Agent.Key, "describe_model", {{"model", FJsonDoc::object()}}), "\"model\" is of type string"));
			CHECK(Refuses(Use(Agent.Key, "create_record", {{"model", "sale.order"}, {"values", "name"}}), "\"values\" is of type object"));
			CHECK(Refuses(Use(Agent.Key, "create_record", {{"model", "sale.order"}, {"values", 5}}), "\"values\" is of type object"));
			CHECK(Refuses(Use(Agent.Key, "delete_records", {{"model", "sale.order"}, {"ids", World.Own}}), "\"ids\" is of type array of integer"));
			CHECK(Refuses(Use(Agent.Key, "no_such_tool"), "there is no tool 'no_such_tool' for you"));
			CHECK(Refuses(Use(Agent.Key, "list_models", FJsonDoc::array({1})), "\"arguments\" is an object"));
			// A list has the fewest items its schema says, and one is enough.
			CHECK(Refuses(Use(Agent.Key, "search_records", {{"model", "sale.order"}, {"fields", FJsonDoc::array()}}), "\"fields\" needs 1 or more items"));
			CHECK(Refuses(Use(Agent.Key, "read_records", {{"model", "sale.order"}, {"ids", {World.Own}}, {"fields", FJsonDoc::array()}}), "\"fields\" needs 1 or more items"));
			CHECK(Refuses(Use(Agent.Key, "read_records", {{"model", "sale.order"}, {"ids", FJsonDoc::array()}, {"fields", {"name"}}}), "\"ids\" needs 1 or more items"));
			CHECK(Refuses(Use(Agent.Key, "delete_records", {{"model", "sale.order"}, {"ids", FJsonDoc::array()}}), "\"ids\" needs 1 or more items"));
			CHECK(!Use(Agent.Key, "search_records", {{"model", "sale.order"}, {"fields", {"name"}}}).is_string());
			CHECK(!Use(Agent.Key, "read_records", {{"model", "sale.order"}, {"ids", {World.Own}}, {"fields", {"name"}}}).is_string());
			FJsonDoc Ids = FJsonDoc::array();
			for (int Nth = 0; Nth < 201; ++Nth)
			{
				Ids.push_back(World.Own);
			}
			CHECK(Refuses(Use(Agent.Key, "read_records", {{"model", "sale.order"}, {"ids", Ids}, {"fields", {"name"}}}), "at most 200 ids"));
			Ids.erase(Ids.begin());
			CHECK(!Use(Agent.Key, "read_records", {{"model", "sale.order"}, {"ids", Ids}, {"fields", {"name"}}}).is_string());
			const FJsonDoc Order = Use(Agent.Key, "describe_model", {{"model", "sale.order"}});
			CHECK(Has(Order["methods"].dump(), "\"confirm\"") && !Has(Order["methods"].dump(), "\"_"));
			CHECK_EQ(Use(Made(LogIn("sal", SalPw), SalPw, FJsonDoc::array({Tick("sale")})).Key, "describe_model", {{"model", "sale.order"}})["methods"], FJsonDoc::array());
		});

		Run("agents: what it did is written down with it, what it was refused as well, and only its person reads it", []
		{
			const FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const FMadeAgent Agent = Made(Sal, SalPw, FJsonDoc::array({Tick("sale", true, true)}));
			const std::string Own = std::to_string(World.Own);
			CHECK_EQ(DidOf(Sal, Agent.Id), FStrings{});
			for (int Nth = 0; Nth < 3; ++Nth)
			{
				Use(Agent.Key, "search_records", {{"model", "sale.order"}, {"fields", {"name"}}});
			}
			Use(Agent.Key, "read_records", {{"model", "sale.order"}, {"ids", {World.Own}}, {"fields", {"name"}}});
			Use(Agent.Key, "change_records", {{"model", "sale.order"}, {"ids", {World.Own}}, {"values", {{"name", "a secret value"}}}});
			Use(Agent.Key, "change_records", {{"model", "sale.order"}, {"ids", {World.Own}}, {"values", {{"name", "a secret value"}}}});
			Use(Agent.Key, "delete_records", {{"model", "sale.order"}, {"ids", {World.Own}}});
			Use(Agent.Key, "delete_records", {{"model", "sale.order"}, {"ids", {World.Own}}});
			Use(Agent.Key, "call_method", {{"model", "sale.order"}, {"ids", {World.Own}}, {"method", "total"}});
			const st_id New = Use(Agent.Key, "create_record", {{"model", "sale.order.line"}, {"values", {{"name", "new"}, {"order_id", World.Own}, {"price", 2.0}}}})["id"];
			const FStrings Did = DidOf(Sal, Agent.Id);
			CHECK_EQ(Did, (FStrings{"create_record sale.order.line [" + std::to_string(New) + "] name, order_id, price 1x1", "call_method sale.order [" + Own + "] total 1x1", "refused delete_records sale.order [" + Own + "]  2x2", "change_records sale.order [" + Own + "] name 1x1", "change_records sale.order [" + Own + "] name 1x1", "read_records sale.order []  1x1", "search_records sale.order []  3x3"}));
			CHECK(!Has(AskAs(Sal, "POST", "/api/session/agents/did", {{"id", Agent.Id}}).Body.dump(), "secret value"));
			CHECK_EQ(AskAs(Eva, "POST", "/api/session/agents/did", {{"id", Agent.Id}}).Body, FJsonDoc::array());
			const FJsonDoc Listed = AskAs(Sal, "GET", "/api/session/agents").Body.at("agents").at(0);
			CHECK(Listed["last_used"].is_string() && Listed["stopped"].is_null() && Listed["expiration_date"].is_null());
		});

		Run("agents: of what is no longer there for its person the list names what was changed, not what was looked at", []
		{
			const FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const FMadeAgent Agent = Made(Sal, SalPw, FJsonDoc::array({Tick("sale", true)}));
			Use(Agent.Key, "search_records", {{"model", "sale.order"}, {"fields", {"name"}}});
			Use(Agent.Key, "change_records", {{"model", "sale.order"}, {"ids", {World.Own}}, {"values", {{"name", "x"}}}});
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"group_ids", FValue::Ids({Env.Ref("base.group_user").Id()})}}));
				Env.Commit();
			});
			CHECK_EQ(DidOf(Sal, Agent.Id), (FStrings{"change_records sale.order [" + std::to_string(World.Own) + "] name 1x1", "search_records  []  1x1"}));
		});

		Run("agents: nothing it sends fills, forges or empties the list of what it did", []
		{
			const FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const FMadeAgent Agent = Made(Sal, SalPw, FJsonDoc::array({Tick("sale", true)}));
			const std::string Own = std::to_string(World.Own);
			const auto Change = [&](const FJsonDoc& Values)
			{ return Use(Agent.Key, "change_records", {{"model", "sale.order"}, {"ids", {World.Own}}, {"values", Values}}); };
			CHECK(!Change({{"name", "harm"}}).is_string());
			// Looks of one kind are one line a day, whatever comes between them, and stand beside the changes.
			for (int Nth = 0; Nth < 3; ++Nth)
			{
				Use(Agent.Key, "list_models");
				Use(Agent.Key, "describe_model", {{"model", "sale.order"}});
			}
			CHECK_EQ(DidOf(Sal, Agent.Id), (FStrings{"describe_model sale.order []  0x3", "list_models  []  0x3", "change_records sale.order [" + Own + "] name 1x1"}));
			// Tomorrow's look is a line of its own.
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Rows = Base::Search(Env["res.users.agent.deed"], FDomain{{.Field = "tool", .OperatorCode = ST_EQ, .Value = "list_models"}});
				PutRaw("res_users_agent_deed", Rows.Id(), "create_date", FValue(FDatetimeValue{FDatetimeValue::Now().Micros - (int64_t{24} * 3600 * 1000000)}));
			});
			Use(Agent.Key, "list_models");
			CHECK_EQ(DidOf(Sal, Agent.Id).front(), std::string("list_models  []  0x1"));
			// A refusal is written down, whatever was sent with it, and of that only names there are and numbers.
			CHECK(Use(Agent.Key, "delete_records", {{"model", "sale.order"}, {"ids", {World.Own}}}).is_string()); // not ticked
			CHECK_EQ(DidOf(Sal, Agent.Id).front(), "refused delete_records sale.order [" + Own + "]  1x1");
			CHECK(Use(Agent.Key, "read_records", "text").is_string());
			CHECK_EQ(DidOf(Sal, Agent.Id).front(), std::string("refused read_records  []  0x1"));
			CHECK(Change({{"name", "x"}, {std::string("nul\0", 4), 1}, {"\xC3\xA9 \xC3\xA9", 1}}).is_string());
			CHECK_EQ(DidOf(Sal, Agent.Id).front(), "refused change_records sale.order [" + Own + "] name 1x1");
			CHECK(Use(Agent.Key, "change_records", {{"model", "sale.order"}, {"ids", {"a text", World.Other}}, {"values", {{"state", "x"}}}}).is_string());
			CHECK_EQ(DidOf(Sal, Agent.Id).front(), std::string("refused change_records sale.order []  3x2")); // what the two do not share is left out
			CHECK(Use(Agent.Key, "delete_records", {{"model", "sale.order"}, {"ids", "a text"}}).is_string());
			CHECK_EQ(DidOf(Sal, Agent.Id).front(), std::string("refused delete_records sale.order []  1x2"));
			CHECK(Use(Agent.Key, "delete_records", {{"model", "sale.order.line"}, {"ids", {"a text", World.OwnLine}}}).is_string());
			CHECK_EQ(DidOf(Sal, Agent.Id).front(), "refused delete_records sale.order.line [" + std::to_string(World.OwnLine) + "]  2x1"); // a text among the ids is counted, not repeated
			CHECK(Use(Agent.Key, "call_method", {{"model", "sale.order"}, {"ids", {World.Own}}, {"method", "all is well"}}).is_string());
			CHECK_EQ(DidOf(Sal, Agent.Id).front(), "refused call_method sale.order [" + Own + "]  1x1");
			// Its person is not told by it what there is that they may not see.
			for (const char* Model : {"res.groups.limit", "no.such.model"})
			{
				CHECK(Use(Agent.Key, "describe_model", {{"model", Model}}).is_string());
				CHECK(Has(DidOf(Sal, Agent.Id).front(), "refused describe_model  []"));
			}
			CHECK(Use(Agent.Key, "delete_records", {{"model", "res.groups.limit"}, {"ids", {1}}}).is_string());
			CHECK_EQ(DidOf(Sal, Agent.Id).front(), std::string("refused delete_records  [1]  1x1"));
			// The changes before those shown are asked for by the last of these.
			const FJsonDoc Shown = AskAs(Sal, "POST", "/api/session/agents/did", {{"id", Agent.Id}}).Body;
			CHECK(!Change({{"name", "more"}}).is_string());
			const FJsonDoc Newer = AskAs(Sal, "POST", "/api/session/agents/did", {{"id", Agent.Id}}).Body;
			const FJsonDoc Older = AskAs(Sal, "POST", "/api/session/agents/did", {{"id", Agent.Id}, {"before", Newer[0]["id"]}}).Body;
			CHECK(Newer.size() == Shown.size() + 1 && Older.size() == 1 && Older[0]["id"] == Shown.back()["id"]);
		});

		Run("agents: what is not ticked is not reached by a tree, a related field or a contact either", []
		{
			const FLoginWorld World;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const FMadeAgent Sale = Made(Admin, AdminPw, FJsonDoc::array({Tick("sale", true)}));
			const FMadeAgent Both = Made(Admin, AdminPw, FJsonDoc::array({Tick("sale"), Tick("base", true, true)}));
			const FJsonDoc Below{{"model", "sale.order"}, {"fields", {"name"}}, {"domain", FJsonDoc::array({FJsonDoc::array({"partner_id", "child_of", World.Partner})})}};
			CHECK(Refuses(Use(Sale.Key, "search_records", Below), "res.partner"));
			CHECK_EQ(Use(Both.Key, "search_records", Below)["records"].size(), size_t{2});
			const FJsonDoc Email{{"model", "sale.order"}, {"ids", {World.Own}}, {"fields", {"partner_email"}}};
			CHECK(Refuses(Use(Sale.Key, "read_records", Email), "partner_email"));
			CHECK(!Has(Use(Sale.Key, "describe_model", {{"model", "sale.order"}}).dump(), "partner_email"));
			CHECK(!Use(Both.Key, "read_records", Email).is_string());
			// A person is shown what the order says of its customer, though they may open no contact.
			AsSystem([&](FEnv& Env)
			{
				const st_id Role = Base::Create(Env["res.groups"], Env.Vals({{"name", "Orders"}})).Id();
				Base::Create(Env["ir.model.access"], Env.Vals({{"name", "orders"}, {"model_id", FValue::Ref(Env.Ref("sale.model_sale_order").Id())}, {"group_id", FValue::Ref(Role)}, {"perm_read", true}}));
				Base::Write(Env["res.partner"].Browse({World.Partner}), Env.Vals({{"email", "c@example.com"}}));
				Base::Write(Env["res.users"].Browse({World.Nia}), Env.Vals({{"group_ids", FValue::Ids({Role})}}));
				Env.Commit();
			});
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			CHECK_EQ(AskAs(Nia, "POST", "/api/models/res.partner/search", {{"fields", {"name"}}}).Status, 404);
			CHECK_EQ(AskAs(Nia, "POST", "/api/models/sale.order/read", {{"ids", {World.Own}}, {"fields", {"partner_email"}}}).Body.at("records").at(0).at("partner_email"), "c@example.com");
			CHECK(!Has(Use(Both.Key, "describe_model", {{"model", "sale.order"}}).dump(), "\"apps\"")); // the administrator's agent is not told of apps
			// The contact of a company or a user stays as it is; another one does not.
			st_id Company = 0;
			st_id User = 0;
			AsSystem([&](FEnv& Env)
			{
				Company = Env["res.company"].Browse({World.Company}).Related("partner_id").Id();
				User = Env["res.users"].Browse({World.Nia}).Related("partner_id").Id();
			});
			for (const st_id Contact : {Company, User})
			{
				CHECK(Refuses(Use(Both.Key, "change_records", {{"model", "res.partner"}, {"ids", {World.Partner, Contact}}, {"values", {{"name", "x"}}}}), "is not changed by an AI agent"));
				CHECK(Refuses(Use(Both.Key, "delete_records", {{"model", "res.partner"}, {"ids", {Contact}}}), "is not changed by an AI agent"));
				CHECK(!Use(Both.Key, "read_records", {{"model", "res.partner"}, {"ids", {Contact}}, {"fields", {"name"}}}).is_string());
			}
			CHECK(!Use(Both.Key, "change_records", {{"model", "res.partner"}, {"ids", {World.Partner}}, {"values", {{"name", "x"}}}}).is_string());
			// Nothing of a call is saved before all of it is, with the line that says so.
			const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
			Core::Owner(Handle.get())->Who.Agent = std::make_shared<Core::FAgentLimits>();
			CHECK_ERROR("saved as a whole", FEnv(Handle.get()).Commit());
			// What the system does within the agent's work is the system's: a method it called may keep a company's contact in order.
			Base::Write(FEnv(Handle.get()).Sudo()["res.partner"].Browse({Company}), FEnv(Handle.get()).Vals({{"phone", "1"}}));
		});

		Run("agents: one works in every company of its person's, and is offered the kinds of records that are kept", []
		{
			const FLoginWorld World(true, {"sale", "tdoc"});
			MultiCompany(true);
			AsSystem([&](FEnv& Env)
			{
				const st_id West = Base::Create(Env["res.company"], Env.Vals({{"name", "West"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"company_ids", FValue::Ids({World.Company, West})}}));
				Base::Create(Env["sale.order"], Env.Vals({{"name", "O-west"}, {"partner_id", FValue::Ref(World.Partner)}, {"user_id", FValue::Ref(World.Sal)}, {"company_id", FValue::Ref(West)}}));
				Env.Commit();
			});
			const FMadeAgent Agent = Made(LogIn("sal", SalPw), SalPw, FJsonDoc::array({Tick("sale")}));
			const std::string Orders = Use(Agent.Key, "search_records", {{"model", "sale.order"}, {"fields", {"name"}}}).dump();
			CHECK(Has(Orders, "O-own") && Has(Orders, "O-west"));
			const auto Offered = Core::Auth::Agents::AppsFor(2);
			const auto Holds = [&](const char* App)
			{
				std::vector<std::string> Out = Offered.at(App);
				std::ranges::stable_sort(Out);
				return Out;
			};
			CHECK_EQ(Holds("base"), (FStrings{"Companies", "Contact", "Currency", "Currency Rate"}));
			CHECK_EQ(Holds("tdoc"), (FStrings{"Document", "Document Line", "t.mixed"}));
			CHECK_EQ(Holds("sale"), (FStrings{"Credit limit of a customer in a company", "Pricelist", "Pricelist of a customer in a company", "Pricelist rule", "Sales order", "Sales order line"}));
		});

		Run("agents: stopped, it is over at once, and what it was doing is not kept", []
		{
			const FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const auto Stops = [](const Server::FHeaders& Who, st_id Agent)
			{ return AskAs(Who, "POST", "/api/session/agents/stop", {{"id", Agent}}).Status; };
			const FMadeAgent First = Made(Sal, SalPw, FJsonDoc::array({Tick("sale", true, true)}));
			const FMadeAgent Second = Made(Sal, SalPw, FJsonDoc::array({Tick("sale", true, true)}));
			CHECK_EQ(Stops(Nia, First.Id), 404);
			CHECK_EQ(Stops(Nia, 987654), 404);
			CHECK_EQ(Stops(Eva, 987654), 404);
			CHECK_EQ(Send(First.Key, "ping").Status, 200);
			CHECK_EQ(Stops(Sal, First.Id), 200);
			CHECK_EQ(Send(First.Key, "ping").Status, 401);
			CHECK_EQ(Send(Second.Key, "ping").Status, 200);
			CHECK_EQ(Stops(Sal, First.Id), 200);  // again: it stays as it is
			CHECK_EQ(Stops(Eva, Second.Id), 200); // who manages users stops anyone's
			CHECK_EQ(Send(Second.Key, "ping").Status, 401);
			AsSystem([&](FEnv& Env) // written down once for each, also when one was stopped twice
			{ CHECK_EQ(Base::SearchCount(Env["res.users.history"], FDomain{{"user_id", ST_EQ, FValue::Ref(World.Sal)}, {"what", ST_EQ, "agent_stopped"}}), int64_t{2}); });
			// The running ones come first, and the stopped ones stay, with what they did.
			const FMadeAgent Third = Made(Sal, SalPw, FJsonDoc::array({Tick("sale", true, true)}));
			const FJsonDoc Listed = AskAs(Sal, "GET", "/api/session/agents").Body.at("agents");
			CHECK(Listed.size() == 3 && Listed[0]["id"] == Third.Id && Listed[0]["stopped"].is_null() && Listed[1]["stopped"].is_string());
			CHECK_EQ(AskAs(Eva, "POST", "/api/session/agents/of", {{"id", World.Sal}}).Body.at("agents"), Listed);
			const FMadeAgent Newest = Made(Sal, SalPw, FJsonDoc::array({Tick("sale")}));
			CHECK_EQ(Stops(Sal, Newest.Id), 200);
			const FJsonDoc Again = AskAs(Sal, "GET", "/api/session/agents").Body.at("agents");
			CHECK(Again.size() == 4 && Again[0]["id"] == Third.Id && Again[1]["id"] == Newest.Id); // though a newer one was stopped
			CHECK_EQ(AskAs(Nia, "POST", "/api/session/agents/of", {{"id", World.Sal}}).Status, 403);
			// Stopped, or given other ticks, between its request and its end.
			namespace Agents = Core::Auth::Agents;
			const Agents::FDeed Deed{.Tool = "change_records", .Model = "sale.order", .Ids = "1", .Fields = "name", .Records = 1, .Times = 1, .bRefused = false, .At = 0};
			const auto Ends = [&](const FMadeAgent& One, const std::function<void()>& Meanwhile)
			{
				const Core::Auth::FWho Who = Agents::ByKey(std::string_view(One.Key.at(0).second).substr(7));
				CHECK_EQ(Who.Uid, World.Sal);
				Meanwhile();
				AsSystem([&](FEnv& Env)
				{ CHECK_ACCESS("nothing of this was done", Agents::NoteDeed(Env, *Who.Agent, Deed)); });
				CHECK_ACCESS("nothing of this was done", Agents::NoteLook(*Who.Agent, {"read_records", "sale.order", "", "", 1, 1, false, 0}));
				Agents::NoteLook(*Who.Agent, {.Tool = "read_records", .Model = "sale.order", .Ids = "", .Fields = "", .Records = 1, .Times = 1, .bRefused = true, .At = 0}); // a refusal is
				CHECK_EQ(DidOf(Sal, One.Id), FStrings{"refused read_records sale.order []  1x1"});
			};
			Ends(Third, [&]
			{ CHECK_EQ(Stops(Sal, Third.Id), 200); });
			const FMadeAgent Fourth = Made(Sal, SalPw, FJsonDoc::array({Tick("sale", true, true)}));
			Ends(Fourth, [&]
			{ CHECK_EQ(AskAs(Sal, "POST", "/api/session/agents/change", {{"id", Fourth.Id}, {"password", SalPw}, {"apps", FJsonDoc::array({Tick("sale")})}}).Status, 200); });
			// Stopping waits for what is being saved: after it nothing more comes.
			const FMadeAgent Fifth = Made(Sal, SalPw, FJsonDoc::array({Tick("sale", true, true)}));
			const Core::Auth::FWho Who = Agents::ByKey(std::string_view(Fifth.Key.at(0).second).substr(7));
			std::atomic<bool> bSaved = false;
			std::thread Stopper;
			AsSystem([&](FEnv& Env)
			{
				Agents::NoteDeed(Env, *Who.Agent, Deed);
				Stopper = std::thread([&]
				{
					CHECK(Agents::Stop(World.Sal, Fifth.Id, false));
					CHECK(bSaved);
				});
				std::this_thread::sleep_for(std::chrono::milliseconds(200));
				bSaved = true;
				Env.Commit();
			});
			Stopper.join();
			CHECK_EQ(DidOf(Sal, Fifth.Id).size(), size_t{1});
		});

		Run("agents: making one takes the password, a name and something to touch that is there for the person", []
		{
			const FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const auto Try = [&](const char* Field, const FJsonDoc& Value)
			{
				FJsonDoc Given{{"name", "Helper"}, {"password", SalPw}, {"apps", FJsonDoc::array({Tick("sale")})}};
				Given[Field] = Value;
				return AskAs(Sal, "POST", "/api/session/agents", Given);
			};
			const FJsonDoc Offered = AskAs(Sal, "GET", "/api/session/agents").Body;
			CHECK_EQ(Offered["agents"], FJsonDoc::array());
			FStrings Apps;
			for (const FJsonDoc& One : Offered["apps"])
			{
				Apps.push_back(One["app"]);
			}
			CHECK_EQ(Apps, (FStrings{"base", "contacts", "mail", "sale", "stock"}));
			CHECK_EQ(Offered["apps"][1]["holds"], FJsonDoc::array({"Contact tag"}));
			CHECK_EQ(AskAs(Nia, "GET", "/api/session/agents").Body.at("apps"), FJsonDoc::array()); // who may touch nothing is not told what there is
			CHECK_EQ(CodeOf(Try("password", "wrong")), std::string("wrong_password"));
			CHECK(Has(Try("name", "").Error(), "give the agent a name"));
			CHECK(Has(Try("expiration", "2001-01-01 00:00:00").Error(), "still to come"));
			CHECK(Has(Try("expiration", "soon").Error(), "still to come"));
			for (const FJsonDoc& Names : {FJsonDoc(nullptr), FJsonDoc("sale"), FJsonDoc::array()})
			{
				CHECK(Has(Try("apps", Names).Error(), "say what it may touch"));
			}
			for (const FJsonDoc& Names : {FJsonDoc::array({Tick("project")}), FJsonDoc::array({Tick("sale"), Tick("sale", true)}), FJsonDoc::array({Tick("sale"), "base"})})
			{
				CHECK(Has(Try("apps", Names).Error(), "names each app once"));
			}
			CHECK(Has(Try("apps", FJsonDoc::array({{{"app", "sale"}, {"change", true}}})).Error(), "at least look"));
			CHECK_EQ(AskAs(Sal, "GET", "/api/session/agents").Body.at("agents"), FJsonDoc::array());
			const FRemote Until = Try("expiration", "2037-01-31 00:00:00");
			CHECK_EQ(Until.Status, 200);
			CHECK_EQ(AskAs(Sal, "GET", "/api/session/agents").Body.at("agents").at(0).at("expiration_date"), "2037-01-31 00:00:00");
			const Server::FHeaders Key{{"Authorization", "Bearer " + Until.Body["key"].get<std::string>()}};
			CHECK_EQ(Send(Key, "ping").Status, 200);
			PutRaw("res_users_agent", Until.Body["id"].get<st_id>(), "expiration_date", FValue(FDatetimeValue{FDatetimeValue::Now().Micros - 1000000}));
			CHECK_EQ(Send(Key, "ping").Status, 401);
			// Other ticks, for one's own that runs.
			const auto Change = [&](const Server::FHeaders& Who, const char* Password, st_id Which, const FJsonDoc& Ticks)
			{ return AskAs(Who, "POST", "/api/session/agents/change", {{"id", Which}, {"password", Password}, {"apps", Ticks}}); };
			const FMadeAgent Agent = Made(Sal, SalPw, FJsonDoc::array({Tick("sale", true)}));
			CHECK_EQ(CodeOf(Change(Sal, "wrong", Agent.Id, FJsonDoc::array({Tick("base")}))), std::string("wrong_password"));
			CHECK_EQ(Change(Sal, SalPw, Agent.Id, FJsonDoc::array()).Status, 422);
			CHECK_EQ(Change(LogIn("eva", EvaPw), EvaPw, Agent.Id, FJsonDoc::array({Tick("base")})).Status, 404);
			CHECK_EQ(Change(Sal, SalPw, Until.Body["id"].get<st_id>(), FJsonDoc::array({Tick("base")})).Status, 404);
			CHECK_EQ(Change(Sal, SalPw, 999999999, FJsonDoc::array({Tick("base")})).Status, 404); // none such: as another's, the password right
			CHECK_EQ(ModelsOf(Agent.Key), (FStrings{"product.pricelist", "product.pricelist.item", "sale.order", "sale.order.activity", "sale.order.discount", "sale.order.line", "sale.order.message"}));
			CHECK_EQ(Change(Sal, SalPw, Agent.Id, FJsonDoc::array({Tick("base")})).Status, 200);
			CHECK(Has(Use(Agent.Key, "list_models").dump(), "res.partner") && !Has(Use(Agent.Key, "list_models").dump(), "sale.order"));
			for (const char* Route : {"change", "stop", "did"})
			{
				CHECK_EQ(AskAs(Sal, "POST", std::string("/api/session/agents/") + Route, {{"id", "x"}, {"password", SalPw}, {"apps", FJsonDoc::array({Tick("sale")})}}).Status, 422);
			}
			// Written down for who reads how this person logs in, and so many at once.
			std::string Lately;
			const FRemote Login = AskAs(Sal, "GET", "/api/session/twofactor");
			for (const FJsonDoc& One : Login.Body["lately"])
			{
				Lately += One["what"].get<std::string>() + " ";
			}
			CHECK_EQ(Lately, std::string("agent_changed agent_made agent_made "));
			for (size_t Nth = 1; Nth < Core::Auth::Agents::MostAgents - 1; ++Nth)
			{
				Made(Sal, SalPw, FJsonDoc::array({Tick("sale")}));
			}
			CHECK_EQ(Try("name", "the twentieth").Status, 200); // one is over, which does not count
			const FJsonDoc Before = AskAs(Sal, "GET", "/api/session/agents").Body.at("agents");
			CHECK_EQ(CodeOf(Try("name", "one too many")), std::string("too_many_agents"));
			CHECK_EQ(AskAs(Sal, "GET", "/api/session/agents").Body.at("agents"), Before);
		});

		Run("agents: an app that is taken away takes its tick along, and what was done there stays written down", []
		{
			const FLoginWorld World;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const FMadeAgent Agent = Made(Admin, AdminPw, FJsonDoc::array({Tick("base"), Tick("sale", true, true)}));
			CHECK(Use(Agent.Key, "change_records", {{"model", "sale.order"}, {"ids", {World.Own}}, {"values", {{"name", "by the agent"}}}}).is_object());
			const FStrings Did = DidOf(Admin, Agent.Id);
			CHECK(Did.size() == 1 && Has(Did.at(0), "sale.order"));
			std::string Why;
			CHECK(Host::Uninstall("thide", Why) && Host::Uninstall("sale", Why));
			CHECK_EQ(DidOf(LogIn("admin", AdminPw), Agent.Id), Did);
			CHECK(Install({"sale"})); // what is installed by that name later was ticked by nobody
			const std::string Models = Use(Agent.Key, "list_models").dump();
			CHECK(Has(Models, "res.partner") && !Has(Models, "sale.order"));
			// Taken away while the password of a change waited: it is not ticked by that either.
			const Server::FHeaders Again = LogIn("admin", AdminPw);
			const auto Change = [&](const char* Password)
			{ return AskAs(Again, "POST", "/api/session/agents/change", {{"id", Agent.Id}, {"password", Password}, {"apps", FJsonDoc::array({Tick("base"), Tick("sale", true)})}}).Status; };
			double Time = 0;
			bool bGone = false;
			Core::Auth::Slowdown().SetClock([&]() noexcept
			{ return Time; }, [&](double Wait)
			{
				Time += Wait;
				bGone = Host::Uninstall("sale", Why);
			});
			CHECK_EQ(Change("a guess"), 422);
			CHECK_EQ(Change(AdminPw), 200);
			CHECK(bGone && Install({"sale"}));
			const std::string After = Use(Agent.Key, "list_models").dump();
			CHECK(Has(After, "res.partner") && !Has(After, "sale.order"));
		});
	}
} // namespace

extern const FArea LoginAgentTests;
constinit const FArea LoginAgentTests("agents", {}, AgentTests);
