// What who manages users does in Settings, and the companies a user works in.
#include "worlds/LoginWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

using namespace Strata;

namespace
{
	void SettingsTests()
	{
		Run("settings: roles read under their heading, what a role may do, a user's keys and a made-up password, for who manages users (S1)", [&]
		{
			FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			st_id Salesman = 0;
			st_id Manager = 0;
			st_id Internal = 0;
			st_id System = 0;
			st_id MakePermanentName = 0;
			AsSystem([&](FEnv& Env)
			{
				Salesman = Env.Ref("sale.group_sale_salesman").Id();
				Manager = Env.Ref("sale.group_sale_manager").Id();
				Internal = Env.Ref("base.group_user").Id();
				System = Env.Ref("base.group_system").Id();
				// A role of the database's own, built on the salesperson's, that forbids deleting order lines.
				MakePermanentName = Base::Create(Env["res.groups"], Env.Vals({{"name", "MakePermanentName"}, {"implied_ids", FValue::Ids({Salesman})}})).Id();
				Base::Create(Env["ir.model.access"], Env.Vals({{"name", "intern lines"}, {"model_id", FValue::Ref(Env.Ref("sale.model_sale_order_line").Id())}, {"group_id", FValue::Ref(MakePermanentName)}, {"perm_unlink", true}, {"mode", "forbid"}}));
				Env.Commit();
			});
			const auto Role = [&](st_id Id, const char* Field)
			{ return On(Eva, "res.groups", "read", ParseJsonWithIds(R"({"ids": [#], "fields": ["full_name", "access_summary"]})", {Id})).Body.at("records").at(0).at(Field); };
			const auto Line = [](const FJsonDoc& Summary, const char* Model)
			{
				for (const FJsonDoc& One : Summary["models"])
				{
					if (One["model"] == Model)
					{
						return One;
					}
				}
				return FJsonDoc::object();
			};
			const auto Does = [&](const FJsonDoc& Summary, const char* Model)
			{
				const FJsonDoc One = Line(Summary, Model);
				return std::string(One.value("read", false) ? "r" : "-") + (One.value("write", false) ? "w" : "-") + (One.value("create", false) ? "c" : "-") + (One.value("unlink", false) ? "d" : "-");
			};

			// A role reads under its heading, as Odoo 19 names it; a role with no heading by its name alone.
			CHECK_EQ(Role(Manager, "full_name").dump(), std::string(R"("Sales / Administrator")"));
			CHECK_EQ(Role(Salesman, "full_name").dump(), std::string(R"("Sales / User: Own Documents Only")"));
			CHECK_EQ(Role(System, "full_name").dump(), std::string(R"("Administration / Settings")"));
			CHECK_EQ(Role(Internal, "full_name").dump(), std::string(R"("Internal User")"));
			CHECK_EQ(On(Eva, "res.groups", "name_search", ParseJson(R"({"name": "Sales /"})")).Body.at("result").size(), size_t{3}); // found by the heading too

			// What a role may do counts the roles it is built on, less what is forbidden.
			const FJsonDoc Own = Role(Salesman, "access_summary");
			const FJsonDoc All = Role(Manager, "access_summary");
			const FJsonDoc Kept = Role(MakePermanentName, "access_summary");
			CHECK_EQ(Does(Own, "sale.order"), std::string("rwc-"));
			CHECK_EQ(Does(All, "sale.order"), std::string("rwcd")); // deleting orders is the administrator's own row
			CHECK_EQ(Does(Own, "sale.order.line"), std::string("rwcd"));
			CHECK_EQ(Does(Own, "res.partner"), std::string("rwc-"));
			CHECK_EQ(Does(Role(Internal, "access_summary"), "res.partner"), std::string("r---"));
			CHECK_EQ(Does(Own, "ir.rule"), std::string("----")); // not a salesperson's: no line at all
			CHECK(Line(Own, "ir.rule").empty() && Line(Own, "sale.order")["name"] == "Sales order" && Line(Own, "sale.order")["never"].empty());
			CHECK_EQ(Does(Kept, "sale.order.line"), std::string("rwc-")); // the forbid takes deleting away
			CHECK_EQ(Line(Kept, "sale.order.line")["never"].dump(), std::string(R"(["unlink"])"));
			CHECK_EQ(Does(Kept, "sale.order"), std::string("rwc-")); // and it has what the salesperson has
			CHECK(Own["rest"] == false && All["rest"] == false && Role(System, "access_summary")["rest"] == true);
			const auto Reaches = [](const FJsonDoc& Summary, const char* Text)
			{
				return std::any_of(Summary["rules"].begin(), Summary["rules"].end(), [&](const FJsonDoc& Rule)
				{ return Rule["text"] == Text && Rule["forbid"] == false && Rule["model"] == "Sales order"; });
			};
			CHECK(Reaches(Own, "Orders where the user is the salesperson, or nobody is") && !Reaches(Own, "Every order"));
			CHECK(Reaches(All, "Orders where the user is the salesperson, or nobody is") && Reaches(All, "Every order"));
			// Nobody writes it, and it is not there for someone who does not manage users.
			CHECK_EQ(On(Eva, "res.groups", "write", ParseJsonWithIds(R"({"ids": [#], "values": {"access_summary": {"models": []}}})", {MakePermanentName})).Status, 422);
			CHECK_EQ(On(Sal, "res.groups", "read", ParseJsonWithIds(R"({"ids": [#], "fields": ["access_summary"]})", {Salesman})).Status, 404);

			// The screens: for who manages users, with the client's widgets named and no New or Delete on roles.
			const auto Screen = [&](const char* Model, const char* Kind)
			{ return On(Eva, Model, "get_views", FJsonDoc{{"views", FJsonDoc::array({FJsonDoc::array({false, Kind})})}}).Body.at("views").at(Kind).value("arch", std::string()); };
			CHECK(Has(Screen("res.users", "form"), R"(widget="roles")") && Has(Screen("res.users", "form"), R"(<widget name="user_access")"));
			CHECK(Has(Screen("res.groups", "form"), R"(widget="role_rights")") && Has(Screen("res.groups", "form"), R"(create="0")") && Has(Screen("res.groups", "list"), R"(delete="0")"));

			// A new user is made from the screen's values; who holds a role is changed from the role's side too.
			const FRemote Made = On(Eva, "res.users", "create", ParseJsonWithIds(R"({"values": {"name": "Tom Reyes", "login": "tom", "group_ids": [#]}})", {Salesman}));
			CHECK_EQ(Made.Status, 200);
			const st_id Tom = Made.Body.value("id", int64_t{0});
			CHECK_EQ(On(Eva, "res.groups", "write", ParseJsonWithIds(R"({"ids": [#], "values": {"user_ids": {"add": [#]}}})", {MakePermanentName, Tom})).Status, 200);
			CHECK(Has(On(Eva, "res.users", "read", ParseJsonWithIds(R"({"ids": [#], "fields": ["group_ids"]})", {Tom})).Body.at("records").at(0).at("group_ids").dump(), std::to_string(MakePermanentName)));

			// A password the server makes up: said once, 16 characters, to be changed at the first login.
			const char* Give = "/api/session/password/give";
			CHECK_EQ(AskAs(Sal, "POST", Give, FJsonDoc{{"id", Tom}, {"password", SalPw}}).Status, 403);
			CHECK_EQ(AskAs(Eva, "POST", Give, FJsonDoc{{"id", Tom}, {"password", "not eva's"}}).Status, 422);
			const FRemote Given = AskAs(Eva, "POST", Give, FJsonDoc{{"id", Tom}, {"password", EvaPw}});
			const std::string First = Given.Text("password");
			CHECK(Given.Status == 200 && First.size() == 16);
			const FRemote Again = AskAs(Eva, "POST", Give, FJsonDoc{{"id", Tom}, {"password", EvaPw}});
			CHECK(Again.Status == 200 && Again.Text("password").size() == 16 && Again.Text("password") != First); // another one each time
			CHECK_EQ(In("tom", First).Status, 401);                                                               // the one before is gone
			const Server::FReply TomIn = In("tom", Again.Text("password"));
			CHECK(TomIn.Status == 200 && JsonOf(TomIn).at("must_change_password") == true);
			const FRemote Typed = AskAs(Eva, "POST", Give, FJsonDoc{{"id", Tom}, {"new", "tom's typed password"}, {"password", EvaPw}});
			CHECK(Typed.Status == 200 && !Typed.Body.contains("password"));                                          // one that was typed is not said back
			CHECK_EQ(AskAs(Eva, "POST", Give, FJsonDoc{{"id", Tom}, {"new", ""}, {"password", EvaPw}}).Status, 422); // an empty one is not "make one up"

			// A user's keys, for who may take them away: which there are, never the keys.
			const char* Of = "/api/session/apikeys/of";
			const FRemote Key = AskAs(Sal, "POST", "/api/session/apikeys", FJsonDoc{{"name", "stock sync"}, {"password", SalPw}});
			CHECK_EQ(Key.Status, 200);
			const FRemote Seen = AskAs(Eva, "POST", Of, FJsonDoc{{"id", World.Sal}});
			CHECK(Seen.Status == 200 && Seen.Body.size() == 1 && Seen.Body[0]["name"] == "stock sync" && Seen.Body[0]["id"] == Key.Body["id"]);
			CHECK(!Has(Seen.Body.dump(), Key.Body.value("key", std::string("?"))) && (Seen.Body.empty() || !Seen.Body[0].contains("key")));
			CHECK_EQ(AskAs(Eva, "POST", Of, FJsonDoc{{"id", World.Nia}}).Body.dump(), std::string("[]"));
			CHECK_EQ(AskAs(Sal, "POST", Of, FJsonDoc{{"id", World.Sal}}).Status, 403); // his own are under /api/session/apikeys
			CHECK_EQ(AskAs(Nia, "POST", Of, FJsonDoc{{"id", World.Sal}}).Status, 403);
			CHECK_EQ(AskAs(Eva, "POST", Of, ParseJson("{}")).Status, 422);
			CHECK_EQ(AskAs(Eva, "GET", Of).Status, 405);
			CHECK_EQ(AskAs(Server::FHeaders{{"Authorization", "Bearer " + Key.Text("key")}}, "POST", Of, FJsonDoc{{"id", World.Sal}}).Status, 403); // not with a key
			CHECK_EQ(AskAs(Eva, "POST", "/api/session/apikeys/revoke", FJsonDoc{{"id", Key.Body["id"]}}).Status, 200);
			CHECK_EQ(AskAs(Eva, "POST", Of, FJsonDoc{{"id", World.Sal}}).Body.dump(), std::string("[]"));

			AsSystem([&](FEnv& Env) { // the world is left as it was found
				Base::Unlink(Env["res.users"].Browse({Tom}));
				Base::Unlink(Base::Search(Env["ir.model.access"], FDomain{{.Field = "group_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(MakePermanentName)}}));
				Base::Unlink(Env["res.groups"].Browse({MakePermanentName}));
				Env.Commit();
			});
		});

		Run("companies: a session works in the companies it ticked, a contact lists several, and a link the record's companies do not all share is refused (M1)", [&]
		{
			FLoginWorld World;
			MultiCompany(true);
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			Server::FHeaders Admin = LogIn("admin", AdminPw);
			st_id South = 0;
			st_id AdminId = 0;
			const auto Theirs = [&](std::initializer_list<st_id> Companies)
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Env["res.users"].Browse({AdminId}), Env.Vals({{"company_ids", FValue::Ids(Companies)}}));
					Env.Commit();
				});
			};
			AsSystem([&](FEnv& Env)
			{
				South = Base::Create(Env["res.company"], Env.Vals({{"name", "South"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
				AdminId = Env.Ref("base.user_admin").Id();
				Env.Commit();
			});
			Theirs({World.Company, South});
			const char* Pick = "/api/session/companies";
			const std::string Main = std::to_string(World.Company);
			const std::string Other = std::to_string(South);
			const auto Working = [&](const Server::FHeaders& Who)
			{ return AskAs(Who, "GET", "/api/session").Body.at("allowed_company_ids").dump(); };
			const auto Choose = [&](const Server::FHeaders& Who, std::initializer_list<st_id> Companies)
			{ return AskAs(Who, "POST", Pick, FJsonDoc{{"ids", IdList(Companies)}}); };
			const auto Saying = [](std::initializer_list<st_id> Companies)
			{ return FJsonDoc{{"allowed_company_ids", IdList(Companies)}}; };
			const auto Sees = [&](const Server::FHeaders& Who, const char* Model, st_id Id, const FJsonDoc& Context = FJsonDoc::object())
			{
				const FRemote Got = On(Who, Model, "count", FJsonDoc{{"domain", FJsonDoc::array({FJsonDoc::array({"id", "=", Id})})}, {"context", Context}});
				return Got.Status == 200 && Got.Body.value("count", 0) == 1;
			};

			// Until it chooses, a session works in its user's own company alone; the picker is told all of theirs by name.
			const FRemote Me = AskAs(Admin, "GET", "/api/session");
			CHECK(Me.Status == 200 && Me.Body["allowed_company_ids"].dump() == "[" + Main + "]" && Me.Body["companies"].size() == 2 && Me.Body["company_ids"].size() == 2);
			CHECK(Has(Me.Body["companies"].dump(), "South"));
			// The choice is kept with the session, the current one first; a company said twice counts once.
			const FRemote Both = Choose(Admin, {South, World.Company, South});
			CHECK(Both.Status == 200 && Both.Body["allowed_company_ids"].dump() == "[" + Other + "," + Main + "]");
			CHECK_EQ(Working(Admin), "[" + Other + "," + Main + "]");
			CHECK_EQ(Working(LogIn("admin", AdminPw)), "[" + Main + "]"); // another session of the same user chooses for itself
			// A company that is not theirs and one that does not exist are refused in the same words, and nothing is kept.
			const FRemote NotHis = Choose(Sal, {South});
			const FRemote NoSuch = Choose(Sal, {987654});
			CHECK(NotHis.Status == 403 && NoSuch.Status == 403);
			CHECK(Has(NotHis.Error(), "is not one of the companies you work in") && Has(NoSuch.Error(), "is not one of the companies you work in"));
			CHECK_EQ(Choose(Sal, {World.Company, South}).Status, 403);
			CHECK_EQ(Working(Sal), "[" + Main + "]");
			CHECK_EQ(AskAs(Admin, "POST", Pick, ParseJson("{}")).Status, 422);
			CHECK_EQ(AskAs(Admin, "POST", Pick, ParseJson(R"({"ids": []})")).Status, 422);
			CHECK_EQ(AskAs(Admin, "POST", Pick, ParseJson(R"({"ids": ["1"]})")).Status, 422);
			CHECK_EQ(AskAs(Admin, "POST", Pick, ParseJson(R"({"ids": 1})")).Status, 422);
			CHECK_EQ(AskAs(Admin, "GET", Pick).Status, 405);
			const FRemote Key = AskAs(Admin, "POST", "/api/session/apikeys", FJsonDoc{{"name", "books"}, {"password", AdminPw}});
			const Server::FHeaders Keyed{{"Authorization", "Bearer " + Key.Text("key")}};
			CHECK(Key.Status == 200 && Choose(Keyed, {South}).Status == 403);                               // a key says its companies with each request
			CHECK_EQ(AskAs(Keyed, "GET", "/api/session").Body.at("allowed_company_ids").size(), size_t{2}); // and until then works in all of them

			// A new order starts in the current company, and a list shows the orders of the companies ticked.
			const FRemote Made = On(Admin, "sale.order", "create", FJsonDoc{{"values", {{"partner_id", World.Partner}}}});
			CHECK_EQ(Made.Error(), std::string());
			const st_id SouthOrder = Made.Status == 200 ? Made.Body.value("id", st_id{0}) : 0;
			const FRemote Where = On(Admin, "sale.order", "read", ParseJsonWithIds(R"({"ids": [#], "fields": ["company_id"]})", {SouthOrder}));
			CHECK(Where.Status == 200 && Where.Body["records"].size() == 1 && Where.Body["records"][0]["company_id"]["id"] == South);
			CHECK(Sees(Admin, "sale.order", SouthOrder) && Sees(Admin, "sale.order", World.Own));
			CHECK_EQ(Choose(Admin, {World.Company}).Status, 200);
			CHECK(!Sees(Admin, "sale.order", SouthOrder) && Sees(Admin, "sale.order", World.Own));
			// A list of linked records names the ones its reader may read: a customer's orders are those of the companies ticked.
			const auto OrdersOf = [&](const Server::FHeaders& Who, const FJsonDoc& Context = FJsonDoc::object())
			{
				const FRemote Got = On(Who, "res.partner", "read", FJsonDoc{{"ids", IdList({World.Partner})}, {"fields", {"order_ids"}}, {"context", Context}});
				return Got.Status == 200 && Got.Body["records"].size() == 1 ? Got.Body["records"][0]["order_ids"].dump() : Got.Error();
			};
			const std::string SouthLast = "," + std::to_string(SouthOrder) + "]";                         // the South order was made last
			CHECK(Has(OrdersOf(Admin), std::to_string(World.Other)) && !Has(OrdersOf(Admin), SouthLast)); // only the main company is ticked now
			CHECK(Has(OrdersOf(Admin, Saying({World.Company, South})), std::to_string(World.Other)) && Has(OrdersOf(Admin, Saying({World.Company, South})), SouthLast));
			CHECK_EQ(OrdersOf(Admin, Saying({South})), "[" + std::to_string(SouthOrder) + "]");
			CHECK_EQ(OrdersOf(Sal), "[" + std::to_string(World.Own) + "]"); // and a salesperson's are their own
			// A request can say its own companies (Odoo's allowed_company_ids), for itself alone, and only the user's.
			CHECK(Sees(Admin, "sale.order", SouthOrder, Saying({South})) && !Sees(Admin, "sale.order", World.Own, Saying({South})));
			CHECK(!Sees(Admin, "sale.order", SouthOrder) && Working(Admin) == "[" + Main + "]");
			{ // also between the calls of one request: the second counts in the session's companies again
				const auto Count = [&](int Id, const FJsonDoc& Context)
				{ return FJsonDoc{{"jsonrpc", "2.0"}, {"id", Id}, {"method", "sale.order.count"}, {"params", {{"domain", FJsonDoc::array({FJsonDoc::array({"id", "=", SouthOrder})})}, {"context", Context}}}}; };
				for (const char* Route : {"/api/rpc", "/api/rpc/atomic"})
				{ // each on its own, and all in one transaction
					const FRemote Two = AskAs(Admin, "POST", Route, FJsonDoc::array({Count(1, Saying({South})), Count(2, FJsonDoc::object())}));
					CHECK(Two.Status == 200 && Two.Body.size() == 2 && Two.Body[0]["result"]["count"] == 1 && Two.Body[1]["result"]["count"] == 0);
				}
			}
			CHECK_EQ(On(Sal, "sale.order", "count", FJsonDoc{{"context", Saying({South})}}).Status, 403);
			CHECK_EQ(On(Sal, "sale.order", "count", FJsonDoc{{"context", Saying({World.Company, 987654})}}).Status, 403);
			CHECK_EQ(On(Admin, "sale.order", "count", FJsonDoc{{"context", ParseJson(R"({"allowed_company_ids": 1})")}}).Status, 400);
			CHECK_EQ(On(Admin, "sale.order", "count", FJsonDoc{{"context", ParseJson(R"({"allowed_company_ids": ["1"]})")}}).Status, 400);
			// A key works in all of its user's companies unless the request says otherwise.
			CHECK(Sees(Keyed, "sale.order", SouthOrder) && Sees(Keyed, "sale.order", World.Own) && !Sees(Keyed, "sale.order", World.Own, Saying({South})));

			// A contact lists the companies that share it; none listed: every company's.
			CHECK_EQ(Choose(Admin, {World.Company, South}).Status, 200);
			const auto Contact = [&](const char* Name, std::initializer_list<st_id> Companies)
			{
				const FRemote Got = On(Admin, "res.partner", "create", FJsonDoc{{"values", {{"name", Name}, {"company_ids", IdList(Companies)}}}});
				CHECK_EQ(Got.Error(), std::string());
				return Got.Status == 200 ? Got.Body.value("id", st_id{0}) : st_id{0};
			};
			const st_id Shared = Contact("Everyone's", {});
			const st_id SouthOnly = Contact("South's", {South});
			const st_id Two = Contact("Both's", {World.Company, South});
			CHECK(Sees(Sal, "res.partner", Shared) && Sees(Sal, "res.partner", Two) && !Sees(Sal, "res.partner", SouthOnly));
			CHECK(Sees(Admin, "res.partner", SouthOnly) && !Sees(Admin, "res.partner", SouthOnly, Saying({World.Company})) && Sees(Admin, "res.partner", Two, Saying({World.Company})));
			CHECK(Sees(Admin, "res.partner", Shared, Saying({South})) && Sees(Admin, "res.partner", SouthOnly, Saying({South})));
			// Nobody makes a contact for companies they are not working in.
			CHECK_EQ(On(Sal, "res.partner", "create", FJsonDoc{{"values", {{"name", "Planted"}, {"company_ids", IdList({South})}}}}).Status, 403);
			CHECK_EQ(On(Admin, "res.partner", "create", FJsonDoc{{"values", {{"name", "Planted"}, {"company_ids", IdList({South})}}}, {"context", Saying({World.Company})}}).Status, 403);
			CHECK(Sees(Sal, "res.partner", Two));

			// An order links only to a customer its company shares: refused with the field and the customer named.
			const auto OrderFor = [&](st_id Partner)
			{ return On(Admin, "sale.order", "create", FJsonDoc{{"values", {{"partner_id", Partner}}}}); }; // in the current company, the first ticked
			const FRemote Refused = OrderFor(SouthOnly);
			CHECK(Refused.Status == 422 && Has(Refused.Error(), "'South's' is not shared with every company this record belongs to") && Has(Refused.Error(), "Customer"));
			const FRemote Fine = OrderFor(Two);
			const FRemote Open = OrderFor(Shared);
			CHECK(Fine.Status == 200 && Open.Status == 200);
			const st_id MainOrder = Fine.Status == 200 ? Fine.Body.value("id", st_id{0}) : 0;
			const st_id OpenOrder = Open.Status == 200 ? Open.Body.value("id", st_id{0}) : 0;
			const auto Move = [&](st_id Order, const char* Field, st_id To)
			{ return On(Admin, "sale.order", "write", FJsonDoc{{"ids", IdList({Order})}, {"values", {{Field, To}}}}); };
			const FRemote Moved = Move(MainOrder, "partner_id", SouthOnly);
			CHECK(Moved.Status == 422 && Has(Moved.Error(), "is not shared with every company"));
			CHECK_EQ(Move(MainOrder, "company_id", South).Status, 200);         // both companies share the customer
			CHECK_EQ(Move(MainOrder, "partner_id", SouthOnly).Status, 200);     // and now the order is South's
			CHECK_EQ(Move(MainOrder, "company_id", World.Company).Status, 422); // which it cannot leave with that customer
			CHECK_EQ(Move(OpenOrder, "company_id", South).Status, 200);         // everyone's customer goes anywhere

			AsSystem([&](FEnv& Env) { // a record of several companies links to what all of them share; one of every company, to what every company has; a company, to what it shares
				const auto Linked = [&](std::initializer_list<st_id> Companies, st_id Partner)
				{ return Base::Create(Env["t.shared"], Env.Vals({{"name", "x"}, {"company_ids", FValue::Ids(Companies)}, {"partner_id", FValue::Ref(Partner)}})); };
				CHECK_ERROR("is not shared with every company", Linked({World.Company, South}, SouthOnly));
				CHECK(!Linked({World.Company, South}, Two).IsEmpty() && !Linked({World.Company, South}, Shared).IsEmpty());
				CHECK_ERROR("is not shared with every company", Linked({}, Two));
				CHECK(!Linked({}, Shared).IsEmpty());
				CHECK(Base::Onchange(Env["t.shared"], Env.Vals({{"company_ids", FValue::Ids({World.Company})}, {"partner_id", FValue::Ref(SouthOnly)}}), "partner_id").Raw()); // a form is checked when it is saved
				// A company's own link: the company is the record itself (412).
				const auto SetPartner = [&](st_id Company, const FValue& Partner)
				{ return Base::Write(Env["res.company"].Browse({Company}), Env.Vals({{"t_partner_id", Partner}})); };
				CHECK_ERROR("is not shared with every company", SetPartner(World.Company, FValue::Ref(SouthOnly)));
				CHECK(SetPartner(South, FValue::Ref(SouthOnly)) && SetPartner(World.Company, FValue::Ref(Two)) && SetPartner(World.Company, FValue::Ref(Shared)));
				CHECK(SetPartner(South, FValue()) && SetPartner(World.Company, FValue()));
				const FRecordset Everyones = Base::Create(Env["t.everyone"], Env.Vals({{"name", "x"}, {"partner_id", FValue::Ref(SouthOnly)}})); // nothing says whose it is: taken, as in every app built for 15 to 17
				CHECK(!Everyones.IsEmpty() && Base::Write(Everyones, Env.Vals({{"partner_id", FValue::Ref(Two)}})));
				Base::Unlink(Everyones);
				Base::Unlink(Base::Search(Env["t.shared"], FDomain()));
				Env.Commit();
			});
			// A kept choice follows the user's companies: what is no longer theirs is dropped, down to their own company.
			CHECK_EQ(Choose(Admin, {South, World.Company}).Status, 200);
			{ // and it outlives a change of password, which gives the session a new token
				const auto Change = [](const Server::FHeaders& Who, const char* Old, const char* New)
				{ return Server::Handle("POST", "/api/session/password", FJsonDoc{{"old", Old}, {"new", New}}.dump(), Who); };
				const Server::FReply Once = Change(Admin, AdminPw, "another good password");
				const Server::FHeaders Renewed = With(CookieSet(Once, "session_id"));
				CHECK(Once.Status == 200 && Working(Renewed) == "[" + Other + "," + Main + "]");
				const Server::FReply Back = Change(Renewed, "another good password", AdminPw);
				CHECK_EQ(Back.Status, 200);
				Admin = With(CookieSet(Back, "session_id"));
			}
			Theirs({World.Company});
			CHECK_EQ(Working(Admin), "[" + Main + "]");
			CHECK(!Sees(Admin, "sale.order", SouthOrder));
			Theirs({World.Company, South});
			CHECK_EQ(Choose(Admin, {South}).Status, 200);
			Theirs({World.Company});
			CHECK_EQ(Working(Admin), "[" + Main + "]");
			{ // Asked by code: a request is refused before that. Whoever does not see the contact is not told its name.
				const Host::FEnvPtr Handle = Host::NewEnvAs(AdminId);
				const FEnv Env(Handle.get());
				CHECK_ERROR("links to a record that does not exist", Base::Write(Env["res.company"].Browse({World.Company}), Env.Vals({{"t_partner_id", FValue::Ref(SouthOnly)}})));
			}

			AsSystem([&](FEnv& Env) { // the world is left as it was found
				Base::Unlink(Env["sale.order"].Browse({SouthOrder, MainOrder, OpenOrder}).Exists());
				Base::Unlink(Env["res.partner"].Browse({Shared, SouthOnly, Two}).Exists());
				Base::Unlink(Base::Search(Env["res.users.apikeys"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(AdminId)}}));
				Base::Unlink(Env["res.company"].Browse({South}));
				Env.Commit();
			});
		});

		Run("companies: a user learns of no company but theirs, and who manages users gives a company and takes it away (M2)", [&]
		{
			FLoginWorld World;
			MultiCompany(true);
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			st_id South = 0;
			st_id Usd = 0;
			st_id Shared = 0;
			AsSystem([&](FEnv& Env)
			{
				Usd = Env.Ref("base.USD").Id();
				South = Base::Create(Env["res.company"], Env.Vals({{"name", "Southern"}, {"currency_id", FValue::Ref(Usd)}})).Id();
				Base::Write(Env["res.users"].Browse({World.Nia}), Env.Vals({{"company_ids", FValue::Ids({World.Company, South})}}));                 // somebody of its own: nothing leaves a company with nobody
				Base::Write(Env["res.users"].Browse({World.Eva}), Env.Vals({{"group_ids", FValue::Ids({Env.Ref("base.group_erp_manager").Id()})}})); // Access Rights and nothing else
				Shared = Base::Create(Env["res.partner"], Env.Vals({{"name", "Two's"}, {"company_ids", FValue::Ids({World.Company, South})}})).Id();
				Env.Commit();
			});
			const std::string Main = std::to_string(World.Company);
			const std::string Other = std::to_string(South);
			const auto Me = [&](const Server::FHeaders& Who)
			{ return AskAs(Who, "GET", "/api/session").Body; };
			const auto Companies = [&](const Server::FHeaders& Who)
			{ return On(Who, "res.company", "search", FJsonDoc{{"fields", {"name"}}}).Body.dump(); };
			const auto Reads = [&](const Server::FHeaders& Who, st_id Id)
			{ return On(Who, "res.company", "read", FJsonDoc{{"ids", IdList({Id})}, {"fields", {"name"}}}); };
			const auto Change = [&](const Server::FHeaders& Who, const char* Model, st_id Id, const FJsonDoc& Values)
			{ return On(Who, Model, "write", FJsonDoc{{"ids", IdList({Id})}, {"values", Values}}); };
			const auto Kept = [&](st_id Contact)
			{
				std::vector<st_id> Out;
				AsSystem([&](FEnv& Env)
				{ Out = Env["res.partner"].Browse({Contact}).Related("company_ids").Ids(); });
				return Out;
			};

			// Another company is not there for a user: not in a list, not by its id, not as one of a contact's companies.
			CHECK(Has(Companies(Sal), "My Company") && !Has(Companies(Sal), "Southern"));
			const FRemote Hidden = Reads(Sal, South);
			const FRemote None = Reads(Sal, 987654);
			std::string Said = Hidden.Error();
			if (const size_t At = Said.find(Other); At != std::string::npos)
			{
				Said.replace(At, Other.size(), "987654");
			}
			CHECK(Hidden.Status == 403 && None.Status == 403 && Said == None.Error() && !Has(Hidden.Error(), "Southern")); // as one that does not exist
			const auto SeenOn = [&](const Server::FHeaders& Who)
			{ return On(Who, "res.partner", "read", FJsonDoc{{"ids", IdList({Shared})}, {"fields", {"company_ids"}}}).Body.at("records").at(0).at("company_ids").dump(); };
			CHECK_EQ(SeenOn(Sal), "[" + Main + "]");
			// Nor as where a colleague of two companies starts: only who manages users is told that.
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.Nia}), Env.Vals({{"company_id", FValue::Ref(South)}}));
				Env.Commit();
			});
			const FJsonDoc ByCompany = {{"groupby", {"company_id"}}, {"aggregates", {"__count"}}};
			CHECK(On(Sal, "res.users", "read", {{"ids", IdList({World.Nia})}, {"fields", {"name"}}}).Status == 200 && On(Sal, "res.users", "read_group", ByCompany).Status != 200);
			CHECK(Has(On(Eva, "res.users", "read_group", ByCompany).Body.dump(), "Southern"));
			CHECK_EQ(Change(Eva, "res.users", World.Nia, {{"company_id", World.Company}}).Status, 200);
			// What a user cannot see is not theirs to drop: a new list replaces the companies they knew of.
			CHECK_EQ(Change(Sal, "res.partner", Shared, {{"company_ids", IdList({World.Company})}}).Status, 200);
			CHECK(Kept(Shared) == (std::vector<st_id>{World.Company, South}));
			CHECK_EQ(Change(Sal, "res.partner", Shared, {{"company_ids", FJsonDoc::array()}}).Status, 200);
			CHECK(Kept(Shared) == std::vector<st_id>{South});
			{ // the same for lines: a customer's orders written back as their reader saw them leave the colleague's order where it was
				const FRemote Mine = On(Sal, "res.partner", "read", FJsonDoc{{"ids", IdList({World.Partner})}, {"fields", {"order_ids"}}});
				CHECK(Mine.Status == 200 && !Has(Mine.Body["records"][0]["order_ids"].dump(), std::to_string(World.Other)));
				CHECK_EQ(Change(Sal, "res.partner", World.Partner, {{"order_ids", Mine.Body["records"][0]["order_ids"]}}).Status, 200);
				st_id Still = 0;
				AsSystem([&](FEnv& Env)
				{ Still = Env["sale.order"].Browse({World.Other}).Related("partner_id").Id(); });
				CHECK_EQ(Still, World.Partner);
			}
			// Who manages users sees every company, to give it out.
			CHECK(Has(Companies(Eva), "My Company") && Has(Companies(Eva), "Southern"));
			CHECK_EQ(On(Eva, "res.partner", "read", FJsonDoc{{"ids", IdList({Shared})}, {"fields", {"name"}}}).Status, 403); // companies, not their records: the contact is the other company's alone now

			// Giving: from the user's side. It is there for their open session at once, to tick.
			CHECK_EQ(Change(Sal, "res.users", World.Sal, {{"company_ids", {{"add", IdList({South})}}}}).Status, 403); // not to oneself
			CHECK_EQ(Change(Sal, "res.company", World.Company, {{"user_ids", {{"add", IdList({World.Sam})}}}}).Status, 403);
			CHECK_EQ(Change(Eva, "res.users", World.Sal, {{"company_ids", {{"add", IdList({South})}}}}).Status, 200);
			CHECK(Me(Sal)["companies"].size() == 2 && Has(Me(Sal)["companies"].dump(), "Southern") && Me(Sal)["allowed_company_ids"].dump() == "[" + Main + "]");
			CHECK_EQ(Reads(Sal, South).Status, 403); // not ticked yet
			CHECK_EQ(AskAs(Sal, "POST", "/api/session/companies", FJsonDoc{{"ids", IdList({World.Company, South})}}).Status, 200);
			CHECK(Reads(Sal, South).Status == 200 && Has(Companies(Sal), "Southern") && SeenOn(Sal) == "[" + Other + "]");
			// Ticks that are kept as no list count as none, instead of failing every request of that login (593).
			st_id Login = 0;
			AsSystem([&](FEnv& Env)
			{ Login = Base::Search(Env["res.users.session"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Sal)}}.OrderBy("id desc").Limit(1)).Id(); });
			for (const char* const Text : {R"("no list")", "{}", R"(["1"])"})
			{
				PutRaw("res_users_session", Login, "companies", Text);
				CHECK(Me(Sal)["allowed_company_ids"].dump() == "[" + Main + "]" && Reads(Sal, South).Status == 403);
			}
			CHECK_EQ(AskAs(Sal, "POST", "/api/session/companies", FJsonDoc{{"ids", IdList({World.Company, South})}}).Status, 200);
			CHECK_EQ(Reads(Sal, South).Status, 200);
			// Taking away: from the company's side. Gone from the session's ticked companies at once.
			CHECK_EQ(Change(Eva, "res.company", South, {{"user_ids", {{"remove", IdList({World.Sal})}}}}).Status, 200);
			CHECK(Me(Sal)["companies"].size() == 1 && Me(Sal)["allowed_company_ids"].dump() == "[" + Main + "]");
			CHECK(Reads(Sal, South).Status == 403 && !Has(Companies(Sal), "Southern"));
			CHECK_EQ(AskAs(Sal, "POST", "/api/session/companies", FJsonDoc{{"ids", IdList({South})}}).Status, 403);
			// And the other way round: given from the company, taken from the user.
			CHECK_EQ(Change(Eva, "res.company", South, {{"user_ids", {{"add", IdList({World.Sal})}}}}).Status, 200);
			CHECK_EQ(Me(Sal)["companies"].size(), size_t{2});
			CHECK_EQ(Change(Eva, "res.users", World.Sal, {{"company_ids", {{"remove", IdList({South})}}}}).Status, 200);
			CHECK_EQ(Me(Sal)["companies"].size(), size_t{1});

			// A user's own company is one they work in: it is not taken away while it is their own, it is moved.
			const FRemote Stays = Change(Eva, "res.users", World.Sal, {{"company_ids", {{"remove", IdList({World.Company})}}}});
			CHECK(Stays.Status == 422 && Has(Stays.Error(), "must be one of the companies they work in"));
			CHECK_EQ(Change(Eva, "res.users", World.Sal, {{"company_id", South}}).Status, 422);
			const FRemote FromCompany = Change(Eva, "res.company", World.Company, {{"user_ids", {{"remove", IdList({World.Sal})}}}}); // nor from the company's side
			CHECK(FromCompany.Status == 422 && Has(FromCompany.Error(), "must be one of the companies they work in"));
			CHECK_EQ(Me(Sal)["allowed_company_ids"].dump(), "[" + Main + "]");
			CHECK_EQ(Change(Eva, "res.users", World.Sal, {{"company_ids", IdList({South})}, {"company_id", South}}).Status, 200);
			CHECK(Me(Sal)["allowed_company_ids"].dump() == "[" + Other + "]" && Me(Sal)["company_id"] == South);
			CHECK(!Has(Companies(Sal), "My Company") && Reads(Sal, World.Company).Status == 403); // the company left behind is gone like any other
			CHECK_EQ(On(Sal, "sale.order", "count", FJsonDoc::object()).Body.value("count", -1), 0);
			CHECK_EQ(Change(Eva, "res.users", World.Sal, {{"company_ids", IdList({World.Company})}, {"company_id", World.Company}}).Status, 200);
			CHECK_EQ(Me(Sal)["allowed_company_ids"].dump(), "[" + Main + "]");

			// Whoever makes a company works in it; a user made without companies works in their own.
			const FRemote Described = On(Eva, "res.company", "fields_get");
			for (const FJsonDoc& Field : Described.Body["fields"])
			{ // a company's name is its contact's, and can be typed all the same
				CHECK(Field["name"] != "name" || Field["readonly"] == false);
			}
			const FRemote Typed = On(Eva, "res.company", "onchange", FJsonDoc{{"values", {{"name", "Western"}}}, {"field", "name"}});
			CHECK(Typed.Status == 200 && !Typed.Body["value"].contains("name")); // a name typed on a new company is not taken back: its contact comes when it is saved
			CHECK_EQ(On(Sal, "res.company", "create", FJsonDoc{{"values", {{"name", "Sal's"}, {"currency_id", Usd}}}}).Status, 403);
			const FRemote West = On(Eva, "res.company", "create", FJsonDoc{{"values", {{"name", "Western"}, {"currency_id", Usd}}}});
			CHECK_EQ(West.Error(), std::string());
			CHECK(Me(Eva)["companies"].size() == 2 && Has(Me(Eva)["companies"].dump(), "Western"));
			const FRemote Tim = On(Eva, "res.users", "create", FJsonDoc{{"values", {{"name", "Tim"}, {"login", "tim"}}}});
			CHECK_EQ(Tim.Error(), std::string());
			const st_id TimId = Tim.Status == 200 ? Tim.Body.value("id", st_id{0}) : 0;
			const st_id WestId = West.Status == 200 ? West.Body.value("id", st_id{0}) : 0;
			const FRemote Works = On(Eva, "res.users", "read", FJsonDoc{{"ids", IdList({TimId})}, {"fields", {"company_ids"}}});
			CHECK(Works.Status == 200 && Works.Body["records"][0]["company_ids"].dump() == "[" + Main + "]");

			AsSystem([&](FEnv& Env) { // the world is left as it was found
				Base::Unlink(Env["res.users"].Browse({TimId}).Exists());
				Base::Write(Env["res.users"].Browse({World.Eva}), Env.Vals({{"company_ids", FValue::Ids({World.Company})}}));
				Base::Unlink(Env["res.partner"].Browse({Shared}));
				Base::Unlink(Env["res.company"].Browse({South, WestId}).Exists());
				Env.Commit();
			});
		});
	}

	void AccessSettingsTestsEach()
	{
		SettingsTests();
	}
} // namespace

extern const FArea AccessSettingsTests;
constinit const FArea AccessSettingsTests("settings", {}, AccessSettingsTestsEach);
