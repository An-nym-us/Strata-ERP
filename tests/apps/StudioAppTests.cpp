// The apps an administrator makes in Studio out of screens there are, and the entries put into the menu of a shipped app
// (apps/studio, Apps.h, Entries.h): what one may say, where entries stand, who is sent them, and what is left when an app, a
// role, a menu or Studio goes.
#include "StudioMenuWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StudioTests;

// An app that tells sellers alone what a contact brings in, and nobody at all a secret of theirs.
STRATA_STATIC_APP(AppTmargin, "tmargin", "1.0", "sale")
{
	App.Extend("res.partner").Field("t_margin", Integer().Groups("sale.group_sale_salesman")).Field("t_pin", Char().Secret());
}

namespace
{
	constexpr TMethod<int64_t(int64_t, std::string_view, int64_t)> PublishApp{"publish"};
	constexpr TMethod<void(int64_t, std::string_view)> TakeAppAway{"take_app_away"};

	constexpr const char* Orders = "sale.action_orders";
	constexpr const char* Manager = "sale.group_sale_manager";
	constexpr const char* NoApp = "This app is not there.";

	// ---- arrangements, as the editor writes them ----

	FJsonDoc Screen(const FJsonDoc& Action = Orders)
	{
		return {{"kind", "screen"}, {"action", Action}};
	}
	FJsonDoc Records(const FJsonDoc& Conditions, const FJsonDoc& Action = Orders)
	{
		return {{"kind", "records"}, {"action", Action}, {"conditions", Conditions}};
	}
	FJsonDoc Group()
	{
		return {{"kind", "group"}};
	}
	FJsonDoc Cheap()
	{
		return FJsonDoc::array({FJsonDoc::array({"total_amount", "<", 100})});
	}
	// Behind this one: an entry of Studio's, or a shipped menu by its name.
	FJsonDoc At(const std::string& Name)
	{
		return {{Name.starts_with("studio_") ? "entry" : "menu", Name}};
	}
	FJsonDoc Entry(const std::string& Name, const FJsonDoc& Opens = Screen(), const std::string& After = "", const std::string& Under = "")
	{
		FJsonDoc Out{{"name", "studio_" + Name}, {"label", Name}, {"opens", Opens}};
		if (!After.empty())
		{
			Out["after"] = At(After);
		}
		if (!Under.empty())
		{
			Out["under"] = At(Under);
		}
		return Out;
	}
	FJsonDoc With(FJsonDoc Whole, const char* Member, const FJsonDoc& Value)
	{
		Whole[Member] = Value;
		return Whole;
	}
	FJsonDoc Entries(const std::vector<FJsonDoc>& Listed)
	{
		return {{"entries", Listed}};
	}
	FJsonDoc OwnApp(const std::string& Name, const std::vector<FJsonDoc>& Listed, const FStrings& Roles = {})
	{
		return {{"about", {{"name", Name}, {"picture", "app-bike"}, {"roles", Roles}}}, {"entries", Listed}};
	}
	// So many entries, one behind the other.
	std::vector<FJsonDoc> Many(size_t Count)
	{
		std::vector<FJsonDoc> Out;
		for (size_t Index = 0; Index < Count; ++Index)
		{
			Out.push_back(Entry("e" + std::to_string(Index), Screen(), (Index != 0) ? "studio_e" + std::to_string(Index - 1) : ""));
		}
		return Out;
	}

	// ---- menus, as a client gets them ----

	// What an entry of an app opens for this person.
	FRemote Opened(const Server::FHeaders& Who, const std::string& App, const std::string& Label)
	{
		const FJsonDoc Menus = AskAs(Who, "GET", "/api/menus").Body;
		for (const FJsonDoc& One : Menus)
		{
			for (const FJsonDoc& Child : One["children"])
			{
				if (One["name"] == App && Child["name"] == Label)
				{
					return AskAs(Who, "GET", "/api/actions/" + Child["action"]["id"].dump(), nullptr);
				}
			}
		}
		return {};
	}

	// What the windows of records made for entries are called, for somebody who may read their model and counts up the numbers.
	std::string WindowsTold(const Server::FHeaders& Who, st_id After)
	{
		std::vector<st_id> Made;
		AsSystem([&](FEnv& Env)
		{ Made = Base::Search(Env["ir.actions.act_window"], FDomain{{.Field = "id", .OperatorCode = ST_GT, .Value = After}}.OrderBy("id")).Ids(); });
		std::string Out;
		for (const st_id Window : Made)
		{
			Out += (Out.empty() ? "" : ", ") + AskAs(Who, "GET", "/api/actions/" + std::to_string(Window)).Body.at("name").get<std::string>();
		}
		return Out;
	}

	// ---- the database ----

	st_id NewestWindow()
	{
		st_id Out = 0;
		AsSystem([&](FEnv& Env)
		{ Out = Base::Search(Env["ir.actions.act_window"], FDomain().OrderBy("id desc").Limit(1)).Id(); });
		return Out;
	}
	// How many menus, windows, apps, versions and entries there are.
	std::string Counts()
	{
		std::string Out;
		for (const char* Model : {"ir.ui.menu", "ir.actions.act_window", "studio.app", "studio.app.version", "studio.entry"})
		{
			Out += std::to_string(CountOf(Model)) + " ";
		}
		return Out;
	}
	void WriteTo(const char* Model, st_id Id, const char* Field, const FValue& Value)
	{
		AsSystem([&](FEnv& Env)
		{
			Base::Write(Env[Model].Browse({Id}), Env.Vals({{Field, Value}}));
			Env.Commit();
		});
	}
	// `Parent` 0: an app of its own.
	st_id MakeMenu(const std::string& Name, st_id Parent, int64_t Sequence = 50, const FValue& Action = FValue())
	{
		st_id Out = 0;
		AsSystem([&](FEnv& Env)
		{
			Out = Base::Create(Env["ir.ui.menu"], Env.Vals({{"name", Name}, {"parent_id", (Parent != 0) ? FValue::Ref(Parent) : FValue()}, {"sequence", Sequence}, {"action", Action}})).Id();
			Env.Commit();
		});
		return Out;
	}
	st_id MenuNamedSo(const std::string& Name)
	{
		st_id Out = 0;
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Found = Base::Search(Env["ir.ui.menu"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = Name}}.WithArchived());
			Out = Found.IsEmpty() ? 0 : Found.Id();
		});
		return Out;
	}
	// The menus files of apps made, all that is kept of them.
	std::map<std::string, std::string> ShippedMenus()
	{
		std::map<std::string, std::string> Out;
		AsSystem([&](FEnv& Env)
		{
			for (const FRecordset&& Named : Base::Search(Env["ir.model.data"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = "ir.ui.menu"}}))
			{
				const FRecordset Menu = Env["ir.ui.menu"].Browse({Named.Get("res_id").AsInt()});
				Out[std::string(Named.Get("complete_name").AsStr())] = std::to_string(Menu.Id()) + " " + std::string(Menu.Get("name").AsStr()) + " " + std::string(Menu.Get("action").AsStr()) + " " + std::to_string(Menu.Get("sequence").AsInt()) +
				                                                       " " + std::to_string(Menu.Get("parent_id").IsNull() ? 0 : Menu.Get("parent_id").AsInt()) + " " + std::to_string(Menu.Get("write_date").AsDatetime().Micros);
			}
		});
		return Out;
	}

	// ---- the world ----

	struct FAppsWorld : FStudioWorld
	{
		int64_t Sales = 0;

		explicit FAppsWorld(const FStrings& Apps = {"sale", "studio"}) noexcept(false)
			: FStudioWorld(Apps), Sales(Begun("sale.menu_sale_root"))
		{
		}
		FAppsWorld(const FAppsWorld&) = delete;
		FAppsWorld& operator=(const FAppsWorld&) = delete;
		FAppsWorld(FAppsWorld&&) = delete;
		FAppsWorld& operator=(FAppsWorld&&) = delete;
		~FAppsWorld() = default;
		// What Studio calls the shipped app of this top menu.
		[[nodiscard]] int64_t Begun(const std::string& Root) const
		{
			const FRemote Got = Of(Admin, "begin_app", {Called(Root)});
			CHECK_EQ(Got.Error(), std::string());
			return Got.Status == 200 ? Got.Body["result"].get<int64_t>() : 0;
		}
		static FRemote Of(const Server::FHeaders& Who, const std::string& Method, const std::vector<FJsonDoc>& Arguments = {})
		{
			return CallOf(Who, "studio.app", Method, Arguments);
		}
		static FRemote OfVersion(const Server::FHeaders& Who, const std::string& Method, const std::vector<FJsonDoc>& Arguments)
		{
			return CallOf(Who, "studio.app.version", Method, Arguments);
		}
		static FJsonDoc Said(const FRemote& Got)
		{
			return SaidIn(Got);
		}
		static FRemote KeepApp(const Server::FHeaders& Who, int64_t App, const FJsonDoc& Content)
		{
			return KeepContent(Who, "studio.app.version", App, Content);
		}
		// Keeps and publishes an arrangement; what was refused, empty where nothing was.
		static std::string Arrange(const Server::FHeaders& Who, int64_t App, const FJsonDoc& Content)
		{
			return PublishContent(Who, "studio.app.version", App, Content);
		}
		[[nodiscard]] std::string ArrangeSales(const std::vector<FJsonDoc>& Listed) const
		{
			return Arrange(Admin, Sales, Entries(Listed));
		}
		int64_t Made(const FJsonDoc& Content) const
		{
			const FRemote Got = Of(Admin, "make_app", {Content.dump()});
			CHECK_EQ(Got.Error(), std::string());
			return Got.Status == 200 ? Got.Body["result"].get<int64_t>() : 0;
		}
	};

	// Whether the app Contacts is there for somebody: their menu, and every method of Studio's that names an app, say the same.
	void CheckContactsThere(const Server::FHeaders& Who, int64_t Contacts, bool bThere)
	{
		const std::string Told = bThere ? "" : NoApp;
		CHECK_EQ(MenuFor(Who, "Contacts") != "-", bThere);
		CHECK_EQ(FAppsWorld::Of(Who, "begin_app", {Called("contacts.menu_contacts_root")}).Error(), Told);
		CHECK_EQ(FAppsWorld::Of(Who, "menu_of_app", {Contacts}).Error(), Told);
		CHECK_EQ(FAppsWorld::OfVersion(Who, "work_on", {Contacts}).Error(), Told);
		CHECK_EQ(Has(CallOf(Who, "studio.dashboard", "places_for_dashboards").Body.dump(), "contacts.menu_contacts_root"), bThere);
	}
	// The same where the app is for a role this administrator has in a second company alone.
	void CheckContactsOfWest(const char* Login, const char* Password)
	{
		const FAppsWorld World;
		const int64_t Contacts = World.Begun("contacts.menu_contacts_root");
		const st_id Role = MakeNight();
		WriteTo("ir.ui.menu", Called("contacts.menu_contacts_root"), "group_ids", FValue::Ids({Role}));
		const st_id West = MakeWest(Login, Role);
		const Server::FHeaders Who = LogIn(Login, Password);
		WorkIn(Who, {World.Company});
		CheckContactsThere(Who, Contacts, false);
		WorkIn(Who, {West});
		CheckContactsThere(Who, Contacts, true);
		WorkIn(Who, {West, World.Company});
		CheckContactsThere(Who, Contacts, true);
		WorkIn(Who, {World.Company, West});
		CheckContactsThere(Who, Contacts, true);
	}

	void PlaceTests()
	{
		Run("studio apps: entries stand where they say, behind each other, before all and in groups, and no shipped menu is written", []
		{
			const FAppsWorld World;
			CHECK_EQ(MenuFor(World.Admin), Shown({OrdersShown, ProductsShown, ReportingShown}));
			const std::map<std::string, std::string> Before = ShippedMenus();
			CHECK_EQ(World.ArrangeSales({Entry("first"), Entry("b", Screen(), AtOrders), Entry("c", Screen(Partners), "studio_b"), Entry("mine", Group(), AtProducts), Entry("in", Screen(), "", "studio_mine"), Entry("also", Screen(), "studio_in", "studio_mine")}), std::string());
			CHECK_EQ(MenuFor(World.Admin), Shown({"first", OrdersShown, "b", "c", ProductsShown, "mine (in, also)", ReportingShown}));
			CHECK_EQ(MenuFor(World.Seller), Shown({"first", OrdersShown, "b", "c", ProductsShown, "mine (in, also)"}));
			CHECK_EQ(World.ArrangeSales({Entry("mine", Group()), Entry("also", Screen(), "", "studio_mine"), Entry("in", Screen(), "studio_also", "studio_mine"), Entry("c", Screen(Partners), AtOrders), Entry("b", Screen(), "studio_c"), Entry("last", Screen(), AtProducts)}), std::string());
			CHECK_EQ(MenuFor(World.Admin), Shown({"mine (also, in)", OrdersShown, "c", "b", ProductsShown, "last", ReportingShown}));
			CHECK_EQ(World.ArrangeSales({Entry("b", Screen(), AtProducts)}), std::string());
			CHECK_EQ(MenuFor(World.Admin), Shown({OrdersShown, ProductsShown, "b", ReportingShown}));
			CHECK_EQ(World.ArrangeSales({}), std::string());
			CHECK_EQ(MenuFor(World.Admin), Shown({OrdersShown, ProductsShown, ReportingShown}));
			CHECK_EQ(CountOf("studio.entry"), 0);
			CHECK(ShippedMenus() == Before);
		});

		Run("studio apps: an entry can stand under a shipped one that opens nothing, by its name or its number, and nowhere deeper", []
		{
			const FAppsWorld World;
			const int64_t Contacts = World.Begun("contacts.menu_contacts_root");
			CHECK_EQ(World.Arrange(World.Admin, Contacts, Entries({Entry("in", Screen(Partners), "contacts.menu_partner_tags", "contacts.menu_contacts_config")})), std::string());
			CHECK_EQ(MenuFor(World.Admin, "Contacts"), std::string("Contacts, Configuration (Contact Tags, in)"));
			FJsonDoc ByNumber = Entry("in", Screen(Partners));
			ByNumber["under"] = {{"menu", Called("contacts.menu_contacts_config")}};
			CHECK_EQ(World.Arrange(World.Admin, Contacts, Entries({ByNumber})), std::string());
			CHECK_EQ(MenuFor(World.Admin, "Contacts"), std::string("Contacts, Configuration (in, Contact Tags)"));
			// Under one that opens a screen itself, one of another app, or one two steps down, it would not be found: it stands at the end.
			for (const char* Under : {"contacts.menu_contacts", "sale.menu_orders", "contacts.menu_partner_tags", "contacts.menu_contacts_root", "contacts.nothing", "contacts.action_partners"})
			{
				CHECK_EQ(World.Arrange(World.Admin, Contacts, Entries({Entry("in", Screen(Partners), "", Under)})), std::string());
				CHECK_EQ(Under + (" " + MenuFor(World.Admin, "Contacts")), Under + std::string(" Contacts, Configuration (Contact Tags), in"));
			}
			CHECK_EQ(World.Arrange(World.Admin, Contacts, Entries({Entry("in", Screen(Partners), "contacts.nothing")})), std::string());
			CHECK_EQ(MenuFor(World.Admin, "Contacts"), std::string("Contacts, Configuration (Contact Tags), in"));
		});

		Run("studio apps: an entry stands behind a menu that was made after it, and before one of a higher number", []
		{
			const FAppsWorld World;
			CHECK_EQ(World.ArrangeSales({Entry("a", Screen(), AtProducts)}), std::string());
			const st_id Root = Called("sale.menu_sale_root");
			const std::string Opens = "ir.actions.act_window," + std::to_string(Called(Orders));
			const st_id Later = MakeMenu("later", Root, 25, FValue(Opens));
			MakeMenu("end", Root, 70, FValue(Opens));
			FJsonDoc Behind = Entry("a");
			Behind["after"] = {{"menu", Later}};
			CHECK_EQ(World.ArrangeSales({Behind}), std::string());
			CHECK_EQ(MenuFor(World.Admin), Shown({OrdersShown, ProductsShown, "later", "a", ReportingShown, "end"}));
			CHECK_EQ(CountOf("studio.entry"), 1);
		});
	}

	void SayingTests()
	{
		Run("studio apps: an arrangement says what an entry is, and nothing else", []
		{
			const FAppsWorld World;
			const FJsonDoc Good = Entry("a");
			const std::vector<FJsonDoc> Wrong{
				FJsonDoc::array(), With(Entries({Good}), "about", OwnApp("Mine", {}).at("about")), With(Entries({Good}), "colour", "red"), Entries({With(Good, "icon", "x")}), Entries({With(Good, "name", "orders")}), Entries({With(Good, "name", "studio_'a")}), Entries({With(Good, "name", 5)}),
				Entries({Good, Good}), Entries({With(Good, "label", "two\nlines")}), Entries({With(Good, "opens", FJsonDoc::object())}), Entries({Entry("a", {{"kind", "web"}, {"action", Orders}})}), Entries({Entry("a", {{"kind", "screen"}})}), Entries({Entry("a", Screen("sale.'x"))}), Entries({Entry("a", Screen(1.5))}),
				Entries({Entry("a", With(Screen(), "conditions", Cheap()))}), Entries({Entry("a", With(Group(), "action", Orders))}), Entries({Entry("a", Records(FJsonDoc::array()))}), Entries({Entry("a", Records(FJsonDoc::array({"|"})))}), Entries({Entry("a", With(Records(Cheap()), "domain", "[]"))}),
				Entries({With(Good, "after", FJsonDoc::object())}), Entries({With(Good, "after", {{"menu", AtOrders}, {"entry", "studio_b"}})}), Entries({With(Good, "after", {{"menu", 1.5}})}), Entries({With(Good, "under", AtOrders)}), Entries({With(Good, "roles", "sale.group_sale_manager")}), Entries({With(Good, "roles", FJsonDoc::array({5}))})};
			for (const FJsonDoc& Content : Wrong)
			{
				CHECK_EQ(Content.dump() + " " + std::to_string(World.KeepApp(World.Admin, World.Sales, Content).Status), Content.dump() + " 422");
			}
			CHECK_EQ(CountOf("studio.app.version"), 0);
			CHECK_EQ(World.KeepApp(World.Admin, World.Sales, Entries({Good})).Error(), std::string());
		});

		Run("studio apps: an entry stands under or behind one that comes before it in the list, and under a group of the bar alone", []
		{
			const FAppsWorld World;
			const std::vector<FJsonDoc> Wrong{Entries({Entry("in", Screen(), "", "studio_mine"), Entry("mine", Group())}), Entries({Entry("b", Screen(), "studio_a"), Entry("a")}), Entries({Entry("a", Screen(), "studio_a")}), Entries({Entry("mine", Group(), "", "studio_mine")}), Entries({Entry("a"), Entry("in", Screen(), "", "studio_a")}),
			                                  Entries({Entry("mine", Group()), Entry("deeper", Group(), "", "studio_mine")})};
			for (const FJsonDoc& Content : Wrong)
			{
				CHECK_EQ(Content.dump() + " " + std::to_string(World.KeepApp(World.Admin, World.Sales, Content).Status), Content.dump() + " 422");
			}
			// A group under a shipped one is a third step for what stands in it.
			const int64_t Contacts = World.Begun("contacts.menu_contacts_root");
			CHECK_EQ(World.KeepApp(World.Admin, Contacts, Entries({Entry("mine", Group(), "", "contacts.menu_contacts_config"), Entry("in", Screen(), "", "studio_mine")})).Status, 422);
		});

		Run("studio apps: an entry is called something of 60 characters at the most, and something once it is published", []
		{
			const FAppsWorld World;
			std::string Longest;
			for (int Index = 0; Index < 60; ++Index)
			{
				Longest += "\xC3\xA9"; // counted are characters, not bytes
			}
			CHECK_EQ(World.ArrangeSales({With(Entry("a"), "label", Longest)}), std::string());
			CHECK(Has(World.ArrangeSales({With(Entry("a"), "label", Longest + "e")}), "at most 60 characters"));
			CHECK_EQ(World.KeepApp(World.Admin, World.Sales, Entries({With(Entry("a"), "label", " ")})).Error(), std::string());
			CHECK_EQ(World.ArrangeSales({With(Entry("a"), "label", " ")}), std::string("Every entry of the menu needs a name."));
			CHECK_EQ(World.Of(World.Admin, "make_app", {OwnApp(" ", {}).dump()}).Error(), std::string("Give the app a name."));
			CHECK(Has(World.Of(World.Admin, "make_app", {OwnApp(Longest + "e", {}).dump()}).Error(), "at most 60 characters"));
			CHECK_EQ(World.Of(World.Admin, "make_app", {With(OwnApp("Mine", {}), "about", {{"name", "Mine"}, {"picture", "app-../../x"}}).dump()}).Status, 422);
			CHECK_EQ(World.Of(World.Admin, "make_app", {With(OwnApp("Mine", {}), "about", {{"name", "Mine"}, {"picture", "icon"}}).dump()}).Status, 422);
			CHECK_EQ(World.Of(World.Admin, "make_app", {Entries({}).dump()}).Status, 422); // it says nothing about itself
			CHECK_EQ(CountOf("studio.app"), 1);
		});

		Run("studio apps: an app has 200 entries of Studio's at the most, all together 1000, and there are 100 apps", []
		{
			const FAppsWorld World;
			CHECK_EQ(World.ArrangeSales(Many(200)), std::string());
			CHECK_EQ(CountOf("studio.entry"), 200);
			CHECK_EQ(World.ArrangeSales(Many(201)), std::string("At most 200 entries can be added to an app."));
			const int64_t Contacts = World.Begun("contacts.menu_contacts_root");
			const auto AddRows = [&](int Count)
			{
				AsSystem([&](FEnv& Env)
				{
					for (int Index = 0; Index < Count; ++Index)
					{
						Base::Create(Env["studio.entry"], Env.Vals({{"app_id", FValue::Ref(Contacts)}, {"name", "studio_x"}, {"menu_id", FValue::Ref(Env.Ref("contacts.menu_contacts").Id())}}));
					}
					Env.Commit();
				});
			};
			AddRows(800);
			CHECK_EQ(World.ArrangeSales(Many(200)), std::string());
			AddRows(1);
			CHECK_EQ(World.ArrangeSales(Many(200)), std::string("All apps together can have at most 1000 entries made in Studio."));
			CHECK_EQ(World.ArrangeSales(Many(199)), std::string());
			AsSystem([](FEnv& Env)
			{
				for (int Index = 0; Index < 99; ++Index)
				{
					Base::Create(Env["studio.app"], Env.Vals({{"name", "one"}, {"is_own", true}}));
				}
				Env.Commit();
			});
			World.Made(OwnApp("The last", {}));
			CHECK(Has(World.Of(World.Admin, "make_app", {OwnApp("One too many", {}).dump()}).Error(), "At most 100 apps"));
		});
	}

	void RuleTests()
	{
		Run("studio apps: a screen with rules of its own shows those records alone, beside what the app says itself", []
		{
			const FAppsWorld World;
			const std::string Before = Counts();
			CHECK_EQ(World.ArrangeSales({Entry("cheap", Records(Cheap()), AtOrders)}), std::string());
			const FJsonDoc Window = Opened(World.Seller, "Sales", "cheap").Body;
			CHECK_EQ(Window["domain_text"], "[('state', '=', 'sale'), ('total_amount', '<', 100)]");
			CHECK_EQ(Window["name"], "Orders"); // not its label: the app is kept to a role, and a window tells its name to all who may read the records
			CHECK_EQ(Window["res_model"], "sale.order");
			AsSystem([](FEnv& Env)
			{
				Base::Write(Env.Ref(Orders), Env.Vals({{"domain", "[('state', '=', 'sale')]"}}));
				Env.Commit();
			});
			// Its number is in the addresses people keep: it stays when the entry is called otherwise, and moved.
			CHECK_EQ(World.ArrangeSales({Entry("other", Records(Cheap())), With(Entry("cheap", Records(Cheap()), AtProducts), "label", "Low")}), std::string());
			const FJsonDoc Renamed = Opened(World.Seller, "Sales", "Low").Body;
			CHECK_EQ(Renamed["id"], Window["id"]);
			CHECK_EQ(Renamed["domain_text"], "[('state', '=', 'sale'), ('total_amount', '<', 100)]");
			// The one that is left keeps its window, whichever row of the menu it has now.
			CHECK_EQ(World.ArrangeSales({Entry("cheap", Records(Cheap()))}), std::string());
			CHECK_EQ(Opened(World.Seller, "Sales", "cheap").Body["id"], Window["id"]);
			CHECK_EQ(World.ArrangeSales({}), std::string());
			CHECK_EQ(CountOf("ir.actions.act_window"), std::stoll(Before.substr(Before.find(' ') + 1)));
		});

		Run("studio apps: rules nobody can search by, and a screen that is not there, are refused", []
		{
			const FAppsWorld World;
			CHECK_EQ(World.ArrangeSales({Entry("a", Records(FJsonDoc::array({FJsonDoc::array({"nothing", "=", 1})})))}), std::string("Nothing can be searched by 'nothing'."));
			for (const FJsonDoc& Action : std::vector<FJsonDoc>{"sale.nothing", AtOrders, 99999999, 0})
			{
				CHECK_EQ(World.ArrangeSales({Entry("a", Screen(Action))}), std::string("What 'a' is to open is not there."));
			}
			AsSystem([](FEnv& Env)
			{
				Base::Write(Env.Ref(Orders), Env.Vals({{"domain", "[('partner_id', '=', active_id)]"}}));
				Env.Commit();
			});
			CHECK_EQ(World.ArrangeSales({Entry("a")}), std::string("What 'a' is to open is not there."));
			const FJsonDoc Offered = FAppsWorld::Said(FAppsWorld::Of(World.Admin, "screens_for_apps"));
			CHECK(std::ranges::none_of(Offered, [](const FJsonDoc& One)
			{ return One["key"] == Orders; }));
		});

		Run("studio apps: a field that is kept from somebody is told to them as one that is not there, and an entry by it is left where it is", []
		{
			const FAppsWorld World({"sale", "tmargin", "studio"});
			const int64_t Contacts = World.Begun("contacts.menu_contacts_root");
			const auto By = [](const std::string& Field)
			{ return Entry("by", Records(FJsonDoc::array({FJsonDoc::array({Field, "!=", false})}), Partners), "contacts.menu_contacts"); };
			for (const char* Field : {"t_margin", "nothing", "parent_id.t_margin", "t_pin"})
			{
				CHECK_EQ(World.KeepApp(World.Ada, Contacts, Entries({By(Field)})).Error(), "Nothing can be searched by '" + std::string(Field) + "'.");
			}
			CHECK_EQ(World.KeepApp(World.Admin, Contacts, Entries({By("t_pin")})).Error(), std::string("Nothing can be searched by 't_pin'."));
			CHECK_EQ(World.Arrange(World.Admin, Contacts, Entries({By("t_margin")})), std::string());
			CHECK_EQ(MenuFor(World.Seller, "Contacts"), std::string("Contacts, by"));
			// Ada arranges beside it, and it stays as it was published.
			CHECK_EQ(World.Arrange(World.Ada, Contacts, Entries({By("t_margin"), Entry("hers", Screen(Partners), "studio_by")})), std::string());
			CHECK_EQ(MenuFor(World.Seller, "Contacts"), std::string("Contacts, by, hers"));
			CHECK_EQ(MenuFor(World.Ada, "Contacts"), std::string("Contacts, hers, Configuration (Contact Tags)"));
		});

		Run("studio apps: the screens offered are those of the menus one may read, and not those made for entries", []
		{
			const FAppsWorld World;
			const FJsonDoc Before = FAppsWorld::Said(FAppsWorld::Of(World.Admin, "screens_for_apps"));
			CHECK(std::ranges::any_of(Before, [](const FJsonDoc& One)
			{ return One["key"] == Orders && One["model"] == "sale.order" && One["rules"] == true; }));
			CHECK_EQ(World.ArrangeSales({Entry("cheap", Records(Cheap()))}), std::string());
			CHECK_EQ(World.Said(World.Of(World.Admin, "screens_for_apps")).dump(), Before.dump());
			CHECK(std::ranges::none_of(World.Said(World.Of(World.Ada, "screens_for_apps")), [](const FJsonDoc& One)
			{ return One["key"] == Orders; }));
			AsSystem([](FEnv& Env)
			{
				Base::Write(Env.Ref(Orders), Env.Vals({{"domain", "some_name"}})); // no list: nothing can be put beside it
				Env.Commit();
			});
			CHECK(std::ranges::any_of(World.Said(World.Of(World.Admin, "screens_for_apps")), [](const FJsonDoc& One)
			{ return One["key"] == Orders && One["rules"] == false; }));
			CHECK_EQ(World.ArrangeSales({Entry("cheap", Records(Cheap(), Orders)), Entry("more", Records(Cheap()))}), std::string("What 'more' is to open is not there."));
		});
	}

	// What can be called of a model from outside, as its description says.
	FStrings Callable(const Server::FHeaders& Who, const std::string& Model)
	{
		FStrings Out;
		const FJsonDoc Described = AskAs(Who, "GET", "/api/models/" + Model).Body;
		for (const FJsonDoc& Method : Described.at("methods"))
		{
			if (Method["remote"] == true)
			{
				Out.push_back(Method["name"].get<std::string>());
			}
		}
		std::ranges::stable_sort(Out);
		return Out;
	}

	// Every method of Studio's that can be called from outside, with something it can be asked.
	std::map<std::string, std::map<std::string, std::vector<FJsonDoc>>> EveryMethod()
	{
		std::map<std::string, std::map<std::string, std::vector<FJsonDoc>>> Out{
			{"studio.app", {{"begin_app", {1}}, {"make_app", {"{}"}}, {"menu_of_app", {1}}, {"own_apps", {}}, {"screens_for_apps", {}}, {"take_app_away", {1, "x"}}}},
			{"studio.app.version", {{"fitting", {1, "{}"}}}},
			{"studio.automation", {{"make_automation", {"x", "sale.order"}}, {"models_for_automations", {}}, {"own_automations", {}}, {"remove_automation", {1, "x"}}, {"rename_automation", {1, "x"}}, {"steps_for_automation", {1}}, {"switch_automation", {1, false}}, {"try_automation", {1, "{}", 1}}}},
			{"studio.automation.version", {}},
			{"studio.dashboard", {{"copy_dashboard", {1, "x"}}, {"make_dashboard", {"{}"}}, {"own_dashboards", {}}, {"places_for_dashboards", {}}, {"put_dashboard_back", {1}}, {"take_dashboard_away", {1, "x"}}, {"take_dashboard_down", {1}}}},
			{"studio.dashboard.version", {{"lost_in_dashboard", {1, "{}"}}}},
			{"studio.entry", {}},
			{"studio.screen", {{"after", {1, "[]"}}, {"button_choices", {1}}, {"drop_printed_document", {1}}, {"fitting", {1, "[]"}}, {"look", {1, "[]"}}, {"make_printed_document", {"res.partner", "x"}}, {"needed_by", {1, "[]"}}, {"printed_documents", {"res.partner"}}, {"roles", {}}, {"screens_to_open", {1}}, {"written", {1, "[]"}}}}};
		for (const char* const Versions : {"studio.app.version", "studio.automation.version", "studio.dashboard.version", "studio.screen"})
		{
			Out[Versions].insert({{"content_of", {1, 1}}, {"drop_draft", {1, ""}}, {"keep_draft", {1, "{}", 0, ""}}, {"publish", {1, "", 0}}, {"work_on", {1}}});
		}
		return Out;
	}

	void RightTests()
	{
		Run("studio: an administrator who is forbidden to change views is refused by every method there is, before it says anything", []
		{
			const FAppsWorld World;
			const FStrings Everywhere = Callable(World.Ada, "studio.button"); // it has none of its own
			ForbidViews("ada");
			const Server::FHeaders Ada = LogIn("ada", "ada's own password");
			for (const auto& [Model, Methods] : EveryMethod())
			{
				FStrings Expected = Everywhere;
				for (const auto& [Method, Arguments] : Methods)
				{
					Expected.push_back(Method);
					const FRemote Got = CallOf(Ada, Model, Method, Arguments);
					CHECK_EQ(Model + "." + Method + " " + std::to_string(Got.Status) + (Has(Got.Error(), "(ir.ui.view)") ? " views" : " " + Got.Error()), Model + "." + Method + " 403 views");
				}
				std::ranges::stable_sort(Expected);
				CHECK_EQ(Callable(World.Admin, Model), Expected); // a new one is named above, and asks the same
			}
		});

		Run("studio apps: that a shipped app is arranged, and how, is not told by the rows to an administrator who is not sent it", []
		{
			const FAppsWorld World;
			CHECK_EQ(World.ArrangeSales({Entry("mine")}), std::string());
			const int64_t Own = World.Made(OwnApp("Rentals", {Entry("orders")}));
			CHECK_EQ(World.Arrange(World.Admin, Own, OwnApp("Rentals", {Entry("orders")})), std::string());
			for (const auto& [Model, Field] : std::vector<std::pair<const char*, const char*>>{{"studio.app", "id"}, {"studio.app.version", "app_id"}, {"studio.entry", "app_id"}})
			{
				CHECK_EQ(CountOf(Model), 2);
				for (const Server::FHeaders& Who : {World.Admin, World.Ada}) // a rule cannot tell them apart; the methods do
				{
					CHECK_EQ(std::string(Model) + " " + On(Who, Model, "count").Body.at("count").dump(), std::string(Model) + " 1");
					CHECK_EQ(On(Who, Model, "count", FJsonDoc{{"domain", FJsonDoc::array({FJsonDoc::array({Field, "=", World.Sales})})}}).Body.at("count"), 0);
				}
			}
			CHECK_EQ(World.OfVersion(World.Admin, "work_on", {World.Sales}).Error(), std::string());
			CHECK_EQ(World.OfVersion(World.Ada, "work_on", {World.Sales}).Error(), std::string(NoApp));
		});

		Run("studio apps: an app for a role that counts in one company is there while one works in it, and else told as one that is not there", []
		{ CheckContactsOfWest("ada", "ada's own password"); });

		Run("studio apps: the same for an administrator who manages users as well, whichever company is the current one", []
		{ CheckContactsOfWest("admin", AdminPw); });

		Run("studio apps: an app is not there for somebody from whom the condition of its only window is kept", []
		{
			const FAppsWorld World;
			const int64_t Contacts = World.Begun("contacts.menu_contacts_root");
			WriteTo("ir.ui.menu", Called("contacts.menu_contacts_config"), "active", false);
			CheckContactsThere(World.Ada, Contacts, true);
			KeepPartnersToSellers();
			CheckContactsThere(World.Ada, Contacts, false);
			CheckContactsThere(World.Admin, Contacts, true);
		});

		Run("studio apps: a colleague's entry to a window that is not there for somebody stays when they arrange the rest", []
		{
			const FAppsWorld World;
			const int64_t Contacts = World.Begun("contacts.menu_contacts_root");
			KeepPartnersToSellers();
			const FJsonDoc People = Entry("people", Screen(Partners), "contacts.menu_contacts");
			CHECK_EQ(World.Arrange(World.Admin, Contacts, Entries({People})), std::string());
			CHECK_EQ(World.Arrange(World.Ada, Contacts, Entries({People, Entry("tags", Screen("contacts.action_partner_tags"), "studio_people")})), std::string());
			CHECK_EQ(MenuFor(World.Seller, "Contacts"), std::string("Contacts, people, tags"));
			CHECK_EQ(MenuFor(World.Ada, "Contacts"), std::string("tags, Configuration (Contact Tags)"));
			// Another one of hers is refused as one that opens nothing, and the window is not among those she can choose.
			CHECK_EQ(World.Arrange(World.Ada, Contacts, Entries({People, Entry("b", Screen(Partners))})), std::string("What 'b' is to open is not there."));
			const auto IsOffered = [](const Server::FHeaders& Who)
			{ return Has(FAppsWorld::Of(Who, "screens_for_apps").Body.at("result").get<std::string>(), Partners); };
			CHECK(IsOffered(World.Admin) && !IsOffered(World.Ada));
		});

		Run("studio apps: menus that somebody put below one another in a circle are read to an end", []
		{
			const FAppsWorld World;
			const st_id Root = Called("sale.menu_sale_root");
			WriteTo("ir.ui.menu", Root, "parent_id", FValue::Ref(Called(AtOrders))); // which stands in it
			CHECK_EQ(MenuFor(World.Admin), std::string("-"));
			CHECK_EQ(World.Of(World.Admin, "begin_app", {Root}).Error(), std::string(NoApp));
			CHECK_EQ(World.Of(World.Admin, "menu_of_app", {World.Sales}).Error(), std::string());
		});

		Run("studio apps: only an administrator makes and arranges apps, and only those they are sent", []
		{
			const FAppsWorld World;
			const st_id Root = Called("sale.menu_sale_root");
			const std::vector<std::pair<std::string, std::vector<FJsonDoc>>> OfApps{{"own_apps", {}}, {"begin_app", {Root}}, {"make_app", {OwnApp("Mine", {}).dump()}}, {"take_app_away", {World.Sales, "Sales"}}, {"menu_of_app", {World.Sales}}, {"screens_for_apps", {}}};
			const std::vector<std::pair<std::string, std::vector<FJsonDoc>>> OfVersions{{"work_on", {World.Sales}}, {"fitting", {World.Sales, "{}"}}, {"keep_draft", {World.Sales, Entries({}).dump(), 0, ""}}, {"publish", {World.Sales, "", 0}}, {"drop_draft", {World.Sales, ""}}, {"content_of", {World.Sales, 1}}};
			for (const auto& [Method, Arguments] : OfApps)
			{
				CHECK_EQ(Method + " " + std::to_string(World.Of(World.Seller, Method, Arguments).Status), Method + " 404");
			}
			for (const auto& [Method, Arguments] : OfVersions)
			{
				CHECK_EQ(Method + " " + std::to_string(World.OfVersion(World.Seller, Method, Arguments).Status), Method + " 404");
				// Ada looks after the settings and does not sell: she is not sent the app, and is told what is told of one that is not there.
				const FRemote Hidden = FAppsWorld::OfVersion(World.Ada, Method, Arguments);
				std::vector<FJsonDoc> OfNone = Arguments;
				OfNone[0] = 99999999;
				CHECK_EQ(Method + " " + Hidden.Error(), Method + " " + NoApp);
				CHECK_EQ(Hidden.Body.dump(), World.OfVersion(World.Ada, Method, OfNone).Body.dump());
			}
			CHECK_EQ(World.Of(World.Ada, "begin_app", {Root}).Error(), std::string(NoApp));
			CHECK_EQ(World.Of(World.Ada, "begin_app", {99999999}).Error(), std::string(NoApp));
			CHECK_EQ(World.Of(World.Ada, "menu_of_app", {World.Sales}).Error(), std::string(NoApp));
			CHECK_EQ(World.Of(World.Admin, "begin_app", {Called(AtOrders)}).Error(), std::string(NoApp)); // no app: it stands in one
			CHECK_EQ(World.Begun("sale.menu_sale_root"), World.Sales);                                    // the same one again
			CHECK_EQ(CountOf("studio.app"), 1);
		});

		Run("studio apps: an entry gives nobody a right, and a colleague's stays when somebody arranges who may not open it", []
		{
			const FAppsWorld World;
			const int64_t Contacts = World.Begun("contacts.menu_contacts_root");
			const FJsonDoc Theirs = Entry("theirs", Screen(), "contacts.menu_contacts");
			CHECK_EQ(World.Arrange(World.Admin, Contacts, Entries({Theirs})), std::string());
			CHECK_EQ(MenuFor(World.Seller, "Contacts"), std::string("Contacts, theirs"));
			CHECK_EQ(MenuFor(World.Ada, "Contacts"), std::string("Contacts, Configuration (Contact Tags)"));
			CHECK_EQ(On(World.Ada, "sale.order", "search", FJsonDoc{{"domain", FJsonDoc::array()}}).Status, 404);
			// Ada may put what she can open beside it, and move it, but not put another of the kind there: that is told as one that is gone.
			CHECK_EQ(World.Arrange(World.Ada, Contacts, Entries({Entry("hers", Screen(Partners)), With(Theirs, "label", "Sold")})), std::string());
			CHECK_EQ(MenuFor(World.Seller, "Contacts"), std::string("hers, Contacts, Sold"));
			CHECK_EQ(World.Arrange(World.Ada, Contacts, Entries({Theirs, Entry("b")})), std::string("What 'b' is to open is not there."));
			CHECK_EQ(World.Arrange(World.Ada, Contacts, Entries({Entry("theirs", Records(Cheap()))})), std::string("What 'theirs' is to open is not there."));
		});

		Run("studio apps: a colleague's entry goes through the editor of somebody who may not open it as it was, with its rules and its window", []
		{
			const FAppsWorld World;
			const int64_t Contacts = World.Begun("contacts.menu_contacts_root");
			CHECK_EQ(World.Arrange(World.Admin, Contacts, Entries({Entry("cheap", Records(Cheap()), "contacts.menu_contacts")})), std::string());
			const FRemote Before = Opened(World.Seller, "Contacts", "cheap");
			CHECK_EQ(Before.Status, 200);
			const FJsonDoc Start = FAppsWorld::Said(FAppsWorld::OfVersion(World.Ada, "work_on", {Contacts})).at("content");
			FJsonDoc Hers = FAppsWorld::Said(FAppsWorld::OfVersion(World.Ada, "fitting", {Contacts, Start.dump()}));
			CHECK_EQ(Hers.dump(), Start.dump());
			Hers.at("entries").push_back(Entry("hers", Screen(Partners), "studio_cheap"));
			CHECK_EQ(World.Arrange(World.Ada, Contacts, Hers), std::string());
			CHECK_EQ(MenuFor(World.Seller, "Contacts"), std::string("Contacts, cheap, hers"));
			CHECK_EQ(MenuFor(World.Ada, "Contacts"), std::string("Contacts, hers, Configuration (Contact Tags)"));
			CHECK_EQ(Opened(World.Seller, "Contacts", "cheap").Body.dump(), Before.Body.dump());
		});

		Run("studio apps: an entry kept to a role is for those who have it, and for nobody once the role is gone", []
		{
			const FAppsWorld World;
			const st_id Role = MakeNight();
			WriteTo("res.users", World.Sal, "group_ids", FValue::Ids(&Role, 1, ST_IDS_ADD));
			CHECK_EQ(World.ArrangeSales({With(Entry("mine", Group(), AtProducts), "roles", NightRole()), Entry("in", Screen(), "", "studio_mine"), With(Entry("late", Screen(), "studio_mine"), "roles", NightRole()), With(Entry("both", Screen(), "studio_late"), "roles", {"own.night", Manager})}), std::string());
			const int64_t Own = World.Made(OwnApp("Nights", {Entry("a")}, NightRole()));
			CHECK_EQ(World.Arrange(World.Admin, Own, OwnApp("Nights", {Entry("a")}, NightRole())), std::string());
			const Server::FHeaders Seller = LogIn("sal", SalPw);
			CHECK_EQ(MenuFor(Seller), Shown({OrdersShown, ProductsShown, "mine (in)", "late", "both"}));
			CHECK_EQ(MenuFor(World.Admin), Shown({OrdersShown, ProductsShown, "both", ReportingShown}));
			CHECK_EQ(MenuFor(Seller, "Nights") + MenuFor(World.Admin, "Nights"), std::string("a-"));
			FAppsWorld::TakeAway("res.groups", Role);
			CHECK_EQ(MenuFor(World.Admin), Shown({OrdersShown, ProductsShown, ReportingShown, "both"})); // what stood behind an entry that is gone stands at the end
			CHECK_EQ(MenuFor(LogIn("sal", SalPw)), Shown({OrdersShown, ProductsShown}));
			CHECK_EQ(MenuFor(World.Admin, "Nights"), std::string("-"));
			// What was published so stays in the arrangement; the role is not taken for a new entry.
			CHECK_EQ(World.ArrangeSales({With(Entry("late"), "roles", NightRole()), Entry("all", Screen(), "studio_late")}), std::string());
			CHECK_EQ(MenuFor(World.Admin), Shown({OrdersShown, ProductsShown, ReportingShown, "all"}));
			CHECK_EQ(World.ArrangeSales({With(Entry("new"), "roles", NightRole())}), std::string("There is no role 'own.night'."));
			CHECK_EQ(World.Arrange(World.Admin, Own, OwnApp("Later", {Entry("a")}, NightRole())), std::string());
			CHECK_EQ(World.Of(World.Admin, "make_app", {OwnApp("New", {}, NightRole()).dump()}).Error(), std::string("There is no role 'own.night'."));
		});
	}

	void LabelTests()
	{
		Run("studio apps: the label of an entry kept to a role is not told by its window, whichever holds the role", []
		{
			const FAppsWorld World;
			const st_id Role = MakeNight();
			const st_id Before = NewestWindow();
			const int64_t Contacts = World.Begun("contacts.menu_contacts_root"); // an app for everybody
			const FJsonDoc Kept = With(Entry("secret", Records(Cheap())), "roles", NightRole());
			const FJsonDoc Shift = With(Entry("mine", Group(), "studio_secret"), "roles", NightRole());
			const FJsonDoc Everyones = Entry("open", Group(), "studio_mine");
			CHECK_EQ(World.Arrange(World.Admin, Contacts, Entries({Kept, Shift, Everyones, Entry("in", Records(Cheap()), "", "studio_mine"), Entry("told", Records(Cheap()), "", "studio_open")})), std::string());
			CHECK_EQ(WindowsTold(World.Seller, Before), std::string("Orders, Orders, told"));
			const FJsonDoc Nights = OwnApp("Nights", {Entry("late", Records(Cheap()))}, NightRole());
			const int64_t Own = World.Made(Nights);
			CHECK_EQ(World.Arrange(World.Admin, Own, Nights), std::string());
			CHECK_EQ(WindowsTold(World.Seller, Before), std::string("Orders, Orders, told, Orders"));
			// Without the role neither the entry nor the app is anybody's, and the label is still not told.
			FAppsWorld::TakeAway("res.groups", Role);
			CHECK_EQ(World.Arrange(World.Admin, Own, OwnApp("Nights", {Entry("later", Records(Cheap()))}, NightRole())), std::string());
			CHECK(!Has(WindowsTold(World.Seller, Before), "late"));
			// For everybody again, it is called by its label again.
			CHECK_EQ(World.Arrange(World.Admin, Contacts, Entries({Entry("secret", Records(Cheap()))})), std::string());
			CHECK(Has(WindowsTold(World.Seller, Before), "secret"));
		});

		Run("studio apps: nor is the label of an entry in a shipped app, or under a shipped menu, that is kept to a role", []
		{
			const FAppsWorld World;
			const st_id Before = NewestWindow();
			const FJsonDoc ToAll = Records(FJsonDoc::array({FJsonDoc::array({"name", "!=", "x"})}), Partners);
			CHECK_EQ(World.ArrangeSales({Entry("lawsuit", ToAll), Entry("debtors", ToAll, "", AtProducts)}), std::string());
			const std::string Shipped = WindowsTold(LogIn("eva", EvaPw), Before); // reads contacts, and is not sent the app
			CHECK(!Shipped.empty() && !Has(Shipped, "lawsuit") && !Has(Shipped, "debtors"));
			CHECK_EQ(World.ArrangeSales({}), std::string());
			const int64_t Contacts = World.Begun("contacts.menu_contacts_root");
			CHECK_EQ(World.Arrange(World.Admin, Contacts, Entries({Entry("inner", ToAll, "", "contacts.menu_contacts_config"), Entry("outer", ToAll)})), std::string());
			const std::string Told = WindowsTold(World.Seller, Before);
			CHECK(!Has(Told, "inner") && Has(Told, "outer"));
		});
	}

	void OwnAppTests()
	{
		Run("studio apps: a new app is its maker's until it is published, and then everybody's who may see what is in it", []
		{
			const FAppsWorld World;
			const FJsonDoc Content = OwnApp("Rentals", {Entry("orders")});
			const int64_t App = World.Made(Content);
			CHECK_EQ(MenuFor(World.Admin, "Rentals"), std::string("-"));
			CHECK_EQ(World.Said(World.Of(World.Admin, "own_apps")).dump(), FJsonDoc::array({{{"id", App}, {"name", "Rentals"}, {"picture", "app-bike"}, {"root", 0}}}).dump());
			CHECK_EQ(World.Said(World.OfVersion(World.Admin, "work_on", {App}))["draft"]["content"].dump(), Content.dump());
			// Another administrator is told nothing of it.
			CHECK_EQ(World.Of(World.Ada, "own_apps").Body["result"], "[]");
			CHECK_EQ(World.OfVersion(World.Ada, "work_on", {App}).Error(), std::string(NoApp));
			CHECK_EQ(World.Of(World.Ada, "take_app_away", {App, "Rentals"}).Error(), std::string(NoApp));
			CHECK(!Has(On(World.Ada, "studio.app", "search", FJsonDoc{{"domain", FJsonDoc::array()}, {"fields", FJsonDoc::array({"name"})}}).Body.dump(), "Rentals"));
			// It is called what the draft says, for the one who sees it.
			CHECK_EQ(World.KeepApp(World.Admin, App, OwnApp("Bikes", {Entry("orders")})).Error(), std::string());
			CHECK_EQ(World.Said(World.Of(World.Admin, "own_apps"))[0]["name"], "Bikes");
			CHECK_EQ(World.Arrange(World.Admin, App, OwnApp("Bikes", {Entry("orders")})), std::string());
			CHECK_EQ(MenuFor(World.Seller, "Bikes"), std::string("orders"));
			CHECK_EQ(MenuFor(World.Ada, "Bikes"), std::string("-")); // there is nothing in it she may read
			CHECK_EQ(World.Said(World.Of(World.Ada, "own_apps"))[0]["root"], MenuNamedSo("Bikes"));
			const FJsonDoc Menus = AskAs(World.Seller, "GET", "/api/menus").Body;
			CHECK(std::ranges::any_of(Menus, [](const FJsonDoc& One)
			{ return One["name"] == "Bikes" && Has(One["icon"].get<std::string>(), "data:image/svg+xml"); }));
			const st_id Root = MenuNamedSo("Bikes");
			CHECK_EQ(World.Arrange(World.Admin, App, With(OwnApp("Hire", {}), "about", {{"name", "Hire"}, {"picture", ""}})), std::string());
			CHECK_EQ(MenuNamedSo("Hire"), Root);                      // addresses name it
			CHECK_EQ(MenuFor(World.Admin, "Hire"), std::string("-")); // nothing is in it
		});

		Run("studio apps: one that nobody published is every administrator's once its maker is gone", []
		{
			const FAppsWorld World;
			CHECK_EQ(World.Of(World.Ada, "make_app", {OwnApp("Hers", {}).dump()}).Error(), std::string());
			CHECK_EQ(World.Of(World.Admin, "own_apps").Body["result"], "[]");
			AsSystem([](FEnv& Env)
			{
				Base::Unlink(Base::Search(Env["res.users"], {{.Field = "login", .OperatorCode = ST_EQ, .Value = "ada"}}));
				Env.Commit();
			});
			CHECK_EQ(World.Said(World.Of(World.Admin, "own_apps"))[0]["name"], "Hers");
		});

		Run("studio apps: taking an app away needs its name, and leaves nothing of it", []
		{
			const FAppsWorld World;
			const std::string Before = Counts();
			const FJsonDoc Content = OwnApp("Rentals", {Entry("mine", Group()), Entry("cheap", Records(Cheap()), "", "studio_mine"), Entry("b", Screen(), "studio_mine")});
			const int64_t App = World.Made(Content);
			CHECK_EQ(World.Arrange(World.Admin, App, Content), std::string());
			CHECK_EQ(World.KeepApp(World.Admin, App, OwnApp("Other", {})).Error(), std::string());
			const std::string Full = Counts();
			for (const char* Name : {"", "rentals", "Rentals ", "Other"}) // what everybody sees counts, not the draft
			{
				CHECK_EQ(World.Of(World.Admin, "take_app_away", {App, Name}).Error(), std::string("The app is called something else. Nothing was taken away."));
			}
			CHECK_EQ(World.Of(World.Admin, "take_app_away", {World.Sales, "Sales"}).Error(), std::string(NoApp)); // a shipped one is uninstalled
			CHECK_EQ(Counts(), Full);
			const st_id Theirs = MakeMenu("by hand", MenuNamedSo("mine"), 1, FValue("ir.actions.act_window," + std::to_string(Called(Orders))));
			CHECK_EQ(World.Of(World.Admin, "take_app_away", {App, "Rentals"}).Error(), std::string());
			CHECK_EQ(MenuNamedSo("by hand"), Theirs); // what somebody else put there is not Studio's to delete
			FAppsWorld::TakeAway("ir.ui.menu", Theirs);
			CHECK_EQ(Counts(), Before);
			CHECK_EQ(World.Of(World.Admin, "take_app_away", {App, "Rentals"}).Error(), std::string(NoApp));
			const int64_t Unseen = World.Made(OwnApp("Unseen", {}));
			CHECK_EQ(World.Of(World.Admin, "take_app_away", {Unseen, "Unseen"}).Error(), std::string());
			CHECK_EQ(Counts(), Before);
		});
	}

	void MeetingTests()
	{
		Run("studio apps: who takes an app away while somebody publishes it waits for them, and leaves nothing of what they added", []
		{
			const FAppsWorld World;
			const std::string Before = Counts();
			const int64_t App = World.Made(OwnApp("Rentals", {Entry("a")}));
			CHECK_EQ(World.Arrange(World.Admin, App, OwnApp("Rentals", {Entry("a")})), std::string());
			CHECK_EQ(World.KeepApp(World.Admin, App, OwnApp("Rentals", {Entry("a"), Entry("late", Screen(), "studio_a")})).Error(), std::string());
			const std::string Told = AnswerBehind(Administrator(), UserCalled("ada"), [&](const FEnv& Mine)
			{ CHECK_EQ(PublishApp(Mine["studio.app.version"], App, "", 1), 2); }, [&](const FEnv& Theirs)
			{
				TakeAppAway(Theirs["studio.app"], App, "Rentals");
				return std::string("gone");
			});
			CHECK_EQ(Told, std::string("gone"));
			CHECK_EQ(MenuNamedSo("late"), 0);
			CHECK_EQ(Counts(), Before);
		});

		Run("studio apps: who publishes an app while somebody publishes another waits for them, and the most of all together holds", []
		{
			const FAppsWorld World;
			const auto Kept = [&](const std::string& Name, size_t Count)
			{
				const FJsonDoc Content = OwnApp(Name, Many(Count));
				const int64_t App = World.Made(Content);
				CHECK_EQ(World.KeepApp(World.Admin, App, Content).Error(), std::string());
				return App;
			};
			for (const char* const Name : {"One", "Two", "Three", "Four"})
			{
				CHECK_EQ(World.Arrange(World.Admin, Kept(Name, 200), OwnApp(Name, Many(200))), std::string());
			}
			const int64_t Mine = Kept("Mine", 200);
			const int64_t Late = World.Of(World.Ada, "make_app", {OwnApp("Late", {Entry("people", Screen(Partners))}).dump()}).Body.at("result").get<int64_t>();
			const std::string Told = AnswerBehind(Administrator(), UserCalled("ada"), [&](const FEnv& First)
			{ CHECK_EQ(PublishApp(First["studio.app.version"], Mine, "", 0), 1); }, [&](const FEnv& Second)
			{ return std::to_string(PublishApp(Second["studio.app.version"], Late, "", 0)); });
			CHECK_EQ(Told, std::string("All apps together can have at most 1000 entries made in Studio."));
			CHECK_EQ(CountOf("studio.entry"), 1000);
		});
	}

	void LeavingTests()
	{
		Run("studio apps: one whose menus somebody put below one another in a circle can be taken away and arranged, and what was put there stays", []
		{
			const FAppsWorld World;
			const std::string Before = Counts();
			const FJsonDoc Content = OwnApp("Rentals", {Entry("a"), Entry("b")});
			const std::string Opens = "ir.actions.act_window," + std::to_string(Called(Orders));
			const auto MadeOwn = [&]
			{
				const int64_t App = World.Made(Content);
				CHECK_EQ(World.Arrange(World.Admin, App, Content), std::string());
				return App;
			};
			const auto TurnRound = [](const char* One, const char* Other)
			{
				WriteTo("ir.ui.menu", MenuNamedSo(One), "parent_id", FValue::Ref(MenuNamedSo(Other)));
				WriteTo("ir.ui.menu", MenuNamedSo(Other), "parent_id", FValue::Ref(MenuNamedSo(One)));
			};
			const int64_t Itself = MadeOwn();
			WriteTo("ir.ui.menu", MenuNamedSo("Rentals"), "parent_id", FValue::Ref(MenuNamedSo("Rentals")));
			CHECK_EQ(World.Of(World.Admin, "take_app_away", {Itself, "Rentals"}).Error(), std::string());
			CHECK_EQ(Counts(), Before);
			// Two entries, once with a menu of somebody's under them, and once in an app that is published without them.
			const int64_t Around = MadeOwn();
			const st_id Theirs = MakeMenu("by hand", MenuNamedSo("a"), 1, FValue(Opens));
			TurnRound("a", "b");
			CHECK_EQ(World.Of(World.Admin, "take_app_away", {Around, "Rentals"}).Error(), std::string());
			CHECK_EQ(MenuFor(World.Admin, "by hand"), std::string()); // on the home screen: it is not left in the circle
			// An entry and two of somebody's: those two are not left below each other either.
			const int64_t Third = MadeOwn();
			const st_id Second = MakeMenu("by hand too", Theirs, 1, FValue(Opens));
			WriteTo("ir.ui.menu", Theirs, "parent_id", FValue::Ref(MenuNamedSo("a")));
			WriteTo("ir.ui.menu", MenuNamedSo("a"), "parent_id", FValue::Ref(Second));
			CHECK_EQ(World.Of(World.Admin, "take_app_away", {Third, "Rentals"}).Error(), std::string());
			CHECK_EQ(MenuFor(World.Admin, "by hand"), std::string("by hand too"));
			FAppsWorld::TakeAway("ir.ui.menu", Second);
			const int64_t Fewer = MadeOwn();
			TurnRound("a", "b");
			CHECK_EQ(World.Arrange(World.Admin, Fewer, OwnApp("Rentals", {Entry("c")})), std::string());
			CHECK_EQ(MenuFor(World.Admin, "Rentals"), std::string("c"));
			// The app's own menu, and the one somebody put into it.
			WriteTo("ir.ui.menu", Theirs, "parent_id", FValue::Ref(MenuNamedSo("Rentals")));
			WriteTo("ir.ui.menu", MenuNamedSo("Rentals"), "parent_id", FValue::Ref(Theirs));
			CHECK_EQ(MenuFor(World.Admin, "by hand"), std::string("-"));
			CHECK_EQ(World.Of(World.Admin, "take_app_away", {Fewer, "Rentals"}).Error(), std::string());
			CHECK_EQ(MenuFor(World.Admin, "by hand"), std::string());
			FAppsWorld::TakeAway("ir.ui.menu", Theirs);
			CHECK_EQ(Counts(), Before);
		});

		Run("studio apps: an app that is uninstalled leaves no stump, and comes back as it ships", []
		{
			const FAppsWorld World;
			CHECK_EQ(World.ArrangeSales({Entry("mine", Group(), AtOrders), Entry("in", Screen(Partners), "", "studio_mine"), Entry("cheap", Records(Cheap()), "studio_mine")}), std::string());
			const int64_t Own = World.Made(OwnApp("Rentals", {Entry("orders"), Entry("cheap", Records(Cheap()), "studio_orders"), Entry("people", Screen(Partners), "studio_cheap")}));
			CHECK_EQ(World.Arrange(World.Admin, Own, World.Said(World.OfVersion(World.Admin, "work_on", {Own}))["draft"]["content"]), std::string());
			Leave("sale");
			CHECK_EQ(MenuNamedSo("Sales") + MenuNamedSo("mine") + MenuNamedSo("in"), 0);
			CHECK_EQ(MenuFor(World.Admin, "Rentals"), std::string("people"));
			CHECK_EQ(CountOf("studio.entry"), 1);
			// While it is away the rest can still be arranged, and what is gone stays in the arrangement.
			FJsonDoc Kept = FAppsWorld::Said(FAppsWorld::OfVersion(World.Admin, "work_on", {Own})).at("content");
			Kept["entries"][2]["label"] = "Contacts";
			CHECK_EQ(World.Arrange(World.Admin, Own, Kept), std::string());
			CHECK(Install({"sale"}));
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			CHECK_EQ(MenuFor(Admin), Shown({OrdersShown, ProductsShown, ReportingShown}));
			CHECK_EQ(MenuFor(Admin, "Rentals"), std::string("orders, cheap, Contacts"));
			CHECK_EQ(Opened(Admin, "Rentals", "cheap").Body["domain_text"], "[('state', '=', 'sale'), ('total_amount', '<', 100)]");
		});

		Run("studio apps: where an entry stood behind one of an app that went, it stands at the end", []
		{
			const FAppsWorld World({"sale", "loyalty", "studio"});
			const int64_t Contacts = World.Begun("contacts.menu_contacts_root");
			CHECK_EQ(World.Arrange(World.Admin, Contacts, Entries({Entry("a", Screen(Partners), "loyalty.menu_cards")})), std::string());
			CHECK_EQ(MenuFor(World.Admin, "Contacts"), std::string("Contacts, Loyalty Cards, a, Configuration (Contact Tags)"));
			Leave("loyalty");
			CHECK_EQ(MenuFor(World.Admin, "Contacts"), std::string("Contacts, Configuration (Contact Tags), a"));
			CHECK(Install({"loyalty"}));
			CHECK_EQ(MenuFor(LogIn("admin", AdminPw), "Contacts"), std::string("Contacts, Loyalty Cards, a, Configuration (Contact Tags)"));
		});

		Run("studio apps: Studio leaves no menu, no window and no app behind", []
		{
			const FAppsWorld World;
			const int64_t Menus = CountOf("ir.ui.menu");
			const int64_t Windows = CountOf("ir.actions.act_window");
			CHECK_EQ(World.ArrangeSales({Entry("mine", Group()), Entry("in", Records(Cheap()), "", "studio_mine")}), std::string());
			const FJsonDoc Content = OwnApp("Rentals", {Entry("mine", Group()), Entry("in", Records(Cheap()), "", "studio_mine")});
			CHECK_EQ(World.Arrange(World.Admin, World.Made(Content), Content), std::string());
			World.Made(OwnApp("Unseen", {}));
			Leave("studio");
			CHECK_EQ(CountOf("ir.actions.act_window"), Windows);
			CHECK_EQ(CountOf("ir.ui.menu"), Menus - 1); // Studio's own in the settings
			CHECK_EQ(MenuFor(World.Admin), Shown({OrdersShown, ProductsShown, ReportingShown}));
		});

		Run("studio apps: a menu deleted by hand takes no entry of Studio's along, and one of Studio's stays away until it is published again", []
		{
			const FAppsWorld World;
			const st_id Theirs = MakeMenu("theirs", Called("sale.menu_sale_root"));
			FJsonDoc In = Entry("in");
			In["under"] = {{"menu", Theirs}};
			CHECK_EQ(World.ArrangeSales({In, Entry("mine", Group(), AtOrders), Entry("sub", Screen(), "", "studio_mine")}), std::string());
			CHECK_EQ(MenuFor(World.Admin), Shown({OrdersShown, "mine (sub)", ProductsShown, ReportingShown, "theirs (in)"}));
			CHECK_EQ(On(World.Seller, "ir.ui.menu", "unlink", FJsonDoc{{"ids", FJsonDoc::array({Theirs})}}).Status, 404);
			CHECK_EQ(MenuFor(World.Admin), Shown({OrdersShown, "mine (sub)", ProductsShown, ReportingShown, "theirs (in)"}));
			FAppsWorld::TakeAway("ir.ui.menu", Theirs);
			CHECK_EQ(MenuFor(World.Admin), Shown({OrdersShown, "mine (sub)", ProductsShown, ReportingShown, "in"}));
			MakeMenu("by hand", MenuNamedSo("mine"), 90, FValue("ir.actions.act_window," + std::to_string(Called(Orders))));
			FAppsWorld::TakeAway("ir.ui.menu", MenuNamedSo("sub"));
			CHECK_EQ(MenuFor(World.Admin), Shown({OrdersShown, "mine (by hand)", ProductsShown, ReportingShown, "in"}));
			FAppsWorld::TakeAway("ir.ui.menu", MenuNamedSo("in"));
			CHECK_EQ(MenuFor(World.Admin), Shown({OrdersShown, "mine (by hand)", ProductsShown, ReportingShown}));
			CHECK_EQ(World.ArrangeSales({Entry("back")}), std::string());
			CHECK_EQ(MenuFor(World.Admin), Shown({"back", OrdersShown, ProductsShown, ReportingShown, "by hand"})); // it moved up when the group went
		});

		Run("studio apps: a draft is told what of it is gone, and what stood behind that stands in its place", []
		{
			const FAppsWorld World;
			const int64_t Contacts = World.Begun("contacts.menu_contacts_root");
			CHECK_EQ(World.Arrange(World.Admin, Contacts, Entries({Entry("published", Screen(), "contacts.menu_contacts")})), std::string());
			const FJsonDoc Draft = Entries({Entry("published", Screen(), "contacts.menu_contacts"), Entry("a", Screen(), "studio_published"), Entry("b", Screen(), "studio_a"), Entry("c", Screen(Partners), "studio_b"), Entry("d"), Entry("e", Screen(Partners), "studio_d")});
			CHECK_EQ(World.Said(World.OfVersion(World.Admin, "fitting", {Contacts, Draft.dump()})).dump(), Draft.dump());
			Leave("sale");
			const FJsonDoc Left = Entries({Entry("published", Screen(), "contacts.menu_contacts"), Entry("c", Screen(Partners), "studio_published"), Entry("e", Screen(Partners))});
			CHECK_EQ(World.Said(World.OfVersion(World.Admin, "fitting", {Contacts, Draft.dump()})).dump(), Left.dump());
			CHECK_EQ(World.KeepApp(World.Admin, Contacts, Draft).Status, 422);
			CHECK_EQ(World.KeepApp(World.Admin, Contacts, Left).Error(), std::string());
		});

		Run("studio apps: a draft whose group was kept to a role that is gone is told so, and what is left of it is taken", []
		{
			const FAppsWorld World;
			const st_id Role = MakeNight();
			const FJsonDoc Shift = With(Entry("shift", Group(), AtOrders), "roles", NightRole());
			CHECK_EQ(World.ArrangeSales({Entry("old"), Entry("older", Screen(), "studio_old")}), std::string());
			// Two that people have were put into it, among new ones.
			const FJsonDoc Draft = Entries({Shift, Entry("in", Screen(), "", "studio_shift"), Entry("old", Screen(), "studio_in", "studio_shift"), Entry("new", Screen(), "studio_old", "studio_shift"), Entry("older", Screen(), "studio_new", "studio_shift"), Entry("behind", Screen(), "studio_shift")});
			CHECK_EQ(World.KeepApp(World.Admin, World.Sales, Draft).Error(), std::string());
			CHECK_EQ(World.Said(World.OfVersion(World.Admin, "fitting", {World.Sales, Draft.dump()})).dump(), Draft.dump());
			FAppsWorld::TakeAway("res.groups", Role);
			const FJsonDoc Left = Entries({Entry("old", Screen(), AtOrders), Entry("older", Screen(), "studio_old"), Entry("behind", Screen(), "studio_older")});
			CHECK_EQ(World.Said(World.OfVersion(World.Admin, "fitting", {World.Sales, Draft.dump()})).dump(), Left.dump());
			CHECK_EQ(World.KeepApp(World.Admin, World.Sales, Draft).Status, 422);
			CHECK_EQ(World.Arrange(World.Admin, World.Sales, Left), std::string());
			CHECK_EQ(MenuFor(World.Admin), Shown({OrdersShown, "old", "older", "behind", ProductsShown, ReportingShown}));
			// Where all that stood in it is new, nothing of it is left.
			const FJsonDoc Alone = Entries({Shift, Entry("in", Screen(), "", "studio_shift")});
			CHECK_EQ(World.Said(World.OfVersion(World.Admin, "fitting", {World.Sales, Alone.dump()})).dump(), Entries({}).dump());
		});

		Run("studio apps: what stands under a menu one is not sent is not named either", []
		{
			const FAppsWorld World;
			const int64_t Contacts = World.Begun("contacts.menu_contacts_root");
			const auto IsNamed = [&](const char* Menu)
			{
				const FJsonDoc Told = FAppsWorld::Said(FAppsWorld::Of(World.Admin, "menu_of_app", {Contacts}));
				return Has(Told["keys"].dump(), "\"" + std::string(Menu) + "\"");
			};
			CHECK(IsNamed("contacts.menu_contacts") && IsNamed("contacts.menu_contacts_config") && IsNamed("contacts.menu_partner_tags"));
			WriteTo("ir.ui.menu", Called("contacts.menu_contacts_config"), "group_ids", FValue::Ids({MakeNight()}));
			CHECK(IsNamed("contacts.menu_contacts") && !IsNamed("contacts.menu_contacts_config") && !IsNamed("contacts.menu_partner_tags"));
		});

		Run("studio apps: one can arrange an app that is sent to them, whatever its entries open", []
		{
			const FAppsWorld World;
			const st_id Role = MakeNight();
			std::vector<std::pair<std::string, std::string>> Opening; // what it is, and what a menu says it opens
			AsSystem([&](FEnv& Env)
			{
				const auto Add = [&](const std::string& What, const char* Model, const FVals& Vals)
				{ Opening.emplace_back(What, std::string(Model) + "," + std::to_string(Base::Create(Env[Model], Vals).Id())); };
				const auto Runs = [&](const char* Model, const std::vector<st_id>& Roles)
				{ return Env.Vals({{"name", "Run"}, {"model_id", FValue::Ref(Env.Ref(Model).Id())}, {"update_path", "name"}, {"value", "\"x\""}, {"group_ids", FValue::Ids(Roles)}}); };
				Add("work on orders", "ir.actions.server", Runs("sale.model_sale_order", {}));
				Add("work for a role", "ir.actions.server", Runs("sale.model_sale_order", {Role}));
				Add("an address", "ir.actions.act_url", Env.Vals({{"name", "Help"}, {"url", "/help"}}));
				Add("a screen of the client", "ir.actions.client", Env.Vals({{"name", "Open"}, {"tag", "t.open"}}));
				Add("a screen for a role", "ir.actions.client", Env.Vals({{"name", "Kept"}, {"tag", "t.kept"}}));
				Base::Create(Env["ir.client.screen"], Env.Vals({{"name", "Kept"}, {"tag", "t.kept"}, {"module", "/studio/editor.js"}, {"group_ids", FValue::Ids({Role})}}));
				Env.Commit();
			});
			for (const char* Gone : {"ir.actions.act_url,99999999", "ir.actions.act_window,99999999", "ir.actions.nothing,1"})
			{
				Opening.emplace_back(Gone, Gone);
			}
			std::string Sent;
			for (const auto& [What, Opens] : Opening)
			{
				const st_id Menu = MakeMenu(What, 0, 50, FValue(Opens));
				for (const auto& [Who, Person] : {std::pair<std::string, const Server::FHeaders&>("admin", World.Admin), {"ada", World.Ada}})
				{
					const bool bSent = MenuFor(Person, What) != "-";
					CHECK_EQ(What + " " + Who + " " + (World.Of(Person, "begin_app", {Menu}).Status == 200 ? "yes" : "no"), What + " " + Who + " " + (bSent ? "yes" : "no"));
					Sent += bSent ? What + " " + Who + ", " : "";
				}
			}
			CHECK_EQ(Sent, std::string("work on orders admin, an address admin, an address ada, a screen of the client admin, a screen of the client ada, "));
		});

		Run("studio apps: the editor is told the names of the menus one is sent, and which are Studio's", []
		{
			const FAppsWorld World;
			CHECK_EQ(World.ArrangeSales({Entry("a")}), std::string());
			const FJsonDoc Told = FAppsWorld::Said(FAppsWorld::Of(World.Admin, "menu_of_app", {World.Sales}));
			CHECK_EQ(Told["own"].dump() + Told["root"].dump(), "false" + std::to_string(Called("sale.menu_sale_root")));
			CHECK_EQ(Told["made"].dump(), FJsonDoc::array({MenuNamedSo("a")}).dump());
			CHECK_EQ(Told["keys"].size(), size_t(8)); // Orders with three, Products with one, Reporting with one
			CHECK(std::ranges::any_of(Told["keys"], [](const FJsonDoc& One)
			{ return One == FJsonDoc::array({Called(AtOrders), AtOrders}); }));
		});
	}

	void AppsStudioAppTestsEach()
	{
		PlaceTests();
		SayingTests();
		RuleTests();
		RightTests();
		LabelTests();
		OwnAppTests();
		MeetingTests();
		LeavingTests();
	}
} // namespace

extern const FArea AppsStudioAppTests;
constinit const FArea AppsStudioAppTests("studio apps", {&AppTmargin}, AppsStudioAppTestsEach);
