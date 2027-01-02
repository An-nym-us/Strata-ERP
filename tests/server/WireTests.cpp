// What a logged-in user cannot do, reach or learn of over the wire.
#include "Strata/Sdk.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "base/models/ir_filters.h"
#include "worlds/LoginWorld.h"
#include "worlds/RunningAddresses.h"

#include "basics/WorkMeasure.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;

// Links the wire tests try: a list of orders, some of them hidden by the rules, and a link to a model no installed app defines.
STRATA_STATIC_APP(AppTlink, "tlink", "1.0", "")
{
	App.Extend("res.partner").Field("t_order_ids", Many2many("sale.order"));
}

namespace
{
	void WireTests()
	{
		Run("logins: over the wire a user cannot raise themselves, say they are someone else, link to or learn of hidden records, or reach a secret field (A6, A7, B8, B9, B18)", [&]
		{
			FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			CHECK(!Sal.empty() && !Nia.empty() && !Eva.empty() && !Admin.empty());
			st_id System = 0;
			AsSystem([&](FEnv& Env)
			{ System = Env.Ref("base.group_system").Id(); });

			// A6: no way up.
			CHECK_EQ(On(Sal, "res.users", "write", ParseJsonWithIds(R"({"ids": [#], "values": {"group_ids": {"add": [#]}}})", {World.Sal, System})).Status, 400); // roles are not his to read: for him the field is not there
			CHECK_EQ(On(Sal, "res.users", "write", ParseJsonWithIds(R"({"ids": [#], "values": {"password": "mine now, all of it"}})", {World.Sal})).Status, 400);
			CHECK_EQ(On(Admin, "res.users", "write", ParseJsonWithIds(R"({"ids": [#], "values": {"password": "admin says so"}})", {World.Sal})).Status, 400); // not by this road, for anyone
			CHECK_EQ(On(Sal, "res.groups", "create", ParseJson(R"({"values": {"name": "Mine"}})")).Status, 404);
			CHECK_EQ(On(Sal, "ir.model.access", "create", ParseJson(R"({"values": {"name": "mine"}})")).Status, 404);
			CHECK_EQ(On(Sal, "ir.rule", "write", ParseJson(R"({"ids": [1], "values": {"name": "mine"}})")).Status, 404);
			CHECK(Has(On(Admin, "ir.rule", "write", ParseJson(R"({"ids": [1], "values": {"name": "mine"}})")).Error(), "declared by apps")); // nobody's to change
			CHECK_EQ(On(Sal, "ir.config_parameter", "search").Status, 404);
			CHECK_EQ(On(Sal, "res.users.session", "search").Status, 404);
			CHECK_EQ(On(Sal, "res.users.apikeys", "create", ParseJsonWithIds(R"({"values": {"name": "k", "user_id": #, "index": "01234567"}})", {World.Sal})).Status, 404);
			CHECK(!LogIn("sal", SalPw).empty()); // and the password is what it was

			// A7: a request works for the user who is logged in, in a company of theirs.
			for (const char* Forged : {R"({"context": {"uid": 1}})", R"({"context": {"su": true}})", R"({"context": {"superuser": true}})", R"({"context": {"tracking_disable": true}})", R"({"context": {"company_id": 99999}})"})
			{
				CHECK_EQ(On(Sal, "sale.order", "search", ParseJson(Forged)).Status, 403);
			}
			CHECK_EQ(On(Sal, "sale.order", "search", ParseJsonWithIds(R"({"context": {"company_id": #}})", {World.Company})).Status, 200);
			CHECK(AskAs(Sal, "POST", "/api/rpc", ParseJson(R"({"jsonrpc": "2.0", "id": 1, "method": "sale.order.search", "params": {"context": {"uid": 1}}})")).Body.contains("error"));

			// Reading: sal's own order, and sam's reads as one that is not there.
			const FRemote Mine = On(Sal, "sale.order", "search_read", ParseJson(R"({"fields": ["name", "user_id"]})"));
			CHECK(Mine.Status == 200 && Mine.Body["ids"] == IdList({World.Own}) && Mine.Body["records"][0]["user_id"]["name"] == "sal");
			const FRemote Theirs = On(Sal, "sale.order", "read", ParseJsonWithIds(R"({"ids": [#]})", {World.Other}));
			const FRemote Nothing = On(Sal, "sale.order", "read", ParseJson(R"({"ids": [987654]})"));
			CHECK(Theirs.Status == 403 && Nothing.Status == 403 && Has(Theirs.Error(), "does not exist, or you may not") && Has(Nothing.Error(), "does not exist, or you may not"));

			// B8: a link is no way to a hidden record, and tells nothing about it.
			const FRemote Hidden = On(Sal, "sale.order.line", "create", ParseJsonWithIds(R"({"values": {"name": "l", "order_id": #, "price": 1.0}})", {World.Other}));
			const FRemote Missing = On(Sal, "sale.order.line", "create", ParseJson(R"({"values": {"name": "l", "order_id": 987654, "price": 1.0}})"));
			CHECK(Hidden.Status == 403 && Missing.Status == 403 && Has(Hidden.Error(), "does not exist, or you may not") && Has(Missing.Error(), "does not exist, or you may not"));
			CHECK_EQ(On(Sal, "sale.order.line", "write", ParseJsonWithIds(R"({"ids": [#], "values": {"order_id": #}})", {World.OwnLine, World.Other})).Status, 403);
			CHECK_EQ(On(Sal, "sale.order.line", "write", ParseJsonWithIds(R"({"ids": [#], "values": {"order_id": {"id": #, "name": "x"}}})", {World.OwnLine, World.Other})).Status, 403);
			for (const char* Lines : {R"([[4, #]])", R"([[6, 0, [#]]])", R"({"add": [#]})", R"([#])", R"([[1, #, {"price": 1.0}]])", R"([[2, #]])"})
			{
				const std::string Body = std::string(R"({"ids": [#], "values": {"line_ids": )") + Lines + "}}";
				CHECK_EQ(On(Sal, "sale.order", "write", ParseJsonWithIds(Body.c_str(), {World.Own, World.OtherLine})).Status, 403);
			}
			CHECK_EQ(On(Sal, "sale.order", "onchange", ParseJsonWithIds(R"({"id": #, "values": {"partner_id": #}})", {World.Own, World.Partner})).Status, 200);
			CHECK_EQ(On(Sal, "sale.order", "onchange", ParseJsonWithIds(R"({"values": {"line_ids": [[4, #]]}})", {World.OtherLine})).Status, 403);
			for (const st_id Line : {World.OtherLine, st_id{987654}})
			{ // a form is filled in from what is in its lines: a hidden one would be in its total. It reads as one that is not there
				for (const std::string& Lines : {R"([[1, #, {"order_id": )" + std::to_string(World.Own) + "}]]", std::string("[[1, #, {}]]"), std::string("[[2, #]]")})
				{
					const FRemote Answer = On(Sal, "sale.order", "onchange", ParseJsonWithIds((R"({"id": #, "values": {"line_ids": )" + Lines + "}}").c_str(), {World.Own, Line}));
					CHECK(Answer.Status == 403 && Has(Answer.Error(), "does not exist, or you may not") && !Has(Answer.Body.dump(), "777.25"));
				}
			}
			{ // taken out of the list, a hidden one is answered as one that is not there: no refusal says it was found (448)
				const auto TakenOut = [&](st_id Line)
				{ return On(Sal, "sale.order", "onchange", ParseJsonWithIds(R"({"id": #, "values": {"line_ids": [[3, #]]}})", {World.Own, Line})); };
				const FRemote OfHidden = TakenOut(World.OtherLine);
				const FRemote OfMissing = TakenOut(987654);
				CHECK(OfHidden.Status == 200 && OfMissing.Status == 200);
				CHECK_EQ(OfHidden.Body, OfMissing.Body);
				CHECK(!Has(OfHidden.Body.dump(), "777.25"));
			}
			CHECK_EQ(On(Sal, "sale.order", "onchange", ParseJsonWithIds(R"({"id": #, "values": {"line_ids": [[1, #, {"price": 2.0}]]}})", {World.Own, World.OwnLine})).Status, 200);
			AsSystem([&](FEnv& Env) { // nothing of sam's moved or went
				const FRecordset Line = Env["sale.order.line"].Browse({World.OtherLine}).Exists();
				CHECK(!Line.IsEmpty() && Line.Related("order_id").Id() == World.Other);
				CHECK_EQ(Line.Get("price").AsFloat(), 777.25);
			});
			CHECK_EQ(On(Sal, "sale.order.line", "create", ParseJsonWithIds(R"({"values": {"name": "l", "order_id": #, "price": 1.0}})", {World.Own})).Status, 200);

			// B9: an onchange is for someone who could save the form. Looking is not enough: sal may read the
			// company and not change it; lok may read a confirmed order of theirs and not change it.
			st_id Kept = 0;
			AsSystem([&](FEnv& Env)
			{
				const st_id Locked = Base::Create(Env["res.groups"], Env.Vals({{"name", "Locked"}, {"forbid_rule_ids", FValue::Ids({Env.Ref("sale.sale_order_confirmed").Id()})}})).Id();
				const st_id Lok = Base::Create(Env["res.users"], Env.Vals({{"name", "lok"},
				                                                           {"login", "lok"},
				                                                           {"password", "lok's own password"},
				                                                           {"group_ids", FValue::Ids({Env.Ref("sale.group_sale_salesman").Id(), Locked})},
				                                                           {"company_id", FValue::Ref(World.Company)},
				                                                           {"company_ids", FValue::Ids({World.Company})}}))
				                      .Id();
				Kept = Base::Create(Env["sale.order"], Env.Vals({{"name", "O-kept"}, {"partner_id", FValue::Ref(World.Partner)}, {"user_id", FValue::Ref(Lok)}, {"company_id", FValue::Ref(World.Company)}, {"state", "sale"}})).Id();
				Env.Commit();
			});
			const Server::FHeaders Lok = LogIn("lok", "lok's own password");
			CHECK_EQ(On(Sal, "res.company", "read", ParseJsonWithIds(R"({"ids": [#], "fields": ["name"]})", {World.Company})).Status, 200);
			CHECK_EQ(On(Sal, "res.company", "onchange", ParseJsonWithIds(R"({"id": #, "values": {}})", {World.Company})).Status, 403);
			CHECK_EQ(On(Lok, "sale.order", "read", ParseJsonWithIds(R"({"ids": [#], "fields": ["name"]})", {Kept})).Status, 200);
			CHECK_EQ(On(Lok, "sale.order", "onchange", ParseJsonWithIds(R"({"id": #, "values": {}})", {Kept})).Status, 403);
			CHECK_EQ(On(Sal, "sale.order", "onchange", ParseJsonWithIds(R"({"id": #, "values": {}})", {World.Other})).Status, 403);
			CHECK_EQ(On(Sal, "sale.order", "onchange", ParseJsonWithIds(R"({"id": #, "values": {}})", {World.Own})).Status, 200);
			// The same through the method itself: asked for either way, it is checked the same
			const auto CallOnchange = [&](const Server::FHeaders& Who, const char* Model, st_id Id)
			{ return On(Who, Model, "call/onchange", ParseJsonWithIds(R"({"ids": [#], "args": [{}, ""]})", {Id})).Status; };
			CHECK_EQ(CallOnchange(Sal, "res.company", World.Company), 403);
			CHECK_EQ(CallOnchange(Lok, "sale.order", Kept), 403);
			CHECK_EQ(CallOnchange(Sal, "sale.order", World.Other), 403);
			CHECK_EQ(CallOnchange(Sal, "sale.order", World.Own), 200);
			CHECK_EQ(On(Nia, "sale.order", "onchange", ParseJson(R"({"values": {}})")).Status, 404);

			// What the framework read with everything in reach is not handed on: in one transaction, a
			// change that makes the customer's total be worked out again from every order, then sam's order.
			const FRemote Batch = AskAs(Sal, "POST", "/api/rpc/atomic",
			                            ParseJsonWithIds(R"([{"jsonrpc": "2.0", "id": 1, "method": "sale.order.line.write", "params": {"ids": [#], "values": {"price": 11.0}}},
		                                   {"jsonrpc": "2.0", "id": 2, "method": "res.partner.read", "params": {"ids": [#], "fields": ["revenue"]}},
		                                   {"jsonrpc": "2.0", "id": 3, "method": "sale.order.read", "params": {"ids": [#], "fields": ["total_amount"]}}])",
			                                             {World.OwnLine, World.Partner, World.Other}));
			CHECK(Batch.Body.is_array() && Batch.Body.size() == 3 && Batch.Body[2].contains("error"));
			CHECK(!Has(Batch.Body.dump(), "777.25"));

			// B18: a secret field is never sent, searched by, sorted by, grouped by, or described. Not for the
			// administrator either. Each request is answered exactly as for a field that does not exist.
			for (const Server::FHeaders* Who : {&Sal, &Eva, &Admin})
			{
				const auto Twin = [&](const char* Model, const char* Action, const char* Body)
				{ return SameAnswer(*Who, "POST", std::string("/api/models/") + Model + "/" + Action, Body, "password", "passwerd", {World.Sal}); };
				CHECK_EQ(Twin("res.users", "read", R"({"ids": [#], "fields": ["@"]})"), 400);
				CHECK_EQ(Twin("res.users", "search", R"({"domain": [["@", "like", "$"]]})"), 400);
				CHECK_EQ(Twin("res.users", "search", R"({"order": "@"})"), 422);
				CHECK_EQ(Twin("res.users", "search_read", R"({"fields": ["login", "@"]})"), 400);
				CHECK_EQ(Twin("res.users", "read_group", R"({"groupby": ["@"], "aggregates": ["__count"]})"), 422);
				CHECK_EQ(Twin("res.users", "write", R"({"ids": [#], "values": {"@": "a new one, long enough"}})"), 400);
				{
					const int Through = Twin("sale.order", "search", R"({"domain": [["user_id.@", "like", "$"]]})");
					CHECK(Through == 400 || Through == 404); // 404 for whoever has no right on orders at all
				}
			}
			{ // the core refuses the same, whatever road a search takes
				auto Handle = Host::NewEnvAs(World.Sal);
				FEnv Env(Handle.get());
				const FRecordset All = Env["res.users"];
				CHECK_ERROR("model 'res.users' has no field 'password'", Base::Search(All, FDomain{{"password", ST_LIKE, "$"}}));
				CHECK_ERROR("model 'res.users' has no field 'password'", Base::Search(Env["sale.order"], FDomain{{"user_id.password", ST_LIKE, "$"}}));
				CHECK_ERROR("model 'res.users' has no field 'password' to order by", Base::Search(All, FDomain().OrderBy("password")));
				CHECK_ERROR("model 'res.users' has no field 'password'", All.ReadGroup(FDomain(), {"password"}, {"__count"}));
				CHECK(!Base::Search(All.Sudo(), FDomain{{"password", ST_LIKE, "$argon2id$"}}).IsEmpty()); // the framework's own lookups go on
			}
			const FRemote Users = On(Admin, "res.users", "search_read");
			CHECK_EQ(Users.Error(), std::string());
			CHECK(Users.Status == 200 && Users.Body["records"].size() >= 5);
			CHECK(!Has(Users.Body.dump(), "argon2") && !Has(Users.Body.dump(), "\"password\"") && Has(Users.Body.dump(), "\"login\""));
			const FRemote One = On(Admin, "res.users", "read", ParseJsonWithIds(R"({"ids": [#]})", {World.Sal})); // every field: every one that may be sent
			CHECK(One.Status == 200 && One.Body["records"].size() == 1 && One.Body["records"][0]["login"] == "sal");
			CHECK(!Has(One.Body.dump(), "argon2") && !Has(One.Body.dump(), "\"password\""));
			const FRemote Described = On(Admin, "res.users", "fields_get");
			CHECK(Described.Status == 200 && !Has(Described.Body.dump(), "\"password\"") && Has(Described.Body.dump(), "\"login\""));
			CHECK(!Has(AskAs(Admin, "GET", "/api/models/res.users").Body.dump(), "\"password\""));
			const FRemote Sessions = On(Admin, "res.users.session", "search_read");
			CHECK_EQ(Sessions.Error(), std::string());
			CHECK(Sessions.Status == 200 && Sessions.Body["records"].size() >= 4 && !Has(Sessions.Body.dump(), "token_hash"));
			CHECK_EQ(On(Admin, "res.users.session", "search", ParseJson(R"({"domain": [["token_hash", "like", "a"]]})")).Status, 400);
			CHECK_EQ(On(Admin, "res.users.apikeys", "search", ParseJson(R"({"domain": [["key", "like", "$"]]})")).Status, 400);
			CHECK_EQ(On(Admin, "res.users", "default_get").Status, 200);

			// Screens are for whoever may read the model.
			const FRemote Views = On(Sal, "sale.order", "get_views");
			CHECK(Views.Status == 200 && Views.Body["views"].contains("form"));
			CHECK_EQ(AskAs(Sal, "GET", "/api/menus").Status, 200);
			CHECK_EQ(On(Nia, "sale.order", "get_views").Status, 404);
			CHECK_EQ(On(Sal, "ir.ui.view", "search").Status, 404);

			// A first password is given by someone who manages users, who gives their own again.
			const char* Give = "/api/session/password/give";
			CHECK_EQ(AskAs(Sal, "POST", Give, ParseJsonWithIds(R"({"id": #, "new": "sam's first password", "password": "sal's own password"})", {World.Sam})).Status, 403);
			CHECK_EQ(AskAs(Eva, "POST", Give, ParseJsonWithIds(R"({"id": #, "new": "sam's first password", "password": "not eva's"})", {World.Sam})).Status, 422);
			CHECK_EQ(AskAs(Eva, "POST", Give, ParseJsonWithIds(R"({"id": #, "new": "short", "password": "eva's own password"})", {World.Sam})).Status, 422);
			CHECK_EQ(AskAs(Eva, "POST", Give, ParseJson(R"({"id": 1, "new": "for the system itself", "password": "eva's own password"})")).Status, 422);
			CHECK_EQ(AskAs(Eva, "POST", Give, ParseJsonWithIds(R"({"id": #, "new": "sam's first password", "password": "eva's own password"})", {World.Sam})).Status, 200);
			const Server::FReply Sam = In("sam", "sam's first password");
			CHECK(Sam.Status == 200 && JsonOf(Sam).at("must_change_password") == true);
			CHECK_EQ(AskAs(With(CookieSet(Sam, "session_id")), "GET", "/api").Status, 403);
		});

		Run("logins: a list of links takes only records the user may read", [&]
		{
			FLoginWorld World(true, {"sale", "thide", "tlink"});
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const auto Write = [&](const FJsonDoc& Values)
			{ return On(Sal, "res.partner", "write", {{"ids", {World.Partner}}, {"values", Values}}); };
			CHECK_EQ(Write({{"t_order_ids", FJsonDoc::array()}}).Status, 200);
			CHECK_EQ(Write({{"t_order_ids", {{"add", FJsonDoc::array()}}}}).Status, 200);
			for (const FJsonDoc& Some : {FJsonDoc{{"add", FJsonDoc::array({World.Other})}}, FJsonDoc::array({World.Other}), FJsonDoc::array({FJsonDoc::array({4, World.Other})})})
			{
				CHECK_EQ(Write({{"t_order_ids", Some}}).Status, 403);
			}
			CHECK_EQ(Write({{"t_order_ids", {{"add", FJsonDoc::array({World.Own})}}}}).Status, 200);
			for (const int Nothing : {0, -1})
			{
				CHECK_EQ(Write({{"t_job", Nothing}}).Status, 200); // links to none: no record to be allowed to read
			}
			AsSystem([&](FEnv& Env)
			{ CHECK(Env["res.partner"].Browse({World.Partner}).Related("t_order_ids").Ids() == std::vector<st_id>{World.Own}); });
		});

		Run("hidden: what is not there for a user is answered as what does not exist: models, menus, actions, fields and views (H1, H2, H3)", [&]
		{
			FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const auto Names = [](const FJsonDoc& List, const char* Key = "name")
			{
				std::set<std::string> Out;
				for (const FJsonDoc& One : List)
				{
					Out.insert(One.value(Key, std::string()));
				}
				return Out;
			};
			const auto ModelsOf = [&](const Server::FHeaders& Who)
			{ return Names(AskAs(Who, "GET", "/api/models").Body, "model"); };
			const auto On1 = [](const char* Action)
			{ return std::string("/api/models/@/") + Action; };

			// H2, models. Nia holds no role: orders are not there for her. Sal sells: settings are not there for him.
			for (const char* Action : {"search", "read", "search_read", "get_views", "onchange", "create", "fields_get"})
			{
				CHECK_EQ(SameAnswer(Nia, "POST", On1(Action), "{}", "sale.order", "sale.ordex"), 404);
				CHECK_EQ(SameAnswer(Sal, "POST", On1(Action), "{}", "ir.config_parameter", "ir.config_paramete"), 404);
			}
			CHECK_EQ(SameAnswer(Nia, "GET", "/api/models/@", "", "sale.order", "sale.ordex"), 404);
			// The tables that say what exists and who may use it are not an ordinary user's to read.
			for (const char* Table : {"ir.model", "ir.model.access", "ir.rule", "res.groups", "ir.ui.menu", "ir.actions.act_window", "ir.ui.view", "ir.model.data"})
			{
				CHECK_EQ(SameAnswer(Sal, "POST", On1("search_read"), "{}", Table, "no.such.table"), 404);
			}
			CHECK_EQ(On(Eva, "res.groups", "search").Status, 200); // whoever manages users reads roles
			CHECK(ModelsOf(Sal).contains("sale.order") && !ModelsOf(Sal).contains("ir.config_parameter") && !ModelsOf(Sal).contains("ir.model") && !ModelsOf(Sal).contains("res.groups"));
			CHECK(!ModelsOf(Nia).contains("sale.order") && !ModelsOf(Eva).contains("sale.order") && ModelsOf(Eva).contains("res.groups"));
			CHECK(ModelsOf(Admin).contains("ir.config_parameter") && ModelsOf(Admin).contains("sale.order"));
			// Allowed something on a model, a user is told plainly what they may not do with it: nothing is given away.
			const FRemote NoDelete = On(Sal, "sale.order", "unlink", ParseJsonWithIds(R"({"ids": [#]})", {World.Own}));
			CHECK(NoDelete.Status == 403 && Has(NoDelete.Error(), "you may not unlink"));

			// Which apps there are is the administrators' to know: the list, the names in the server's card, and which app gave a field or a method.
			CHECK_EQ(SameAnswer(Sal, "GET", "/api/@", "", "apps", "appz"), 404);
			CHECK_EQ(AskAs(Admin, "GET", "/api/apps").Status, 200);
			CHECK_EQ(AskAs(Sal, "POST", "/api/apps", ParseJson(R"({"context": {"lang": "fr"}})")).Status, 404);
			const auto SaleSays = [](const FJsonDoc& Apps)
			{
				const auto Found = std::ranges::find_if(Apps, [](const FJsonDoc& App)
				{ return App["name"] == "sale"; });
				return Found == Apps.end() ? std::string() : (*Found)["summary"].get<std::string>();
			};
			CHECK_EQ(SaleSays(AskAs(Admin, "GET", "/api/apps").Body), std::string("Sales orders, their deliveries and customer credit"));
			AddFrench("app.sale,summary", "Sales orders, their deliveries and customer credit", "Commandes clients, leurs livraisons et crédit client");
			CHECK_EQ(SaleSays(AskAs(Admin, "POST", "/api/apps", ParseJson(R"({"context": {"lang": "fr"}})")).Body), std::string("Commandes clients, leurs livraisons et crédit client"));
			CHECK_EQ(SaleSays(AskAs(Admin, "POST", "/api/apps", ParseJson(R"({"context": {"lang": "fr_BE"}})")).Body), std::string("Commandes clients, leurs livraisons et crédit client"));
			CHECK_EQ(SaleSays(AskAs(Admin, "POST", "/api/apps", ParseJson(R"({"context": {"lang": "fr_BELGIUM"}})")).Body), std::string("Sales orders, their deliveries and customer credit")); // no language, so none asked for (475)
			CHECK_EQ(SaleSays(AskAs(Admin, "POST", "/api/apps/look", ParseJson(R"({"context": {"lang": "fr"}})")).Body.at("apps")), std::string("Commandes clients, leurs livraisons et crédit client"));
			CHECK(!AskAs(Sal, "GET", "/api").Body.contains("installed") && AskAs(Sal, "GET", "/api").Body.contains("languages") && AskAs(Admin, "GET", "/api").Body.contains("installed"));
			CHECK(!Has(AskAs(Sal, "GET", "/api/models/res.partner").Body.dump(), "\"apps\"") && Has(AskAs(Admin, "GET", "/api/models/res.partner").Body.dump(), "\"apps\""));
			CHECK(!Has(AskAs(Sal, "GET", "/api/nowhere").Error(), "apps"));

			// What a user may do with a model comes with its screens, so that a client shows no button the server would refuse.
			const auto May = [&](const Server::FHeaders& Who, const char* Model)
			{ return On(Who, Model, "get_views", ParseJson(R"({"views": [[null, "list"]]})")).Body.at("may").dump(); };
			CHECK_EQ(May(Eva, "res.currency"), std::string(R"({"create":false,"unlink":false,"write":false})")); // she reads currencies, no more
			CHECK_EQ(May(Eva, "res.partner"), std::string(R"({"create":true,"unlink":true,"write":true})"));     // Access Rights is built on Contact Creation
			CHECK_EQ(May(Sal, "res.partner"), std::string(R"({"create":true,"unlink":false,"write":true})"));
			CHECK_EQ(May(Sal, "sale.order"), std::string(R"({"create":true,"unlink":false,"write":true})")); // deleting orders is the sales administrator's
			CHECK_EQ(May(Admin, "sale.order"), std::string(R"({"create":true,"unlink":true,"write":true})"));
			CHECK_EQ(AskAs(Sal, "GET", "/api/models/sale.order").Body.at("may").dump(), May(Sal, "sale.order"));

			// H1, menus: only what a user's roles are given, and only what opens something they may read.
			const auto MenusOf = [&](const Server::FHeaders& Who)
			{ return AskAs(Who, "GET", "/api/menus").Body; };
			const auto Under = [&](const FJsonDoc& Menus, const char* Root)
			{
				for (const FJsonDoc& One : Menus)
				{
					if (One["name"] == Root)
					{
						return Names(One["children"]);
					}
				}
				return std::set<std::string>{"(no such menu)"};
			};
			CHECK(Names(MenusOf(Sal)) == (std::set<std::string>{"Contacts", "Sales"}));
			CHECK(Under(MenusOf(Sal), "Contacts") == (std::set<std::string>{"Contacts"}));        // Configuration is the administrators'
			CHECK(Under(MenusOf(Sal), "Sales") == (std::set<std::string>{"Orders", "Products"})); // Reporting is the sales administrators'
			CHECK(Names(MenusOf(Eva)) == (std::set<std::string>{"Contacts", "Settings"}));        // reads contacts, manages users, sells nothing
			CHECK(Under(MenusOf(Eva), "Settings") == (std::set<std::string>{"Users", "Roles", "Companies"}));
			CHECK(MenusOf(Nia).is_array() && MenusOf(Nia).empty());
			CHECK(Under(MenusOf(Admin), "Contacts") == (std::set<std::string>{"Contacts", "Configuration"}));
			CHECK(!Has(MenusOf(Sal).dump(), "group")); // which roles a menu is for is not sent
			// A window action that opens what a user may not read is answered as one that does not exist.
			st_id Orders = 0;
			st_id Customers = 0;
			AsSystem([&](FEnv& Env)
			{
				Orders = Env.Ref("sale.action_orders").Id();
				Customers = Env.Ref("contacts.action_partners").Id();
			});
			CHECK_EQ(SameAnswer(Eva, "GET", "/api/actions/@", "", std::to_string(Orders), "987654"), 404);
			CHECK_EQ(SameAnswer(Nia, "GET", "/api/actions/@", "", std::to_string(Customers), "987654"), 404);
			CHECK_EQ(AskAs(Sal, "GET", "/api/actions/" + std::to_string(Orders)).Status, 200);
			CHECK_EQ(AskAs(Eva, "GET", "/api/actions/" + std::to_string(Customers)).Status, 200);

			// H3, fields. A customer's revenue is for the sales roles; the list of a customer's orders is for whoever may read orders.
			// Eva is let write contacts for this, so that nothing but the field stands between her and the answer.
			const auto Holds = [&](const char* Role, uint32_t How)
			{
				AsSystem([&](FEnv& Env)
				{
					const st_id Id = Env.Ref(Role).Id();
					Base::Write(Env["res.users"].Browse({World.Eva}), Env.Vals({{"group_ids", FValue::Ids(&Id, 1, How)}}));
					Env.Commit();
				});
			};
			Holds("base.group_partner_manager", ST_IDS_ADD);
			const auto Kept = [&](const char* Action, const char* Body, int Status)
			{ CHECK_EQ(SameAnswer(Eva, "POST", std::string("/api/models/res.partner/") + Action, Body, "revenue", "revenux", {World.Partner}), Status); };
			Kept("read", R"({"ids": [#], "fields": ["name", "@"]})", 400);
			Kept("search", R"({"domain": [["@", ">", 0]]})", 400);
			Kept("search", R"({"order": "@ desc"})", 422);
			Kept("search_read", R"({"fields": ["@"]})", 400);
			Kept("read_group", R"({"groupby": ["@"], "aggregates": ["__count"]})", 422);
			Kept("read_group", R"({"groupby": [], "aggregates": ["@:sum"]})", 422);
			Kept("write", R"({"ids": [#], "values": {"@": 5}})", 400);
			Kept("create", R"({"values": {"name": "New", "@": 5}})", 400);
			Kept("onchange", R"({"values": {"name": "x"}, "field": "@"})", 400);
			CHECK_EQ(SameAnswer(Eva, "POST", "/api/models/res.partner/search", R"({"domain": [["@.name", "=", "O-own"]]})", "order_ids", "order_idx"), 400);
			const auto FieldsOf = [&](const Server::FHeaders& Who)
			{ return Names(AskAs(Who, "GET", "/api/models/res.partner").Body.at("fields")); };
			CHECK(FieldsOf(Sal).contains("revenue") && FieldsOf(Sal).contains("order_ids") && FieldsOf(Admin).contains("revenue"));
			CHECK(!FieldsOf(Eva).contains("revenue") && !FieldsOf(Eva).contains("order_ids") && FieldsOf(Eva).contains("name"));
			const FRemote Hers = On(Eva, "res.partner", "search_read", ParseJsonWithIds(R"({"domain": [["id", "=", #]]})", {World.Partner}));
			const FRemote His = On(Sal, "res.partner", "search_read", ParseJsonWithIds(R"({"domain": [["id", "=", #]]})", {World.Partner}));
			CHECK(Hers.Status == 200 && Hers.Body["records"].size() == 1 && Hers.Body["records"][0].contains("name"));
			CHECK(!Hers.Body["records"][0].contains("revenue") && !Hers.Body["records"][0].contains("order_ids"));
			CHECK(His.Status == 200 && His.Body["records"].size() == 1 && His.Body["records"][0].contains("revenue") && His.Body["records"][0].contains("order_ids"));
			// The screens: the field, its label and the page kept for the sales roles are gone, and nothing says they were there.
			const auto Screen = [&](const Server::FHeaders& Who, const char* Type = "form")
			{
				const FRemote Got = On(Who, "res.partner", "get_views", ParseJson((std::string(R"({"views": [[null, ")") + Type + R"("]]})").c_str()));
				CHECK_EQ(Got.Error(), std::string());
				return Got.Status == 200 ? Got.Body.dump() : std::string();
			};
			const std::string HerScreen = Screen(Eva);
			const std::string HisScreen = Screen(Sal);
			// The page of orders is marked for no role: it goes because the list in it is not there for her, and nothing is left in it.
			CHECK(!Has(HerScreen, "revenue") && !Has(HerScreen, "order_ids") && !Has(HerScreen, "Orders") && !Has(HerScreen, "groups") && Has(HerScreen, "kind") && !Has(HerScreen, "credit_limit"));
			CHECK(Has(HisScreen, "revenue") && Has(HisScreen, "order_ids") && Has(HisScreen, "Orders") && !Has(HisScreen, "groups=") && !Has(HisScreen, "group_sale"));
			// A phone number is a field she has, here in a column marked for the sales roles: the column goes, the field stays hers.
			st_id Phones = 0;
			AsSystem([&](FEnv& Env)
			{
				Phones = Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "phones"}, {"model", "res.partner"}, {"type", "list"}, {"priority", 99}, {"arch_db", R"(<list><field name="name"/><field name="phone" groups="sale.group_sale_salesman"/></list>)"}})).Id();
				Env.Commit();
			});
			const auto ListArch = [&](const Server::FHeaders& Who)
			{
				const FRemote Got = On(Who, "res.partner", "get_views", ParseJsonWithIds(R"({"views": [[#, "list"]]})", {Phones}));
				return Got.Status == 200 ? Got.Body["views"]["list"]["arch"].get<std::string>() : std::string("(refused)");
			};
			CHECK(!Has(ListArch(Eva), "phone") && Has(ListArch(Eva), "name") && !Has(ListArch(Eva), "groups") && FieldsOf(Eva).contains("phone") && !FieldsOf(Eva).contains("credit_limit") && !FieldsOf(Sal).contains("company_credit_limit"));
			CHECK(Has(ListArch(Sal), "phone") && !Has(ListArch(Sal), "groups"));
			// What a method gives back leaves the kept fields out too: the defaults of a new contact.
			const FRemote HerNew = On(Eva, "res.partner", "default_get");
			const FRemote HisNew = On(Sal, "res.partner", "default_get");
			CHECK(HerNew.Status == 200 && HerNew.Body["values"].contains("type") && !HerNew.Body["values"].contains("t_remark"));
			CHECK(HisNew.Status == 200 && HisNew.Body["values"].value("t_remark", std::string()) == "in house");
			// A field that reads a kept field through a link is kept for the same roles.
			CHECK(FieldsOf(Sal).contains("t_parent_remark") && FieldsOf(Sal).contains("t_remark") && !FieldsOf(Eva).contains("t_parent_remark") && !FieldsOf(Eva).contains("t_remark"));
			CHECK_EQ(SameAnswer(Eva, "POST", "/api/models/res.partner/read", R"({"ids": [#], "fields": ["@"]})", "t_parent_remark", "t_parent_remarx", {World.Partner}), 400);
			CHECK(FieldsOf(Eva).contains("t_told_remark") && !FieldsOf(Sal).contains("t_told_remark")); // unless it says for whom it is
			// A role named with "!" keeps a field from its holders (Odoo's groups="a,!b"): everyone but the
			// salespeople, the salespeople but no sales administrator; a role nobody holds keeps it from nobody.
			CHECK(FieldsOf(Eva).contains("t_house") && !FieldsOf(Sal).contains("t_house") && !FieldsOf(Admin).contains("t_house"));
			CHECK(FieldsOf(Sal).contains("t_floor") && !FieldsOf(Eva).contains("t_floor") && !FieldsOf(Admin).contains("t_floor"));
			CHECK(FieldsOf(Eva).contains("t_open") && FieldsOf(Sal).contains("t_open") && FieldsOf(Admin).contains("t_open"));
			CHECK_EQ(SameAnswer(Sal, "POST", "/api/models/res.partner/read", R"({"ids": [#], "fields": ["@"]})", "t_house", "t_housx", {World.Partner}), 400);
			// A custom filter that names it, deep in the rules of the records a field leads to, is answered the same.
			for (const char* Body : {R"({"domain": [["child_ids", "any", ["|", ["name", "=", "x"], ["@", "=", "x"]]]]})", R"({"domain": ["!", ["parent_id", "not any", [["child_ids", "any", [["@", "!=", false]]]]]]})"})
			{
				CHECK_EQ(SameAnswer(Sal, "POST", "/api/models/res.partner/search", Body, "t_house", "t_housx"), 400);
			}
			{ // A condition that names such a field reads as one nobody knows; a filter by it is gone.
				st_id Form = 0;
				st_id Search = 0;
				AsSystem([&](FEnv& Env)
				{
					const auto MakeScreen = [&](const char* Type, const char* Arch)
					{ return Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "conditions"}, {"model", "res.partner"}, {"type", Type}, {"priority", 99}, {"arch_db", Arch}})).Id(); };
					Form = MakeScreen("form", R"(<form readonly="revenue"><separator string="revenue" invisible="t_remark"/><field name="phone" context="{'group_by': 'revenue', 'default_revenue': 1, 'search_default_revenue': 1, 'default_name': 'revenue'}"/><field name="name" invisible="not revenue and name != 'revenue'" readonly="5 &gt;revenue" domain="[('id', '=', revenue)]"/><field name="child_ids"><list decoration-danger="parent.revenue or parent.name or revenue"><field name="name" required="parent.revenue"/></list></field></form>)");
					Search = MakeScreen("search", R"(<search><filter name="a" domain="[('revenue', '>', 5)]"/><filter name="b" domain="[ ('order_ids.name', '=', 'x')]"/><filter name="c" context="{'group_by': 'revenue:month'}"/><filter name="g" context='{"group_by": ["revenue"]}'/><filter name="d" domain="[('name', '=', 'revenue')]"/><filter name="h" domain="[('parent_id.revenue', '>', 5)]"/><filter name="i" domain="[('parent_id.name', '=', 'x')]"/><filter name="j" domain="[('name', 'in', ['revenue', 'x'])]"/><filter name="k" context="{'group_by': ['name', 'revenue']}"/><filter name="l" domain="[['revenue', '&gt;', 5]]"/><filter name="e" domain="["/><filter name="f" domain="'"/><filter name="m" date="t_day"/><filter name="n" date="create_date"/><field name="email" filter_domain="['|', ('email', 'ilike', self), ('revenue', '=', self)]"/><field name="phone" filter_domain="[('phone', '=', self)]"/><field name="name" filter_domain="[('name', '=', revenue)]"/></search>)");
					Env.Commit();
				});
				const auto Arch = [&](const Server::FHeaders& Who, const char* Type, st_id View)
				{ return On(Who, "res.partner", "get_views", ParseJsonWithIds((std::string(R"({"views": [[#, ")") + Type + R"("]]})").c_str(), {View})).Body.at("views").at(Type).at("arch").get<std::string>(); };
				const std::string Hers2 = Arch(Eva, "form", Form);
				const std::string Hers3 = Arch(Eva, "search", Search);
				const std::string His3 = Arch(Sal, "search", Search);
				CHECK(Has(Hers2, "<form readonly=\"None\">") && Has(Hers2, "invisible=\"not None and name != 'revenue'\"") && Has(Hers2, "readonly=\"5 >None\"") && Has(Hers2, "domain=\"[('id', '=', None)]\""));
				CHECK(Has(Hers2, "decoration-danger=\"None or parent.name or None\"") && Has(Hers2, "required=\"None\"") && Has(Arch(Sal, "form", Form), "invisible=\"not revenue and name != 'revenue'\""));
				CHECK(Has(Hers2, "string=\"revenue\" invisible=\"None\"") && Has(Hers2, "name=\"phone\"")); // a word to read is no name of a field, and only a filter goes
				// Quoted, as what is grouped by or as a key that gives or searches for it, it is left empty (S21); after a key, a
				// value of that name is too: which keys name fields only every app knows
				CHECK(Has(Hers2, "context=\"{'group_by': '', '': 1, '': 1, 'default_name': ''}\""));
				CHECK(Has(Arch(Sal, "form", Form), "context=\"{'group_by': 'revenue', 'default_revenue': 1, 'search_default_revenue': 1, 'default_name': 'revenue'}\""));
				for (const char* Name : {"a", "b", "c", "g", "h", "k", "l", "m"}) // h: through a link, on the model it leads to (S22); k: any item grouped by
				{
					const std::string Named = std::string("name=\"") + Name + "\"";
					CHECK(!Has(Hers3, Named) && Has(His3, Named));
				}
				// By a day nobody tells her of (m); a field that is also looked for in a hidden one is looked for by itself alone.
				CHECK(Has(Hers3, "<filter name=\"n\" date=\"create_date\"/>") && Has(Hers3, "<field name=\"email\"/>") && Has(Hers3, "<field name=\"phone\" filter_domain=\"[('phone', '=', self)]\""));
				CHECK(Has(His3, "('revenue', '=', self)"));
				CHECK(Has(Hers3, "filter_domain=\"[('name', '=', None)]\""));    // without quotes it is a word, and no more told than in any condition
				CHECK(Has(Hers3, "name=\"j\"") && Has(Hers3, "'revenue', 'x'")); // a value searched for that is a hidden field's name is only a value (F48)
				CHECK(Has(Hers3, "name=\"d\"") && Has(Hers3, "name=\"e\"") && Has(Hers3, "name=\"f\"") && Has(Hers3, "name=\"i\""));
			}
			{ // A quote with a backslash before it does not end a text, as the browser reads it: names behind such a text go too (1067).
				st_id Form = 0;
				AsSystem([&](FEnv& Env)
				{
					Form = Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "quotes"}, {"model", "res.partner"}, {"type", "form"}, {"priority", 99}, {"arch_db", R"x(<form readonly="'It\'s' == name and revenue" invisible="name == 'a\\' or revenue"><field name="name" domain='[("name", "=", "5\""), ("revenue", "=", 5)]' required="name != 'It\'s revenue'"/><field name="phone" context="{'default_name': 'It\'s', 'group_by': 'r\evenue'}"/><field name="email" context="{'revenue" readonly="name == ' or revenue\"/></form>)x"}})).Id();
					Env.Commit();
				});
				const auto Arch = [&](const Server::FHeaders& Who)
				{ return On(Who, "res.partner", "get_views", ParseJsonWithIds(R"({"views": [[#, "form"]]})", {Form})).Body.at("views").at("form").at("arch").get<std::string>(); };
				const std::string HersQuoted = Arch(Eva);
				CHECK(Has(HersQuoted, R"(readonly="'It\'s' == name and None")") && Has(HersQuoted, R"(invisible="name == 'a\\' or None")"));
				const std::string Escaped = R"((&quot;name&quot;, &quot;=&quot;, &quot;5\&quot;&quot;), (&quot;&quot;, &quot;=&quot;, 5)])";
				const std::string AsTyped = R"x([("name", "=", "5\""), ("", "=", 5)])x"; // beside the check: cl 19.44 misreads it within one
				CHECK(Has(HersQuoted, Escaped) || Has(HersQuoted, AsTyped));
				CHECK(Has(HersQuoted, R"(required="name != 'It\'s revenue'")"));                           // inside the text it is a value
				CHECK(Has(HersQuoted, R"(context="{'default_name': 'It\'s', 'group_by': ''}")"));          // nor does it help to write it in another way
				CHECK(Has(HersQuoted, R"(context="{''")") && Has(HersQuoted, R"(readonly="name == ''")")); // or not to close it
				const std::string HisQuoted = Arch(Sal);
				CHECK(Has(HisQuoted, R"(== name and revenue")") && Has(HisQuoted, R"('group_by': 'r\evenue'}")"));
			}
			{ // Inside a button too, where a form shows how many there are (649).
				st_id Smart = 0;
				AsSystem([&](FEnv& Env)
				{
					Smart = Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "smart"}, {"model", "res.partner"}, {"type", "form"}, {"priority", 99}, {"arch_db", R"(<form><button name="open" string="Orders"><field name="sale_order_count" widget="statinfo"/></button><button name="bare"><div> <field name="sale_order_count"/></div></button><button name="said"><field name="sale_order_count"/> in all</button><button name="other"><field name="sale_order_count"/><field name="email"/></button><button name="never"/></form>)"}})).Id();
					Env.Commit();
				});
				const auto Shown = [&](const Server::FHeaders& Who)
				{ return On(Who, "res.partner", "get_views", ParseJsonWithIds(R"({"views": [[#, "form"]]})", {Smart})).Body.at("views").at("form").at("arch").get<std::string>(); };
				CHECK(Has(Shown(Sal), "sale_order_count"));
				CHECK(!Has(Shown(Eva), "sale_order_count"));
				for (const char* Button : {"open", "said", "other", "never", "bare"})
				{
					CHECK(Has(Shown(Sal), "name=\"" + std::string(Button) + "\""));
					CHECK_EQ(Has(Shown(Eva), "name=\"" + std::string(Button) + "\""), std::string(Button) != "bare"); // one that said nothing else would show its method's name
				}
			}
			{ // An archived view, or an archived change of one, stays off whatever the request's context says (S24).
				AsSystem([&](FEnv& Env)
				{
					const auto MakeKanban = [&](const char* Name, int Priority, bool bActive, const char* Arch)
					{ return Base::Create(Env["ir.ui.view"], Env.Vals({{"name", Name}, {"model", "res.partner"}, {"type", "kanban"}, {"priority", Priority}, {"active", bActive}, {"arch_db", Arch}})).Id(); };
					MakeKanban("off", 0, false, R"(<kanban string="ArchivedScreen"><field name="name"/></kanban>)");
					const st_id Shown = MakeKanban("on", 1, true, R"(<kanban string="ShownScreen"><field name="name"/></kanban>)");
					Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "off change"}, {"model", "res.partner"}, {"inherit_id", FValue::Ref(Shown)}, {"active", false}, {"arch", R"(<field name="name" position="attributes"><attribute name="string">ArchivedChange</attribute></field>)"}}));
					Env.Commit();
				});
				for (const bool bActiveTest : {true, false})
				{
					const FRemote Answer = On(Admin, "res.partner", "get_views", FJsonDoc{{"views", {{false, "kanban"}}}, {"context", {{"active_test", bActiveTest}}}});
					const std::string Kanban = Answer.Body["views"]["kanban"]["arch"].get<std::string>();
					CHECK(Has(Kanban, "ShownScreen") && !Has(Kanban, "ArchivedScreen") && !Has(Kanban, "ArchivedChange"));
				}
			}
			{ // The same in a screen, and a part with an empty list is for nobody.
				FJsonDoc Values = {{"name", "t.partner.roles"}, {"model", "res.partner"}, {"type", "form"}, {"priority", 99}};
				// What holds things on a screen goes with the last thing in it; one that was empty from the start stays, and so does what is no holder.
				const char* Screens = "res.partner";
				st_id Held = 0;
				AsSystem([&](FEnv& Env)
				{
					Held = Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "holders"}, {"model", Screens}, {"type", "form"}, {"priority", 99}, {"arch_db", R"(<form smart_buttons="0"><group><field name="revenue"/></group><notebook><page><field name="revenue"/></page></notebook><app><block><setting><field name="revenue"/></setting></block></app><div><field name="revenue"/></div><group/><page/><field name="name"/></form>)"}})).Id();
					Env.Commit();
				});
				CHECK_EQ(On(Eva, Screens, "get_views", ParseJsonWithIds(R"({"views": [[#, "form"]]})", {Held})).Body.at("views").at("form").at("arch").get<std::string>(), std::string(R"(<form smart_buttons="0"><div/><group/><page/><field name="name"/></form>)"));
				Values["arch"] = R"(<form><field name="name"/><separator string="NotSales" groups="!sale.group_sale_salesman"/><separator string="SalesNotBoss" groups="sale.group_sale_salesman,!sale.group_sale_manager"/><separator string="NobodyAtAll" groups=""/><separator string="Everyone"/><field name="child_ids"><list string="ListForSales" groups="sale.group_sale_salesman"><field name="name"/></list><form string="FormForAll"><field name="name"/></form></field></form>)";
				const FRemote Made = On(Admin, "ir.ui.view", "create", FJsonDoc{{"values", Values}});
				CHECK_EQ(Made.Error(), std::string());
				const st_id View = Made.Status == 200 ? Made.Body.value("id", st_id{0}) : 0;
				const auto Parts = [&](const Server::FHeaders& Who)
				{
					const FRemote Got = On(Who, "res.partner", "get_views", ParseJsonWithIds(R"({"views": [[#, "form"]]})", {View}));
					const std::string Arch = Got.Status == 200 ? Got.Body["views"]["form"]["arch"].get<std::string>() : std::string("(refused)");
					std::string Seen;
					for (const char* Part : {"NotSales", "SalesNotBoss", "NobodyAtAll", "Everyone", "ListForSales", "FormForAll", "groups"})
					{
						Seen += Has(Arch, Part) ? std::string(Part) + " " : std::string();
					}
					return Seen;
				};
				// A list or form written inside a field has roles of its own as well.
				CHECK_EQ(Parts(Eva), std::string("NotSales Everyone FormForAll "));
				CHECK_EQ(Parts(Sal), std::string("SalesNotBoss Everyone ListForSales FormForAll "));
				CHECK_EQ(Parts(Admin), std::string("Everyone ListForSales FormForAll "));
				CHECK_EQ(On(Admin, "ir.ui.view", "unlink", ParseJsonWithIds(R"({"ids": [#]})", {View})).Error(), std::string());
			}
			{ // A label for a field the user may not see goes with the field; the user is not told it was there.
				const FJsonDoc Values = {{"name", "t.partner.role_labels"}, {"model", "res.partner"}, {"type", "form"}, {"priority", 99}, {"arch", R"(<form><group><label for="revenue"/><field name="revenue"/><label for="name"/><field name="name"/></group></form>)"}};
				const FRemote Made = On(Admin, "ir.ui.view", "create", FJsonDoc{{"values", Values}});
				CHECK_EQ(Made.Error(), std::string());
				const st_id View = Made.Status == 200 ? Made.Body.value("id", st_id{0}) : 0;
				const auto ArchOf = [&](const Server::FHeaders& Who)
				{
					const FRemote Got = On(Who, "res.partner", "get_views", ParseJsonWithIds(R"({"views": [[#, "form"]]})", {View}));
					return Got.Status == 200 ? Got.Body["views"]["form"]["arch"].get<std::string>() : std::string("(refused)");
				};
				const std::string HerLabel = ArchOf(Eva);
				const std::string HisLabel = ArchOf(Sal);
				CHECK(!Has(HerLabel, "revenue") && Has(HerLabel, R"(<label for="name"/>)") && Has(HerLabel, R"(<field name="name"/>)"));
				CHECK(Has(HisLabel, R"(<label for="revenue"/>)") && Has(HisLabel, R"(<field name="revenue"/>)"));
				CHECK_EQ(On(Admin, "ir.ui.view", "unlink", ParseJsonWithIds(R"({"ids": [#]})", {View})).Error(), std::string());
			}
			// The server says which links the person may open: a salesperson a customer's company, nobody a model kept from them.
			const auto Opens = [&](const Server::FHeaders& Who, const char* Model, const char* Field)
			{
				const FRemote Got = AskAs(Who, "GET", std::string("/api/models/") + Model);
				for (const FJsonDoc& One : Got.Status == 200 ? Got.Body["fields"] : FJsonDoc::array())
				{
					if (One.value("name", std::string()) == Field)
					{
						return One.value("open", false);
					}
				}
				return false;
			};
			CHECK(Opens(Sal, "sale.order", "partner_id") && Opens(Admin, "sale.order", "partner_id") && Opens(Eva, "res.partner", "parent_id"));
			CHECK(!Opens(Sal, "sale.order", "line_ids") && !Opens(Sal, "res.partner", "order_ids") && !Opens(Sal, "res.partner", "name"));
			CHECK(FieldsOf(Sal).contains("t_job") && !Opens(Sal, "res.partner", "t_job") && !Opens(Eva, "res.partner", "t_job") && Opens(Admin, "res.partner", "t_job"));
			// The core holds the same line for code that searches as the user, and none for the system.
			{
				auto Handle = Host::NewEnvAs(World.Eva);
				const FEnv Env(Handle.get());
				const FRecordset Partners = Env["res.partner"];
				CHECK_ERROR("model 'res.partner' has no field 'revenue'", Base::Search(Partners, FDomain{{"revenue", ST_GT, 0.0}}));
				CHECK_ERROR("model 'res.partner' has no field 'revenue' to order by", Base::Search(Partners, FDomain().OrderBy("revenue")));
				CHECK_ERROR("model 'res.partner' has no field 'revenue'", Partners.ReadGroup(FDomain(), {"revenue"}, {"__count"}));
				CHECK(Base::Search(Partners.Sudo(), FDomain{{"order_ids.total_amount", ST_GE, 0.0}}).Num() >= 1);
			}

			// A role given or taken away shows at the very next request.
			Holds("sale.group_sale_salesman", ST_IDS_ADD);
			CHECK(FieldsOf(Eva).contains("revenue") && Names(MenusOf(Eva)).contains("Sales") && Has(Screen(Eva), "revenue"));
			CHECK_EQ(AskAs(Eva, "GET", "/api/actions/" + std::to_string(Orders)).Status, 200);
			Holds("sale.group_sale_salesman", ST_IDS_REMOVE);
			CHECK(!FieldsOf(Eva).contains("revenue") && !Names(MenusOf(Eva)).contains("Sales") && !Has(Screen(Eva), "revenue"));
		});
	}

	// A save that takes from the person making it their own right to change roles or access is asked about first (82).
	void OwnAccessTests()
	{
		Run("access: a save that takes from its maker the right to change roles or access is refused until they say to save anyway; nobody else's is asked about", []
		{
			FLoginWorld const World;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			st_id Roles = 0;
			st_id Admins = 0;
			st_id Manager = 0;
			st_id Nobodys = 0;
			AsSystem([&](FEnv& Env)
			{
				Roles = Base::Search(Env["ir.model"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = "res.groups"}}).Id();
				Admins = Base::Create(Env["res.groups"], Env.Vals({{"name", "Held by the administrator"}, {"user_ids", FValue::Ids({Env.Ref("base.user_admin").Id()})}})).Id(); // roles of apps take no rows
				Manager = Env.Ref("base.group_erp_manager").Id();
				Nobodys = Base::Create(Env["res.groups"], Env.Vals({{"name", "Held by nobody"}})).Id();
				Env.Commit();
			});
			const auto Forbid = [&](st_id Role)
			{ return ParseJsonWithIds(R"({"name": "no roles", "model_id": #, "group_id": #, "mode": "forbid", "perm_write": true})", {Roles, Role}); };
			const auto Rows = [&]
			{
				int64_t Count = 0;
				AsSystem([&](FEnv& Env)
				{ Count = Base::SearchCount(Env["ir.model.access"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "no roles"}}); });
				return Count;
			};
			const FRemote Refused = On(Admin, "ir.model.access", "create", FJsonDoc{{"values", Forbid(Admins)}});
			CHECK(Refused.Status == 409 && Refused.Body["error"].value("name", "") == "LosesOwnAccess" && Has(Refused.Error(), "change roles and access yourself"));
			CHECK_EQ(Rows(), 0);
			// While the form is filled in: said, and nothing kept.
			CHECK(Has(On(Admin, "ir.model.access", "check_save", FJsonDoc{{"values", Forbid(Admins)}}).Text("warning"), "change roles and access yourself"));
			CHECK(On(Admin, "ir.model.access", "check_save", FJsonDoc{{"values", Forbid(Nobodys)}}).Body.value("warning", "x").empty());
			CHECK(On(Admin, "res.partner", "check_save", FJsonDoc{{"values", {{"name", "Ann"}}}}).Body.value("warning", "x").empty());
			CHECK_EQ(Rows(), 0);
			CHECK_EQ(On(Admin, "res.groups", "write", ParseJsonWithIds(R"({"ids": [#], "values": {"name": "Still mine to change"}})", {Nobodys})).Status, 200);
			// A forbid for a role the person does not hold is not asked about.
			CHECK_EQ(On(Admin, "ir.model.access", "create", FJsonDoc{{"values", Forbid(Nobodys)}}).Status, 200);
			CHECK_EQ(Rows(), 1);
			// Someone who manages users, taking that role from themselves.
			const FJsonDoc Leave = ParseJsonWithIds(R"({"ids": [#], "values": {"group_ids": {"remove": [#]}}})", {World.Eva, Manager});
			CHECK_EQ(On(Eva, "res.users", "write", Leave).Body.at("error").value("name", ""), "LosesOwnAccess");
			CHECK_EQ(On(Eva, "res.groups", "search").Status, 200);
			// Saved anyway, when the person says so.
			FJsonDoc const Anyway = FJsonDoc{{"values", Forbid(Admins)}, {"context", {{"lose_own_access", true}}}};
			CHECK_EQ(On(Admin, "ir.model.access", "create", Anyway).Status, 200);
			CHECK_EQ(Rows(), 2);
			CHECK(On(Admin, "res.groups", "write", ParseJsonWithIds(R"({"ids": [#], "values": {"name": "Not any more"}})", {Nobodys})).Status >= 400);
		});
	}

	// The saved searches a user receives for partners, in the order they come, as the server gives them.
	FJsonDoc ReceivedFilters(const Server::FHeaders& Who)
	{
		return ParseJson(On(Who, "ir.filters", "call/get_filters", FJsonDoc{{"ids", FJsonDoc::array()}, {"args", {"res.partner"}}}).Body.value("result", std::string("[]")).c_str());
	}

	// The names of those they can use; `bBroken`: of those of their own they cannot use any more.
	std::vector<std::string> ReceivedFilterNames(const Server::FHeaders& Who, bool bBroken = false)
	{
		std::vector<std::string> Names;
		for (const FJsonDoc& One : ReceivedFilters(Who))
		{
			if (One.value("broken", false) == bBroken)
			{
				Names.push_back(One.value("name", ""));
			}
		}
		return Names;
	}

	// Searches kept under a name (ir.filters): each person's own, shared with people of their companies or with one of them, and
	// received only by who may see all they look at.
	void SavedSearchTests()
	{
		Run("saved searches: each keeps their own, and changes nobody else's", []
		{
			FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const auto Make = [&](const Server::FHeaders& Who, FJsonDoc Values)
			{
				Values["model_id"] = "res.partner";
				return On(Who, "ir.filters", "create", {{"values", Values}});
			};
			const auto Names = [&](const Server::FHeaders& Who)
			{
				std::set<std::string> Seen;
				const FRemote Found = On(Who, "ir.filters", "search", FJsonDoc{{"fields", {"name"}}});
				for (const FJsonDoc& One : Found.Body["records"])
				{
					Seen.insert(One.value("name", ""));
				}
				return Seen;
			};
			const st_id Mine = Make(Sal, {{"name", "Mine"}, {"domain", R"([["name", "ilike", "a"]])"}}).Body.value("id", st_id{0});
			CHECK(Mine != 0);
			CHECK(Make(Sal, {{"name", "Given"}, {"user_id", World.Eva}}).Status >= 400);
			CHECK(Make(Sal, {{"name", "Nobody's"}, {"user_id", nullptr}}).Status >= 400);
			CHECK(Make(Sal, {{"name", "Mine"}}).Status >= 400); // the same name twice
			const st_id Nobodys = Make(Admin, {{"name", "Nobody's"}, {"user_id", nullptr}}).Body.value("id", st_id{0});
			const st_id Evas = Make(Admin, {{"name", "Eva's"}, {"user_id", World.Eva}}).Body.value("id", st_id{0});
			CHECK(Nobodys != 0 && Evas != 0);
			CHECK(Names(Sal) == (std::set<std::string>{"Mine"}));
			CHECK(Names(Admin) == (std::set<std::string>{"Mine", "Nobody's", "Eva's"}));
			CHECK(On(Nia, "ir.filters", "search").Status >= 400); // no role: nothing to keep
			CHECK_EQ(On(Sal, "ir.filters", "write", ParseJsonWithIds(R"({"ids": [#], "values": {"name": "Still mine"}})", {Mine})).Status, 200);
			CHECK(On(Sal, "ir.filters", "write", ParseJsonWithIds(R"({"ids": [#], "values": {"user_id": #}})", {Mine, World.Eva})).Status >= 400);
			CHECK(On(Sal, "ir.filters", "write", ParseJsonWithIds(R"({"ids": [#], "values": {"user_id": null}})", {Mine})).Status >= 400);
			for (const st_id Theirs : {Nobodys, Evas})
			{
				CHECK(On(Sal, "ir.filters", "write", ParseJsonWithIds(R"({"ids": [#], "values": {"name": "Taken"}})", {Theirs})).Status >= 400);
				CHECK(On(Sal, "ir.filters", "unlink", ParseJsonWithIds(R"({"ids": [#]})", {Theirs})).Status >= 400);
			}
			CHECK(Names(Admin) == (std::set<std::string>{"Still mine", "Nobody's", "Eva's"}));
			// The conditions are a list, and not without end.
			const std::string Longest = "[" + std::string(FIrFilters::LongestDomain - 2, ' ') + "]";
			CHECK_EQ(Make(Sal, {{"name", "Long"}, {"domain", Longest}}).Status, 200);
			CHECK(Make(Sal, {{"name", "Longer"}, {"domain", "[ " + Longest.substr(1)}}).Status >= 400);
			for (const char* Field : {"context", "sort"})
			{
				CHECK(Has(Make(Sal, {{"name", "Too long"}, {Field, Longest + " "}}).Error(), "A filter's context and its order are at most 32 KB long each."));
				const st_id Taken = Make(Sal, {{"name", std::string("Long ") + Field}, {Field, Longest}}).Body.value("id", st_id{0});
				CHECK(Taken != 0);
				CHECK_EQ(On(Sal, "ir.filters", "unlink", FJsonDoc{{"ids", {Taken}}}).Status, 200);
			}
			const std::string LongestName(FIrFilters::LongestName, 'n');
			CHECK(Has(Make(Sal, {{"name", LongestName + "n"}}).Error(), "A filter's name is at most 1,000 bytes long."));
			const st_id Called = Make(Sal, {{"name", LongestName}}).Body.value("id", st_id{0});
			CHECK(Called != 0);
			CHECK_EQ(On(Sal, "ir.filters", "unlink", FJsonDoc{{"ids", {Called}}}).Status, 200);
			{ // what is received is counted, as it is held and as it is sent
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
				const Core::FWorkMeasure Measure;
				Cast<FIrFilters>(FEnv(Handle.get())["ir.filters"]).GetFilters("res.partner");
				CHECK(Core::FWorkMeasure::Answer() >= 5 * Longest.size());
			}
			for (const char* Wrong : {"nonsense", "", "{}", "[", "]"})
			{
				CHECK(Make(Sal, {{"name", std::string("Wrong ") + Wrong}, {"domain", Wrong}}).Status >= 400);
			}
			CHECK_EQ(On(Sal, "ir.filters", "unlink", ParseJsonWithIds(R"({"ids": [#]})", {Mine})).Status, 200);
			CHECK(Names(Sal) == (std::set<std::string>{"Long"}));
		});

		Run("saved searches: shared with people of one's companies, or one of them, and received only by who may see all they look at", []
		{
			FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			st_id Elsewhere = 0;
			st_id Oto = 0;
			AsSystem([&](FEnv& Env)
			{
				Elsewhere = Base::Create(Env["res.company"], Env.Vals({{"name", "Elsewhere"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
				Oto = Base::Create(Env["res.users"], Env.Vals({{"name", "Oto"}, {"login", "oto"}, {"company_id", FValue::Ref(Elsewhere)}, {"company_ids", FValue::Ids({Elsewhere})}, {"group_ids", FValue::Ids({Env.Ref("base.group_user").Id()})}})).Id();
				Env.Commit();
			});
			const auto Make = [&](const Server::FHeaders& Who, const char* Name, const char* Domain)
			{ return On(Who, "ir.filters", "create", {{"values", {{"name", Name}, {"model_id", "res.partner"}, {"domain", Domain}}}}).Body.value("id", st_id{0}); };
			const auto Share = [&](const Server::FHeaders& Who, st_id Filter, const FJsonDoc& Values)
			{ return On(Who, "ir.filters", "write", FJsonDoc{{"ids", {Filter}}, {"values", Values}}); };
			const auto Received = [&](const Server::FHeaders& Who)
			{
				std::map<std::string, bool> Got; // name, and whether it is one's own
				for (const FJsonDoc& One : ReceivedFilters(Who))
				{
					if (!One.value("broken", false))
					{
						Got[One.value("name", "")] = One.value("own", false);
					}
				}
				return Got;
			};
			const st_id Plain = Make(Sal, "Plain", R"([["name", "ilike", "a"]])");
			const st_id House = Make(Eva, "House", R"([["t_house", "=", "x"]])"); // a field salespeople do not see
			const st_id Deep = Make(Eva, "Deep", R"(["|", ["child_ids", "any", [["t_house", "=", "x"]]], ["name", "=", "b"]])");
			const st_id Dotted = Make(Eva, "Dotted", R"([["parent_id.t_house", "=", "x"]])");
			CHECK(Plain && House && Deep && Dotted);
			// People: received by them, theirs to use and not to change.
			CHECK_EQ(Share(Sal, Plain, {{"user_ids", {World.Eva}}}).Status, 200);
			CHECK(Received(Eva) == (std::map<std::string, bool>{{"Plain", false}, {"House", true}, {"Deep", true}, {"Dotted", true}}));
			CHECK(Received(Sal) == (std::map<std::string, bool>{{"Plain", true}}));
			CHECK(Share(Eva, Plain, {{"name", "Eva's now"}}).Status >= 400);
			CHECK(On(Eva, "ir.filters", "unlink", FJsonDoc{{"ids", {Plain}}}).Status >= 400);
			// Not to whom it looks at what they cannot see, however it goes there; the answer says who.
			for (const st_id Hidden : {House, Deep, Dotted})
			{
				const FRemote Refused = Share(Eva, Hidden, {{"user_ids", {World.Sal}}});
				CHECK(Refused.Status >= 400 && Has(Refused.Error(), "sal"));
			}
			// Nor what holds a word that is no condition and joins none.
			const st_id Stray = Make(Eva, "Stray", R"(["t_house", ["name", "=", "b"]])");
			CHECK(Share(Eva, Stray, {{"user_ids", {World.Sal}}}).Status >= 400);
			CHECK_EQ(On(Eva, "ir.filters", "unlink", FJsonDoc{{"ids", {Stray}}}).Status, 200);
			// Not to somebody of another company, nor to a company that is not one's own.
			CHECK(Share(Sal, Plain, {{"user_ids", {World.Eva, Oto}}}).Status >= 400);
			CHECK(Share(Sal, Plain, {{"company_id", Elsewhere}}).Status >= 400);
			// Sal, who manages nobody, is not told who may not use it, nor the name of somebody they may not see (488).
			const FRemote NotOto = Share(Sal, Plain, {{"user_ids", {Oto}}});
			CHECK(NotOto.Status >= 400 && !Has(NotOto.Body.dump(), "Oto"));
			const st_id Orders = On(Sal, "ir.filters", "create", {{"values", {{"name", "Orders"}, {"model_id", "sale.order"}, {"user_ids", {World.Nia, World.Sam}}}}}).Body.value("id", st_id{0});
			CHECK(Orders != 0 && ReceivedFilterNames(LogIn("nia", NiaPw), false).empty()); // nia sells nothing: it is not received, and not said
			CHECK_EQ(On(Sal, "ir.filters", "unlink", FJsonDoc{{"ids", {Orders}}}).Status, 200);
			// Nor whether a model or a field is there that they may not use, or who may.
			std::set<std::string> Answers;
			for (const char* Hidden : {"ir.config_parameter", "res.users.session", "no.such.model"})
			{
				for (const st_id Whom : {World.Eva, World.Sam})
				{
					const FRemote Told = On(Sal, "ir.filters", "create", {{"values", {{"name", "Ask"}, {"model_id", Hidden}, {"user_ids", {Whom}}}}});
					Answers.insert(std::to_string(Told.Status) + " " + Told.Error());
				}
			}
			for (const char* Conditions : {R"([["t_house", "=", "x"]])", R"([["t_nothing", "=", "x"]])"})
			{
				const FRemote Told = On(Sal, "ir.filters", "create", {{"values", {{"name", "Ask"}, {"model_id", "res.partner"}, {"domain", Conditions}, {"user_ids", {World.Eva}}}}});
				Answers.insert(std::to_string(Told.Status) + " " + Told.Error());
			}
			CHECK(Answers.size() == 1 && Answers.begin()->starts_with("422 "));
			// A company: everyone in it who may use it receives it, at the time they ask.
			CHECK_EQ(Share(Eva, House, {{"company_id", World.Company}}).Status, 200);
			CHECK_EQ(Share(Sal, Plain, {{"user_ids", FJsonDoc::array()}, {"company_id", World.Company}}).Status, 200);
			CHECK(Received(Sal) == (std::map<std::string, bool>{{"Plain", true}}));
			CHECK(Received(Admin) == (std::map<std::string, bool>{{"Plain", false}}));
			// A role taken away: what looks at what it showed is not received any more; of one's own the name alone, to delete it by.
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.Eva}), Env.Vals({{"group_ids", FValue::Ids({Env.Ref("base.group_user").Id(), Env.Ref("base.group_erp_manager").Id(), Env.Ref("sale.group_sale_salesman").Id()})}}));
				Env.Commit();
			});
			CHECK(Received(Eva) == (std::map<std::string, bool>{{"Plain", false}}));
			CHECK(ReceivedFilterNames(Eva, true) == (std::vector<std::string>{"Deep", "Dotted", "House"}));
			CHECK(!Has(ReceivedFilters(Eva).dump(), "t_house"));
			CHECK(ReceivedFilterNames(Sal, true).empty()); // somebody else's that they may not use is not spoken of
			CHECK_EQ(On(Eva, "ir.filters", "unlink", FJsonDoc{{"ids", {Dotted}}}).Status, 200);
			// Through a link, the fields of the model it leads to; a dot after a field that leads nowhere leads nowhere.
			const st_id Country = Make(Sal, "Country", R"([["country_id.code", "=", "BE"]])");
			CHECK_EQ(Share(Sal, Country, {{"user_ids", {World.Eva}}}).Status, 200);
			CHECK(Received(Eva).contains("Country"));
			const st_id Nowhere = Make(Sal, "Nowhere", R"([["name.x", "=", "y"]])");
			CHECK(!Nowhere || Share(Sal, Nowhere, {{"user_ids", {World.Eva}}}).Status >= 400);
			// One of nobody's: for everyone, or for everyone of its company only (S28).
			AsSystem([&](FEnv& Env)
			{
				for (const auto& [Name, Company] : std::vector<std::pair<const char*, st_id>>{{"Everyone", 0}, {"Ours", World.Company}, {"Theirs", Elsewhere}})
				{
					Base::Create(Env["ir.filters"], Env.Vals({{"name", Name}, {"model_id", "res.partner"}, {"domain", "[]"}, {"user_id", FValue()}, {"company_id", Company ? FValue::Ref(Company) : FValue()}}));
				}
				Env.Commit();
			});
			const std::map<std::string, bool> SalGets = Received(Sal);
			CHECK(SalGets.contains("Everyone") && SalGets.contains("Ours") && !SalGets.contains("Theirs"));
		});

		Run("saved searches: ones the user may not use do not use up the limit before ones they may", []
		{
			FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			AsSystem([&](FEnv& Env)
			{
				std::vector<FVals> Rows;
				Rows.reserve(500);
				for (int Index = 0; Index < 500; ++Index)
				{
					Rows.push_back(Env.Vals({{"name", std::format("A hidden {:03}", Index)}, {"model_id", "res.partner"}, {"user_id", FValue::Ref(World.Sal)}, {"domain", R"([["t_house", "=", "x"]])"}}));
				}
				Rows.push_back(Env.Vals({{"name", "Z visible one"}, {"model_id", "res.partner"}, {"user_id", FValue::Ref(World.Sal)}, {"domain", "[]"}}));
				Rows.push_back(Env.Vals({{"name", "Z visible two"}, {"model_id", "res.partner"}, {"user_id", FValue::Ref(World.Sal)}, {"domain", "[]"}}));
				Env["ir.filters"].CreateMany(Rows);
				Env.Commit();
			});
			CHECK(ReceivedFilterNames(Sal) == (std::vector<std::string>{"Z visible one", "Z visible two"}));
			const std::vector<std::string> Broken = ReceivedFilterNames(Sal, true);
			CHECK(Broken.size() == 100 && Broken.back() == "A hidden 099");
		});

		Run("saved searches: what they group and sort by counts as what they look at, and what nobody knows is not passed on", []
		{
			const FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const auto Make = [&](const std::string& Name, const char* Context, const char* Sort)
			{ return On(Eva, "ir.filters", "create", {{"values", {{"name", Name}, {"model_id", "res.partner"}, {"domain", R"([["id", "!=", 0], ["parent_id.id", "!=", 0]])"}, {"context", Context}, {"sort", Sort}}}}).Body.value("id", st_id{0}); };
			const auto Share = [&](st_id Filter)
			{ return On(Eva, "ir.filters", "write", FJsonDoc{{"ids", {Filter}}, {"values", {{"user_ids", {World.Sal}}}}}); };
			const std::vector<std::pair<const char*, const char*>> LookAtHidden{{R"({"group_by": "t_house"})", "[]"}, {R"({"group_by": ["name", "t_house:month"]})", "[]"}, {R"({"group_by": "field:t_house"})", "[]"}, {"{}", R"(["t_house desc"])"}, {"{}", R"(["name", "t_house"])"}, {"{}", R"(["never_named"])"}, {"{}", R"(["name desc, t_house"])"}, {"{}", R"("t_house")"}};
			for (const auto& [Context, Sort] : LookAtHidden)
			{
				const FRemote Refused = Share(Make(std::string(Context) + Sort, Context, Sort));
				// What nobody knows, or what is no order at all, is not Eva's either: who else may not use it is then not said (488).
				const bool bNobodys = Has(Sort, "never_named") || Has(Sort, "desc, ");
				CHECK_ERROR(bNobodys ? "a filter you may use yourself" : "sal", throw FError(std::to_string(Refused.Status) + Refused.Error()));
			}
			const st_id Fine = Make("Fine", R"({"group_by": ["create_date:week", "by_house", "field:country_id"], "default_t_house": "x"})", R"(["name desc", "id asc"])");
			const st_id Odd = Make("Odd", "nonsense", R"({"t_house": 1})");
			CHECK(Fine != 0 && Odd != 0);
			CHECK_EQ(Share(Fine).Status, 200);
			CHECK_EQ(Share(Odd).Status, 200);
			const FJsonDoc Got = ReceivedFilters(Sal);
			CHECK(Got.size() == 2 && Got[0]["name"] == "Fine" && Got[1]["name"] == "Odd");
			const FJsonDoc Groupings = {{"group_by", {"create_date:week", "field:country_id"}}};
			CHECK_EQ(ParseJson(Got[0].value("context", "").c_str()), Groupings);
			const FJsonDoc Sorts = {"name desc", "id asc"};
			CHECK_EQ(ParseJson(Got[0].value("sort", "").c_str()), Sorts);
			CHECK_EQ(Got[1].value("context", ""), "{}");
			CHECK_EQ(Got[1].value("sort", ""), "[]"); // what is no order is not passed on either
		});

		Run("saved searches: a screen starts with one, which is its owner's alone unless it is nobody's", []
		{
			const FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const auto Make = [&](const char* Name, st_id Screen, const char* Model)
			{ return On(Sal, "ir.filters", "create", {{"values", {{"name", Name}, {"model_id", Model}, {"is_default", true}, {"action_id", Screen}, {"company_id", World.Company}}}}).Body.value("id", st_id{0}); };
			using FDefaults = std::map<std::string, st_id>; // name, and the screen it is for
			const auto Defaults = [&](const Server::FHeaders& Who)
			{
				FDefaults Got;
				for (const FJsonDoc& One : ReceivedFilters(Who))
				{
					if (One.value("is_default", false))
					{
						Got[One.value("name", "")] = One.value("action_id", st_id{-1});
					}
				}
				return Got;
			};
			const st_id First = Make("First", 7, "res.partner");
			const st_id Order = Make("Order", 7, "sale.order");
			CHECK(First != 0 && Order != 0);
			CHECK(Make("Other screen", 8, "res.partner") != 0);
			CHECK(Make("Every screen", 0, "res.partner") != 0);
			AsSystem([&](FEnv& Env)
			{
				const auto Keep = [&](const char* Name, const FValue& Whose)
				{ Base::Create(Env["ir.filters"], Env.Vals({{"name", Name}, {"model_id", "res.partner"}, {"user_id", Whose}, {"is_default", true}, {"action_id", 7}})); };
				Keep("Everybody's", FValue());
				Keep("Eva's", FValue::Ref(World.Eva));
				Env.Commit();
			});
			CHECK(Defaults(Sal) == (FDefaults{{"First", 7}, {"Other screen", 8}, {"Every screen", 0}, {"Everybody's", 7}}));
			CHECK(Defaults(Eva) == (FDefaults{{"Eva's", 7}, {"Everybody's", 7}})); // Sal's are shared with her, and not what her screen starts with
			// A later one for the same screen takes its place, in making it and in changing one there is.
			const st_id Second = Make("Second", 7, "res.partner");
			CHECK(Defaults(Sal) == (FDefaults{{"Second", 7}, {"Other screen", 8}, {"Every screen", 0}, {"Everybody's", 7}}));
			CHECK_EQ(On(Sal, "ir.filters", "write", FJsonDoc{{"ids", {First}}, {"values", {{"is_default", true}}}}).Status, 200);
			CHECK(Defaults(Sal) == (FDefaults{{"First", 7}, {"Other screen", 8}, {"Every screen", 0}, {"Everybody's", 7}}));
			CHECK_EQ(Defaults(Eva).size(), size_t{2});
			const FJsonDoc Kept = On(Sal, "ir.filters", "read", FJsonDoc{{"ids", {Second, Order}}, {"fields", {"is_default"}}}).Body["records"];
			CHECK(!Kept[0].value("is_default", true) && Kept[1].value("is_default", false));
		});

		Run("saved searches: one that comes back or changes hands takes the place of the default there, and each company keeps its own", []
		{
			const FLoginWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Other = Base::Create(Env["res.company"], Env.Vals({{"name", "Elsewhere"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
				const auto Keep = [&](const char* Name, st_id Whose, st_id Company)
				{
					return Base::Create(Env["ir.filters"], Env.Vals({{"name", Name}, {"model_id", "res.partner"}, {"user_id", (Whose != 0) ? FValue::Ref(Whose) : FValue()}, {"company_id", (Company != 0) ? FValue::Ref(Company) : FValue()}, {"is_default", true}, {"action_id", 7}}));
				};
				const auto IsFirst = [](const FRecordset& One)
				{ return One.Get("is_default").AsBool(); };
				const FRecordset Old = Keep("Old", World.Sal, 0);
				Base::Write(Old, Env.Vals({{"active", false}}));
				const FRecordset New = Keep("New", World.Sal, 0);
				Base::Write(Old, Env.Vals({{"action_id", 7}})); // put away, it takes nobody's place
				CHECK(IsFirst(Old) && IsFirst(New));
				Base::Write(Old, Env.Vals({{"active", true}}));
				CHECK(IsFirst(Old) && !IsFirst(New));
				const FRecordset Given = Keep("Given", World.Eva, 0);
				CHECK(IsFirst(Old) && IsFirst(Given));
				Base::Write(Given, Env.Vals({{"user_id", FValue::Ref(World.Sal)}}));
				CHECK(!IsFirst(Old) && IsFirst(Given));
				// Nobody's: one for each company, and one for all of them.
				const FRecordset Here = Keep("Here", 0, World.Company);
				const FRecordset There = Keep("There", 0, Other);
				const FRecordset Everywhere = Keep("Everywhere", 0, 0);
				CHECK(IsFirst(Here) && IsFirst(There) && IsFirst(Everywhere) && IsFirst(Given));
				Base::Write(There, Env.Vals({{"company_id", FValue::Ref(World.Company)}}));
				CHECK(!IsFirst(Here) && IsFirst(There) && IsFirst(Everywhere));
			});
		});

		Run("saved searches: at most 500 received filters, in name and id order", []
		{
			FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const auto Add = [&](int First, int Last)
			{
				AsSystem([&](FEnv& Env)
				{
					std::vector<FVals> Rows;
					for (int Index = First; Index < Last; ++Index)
					{
						Rows.push_back(Env.Vals({{"name", std::format("Cap {:03}", Index)}, {"model_id", "res.partner"}, {"user_id", FValue::Ref(World.Sal)}, {"domain", "[]"}}));
					}
					Env["ir.filters"].CreateMany(Rows);
					Env.Commit();
				});
			};
			Add(0, 500);
			const std::vector<std::string> Exactly = ReceivedFilterNames(Sal);
			CHECK(Exactly.size() == 500 && Exactly.front() == "Cap 000" && Exactly.back() == "Cap 499");
			Add(500, 501);
			const std::vector<std::string> Capped = ReceivedFilterNames(Sal);
			CHECK(Capped.size() == 500 && Capped.front() == "Cap 000" && Capped.back() == "Cap 499");
		});
	}

	// Server, address and client actions: what each does, who may run it, and what is never kept.
	void OtherActionTests()
	{
		Run("server actions: run as the person on the records they chose, with their rights; all or nothing", []
		{
			FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			st_id Orders = 0;
			st_id Partners = 0;
			st_id Managers = 0;
			AsSystem([&](FEnv& Env)
			{
				Orders = Env.Ref("sale.model_sale_order").Id();
				Partners = Env.Ref("base.model_res_partner").Id();
				Managers = Env.Ref("base.group_erp_manager").Id();
			});
			const auto Make = [&](const FJsonDoc& Values)
			{ return On(Admin, "ir.actions.server", "create", {{"values", Values}}); };
			const auto Name = [&](st_id Order)
			{
				std::string Got;
				AsSystem([&](FEnv& Env)
				{ Got = std::string(Env["sale.order"].Browse({Order}).Get("name").AsStr()); });
				return Got;
			};
			const st_id Rename = Make({{"name", "Rename"}, {"model_id", Orders}, {"update_path", "name"}, {"value", "\"Renamed\""}, {"binding_model_id", Orders}}).Body.value("id", st_id{0});
			CHECK(Rename != 0);
			const auto Run = [&](const Server::FHeaders& Who, const char* Model, st_id Action, const FJsonDoc& Ids)
			{ return On(Who, Model, "run_action", {{"action", Action}, {"ids", Ids}}); };
			CHECK_EQ(Run(Sal, "sale.order", Rename, {World.Own}).Status, 200);
			CHECK_EQ(Name(World.Own), "Renamed");
			// Somebody else's order among them: refused, and the own one is left as it was.
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["sale.order"].Browse({World.Own}), Env.Vals({{"name", "O-own"}}));
				Env.Commit();
			});
			CHECK(Run(Sal, "sale.order", Rename, {World.Own, World.Other}).Status >= 400);
			CHECK_EQ(Name(World.Own), "O-own");
			CHECK_EQ(Name(World.Other), "O-other");
			CHECK(Run(Nia, "sale.order", Rename, {World.Own}).Status >= 400); // no right to orders at all
			CHECK_EQ(Name(World.Own), "O-own");
			// Not for one's roles, of another model, or not there: one answer for all three.
			const st_id Managed = Make({{"name", "Managed"}, {"model_id", Orders}, {"update_path", "name"}, {"value", "\"x\""}, {"group_ids", {Managers}}, {"binding_model_id", Orders}}).Body.value("id", st_id{0});
			const st_id OfPartners = Make({{"name", "Partners"}, {"model_id", Partners}, {"update_path", "name"}, {"value", "\"x\""}, {"binding_model_id", Orders}}).Body.value("id", st_id{0}); // bound to orders, of partners
			const FRemote Missing = Run(Sal, "sale.order", 99999, {World.Own});
			CHECK_EQ(Missing.Status, 404);
			for (const st_id Hidden : {Managed, OfPartners})
			{
				const FRemote Got = Run(Sal, "sale.order", Hidden, {World.Own});
				CHECK_EQ(Got.Status, 404);
				CHECK(Has(Got.Error(), "there is no server action") && Has(Missing.Error(), "there is no server action"));
			}
			CHECK_EQ(Name(World.Own), "O-own");
			CHECK_EQ(Run(Admin, "sale.order", Managed, {World.Own}).Status, 200);
			CHECK_EQ(Name(World.Own), "x");
			// The Actions menu of orders: what the person may run, and nothing of their roles' that they lack.
			const auto Offered = [&](const Server::FHeaders& Who)
			{
				std::set<std::string> Names;
				const FRemote Views = On(Who, "sale.order", "get_views"); // kept: a loop over a part of a temporary reads freed memory
				for (const FJsonDoc& One : Views.Body["actions"])
				{
					Names.insert(One.value("name", ""));
				}
				return Names;
			};
			CHECK(Offered(Sal) == (std::set<std::string>{"Rename"}));
			CHECK(Offered(Admin) == (std::set<std::string>{"Managed", "Rename"}));
		});
		Run("server actions: a method of the model, or several actions in turn; what may not be saved", []
		{
			FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			st_id Orders = 0;
			AsSystem([&](FEnv& Env)
			{ Orders = Env.Ref("sale.model_sale_order").Id(); });
			const auto Make = [&](const FJsonDoc& Values)
			{ return On(Admin, "ir.actions.server", "create", {{"values", Values}}); };
			const auto Id = [](const FRemote& Got)
			{ return Got.Body.value("id", st_id{0}); };
			const st_id Confirm = Id(Make({{"name", "Confirm"}, {"model_id", Orders}, {"state", "method"}, {"method", "confirm"}}));
			const st_id Note = Id(Make({{"name", "Note"}, {"model_id", Orders}, {"update_path", "note"}, {"value", "\"seen\""}, {"sequence", 9}}));
			const st_id Both = Id(Make({{"name", "Both"}, {"model_id", Orders}, {"state", "multi"}, {"child_ids", {Confirm, Note}}}));
			CHECK(Confirm && Note && Both);
			const FRemote Ran = On(Sal, "sale.order", "run_action", {{"action", Both}, {"ids", {World.Own}}});
			CHECK_EQ(Ran.Status, 200);
			CHECK_EQ(Ran.Body["result"], FJsonDoc(true)); // the last answer that is not null: confirm's, Note running after it says nothing
			CHECK_EQ(On(Sal, "sale.order", "run_action", {{"ids", {World.Own}}}).Status, 400);
			CHECK(Strata::HasPart(On(Sal, "sale.order", "run_action", {{"action", "Both"}, {"ids", {World.Own}}}).Error(), "is the id of a server action"));
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = Env["sale.order"].Browse({World.Own});
				CHECK_EQ(Order.Get("state").AsStr(), "sale");
				CHECK_EQ(Order.Get("note").AsStr(), "seen");
			});
			// Refused when saved: an internal method or none, a field that is not there, a value that is not JSON, no children, a cycle.
			for (const FJsonDoc& Wrong : {FJsonDoc{{"state", "method"}, {"method", "_default_company"}}, FJsonDoc{{"state", "method"}, {"method", "name"}}, FJsonDoc{{"state", "method"}, {"method", "no_such"}}, FJsonDoc{{"state", "method"}},
			                              FJsonDoc{{"update_path", "no_such"}, {"value", "1"}}, FJsonDoc{{"update_path", "partner_id.name"}, {"value", "\"x\""}}, FJsonDoc{{"update_path", "id"}, {"value", "1"}},
			                              FJsonDoc{{"update_path", "name"}, {"value", "not json"}}, FJsonDoc{{"state", "multi"}}})
			{
				FJsonDoc Values = Wrong;
				Values["name"] = "Wrong";
				Values["model_id"] = Orders;
				CHECK_EQ(Make(Values).Status, 422);
			}
			CHECK(Strata::HasPart(On(Admin, "ir.actions.server", "write", FJsonDoc{{"ids", {Both}}, {"values", {{"child_ids", {Confirm, Both}}}}}).Error(), "back to itself"));
			st_id Partners = 0;
			AsSystem([&](FEnv& Env)
			{ Partners = Env.Ref("base.model_res_partner").Id(); });
			const st_id OfPartners = Id(Make({{"name", "Of partners"}, {"model_id", Partners}, {"update_path", "name"}, {"value", "\"x\""}}));
			CHECK(Strata::HasPart(Make({{"name", "Mixed"}, {"model_id", Orders}, {"state", "multi"}, {"child_ids", {Note, OfPartners}}}).Error(), "all of its own model"));
			// Eight actions under the first at the most.
			st_id Chain = Note;
			st_id Lowest = 0;
			for (int Level = 1; Level <= 8; ++Level)
			{
				Chain = Id(Make({{"name", "Level"}, {"model_id", Orders}, {"state", "multi"}, {"child_ids", {Chain}}}));
				CHECK(Chain != 0);
				Lowest = Lowest == 0 ? Chain : Lowest;
			}
			CHECK_EQ(On(Sal, "sale.order", "run_action", {{"action", Chain}, {"ids", {World.Own}}}).Status, 200);
			// One put in at the lower end is saved, as nothing deep is under it. The chain over it is too deep now and stops when
			// it runs, before anything is changed (618).
			const auto NoteOfOrder = [&World]
			{
				std::string Said;
				AsSystem([&](FEnv& Env)
				{ Said = Env["sale.order"].Browse({World.Own}).Get("note").AsStr(); });
				return Said;
			};
			const st_id Between = Id(Make({{"name", "Between"}, {"model_id", Orders}, {"state", "multi"}, {"child_ids", {Note}}}));
			CHECK_EQ(On(Admin, "ir.actions.server", "write", FJsonDoc{{"ids", {Lowest}}, {"values", {{"child_ids", {Between}}}}}).Status, 200);
			CHECK_EQ(On(Sal, "sale.order", "write", {{"ids", {World.Own}}, {"values", {{"note", "before"}}}}).Status, 200);
			const FRemote Deep = On(Sal, "sale.order", "run_action", {{"action", Chain}, {"ids", {World.Own}}});
			CHECK_EQ(Deep.Status, 400);
			CHECK(Strata::HasPart(Deep.Error(), "8 actions deep at the most"));
			CHECK_EQ(NoteOfOrder(), "before");
			CHECK_EQ(On(Sal, "sale.order", "run_action", {{"action", Lowest}, {"ids", {World.Own}}}).Status, 200);
			CHECK_EQ(NoteOfOrder(), "seen");
			CHECK_EQ(On(Admin, "ir.actions.server", "write", FJsonDoc{{"ids", {Lowest}}, {"values", {{"child_ids", {Note}}}}}).Status, 200);
			CHECK(Strata::HasPart(Make({{"name", "Too deep"}, {"model_id", Orders}, {"state", "multi"}, {"child_ids", {Chain}}}).Error(), "eight actions deep"));
			// A model that is no longer there, as an app taken away leaves it, is refused at the next change.
			const st_id Lone = Id(Make({{"name", "Lone"}, {"model_id", Orders}, {"update_path", "note"}, {"value", "\"x\""}}));
			PutRaw("ir_act_server", Lone, "model_name", FValue("t.gone"));
			CHECK(Strata::HasPart(On(Admin, "ir.actions.server", "write", FJsonDoc{{"ids", {Lone}}, {"values", {{"value", "\"again\""}}}}).Error(), "not installed"));
			const st_id Outer = Id(Make({{"name", "Outer"}, {"model_id", Orders}, {"state", "multi"}, {"child_ids", {Both}}}));
			CHECK(Outer != 0);
			CHECK(On(Admin, "ir.actions.server", "write", FJsonDoc{{"ids", {Both}}, {"values", {{"child_ids", {Note, Outer}}}}}).Status >= 400);
			// Nobody but settings administrators sees or changes the actions themselves.
			CHECK(On(Sal, "ir.actions.server", "read", FJsonDoc{{"ids", {Note}}, {"fields", {"name"}}}).Status >= 400);
			CHECK(On(Sal, "ir.actions.server", "create", FJsonDoc{{"values", {{"name", "Mine"}, {"model_id", Orders}, {"update_path", "name"}, {"value", "\"x\""}}}}).Status >= 400);
		});
		Run("address and client actions: only web addresses and Strata's own are kept; menus give what each needs", []
		{
			FLoginWorld const World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const std::string Longest = "https://strata.example/" + std::string(2048 - 23, 'a');
			CHECK_EQ(On(Admin, "ir.actions.act_url", "create", {{"values", {{"name", "Long"}, {"url", Longest}}}}).Status, 200);
			CHECK_EQ(On(Admin, "ir.actions.act_url", "create", {{"values", {{"name", "Long"}, {"url", Longest + "a"}}}}).Status, 422);
			CHECK_EQ(On(Admin, "ir.actions.act_url", "create", {{"values", {{"name", "Home"}, {"url", "/"}}}}).Status, 200);
			for (const char* Bad : {"https://x.example/\x7f", "javascript:alert(1)", "//elsewhere.example", "data:text/html,x", "https://", "http:///x", "/a b", "/\\\\elsewhere", " https://x.example", "ftp://x.example", ""})
			{
				CHECK_EQ(On(Admin, "ir.actions.act_url", "create", {{"values", {{"name", "Bad"}, {"url", Bad}}}}).Status, 422);
			}
			CHECK_EQ(RunningAddressTaken([&](const std::string& Bad)
			{ return On(Admin, "ir.actions.act_url", "create", {{"values", {{"name", "Bad"}, {"url", Bad}}}}).Status; }),
			         std::string());
			const st_id Site = On(Admin, "ir.actions.act_url", "create", {{"values", {{"name", "Site"}, {"url", "https://strata.example/help"}}}}).Body.value("id", st_id{0});
			const st_id Own = On(Admin, "ir.actions.act_url", "create", {{"values", {{"name", "Own"}, {"url", "/a/1"}, {"target", "self"}}}}).Body.value("id", st_id{0});
			const st_id Note = On(Admin, "ir.actions.client", "create", {{"values", {{"name", "Note"}, {"tag", "display_notification"}, {"params", R"({"message": "Hello"})"}}}}).Body.value("id", st_id{0});
			CHECK(Site && Own && Note);
			const st_id Unsafe = On(Admin, "ir.actions.act_url", "create", {{"values", {{"name", "Unsafe"}, {"url", "https://strata.example"}}}}).Body.value("id", st_id{0});
			PutRaw("ir_act_url", Unsafe, "url", FValue("javascript:alert(1)")); // as a database brought from elsewhere could hold
			st_id Run = 0;
			st_id Managed = 0;
			st_id OfActions = 0;
			st_id GoneModel = 0;
			AsSystem([&](FEnv& Env)
			{
				const auto Server = [&](const char* Name, const char* Model, const std::vector<st_id>& Groups)
				{
					return Base::Create(Env["ir.actions.server"], Env.Vals({{"name", Name}, {"model_id", FValue::Ref(Env.Ref(Model).Id())}, {"update_path", "name"}, {"value", "\"x\""}, {"group_ids", FValue::Ids(Groups)}})).Id();
				};
				Run = Server("Run", "sale.model_sale_order", {});
				Managed = Server("Managed", "sale.model_sale_order", {Env.Ref("base.group_erp_manager").Id()});
				OfActions = Server("Hidden model", "base.model_ir_actions_server", {}); // a model Sal may not read
				GoneModel = Server("Gone model", "sale.model_sale_order", {});
				Env.Commit();
			});
			AsSystem([&](FEnv& Env)
			{
				const st_id Root = Base::Create(Env["ir.ui.menu"], Env.Vals({{"name", "Places"}})).Id();
				for (const auto& [Label, Action] : std::vector<std::pair<const char*, std::string>>{{"Site", "ir.actions.act_url," + std::to_string(Site)}, {"Own", "ir.actions.act_url," + std::to_string(Own)}, {"Note", "ir.actions.client," + std::to_string(Note)}, {"Gone", "ir.actions.client,99999"}, {"Run", "ir.actions.server," + std::to_string(Run)}, {"Managed", "ir.actions.server," + std::to_string(Managed)}, {"Hidden model", "ir.actions.server," + std::to_string(OfActions)}, {"Unsafe", "ir.actions.act_url," + std::to_string(Unsafe)}, {"Gone model", "ir.actions.server," + std::to_string(GoneModel)}})
				{
					Base::Create(Env["ir.ui.menu"], Env.Vals({{"name", Label}, {"parent_id", FValue::Ref(Root)}, {"action", FValue(std::string_view(Action))}}));
				}
				Env.Commit();
			});
			PutRaw("ir_act_server", GoneModel, "model_name", FValue("t.gone")); // as an app taken away leaves it
			std::map<std::string, FJsonDoc> Leads;
			const FRemote Menus = AskAs(Sal, "GET", "/api/menus");
			for (const FJsonDoc& Menu : Menus.Body)
			{
				for (const FJsonDoc& Child : Menu.value("children", FJsonDoc::array()))
				{
					Leads[Child.value("name", "")] = Child["action"];
				}
			}
			CHECK_EQ(Leads["Site"].value("url", ""), "https://strata.example/help");
			CHECK_EQ(Leads["Own"].value("target", ""), "self");
			CHECK_EQ(Leads["Note"].value("tag", ""), "display_notification");
			CHECK_EQ(Leads["Note"]["params"].value("message", ""), "Hello");
			CHECK(!Leads.contains("Gone"));
			CHECK_EQ(Leads["Run"].value("res_model", ""), "sale.order");
			CHECK_EQ(Leads["Run"].value("model", ""), "ir.actions.server");
			CHECK(!Leads.contains("Managed") && !Leads.contains("Hidden model") && !Leads.contains("Unsafe") && !Leads.contains("Gone model"));
		});
	}

	void ServerWireTestsEach()
	{
		WireTests();
		OwnAccessTests();
		SavedSearchTests();
		OtherActionTests();
	}
} // namespace

extern const FArea ServerWireTests;
constinit const FArea ServerWireTests("wire", {&AppTlink}, ServerWireTestsEach);
