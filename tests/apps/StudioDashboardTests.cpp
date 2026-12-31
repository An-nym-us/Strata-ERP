// The dashboards of Studio (apps/studio, Dashboard.h, DashboardContent.h): what one may say, who is told of what on it, who finds it in
// the menu, and what is left of it when an app, a role or Studio goes. What a reader is told is compared with what the same person
// is answered who asks for the same numbers themselves.
#include "StudioMenuWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"

#include <algorithm>
#include <cstdint>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StudioTests;

// An app that tells sellers alone what a contact is worth and since when they are one, nobody at all a key of theirs, and everybody
// that they have a role, which only those who look after the users may read, and how often they called and came.
STRATA_STATIC_APP(AppTboard, "tboard", "1.0", "sale")
{
	App.Extend("res.partner").Field("t_calls", Integer()).Field("t_visits", Integer()).Field("t_worth", Integer().Groups("sale.group_sale_salesman")).Field("t_since", Date().Groups("sale.group_sale_salesman")).Field("t_key", Char().Secret()).Field("t_role", Many2one("res.groups"));
}

// An app with a mistake in it: whoever does not look after the settings and searches contacts by its field runs into it.
static constexpr TMethod<void()> NotCounted{"_t_not_counted"};
static constexpr TMethod<FValue(int64_t, FValue)> SearchCounted{"_t_search_counted"};
STRATA_STATIC_APP(AppTboardFault, "tboard_fault", "1.0", "sale")
{
	App.Extend("res.partner").Field("t_counted", Integer().Compute(NotCounted).Search("_t_search_counted")).Method(NotCounted, [](TCall<void()>&) {}).Method(SearchCounted, [](TCall<FValue(int64_t, FValue)>& Self, int64_t, FValue)
	{
		if (!Self.Env().HasGroup("base.group_system"))
		{
			throw std::runtime_error("the abacus is broken");
		}
		return Self.Env().Hold(FDomain{{.Field = "name", .OperatorCode = ST_NE, .Value = FValue()}});
	});
}

namespace
{
	constexpr const char* Versions = "studio.dashboard.version";
	constexpr const char* NotThere = "This is not there.";
	constexpr const char* SalesPlace = "sale.menu_sale_root";
	FStrings Managers()
	{
		return {"sale.group_sale_manager"};
	}

	// ---- dashboards, as the editor writes them ----

	// `Row`: each stands below the one before it, two rows high.
	FJsonDoc Tile(const std::string& Id, const char* Type, const FJsonDoc& More, int Row = 1)
	{
		FJsonDoc Out{{"id", Id}, {"type", Type}, {"col", 1}, {"span", 6}, {"row", Row}, {"rows", 2}, {"title", "title of " + Id}};
		Out.update(More);
		return Out;
	}
	FJsonDoc Words(const std::string& Id, int Row = 1, const FJsonDoc& More = FJsonDoc::object())
	{
		FJsonDoc Out = Tile(Id, "words", {{"text", "words of " + Id}}, Row);
		Out.update(More);
		return Out;
	}
	FJsonDoc CountOrders(const std::string& Id = "orders", int Row = 1)
	{
		return Tile(Id, "number", {{"model", "sale.order"}}, Row);
	}
	FJsonDoc Board(const std::vector<FJsonDoc>& Items, const FStrings& Roles = {}, const FJsonDoc& Place = "", const std::string& Name = "Figures")
	{
		return {{"name", Name}, {"place", Place}, {"roles", Roles}, {"items", Items}};
	}
	FJsonDoc Changed(FJsonDoc Whole, const char* Member, const FJsonDoc& Value)
	{
		Whole[Member] = Value;
		return Whole;
	}
	FJsonDoc Lacking(FJsonDoc Whole, const char* Member)
	{
		Whole.erase(Member);
		return Whole;
	}
	// What readers can choose, and a tile that follows it by these fields: {{"fwhen", "date_order"}}.
	FJsonDoc Filter(const std::string& Id, const char* Kind, const FJsonDoc& More = FJsonDoc::object())
	{
		FJsonDoc Out{{"id", Id}, {"kind", Kind}};
		Out.update(More);
		return Out;
	}
	FJsonDoc Following(FJsonDoc Shown, const std::vector<std::pair<std::string, std::string>>& Fields)
	{
		Shown["follows"] = FJsonDoc::array();
		for (const auto& [Id, Field] : Fields)
		{
			Shown["follows"].push_back({{"filter", Id}, {"field", Field}});
		}
		return Shown;
	}
	FJsonDoc Choosing(const std::vector<FJsonDoc>& Filters, const std::vector<FJsonDoc>& Items)
	{
		return Changed(Board(Items), "filters", Filters);
	}
	FJsonDoc One(const char* Field, const char* Operator, const FJsonDoc& Value)
	{
		return FJsonDoc::array({FJsonDoc::array({Field, Operator, Value})});
	}
	// So many tiles, one below the other.
	std::vector<FJsonDoc> ManyWords(int Count)
	{
		std::vector<FJsonDoc> Out;
		for (int Nth = 0; Nth < Count; ++Nth)
		{
			Out.push_back(Words("w" + std::to_string(Nth), 1 + (2 * Nth)));
		}
		return Out;
	}

	// ---- what a reader is told ----

	FRemote Reading(const Server::FHeaders& Who, const FJsonDoc& Dashboard)
	{
		return AskAs(Who, "POST", "/api/studio/dashboard", {{"dashboard", Dashboard}});
	}
	// Status and words, to compare two answers whole.
	std::string Whole(const FRemote& Got)
	{
		return std::to_string(Got.Status) + " " + Got.Body.dump();
	}
	// "orders 1, hello 3": the tiles by their titles, with the row each stands in; "-" where the dashboard is not there.
	std::string TilesFor(const Server::FHeaders& Who, int64_t Dashboard)
	{
		const FRemote Got = Reading(Who, Dashboard);
		std::string Out;
		if (Got.Status == 200)
		{
			for (const FJsonDoc& Shown : Got.Body["items"])
			{
				Out += (Out.empty() ? "" : ", ") + Shown["title"].get<std::string>().substr(std::string("title of ").size()) + " " + Shown["row"].dump();
			}
		}
		else
		{
			CHECK_EQ(Got.Error(), std::string(NotThere));
			Out = "-";
		}
		return Out;
	}

	// ---- the world ----

	struct FBoardWorld : FStudioWorld
	{
		Server::FHeaders Nobody{}, NoRole, UserManager; // not logged in; nia, without a role; eva, who looks after the users

		explicit FBoardWorld(const FStrings& Apps = {"sale", "studio"}) noexcept(false)
			: FStudioWorld(Apps), NoRole(LogIn("nia", NiaPw)), UserManager(LogIn("eva", EvaPw))
		{
		}
		FBoardWorld(const FBoardWorld&) = delete;
		FBoardWorld& operator=(const FBoardWorld&) = delete;
		FBoardWorld(FBoardWorld&&) = delete;
		FBoardWorld& operator=(FBoardWorld&&) = delete;
		~FBoardWorld() = default;
		[[nodiscard]] std::vector<std::pair<std::string, Server::FHeaders>> People() const
		{
			return {{"admin", Admin}, {"ada", Ada}, {"sal", Seller}, {"nia", NoRole}, {"eva", UserManager}};
		}
		static FRemote Of(const Server::FHeaders& Who, const std::string& Method, const std::vector<FJsonDoc>& Arguments = {})
		{
			return CallOf(Who, "studio.dashboard", Method, Arguments);
		}
		int64_t Made(const FJsonDoc& Content) const
		{
			const FRemote Got = Of(Admin, "make_dashboard", {Content.dump()});
			CHECK_EQ(Got.Error(), std::string());
			return Got.Status == 200 ? Got.Body["result"].get<int64_t>() : 0;
		}
		[[nodiscard]] int64_t Shown(const FJsonDoc& Content) const
		{
			const int64_t Dashboard = Made(Content);
			CHECK_EQ(PublishContent(Admin, Versions, Dashboard, Content), std::string());
			return Dashboard;
		}
		// What is refused of a draft, empty where nothing is.
		[[nodiscard]] std::string Refused(const FJsonDoc& Content) const
		{
			return Of(Admin, "make_dashboard", {Content.dump()}).Error();
		}
	};

	// The same for a table: each of its values, by what stands along its sides.
	bool CanAskForTable(const Server::FHeaders& Who, const FJsonDoc& Shown, const FJsonDoc& Domain)
	{
		FJsonDoc Groups = FJsonDoc::array();
		for (const auto& [Field, Part] : {std::pair("by", "part"), std::pair("across", "across_part")})
		{
			if (Shown.contains(Field))
			{
				Groups.push_back(Shown[Field].get<std::string>() + (Shown.contains(Part) ? ":" + Shown[Part].get<std::string>() : ""));
			}
		}
		return std::ranges::all_of(Shown["values"], [&](const FJsonDoc& Value)
		{ return On(Who, Shown["model"].get<std::string>(), "read_group", {{"domain", Domain}, {"groupby", Groups}, {"aggregates", FJsonDoc::array({Value == "__count" ? Value.get<std::string>() : Value.get<std::string>() + ":sum"})}}).Status == 200; });
	}

	// Whether somebody gets an answer who asks for what a tile shows by themselves.
	bool CanAsk(const Server::FHeaders& Who, const FJsonDoc& Shown)
	{
		const std::string Model = Shown["model"].get<std::string>();
		FJsonDoc Domain = Shown.contains("rules") ? Shown["rules"] : FJsonDoc::array();
		if (Shown.contains("date"))
		{
			Domain.push_back(FJsonDoc::array({Shown["date"], ">", "2026-01-01"}));
		}
		if (Shown["type"] == "table")
		{
			return CanAskForTable(Who, Shown, Domain);
		}
		if (Shown["type"] == "records")
		{
			return On(Who, Model, "search", {{"domain", Domain}, {"fields", Shown["fields"]}, {"limit", 1}}).Status == 200;
		}
		const std::string Total = Shown.contains("measure") ? Shown["measure"].get<std::string>() + ":sum" : "__count";
		const FJsonDoc Groups = Shown.contains("by") ? FJsonDoc::array({Shown["by"]}) : FJsonDoc::array();
		return On(Who, Model, "read_group", {{"domain", Domain}, {"groupby", Groups}, {"aggregates", FJsonDoc::array({Total})}}).Status == 200;
	}

	// The menu a dashboard is opened by.
	st_id MenuOf(int64_t Dashboard)
	{
		st_id Out = 0;
		AsSystem([&](FEnv& Env)
		{ Out = Env["studio.dashboard"].Browse({Dashboard}).Related("menu_id").Id(); });
		return Out;
	}

	// How many screens, actions and menus dashboards have: "1 1 1" for one that is shown.
	std::string Ways()
	{
		std::string Out;
		AsSystem([&](FEnv& Env)
		{
			std::set<std::string> Actions;
			for (const FRecordset&& Action : Base::Search(Env["ir.actions.client"], FDomain{{.Field = "tag", .OperatorCode = ST_LIKE, .Value = "studio.dashboard."}}))
			{
				Actions.insert("ir.actions.client," + std::to_string(Action.Id()));
			}
			int64_t Menus = 0;
			for (const FRecordset&& Menu : Base::Search(Env["ir.ui.menu"], FDomain().WithArchived()))
			{
				const FValue Opens = Menu.Get("action");
				Menus += (!Opens.IsNull() && Actions.contains(std::string(Opens.AsStr()))) ? 1 : 0;
			}
			Out = std::to_string(Base::SearchCount(Env["ir.client.screen"], FDomain{{.Field = "tag", .OperatorCode = ST_LIKE, .Value = "studio.dashboard."}})) + " " + std::to_string(Actions.size()) + " " + std::to_string(Menus);
		});
		return Out;
	}
	bool IsToldOfScreen(const Server::FHeaders& Who, int64_t Dashboard)
	{
		return Has(AskAs(Who, "GET", "/api/screens").Body.dump(), "\"studio.dashboard." + std::to_string(Dashboard) + "\"");
	}
	// Who of them is told of its page among the screens there are, and is shown it: "sal: told, shown".
	std::string FoundBy(const std::string& Name, const Server::FHeaders& Who, int64_t Dashboard)
	{
		return Name + (IsToldOfScreen(Who, Dashboard) ? ": told, " : ": not told, ") + (Reading(Who, Dashboard).Status == 200 ? "shown" : "not shown");
	}

	// ---- an app made here, with one entry, for a dashboard to stand in ----

	struct FRentals
	{
		int64_t App = 0;
		FJsonDoc Root{}; // the number of its top menu
	};
	FJsonDoc EntryOf(const std::string& Name, const std::string& Label)
	{
		return {{"name", Name}, {"label", Label}, {"opens", {{"kind", "screen"}, {"action", "contacts.action_partners"}}}};
	}
	FJsonDoc AllRentals()
	{
		return EntryOf("studio_a", "All");
	}
	// Publishes the app with these entries. None says what it stands after, so each comes before those listed earlier.
	void ArrangeRentals(const FBoardWorld& World, int64_t App, const std::vector<FJsonDoc>& Entries, const FStrings& Roles = {})
	{
		CHECK_EQ(PublishContent(World.Admin, "studio.app.version", App, {{"about", {{"name", "Rentals"}, {"picture", "app-bike"}, {"roles", Roles}}}, {"entries", Entries}}), std::string());
	}
	void KeepRentalsTo(const FBoardWorld& World, int64_t App, const FStrings& Roles)
	{
		ArrangeRentals(World, App, {AllRentals()}, Roles);
	}
	FRentals MakeRentals(const FBoardWorld& World)
	{
		const FJsonDoc Empty{{"about", {{"name", "Rentals"}, {"picture", "app-bike"}, {"roles", FJsonDoc::array()}}}, {"entries", FJsonDoc::array()}};
		FRentals Out;
		Out.App = CallOf(World.Admin, "studio.app", "make_app", {Empty.dump()}).Body.at("result").get<int64_t>();
		KeepRentalsTo(World, Out.App, {});
		const FJsonDoc Apps = SaidIn(CallOf(World.Admin, "studio.app", "own_apps"));
		Out.Root = Apps.at(0).at("root");
		return Out;
	}

	// What a number is held against, and what readers can choose.
	void ComparingTests()
	{
		Run("studio dashboards: a goal is a number that was typed, to its last digit", []
		{
			const FBoardWorld World;
			const auto Said = [&](const FJsonDoc& Goal)
			{ return World.Refused(Board({Changed(CountOrders(), "goal", Goal)})); };
			for (const char* Goal : {"", "50000", "4.5", "0.01", "0.10", "123456789012", "123456789012.25"})
			{
				CHECK_EQ(Goal + Said(Goal), std::string(Goal));
			}
			for (const char* Goal : {"0", "0.00", "-1", "+1", "1e5", "1,5", "1234567890123", "1.234", "1.", ".5", "1.2.3", " 1", "x", "."})
			{
				CHECK_EQ(Goal + (" " + Said(Goal)), Goal + std::string(" Tile 1: a goal is a number above 0, with at most 12 digits and 2 decimals."));
			}
			for (const FJsonDoc& Goal : std::vector<FJsonDoc>{5, nullptr, "1234567890123.25", FJsonDoc::array()})
			{
				CHECK_EQ(Goal.dump() + (Said(Goal).empty() ? " taken" : " refused"), Goal.dump() + " refused");
			}
			CHECK_EQ(World.Refused(Board({Changed(CountOrders(), "less", true)})), std::string());
			CHECK(!World.Refused(Board({Changed(CountOrders(), "less", "yes")})).empty());
			const FJsonDoc Drawn = Tile("a", "chart", {{"model", "sale.order"}, {"by", "state"}});
			for (const auto& [Member, Value] : std::vector<std::pair<const char*, FJsonDoc>>{{"goal", "5"}, {"less", true}, {"against", "year"}})
			{
				CHECK_EQ(Member + std::string(World.Refused(Board({Changed(Drawn, Member, Value)})).empty() ? " taken" : " refused"), Member + std::string(" refused")); // a number alone has them
			}
		});

		Run("studio dashboards: a number is compared where it is about a time that has one before it", []
		{
			const FBoardWorld World;
			const FJsonDoc Compared = Changed(CountOrders(), "against", "before");
			const auto During = [&](const char* Period)
			{ return Changed(Changed(Compared, "date", "date_order"), "period", Period); };
			const std::string Nothing = "Tile 1: choose a time that has one before it, to compare with.";
			CHECK_EQ(World.Refused(Board({Compared})), Nothing);
			CHECK_EQ(World.Refused(Board({During("late")})), Nothing);
			CHECK_EQ(World.Refused(Board({During("month")})), std::string());
			CHECK_EQ(World.Refused(Board({Changed(During("next_7"), "against", "year")})), std::string());
			CHECK_EQ(World.Refused(Board({Changed(Compared, "against", "")})), std::string());
			CHECK(!World.Refused(Board({Changed(During("month"), "against", "decade")})).empty());
			// A time that readers choose does as well, and nothing else they choose.
			const std::vector<FJsonDoc> Filters{Filter("fwhen", "date"), Filter("fstate", "choice")};
			CHECK_EQ(World.Refused(Choosing(Filters, {Following(Compared, {{"fstate", "state"}, {"fwhen", "date_order"}})})), std::string());
			CHECK_EQ(World.Refused(Choosing(Filters, {Following(Compared, {{"fstate", "state"}})})), Nothing);
		});

		Run("studio dashboards: what readers can choose is said to its edges, and no further", []
		{
			const FBoardWorld World;
			const FJsonDoc People = Filter("fwho", "link", {{"model", "res.users"}, {"label", "Who"}});
			const std::vector<FJsonDoc> Five{Filter("fwhen", "date", {{"start", "month"}}), Changed(People, "start", "me"), Filter("fbuy", "link", {{"model", "res.partner"}, {"start", ""}}), Filter("fst8", "choice", {{"start", "sale"}, {"label", std::string(60, 'x')}}), Filter("fword", "text")};
			CHECK_EQ(World.Refused(Choosing(Five, {CountOrders()})), std::string());
			CHECK_EQ(World.Refused(Choosing({}, {CountOrders()})), std::string());
			std::vector<FJsonDoc> Six = Five;
			Six.push_back(Filter("fmore", "text"));
			const std::vector<std::vector<FJsonDoc>> Wrong{
				Six, {Five[0], Five[0]}, {Filter("orders", "date")}, {Filter("when", "date")}, {Filter("f", "date")}, {Filter("fab", "date")}, {Filter("f a b", "date")}, {Filter("fwhen", "map")}, {Lacking(Five[0], "id")}, {Lacking(Five[0], "kind")}, {Changed(Five[0], "colour", "red")}, {Changed(Five[0], "model", "res.users")}, {Lacking(People, "model")}, {Changed(People, "model", "")}, {Changed(People, "label", std::string(61, 'x'))}, {5}};
			for (const std::vector<FJsonDoc>& Filters : Wrong)
			{
				CHECK_EQ(FJsonDoc(Filters).dump() + (World.Refused(Choosing(Filters, {CountOrders()})).empty() ? " taken" : " refused"), FJsonDoc(Filters).dump() + " refused");
			}
			CHECK(!World.Refused(Changed(Board({}), "filters", "x")).empty());
			CHECK(!World.Refused(Choosing({Filter("fsame", "date")}, {CountOrders("fsame")})).empty()); // one id for a filter and a tile
			for (const FJsonDoc& Start : std::vector<FJsonDoc>{Filter("fone", "date", {{"start", "decade"}}), Filter("fone", "text", {{"start", "oak"}}), Changed(People, "start", "2"), Filter("fone", "link", {{"model", "res.partner"}, {"start", "me"}})})
			{
				CHECK_EQ(World.Refused(Choosing({Five[4], Start}, {})), std::string("Filter 2: it cannot begin with that."));
			}
		});

		Run("studio dashboards: a tile follows what is there to choose, once each, and at most one link away", []
		{
			const FBoardWorld World;
			const std::vector<FJsonDoc> Filters{Filter("fwhen", "date"), Filter("fword", "text")};
			const auto By = [&](const std::vector<std::pair<std::string, std::string>>& Fields)
			{ return World.Refused(Choosing(Filters, {Words("w"), Following(CountOrders("orders", 3), Fields)})); };
			CHECK_EQ(By({{"fwhen", "date_order"}, {"fword", "name"}}), std::string());
			CHECK_EQ(By({{"fword", "partner_id.name"}}), std::string());
			CHECK_EQ(By({{"fgone", "date_order"}}), std::string("Tile 2: it follows something that is not on this dashboard."));
			for (const std::vector<std::pair<std::string, std::string>>& Fields : std::vector<std::vector<std::pair<std::string, std::string>>>{{{"fwhen", "date_order"}, {"fwhen", "validity_date"}}, {{"fword", "partner_id.parent_id.name"}}, {{"fword", ""}}})
			{
				CHECK_EQ(Fields[0].second + (By(Fields).empty() ? " taken" : " refused"), Fields[0].second + " refused");
			}
			CHECK(!World.Refused(Choosing(Filters, {Changed(CountOrders(), "follows", FJsonDoc::array({{{"filter", "fwhen"}}}))})).empty());
			CHECK(!World.Refused(Choosing(Filters, {Changed(Words("w"), "follows", FJsonDoc::array())})).empty()); // words follow nothing
		});
	}

	void FollowingTests()
	{
		Run("studio dashboards: a field to follow by is of the kind that is chosen, and one that is hidden is refused as one that never was", []
		{
			const FBoardWorld World({"sale", "studio", "tboard"});
			const std::vector<FJsonDoc> Filters{Filter("fwhen", "date"), Filter("fwho", "link", {{"model", "res.users"}}), Filter("fbuy", "link", {{"model", "res.partner"}}), Filter("fone", "choice"), Filter("fword", "text")};
			const auto Of = [&](const char* Model, const char* Id, const std::string& Field)
			{ return World.Refused(Choosing(Filters, {Following(Tile("a", "number", {{"model", Model}}), {{Id, Field}})})); };
			const std::vector<std::tuple<const char*, const char*, const char*>> Right{{"sale.order", "fwhen", "date_order"}, {"sale.order", "fwhen", "validity_date"}, {"sale.order", "fwho", "user_id"}, {"sale.order", "fbuy", "partner_id"}, {"sale.order", "fone", "state"}, {"res.partner", "fone", "active"}, {"sale.order", "fword", "name"}, {"sale.order.line", "fwhen", "order_id.date_order"}, {"sale.order.line", "fbuy", "order_id.partner_id"}, {"sale.order", "fword", "line_ids.name"}, {"res.partner", "fwhen", "parent_id.t_since"}};
			for (const auto& [Model, Id, Field] : Right)
			{
				CHECK_EQ(Field + (" " + Of(Model, Id, Field)), Field + std::string(" "));
			}
			const std::vector<std::tuple<const char*, const char*, const char*>> Wrong{{"sale.order", "fwhen", "no_such"}, {"sale.order", "fwhen", "name"}, {"sale.order", "fwho", "partner_id"}, {"sale.order", "fbuy", "user_id"}, {"sale.order", "fbuy", "name"}, {"sale.order", "fone", "name"}, {"sale.order", "fword", "state"}, {"res.partner", "fword", "t_key"}, {"sale.order", "fword", "partner_id.t_key"}, {"sale.order", "fword", "partner_id.no_such"}, {"sale.order", "fword", "no_such.name"}, {"sale.order", "fword", "name.name"}, {"sale.order", "fwhen", "line_ids.create_date"}};
			for (const auto& [Model, Id, Field] : Wrong)
			{
				CHECK_EQ(Field + (" " + Of(Model, Id, Field)), Field + std::string(" Tile 1: a field it is to follow by is not there."));
			}
			// Ada looks after the settings and is not told since when somebody is a contact.
			for (const char* Field : {"t_since", "parent_id.t_since", "t_never"})
			{
				const FJsonDoc Content = Choosing(Filters, {Following(Tile("a", "number", {{"model", "res.partner"}}), {{"fwhen", Field}})});
				CHECK_EQ(Field + (" " + World.Of(World.Ada, "make_dashboard", {Content.dump()}).Error()), Field + std::string(" Tile 1: a field it is to follow by is not there."));
			}
		});

		Run("studio dashboards: a reader is told of what they can choose where they could ask so by themselves, and of nothing else", []
		{
			const FBoardWorld World({"sale", "studio", "tboard"});
			const FJsonDoc Contacts = Tile("contacts", "number", {{"model", "res.partner"}});
			const std::vector<FJsonDoc> Filters{Filter("fsince", "date", {{"label", "Since when"}, {"start", "year"}}), Filter("fword", "text", {{"label", "Called"}}), Filter("frole", "link", {{"model", "res.groups"}, {"label", "Role"}}), Filter("fidle", "text", {{"label", "Idle"}}), Filter("fabove", "date", {{"label", "Above"}})};
			const int64_t Dashboard = World.Shown(Choosing(Filters, {Following(Contacts, {{"fsince", "t_since"}, {"fword", "name"}, {"frole", "t_role"}, {"fabove", "parent_id.t_since"}})}));
			const auto Told = [&](const Server::FHeaders& Who)
			{
				const FJsonDoc Body = Reading(Who, Dashboard).Body;
				std::string Out;
				for (const FJsonDoc& Line : Body["items"][0]["follows"])
				{
					Out += Line["filter"].get<std::string>() + " ";
				}
				Out += "/";
				for (const FJsonDoc& One : Body["filters"])
				{
					Out += " " + One["label"].get<std::string>();
				}
				return Out;
			};
			CHECK_EQ(Told(World.Admin), std::string("fsince fword frole fabove / Since when Called Role Above"));
			CHECK_EQ(Told(World.Seller), std::string("fsince fword fabove / Since when Called Above"));
			const Server::FHeaders Colleague = World.Colleague(); // is told of contacts, and not of what is for sellers
			CHECK_EQ(Told(Colleague), std::string("fword / Called"));
			CHECK(!Has(Whole(Reading(Colleague, Dashboard)), "t_since") && !Has(Whole(Reading(Colleague, Dashboard)), "res.groups"));
			CHECK_EQ(TilesFor(World.NoRole, Dashboard) + (Has(Whole(Reading(World.NoRole, Dashboard)), "filters") ? "filters" : ""), std::string()); // nor of contacts
			CHECK_EQ(Reading(World.Seller, Dashboard).Body["filters"][0].dump(), Filters[0].dump());
			// Where it is all there was to choose, the dashboard reads as one on which there is nothing to choose.
			const int64_t Hidden = World.Shown(Choosing({Filters[0]}, {Following(Contacts, {{"fsince", "t_since"}})}));
			const int64_t Plain = World.Shown(Board({Contacts}));
			CHECK_EQ(Whole(Reading(Colleague, Hidden)), Whole(Reading(Colleague, Plain)));
			CHECK(!Has(Whole(Reading(World.Admin, Plain)), "filters") && !Has(Whole(Reading(World.Admin, Plain)), "follows"));
		});

		Run("studio dashboards: where the time a number is compared by is hidden from a reader, nothing tells them that it is compared", []
		{
			const FBoardWorld World({"sale", "studio", "tboard"});
			const Server::FHeaders Colleague = World.Colleague();
			const std::vector<FJsonDoc> Filters{Filter("fsince", "date"), Filter("fword", "text")};
			const FJsonDoc Plain = Tile("contacts", "number", {{"model", "res.partner"}});
			const auto Told = [&](const Server::FHeaders& Who, const FJsonDoc& Shown)
			{ return Whole(Reading(Who, World.Shown(Choosing(Filters, {Shown})))); };
			const auto Compared = [&](const FJsonDoc& Shown)
			{ return Changed(Shown, "against", "before"); };
			const std::vector<std::pair<std::string, std::string>> Since{{"fsince", "t_since"}};
			const FJsonDoc Better = Changed(Plain, "less", true);
			CHECK_EQ(Told(Colleague, Following(Compared(Better), Since)), Told(Colleague, Plain));
			CHECK_EQ(Told(Colleague, Following(Compared(Changed(Plain, "against", "")), Since)), Told(Colleague, Plain));
			// What is said of a goal stays, and so does the comparison where another time is left: the tile's own, or one they choose.
			CHECK_EQ(Told(Colleague, Following(Compared(Changed(Better, "goal", "5")), Since)), Told(Colleague, Changed(Better, "goal", "5")));
			CHECK_EQ(Told(Colleague, Following(Compared(Changed(Changed(Better, "date", "create_date"), "period", "month")), Since)), Told(Colleague, Compared(Changed(Changed(Better, "date", "create_date"), "period", "month"))));
			const FJsonDoc Known = Following(Compared(Better), {{"fword", "name"}, {"fsince", "create_date"}});
			for (const FJsonDoc& Kept : {Changed(Changed(Compared(Better), "date", "create_date"), "period", "month"), Known})
			{
				const std::string Answer = Told(Colleague, Kept);
				CHECK(Has(Answer, R"("against":"before")") && Has(Answer, R"("less":true)"));
			}
			CHECK(Has(Told(World.Seller, Following(Compared(Better), Since)), R"("against":"before")"));
			CHECK(!Has(Told(Colleague, Following(Compared(Better), {{"fword", "name"}, {"fsince", "t_since"}})), "against")); // a word is no time
		});

		Run("studio dashboards: nothing a reader adds to the question changes the answer", []
		{
			const FBoardWorld World;
			const int64_t Dashboard = World.Shown(Choosing({Filter("fwhen", "date")}, {Following(CountOrders(), {{"fwhen", "date_order"}}), Words("w", 3)}));
			for (const Server::FHeaders& Who : {World.Seller, World.NoRole})
			{
				CHECK_EQ(Whole(AskAs(Who, "POST", "/api/studio/dashboard", {{"dashboard", Dashboard}, {"fwhen", "last_month"}, {"filters", {{"fwhen", "x"}}}, {"roles", {"sale.group_sale_salesman"}}})), Whole(Reading(Who, Dashboard)));
			}
			CHECK(!Has(Whole(Reading(World.NoRole, Dashboard)), "fwhen"));
		});

		Run("studio dashboards: when the app of a tile is gone, what it follows can stay and can be taken off", []
		{
			const FBoardWorld World;
			const FJsonDoc Orders = Changed(Following(CountOrders(), {{"fwhen", "date_order"}, {"fword", "name"}}), "goal", "5");
			const std::vector<FJsonDoc> Filters{Filter("fwhen", "date"), Filter("fword", "text")};
			const int64_t Dashboard = World.Shown(Choosing(Filters, {Orders, Words("w", 3)}));
			Leave("sale");
			CHECK_EQ(TilesFor(World.Admin, Dashboard), std::string("w 1"));
			CHECK_EQ(PublishContent(World.Admin, Versions, Dashboard, Changed(Choosing(Filters, {Orders, Words("w", 3)}), "name", "Later")), std::string());
			CHECK_EQ(PublishContent(World.Admin, Versions, Dashboard, Choosing({Filters[0]}, {Following(Orders, {{"fwhen", "date_order"}})})), std::string());
			CHECK_EQ(KeepContent(World.Admin, Versions, Dashboard, Choosing({Filters[0]}, {Following(Orders, {{"fwhen", "validity_date"}})})).Error(), std::string("Tile 1: a field it is to follow by is not there."));
			CHECK_EQ(PublishContent(World.Admin, Versions, Dashboard, Board({Lacking(Orders, "follows")})), std::string());
		});

		Run("studio dashboards: when the app of a number is gone, what it is held against can still be changed, and what it counts cannot", []
		{
			const FBoardWorld World;
			const FJsonDoc Orders = Changed(Changed(CountOrders(), "date", "date_order"), "period", "month");
			const int64_t Dashboard = World.Shown(Board({Orders}));
			Leave("sale");
			for (const auto& [Member, Value] : std::vector<std::pair<const char*, FJsonDoc>>{{"goal", "5"}, {"less", true}, {"against", "before"}, {"from", 7}})
			{
				CHECK_EQ(Member + (" " + KeepContent(World.Admin, Versions, Dashboard, Board({Changed(Orders, Member, Value)})).Error()), Member + std::string(" "));
			}
			CHECK_EQ(KeepContent(World.Admin, Versions, Dashboard, Board({Changed(Orders, "period", "year")})).Error(), std::string("Tile 1: what it is to show is not there."));
		});
	}

	// Makes a copy as somebody; its number, or what was refused.
	std::string CopiedBy(const Server::FHeaders& Who, int64_t Dashboard, const std::string& Name)
	{
		const FRemote Got = FBoardWorld::Of(Who, "copy_dashboard", {Dashboard, Name});
		return Got.Status == 200 ? Got.Body["result"].dump() : Got.Error();
	}

	void CopyTests()
	{
		Run("studio dashboards: a copy is what its maker sees, under another name, and a draft of theirs", []
		{
			const FBoardWorld World;
			std::ignore = MakeNight();
			const FJsonDoc Orders = Following(CountOrders(), {{"fwhen", "date_order"}});
			const FJsonDoc Published = Changed(Board({Orders, Words("w", 3, {{"roles", NightRole()}})}, Managers(), SalesPlace), "filters", FJsonDoc::array({Filter("fwhen", "date")}));
			const int64_t Dashboard = World.Shown(Published);
			CHECK_EQ(KeepContent(World.Ada, Versions, Dashboard, Board({Words("theirs")})).Error(), std::string());
			const auto ContentOf = [&](const std::string& Copy)
			{ return SaidIn(CallOf(World.Admin, Versions, "work_on", {std::stoll(Copy)}))["draft"]["content"]; };
			const std::string First = CopiedBy(World.Admin, Dashboard, "Second one");
			CHECK_EQ(ContentOf(First).dump(), Changed(Published, "name", "Second one").dump());
			// Their own draft goes before what is published, and somebody else's is not told.
			const FJsonDoc Mine = Board({Words("mine")});
			CHECK_EQ(KeepContent(World.Admin, Versions, Dashboard, Mine).Error(), std::string());
			CHECK_EQ(ContentOf(CopiedBy(World.Admin, Dashboard, std::string(60, 'x'))).dump(), Changed(Mine, "name", std::string(60, 'x')).dump());
			CHECK_EQ(World.Of(World.Admin, "own_dashboards").Error(), std::string());
			CHECK(!Has(World.Of(World.Ada, "own_dashboards").Body.dump(), "Second one"));
			CHECK_EQ(TilesFor(World.Admin, std::stoll(First)), std::string("-"));
			CHECK_EQ(MenuFor(World.Admin, "Second one"), std::string("-"));
			CHECK_EQ(CountOf("studio.dashboard"), 3);
		});

		Run("studio dashboards: a copy needs a name, a room and a dashboard that is there", []
		{
			const FBoardWorld World;
			const int64_t Draft = World.Made(Board({Words("w")}));
			for (const char* Name : {"", " ", "\xE2\x80\x8B"})
			{
				CHECK_EQ(CopiedBy(World.Admin, Draft, Name), std::string("Give the copy a name."));
			}
			CHECK(!World.Of(World.Admin, "copy_dashboard", {Draft, std::string(61, 'x')}).Error().empty());
			CHECK_EQ(CopiedBy(World.Ada, Draft, "Mine now"), std::string("This dashboard is not there."));
			CHECK_EQ(CopiedBy(World.Ada, 99999999, "Mine now"), std::string("This dashboard is not there."));
			CHECK_EQ(CountOf("studio.dashboard"), 1);
			AsSystem([&](FEnv& Env)
			{
				for (int Nth = 0; Nth < 198; ++Nth)
				{
					Base::Create(Env["studio.dashboard"], Env.Vals({{"author_id", FValue::Ref(UserCalled("ada"))}}));
				}
				Env.Commit();
			});
			CHECK_EQ(World.Of(World.Admin, "copy_dashboard", {Draft, "The last"}).Error(), std::string());
			const std::string Full = "At most 200 dashboards can be made. Delete one first.";
			CHECK_EQ(CopiedBy(World.Admin, Draft, "One more"), Full);
			CHECK_EQ(World.Refused(Board({})), Full);
			CHECK_EQ(CountOf("studio.dashboard"), 200);
		});

		Run("studio dashboards: what is gone is copied as well, and work on the copy goes on", []
		{
			const FBoardWorld World;
			const st_id Role = MakeNight();
			const FJsonDoc Content = Board({CountOrders(), Words("w", 3)}, NightRole());
			const int64_t Dashboard = World.Shown(Content);
			FBoardWorld::TakeAway("res.groups", Role);
			Leave("sale");
			const int64_t Copy = std::stoll(CopiedBy(World.Admin, Dashboard, "Copy"));
			const FJsonDoc Kept = SaidIn(CallOf(World.Admin, Versions, "work_on", {Copy}))["draft"]["content"];
			CHECK_EQ(Kept.dump(), Changed(Content, "name", "Copy").dump()); // without its role it would be there for everybody
			CHECK_EQ(KeepContent(World.Admin, Versions, Copy, Changed(Kept, "name", "Copy of it")).Error(), std::string());
			CHECK_EQ(PublishContent(World.Admin, Versions, Copy, Changed(Kept, "name", "Copy of it")), std::string());
			CHECK_EQ(TilesFor(World.NoRole, Copy), std::string("-"));
		});
	}

	void SayingTests()
	{
		Run("studio dashboards: one says what is on it, and nothing else", []
		{
			const FBoardWorld World;
			const FJsonDoc Good = CountOrders();
			const FJsonDoc Listed = Tile("a", "records", {{"model", "sale.order"}, {"fields", {"name"}}});
			const FJsonDoc Drawn = Tile("a", "chart", {{"model", "sale.order"}, {"by", "state"}});
			const FJsonDoc Whole = Board({Good});
			const std::vector<FJsonDoc> Wrong{
				FJsonDoc::array(), Lacking(Whole, "name"), Lacking(Whole, "place"), Lacking(Whole, "roles"), Lacking(Whole, "items"), Changed(Whole, "colour", "red"), Changed(Whole, "name", 5), Changed(Whole, "name", "two\nlines"), Changed(Whole, "place", 1.5), Changed(Whole, "place", "sale.'x"), Changed(Whole, "roles", "x"),
				Changed(Whole, "roles", FJsonDoc::array({5})), Changed(Whole, "items", FJsonDoc::object()), Board({Good, Good}), Board({5}), Board({Lacking(Good, "type")}), Board({Changed(Good, "type", "map")}), Board({Lacking(Good, "id")}), Board({Changed(Good, "id", "a b")}), Board({Lacking(Good, "rows")}),
				Board({Changed(Good, "col", 8)}), Board({Changed(Good, "col", 0)}), Board({Changed(Good, "span", 0)}), Board({Changed(Good, "row", 61)}), Board({Changed(Good, "rows", 31)}), Board({Changed(Good, "row", "1")}), Board({Changed(Good, "text", "x")}), Board({Changed(Good, "title", std::string(101, 'x'))}),
				Board({Lacking(Good, "model")}), Board({Changed(Good, "model", "")}), Board({Changed(Good, "model", "sale order")}), Board({Changed(Good, "how", "median")}), Board({Changed(Good, "tone", "pink")}), Board({Changed(Good, "period", "month")}), Board({Changed(Changed(Good, "date", "date_order"), "period", "decade")}),
				Board({Changed(Good, "rules", FJsonDoc::array({"|"}))}), Board({Changed(Good, "rules", "x")}), Board({Changed(Good, "roles", FJsonDoc::array({"a b"}))}), Board({Changed(Good, "from", 1.5)}), Board({Changed(Words("a"), "from", 7)}), Board({Lacking(Drawn, "by")}), Board({Changed(Drawn, "drawn", "radar")}), Board({Changed(Drawn, "part", "decade")}), Board({Changed(Drawn, "order", "up")}),
				Board({Lacking(Listed, "fields")}), Board({Changed(Listed, "fields", FJsonDoc::array())}), Board({Changed(Listed, "fields", {"a", "b", "c", "d", "e", "f"})}), Board({Changed(Listed, "most", 2)}), Board({Changed(Listed, "most", 21)}), Board({Changed(Listed, "down", "yes")}), Board({Words("a", 1, {{"text", std::string(2001, 'x')}})})};
			for (const FJsonDoc& Content : Wrong)
			{
				CHECK_EQ(Content.dump() + " " + std::to_string(World.Of(World.Admin, "make_dashboard", {Content.dump()}).Status), Content.dump() + " 422");
			}
			CHECK_EQ(CountOf("studio.dashboard") + CountOf(Versions), 0);
		});

		Run("studio dashboards: what is said to its edges is taken", []
		{
			const FBoardWorld World;
			const FJsonDoc Orders = CountOrders();
			const std::vector<FJsonDoc> Right{
				Board({}), Board({}, {}, "", ""), Board({}, {}, "", std::string(60, 'x')), Board({Changed(Orders, "col", 7)}), Board({Changed(Changed(Orders, "col", 12), "span", 1)}), Board({Changed(Orders, "row", 60)}), Board({Changed(Orders, "rows", 30)}), Board({Changed(Orders, "title", std::string(100, 'x'))}),
				Board({Changed(Changed(Orders, "date", "date_order"), "period", "month")}), Board({Changed(Changed(Changed(Orders, "measure", "total_amount"), "how", "avg"), "tone", "danger")}), Board({Changed(Orders, "rules", One("state", "=", "sale"))}),
				Board({Tile("a", "chart", {{"model", "sale.order"}, {"by", "date_order"}, {"part", "month"}, {"then_by", "state"}, {"drawn", "line"}, {"order", "desc"}})}), Board({Tile("a", "records", {{"model", "sale.order"}, {"fields", {"name", "partner_id", "state", "date_order", "user_id"}}, {"sort", "date_order"}, {"down", true}, {"most", 3}})}),
				Board({Words("a", 1, {{"text", std::string(2000, 'x')}})}), Board(ManyWords(20))};
			for (const FJsonDoc& Content : Right)
			{
				CHECK_EQ(Content.dump() + " " + World.Refused(Content), Content.dump() + " ");
			}
			CHECK_EQ(World.Of(World.Admin, "make_dashboard", {Board(ManyWords(21)).dump()}).Status, 422);
			CHECK_EQ(World.Of(World.Admin, "make_dashboard", {Board({}, {}, "", std::string(61, 'x')).dump()}).Status, 422);
			CHECK_EQ(World.Of(World.Admin, "make_dashboard", {Board({Changed(Changed(Orders, "col", 12), "span", 2)}).dump()}).Status, 422);
		});

		Run("studio dashboards: it needs a name once it is published, and none before", []
		{
			const FBoardWorld World;
			const int64_t Board1 = World.Made(Board({}, {}, "", " "));
			CHECK_EQ(PublishContent(World.Admin, Versions, Board1, Board({}, {}, "", " ")), std::string("Give the dashboard a name first."));
			CHECK_EQ(TilesFor(World.Admin, Board1), std::string("-"));
		});

		Run("studio dashboards: what is not there for its maker cannot be put on it, whether it is hidden or was never there", []
		{
			const FBoardWorld World({"sale", "studio", "tboard"});
			const char* const Nothing = "Tile 1: what it is to show is not there.";
			const FJsonDoc Contacts = Tile("a", "number", {{"model", "res.partner"}});
			const FJsonDoc Listed = Tile("a", "records", {{"model", "res.partner"}, {"fields", {"name"}}});
			const FJsonDoc Drawn = Tile("a", "chart", {{"model", "sale.order"}, {"by", "state"}});
			const std::vector<FJsonDoc> Gone{Changed(Contacts, "model", "no.such"), Changed(Contacts, "measure", "no_such"), Changed(Contacts, "measure", "name"), Changed(Contacts, "measure", "__count"), Changed(Drawn, "measure", "__count"), Changed(Contacts, "date", "name"), Changed(Contacts, "date", "no_such"), Changed(Contacts, "rules", One("no_such", "=", 1)), Changed(Contacts, "rules", One("t_key", "=", "x")),
			                                 Changed(Listed, "fields", {"name", "no_such"}), Changed(Listed, "fields", {"t_key"}), Changed(Listed, "sort", "no_such"), Changed(Drawn, "by", "no_such"), Changed(Drawn, "then_by", "no_such")};
			for (const FJsonDoc& Shown : Gone)
			{
				CHECK_EQ(Shown.dump() + " " + World.Refused(Board({Shown})), Shown.dump() + " " + Nothing);
			}
			CHECK(Has(World.Refused(Board({Words("w"), Changed(Contacts, "model", "no.such")})), "Tile 2:"));
			for (const FJsonDoc& Place : std::vector<FJsonDoc>{"no.such", 99999999, "sale.menu_orders", "sale.action_orders"})
			{
				CHECK_EQ(Place.dump() + " " + World.Refused(Board({}, {}, Place)), Place.dump() + " The app this dashboard is to stand in is not there.");
			}
			CHECK(!World.Refused(Board({}, {"no.such"})).empty());
			CHECK(!World.Refused(Board({Words("w", 1, {{"roles", {"no.such"}}})})).empty());
			CHECK_EQ(CountOf("studio.dashboard"), 0);
		});
	}

	void ReaderTests()
	{
		Run("studio dashboards: everybody is told of the tiles they could ask for themselves, and of no other", []
		{
			const FBoardWorld World({"sale", "studio", "tboard"});
			const std::vector<FJsonDoc> Items{Changed(CountOrders("orders", 1), "from", 71), Tile("worth", "number", {{"model", "res.partner"}, {"measure", "t_worth"}}, 3), Tile("rich", "number", {{"model", "res.partner"}, {"rules", One("t_worth", ">", 41)}}, 5), Tile("contacts", "records", {{"model", "res.partner"}, {"fields", {"name", "t_worth"}}}, 7),
			                                  Tile("people", "chart", {{"model", "res.users"}, {"by", "login"}}, 9), Tile("sorted", "records", {{"model", "res.partner"}, {"fields", {"name"}}}, 11)};
			const int64_t Dashboard = World.Shown(Board(Items));
			for (const auto& [Name, Who] : World.People())
			{
				const std::string Told = Whole(Reading(Who, Dashboard));
				for (const FJsonDoc& Shown : Items)
				{
					const std::string Id = Shown["id"].get<std::string>();
					CHECK_EQ(Name + " " + Id + (Has(Told, "title of " + Id) ? " told" : " not told"), Name + " " + Id + (CanAsk(Who, Shown) ? " told" : " not told"));
				}
				CHECK_EQ(Name + (Has(Told, "t_worth") ? " told" : " not told"), Name + (CanAsk(Who, Items[1]) ? " told" : " not told"));
				CHECK(!Has(Told, "\"id\"") && !Has(Told, "\"roles\"") && !Has(Told, "\"from\""));
			}
			CHECK(Has(Whole(Reading(World.Seller, Dashboard)), "title of worth"));
			const std::string ForNia = Whole(Reading(World.NoRole, Dashboard));
			for (const char* Hidden : {"orders", "sale.order", "worth", "rich", "41", "title of contacts"})
			{
				CHECK_EQ(std::string(Hidden) + (Has(ForNia, Hidden) ? " told" : " not told"), std::string(Hidden) + " not told");
			}
			CHECK_EQ(Reading(World.Nobody, Dashboard).Status, 401);
		});

		Run("studio dashboards: a tile about a date that is hidden from a reader is not there for them, and that date is not named to them", []
		{
			const FBoardWorld World({"sale", "studio", "tboard"});
			const FJsonDoc Since{{"model", "res.partner"}, {"date", "t_since"}, {"period", "month"}};
			const std::vector<FJsonDoc> Items{Tile("number", "number", Since), Tile("drawn", "chart", Changed(Since, "by", "name"), 3), Tile("listed", "records", Changed(Since, "fields", {"name"}), 5), Tile("idle", "number", Lacking(Since, "period"), 7), Tile("contacts", "number", {{"model", "res.partner"}}, 9)};
			const int64_t Dashboard = World.Shown(Board(Items));
			CHECK_EQ(TilesFor(World.Seller, Dashboard), std::string("number 1, drawn 3, listed 5, idle 7, contacts 9"));
			const Server::FHeaders Colleague = World.Colleague(); // may read contacts, and not since when they are one
			CHECK_EQ(TilesFor(Colleague, Dashboard), std::string("contacts 1"));
			CHECK(!Has(Whole(Reading(Colleague, Dashboard)), "t_since"));
		});

		Run("studio dashboards: a mistake of an app's is answered as one, and never as a tile that is not for the reader", []
		{
			const FBoardWorld World({"sale", "studio", "tboard_fault"});
			const int64_t Dashboard = World.Shown(Board({Words("w"), Tile("counted", "number", {{"model", "res.partner"}, {"rules", One("t_counted", "=", 1)}}, 3)}));
			CHECK_EQ(TilesFor(World.Admin, Dashboard), std::string("w 1, counted 3"));
			const FRemote Got = Reading(World.Seller, Dashboard);
			CHECK_EQ(Got.Status, 500);
			CHECK(!Has(Got.Body.dump(), "abacus"));
		});

		Run("studio dashboards: where a tile is left out the others close up, and else each stands where it was put", []
		{
			const FBoardWorld World;
			const FJsonDoc Hello = Words("hello", 5);
			const FJsonDoc ForManagers = Words("managers", 9, {{"roles", Managers()}});
			const int64_t Dashboard = World.Shown(Board({CountOrders(), Hello}));
			CHECK_EQ(TilesFor(World.Seller, Dashboard), std::string("orders 1, hello 5"));
			CHECK_EQ(TilesFor(World.NoRole, Dashboard), std::string("hello 1"));
			CHECK_EQ(PublishContent(World.Admin, Versions, Dashboard, Board({Hello, ForManagers})), std::string());
			CHECK_EQ(TilesFor(World.Seller, Dashboard), std::string("hello 1"));
			// One on which nothing is left reads as one on which nothing stands.
			const int64_t Hidden = World.Shown(Board({CountOrders()}));
			const int64_t Empty = World.Shown(Board({}));
			CHECK_EQ(Whole(Reading(World.NoRole, Hidden)), Whole(Reading(World.NoRole, Empty)));
		});

		Run("studio dashboards: a tile and a dashboard for a role are there for those who have one of the roles, whoever else may ask", []
		{
			const FBoardWorld World;
			const st_id Role = MakeNight();
			const int64_t Kept = World.Shown(Board({Words("w")}, NightRole()));
			const int64_t Partly = World.Shown(Board({Words("w", 1, {{"roles", NightRole()}}), Words("all", 3)}));
			CHECK_EQ(TilesFor(World.NoRole, Kept) + " " + TilesFor(World.NoRole, Partly), std::string("- all 1"));
			CHECK_EQ(TilesFor(World.Admin, Kept), std::string("-")); // who made it as well: they see it in Studio
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({UserCalled("nia")}), Env.Vals({{"group_ids", FValue::Ids(&Role, 1, ST_IDS_ADD)}}));
				Env.Commit();
			});
			CHECK_EQ(TilesFor(World.NoRole, Kept) + " " + TilesFor(World.NoRole, Partly), std::string("w 1 w 1, all 3"));
		});

		Run("studio dashboards: one that is not there, not published, taken down or for others is told in the same words", []
		{
			const FBoardWorld World;
			const int64_t Draft = World.Made(Board({Words("w")}));
			const int64_t Down = World.Shown(Board({Words("w")}));
			const int64_t Others = World.Shown(Board({Words("w")}, Managers()));
			CHECK_EQ(World.Of(World.Admin, "take_dashboard_down", {Down}).Error(), std::string());
			const std::string Expected = Whole(Reading(World.NoRole, 99999999));
			CHECK(Expected.starts_with("404 ") && Has(Expected, NotThere));
			for (const FJsonDoc& Asked : std::vector<FJsonDoc>{Draft, Down, Others, 0, -1, "1", 1.5, nullptr, FJsonDoc::array({Down}), FJsonDoc::object()})
			{
				CHECK_EQ(Asked.dump() + " " + Whole(Reading(World.NoRole, Asked)), Asked.dump() + " " + Expected);
			}
			for (const char* Body : {"", "{", "[]", "5", R"({"dashboard": 1, "dashboard": 2, "more": 3})"})
			{
				const Server::FReply Got = Server::Handle("POST", "/api/studio/dashboard", Body, World.NoRole);
				CHECK_EQ(std::string(Body) + " " + std::to_string(Got.Status), std::string(Body) + " 404");
			}
			CHECK_EQ(Whole(Reading(World.Admin, Draft)), Expected); // its maker as well: the page of the menu knows no drafts
		});

		Run("studio dashboards: of every model there is, a tile is there for those alone who may count its records", []
		{
			const FBoardWorld World;
			FStrings Models;
			AsSystem([&](FEnv& Env)
			{
				for (const FRecordset&& Model : Base::Search(Env["ir.model"], FDomain()))
				{
					Models.emplace_back(Model.Get("model").AsStr());
				}
			});
			CHECK(Models.size() > 20);
			std::vector<FJsonDoc> Items;
			const auto Compare = [&]
			{
				const int64_t Dashboard = World.Shown(Board(Items));
				for (const auto& [Name, Who] : World.People())
				{
					const std::string Told = Whole(Reading(Who, Dashboard));
					for (const FJsonDoc& Shown : Items)
					{
						const std::string Model = Shown["model"].get<std::string>();
						CHECK_EQ(Name + " " + Model + (Has(Told, Shown["model"].dump()) ? " told" : " not told"), Name + " " + Model + (CanAsk(Who, Shown) ? " told" : " not told"));
					}
				}
				Items.clear();
			};
			for (const std::string& Model : Models)
			{
				const FJsonDoc Shown = Tile("t" + std::to_string(Items.size()), "number", {{"model", Model}}, 1 + (2 * static_cast<int>(Items.size())));
				const bool bMay = CanAsk(World.Admin, Shown);
				CHECK_EQ(Model + (World.Refused(Board({Shown})).empty() ? " taken" : " refused"), Model + (bMay ? " taken" : " refused"));
				if (bMay)
				{
					Items.push_back(Shown);
				}
				if (Items.size() == 20)
				{
					Compare();
				}
			}
			Compare();
		});
	}

	// A table of contacts by their names, or of orders by their state, with whatever else is said of it.
	FJsonDoc Table(const std::string& Id, const FJsonDoc& More = FJsonDoc::object(), int Row = 1)
	{
		FJsonDoc Out = Tile(Id, "table", {{"model", "res.partner"}, {"by", "name"}, {"values", {"__count"}}}, Row);
		Out.update(More);
		return Out;
	}

	void TableTests()
	{
		Run("studio dashboards: a table says what stands along its sides and what is counted, once each", []
		{
			const FBoardWorld World;
			const FJsonDoc Orders = Table("a", {{"model", "sale.order"}, {"by", "state"}});
			const auto With = [&](const FJsonDoc& More)
			{
				FJsonDoc Out = Orders;
				Out.update(More);
				return Out;
			};
			const FJsonDoc Dates{{"by", "date_order"}, {"part", "month"}, {"across", "date_order"}, {"across_part", "year"}};
			for (const FJsonDoc& Shown : std::vector<FJsonDoc>{Orders, With(Dates), With({{"across", ""}, {"order", "name"}, {"how", "avg"}}), With({{"across", "partner_id"}, {"values", {"__count", "total_amount", "amount"}}, {"order", "asc"}, {"how", "max"}, {"date", "date_order"}, {"period", "year"}})})
			{
				CHECK_EQ(Shown.dump() + " " + World.Refused(Board({Shown})), Shown.dump() + " ");
			}
			const std::vector<FJsonDoc> Wrong{Lacking(Orders, "by"), Changed(Orders, "by", ""), Lacking(Orders, "values"), Changed(Orders, "values", FJsonDoc::array()), Changed(Orders, "values", "__count"), Changed(Orders, "values", {"a", "b", "c", "d"}), Changed(Orders, "values", {"__count", "total_amount", "__count"}), Changed(Orders, "across", "state"), With({{"across", "state"}, {"part", "month"}}), Changed(With(Dates), "across_part", "month"), Lacking(With(Dates), "part"), Lacking(With(Dates), "across_part"), Changed(With(Dates), "across_part", "decade"), Changed(Orders, "order", "desc"), Changed(Orders, "how", "median"), Changed(Orders, "measure", "total_amount"), Changed(Orders, "then_by", "partner_id"), Changed(CountOrders(), "values", {"__count"})};
			for (const FJsonDoc& Shown : Wrong)
			{
				CHECK_EQ(Shown.dump() + (World.Refused(Board({Shown})).empty() ? " taken" : " refused"), Shown.dump() + " refused");
			}
			CHECK_EQ(World.Refused(Board({Changed(Orders, "values", {"__count", "__count"})})), std::string("Tile 1: \"values\" cannot be \"__count\"."));
			CHECK_EQ(World.Refused(Board({Changed(Orders, "across", "state")})), std::string("Tile 1: \"across\" cannot be \"state\"."));
			// Along both sides the same word needs two parts of a date, and what is no date has none.
			for (const FJsonDoc& More : std::vector<FJsonDoc>{{{"by", "state"}, {"part", "month"}, {"across", "state"}, {"across_part", "year"}}, {{"values", {"name"}}}, {{"values", {"__count", "date_order"}}, {"how", "max"}}, {{"values", {"no_such"}}}, {{"across", "no_such"}}, {{"across", "partner_id.name"}}, {{"by", "partner_id.name"}}})
			{
				CHECK_EQ(More.dump() + " " + World.Refused(Board({With(More)})), More.dump() + " Tile 1: what it is to show is not there.");
			}
		});

		Run("studio dashboards: a table is there for those alone who may ask for each of its sides and each of its numbers, and names nobody else the others", []
		{
			const FBoardWorld World({"sale", "studio", "tboard"});
			const std::vector<FJsonDoc> Items{Table("plain", {{"across", "t_calls"}, {"values", {"__count", "t_calls", "t_visits"}}}, 1), Table("by", {{"by", "t_worth"}}, 3), Table("since", {{"by", "t_since"}, {"part", "month"}}, 5), Table("across", {{"across", "t_worth"}}, 7), Table("later", {{"across", "t_since"}, {"across_part", "year"}}, 9), Table("only", {{"values", {"t_worth"}}}, 11),
			                                  Table("first", {{"values", {"t_worth", "__count", "t_calls"}}}, 13), Table("second", {{"values", {"__count", "t_worth", "t_calls"}}}, 15), Table("third", {{"values", {"__count", "t_calls", "t_worth"}}}, 17), Table("rules", {{"rules", One("t_worth", ">", 41)}}, 19), Table("away", {{"rules", One("parent_id.t_worth", ">", 41)}}, 21), Table("during", {{"date", "t_since"}, {"period", "month"}}, 23)};
			const int64_t Dashboard = World.Shown(Board(Items));
			std::vector<std::pair<std::string, Server::FHeaders>> People = World.People();
			People.emplace_back("colleague", World.Colleague()); // is told of contacts, and not of what is for sellers
			for (const auto& [Name, Who] : People)
			{
				const std::string Told = Whole(Reading(Who, Dashboard));
				for (const FJsonDoc& Shown : Items)
				{
					const std::string Id = Shown["id"].get<std::string>();
					CHECK_EQ(Name + " " + Id + (Has(Told, "title of " + Id + "\"") ? " told" : " not told"), Name + " " + Id + (CanAsk(Who, Shown) ? " told" : " not told"));
				}
			}
			CHECK_EQ(TilesFor(World.Seller, Dashboard), std::string("plain 1, by 3, since 5, across 7, later 9, only 11, first 13, second 15, third 17, rules 19, away 21, during 23"));
			CHECK_EQ(TilesFor(People.back().second, Dashboard), std::string("plain 1"));
			const std::string Told = Whole(Reading(People.back().second, Dashboard));
			CHECK(!Has(Told, "t_worth") && !Has(Told, "t_since") && !Has(Told, "41"));
		});

		Run("studio dashboards: a table follows what is there for its reader, and is not told of the rest", []
		{
			const FBoardWorld World({"sale", "studio", "tboard"});
			const std::vector<FJsonDoc> Filters{Filter("fsince", "date"), Filter("fword", "text"), Filter("fabove", "date")};
			const int64_t Dashboard = World.Shown(Choosing(Filters, {Following(Table("a"), {{"fsince", "t_since"}, {"fword", "name"}, {"fabove", "parent_id.t_since"}})}));
			const auto Followed = [&](const Server::FHeaders& Who)
			{ return Reading(Who, Dashboard).Body["items"][0]["follows"].size(); };
			CHECK_EQ(Followed(World.Seller), 3u);
			const Server::FHeaders Colleague = World.Colleague();
			CHECK_EQ(Followed(Colleague), 1u);
			CHECK(!Has(Whole(Reading(Colleague, Dashboard)), "t_since"));
		});
	}

	// A number worked out of the one called `First`, and of what else is said: "second" or "number".
	FJsonDoc Sum(const std::string& Id, const std::string& First, const FJsonDoc& More, int Row = 1)
	{
		FJsonDoc Out = Tile(Id, "sum", {{"first", First}, {"how", "plus"}}, Row);
		Out.update(More);
		return Out;
	}
	// The ids somebody is told on a dashboard, in the order of its tiles; "-" for a tile without one.
	std::string IdsFor(const Server::FHeaders& Who, int64_t Dashboard)
	{
		const FJsonDoc Told = Reading(Who, Dashboard).Body;
		std::string Out;
		for (const FJsonDoc& Shown : Told["items"])
		{
			Out += (Out.empty() ? "" : " ") + (Shown.contains("id") ? Shown["id"].get<std::string>() : "-");
		}
		return Out;
	}

	void SumTests()
	{
		Run("studio dashboards: a number is worked out of one on the same dashboard and another, or one that is typed", []
		{
			const FBoardWorld World;
			const auto Refused = [&](const FJsonDoc& One)
			{ return World.Refused(Board({One, CountOrders("n", 3), CountOrders("m", 5), Words("w", 7), Tile("c", "chart", {{"model", "sale.order"}, {"by", "state"}}, 9)})); };
			for (const FJsonDoc& More : std::vector<FJsonDoc>{{{"second", "m"}}, {{"second", "n"}, {"how", "minus"}}, {{"number", "0"}}, {{"number", "0"}, {"how", "times"}}, {{"number", "123456789012.25"}, {"how", "divided"}}, {{"number", "0.01"}, {"how", "percent"}, {"goal", "50"}, {"less", true}, {"tone", "info"}}, {{"second", "m"}, {"number", ""}}})
			{
				CHECK_EQ(More.dump() + " " + Refused(Sum("s", "n", More)), More.dump() + " ");
			}
			const FJsonDoc Whole = Sum("s", "n", {{"second", "m"}});
			for (const FJsonDoc& Wrong : std::vector<FJsonDoc>{Lacking(Whole, "how"), Lacking(Whole, "first"), Changed(Whole, "first", ""), Changed(Whole, "how", ""), Changed(Whole, "how", "average"), Changed(Whole, "model", "sale.order"), Changed(Whole, "against", "before"), Changed(Whole, "goal", "0"), Changed(Whole, "second", 5)})
			{
				CHECK_EQ(Wrong.dump() + (Refused(Wrong).empty() ? " taken" : " refused"), Wrong.dump() + " refused");
			}
			CHECK_EQ(Refused(Lacking(Whole, "second")), std::string("Tile 1: \"second\" cannot be \"\"."));
			CHECK_EQ(Refused(Changed(Whole, "number", "5")), std::string("Tile 1: \"second\" cannot be \"m\"."));
			for (const FJsonDoc& Other : std::vector<FJsonDoc>{{{"second", "gone"}}, {{"second", "w"}}, {{"second", "c"}}, {{"first", "gone"}, {"number", "5"}}, {{"first", "w"}, {"number", "5"}}})
			{
				CHECK_EQ(Other.dump() + " " + Refused(Sum("s", "n", Other)), Other.dump() + " Tile 1: a number it is worked out from is not on this dashboard.");
			}
			for (const FJsonDoc& Typed : std::vector<FJsonDoc>{{{"number", "x"}}, {{"number", "-1"}}, {{"number", "1234567890123"}}, {{"number", "1.234"}}, {{"number", "1e3"}}, {{"number", "0"}, {"how", "divided"}}, {{"number", "0.00"}, {"how", "percent"}}})
			{
				CHECK_EQ(Typed.dump() + " " + Refused(Sum("s", "n", Typed)), Typed.dump() + " Tile 1: type a number with at most 12 digits and 2 decimals.");
			}
		});

		Run("studio dashboards: no number is worked out of itself, however long the way round is, and a long way without a circle is taken", []
		{
			const FBoardWorld World;
			const auto Says = [](int Nth)
			{ return "Tile " + std::to_string(Nth) + " is worked out from itself. Choose another number."; };
			CHECK_EQ(World.Refused(Board({CountOrders("n"), Sum("a", "a", {{"number", "1"}}, 3)})), Says(2));
			CHECK_EQ(World.Refused(Board({CountOrders("n"), Sum("a", "n", {{"second", "b"}}, 3), Sum("b", "a", {{"number", "1"}}, 5)})), Says(2));
			// One that only leads into a circle is not the one that is named.
			CHECK_EQ(World.Refused(Board({Sum("into", "a", {{"number", "1"}}, 1), Sum("a", "b", {{"number", "1"}}, 3), Sum("b", "a", {{"number", "1"}}, 5)})), Says(2));
			// Each is twice the one before it: gone through part by part that would be half a million ways.
			std::vector<FJsonDoc> Chain{CountOrders("s0")};
			for (int Nth = 1; Nth < 20; ++Nth)
			{
				const std::string Before = "s" + std::to_string(Nth - 1);
				Chain.push_back(Sum("s" + std::to_string(Nth), Before, {{"second", Before}}, 1 + (2 * Nth)));
			}
			CHECK_EQ(World.Refused(Board(Chain)), std::string());
			CHECK_EQ(TilesFor(World.NoRole, World.Shown(Board(Chain))), std::string()); // it all rests on orders, which are not for them
			Chain[1]["second"] = "s19";
			CHECK_EQ(World.Refused(Board(Chain)), Says(2));
		});

		Run("studio dashboards: a number is there for those alone who get all it is worked out of, and nothing tells the others that something is hidden", []
		{
			const FBoardWorld World({"sale", "studio", "tboard"});
			const FJsonDoc Contacts = Tile("contacts", "number", {{"model", "res.partner"}}, 1);
			const FJsonDoc Open = Sum("open", "contacts", {{"number", "2"}, {"how", "times"}}, 3);
			const std::vector<FJsonDoc> Items{Contacts, Open, Sum("through", "both", {{"number", "1"}}, 5), Sum("both", "contacts", {{"second", "worth"}}, 7), Tile("worth", "number", {{"model", "res.partner"}, {"measure", "t_worth"}}, 9), Tile("led", "number", {{"model", "res.partner"}, {"roles", Managers()}}, 11), Sum("lead", "led", {{"second", "contacts"}}, 13), Sum("kept", "contacts", {{"number", "1"}, {"roles", Managers()}}, 15), Sum("onkept", "kept", {{"second", "open"}}, 17)};
			const int64_t Dashboard = World.Shown(Board(Items));
			const Server::FHeaders Colleague = World.Colleague(); // is told of contacts, and not of what they are worth
			CHECK_EQ(TilesFor(Colleague, Dashboard), std::string("contacts 1, open 3"));
			CHECK_EQ(Whole(Reading(Colleague, Dashboard)), Whole(Reading(Colleague, World.Shown(Board({Contacts, Open})))));
			CHECK_EQ(TilesFor(World.Seller, Dashboard), std::string("contacts 1, open 3, through 5, both 7, worth 9"));
			// The ids are those that a number of theirs is worked out of, and no others.
			CHECK_EQ(IdsFor(Colleague, Dashboard), std::string("contacts -"));
			CHECK_EQ(IdsFor(World.Seller, Dashboard), std::string("contacts - - both worth"));
			CHECK_EQ(IdsFor(World.Seller, World.Shown(Board({Contacts, Words("w", 3)}))), std::string("- -"));
			CHECK_EQ(TilesFor(World.NoRole, Dashboard), std::string());
		});

		Run("studio dashboards: the maker is told of a number that is lost with what it was worked out of", []
		{
			const FBoardWorld World;
			const FJsonDoc Content = Board({Sum("twice", "share", {{"number", "2"}, {"how", "times"}}, 1), CountOrders("orders", 3), Tile("people", "number", {{"model", "res.users"}}, 5), Sum("share", "orders", {{"second", "people"}, {"how", "divided"}}, 7), Sum("others", "people", {{"number", "1"}, {"how", "minus"}}, 9)});
			const int64_t Dashboard = World.Shown(Content);
			CHECK_EQ(TilesFor(World.Admin, Dashboard), std::string("twice 1, orders 3, people 5, share 7, others 9"));
			Leave("sale");
			CHECK_EQ(TilesFor(World.Admin, Dashboard), std::string("people 1, others 3"));
			CHECK_EQ(SaidIn(CallOf(World.Admin, Versions, "lost_in_dashboard", {Dashboard, Content.dump()})).dump(), std::string(R"(["twice","orders","share"])"));
			CHECK_EQ(PublishContent(World.Admin, Versions, Dashboard, Changed(Content, "name", "Later")), std::string());
			CHECK(Install({"sale"}));
		});
	}

	void EditorTests()
	{
		Run("studio dashboards: only who looks after the settings arranges one, and nobody else is told that one is there", []
		{
			const FBoardWorld World;
			const int64_t Dashboard = World.Shown(Board({Words("w")}));
			const std::vector<std::pair<std::string, std::vector<FJsonDoc>>> Calls{{"own_dashboards", {}}, {"places_for_dashboards", {}}, {"make_dashboard", {Board({}).dump()}}, {"take_dashboard_down", {Dashboard}}, {"put_dashboard_back", {Dashboard}}, {"take_dashboard_away", {Dashboard, "Figures"}}, {"copy_dashboard", {Dashboard, "Copy"}}};
			const std::vector<std::pair<std::string, std::vector<FJsonDoc>>> OfVersions{{"work_on", {Dashboard}}, {"keep_draft", {Dashboard, Board({}).dump(), 1, ""}}, {"publish", {Dashboard, "", 1}}, {"drop_draft", {Dashboard, ""}}, {"content_of", {Dashboard, 1}}, {"lost_in_dashboard", {Dashboard, Board({}).dump()}}};
			for (const Server::FHeaders& Who : {World.Seller, World.NoRole, World.UserManager})
			{
				for (const auto& [Method, Arguments] : Calls)
				{
					CHECK_EQ(Method + " " + std::to_string(World.Of(Who, Method, Arguments).Status), Method + " 404");
				}
				for (const auto& [Method, Arguments] : OfVersions)
				{
					CHECK_EQ(Method + " " + std::to_string(CallOf(Who, Versions, Method, Arguments).Status), Method + " 404");
				}
			}
			CHECK_EQ(TilesFor(World.NoRole, Dashboard), std::string("w 1"));
		});

		Run("studio dashboards: nobody writes one past Studio", []
		{
			const FBoardWorld World;
			const int64_t Dashboard = World.Shown(Board({Words("w")}));
			for (const auto& [Model, New] : std::vector<std::pair<std::string, FJsonDoc>>{{"studio.dashboard", {{"name", "x"}, {"state", "shown"}}}, {Versions, {{"dashboard_id", Dashboard}, {"state", "published"}, {"number", 9}, {"content", Board({})}}}})
			{
				const FJsonDoc Ids = On(World.Admin, Model, "search").Body.at("ids");
				CHECK_EQ(Ids.size(), 1u);
				for (const auto& [Action, Body] : std::vector<std::pair<std::string, FJsonDoc>>{{"create", {{"values", New}}}, {"write", {{"ids", Ids}, {"values", {{"state", "draft"}}}}}, {"unlink", {{"ids", Ids}}}, {"copy", {{"ids", Ids}}}})
				{
					for (const Server::FHeaders& Who : {World.Admin, World.Seller})
					{
						const int Status = On(Who, Model, Action, Body).Status;
						CHECK_EQ(Model + " " + Action + (Status == 403 || Status == 404 ? " refused" : " answered " + std::to_string(Status)), Model + " " + Action + " refused");
					}
				}
			}
			CHECK_EQ(TilesFor(World.NoRole, Dashboard), std::string("w 1"));
		});

		Run("studio dashboards: one that nobody published is there for its maker alone, and another administrator is told of none", []
		{
			const FBoardWorld World;
			const int64_t Mine = World.Made(Board({}, {}, "", "Secret plan"));
			const FJsonDoc Listed = SaidIn(FBoardWorld::Of(World.Admin, "own_dashboards"));
			CHECK_EQ(Listed.dump(), FJsonDoc::array({{{"id", Mine}, {"name", "Secret plan"}, {"state", "draft"}, {"tag", "studio.dashboard." + std::to_string(Mine)}, {"menu", 0}}}).dump());
			CHECK_EQ(World.Of(World.Ada, "own_dashboards").Body["result"].get<std::string>(), std::string("[]"));
			for (const char* Method : {"take_dashboard_down", "put_dashboard_back"})
			{
				CHECK_EQ(SaidOf(World.Of(World.Ada, Method, {Mine}), Mine), SaidOf(World.Of(World.Ada, Method, {99999999}), 99999999));
			}
			CHECK_EQ(SaidOf(CallOf(World.Ada, Versions, "work_on", {Mine}), Mine), SaidOf(CallOf(World.Ada, Versions, "work_on", {99999999}), 99999999));
			CHECK_EQ(World.Of(World.Ada, "take_dashboard_away", {Mine, "Secret plan"}).Status, 404);
			// Once it is published both work on it, and a draft is still its writer's.
			CHECK_EQ(PublishContent(World.Admin, Versions, Mine, Board({}, {}, "", "Open plan")), std::string());
			CHECK_EQ(KeepContent(World.Admin, Versions, Mine, Board({}, {}, "", "Next plan")).Error(), std::string());
			CHECK(!Has(World.Of(World.Ada, "own_dashboards").Body.dump() + CallOf(World.Ada, Versions, "work_on", {Mine}).Body.dump(), "Next plan"));
			CHECK(Has(World.Of(World.Ada, "own_dashboards").Body.dump(), "Open plan"));
		});

		Run("studio dashboards: the editor is told of the apps one is sent, and never of a dashboard as one", []
		{
			const FBoardWorld World;
			std::ignore = World.Shown(Board({}));
			const FJsonDoc Places = SaidIn(FBoardWorld::Of(World.Admin, "places_for_dashboards"));
			CHECK(std::ranges::any_of(Places, [](const FJsonDoc& App)
			{ return App["place"] == SalesPlace && App["name"] == "Sales"; }));
			CHECK(!Has(Places.dump(), "Figures"));
		});

		Run("studio dashboards: one is deleted with its history by its name alone", []
		{
			const FBoardWorld World;
			const int64_t Dashboard = World.Shown(Board({}));
			CHECK_EQ(World.Of(World.Admin, "take_dashboard_away", {Dashboard, "figures"}).Error(), std::string("The dashboard is called something else. Nothing was deleted."));
			CHECK_EQ(CountOf("studio.dashboard"), 1);
			CHECK_EQ(World.Of(World.Admin, "take_dashboard_away", {Dashboard, "Figures"}).Error(), std::string());
			CHECK_EQ(CountOf("studio.dashboard") + CountOf(Versions), 0);
			CHECK_EQ(Ways(), std::string("0 0 0"));
		});
	}

	// A role that counts in one of two companies opens the page and its tiles where it opens the menu: wherever one works in that
	// company, be it the current one or not.
	void CheckRoleOfWest(const char* Login, const char* Password)
	{
		const FBoardWorld World;
		const st_id Role = MakeNight();
		const int64_t Kept = World.Shown(Board({Words("w")}, NightRole()));
		const int64_t Partly = World.Shown(Board({Words("w", 1, {{"roles", NightRole()}}), Words("all", 3)}, {}, "", "Partly"));
		const st_id West = MakeWest(Login, Role);
		const Server::FHeaders Who = LogIn(Login, Password);
		const auto Found = [&]
		{ return MenuFor(Who, "Figures") + "/" + TilesFor(Who, Kept) + "/" + TilesFor(Who, Partly) + (IsToldOfScreen(Who, Kept) ? "/told" : "/not told"); };
		WorkIn(Who, {World.Company, West});
		CHECK_EQ(Found(), std::string("/w 1/w 1, all 3/told"));
		WorkIn(Who, {West, World.Company});
		CHECK_EQ(Found(), std::string("/w 1/w 1, all 3/told"));
		WorkIn(Who, {World.Company});
		CHECK_EQ(Found(), std::string("-/-/all 1/not told"));
	}

	void MenuTests()
	{
		Run("studio dashboards: it is in the menu of those it is for, once, and so is its page", []
		{
			const FBoardWorld World;
			const int64_t Dashboard = World.Made(Board({}));
			CHECK_EQ(Ways(), std::string("0 0 0")); // a draft is in no menu
			const FJsonDoc ForSellers = Board({Words("w")}, {"sale.group_sale_salesman"}, SalesPlace);
			CHECK_EQ(PublishContent(World.Admin, Versions, Dashboard, ForSellers), std::string());
			CHECK_EQ(Ways(), std::string("1 1 1"));
			CHECK_EQ(MenuFor(World.Seller), Shown({OrdersShown, ProductsShown, "Figures"}));
			CHECK(IsToldOfScreen(World.Seller, Dashboard));
			CHECK(std::ranges::any_of(AskAs(World.Seller, "GET", "/api/screens").Body, [&](const FJsonDoc& Screen)
			{ return Screen["tag"] == "studio.dashboard." + std::to_string(Dashboard) && Screen["module"] == "/studio/dashboard.js"; })); // the program the editor's build puts there (dashboards-drawn.test.mjs)
			CHECK_EQ(MenuFor(World.NoRole) + " " + MenuFor(World.NoRole, "Figures"), std::string("- -"));
			CHECK(!IsToldOfScreen(World.NoRole, Dashboard));
			CHECK_EQ(PublishContent(World.Admin, Versions, Dashboard, Changed(ForSellers, "name", "Numbers")), std::string());
			CHECK_EQ(MenuFor(World.Seller), Shown({OrdersShown, ProductsShown, "Numbers"}));
			CHECK_EQ(Ways(), std::string("1 1 1"));
			// By itself, for everybody.
			CHECK_EQ(PublishContent(World.Admin, Versions, Dashboard, Board({})), std::string());
			CHECK_EQ(MenuFor(World.Seller) + " / " + MenuFor(World.NoRole, "Figures"), Shown({OrdersShown, ProductsShown}) + " / ");
			CHECK(IsToldOfScreen(World.NoRole, Dashboard));
			CHECK_EQ(Ways(), std::string("1 1 1"));
		});

		Run("studio dashboards: one that stands in an app kept to a role is not there for those who are not sent the app", []
		{
			const FBoardWorld World;
			const int64_t Dashboard = World.Shown(Board({Words("w")}, {}, SalesPlace));
			CHECK_EQ(TilesFor(World.Seller, Dashboard) + " " + TilesFor(World.NoRole, Dashboard), std::string("w 1 -"));
			CHECK_EQ(Whole(Reading(World.NoRole, Dashboard)), Whole(Reading(World.NoRole, 99999999)));
			CHECK(IsToldOfScreen(World.Seller, Dashboard) && !IsToldOfScreen(World.NoRole, Dashboard));
			// With a role of its own as well both are needed. The name is told to none who has the one role alone.
			const st_id Role = MakeNight();
			AsSystem([&](FEnv& Env)
			{
				GiveRole(Env, "nia", Role);
				Env.Commit();
			});
			CHECK_EQ(PublishContent(World.Admin, Versions, Dashboard, Board({Words("w")}, NightRole(), SalesPlace)), std::string());
			CHECK_EQ(TilesFor(World.Seller, Dashboard) + " " + TilesFor(World.NoRole, Dashboard), std::string("- -"));
			CHECK(!Has(AskAs(World.NoRole, "GET", "/api/screens").Body.dump(), "Figures"));
			AsSystem([&](FEnv& Env)
			{
				GiveRole(Env, "sal", Role);
				Env.Commit();
			});
			CHECK_EQ(TilesFor(World.Seller, Dashboard), std::string("w 1"));
		});

		Run("studio dashboards: one is there for nobody whose menu was switched off, and keeps its roles whatever was done to its menu", []
		{
			const FBoardWorld World;
			const int64_t Everyones = World.Shown(Board({Words("w")}));
			CHECK_EQ(TilesFor(World.NoRole, Everyones), std::string("w 1"));
			WriteTo("ir.ui.menu", MenuOf(Everyones), "active", false);
			CHECK_EQ(TilesFor(World.NoRole, Everyones), std::string("-"));
			std::ignore = MakeNight();
			const int64_t Kept = World.Shown(Board({Words("w")}, NightRole()));
			WriteTo("ir.ui.menu", MenuOf(Kept), "group_ids", FValue::Ids({}));
			CHECK_EQ(TilesFor(World.NoRole, Kept), std::string("-"));
		});

		Run("studio dashboards: when an app made here is kept to a role, so is the page of a dashboard in it", []
		{
			const FBoardWorld World;
			std::ignore = MakeNight();
			const FRentals Rentals = MakeRentals(World);
			const int64_t Dashboard = World.Shown(Board({Words("w")}, {}, Rentals.Root));
			CHECK_EQ(FoundBy("nia", World.NoRole, Dashboard), std::string("nia: told, shown"));
			KeepRentalsTo(World, Rentals.App, NightRole());
			CHECK_EQ(FoundBy("nia", World.NoRole, Dashboard), std::string("nia: not told, not shown"));
		});

		Run("studio dashboards: when the last role of the app one stands in goes, nobody is told of it any more, until the app is there again", []
		{
			const FBoardWorld World;
			const st_id Role = MakeNight();
			const FRentals Rentals = MakeRentals(World);
			const int64_t Dashboard = World.Shown(Board({Words("w")}, {}, Rentals.Root));
			KeepRentalsTo(World, Rentals.App, NightRole());
			FBoardWorld::TakeAway("res.groups", Role); // the app is switched off: without a role it would be there for everybody
			const auto CheckHidden = [&]
			{
				for (const auto& [Name, Who] : World.People())
				{
					CHECK_EQ(FoundBy(Name, Who, Dashboard), Name + ": not told, not shown");
					CHECK(!Has(AskAs(Who, "GET", "/api/screens").Body.dump(), "Figures"));
				}
			};
			CheckHidden();
			// The same for one that is shown while the app is switched off.
			CHECK_EQ(World.Of(World.Admin, "take_dashboard_down", {Dashboard}).Error(), std::string());
			CHECK_EQ(World.Of(World.Admin, "put_dashboard_back", {Dashboard}).Error(), std::string());
			CheckHidden();
			KeepRentalsTo(World, Rentals.App, {});
			CHECK_EQ(FoundBy("nia", World.NoRole, Dashboard), std::string("nia: told, shown"));
		});

		Run("studio dashboards: when somebody changes for whom a menu above is, or where it stands, so is the page", []
		{
			const FBoardWorld World;
			const st_id Role = MakeNight();
			const st_id Sales = Called(SalesPlace);
			const int64_t Dashboard = World.Shown(Board({Words("w")}, {}, SalesPlace));
			const auto Found = [&]
			{ return FoundBy("sal", World.Seller, Dashboard) + "; " + FoundBy("nia", World.NoRole, Dashboard); };
			CHECK_EQ(Found(), std::string("sal: told, shown; nia: not told, not shown"));
			WriteTo("ir.ui.menu", Sales, "group_ids", FValue::Ids({}));
			CHECK_EQ(Found(), std::string("sal: told, shown; nia: told, shown"));
			CHECK(Has(MenuFor(World.NoRole), "Figures"));
			WriteTo("ir.ui.menu", Sales, "group_ids", FValue::Ids({Role}));
			CHECK_EQ(Found(), std::string("sal: not told, not shown; nia: not told, not shown"));
			WriteTo("ir.ui.menu", Sales, "group_ids", FValue::Ids({}));
			WriteTo("ir.ui.menu", Sales, "active", false);
			CHECK_EQ(Found(), std::string("sal: not told, not shown; nia: not told, not shown"));
			WriteTo("ir.ui.menu", Sales, "active", true);
			CHECK_EQ(Found(), std::string("sal: told, shown; nia: told, shown"));
			// Below a menu for another role the page is for that role, two levels above.
			const st_id Contacts = Called("contacts.menu_contacts_root");
			WriteTo("ir.ui.menu", Contacts, "group_ids", FValue::Ids({Role}));
			WriteTo("ir.ui.menu", Sales, "parent_id", FValue::Ref(Contacts));
			CHECK_EQ(Found(), std::string("sal: not told, not shown; nia: not told, not shown"));
			WriteTo("ir.ui.menu", Contacts, "group_ids", FValue::Ids({}));
			CHECK_EQ(Found(), std::string("sal: told, shown; nia: told, shown"));
			// In a circle they lead nowhere, and nobody waits for the end of it.
			WriteTo("ir.ui.menu", Contacts, "parent_id", FValue::Ref(Sales));
			CHECK_EQ(Found(), std::string("sal: not told, not shown; nia: not told, not shown"));
		});

		Run("studio dashboards: one that stands under a menu whose screen somebody may not open is not there for them", []
		{
			const FBoardWorld World;
			const auto Opening = [](const char* Window)
			{ return "ir.actions.act_window," + std::to_string(Called(Window)); };
			const std::string Orders = Opening("sale.action_orders");
			const std::string People = Opening(Partners);
			st_id Counter = 0;
			AsSystem([&](FEnv& Env)
			{
				Counter = Base::Create(Env["ir.ui.menu"], Env.Vals({{"name", "Counter"}, {"action", Orders}})).Id();
				Env.Commit();
			});
			const int64_t Dashboard = World.Shown(Board({Words("w")}, {}, Counter));
			const auto Found = [&]
			{ return MenuFor(World.Seller, "Counter") + " " + TilesFor(World.Seller, Dashboard) + "; " + MenuFor(World.Ada, "Counter") + " " + TilesFor(World.Ada, Dashboard); };
			const auto IsNamedTo = [](const Server::FHeaders& Who)
			{ return Has(AskAs(Who, "GET", "/api/screens").Body.dump(), "Figures"); };
			// Ada looks after the settings and may not read orders.
			CHECK_EQ(Found(), std::string("Figures w 1; - -"));
			CHECK_EQ(Whole(Reading(World.Ada, Dashboard)), Whole(Reading(World.Ada, 99999999)));
			CHECK(!IsNamedTo(World.Ada));
			WriteTo("ir.ui.menu", Counter, "action", FValue(People));
			CHECK_EQ(Found(), std::string("Figures w 1; Figures w 1"));
			// Under a menu that opens nothing itself its name is no secret, until that opens something.
			WriteTo("ir.ui.menu", Counter, "action", FValue());
			CHECK_EQ(Found(), std::string("Figures w 1; Figures w 1"));
			CHECK(IsNamedTo(World.Ada));
			WriteTo("ir.ui.menu", Counter, "action", FValue(Orders));
			CHECK_EQ(Found(), std::string("Figures w 1; - -"));
			CHECK(!IsNamedTo(World.Ada));
			// Contacts she may read, but not what the condition of their window names.
			WriteTo("ir.ui.menu", Counter, "action", FValue(People));
			KeepPartnersToSellers();
			CHECK_EQ(Found(), std::string("Figures w 1; - -"));
			CHECK_EQ(Whole(Reading(World.Ada, Dashboard)), Whole(Reading(World.Ada, 99999999)));
			CHECK(!IsNamedTo(World.Ada));
		});

		Run("studio dashboards: a role that counts in one of the companies worked in opens the page as it opens the menu", []
		{ CheckRoleOfWest("sal", SalPw); });

		Run("studio dashboards: the same for an administrator who manages users as well", []
		{ CheckRoleOfWest("admin", AdminPw); });

		Run("studio dashboards: the menu of one is no app: nothing is put into it, and what was moved there by hand goes back", []
		{
			const FBoardWorld World;
			const int64_t Dashboard = World.Shown(Board({Words("w")}));
			const st_id Menu = MenuOf(Dashboard);
			CHECK_EQ(CallOf(World.Admin, "studio.app", "begin_app", {Menu}).Error(), std::string("This app is not there."));
			CHECK_EQ(CountOf("studio.app"), 0);
			CHECK_EQ(World.Refused(Board({}, {}, Menu)), std::string("The app this dashboard is to stand in is not there."));
			const int64_t Contacts = CallOf(World.Admin, "studio.app", "begin_app", {Called("contacts.menu_contacts_root")}).Body.at("result").get<int64_t>();
			const FJsonDoc Entry{{"name", "studio_a"}, {"label", "Theirs"}, {"opens", {{"kind", "screen"}, {"action", "contacts.action_partners"}}}};
			CHECK_EQ(PublishContent(World.Admin, "studio.app.version", Contacts, {{"entries", {Entry}}}), std::string());
			const std::string Before = MenuFor(World.Seller, "Contacts");
			CHECK(Has(Before, "Theirs"));
			const int64_t Second = World.Shown(Board({Words("w")}, {}, SalesPlace, "Second"));
			const std::string Sales = MenuFor(World.Seller);
			st_id Moved = 0;
			AsSystem([&](FEnv& Env)
			{ Moved = Base::Search(Env["studio.entry"], FDomain()).Related("menu_id").Id(); });
			WriteTo("ir.ui.menu", Moved, "parent_id", FValue::Ref(Menu));
			WriteTo("ir.ui.menu", MenuOf(Second), "parent_id", FValue::Ref(Menu));
			CHECK_EQ(World.Of(World.Admin, "take_dashboard_down", {Dashboard}).Error(), std::string());
			CHECK_EQ(MenuFor(World.Seller, "Theirs") + MenuFor(World.Seller, "Second") + MenuFor(World.Seller, "Figures"), std::string("---"));
			CHECK_EQ(MenuFor(World.Seller, "Contacts"), Before);
			CHECK_EQ(MenuFor(World.Seller), Sales);
		});

		Run("studio dashboards: one that is taken down is in no menu, and comes back as it was published", []
		{
			const FBoardWorld World;
			const int64_t Dashboard = World.Shown(Board({Words("w")}));
			for (int Turn = 0; Turn < 2; ++Turn) // the second time nothing is left to do
			{
				CHECK_EQ(World.Of(World.Admin, "take_dashboard_down", {Dashboard}).Error(), std::string());
			}
			CHECK_EQ(Ways(), std::string("0 0 0"));
			CHECK(!IsToldOfScreen(World.Admin, Dashboard));
			CHECK_EQ(World.Of(World.Admin, "put_dashboard_back", {Dashboard}).Error(), std::string());
			CHECK_EQ(MenuFor(World.NoRole, "Figures") + TilesFor(World.NoRole, Dashboard), std::string("w 1"));
			const int64_t Draft = World.Made(Board({}, {}, "", "Not yet"));
			CHECK_EQ(World.Of(World.Admin, "put_dashboard_back", {Draft}).Error(), std::string());
			CHECK_EQ(MenuFor(World.Admin, "Not yet") + TilesFor(World.Admin, Draft), std::string("--")); // nothing was published that could come back
		});
	}

	void LeavingTests()
	{
		Run("studio dashboards: when the app goes one stands in, it stands by itself, without the tiles of that app", []
		{
			const FBoardWorld World;
			const FJsonDoc Content = Board({CountOrders(), Words("w", 3)}, {}, SalesPlace);
			const int64_t Dashboard = World.Shown(Content);
			Leave("sale");
			CHECK_EQ(MenuFor(World.Admin, "Figures") + TilesFor(World.Admin, Dashboard), std::string("w 1"));
			// Work on it goes on, and the editor is told what is missing.
			CHECK_EQ(SaidIn(CallOf(World.Admin, Versions, "lost_in_dashboard", {Dashboard, Content.dump()})).dump(), std::string(R"(["orders"])"));
			CHECK_EQ(PublishContent(World.Admin, Versions, Dashboard, Changed(Content, "name", "Later")), std::string());
			CHECK_EQ(World.Of(World.Admin, "make_dashboard", {Content.dump()}).Status, 422); // but nobody can put it on another one
			CHECK(Install({"sale"}));
			CHECK_EQ(MenuFor(World.Admin), Shown({OrdersShown, ProductsShown, ReportingShown, "Later"}));
			CHECK_EQ(TilesFor(World.Admin, Dashboard), std::string("orders 1, w 3"));
		});

		Run("studio dashboards: when an app is gone, what is published, one's own draft and what was published before are all known, however many versions there were", []
		{
			const FBoardWorld World;
			const FJsonDoc Counting = Board({CountOrders(), Words("w", 3)});
			const FJsonDoc Plain = Board({Words("w", 3)});
			const int64_t Dashboard = World.Shown(Counting);
			AsSystem([&](FEnv& Env)
			{
				for (int Nth = 0; Nth < 100; ++Nth)
				{
					Base::Create(Env[Versions], Env.Vals({{"dashboard_id", FValue::Ref(Dashboard)}, {"author_id", FValue::Ref(UserCalled("ada"))}, {"state", "past"}, {"content", Plain.dump()}, {"based_on", 0}}));
				}
				Env.Commit();
			});
			const int64_t Drafted = World.Shown(Plain);
			CHECK_EQ(KeepContent(World.Admin, Versions, Drafted, Counting).Error(), std::string());
			Leave("sale");
			CHECK_EQ(PublishContent(World.Admin, Versions, Dashboard, Changed(Counting, "name", "Later")), std::string());
			CHECK_EQ(PublishContent(World.Admin, Versions, Dashboard, Plain), std::string());
			CHECK_EQ(PublishContent(World.Admin, Versions, Dashboard, Counting), std::string()); // out of its history
			CHECK_EQ(KeepContent(World.Admin, Versions, Drafted, Changed(Counting, "name", "Later")).Error(), std::string());
			CHECK_EQ(KeepContent(World.Ada, Versions, Drafted, Counting).Error(), std::string("Tile 1: what it is to show is not there.")); // the draft is not hers
		});

		Run("studio dashboards: when its last role goes nobody opens it, and nobody gets it who had not the role", []
		{
			const FBoardWorld World;
			const st_id Role = MakeNight();
			const int64_t Dashboard = World.Shown(Board({Words("w")}, NightRole()));
			FBoardWorld::TakeAway("res.groups", Role);
			CHECK_EQ(Ways(), std::string("0 0 0"));
			for (const auto& [Name, Who] : World.People())
			{
				CHECK_EQ(Name + " " + TilesFor(Who, Dashboard), Name + " -");
			}
		});

		Run("studio dashboards: one whose menu somebody put below itself, or two below each other, can be taken down, deleted and left behind", []
		{
			const FBoardWorld World;
			const int64_t Dashboard = World.Shown(Board({Words("w")}));
			WriteTo("ir.ui.menu", MenuOf(Dashboard), "parent_id", FValue::Ref(MenuOf(Dashboard)));
			CHECK_EQ(World.Of(World.Admin, "take_dashboard_down", {Dashboard}).Error(), std::string());
			CHECK_EQ(Ways(), std::string("0 0 0"));
			CHECK_EQ(World.Of(World.Admin, "put_dashboard_back", {Dashboard}).Error(), std::string());
			CHECK_EQ(MenuFor(World.NoRole, "Figures"), std::string());
			WriteTo("ir.ui.menu", MenuOf(Dashboard), "parent_id", FValue::Ref(MenuOf(Dashboard)));
			CHECK_EQ(World.Of(World.Admin, "take_dashboard_away", {Dashboard, "Figures"}).Error(), std::string());
			CHECK_EQ(Ways(), std::string("0 0 0"));
			const st_id One = MenuOf(World.Shown(Board({})));
			const st_id Other = MenuOf(World.Shown(Board({}, {}, "", "Other")));
			WriteTo("ir.ui.menu", One, "parent_id", FValue::Ref(Other));
			WriteTo("ir.ui.menu", Other, "parent_id", FValue::Ref(One));
			Leave("studio");
			CHECK_EQ(Ways(), std::string("0 0 0"));
		});

		Run("studio dashboards: nothing of them is left in the menus when Studio goes", []
		{
			const FBoardWorld World;
			std::ignore = World.Shown(Board({}, {}, SalesPlace));
			std::ignore = World.Shown(Board({}));
			Leave("studio");
			CHECK_EQ(MenuFor(World.Admin) + " " + MenuFor(World.Admin, "Figures"), Shown({OrdersShown, ProductsShown, ReportingShown}) + " -");
			CHECK_EQ(Ways(), std::string("0 0 0"));
			AsSystem([](FEnv& Env)
			{ CHECK_EQ(Base::SearchCount(Env["ir.ui.menu"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "Figures"}}.WithArchived()), 0); });
		});
	}

	// ---- in a group of an app, and after what ----

	constexpr const char* NoGroup = "The part of the menu this dashboard is to stand in is not there.";
	constexpr const char* ContactsPlace = "contacts.menu_contacts_root";
	constexpr const char* ContactsGroup = "contacts.menu_contacts_config";

	FJsonDoc Under(const FJsonDoc& Menu)
	{
		return {{"under", {{"menu", Menu}}}};
	}
	FJsonDoc InGroup(const std::string& Name)
	{
		return {{"under", {{"entry", Name}}}};
	}
	FJsonDoc After(const FJsonDoc& Menu)
	{
		return {{"after", {{"menu", Menu}}}};
	}
	FJsonDoc AtFirst()
	{
		return {{"first", true}};
	}
	FJsonDoc Both(FJsonDoc One, const FJsonDoc& Other)
	{
		One.update(Other);
		return One;
	}
	// A dashboard with words alone on it, which everybody may read who finds it.
	FJsonDoc Standing(const FJsonDoc& Where, const FJsonDoc& Place = SalesPlace, const std::string& Name = "Figures")
	{
		return Both(Board({Words("w")}, {}, Place, Name), Where);
	}
	FJsonDoc Equipment(const FStrings& Roles = {})
	{
		return {{"name", "studio_g"}, {"label", "Equipment"}, {"opens", {{"kind", "group"}}}, {"roles", Roles}};
	}
	void PutAnew(const FBoardWorld& World, int64_t Dashboard, const FJsonDoc& Content)
	{
		CHECK_EQ(PublishContent(World.Admin, Versions, Dashboard, Content), std::string());
	}
	int64_t NumberIn(int64_t Dashboard)
	{
		int64_t Out = 0;
		AsSystem([&](FEnv& Env)
		{ Out = Env["ir.ui.menu"].Browse({MenuOf(Dashboard)}).Get("sequence").AsInt(); });
		return Out;
	}
	// The menu an entry made in Studio has until the next publishing.
	st_id MenuOfEntry(const std::string& Name)
	{
		st_id Out = 0;
		AsSystem([&](FEnv& Env)
		{ Out = Base::Search(Env["studio.entry"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = Name}}).Related("menu_id").Id(); });
		return Out;
	}
	std::string Listed(const FJsonDoc& Named)
	{
		std::string Out;
		for (const FJsonDoc& One : Named)
		{
			Out += (Out.empty() ? "" : ", ") + One["name"].get<std::string>();
		}
		return Out;
	}
	std::string HomeOf(const Server::FHeaders& Who)
	{
		return Listed(AskAs(Who, "GET", "/api/menus").Body);
	}
	std::string OpensContacts()
	{
		return "ir.actions.act_window," + std::to_string(Called(Partners));
	}

	void GroupTests()
	{
		Run("studio dashboards: one stands in a group of an app, by its name or its number, and no reader is told where it stands", []
		{
			const FBoardWorld World;
			const int64_t Plain = World.Shown(Board({Words("w")}));
			const int64_t Dashboard = World.Shown(Standing(Both(Under(AtOrders), After("sale.menu_orders"))));
			CHECK_EQ(MenuFor(World.Seller), Shown({"Orders (Quotations, Orders, Figures, Customers)", ProductsShown}));
			CHECK_EQ(Whole(Reading(World.Seller, Dashboard)), Whole(Reading(World.Seller, Plain)));
			CHECK_EQ(TilesFor(World.NoRole, Dashboard), std::string("-"));
			PutAnew(World, Dashboard, Standing(Both(Under(Called(AtProducts)), AtFirst())));
			CHECK_EQ(MenuFor(World.Seller), Shown({OrdersShown, "Products (Figures, Products)"}));
			CHECK_EQ(Whole(Reading(World.Seller, Dashboard)), Whole(Reading(World.Seller, Plain)));
			// The configuration of contacts is for administrators.
			PutAnew(World, Dashboard, Standing(Under(ContactsGroup), ContactsPlace));
			CHECK_EQ(MenuFor(World.Admin, "Contacts") + " / " + MenuFor(World.Seller, "Contacts"), std::string("Contacts, Configuration (Contact Tags, Figures) / Contacts"));
			CHECK_EQ(FoundBy("sal", World.Seller, Dashboard), std::string("sal: not told, not shown"));
			CHECK_EQ(Ways(), std::string("2 2 2"));
		});

		Run("studio dashboards: a part of the menu that is not there, opens something, is elsewhere or is for others is refused in the same words", []
		{
			const FBoardWorld World;
			const st_id Role = MakeNight();
			const FRentals Rentals = MakeRentals(World);
			ArrangeRentals(World, Rentals.App, {AllRentals(), Equipment()});
			const st_id Deep = MakeMenu("Deep", Called(AtOrders));
			MakeMenu("in it", Deep, 1, FValue(OpensContacts()));
			const st_id Closed = MakeMenu("Closed", Called(SalesPlace));
			WriteTo("ir.ui.menu", MakeMenu("hidden", Closed, 1, FValue(OpensContacts())), "group_ids", FValue::Ids({Role}));
			const std::vector<std::pair<FJsonDoc, FJsonDoc>> Wrong{{SalesPlace, Under("sale.menu_nothing")}, {SalesPlace, Under("sale.menu_orders")}, {SalesPlace, Under(SalesPlace)}, {SalesPlace, Under(ContactsGroup)}, {SalesPlace, Under("sale.action_orders")}, {SalesPlace, Under(99999999)}, {SalesPlace, Under(Deep)}, {SalesPlace, Under(Closed)}, {SalesPlace, InGroup("studio_g")}, {ContactsPlace, Under("contacts.menu_contacts")}, {Rentals.Root, InGroup("studio_a")}, {Rentals.Root, InGroup("studio_none")}, {Rentals.Root, Under(MenuOfEntry("studio_g"))}, {Rentals.Root, Under(AtOrders)}};
			for (const auto& [Place, Where] : Wrong)
			{
				CHECK_EQ(Place.dump() + Where.dump() + " " + World.Refused(Standing(Where, Place)), Place.dump() + Where.dump() + " " + NoGroup);
			}
			CHECK_EQ(World.Refused(Standing(InGroup("studio_g"), Rentals.Root)), std::string());
			CHECK_EQ(World.Refused(Standing(Under(ContactsGroup), ContactsPlace)), std::string());
			ArrangeRentals(World, Rentals.App, {AllRentals(), Equipment(NightRole())});
			WriteTo("ir.ui.menu", Called(ContactsGroup), "active", false);
			CHECK_EQ(World.Refused(Standing(InGroup("studio_g"), Rentals.Root)), std::string(NoGroup));
			CHECK_EQ(World.Refused(Standing(Under(ContactsGroup), ContactsPlace)), std::string(NoGroup));
			// In an app that is for others now it goes on standing as it did, and in no group of it.
			const int64_t Before = World.Shown(Standing(FJsonDoc::object()));
			WriteTo("ir.ui.menu", Called(SalesPlace), "group_ids", FValue::Ids({Role}));
			CHECK_EQ(PublishContent(World.Admin, Versions, Before, Standing(Under(AtOrders))), std::string(NoGroup));
			CHECK_EQ(PublishContent(World.Admin, Versions, Before, Standing(AtFirst())), std::string());
		});

		Run("studio dashboards: where one stands is said in one way, and nothing else is taken for it", []
		{
			const FBoardWorld World;
			CHECK_EQ(World.Refused(Standing(Under(AtOrders), "")), std::string("The dashboard: \"under\" cannot be \"\"."));
			CHECK_EQ(World.Refused(Standing(Both(AtFirst(), After(AtOrders)))), std::string("The dashboard: \"first\" cannot be \"after\"."));
			CHECK_EQ(World.Refused(Standing({{"after", {{"entry", "studio_a"}}}})), std::string("The dashboard: \"after\" cannot be \"studio_a\"."));
			for (const FJsonDoc& Where : std::vector<FJsonDoc>{{{"under", AtOrders}}, {{"under", FJsonDoc::object()}}, {{"under", {{"menu", 1.5}}}}, {{"under", {{"menu", AtOrders}, {"entry", "studio_a"}}}}, {{"under", {{"menu", AtOrders}, {"colour", "red"}}}}, {{"after", AtOrders}}, {{"after", FJsonDoc::array()}}, {{"after", {{"menu", "a 'b"}}}}, {{"first", "yes"}}, {{"first", 1}}})
			{
				CHECK_EQ(Where.dump() + (World.Refused(Standing(Where)).empty() ? " taken" : " refused"), Where.dump() + " refused");
			}
			for (const FJsonDoc& Where : std::vector<FJsonDoc>{AtFirst(), {{"first", false}}, Both({{"first", false}}, After(AtOrders)), After("gone.menu"), Both(Under(AtOrders), After(5))})
			{
				CHECK_EQ(Where.dump() + World.Refused(Standing(Where)), Where.dump());
			}
			CHECK_EQ(World.Refused(Standing(After(SalesPlace), "")) + World.Refused(Standing(AtFirst(), "")), std::string());
		});

		Run("studio dashboards: one in a group made here stays in it however often the app is published, and is in it again when the group comes back", []
		{
			const FBoardWorld World;
			const FRentals Rentals = MakeRentals(World);
			ArrangeRentals(World, Rentals.App, {AllRentals(), Equipment()});
			const int64_t Dashboard = World.Shown(Standing(InGroup("studio_g"), Rentals.Root));
			const auto Arranged = [&](const std::vector<FJsonDoc>& Entries)
			{
				ArrangeRentals(World, Rentals.App, Entries);
				return MenuFor(World.Seller, "Rentals");
			};
			CHECK_EQ(MenuFor(World.Seller, "Rentals"), std::string("Equipment (Figures), All"));
			CHECK_EQ(Arranged({Equipment(), AllRentals()}), std::string("All, Equipment (Figures)"));
			CHECK_EQ(Arranged({EntryOf("studio_n", "New"), Equipment(), AllRentals()}), std::string("All, Equipment (Figures), New"));
			for (int Turn = 0; Turn < 2; ++Turn)
			{
				CHECK_EQ(Arranged({AllRentals()}), std::string("All, Figures"));
			}
			// Work on it goes on, and nobody can put another one there.
			PutAnew(World, Dashboard, Standing(InGroup("studio_g"), Rentals.Root, "Later"));
			CHECK_EQ(World.Refused(Standing(InGroup("studio_g"), Rentals.Root)), std::string(NoGroup));
			CHECK_EQ(Arranged({AllRentals(), Equipment()}), std::string("Equipment (Later), All"));
			CHECK_EQ(Arranged({AllRentals(), EntryOf("studio_g", "Equipment")}), std::string("Equipment, All, Later"));
			CHECK_EQ(Arranged({AllRentals(), Equipment()}), std::string("Equipment (Later), All"));
			CHECK_EQ(CallOf(World.Admin, "studio.app", "take_app_away", {Rentals.App, "Rentals"}).Error(), std::string());
			CHECK_EQ(MenuFor(World.NoRole, "Later") + TilesFor(World.NoRole, Dashboard), std::string("w 1"));
		});

		Run("studio dashboards: one in a group for a role is there for those alone who have the role, and for nobody once the role is gone", []
		{
			const FBoardWorld World;
			const st_id Role = MakeNight();
			AsSystem([&](FEnv& Env)
			{
				GiveRole(Env, "nia", Role);
				Env.Commit();
			});
			const FRentals Rentals = MakeRentals(World);
			ArrangeRentals(World, Rentals.App, {AllRentals(), Equipment()});
			const int64_t Dashboard = World.Shown(Standing(InGroup("studio_g"), Rentals.Root));
			CHECK_EQ(FoundBy("sal", World.Seller, Dashboard), std::string("sal: told, shown"));
			ArrangeRentals(World, Rentals.App, {AllRentals(), Equipment(NightRole())});
			CHECK_EQ(MenuFor(World.NoRole, "Rentals") + " / " + MenuFor(World.Seller, "Rentals"), std::string("Equipment (Figures) / All"));
			CHECK_EQ(FoundBy("nia", World.NoRole, Dashboard) + "; " + FoundBy("sal", World.Seller, Dashboard), std::string("nia: told, shown; sal: not told, not shown"));
			CHECK_EQ(std::to_string(Reading(World.Seller, Dashboard).Status) + Whole(Reading(World.Seller, Dashboard)), "404" + Whole(Reading(World.Seller, 99999999)));
			// Somebody deletes the group by hand: it is as if it was taken out of the app.
			FBoardWorld::TakeAway("ir.ui.menu", MenuOfEntry("studio_g"));
			CHECK_EQ(MenuFor(World.Seller, "Rentals"), std::string("All, Figures"));
			ArrangeRentals(World, Rentals.App, {AllRentals(), Equipment(NightRole())});
			CHECK_EQ(FoundBy("nia", World.NoRole, Dashboard) + "; " + FoundBy("sal", World.Seller, Dashboard), std::string("nia: told, shown; sal: not told, not shown"));
			FBoardWorld::TakeAway("res.groups", Role);
			const auto CheckNobody = [&]
			{
				for (const auto& [Name, Who] : World.People())
				{
					CHECK_EQ(FoundBy(Name, Who, Dashboard) + " " + MenuFor(Who, "Figures"), Name + ": not told, not shown -");
				}
				CHECK_EQ(MenuFor(World.Admin, "Rentals"), std::string("All"));
			};
			CheckNobody();
			Leave("sale"); // all that is shown is written anew then
			CheckNobody();
			PutAnew(World, Dashboard, Standing(InGroup("studio_g"), Rentals.Root));
			CheckNobody();
			ArrangeRentals(World, Rentals.App, {AllRentals()});
			CHECK_EQ(MenuFor(World.Admin, "Rentals"), std::string("All, Figures"));
			ArrangeRentals(World, Rentals.App, {AllRentals(), Equipment()});
			CHECK_EQ(MenuFor(World.Admin, "Rentals") + " / " + TilesFor(World.NoRole, Dashboard), std::string("Equipment (Figures), All / w 1"));
		});

		Run("studio dashboards: when the app of a group goes one stands by itself, and is in the group again when the app is back", []
		{
			const FBoardWorld World;
			const int64_t Dashboard = World.Shown(Standing(Both(Under(AtOrders), AtFirst())));
			Leave("sale");
			CHECK_EQ(MenuFor(World.NoRole, "Figures") + TilesFor(World.NoRole, Dashboard), std::string("w 1"));
			CHECK_EQ(NumberIn(Dashboard), 1000); // the beginning was that of the group
			PutAnew(World, Dashboard, Standing(Both(Under(AtOrders), AtFirst()), SalesPlace, "Later"));
			CHECK(Install({"sale"}));
			CHECK_EQ(MenuFor(World.Admin), Shown({"Orders (Later, Quotations, Orders, Customers)", ProductsShown, ReportingShown}));
		});
	}

	void OrderTests()
	{
		Run("studio dashboards: one stands at the beginning, after what it names, or at the end, where it is as well when that is not beside it", []
		{
			const FBoardWorld World;
			const int64_t Dashboard = World.Shown(Standing(AtFirst()));
			const auto Stands = [&](const FJsonDoc& Where)
			{
				PutAnew(World, Dashboard, Standing(Where));
				return MenuFor(World.Seller) + " " + std::to_string(NumberIn(Dashboard));
			};
			const std::string AtEnd = Shown({OrdersShown, ProductsShown, "Figures"}) + " 1000";
			CHECK_EQ(MenuFor(World.Seller) + " " + std::to_string(NumberIn(Dashboard)), Shown({"Figures", OrdersShown, ProductsShown}) + " 9");
			CHECK_EQ(Stands(After(AtOrders)), Shown({OrdersShown, "Figures", ProductsShown}) + " 10");
			CHECK_EQ(Stands(FJsonDoc::object()), AtEnd);
			CHECK_EQ(Stands(After(Called(AtOrders))), Shown({OrdersShown, "Figures", ProductsShown}) + " 10");
			for (const FJsonDoc& Menu : std::vector<FJsonDoc>{"sale.menu_nothing", "sale.menu_orders", "contacts.menu_contacts", MenuOf(Dashboard), 99999999, SalesPlace})
			{
				CHECK_EQ(Menu.dump() + Stands(After(Menu)), Menu.dump() + AtEnd);
			}
			CHECK_EQ(Stands(Both(Under(AtOrders), After(AtProducts))), Shown({"Orders (Quotations, Orders, Customers, Figures)", ProductsShown}) + " 1000");
			CHECK_EQ(Stands({{"first", false}}), AtEnd);
		});

		Run("studio dashboards: one stands after a menu that is younger, and at the end after one of the highest number", []
		{
			const FBoardWorld World;
			const int64_t Dashboard = World.Shown(Standing(AtFirst()));
			const st_id Younger = MakeMenu("Younger", Called(SalesPlace), 15, FValue(OpensContacts()));
			PutAnew(World, Dashboard, Standing(After(Younger)));
			CHECK_EQ(MenuFor(World.Seller) + " " + std::to_string(NumberIn(Dashboard)), Shown({OrdersShown, "Younger", "Figures", ProductsShown}) + " 16");
			MakeMenu("Far", Called(SalesPlace), 5000, FValue(OpensContacts()));
			PutAnew(World, Dashboard, Standing(FJsonDoc::object()));
			CHECK_EQ(NumberIn(Dashboard), 5001);
			std::ignore = World.Shown(Standing(FJsonDoc::object(), SalesPlace, "Second"));
			CHECK_EQ(MenuFor(World.Seller), Shown({OrdersShown, "Younger", ProductsShown, "Far", "Figures", "Second"}));
			// The one an entry made here has is given to another at every publishing: it is no place to stand after.
			const FRentals Rentals = MakeRentals(World);
			PutAnew(World, Dashboard, Standing(After(MenuOfEntry("studio_a")), Rentals.Root));
			CHECK_EQ(NumberIn(Dashboard), 1000);
		});

		Run("studio dashboards: several stand after the same, at the beginning and after one another, whichever was made first", []
		{
			const FBoardWorld World;
			const int64_t One = World.Shown(Standing(After(AtOrders), SalesPlace, "One"));
			const int64_t Two = World.Shown(Standing(After(AtOrders), SalesPlace, "Two"));
			const auto Stand = [&](const FJsonDoc& First, const FJsonDoc& Second)
			{
				PutAnew(World, One, Standing(First, SalesPlace, "One"));
				PutAnew(World, Two, Standing(Second, SalesPlace, "Two"));
				return MenuFor(World.Seller);
			};
			const FJsonDoc AfterOne = After(MenuOf(One)), AfterTwo = After(MenuOf(Two));
			CHECK_EQ(MenuFor(World.Seller), Shown({OrdersShown, "One", "Two", ProductsShown}));
			CHECK_EQ(Stand(AtFirst(), AtFirst()), Shown({"One", "Two", OrdersShown, ProductsShown}));
			CHECK_EQ(Stand(AfterTwo, After(AtOrders)), Shown({OrdersShown, "Two", "One", ProductsShown}));
			CHECK_EQ(Stand(AfterTwo, AtFirst()), Shown({"Two", "One", OrdersShown, ProductsShown}));
			CHECK_EQ(Stand(AfterTwo, FJsonDoc::object()), Shown({OrdersShown, ProductsShown, "Two", "One"}));
			CHECK_EQ(Stand(AtFirst(), AfterOne), Shown({"One", "Two", OrdersShown, ProductsShown}));
			// Each after the other: both are at the end, and nobody waits for the end of it.
			CHECK_EQ(Stand(AfterTwo, AfterOne), Shown({OrdersShown, ProductsShown, "Two", "One"}));
			// One in another part of the menu is not beside it.
			CHECK_EQ(Stand(AfterTwo, Both(Under(AtOrders), AtFirst())), Shown({"Orders (Two, Quotations, Orders, Customers)", ProductsShown, "One"}));
		});

		Run("studio dashboards: one that stands after another goes with it, and to the end when that is gone", []
		{
			const FBoardWorld World;
			const int64_t Leading = World.Shown(Standing(AtFirst(), SalesPlace, "Leading"));
			const int64_t Dashboard = World.Shown(Standing(After(MenuOf(Leading))));
			const std::string AtEnd = Shown({OrdersShown, ProductsShown, "Figures"});
			CHECK_EQ(MenuFor(World.Seller), Shown({"Leading", "Figures", OrdersShown, ProductsShown}));
			PutAnew(World, Leading, Standing(After(AtOrders), SalesPlace, "Leading"));
			CHECK_EQ(MenuFor(World.Seller), Shown({OrdersShown, "Leading", "Figures", ProductsShown}));
			PutAnew(World, Leading, Standing(Under(AtOrders), SalesPlace, "Leading"));
			CHECK_EQ(MenuFor(World.Seller), Shown({"Orders (Quotations, Orders, Customers, Leading)", ProductsShown, "Figures"}));
			PutAnew(World, Leading, Standing(AtFirst(), SalesPlace, "Leading"));
			CHECK_EQ(MenuFor(World.Seller), Shown({"Leading", "Figures", OrdersShown, ProductsShown}));
			CHECK_EQ(World.Of(World.Admin, "take_dashboard_down", {Leading}).Error(), std::string());
			CHECK_EQ(MenuFor(World.Seller), AtEnd);
			CHECK_EQ(World.Of(World.Admin, "put_dashboard_back", {Leading}).Error(), std::string());
			PutAnew(World, Dashboard, Standing(After(MenuOf(Leading))));
			CHECK_EQ(MenuFor(World.Seller), Shown({"Leading", "Figures", OrdersShown, ProductsShown}));
			CHECK_EQ(World.Of(World.Admin, "take_dashboard_away", {Leading, "Leading"}).Error(), std::string());
			CHECK_EQ(MenuFor(World.Seller), AtEnd);
		});

		Run("studio dashboards: publishing the app again and again moves none of them", []
		{
			const FBoardWorld World;
			const FRentals Rentals = MakeRentals(World);
			const int64_t First = World.Shown(Standing(AtFirst(), Rentals.Root, "First"));
			const int64_t Second = World.Shown(Standing(After(MenuOf(First)), Rentals.Root, "Second"));
			const int64_t Selling = World.Shown(Standing(AtFirst()));
			const FRemote Begun = CallOf(World.Admin, "studio.app", "begin_app", {Called(SalesPlace)});
			std::set<std::string> Met;
			for (int Turn = 0; Turn < 3; ++Turn)
			{
				ArrangeRentals(World, Rentals.App, {AllRentals(), Equipment()});
				CHECK_EQ(PublishContent(World.Admin, "studio.app.version", Begun.Body.at("result").get<int64_t>(), {{"entries", {EntryOf("studio_s", "Theirs")}}}), std::string());
				CHECK_EQ(MenuFor(World.Seller, "Rentals"), std::string("First, Second, All"));
				CHECK_EQ(MenuFor(World.Seller), Shown({"Figures", "Theirs", OrdersShown, ProductsShown}));
				Met.insert(std::to_string(NumberIn(First)) + " " + std::to_string(NumberIn(Second)) + " " + std::to_string(NumberIn(Selling)));
			}
			CHECK_EQ(Met.size(), 1u);
		});

		Run("studio dashboards: an entry of the app that stands after one, or before all, stays where it is however often the app is published", []
		{
			const FBoardWorld World;
			const int64_t Dashboard = World.Shown(Standing(AtFirst()));
			const int64_t App = CallOf(World.Admin, "studio.app", "begin_app", {Called(SalesPlace)}).Body.at("result").get<int64_t>();
			const auto Arranged = [&](const FJsonDoc& Entry)
			{
				std::set<std::string> Met;
				for (int Turn = 0; Turn < 3; ++Turn)
				{
					CHECK_EQ(PublishContent(World.Admin, "studio.app.version", App, {{"entries", {Entry}}}), std::string());
					Met.insert(MenuFor(World.Seller) + " " + std::to_string(NumberIn(Dashboard)));
				}
				return Met.size() == 1 ? *Met.begin() : "other each time";
			};
			const FJsonDoc Behind = Both(EntryOf("studio_s", "Theirs"), After(MenuOf(Dashboard)));
			CHECK_EQ(Arranged(Behind), Shown({"Figures", "Theirs", OrdersShown, ProductsShown}) + " 8");
			PutAnew(World, Dashboard, Standing(After(AtOrders)));
			CHECK_EQ(Arranged(Behind), Shown({OrdersShown, "Figures", "Theirs", ProductsShown}) + " 10");
			PutAnew(World, Dashboard, Standing(After("gone.menu")));
			CHECK_EQ(Arranged(Behind), Shown({OrdersShown, ProductsShown, "Theirs", "Figures"}) + " 1000");
			// One that somebody put there by hand, and that says nothing of it, is as a menu of the app.
			PutAnew(World, Dashboard, Standing(FJsonDoc::object()));
			WriteTo("ir.ui.menu", MenuOf(Dashboard), "sequence", 5);
			CHECK_EQ(Arranged(EntryOf("studio_s", "Theirs")), Shown({"Theirs", "Figures", OrdersShown, ProductsShown}) + " 5");
			CHECK_EQ(Arranged(Behind), Shown({"Figures", "Theirs", OrdersShown, ProductsShown}) + " 5");
		});

		Run("studio dashboards: what stood after an app, a menu or a dashboard that is deleted stands at the end at once", []
		{
			const FBoardWorld World;
			const FRentals Rentals = MakeRentals(World);
			const int64_t Alone = World.Shown(Standing(After(Rentals.Root), "", "Alone"));
			CHECK_EQ(NumberIn(Alone), 10);
			CHECK_EQ(CallOf(World.Admin, "studio.app", "take_app_away", {Rentals.App, "Rentals"}).Error(), std::string());
			CHECK_EQ(NumberIn(Alone), 1000);
			const st_id Extra = MakeMenu("Extra", Called(SalesPlace), 15, FValue(OpensContacts()));
			const int64_t Dashboard = World.Shown(Standing(After(Extra)));
			CHECK_EQ(NumberIn(Dashboard), 15);
			FBoardWorld::TakeAway("ir.ui.menu", Extra);
			CHECK_EQ(NumberIn(Dashboard), 1000);
			// The one it stands after is younger, so it is written later than this one.
			const st_id Role = MakeNight();
			const int64_t Leading = World.Shown(Board({Words("w")}, NightRole(), SalesPlace, "Leading"));
			PutAnew(World, Leading, Both(Board({Words("w")}, NightRole(), SalesPlace, "Leading"), AtFirst()));
			PutAnew(World, Dashboard, Standing(After(MenuOf(Leading))));
			CHECK_EQ(MenuFor(World.Seller), Shown({"Figures", OrdersShown, ProductsShown}));
			FBoardWorld::TakeAway("res.groups", Role);
			CHECK_EQ(MenuFor(World.Seller) + " " + Ways(), Shown({OrdersShown, ProductsShown, "Figures"}) + " 2 2 2");
		});

		Run("studio dashboards: without a word of its place in the order, the one somebody gave it by hand stays", []
		{
			const FBoardWorld World;
			const int64_t Dashboard = World.Shown(Standing(FJsonDoc::object()));
			CHECK_EQ(NumberIn(Dashboard), 1000);
			WriteTo("ir.ui.menu", MenuOf(Dashboard), "sequence", 15);
			PutAnew(World, Dashboard, Standing({{"first", false}}, SalesPlace, "Later"));
			CHECK_EQ(NumberIn(Dashboard), 15);
			Leave("sale");
			CHECK(Install({"sale"}));
			CHECK_EQ(NumberIn(Dashboard), 15);
			PutAnew(World, Dashboard, Board({Words("w")}, Managers(), SalesPlace));
			CHECK_EQ(NumberIn(Dashboard), 15);
			PutAnew(World, Dashboard, Standing(Under(AtOrders)));
			CHECK_EQ(NumberIn(Dashboard), 15);
			PutAnew(World, Dashboard, Standing(AtFirst()));
			WriteTo("ir.ui.menu", MenuOf(Dashboard), "sequence", 15);
			PutAnew(World, Dashboard, Standing(AtFirst()));
			CHECK_EQ(NumberIn(Dashboard), 9); // what it says itself goes before that
		});

		Run("studio dashboards: by itself on the home screen one stands among the apps, and a copy stands where the first one does", []
		{
			const FBoardWorld World;
			const int64_t Dashboard = World.Shown(Standing(AtFirst(), ""));
			CHECK_EQ(HomeOf(World.Seller), std::string("Figures, Contacts, Sales"));
			PutAnew(World, Dashboard, Standing(After(SalesPlace), ""));
			const std::string Among = HomeOf(World.Admin);
			CHECK(Has(Among, "Sales, Figures, "));
			Leave("sale");
			CHECK(HomeOf(World.Admin).ends_with(", Figures"));
			CHECK(Install({"sale"})); // the menu of the app is younger than its own now
			CHECK_EQ(HomeOf(World.Admin), Among);
			const int64_t Copy = std::stoll(CopiedBy(World.Admin, Dashboard, "Copy"));
			PutAnew(World, Copy, SaidIn(CallOf(World.Admin, Versions, "work_on", {Copy}))["draft"]["content"]);
			CHECK(Has(HomeOf(World.Admin), "Sales, Copy, Figures, "));
		});
	}

	// What the editor is told of one app somebody may put a dashboard in; null where they are not told of it.
	FJsonDoc PlaceTold(const Server::FHeaders& Who, const FJsonDoc& Place)
	{
		const FJsonDoc Places = SaidIn(FBoardWorld::Of(Who, "places_for_dashboards"));
		const auto Found = std::ranges::find_if(Places, [&](const FJsonDoc& One)
		{ return One["place"] == Place; });
		return Found == Places.end() ? FJsonDoc() : *Found;
	}

	void OfferTests()
	{
		Run("studio dashboards: the editor is told of the groups of an app and of what one can stand after there, as far as one is sent them", []
		{
			const FBoardWorld World;
			const FJsonDoc Sales = PlaceTold(World.Admin, SalesPlace);
			CHECK_EQ(Listed(Sales["groups"]) + " / " + Listed(Sales["after"]), std::string("Orders, Products, Reporting / Orders, Products, Reporting"));
			CHECK_EQ(Sales["groups"][0].dump(), FJsonDoc({{"at", {{"menu", AtOrders}}}, {"name", "Orders"}, {"after", {{{"at", {{"menu", "sale.menu_sale_quotations"}}}, {"name", "Quotations"}}, {{"at", {{"menu", "sale.menu_orders"}}}, {"name", "Orders"}}, {{"at", {{"menu", "sale.menu_customers"}}}, {"name", "Customers"}}}}}).dump());
			CHECK(PlaceTold(World.Ada, SalesPlace).is_null());
			const FJsonDoc Contacts = PlaceTold(World.Ada, ContactsPlace);
			CHECK_EQ(Listed(Contacts["groups"]) + " / " + Listed(Contacts["after"]), std::string("Configuration / Contacts, Configuration"));
			// Those for others are not named.
			const st_id Role = MakeNight();
			WriteTo("ir.ui.menu", Called(AtProducts), "group_ids", FValue::Ids({Role}));
			WriteTo("ir.ui.menu", Called("sale.menu_orders"), "group_ids", FValue::Ids({Role}));
			const FJsonDoc Fewer = PlaceTold(World.Admin, SalesPlace);
			CHECK_EQ(Listed(Fewer["groups"]) + " / " + Listed(Fewer["after"]) + " / " + Listed(Fewer["groups"][0]["after"]), std::string("Orders, Reporting / Orders, Reporting / Quotations, Customers"));
		});

		Run("studio dashboards: a group made here is offered by its entry, also while it is empty, and of what stands beside it dashboards alone", []
		{
			const FBoardWorld World;
			const FRentals Rentals = MakeRentals(World);
			CHECK_EQ(PlaceTold(World.Admin, Rentals.Root).dump(), FJsonDoc({{"place", Rentals.Root}, {"name", "Rentals"}, {"groups", FJsonDoc::array()}, {"after", FJsonDoc::array()}}).dump());
			ArrangeRentals(World, Rentals.App, {AllRentals(), Equipment()});
			const FJsonDoc InIt{{"entry", "studio_g"}};
			CHECK_EQ(PlaceTold(World.Admin, Rentals.Root)["groups"].dump(), FJsonDoc::array({FJsonDoc{{"at", InIt}, {"name", "Equipment"}, {"after", FJsonDoc::array()}}}).dump());
			const int64_t Dashboard = World.Shown(Standing(InGroup("studio_g"), Rentals.Root));
			const int64_t Beside = World.Shown(Standing(FJsonDoc::object(), Rentals.Root, "Beside"));
			const FJsonDoc Told = PlaceTold(World.Admin, Rentals.Root);
			CHECK_EQ(SaidIn(FBoardWorld::Of(World.Admin, "own_dashboards"))[0]["menu"].dump(), FJsonDoc(MenuOf(Dashboard)).dump()); // so that it is not offered itself
			CHECK_EQ(Told["groups"][0]["after"].dump(), FJsonDoc::array({FJsonDoc{{"at", {{"menu", MenuOf(Dashboard)}}}, {"name", "Figures"}}}).dump());
			CHECK_EQ(Told["after"].dump(), FJsonDoc::array({FJsonDoc{{"at", {{"menu", MenuOf(Beside)}}}, {"name", "Beside"}}}).dump());
		});
	}

	void AppsStudioDashboardTestsEach()
	{
		GroupTests();
		OrderTests();
		OfferTests();
		SayingTests();
		ComparingTests();
		FollowingTests();
		CopyTests();
		ReaderTests();
		TableTests();
		SumTests();
		EditorTests();
		MenuTests();
		LeavingTests();
	}
} // namespace

extern const FArea AppsStudioDashboardTests;
constinit const FArea AppsStudioDashboardTests("studio dashboards", {&AppTboard, &AppTboardFault}, AppsStudioDashboardTestsEach);
