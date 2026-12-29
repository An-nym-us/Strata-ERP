// Inventory's units of measure: the standard data, conversion with rounding and its refusal across categories, the
// constraints on units, who may read and change them, and the Units of measure setting that hides and shows them.
#include "worlds/StockWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"

#include <stock/Stock.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	using FValues = std::initializer_list<std::pair<std::string_view, FValue>>;

	// The login world with Inventory installed: Sal is an Inventory user, Nia has no Inventory role, and admin is an
	// Inventory administrator. The standard units are looked up by their data ids.
	struct FStockWorld : FLoginWorld
	{
		Server::FHeaders Admin{}, Clerk{}, Nobody{};
		st_id Units = 0, Dozens = 0, Kg = 0, G = 0, Lb = 0, M = 0, Cm = 0, H = 0, Min = 0, Day = 0, L = 0, Gal = 0, Weight = 0;

		FStockWorld() noexcept(false)
			: FLoginWorld(true, {"sale", "thide", "stock"})
		{
			AsSystem([&](FEnv& Env)
			{
				const st_id Role = Env.Ref("stock.group_stock_user").Id();
				Base::Write(Env["res.users"].Browse({Sal}), Env.Vals({{"group_ids", FValue::Ids(&Role, 1, ST_IDS_ADD)}}));
				Units = Env.Ref("stock.uom_units").Id();
				Dozens = Env.Ref("stock.uom_dozens").Id();
				Kg = Env.Ref("stock.uom_kg").Id();
				G = Env.Ref("stock.uom_g").Id();
				Lb = Env.Ref("stock.uom_lb").Id();
				M = Env.Ref("stock.uom_m").Id();
				Cm = Env.Ref("stock.uom_cm").Id();
				H = Env.Ref("stock.uom_h").Id();
				Min = Env.Ref("stock.uom_min").Id();
				Day = Env.Ref("stock.uom_day").Id();
				L = Env.Ref("stock.uom_l").Id();
				Gal = Env.Ref("stock.uom_gal").Id();
				Weight = Env.Ref("stock.uom_category_weight").Id();
				Env.Commit();
			});
			Admin = LogIn("admin", AdminPw);
			Clerk = LogIn("sal", SalPw);
			Nobody = LogIn("nia", NiaPw);
			CHECK(!Admin.empty() && !Clerk.empty() && !Nobody.empty());
		}
		FStockWorld(const FStockWorld&) = delete;
		FStockWorld& operator=(const FStockWorld&) = delete;
		FStockWorld(FStockWorld&&) = delete;
		FStockWorld& operator=(FStockWorld&&) = delete;
		~FStockWorld() = default;

		static st_id Make(const char* Model, FValues Values)
		{
			st_id Out = 0;
			AsSystem([&](FEnv& Env)
			{
				Out = Base::Create(Env[Model], Env.Vals(Values)).Id();
				Env.Commit();
			});
			return Out;
		}

		// What `From` says `Quantity` is in `To`.
		static double Convert(st_id From, st_id To, double Quantity, bool bRound = true)
		{
			double Out = 0;
			AsSystem([&](FEnv& Env)
			{ Out = Cast<FUnitOfMeasure>(Env["uom.uom"].Browse({From})).ComputeQuantity(Quantity, Env["uom.uom"].Browse({To}), bRound); });
			return Out;
		}

		static FRemote Save(const Server::FHeaders& Who, bool bOn)
		{
			return On(Who, "res.config.settings", "call/set_values", FJsonDoc{{"args", FJsonDoc::array({FJsonDoc{{"group_uom", bOn}}})}});
		}

		// The screens of a model as one user is sent them.
		static std::string Screen(const Server::FHeaders& Who, const char* Model, const char* Kind)
		{
			const FRemote Got = On(Who, Model, "get_views", FJsonDoc{{"views", FJsonDoc::array({FJsonDoc::array({false, Kind})})}});
			CHECK_EQ(Got.Status, 200);
			return Got.Body["views"][Kind].value("arch", std::string());
		}
	};

	// Whether Inventory > Configuration > Units of Measure is among the menus a user is sent.
	bool HasUnitMenu(const Server::FHeaders& Who)
	{
		return HasMenu(AskAs(Who, "GET", "/api/menus").Body, {"Inventory", "Configuration", "Units of Measure"});
	}

	void StandardDataTests()
	{
		Run("stock: the standard categories and units come with the app, each with its factor and rounding", []
		{
			const FStockWorld World;
			AsSystem([&](FEnv& Env)
			{
				const std::map<std::string, std::string> Kinds{{"Units", "count"}, {"Weight", "mass"}, {"Length", "length"}, {"Volume", "volume"}, {"Time", "time"}};
				const FRecordset Categories = Base::Search(Env["uom.category"], FDomain());
				CHECK_EQ(Categories.Num(), static_cast<uint32_t>(Kinds.size()));
				for (uint32_t At = 0; At < Categories.Num(); ++At)
				{
					const std::string Named(Categories[At].Get("name").AsStr());
					CHECK(Kinds.contains(Named) && Kinds.at(Named) == Categories[At].Get("kind").AsStr());
				}
				const std::vector<std::tuple<std::string, std::string, double>> Expected{
					{"Units", "Units", 1.0}, {"Dozens", "Units", 12.0}, {"kg", "Weight", 1.0}, {"g", "Weight", 0.001}, {"lb", "Weight", 0.45359237}, {"oz", "Weight", 0.028349523125}, {"t", "Weight", 1000.0}, {"m", "Length", 1.0}, {"cm", "Length", 0.01}, {"mm", "Length", 0.001}, {"km", "Length", 1000.0}, {"in", "Length", 0.0254}, {"ft", "Length", 0.3048}, {"L", "Volume", 1.0}, {"mL", "Volume", 0.001}, {"gal", "Volume", 3.785411784}, {"h", "Time", 1.0}, {"min", "Time", 1.0 / 60.0}, {"day", "Time", 24.0}};
				const FRecordset Units = Base::Search(Env["uom.uom"], FDomain());
				CHECK_EQ(Units.Num(), static_cast<uint32_t>(Expected.size()));
				for (const auto& [Name, Category, Factor] : Expected)
				{
					const FRecordset Found = Base::Search(Env["uom.uom"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = Name}});
					CHECK_EQ(Found.Num(), 1U);
					CHECK_EQ(std::string(Found.Related("category_id").Get("name").AsStr()), Category);
					CHECK_EQ(Found.Get("factor").AsFloat(), Factor);
					CHECK_EQ(Found.Get("rounding").AsFloat(), 0.01);
					CHECK(Found.Get("active").AsBool());
				}
			});
			const FRemote Seen = On(World.Clerk, "uom.uom", "search_read", FJsonDoc{{"fields", {"name", "category_id", "factor", "rounding", "active"}}});
			CHECK_EQ(Seen.Status, 200);
			CHECK_EQ(Seen.Body["records"].size(), size_t(19));
			CHECK(On(World.Clerk, "uom.category", "search_read", FJsonDoc{{"fields", {"name", "kind"}}}).Body.at("records").size() == 5);
		});
	}

	void ConversionTests()
	{
		Run("stock: a quantity converts both ways within a category, rounded to the target's step", []
		{
			const FStockWorld World;
			CHECK_EQ(FStockWorld::Convert(World.Dozens, World.Units, 2), 24.0);
			CHECK_EQ(FStockWorld::Convert(World.Units, World.Dozens, 24), 2.0);
			CHECK_EQ(FStockWorld::Convert(World.Kg, World.G, 1), 1000.0);
			CHECK_EQ(FStockWorld::Convert(World.G, World.Kg, 250), 0.25);
			CHECK_EQ(FStockWorld::Convert(World.Lb, World.Kg, 1), 0.45); // 0.45359237 kg, in steps of 0.01
			CHECK_EQ(FStockWorld::Convert(World.Kg, World.Lb, 1), 2.2);  // 2.20462... lb, in steps of 0.01
			CHECK_EQ(FStockWorld::Convert(World.M, World.Cm, 1), 100.0);
			CHECK_EQ(FStockWorld::Convert(World.Cm, World.M, 150), 1.5);
			CHECK_EQ(FStockWorld::Convert(World.H, World.Min, 1), 60.0);
			CHECK_EQ(FStockWorld::Convert(World.Min, World.H, 90), 1.5);
			CHECK_EQ(FStockWorld::Convert(World.Day, World.H, 1), 24.0);
			CHECK_EQ(FStockWorld::Convert(World.Gal, World.L, 1), 3.79);
			// Without rounding the exact ratio is returned.
			CHECK(std::fabs(FStockWorld::Convert(World.Lb, World.Kg, 1, false) - 0.45359237) < 1e-12);
			CHECK(std::fabs(FStockWorld::Convert(World.Kg, World.Lb, 1, false) - (1.0 / 0.45359237)) < 1e-12);
			// The target's rounding is the one used, and a target rounding of 0 keeps the exact value.
			const st_id Custom = FStockWorld::Make("uom.category", {{"name", "Batches"}, {"kind", "other"}});
			const st_id Exact = FStockWorld::Make("uom.uom", {{"name", "Exact"}, {"category_id", FValue::Ref(Custom)}, {"factor", 1.0}, {"rounding", 0.0}});
			const st_id Half = FStockWorld::Make("uom.uom", {{"name", "Half"}, {"category_id", FValue::Ref(Custom)}, {"factor", 1.0}, {"rounding", 0.5}});
			const st_id Whole = FStockWorld::Make("uom.uom", {{"name", "Whole"}, {"category_id", FValue::Ref(Custom)}, {"factor", 2.0}, {"rounding", 0.01}});
			CHECK_EQ(FStockWorld::Convert(Whole, Half, 1.3), 2.5);  // 2.6 Half, rounded to steps of 0.5
			CHECK_EQ(FStockWorld::Convert(Whole, Exact, 1.3), 2.6); // target rounding 0: no step
			CHECK_EQ(FStockWorld::Convert(Whole, Half, 1.3, false), 2.6);
			CHECK_EQ(FStockWorld::Convert(Half, Half, 1.2), 1.0); // the same unit rounds to its own step
			CHECK_EQ(FStockWorld::Convert(Half, Whole, 1.0), 0.5);
		});

		Run("stock: conversion across categories is refused, naming both units and categories", []
		{
			const FStockWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Kg = Env["uom.uom"].Browse({World.Kg});
				const FRecordset Metre = Env["uom.uom"].Browse({World.M});
				CHECK_ERROR("kg (Weight) and m (Length) are not units of the same category", Cast<FUnitOfMeasure>(Kg).ComputeQuantity(1.0, Metre, true));
				CHECK_ERROR("m (Length) and kg (Weight) are not units of the same category", Cast<FUnitOfMeasure>(Metre).ComputeQuantity(1.0, Kg, true));
				CHECK_ERROR("Choose a unit of measure to convert to", Cast<FUnitOfMeasure>(Kg).ComputeQuantity(1.0, FRecordset(), true));
			});
		});
	}

	void ConstraintTests()
	{
		Run("stock: a unit needs its category, a positive factor and a rounding step that is not negative", []
		{
			const FStockWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Units = Env["uom.uom"];
				CHECK_ERROR("factor must be greater than zero", Env.Atomic([&]
				{ Base::Create(Units, Env.Vals({{"name", "Nothing"}, {"category_id", FValue::Ref(World.Units)}, {"factor", 0.0}})); }));
				CHECK_ERROR("factor must be greater than zero", Env.Atomic([&]
				{ Base::Create(Units, Env.Vals({{"name", "Negative"}, {"category_id", FValue::Ref(World.Units)}, {"factor", -2.0}})); }));
				CHECK_ERROR("rounding step cannot be negative", Env.Atomic([&]
				{ Base::Create(Units, Env.Vals({{"name", "Negative step"}, {"category_id", FValue::Ref(World.Units)}, {"factor", 1.0}, {"rounding", -0.01}})); }));
				CHECK_ERROR("is required", Env.Atomic([&]
				{ Base::Create(Units, Env.Vals({{"name", "No category"}, {"factor", 1.0}})); }));
				// A rounding of 0 is a unit counted exactly, not rounded; active is true unless said otherwise.
				const st_id Exact = Base::Create(Units, Env.Vals({{"name", "Exact"}, {"category_id", FValue::Ref(World.Units)}, {"factor", 1.0}, {"rounding", 0.0}, {"active", false}})).Id();
				const FRecordset Stored = Units.Browse({Exact});
				CHECK_EQ(Stored.Get("rounding").AsFloat(), 0.0);
				CHECK_EQ(Stored.Get("factor").AsFloat(), 1.0);
				CHECK(!Stored.Get("active").AsBool());
				CHECK(Base::Search(Units, FDomain{{"id", ST_EQ, Exact}}).IsEmpty());                 // archived: not in the usual list
				CHECK(!Base::Search(Units, FDomain{{"id", ST_EQ, Exact}}.WithArchived()).IsEmpty()); // still there
				// Checks hold on a change too, and a category that still has units cannot be deleted.
				CHECK_ERROR("factor must be greater than zero", Env.Atomic([&]
				{ Base::Write(Units.Browse({World.Kg}), Env.Vals({{"factor", 0.0}})); }));
				CHECK_ERROR("rounding step cannot be negative", Env.Atomic([&]
				{ Base::Write(Units.Browse({World.Kg}), Env.Vals({{"rounding", -1.0}})); }));
				CHECK_EQ(Units.Browse({World.Kg}).Get("factor").AsFloat(), 1.0);
				CHECK_ERROR("", Env.Atomic([&]
				{ Base::Unlink(Env["uom.category"].Browse({World.Weight})); }));
			});
		});
	}

	void AccessTests()
	{
		Run("stock: every Inventory user reads units, and only an Inventory administrator changes them", []
		{
			const FStockWorld World;
			const FRemote UnitsSeen = On(World.Clerk, "uom.uom", "search_read", FJsonDoc{{"fields", {"name", "factor"}}});
			const FRemote CategoriesSeen = On(World.Clerk, "uom.category", "search_read", FJsonDoc{{"fields", {"name", "kind"}}});
			CHECK(UnitsSeen.Status == 200 && UnitsSeen.Body["records"].size() == 19 && CategoriesSeen.Status == 200 && CategoriesSeen.Body["records"].size() == 5);
			for (const char* Model : {"uom.uom", "uom.category"})
			{
				const st_id One = std::string_view(Model) == "uom.uom" ? World.Kg : World.Weight;
				CHECK_EQ(On(World.Clerk, Model, "write", ParseJsonWithIds(R"({"ids": [#], "values": {"name": "Mine"}})", {One})).Status, 403);
				CHECK_EQ(On(World.Clerk, Model, "create", FJsonDoc{{"values", {{"name", "Mine"}}}}).Status, 403);
				CHECK_EQ(On(World.Clerk, Model, "unlink", ParseJsonWithIds(R"({"ids": [#]})", {One})).Status, 403);
				CHECK_EQ(On(World.Nobody, Model, "search").Status, 404);
			}
			// An Inventory administrator makes a category and a unit, changes them and deletes them.
			const FRemote MadeCategory = On(World.Admin, "uom.category", "create", FJsonDoc{{"values", {{"name", "Boxes"}, {"kind", "other"}}}});
			CHECK_EQ(MadeCategory.Status, 200);
			const st_id Category = MadeCategory.Body["id"].get<st_id>();
			const FRemote MadeUnit = On(World.Admin, "uom.uom", "create", FJsonDoc{{"values", {{"name", "Box"}, {"category_id", Category}, {"factor", 12.0}, {"rounding", 0.5}}}});
			CHECK_EQ(MadeUnit.Status, 200);
			const st_id Unit = MadeUnit.Body["id"].get<st_id>();
			CHECK_EQ(On(World.Admin, "uom.uom", "write", ParseJsonWithIds(R"({"ids": [#], "values": {"rounding": 0.25}})", {Unit})).Status, 200);
			CHECK_EQ(On(World.Admin, "uom.category", "write", ParseJsonWithIds(R"({"ids": [#], "values": {"name": "Cartons"}})", {Category})).Status, 200);
			CHECK_EQ(On(World.Clerk, "uom.uom", "read", ParseJsonWithIds(R"({"ids": [#], "fields": ["name", "rounding"]})", {Unit})).Body.at("records").at(0).at("rounding"), 0.25);
			CHECK_EQ(On(World.Admin, "uom.uom", "unlink", ParseJsonWithIds(R"({"ids": [#]})", {Unit})).Status, 200);
			CHECK_EQ(On(World.Admin, "uom.category", "unlink", ParseJsonWithIds(R"({"ids": [#]})", {Category})).Status, 200);
			CHECK_EQ(On(World.Admin, "uom.uom", "read", ParseJsonWithIds(R"({"ids": [#], "fields": ["name"]})", {Unit})).Status, 404);
		});
	}

	void SettingTests()
	{
		Run("stock: Units of measure is off by default, hides its menus and screens, and shows them to Inventory users when on", []
		{
			const FStockWorld World;
			CHECK(!HasUnitMenu(World.Admin) && !HasUnitMenu(World.Clerk) && !HasUnitMenu(World.Nobody));
			for (const auto& [Who, Model] : std::vector<std::pair<const Server::FHeaders*, const char*>>{{&World.Admin, "uom.uom"}, {&World.Clerk, "uom.uom"}, {&World.Admin, "uom.category"}, {&World.Clerk, "uom.category"}})
			{
				CHECK(!Has(FStockWorld::Screen(*Who, Model, "list"), "<field"));
				CHECK(!Has(FStockWorld::Screen(*Who, Model, "form"), "<field"));
			}
			const FRemote Shown = On(World.Admin, "res.config.settings", "default_get");
			CHECK(Shown.Status == 200 && Shown.Body["values"]["group_uom"] == false);
			CHECK(FStockWorld::Save(World.Clerk, true).Status >= 400); // only whoever may change settings
			// Save after the row is missing as well: the first value made for the setting brings the role in step too.
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Base::Search(Env["ir.setting"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "group_uom"}}));
				Env.Commit();
			});
			CHECK_EQ(FStockWorld::Save(World.Admin, true).Status, 200);
			CHECK(On(World.Admin, "res.config.settings", "default_get").Body.at("values").at("group_uom") == true);
			CHECK(HasUnitMenu(World.Admin) && HasUnitMenu(World.Clerk));
			CHECK(!HasUnitMenu(World.Nobody));
			// The unit screens are sent with their fields now; the group rules them, not the client.
			CHECK(Has(FStockWorld::Screen(World.Clerk, "uom.uom", "list"), "name=\"category_id\"") && Has(FStockWorld::Screen(World.Clerk, "uom.uom", "list"), "name=\"factor\""));
			CHECK(Has(FStockWorld::Screen(World.Clerk, "uom.uom", "form"), "<sheet") && Has(FStockWorld::Screen(World.Clerk, "uom.uom", "form"), "name=\"rounding\""));
			CHECK(Has(FStockWorld::Screen(World.Clerk, "uom.category", "list"), "name=\"kind\"") && Has(FStockWorld::Screen(World.Clerk, "uom.category", "form"), "name=\"uom_ids\""));
			CHECK(Has(FStockWorld::Screen(World.Admin, "res.config.settings", "form"), "name=\"group_uom\""));
			// A person given Inventory after the setting is on sees the menu too.
			st_id Newcomer = 0;
			AsSystem([&](FEnv& Env)
			{
				const st_id Role = Env.Ref("stock.group_stock_user").Id();
				Newcomer = Base::Create(Env["res.users"], Env.Vals({{"name", "Newcomer"}, {"login", "newcomer"}, {"password", "newcomer's password"}, {"group_ids", FValue::Ids({Role})}, {"company_id", FValue::Ref(World.Company)}, {"company_ids", FValue::Ids({World.Company})}})).Id();
				Env.Commit();
			});
			const Server::FHeaders Arrived = LogIn("newcomer", "newcomer's password");
			CHECK(!Arrived.empty() && HasUnitMenu(Arrived));
			// Off again: no role, no menu and no fields in the screens.
			CHECK_EQ(FStockWorld::Save(World.Admin, false).Status, 200);
			CHECK(!HasUnitMenu(World.Admin) && !HasUnitMenu(World.Clerk) && !HasUnitMenu(Arrived));
			CHECK(!Has(FStockWorld::Screen(World.Clerk, "uom.uom", "list"), "<field"));
			CHECK(!Has(FStockWorld::Screen(World.Clerk, "uom.uom", "form"), "<field"));
			CHECK(!Has(FStockWorld::Screen(World.Clerk, "uom.category", "list"), "<field"));
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Implied = Env.Ref("stock.group_stock_user").Related("implied_ids");
				CHECK(!Implied.Contains(Env.Ref("stock.group_uom").Id()));
			});
		});
	}

	void AppsStockUomTestsEach()
	{
		StandardDataTests();
		ConversionTests();
		ConstraintTests();
		AccessTests();
		SettingTests();
	}
} // namespace

extern const FArea AppsStockUomTests;
constinit const FArea AppsStockUomTests("stock", {}, AppsStockUomTestsEach);
