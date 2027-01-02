// How an app has menus, windows and a menu's picture shown otherwise than they were shipped (src/server/ServerMenuLooks.cpp): as
// shipped they are byte for byte what they were before an app could; and whatever it says, nobody is sent what they were not.
#include "worlds/LoginWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "basics/Crypto.h"
#include "basics/PythonText.h"
#include "records/Files.h"

#include <base/models/ir_attachment.h>
#include <base/models/ir_config_parameter.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;

// Menus for everybody, for salespeople and for administrators, and a window. Their names are in small letters, unlike all others.
STRATA_STATIC_APP(AppTmenus, "tmenus", "1.0", "sale")
{
	App.Data("static/tool.svg", "<svg fill=\"currentColor\"><path stroke=\"currentColor\"/></svg>");
	App.Data("static/tool.png", "currentColor");
	App.Data("static/tool.svg,old.svg", "<svg/>");
	App.Data("data/menus.xml", R"(<odoo>
	<record id="open_page" model="ir.actions.act_url"><field name="name">page</field><field name="url">/page</field></record>
	<record id="view_kanban" model="ir.ui.view"><field name="name">t kanban</field><field name="model">sale.order</field><field name="priority">90</field><field name="arch" type="xml"><kanban><card><field name="name"/></card></kanban></field></record>
	<record id="view_pivot" model="ir.ui.view"><field name="name">t pivot</field><field name="model">sale.order</field><field name="priority">90</field><field name="arch" type="xml"><pivot><field name="partner_id" type="row"/></pivot></field></record>
	<record id="view_change" model="ir.ui.view"><field name="name">t change</field><field name="model">sale.order</field><field name="inherit_id" ref="view_pivot"/><field name="arch" type="xml"><field name="partner_id" position="after"><field name="state" type="row"/></field></field></record>
	<record id="view_partners" model="ir.ui.view"><field name="name">t partners</field><field name="model">res.partner</field><field name="priority">90</field><field name="arch" type="xml"><pivot><field name="name" type="row"/></pivot></field></record>
	<record id="view_off" model="ir.ui.view"><field name="name">t off</field><field name="model">sale.order</field><field name="priority">90</field><field name="active" eval="False"/><field name="arch" type="xml"><pivot><field name="partner_id" type="row"/></pivot></field></record>
	<record id="open_orders" model="ir.actions.act_window"><field name="name">orders</field><field name="res_model">sale.order</field><field name="view_mode">kanban,list,form</field><field name="view_id" ref="view_kanban"/><field name="domain">[('id', '>', 0)]</field><field name="context">{'search_default_mine': True, 'default_note': 'It\'s \\ so', 'deep': {'a': [1, None, False]}}</field></record>
	<menuitem id="works" name="works" sequence="1" web_icon="tmenus,static/tool.svg">
		<menuitem id="office" name="office" sequence="10"><menuitem id="desk" name="desk" action="open_page"/><menuitem id="lamp" name="lamp" action="open_page"/></menuitem>
		<menuitem id="sales" name="sales" sequence="20" groups="sale.group_sale_salesman"><menuitem id="orders" name="orders" action="open_orders"/><menuitem id="till" name="till" action="open_page"/></menuitem>
		<menuitem id="boss" name="boss" sequence="30" groups="base.group_system"><menuitem id="safe" name="safe" action="open_page"/></menuitem>
		<menuitem id="empty" name="empty" sequence="40"/>
		<menuitem id="door" name="door" sequence="50" action="open_page"/>
	</menuitem>
</odoo>)");
}

// An app that says of menus and windows what the test wrote down for it.
struct FSaidMenus : TModel<FSaidMenus>
{
	STRATA_MODEL_CLASS(FSaidMenus)
	static constexpr auto _inherit = "ir.ui.menu";

	STRATA_METHOD("_menu_looks", MenuLooks)
	std::string MenuLooks_Implementation()
	{
		return Cast<FIrConfigParameter>(Env()["ir.config_parameter"]).GetParam("tlooks.menus", "{}");
	}
};
struct FSaidWindows : TModel<FSaidWindows>
{
	STRATA_MODEL_CLASS(FSaidWindows)
	static constexpr auto _inherit = "ir.actions.act_window";

	STRATA_METHOD("_window_looks", WindowLooks)
	std::string WindowLooks_Implementation()
	{
		return Cast<FIrConfigParameter>(Env()["ir.config_parameter"]).GetParam("tlooks.windows", "{}");
	}
};
STRATA_STATIC_APP(AppTlooks, "tlooks", "1.0", "tmenus")
{
	App.Register<FSaidMenus>();
	App.Register<FSaidWindows>();
}

namespace
{
	// `Text` with the id of the record in place of each "@name": "@desk" of the app of these tests, "@sale.group_sale_manager" of another.
	std::string WithNumbers(const std::string& Text)
	{
		std::string Out;
		AsSystem([&](FEnv& Env)
		{
			for (size_t At = 0; At < Text.size();)
			{
				if (Text.at(At) != '@')
				{
					Out += Text.at(At);
					++At;
					continue;
				}
				const size_t End = std::min(Text.find_first_not_of("abcdefghijklmnopqrstuvwxyz_.", At + 1), Text.size());
				const std::string Name = Text.substr(At + 1, End - At - 1);
				Out += std::to_string(Env.Ref(Has(Name, ".") ? Name : "tmenus." + Name).Id());
				At = End;
			}
		});
		return Out;
	}

	// The id of a record of the app of these tests.
	st_id MenuId(const char* Name)
	{
		return std::stoll(WithNumbers(std::string("@") + Name));
	}

	void SayExactly(const char* Of, const std::string& Text)
	{
		AsSystem([&](FEnv& Env)
		{
			Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam(Of, Text);
			Env.Commit();
		});
	}
	void SayOfMenus(const std::string& Text)
	{
		SayExactly("tlooks.menus", WithNumbers(Text));
	}
	void SayOfWindows(const std::string& Text)
	{
		SayExactly("tlooks.windows", WithNumbers(Text));
	}

	// Entries as they stand in one another, those of this test's app alone: "works(office(desk lamp) door)".
	std::string Drawn(const FJsonDoc& Entries, bool bAll = true)
	{
		std::string Out;
		for (const FJsonDoc& One : Entries)
		{
			const std::string Name = One.at("name").get<std::string>();
			if (bAll || std::islower(NumberCutTo<unsigned char>(Name.at(0))) != 0)
			{
				const std::string Below = Drawn(One.at("children"));
				Out += (Out.empty() ? "" : " ") + Name + (Below.empty() ? "" : "(" + Below + ")");
			}
		}
		return Out;
	}

	// A salesperson, somebody without a role, and an administrator.
	struct FMenuWorld
	{
		explicit FMenuWorld(const FStrings& Apps = {"sale", "thide", "tlooks"}) noexcept(false)
			: World(true, Apps)
		{
		}
		FMenuWorld(const FMenuWorld&) = delete;
		FMenuWorld& operator=(const FMenuWorld&) = delete;
		FMenuWorld(FMenuWorld&&) = delete;
		FMenuWorld& operator=(FMenuWorld&&) = delete;
		~FMenuWorld() = default;

		FLoginWorld World;
		Server::FHeaders Sal = LogIn("sal", SalPw);
		Server::FHeaders Nia = LogIn("nia", NiaPw);
		Server::FHeaders Admin = LogIn("admin", AdminPw);
	};

	FJsonDoc MenusOf(const Server::FHeaders& Who)
	{
		const FRemote Got = AskAs(Who, "GET", "/api/menus");
		CHECK_EQ(Got.Status, 200);
		return Got.Body;
	}
	std::string MenusDrawn(const Server::FHeaders& Who)
	{
		return Drawn(MenusOf(Who), false);
	}
	// The text of an answer as it is sent.
	std::string SentText(const Server::FHeaders& Who, const std::string& Path)
	{
		return TextOfReply(Server::Handle("GET", Path, "", Who));
	}

	// What each of the three is sent, as shipped.
	const char* const SalShipped = "works(office(desk lamp) sales(orders till) door)";
	const char* const NiaShipped = "works(office(desk lamp) door)";
	const char* const AdminShipped = "works(office(desk lamp) sales(orders till) boss(safe) door)";

	void SeenBy(const FMenuWorld& World, const std::string& Sal, const std::string& Nia, const std::string& Admin)
	{
		CHECK_EQ(MenusDrawn(World.Sal), Sal);
		CHECK_EQ(MenusDrawn(World.Nia), Nia);
		CHECK_EQ(MenusDrawn(World.Admin), Admin);
	}
	void SeenAsShipped(const FMenuWorld& World)
	{
		SeenBy(World, SalShipped, NiaShipped, AdminShipped);
	}

	// The entry with this name among those a person is sent, or null.
	FJsonDoc EntryNamed(const FJsonDoc& Entries, const std::string& Name)
	{
		for (const FJsonDoc& One : Entries)
		{
			const FJsonDoc Below = One.at("name") == Name ? One : EntryNamed(One.at("children"), Name);
			if (!Below.is_null())
			{
				return Below;
			}
		}
		return nullptr;
	}
	std::string IconOf(const Server::FHeaders& Who, const std::string& Name)
	{
		return EntryNamed(MenusOf(Who), Name).value("icon", "");
	}
	std::string Svg(const std::string& Color)
	{
		return "data:image/svg+xml;base64," + Core::Crypto::ToBase64("<svg fill=\"" + Color + "\"><path stroke=\"" + Color + "\"/></svg>", Core::Crypto::EBase64::Standard);
	}

	// What the answers were before an app could say anything of them, letter by letter.
	void SentAsBefore(const FMenuWorld& World)
	{
		const std::string Page = R"("action":{"model":"ir.actions.act_url","id":@open_page,"name":"page","url":"/page","target":"new"},"children":[]})";
		const std::string Office = R"({"id":@office,"name":"office","sequence":10,"action":null,"children":[{"id":@desk,"name":"desk","sequence":10,)" + Page + R"(,{"id":@lamp,"name":"lamp","sequence":10,)" + Page + "]}";
		const std::string Sales = R"({"id":@sales,"name":"sales","sequence":20,"action":null,"children":[{"id":@orders,"name":"orders","sequence":10,"action":{"model":"ir.actions.act_window","id":@open_orders,"res_model":"sale.order"},"children":[]},{"id":@till,"name":"till","sequence":10,)" + Page + "]}";
		const std::string Boss = R"({"id":@boss,"name":"boss","sequence":30,"action":null,"children":[{"id":@safe,"name":"safe","sequence":10,)" + Page + "]}";
		const std::string Door = R"({"id":@door,"name":"door","sequence":50,)" + Page;
		const std::string Works = R"([{"id":@works,"name":"works","sequence":1,"icon":")" + Svg("currentColor") + R"(","action":null,"children":[)";
		const auto StartsWith = [](const Server::FHeaders& Who, const std::string& Expected)
		{
			const std::string Whole = WithNumbers(Expected);
			CHECK_EQ(SentText(Who, "/api/menus").substr(0, Whole.size()), Whole);
		};
		StartsWith(World.Sal, Works + Office + "," + Sales + "," + Door + "]},");
		StartsWith(World.Nia, Works + Office + "," + Door + "]}]");
		StartsWith(World.Admin, Works + Office + "," + Sales + "," + Boss + "," + Door + "]},");
		const std::string Window = WithNumbers(R"--({"id":@open_orders,"type":"ir.actions.act_window","name":"orders","res_model":"sale.order","target":"current","limit":80,"res_id":null,"help":"","search_view_id":null,"view_mode":["kanban","list","form"],"views":[[@view_kanban,"kanban"],[null,"list"],[null,"form"]],"domain":[["id",">",0]],"domain_text":"[('id', '>', 0)]","context":{"search_default_mine":true,"default_note":"It's \\ so","deep":{"a":[1,null,false]}},"context_text":"{'search_default_mine': True, 'default_note': 'It\\'s \\\\ so', 'deep': {'a': [1, None, False]}}"})--");
		const std::string Address = WithNumbers("/api/actions/@open_orders");
		CHECK_EQ(SentText(World.Sal, Address), Window);
		CHECK_EQ(SentText(World.Admin, Address), Window);
		CHECK_EQ(AskAs(World.Nia, "GET", Address).Status, 404);
	}

	void ShippedTests()
	{
		Run("menu looks: where no app says anything, menus and windows are sent byte for byte as before one could", []
		{
			const FMenuWorld World({"sale", "thide", "tmenus"});
			SentAsBefore(World);
			SeenAsShipped(World);
		});
		Run("menu looks: the same where an app could and says nothing", []
		{
			const FMenuWorld World;
			SentAsBefore(World);
			// Nor does it say anything where what it says is nothing of the kind, for whoever logs in.
			const std::string Hides = WithNumbers(R"({"@desk": {"hidden": true}})");
			for (const std::string& Broken : {std::string(), std::string("{"), std::string("[]"), std::string("5"), std::string("null"), Hides + "}", std::string(R"({"@desk"})"), Hides + std::string((size_t{1} << 20U) + 1 - Hides.size(), ' ')})
			{
				SayExactly("tlooks.menus", Broken);
				SayExactly("tlooks.windows", Broken);
				SentAsBefore(World);
			}
			SayExactly("tlooks.menus", Hides + std::string((size_t{1} << 20U) - Hides.size(), ' ')); // as long as it may be
			CHECK_EQ(MenusDrawn(World.Nia), "works(office(lamp) door)");
		});
	}

	void ArrangedTests()
	{
		Run("menu looks: names, order and places are as an app says; what it says wrongly is as shipped, piece by piece", []
		{
			const FMenuWorld World;
			AddFrench("ir.ui.menu,tmenus.desk", "desk", "bureau");
			AddFrench("ir.ui.menu,tmenus.lamp", "lamp", "lampe");
			SayOfMenus(R"({"@desk": {"name": "my <desk> & more"}, "@lamp": {"name": ""}, "@door": {"name": 5}})");
			CHECK_EQ(MenusDrawn(World.Nia), "works(office(my <desk> & more lamp) door)");
			const FJsonDoc French = AskAs(World.Nia, "POST", "/api/menus", {{"context", {{"lang", "fr"}}}}).Body;
			CHECK_EQ(Drawn(French, false), "works(office(my <desk> & more lampe) door)"); // typed by somebody, in one language

			// The order: by the number, and where two are the same by which was there first; a moved one takes its number along.
			SayOfMenus(R"({"@lamp": {"sequence": 9}, "@door": {"sequence": 20}})");
			SeenBy(World, "works(office(lamp desk) sales(orders till) door)", "works(office(lamp desk) door)", "works(office(lamp desk) sales(orders till) door boss(safe))");
			CHECK_EQ(EntryNamed(MenusOf(World.Nia), "door").at("sequence"), 20);
			SayOfMenus(R"({"@door": {"parent": @office, "sequence": 10}, "@lamp": {"parent": 0, "sequence": 0}, "@safe": {"parent": @boss}})");
			SeenBy(World, "lamp works(office(desk door) sales(orders till))", "lamp works(office(desk door))", "lamp works(office(desk door) sales(orders till) boss(safe))");
			SayOfMenus(R"({"@empty": {"parent": 0}, "@desk": {"parent": @empty}, "@lamp": {"parent": @empty}})"); // one that opens nothing is there once something is in it, and gone once nothing is
			CHECK_EQ(MenusDrawn(World.Nia), "works(door) empty(desk lamp)");
			// One without a number stands after all others, as the storage has it, until it is given one.
			PutRaw("ir_ui_menu", MenuId("office"), "sequence", FValue());
			for (const char* Same : {"{}", R"({"@desk": {"sequence": 9}})", R"({"@office": {"name": "office"}})"})
			{
				SayOfMenus(Same);
				CHECK_EQ(MenusDrawn(World.Nia), "works(door office(desk lamp))");
			}
			SayOfMenus(R"({"@office": {"sequence": 10}})");
			SeenAsShipped(World);
			PutRaw("ir_ui_menu", MenuId("office"), "sequence", FValue(int64_t{10}));

			for (const char* Wrong : {
					 R"({"@desk": 5, "@lamp": ["hidden"], "@door": null})", R"({"@desk": {"hiden": true, "roles": [1], "action": null}})",
					 R"({"@desk": {"parent": "0"}})", R"({"@desk": {"parent": null}})", R"({"@desk": {"parent": 1.5}})", R"({"@desk": {"parent": -1}})", R"({"@desk": {"parent": true}})", R"({"@desk": {"parent": 9223372036854775808}})",
					 R"({"@lamp": {"sequence": "1"}})", R"({"@lamp": {"sequence": null}})", R"({"@lamp": {"sequence": 0.5}})", R"({"@desk": {"name": ["x"]}})",
					 R"({"987654": {"hidden": true}, "desk": {"hidden": true}, "": {"hidden": true}, "0@desk": {"hidden": true}, " @desk": {"hidden": true}, "-1": {"parent": 0}, "0": {"parent": 0, "hidden": true}})"})
			{
				SayOfMenus(Wrong);
				SeenAsShipped(World);
			}
			// What is wrong takes nothing else with it, neither in its own entry nor in another.
			SayOfMenus(R"({"@desk": {"nonsense": 1, "name": 5, "parent": "x", "hidden": true}, "@lamp": {"name": "light"}, "@door": 7})");
			CHECK_EQ(MenusDrawn(World.Nia), "works(office(light) door)");
		});

		Run("menu looks: an entry that cannot stand where it is said to stands where it was shipped", []
		{
			const FMenuWorld World;
			// In itself, in what stands under it, two and three in a circle, and in one that is not there.
			for (const char* Wrong : {R"({"@desk": {"parent": @desk}})", R"({"@works": {"parent": @office}})", R"({"@works": {"parent": @desk}})", R"({"@office": {"parent": @door}, "@door": {"parent": @office}})", R"({"@office": {"parent": @sales}, "@sales": {"parent": @door}, "@door": {"parent": @office}})", R"({"@desk": {"parent": 987654}})"})
			{
				SayOfMenus(Wrong);
				SeenAsShipped(World);
			}
			// One that is in no circle itself moves all the same, also into an entry that was in one; and two may change places.
			SayOfMenus(R"({"@office": {"parent": @door}, "@door": {"parent": @office}, "@lamp": {"parent": @door}})");
			CHECK_EQ(MenusDrawn(World.Nia), "works(office(desk) door(lamp))");
			SayOfMenus(R"({"@desk": {"parent": @works}, "@office": {"parent": @desk}})");
			CHECK_EQ(MenusDrawn(World.Nia), "works(desk(office(lamp)) door)");
			// Taking the move of the first back closes a circle with the second's, which goes as well.
			SayOfMenus(R"({"@office": {"parent": @office}, "@works": {"parent": @desk}})");
			SeenAsShipped(World);
			AsSystem([](FEnv& Env)
			{
				Base::Write(Env.Ref("tmenus.empty"), Env.Vals({{"active", false}}));
				Env.Commit();
			});
			SayOfMenus(R"({"@desk": {"parent": @empty}})"); // switched off is gone
			SeenAsShipped(World);
		});

		Run("menu looks: nothing is moved deeper than ten levels, itself or what stands under it", []
		{
			const FMenuWorld World;
			st_id Last = 0;
			std::string Ninth;
			AsSystem([&](FEnv& Env) { // under lamp, on level 3: seven more, of which the last opens a page
				Last = Env.Ref("tmenus.lamp").Id();
				const std::string Page = "ir.actions.act_url," + std::to_string(Env.Ref("tmenus.open_page").Id());
				for (int Level = 4; Level <= 10; ++Level)
				{
					Ninth = std::to_string(Last); // in the end the one that holds the tenth
					Last = Base::Create(Env["ir.ui.menu"], Env.Vals({{"name", FValue(Env.Hold("l" + std::to_string(Level)))}, {"parent_id", FValue::Ref(Last)}, {"action", FValue(std::string_view(Page))}})).Id();
				}
				Env.Commit();
			});
			const std::string Office = "office(desk lamp(l4(l5(l6(l7(l8(l9(l10))))))))";
			const std::string Shipped = "works(" + Office + " door)";
			CHECK_EQ(MenusDrawn(World.Nia), Shipped);
			SayOfMenus(R"({"@door": {"parent": )" + Ninth + "}}"); // on the tenth level
			CHECK_EQ(MenusDrawn(World.Nia), "works(office(desk lamp(l4(l5(l6(l7(l8(l9(l10 door)))))))))");
			for (const std::string& Wrong : {R"({"@door": {"parent": )" + std::to_string(Last) + "}}", std::string(R"({"@office": {"parent": @door}})")})
			{
				SayOfMenus(Wrong);
				CHECK_EQ(MenusDrawn(World.Nia), Shipped);
			}
			SayOfMenus(R"({"@lamp": {"parent": 0}})"); // up is always possible
			CHECK_EQ(MenusDrawn(World.Nia), "works(office(desk) door) lamp(l4(l5(l6(l7(l8(l9(l10)))))))");

			// Entries whose rows stand in a circle of their own, or too deep, are sent to nobody, wherever they are said to stand.
			AsSystem([&](FEnv& Env)
			{
				const std::string Page = "ir.actions.act_url," + std::to_string(Env.Ref("tmenus.open_page").Id());
				Last = Base::Create(Env["ir.ui.menu"], Env.Vals({{"name", "l11"}, {"parent_id", FValue::Ref(Last)}, {"action", FValue(std::string_view(Page))}})).Id();
				Env.Commit();
			});
			SayOfMenus("{\"" + std::to_string(Last) + R"(": {"parent": 0}, "@door": {"parent": 0}})");
			CHECK_EQ(MenusDrawn(World.Nia), "works(" + Office + ") door");
			PutRaw("ir_ui_menu", Last, "parent_id", FValue::Ref(Last));
			SayOfMenus(R"({"@door": {"parent": )" + std::to_string(Last) + "}}");
			CHECK_EQ(MenusDrawn(World.Nia), Shipped); // and nothing is lost in there
		});
	}

	void WhoSeesTests()
	{
		Run("menu looks: whoever was not sent an entry as shipped is not sent it wherever it is moved to", []
		{
			const FMenuWorld World;
			// Out from under an entry for administrators, and from under one for salespeople.
			SayOfMenus(R"({"@safe": {"parent": @office}, "@till": {"parent": 0}})");
			SeenBy(World, "works(office(desk lamp) sales(orders) door) till", "works(office(desk lamp) door)", "works(office(desk lamp safe) sales(orders) door) till");
			SayOfMenus(R"({"@safe": {"parent": 0, "groups": [], "hidden": false, "name": "open to all"}, "@boss": {"parent": 0, "groups": []}})");
			SeenBy(World, SalShipped, NiaShipped, "works(office(desk lamp) sales(orders till) door) open to all");
			// Into one that is kept to a role: whoever holds none of its roles loses it.
			SayOfMenus(R"({"@desk": {"parent": @boss}, "@door": {"parent": @sales}})");
			SeenBy(World, "works(office(lamp) sales(orders till door))", "works(office(lamp))", "works(office(lamp) sales(orders till door) boss(desk safe))");
			// A folder without roles of its own, in which nothing was for the person: its name comes with what is moved into it, and
			// nothing else of it does; roles that are said of it keep both from them.
			AsSystem([](FEnv& Env)
			{
				Base::Write(Env.Ref("tmenus.safe"), Env.Vals({{"group_ids", FValue::Ids({Env.Ref("base.group_system").Id()})}}));
				Base::Write(Env.Ref("tmenus.boss"), Env.Vals({{"group_ids", FValue::Ids(std::vector<st_id>{})}}));
				Env.Commit();
			});
			SayOfMenus("{}");
			SeenAsShipped(World);
			SayOfMenus(R"({"@desk": {"parent": @boss}})");
			CHECK_EQ(MenusDrawn(World.Nia), "works(office(lamp) boss(desk) door)");
			SayOfMenus(R"({"@desk": {"parent": @boss}, "@boss": {"groups": [@base.group_system]}})");
			CHECK_EQ(MenusDrawn(World.Nia), "works(office(lamp) door)");
			// A window whose records a person may not read is not theirs to open, whatever its roles.
			AsSystem([](FEnv& Env)
			{
				Base::Write(Env.Ref("tmenus.sales"), Env.Vals({{"group_ids", FValue::Ids(std::vector<st_id>{})}}));
				Env.Commit();
			});
			SayOfMenus(R"({"@orders": {"parent": 0, "groups": [], "hidden": false}})");
			CHECK_EQ(MenusDrawn(World.Sal), "works(office(desk lamp) sales(till) door) orders");
			CHECK_EQ(MenusDrawn(World.Nia), "works(office(desk lamp) sales(till) door)");
		});

		Run("menu looks: a hidden entry and one for other roles is not sent, nor what stands under it now", []
		{
			const FMenuWorld World;
			SayOfMenus(R"({"@office": {"hidden": true}})");
			SeenBy(World, "works(sales(orders till) door)", "works(door)", "works(sales(orders till) boss(safe) door)");
			SayOfMenus(R"({"@office": {"hidden": true}, "@desk": {"parent": 0}, "@door": {"parent": @office}})"); // moved out of it, and into it
			SeenBy(World, "works(sales(orders till)) desk", "desk", "works(sales(orders till) boss(safe)) desk");
			// Roles beside roles: both are asked, whichever was shipped.
			SayOfMenus(R"({"@office": {"groups": [@sale.group_sale_salesman]}, "@till": {"groups": [@base.group_system]}, "@safe": {"groups": [@sale.group_sale_salesman]}})");
			SeenBy(World, "works(office(desk lamp) sales(orders) door)", "works(door)", AdminShipped);
			SayOfMenus(R"({"@office": {"groups": [@sale.group_sale_salesman]}, "@lamp": {"parent": 0}})");
			SeenBy(World, "works(office(desk) sales(orders till) door) lamp", "works(door) lamp", "works(office(desk) sales(orders till) boss(safe) door) lamp");
			// One of several is enough; one that is gone is held by nobody, the administrator neither; and none asks nothing.
			SayOfMenus(R"({"@desk": {"groups": [987654, @sale.group_sale_salesman]}, "@lamp": {"groups": [987654]}, "@door": {"groups": []}})");
			SeenBy(World, "works(office(desk) sales(orders till) door)", "works(door)", "works(office(desk) sales(orders till) boss(safe) door)");
		});

		Run("menu looks: where whom an entry is hidden from cannot be read, nobody is sent it", []
		{
			const FMenuWorld World;
			for (const char* Unread : {R"("hidden": "yes")", R"("hidden": "false")", R"("hidden": 0)", R"("hidden": null)", R"("hidden": [])", R"("groups": null)", R"("groups": 4)", R"("groups": {})", R"("groups": "@sale.group_sale_salesman")", R"("groups": ["@sale.group_sale_salesman"])", R"("groups": [@sale.group_sale_salesman, 0])", R"("groups": [@sale.group_sale_salesman, 1.5])", R"("groups": [@sale.group_sale_salesman, null])", R"("hidden": false, "groups": [-1])"})
			{
				SayOfMenus(std::string(R"({"@office": {)") + Unread + "}}");
				SeenBy(World, "works(sales(orders till) door)", "works(door)", "works(sales(orders till) boss(safe) door)");
			}
			SayOfMenus(R"({"@office": {"hidden": false}})");
			SeenAsShipped(World);
		});
	}

	// Pictures by their first bytes, `Bytes` long.
	std::string PngOf(size_t Bytes)
	{
		std::string Out = "\x89PNG\r\n\x1a\n";
		Out.resize(Bytes, 'p');
		return Out;
	}
	st_id FileOf(const std::string& Name, const std::string& Bytes, const char* Model, st_id Record)
	{
		st_id Out = 0;
		AsSystem([&](FEnv& Env)
		{
			const FRecordset File = Base::AddFile(Env, Name, Bytes);
			Base::Write(File, Env.Vals({{"res_model", Model}, {"res_id", Record}}));
			Out = File.Id();
			Env.Commit();
		});
		return Out;
	}
	void PictureTests()
	{
		Run("menu looks: a shipped drawing is given a colour, by its row or by an app; no other text is put into one", []
		{
			const FMenuWorld World;
			const auto Written = [&](const std::string& Icon)
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Env.Ref("tmenus.works"), Env.Vals({{"web_icon", FValue(std::string_view(Icon))}}));
					Env.Commit();
				});
				return IconOf(World.Nia, "works");
			};
			CHECK_EQ(Written("tmenus,static/tool.svg,#1d7a5f"), Svg("#1d7a5f"));
			CHECK_EQ(Written("tmenus,static/tool.svg,#ABCDEF"), Svg("#ABCDEF"));
			for (const char* Color : {"", "red", "#fff", "#1d7a5", "#1d7a5ff", "#1d7a5g", "1d7a5f0", "#1d7a5f,", "#1d7a5f,#1d7a5f", " #1d7a5f", "\"/><script>", "url(//elsewhere.example)"})
			{
				CHECK_EQ(Written(std::string("tmenus,static/tool.svg,") + Color), Svg("currentColor"));
			}
			CHECK_EQ(Written("tmenus,static/none.svg,#1d7a5f"), "");
			CHECK_EQ(Written("tmenus,static/tool.svg,old.svg"), "data:image/svg+xml;base64," + Core::Crypto::ToBase64("<svg/>", Core::Crypto::EBase64::Standard)); // a file whose name has a comma, as before there were colours
			const std::string Png = "data:image/png;base64," + Core::Crypto::ToBase64("currentColor", Core::Crypto::EBase64::Standard);
			CHECK_EQ(Written("tmenus,static/tool.png,#1d7a5f"), Png); // it has its own colours
			SayOfMenus(R"({"@works": {"color": "#1d7a5f"}, "@desk": {"color": "#1d7a5f"}})");
			CHECK_EQ(IconOf(World.Nia, "works"), Png);
			CHECK_EQ(Written("tmenus,static/tool.svg"), Svg("#1d7a5f"));
			CHECK_EQ(Written("tmenus,static/tool.svg,#000000"), Svg("#1d7a5f")); // an app's word comes after the row's
			CHECK(!EntryNamed(MenusOf(World.Nia), "desk").contains("icon"));     // which has no picture to colour
			for (const char* Color : {R"("green")", R"("#fff")", "5", "null", R"("")", R"(["#1d7a5f"])", R"("#1d7a5f\"/>")"})
			{
				SayOfMenus(std::string(R"({"@works": {"color": )") + Color + "}}");
				CHECK_EQ(IconOf(World.Nia, "works"), Svg("#000000"));
			}
		});

		Run("menu looks: an uploaded picture is one of the menu's own, by its first bytes and small; else the shipped one is sent", []
		{
			const FKeptFiles Files;
			const FMenuWorld World;
			const st_id Works = MenuId("works");
			const auto Shown = [&](st_id File)
			{
				SayOfMenus(R"({"@works": {"picture": )" + std::to_string(File) + R"(, "color": "#1d7a5f"}})");
				return IconOf(World.Nia, "works");
			};
			const auto Sent = [](const char* Kind, const std::string& Bytes)
			{ return std::string("data:image/") + Kind + ";base64," + Core::Crypto::ToBase64(Bytes, Core::Crypto::EBase64::Standard); };
			const std::string Shipped = Svg("#1d7a5f");
			const std::string Jpeg = "\xff\xd8\xff\xe0 picture";
			const std::string Webp = std::string("RIFF\x10\0\0\0", 8) + "WEBPVP8 picture";
			constexpr size_t Most = size_t{64} << 10U;
			CHECK_EQ(Shown(FileOf("a.svg", PngOf(20), "ir.ui.menu", Works)), Sent("png", PngOf(20))); // whatever it is called
			CHECK_EQ(Shown(FileOf("a.png", Jpeg, "ir.ui.menu", Works)), Sent("jpeg", Jpeg));
			CHECK_EQ(Shown(FileOf("a.png", Webp, "ir.ui.menu", Works)), Sent("webp", Webp));
			CHECK_EQ(Shown(FileOf("a.png", PngOf(Most), "ir.ui.menu", Works)), Sent("png", PngOf(Most)));
			CHECK_EQ(Shown(FileOf("a.png", PngOf(Most + 1), "ir.ui.menu", Works)), Shipped);
			for (const std::string& Bytes : {std::string("<svg xmlns=\"http://www.w3.org/2000/svg\"/>"), std::string("GIF89a picture"), std::string("%PDF-1.7"), std::string("RIFF1234WAVE"), std::string("picture"), std::string()})
			{
				CHECK_EQ(Shown(FileOf("a.png", Bytes, "ir.ui.menu", Works)), Shipped);
			}
			// Another record's, whoever's it is; one that is nobody's, that is gone, or that has not all arrived.
			CHECK_EQ(Shown(FileOf("a.png", PngOf(20), "ir.ui.menu", MenuId("office"))), Shipped);
			CHECK_EQ(Shown(FileOf("a.png", PngOf(20), "res.partner", Works)), Shipped);
			CHECK_EQ(Shown(987654), Shipped);
			const st_id Arriving = FileOf("a.png", PngOf(20), "ir.ui.menu", Works);
			PutRaw("ir_attachment", Arriving, "ready", FValue(false));
			CHECK_EQ(Shown(Arriving), Shipped);
			PutRaw("ir_attachment", Arriving, "ready", FValue(true));
			CHECK_EQ(Shown(Arriving), Sent("png", PngOf(20)));
			for (const std::string& Wrong : {std::string("null"), std::string("0"), std::string("-5"), "\"" + std::to_string(Arriving) + "\"", "[" + std::to_string(Arriving) + "]"})
			{
				SayOfMenus(R"({"@works": {"color": "#1d7a5f", "picture": )" + Wrong + "}}");
				CHECK_EQ(IconOf(World.Nia, "works"), Shipped);
			}
			// An entry without a shipped picture has one too; only who is sent the entry is sent it.
			const st_id OfSafe = FileOf("a.png", PngOf(30), "ir.ui.menu", MenuId("safe"));
			SayOfMenus(R"({"@safe": {"picture": )" + std::to_string(OfSafe) + "}}");
			CHECK_EQ(IconOf(World.Admin, "safe"), Sent("png", PngOf(30)));
			CHECK(!Has(SentText(World.Sal, "/api/menus"), "image/png"));
			// Without a place for files, or with the bytes gone, everybody is let in as before.
			Shown(Arriving);
			Core::SetFileStore(nullptr);
			SeenAsShipped(World);
			CHECK_EQ(IconOf(World.Nia, "works"), Shipped);
		});

		Run("menu looks: uploaded pictures have a megabyte of one answer together, and after that the shipped ones are sent", []
		{
			const FKeptFiles Files;
			const FMenuWorld World;
			constexpr size_t Most = size_t{64} << 10U;
			std::vector<size_t> Sizes(15, Most);
			Sizes.insert(Sizes.end(), {Most - 100, Most, 100, 20}); // the first sixteen leave a hundred bytes
			std::vector<std::string> Said;
			std::vector<st_id> Sent;
			AsSystem([&](FEnv& Env)
			{
				for (const size_t Size : Sizes)
				{
					const int Index = NumberAs<int>(Said.size());
					const st_id Menu = Base::Create(Env["ir.ui.menu"], Env.Vals({{"name", FValue(Env.Hold("p" + std::to_string(Index)))}, {"sequence", 100 + Index}, {"web_icon", "tmenus,static/tool.svg"}, {"action", FValue(Env.Ref("tmenus.desk").Get("action"))}})).Id();
					const FRecordset File = Base::AddFile(Env, "a.png", PngOf(Size));
					Base::Write(File, Env.Vals({{"res_model", "ir.ui.menu"}, {"res_id", Menu}}));
					Sent.push_back(File.Id());
					Said.push_back("\"" + std::to_string(Menu) + R"(": {"picture": )" + std::to_string(File.Id()) + "}");
				}
				Env.Commit();
			});
			// Of the nineteen, "u" for each that is sent as uploaded and "s" for each as shipped, when all but one are said.
			const auto Shown = [&](size_t Unsaid)
			{
				std::string Text;
				for (size_t Index = 0; Index < Said.size(); ++Index)
				{
					Text += Index == Unsaid ? "" : (Text.empty() ? "{" : ", ") + Said.at(Index);
				}
				SayExactly("tlooks.menus", Text + "}");
				std::string Out;
				for (const FJsonDoc& One : MenusOf(World.Nia))
				{
					if (One.at("name").get<std::string>().starts_with("p"))
					{
						Out += One.at("icon").get<std::string>().starts_with("data:image/png") ? "u" : "s";
					}
				}
				return Out;
			};
			CHECK_EQ(Shown(99), "uuuuuuuuuuuuuuuusss"); // the first without room ends it, also for the small ones after it
			CHECK_EQ(Shown(16), "uuuuuuuuuuuuuuuusus"); // filled to the last byte
			// One whose bytes cannot be read ends it as well: a store that does not answer is not asked again for each.
			PutRaw("ir_attachment", Sent.at(3), "store_key", FValue("gone"));
			CHECK_EQ(Shown(99), "uuussssssssssssssss");
		});
	}

	// A window as a person is sent it, once the app has said `Text` of it.
	FJsonDoc WindowOf(const Server::FHeaders& Who, const std::string& Text)
	{
		SayOfWindows(Text);
		const FRemote Got = AskAs(Who, "GET", WithNumbers("/api/actions/@open_orders"));
		CHECK_EQ(Got.Status, 200);
		return Got.Body;
	}
	// Its views, "12:kanban list form", each with the id of its own where it has one.
	std::string KindsOf(const FJsonDoc& Window)
	{
		std::string Out;
		FJsonDoc Modes = FJsonDoc::array();
		for (const FJsonDoc& One : Window.at("views"))
		{
			Out += (Out.empty() ? "" : " ") + (One.at(0).is_null() ? std::string() : One.at(0).dump() + ":") + One.at(1).get<std::string>();
			Modes.push_back(One.at(1));
		}
		CHECK_EQ(Window.at("view_mode"), Modes);
		return Out;
	}

	void WindowTests()
	{
		Run("window looks: kinds of view are added, taken out and put first, each with its own view", []
		{
			const FMenuWorld World;
			const auto Kinds = [&](const std::string& Text)
			{ return KindsOf(WindowOf(World.Sal, Text)); };
			const auto Numbered = [](const std::string& Text)
			{ return WithNumbers(Text); };
			const std::string Shipped = Numbered("@view_kanban:kanban list form");
			CHECK_EQ(Kinds(R"({"added": [{"kind": "pivot", "view": @view_pivot}, {"kind": "graph", "view": null}, {"kind": "document"}]})"), Numbered("@view_kanban:kanban list form @view_pivot:pivot graph document"));
			CHECK_EQ(Kinds(R"({"removed": ["kanban"]})"), "list form"); // its view goes with it, and is not the list's
			CHECK_EQ(Kinds(R"({"removed": ["tree"]})"), Numbered("@view_kanban:kanban form"));
			CHECK_EQ(Kinds(R"({"first": "list"})"), Numbered("list @view_kanban:kanban form"));
			CHECK_EQ(Kinds(R"({"first": "form"})"), Numbered("form @view_kanban:kanban list"));
			CHECK_EQ(Kinds(R"({"added": [{"kind": "pivot", "view": @view_pivot}], "removed": ["list"], "first": "pivot"})"), Numbered("@view_pivot:pivot @view_kanban:kanban form"));
			CHECK_EQ(Kinds(R"({"removed": ["kanban"], "added": [{"kind": "kanban", "view": null}]})"), "list form kanban"); // another view of the same kind
			for (const char* Same : {
					 R"({"added": [{"kind": "pivot", "view": @view_partners}]})", R"({"added": [{"kind": "pivot", "view": @view_kanban}]})", R"({"added": [{"kind": "pivot", "view": @view_off}]})", R"({"added": [{"kind": "pivot", "view": 987654}]})",
					 R"({"added": [{"kind": "pivot", "view": @view_change}]})", R"({"added": [{"kind": "calendar"}]})", R"({"removed": ["kanban", "list"], "added": [{"kind": "document"}]})", // a change to a view is none to ask for, a model without dates has no calendar, and a printed page shows no records together
					 R"({"added": [{"kind": "pivot", "view": 0}]})", R"({"added": [{"kind": "pivot", "view": "@view_pivot"}]})", R"({"added": [{"kind": "pivot", "view": false}]})",
					 R"({"added": [{"kind": "list", "view": null}, {"kind": "tree", "view": null}, {"kind": "form", "view": null}, {"kind": "search", "view": null}, {"kind": "script", "view": null}, {"kind": 5}, {"view": null}, "pivot", 7, null]})",
					 R"({"added": {"kind": "pivot"}, "removed": "kanban", "first": ["list"]})", R"({"removed": ["form", "search", "nothing", 5, null]})", R"({"first": "pivot"})", R"({"first": "nothing"})",
					 R"({"removed": ["kanban", "list"]})", R"({"removed": ["kanban", "list"], "first": "form"})", R"({"removed": ["kanban", "list"], "added": [{"kind": "pivot", "view": @view_partners}], "first": "form"})"})
			{
				CHECK_EQ(Kinds(Same), Shipped);
			}
			CHECK_EQ(Kinds(R"({"added": [{"kind": "pivot", "view": @view_pivot}, {"kind": "pivot", "view": null}, {"kind": "graph"}, {"kind": "graph"}]})"), Numbered("@view_kanban:kanban list form @view_pivot:pivot graph")); // each once
			CHECK_EQ(Kinds(R"({"added": [{"kind": "pivot", "view": @view_partners}, {"kind": "pivot"}]})"), Numbered("@view_kanban:kanban list form pivot"));
			// The form does not come first by what is taken out: a client would open a new record. It does where it is said to, or did.
			CHECK_EQ(Kinds(R"({"removed": ["kanban", "list"], "added": [{"kind": "pivot", "view": @view_pivot}]})"), Numbered("@view_pivot:pivot form"));
			CHECK_EQ(Kinds(R"({"removed": ["kanban", "list"], "added": [{"kind": "pivot", "view": @view_pivot}], "first": "form"})"), Numbered("form @view_pivot:pivot"));
			const auto Written = [&](const char* Modes, const std::string& Text)
			{
				PutRaw("ir_act_window", MenuId("open_orders"), "view_mode", FValue(Modes));
				return Kinds(Text);
			};
			CHECK_EQ(Written("form,list", R"({"added": [{"kind": "graph"}]})"), Numbered("@view_kanban:form list graph"));
			CHECK_EQ(Written("list,form,search", R"({"removed": ["list"]})"), Numbered("@view_kanban:list form search")); // a search shows no records either
			CHECK_EQ(Written("nothing", R"({"added": [{"kind": "graph"}]})"), "graph");
		});

		Run("window looks: nothing else of a window changes, and one that is not there for a person stays gone", []
		{
			const FMenuWorld World;
			const FJsonDoc Shipped = WindowOf(World.Sal, "{}");
			CHECK_EQ(WindowOf(World.Sal, R"({"res_model": "res.partner", "domain": [], "domain_text": "[]", "context": {}, "groups": [], "limit": 1, "res_id": 1, "target": "new", "name": "x", "views": [], "view_mode": ["list"], "search_view_id": 1, "id": 1, "help": "x"})"), Shipped);
			const std::string Address = WithNumbers("/api/actions/@open_orders");
			SayOfWindows(R"({"added": [{"kind": "pivot", "view": @view_pivot}], "first": "pivot", "res_model": "res.partner"})");
			const FRemote Gone = AskAs(World.Nia, "GET", Address);
			CHECK_EQ(Gone.Status, 404);
			SayOfWindows("{}");
			CHECK_EQ(Gone.Body, AskAs(World.Nia, "GET", Address).Body); // and nothing tells that something was said of it
			// Debug mode shows the window as the screen was given it.
			const FJsonDoc Given = WindowOf(World.Admin, R"({"removed": ["kanban"], "filters_on": ["late"]})");
			CHECK(Given != Shipped);
			CHECK_EQ(AskAs(World.Admin, "POST", "/api/debug/screen", {{"model", "sale.order"}, {"view_type", "list"}, {"action_id", MenuId("open_orders")}}).Body.at("action"), Given);
		});

		Run("window looks: a window a method answers with is as shipped but for the method's own words", []
		{
			const FMenuWorld World({"sale", "thide", "tlooks", "tanswered"});
			const st_id Window = MenuId("open_orders");
			const auto Answered = [&](const std::string& More)
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Env["sale.order"].Browse({World.World.Own}), Env.Vals({{"note", FValue(Env.Hold("type=ir.actions.act_window;id=#" + std::to_string(Window) + More))}}));
					Env.Commit();
				});
				return KindsOf(On(World.Sal, "sale.order", "call/t_answer", {{"ids", {World.World.Own}}}).Body.at("result"));
			};
			SayOfWindows(R"({"removed": ["kanban"], "first": "form"})");
			CHECK_EQ(Answered(""), WithNumbers("@view_kanban:kanban list form"));
			CHECK_EQ(Answered(";view_id=#7"), "7:kanban list form"); // the kind that was written first
		});

		Run("window looks: filters are put on and taken off, and the context and its text say the same", []
		{
			const FMenuWorld World;
			const auto Context = [&](const std::string& Text)
			{
				const FJsonDoc Window = WindowOf(World.Sal, Text);
				std::string Json;
				CHECK(Core::PythonToJson(Window.at("context_text").get<std::string>(), Json));
				CHECK_EQ(ParseJson(Json.c_str()), Window.at("context"));
				return Window.at("context");
			};
			const FJsonDoc Shipped = Context("{}");
			const auto With = [&](const std::string& On, bool bMine)
			{
				FJsonDoc Out = Shipped;
				if (!bMine)
				{
					Out.erase("search_default_mine");
				}
				if (!On.empty())
				{
					Out.emplace("search_default_" + On, 1);
				}
				return Out;
			};
			CHECK_EQ(Context(R"({"filters_on": ["late"]})"), With("late", true));
			CHECK_EQ(Context(R"({"filters_off": ["mine"]})"), With("", false));
			CHECK_EQ(Context(R"({"filters_on": ["late"], "filters_off": ["mine", "other"]})"), With("late", false));
			CHECK_EQ(Context(R"({"filters_on": ["mine", "late"], "filters_off": ["mine"]})"), With("late", false)); // both: off
			CHECK_EQ(Context(R"({"filters_on": ["mine"]})").at("search_default_mine"), 1);
			const std::string Longest(64, 'n');
			const std::string AsksForLongest = R"({"filters_on": [")" + Longest + "\"]}"; // beside the check: cl 19.44 misreads it within one
			CHECK_EQ(Context(AsksForLongest), With(Longest, true));
			for (const std::string& Wrong : {R"({"filters_on": [")" + Longest + "n\"]}", std::string(R"({"filters_on": ["", "a b", "a'b", "a-b", "a.b", "\u00e9", 5, null, ["late"]]})"), std::string(R"({"filters_on": "late", "filters_off": "mine"})"), std::string(R"({"filters_on": {"a": "late"}, "filters_off": null})")})
			{
				CHECK_EQ(Context(Wrong), Shipped);
			}
			// Ten of each at the most, the first ones; a name that is none takes no place.
			const FJsonDoc Ten = Context(R"({"filters_on": ["-", "f1", "f2", "f3", "f4", "f5", "f6", "f7", "f8", "f9", "f10", "f11"]})");
			CHECK(Ten.contains("search_default_f10") && !Ten.contains("search_default_f11"));
			CHECK(Context(R"({"filters_off": ["f1", "f2", "f3", "f4", "f5", "f6", "f7", "f8", "f9", "f10", "mine"]})").contains("search_default_mine"));

			// One that only the client can read stays as it is; an empty one is given the filter.
			const auto Written = [&](const char* Text)
			{ PutRaw("ir_act_window", MenuId("open_orders"), "context", FValue(Text)); };
			const std::string On = R"({"filters_on": ["late"], "filters_off": ["mine"]})";
			Written("{'search_default_mine': uid}");
			const FJsonDoc OfClient = WindowOf(World.Sal, On);
			CHECK(OfClient.at("context").is_null() && OfClient.at("context_text") == "{'search_default_mine': uid}");
			const std::string ByHand = "{ \"search_default_mine\":1, }"; // left as somebody wrote it where nothing changes
			for (const char* Nothing : {"{}", R"({"filters_off": ["late"]})"})
			{
				Written(ByHand.c_str());
				CHECK_EQ(WindowOf(World.Sal, Nothing).at("context_text"), ByHand);
			}
			Written("['search_default_mine']");
			CHECK_EQ(WindowOf(World.Sal, On).at("context_text"), "['search_default_mine']");
			Written("");
			CHECK_EQ(Context(On), ParseJson(R"({"search_default_late": 1})"));
			const std::string Full = "{'a': '" + std::string((size_t{64} << 10U) - 9, 'a') + "'}"; // as long as one is read
			Written(Full.c_str());
			CHECK_EQ(WindowOf(World.Sal, On).at("context_text"), Full);
			// A filter named after a field that is kept from a person tells them nothing of it.
			AsSystem([](FEnv& Env)
			{
				Base::Write(Env.Ref("tmenus.open_orders"), Env.Vals({{"res_model", "res.partner"}, {"context", "{}"}, {"domain", "[]"}}));
				Env.Commit();
			});
			const Server::FHeaders Eva = LogIn("eva", EvaPw); // who reads customers, but not what they are remarked on for the sales roles
			CHECK(Has(WindowOf(World.Sal, R"({"filters_on": ["t_remark"]})").dump(), "t_remark"));
			CHECK(!Has(WindowOf(Eva, R"({"filters_on": ["t_remark"]})").dump(), "t_remark"));
		});
	}

	void MenuLooksTestsEach()
	{
		ShippedTests();
		ArrangedTests();
		WhoSeesTests();
		PictureTests();
		WindowTests();
	}
} // namespace

extern const FArea ServerMenuLooksTests;
constinit const FArea ServerMenuLooksTests("menu looks", {&AppTmenus, &AppTlooks}, MenuLooksTestsEach);
