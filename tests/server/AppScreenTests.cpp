// The screens apps bring themselves (ir.client.screen; src/server/ServerScreens.cpp): who is told of one, by the list the client
// asks for and by an action that opens it, which programs are taken for one, and who may make one.
#include "worlds/LoginWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"

#include <cstddef>
#include <cstdint>

using namespace Strata;

STRATA_STATIC_APP(AppTscreen, "tscreen", "1.0", "sale")
{
	App.Route("/tscreen", ST_ROUTE_PUBLIC, [](FEnv, const FRouteRequest&, FRouteReply& Reply)
	{
		Reply.Status = 200;
		Reply.ContentType = "text/javascript";
		Reply.Body = "export function mount() {}";
	});
	App.Data("static/map.svg", "<svg/>");
	App.Data("data/screens.xml", R"(<odoo>
	<record id="screen_sales" model="ir.client.screen">
		<field name="name">Sales map</field><field name="tag">tscreen.sales</field><field name="module">/tscreen/sales.js</field><field name="bar">view</field><field name="sequence">20</field>
		<field name="group_ids" eval="[(6, 0, [ref('sale.group_sale_salesman')])]"/>
	</record>
	<record id="screen_all" model="ir.client.screen">
		<field name="name">Map</field><field name="tag">tscreen.all</field><field name="module">/tscreen/map-2.min.js</field><field name="icon">tscreen,static/map.svg</field><field name="bar">always</field><field name="sequence">5</field>
	</record>
	<record id="screen_lost" model="ir.client.screen">
		<field name="name">Lost</field><field name="tag">tscreen.lost</field><field name="module">/nobody/lost.js</field>
	</record>
	<record id="open_sales" model="ir.actions.client"><field name="name">Sales map</field><field name="tag">tscreen.sales</field></record>
	<record id="open_lost" model="ir.actions.client"><field name="name">Lost</field><field name="tag">tscreen.lost</field></record>
	<record id="open_all" model="ir.actions.client"><field name="name">Map</field><field name="tag">tscreen.all</field></record>
	<menuitem id="menu_maps" name="Maps"><menuitem id="menu_sales" name="By sales" action="open_sales"/><menuitem id="menu_lost" name="By loss" action="open_lost"/><menuitem id="menu_all" name="By all" action="open_all"/></menuitem>
</odoo>)");
}

namespace
{
	FJsonDoc ScreensOf(const Server::FHeaders& Who)
	{
		const FRemote Got = AskAs(Who, "GET", "/api/screens");
		CHECK_EQ(Got.Status, 200);
		return Got.Body;
	}
	std::string TagsOf(const Server::FHeaders& Who)
	{
		std::string Out;
		for (const FJsonDoc& One : ScreensOf(Who))
		{
			Out += One["tag"].get<std::string>() + " ";
		}
		return Out;
	}

	void ServerAppScreenTestsEach()
	{
		Run("app screens: each person is given those for their roles, in order, and is told of no other", []
		{
			FLoginWorld const World(true, {"sale", "tscreen"});
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			CHECK_EQ(TagsOf(Sal), "tscreen.all tscreen.sales ");
			CHECK_EQ(TagsOf(Nia), "tscreen.all ");
			const FJsonDoc Map = ScreensOf(Nia)[0];
			CHECK(Map["name"] == "Map" && Map["module"] == "/tscreen/map-2.min.js" && Map["bar"] == "always" && Map["icon"].get<std::string>().starts_with("data:image/svg+xml") && Map.size() == 5);
			const FJsonDoc Sales = ScreensOf(Sal)[1];
			CHECK(Sales["bar"] == "view" && Sales["icon"] == FJsonDoc(""));
			// An action that opens one is there for the same people, and says nothing of it to the others.
			const auto Entries = [](const Server::FHeaders& Who)
			{
				const std::string Menus = AskAs(Who, "GET", "/api/menus").Body.dump();
				std::string Out;
				for (const char* Name : {"By sales", "By loss", "By all"})
				{
					Out += Has(Menus, Name) ? std::string(Name) + ", " : "";
				}
				CHECK_EQ(Has(Menus, "tscreen.sales"), Has(Menus, "By sales"));
				return Out;
			};
			CHECK_EQ(Entries(Sal), "By sales, By all, ");
			CHECK_EQ(Entries(Nia), "By all, ");
			// Named in the language that is asked for.
			AddFrench("ir.client.screen,tscreen.screen_all", "Map", "Carte");
			CHECK_EQ(AskAs(Nia, "POST", "/api/screens", {{"context", {{"lang", "fr"}}}}).Body.at(0).at("name"), "Carte");
			CHECK_EQ(ScreensOf(Nia)[0]["name"], "Map");
			CHECK_EQ(AskAs({}, "GET", "/api/screens").Status, 401);
		});

		Run("app screens: a program is one a route of this server answers, at a plain address", []
		{
			FLoginWorld const World(true, {"sale", "tscreen"});
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			st_id Tried = 0;
			AsSystem([&](FEnv& Env)
			{
				Tried = Base::Create(Env["ir.client.screen"], Env.Vals({{"name", "Tried"}, {"tag", "tried"}, {"module", "/tscreen/tried.js"}, {"sequence", 1}})).Id();
				Env.Commit();
			});
			CHECK_EQ(TagsOf(Nia), "tried tscreen.all ");
			for (const char* Module : {"//evil.example/tscreen/x.js", "https://evil.example/x.js", "tscreen/x.js", "/tscreen/../api/x.js", "/tscreen//x.js", "/tscreen/%2e%2e/x.js", "/tscreen/x.js?from=evil", "/tscreen/a b.js", "/tscreen/\\evil.js", "/tscreenx/x.js", "/"})
			{
				PutRaw("ir_client_screen", Tried, "module", FValue(Module));
				CHECK_EQ(TagsOf(Nia), "tscreen.all ");
			}
		});

		Run("app screens: they are given by apps' files alone, one for each tag, and go with their app", []
		{
			FLoginWorld const World(true, {"sale", "tscreen"});
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			CHECK_EQ(On(Admin, "ir.client.screen", "search", {{"fields", {"tag"}}}).Body.at("records").size(), size_t{3});
			CHECK_EQ(On(Nia, "ir.client.screen", "search", {{"fields", {"tag"}}}).Status, 404);
			CHECK(On(Admin, "ir.client.screen", "create", {{"values", {{"name", "Own"}, {"tag", "own"}, {"module", "/tscreen/own.js"}}}}).Status >= 400);
			AsSystem([](FEnv& Env)
			{
				CHECK_EQ(Base::SearchCount(Env["ir.client.screen"], FDomain()), int64_t{3});
				CHECK_ERROR("There is a screen with that tag already", Base::Create(Env["ir.client.screen"], Env.Vals({{"name", "Twice"}, {"tag", "tscreen.all"}, {"module", "/tscreen/x.js"}})));
			});
			std::string Why;
			CHECK(Host::Uninstall("tscreen", Why));
			CHECK_EQ(TagsOf(Admin), "");
		});
	}
} // namespace

extern const FArea ServerAppScreenTests;
constinit const FArea ServerAppScreenTests("app screens", {&AppTscreen}, ServerAppScreenTestsEach);
