// Inventory's places and ways stock moves: complete location names, the location tree and child_of, loops, the fixed
// locations, warehouse uniqueness, who may read and change what, route deletion, required rule links, and the Storage
// Locations setting with its screens and menus.
#include "worlds/StockWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	bool HasId(const FJsonDoc& Ids, st_id Id)
	{
		return std::ranges::any_of(Ids, [Id](const FJsonDoc& Each)
		{ return Each.get<st_id>() == Id; });
	}

	void LocationNameTests()
	{
		Run("stock: a location's complete name follows a parent rename two levels up and a move under another parent", []
		{
			const FLocationWorld World;
			const st_id Top = FLocationWorld::MakeLocation(World.AsAdmin, "Warehouse Area");
			const st_id Middle = FLocationWorld::MakeLocation(World.AsAdmin, "Aisle", Top);
			const st_id Leaf = FLocationWorld::MakeLocation(World.AsAdmin, "Shelf", Middle);
			CHECK_EQ(FLocationWorld::CompleteName(World.AsAdmin, Top), "Warehouse Area");
			CHECK_EQ(FLocationWorld::CompleteName(World.AsAdmin, Middle), "Warehouse Area/Aisle");
			CHECK_EQ(FLocationWorld::CompleteName(World.AsAdmin, Leaf), "Warehouse Area/Aisle/Shelf");

			// Renaming the top changes every name below it; writing the same name again leaves them as they are.
			CHECK_EQ(On(World.AsAdmin, "stock.location", "write", FJsonDoc{{"ids", {Top}}, {"values", {{"name", "Depot"}}}}).Status, 200);
			CHECK_EQ(FLocationWorld::CompleteName(World.AsAdmin, Middle), "Depot/Aisle");
			CHECK_EQ(FLocationWorld::CompleteName(World.AsAdmin, Leaf), "Depot/Aisle/Shelf");
			CHECK_EQ(On(World.AsAdmin, "stock.location", "write", FJsonDoc{{"ids", {Top}}, {"values", {{"name", "Depot"}}}}).Status, 200);
			CHECK_EQ(FLocationWorld::CompleteName(World.AsAdmin, Leaf), "Depot/Aisle/Shelf");

			// Moving the middle location under another parent changes the leaf below it too.
			const st_id Other = FLocationWorld::MakeLocation(World.AsAdmin, "Overflow");
			CHECK_EQ(On(World.AsAdmin, "stock.location", "write", FJsonDoc{{"ids", {Middle}}, {"values", {{"location_id", Other}}}}).Status, 200);
			CHECK_EQ(FLocationWorld::CompleteName(World.AsAdmin, Middle), "Overflow/Aisle");
			CHECK_EQ(FLocationWorld::CompleteName(World.AsAdmin, Leaf), "Overflow/Aisle/Shelf");
			CHECK_EQ(On(World.AsAdmin, "stock.location", "read", FJsonDoc{{"ids", {Leaf}}, {"fields", {"complete_name"}}}).Body.at("records").at(0).at("complete_name").get<std::string>(), "Overflow/Aisle/Shelf");
		});
	}

	void ViewNameTests()
	{
		Run("stock: a location is called by its way from the nearest view above it, and an upgrade gives old names their new form", []
		{
			const FLocationWorld World;
			const st_id Top = FLocationWorld::MakeLocation(World.AsAdmin, "Site");
			const st_id House = FLocationWorld::MakeLocation(World.AsAdmin, "House", Top);
			const st_id Room = FLocationWorld::MakeLocation(World.AsAdmin, "Room", House);
			CHECK_EQ(FLocationWorld::CompleteName(World.AsAdmin, Room), "Site/House/Room");
			CHECK_EQ(On(World.AsAdmin, "stock.location", "write", FJsonDoc{{"ids", {House}}, {"values", {{"usage", "view"}}}}).Status, 200);
			CHECK_EQ(FLocationWorld::CompleteName(World.AsAdmin, House), "House");
			CHECK_EQ(FLocationWorld::CompleteName(World.AsAdmin, Room), "House/Room");
			PutRaw("stock_location", Room, "complete_name", FValue("Site / House / Room"));
			PutRaw("stock_location", Room, "active", FValue(false)); // an archived one is named too
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Places = Env["stock.location"];
				CHECK_EQ(std::string(Places.Browse({Room}).Get("complete_name").AsStr()), "Site / House / Room");
				Places.CallDynamic("_name_anew");
				CHECK_EQ(std::string(Places.Browse({Room}).Get("complete_name").AsStr()), "House/Room");
			});
		});
	}

	void LocationTreeTests()
	{
		Run("stock: child_of a warehouse's view location finds the locations below and no others", []
		{
			const FLocationWorld World;
			const st_id Warehouse = FLocationWorld::Make("stock.warehouse", {{"name", "North Warehouse"}, {"code", "NORTH"}});
			const st_id View = FLocationWorld::MakeLocation(World.AsAdmin, "Warehouse View");
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["stock.location"].Browse({View}), Env.Vals({{"usage", "view"}}));
				Base::Write(Env["stock.warehouse"].Browse({Warehouse}), Env.Vals({{"view_location_id", FValue::Ref(View)}}));
				Env.Commit();
			});
			const FRemote WhSeen = On(World.AsAdmin, "stock.warehouse", "read", FJsonDoc{{"ids", {Warehouse}}, {"fields", {"view_location_id"}}});
			CHECK_EQ(WhSeen.Status, 200);
			CHECK_EQ(WhSeen.Body["records"][0]["view_location_id"]["id"].get<st_id>(), View);
			const st_id Stock = FLocationWorld::MakeLocation(World.AsAdmin, "WH/Stock", View);
			const st_id Input = FLocationWorld::MakeLocation(World.AsAdmin, "WH/Input", View);
			const st_id Shelf = FLocationWorld::MakeLocation(World.AsAdmin, "WH/Stock/Shelf", Stock);
			const st_id Elsewhere = FLocationWorld::MakeLocation(World.AsAdmin, "Elsewhere");
			const FRemote Below = On(World.AsAdmin, "stock.location", "search", ParseJsonWithIds(R"({"domain": [["id", "child_of", #]], "fields": ["complete_name"]})", {View}));
			CHECK_EQ(Below.Status, 200);
			CHECK_EQ(Below.Body["ids"].size(), size_t(4));
			CHECK(HasId(Below.Body["ids"], View) && HasId(Below.Body["ids"], Stock) && HasId(Below.Body["ids"], Input) && HasId(Below.Body["ids"], Shelf));
			CHECK(!HasId(Below.Body["ids"], Elsewhere));
			const FRemote ElsewhereBelow = On(World.AsAdmin, "stock.location", "search", ParseJsonWithIds(R"({"domain": [["id", "child_of", #]]})", {Elsewhere}));
			CHECK_EQ(ElsewhereBelow.Status, 200);
			CHECK_EQ(ElsewhereBelow.Body["ids"].size(), size_t(1));
			CHECK(HasId(ElsewhereBelow.Body["ids"], Elsewhere));
		});
	}

	void LocationLoopTests()
	{
		Run("stock: a location may not be its own ancestor, and the framework refuses the loop", []
		{
			const FLocationWorld World;
			const st_id Top = FLocationWorld::MakeLocation(World.AsAdmin, "Loop top");
			const st_id Middle = FLocationWorld::MakeLocation(World.AsAdmin, "Loop middle", Top);
			const st_id Leaf = FLocationWorld::MakeLocation(World.AsAdmin, "Loop leaf", Middle);
			for (const st_id Ancestor : {Top, Middle})
			{
				const FRemote Refused = On(World.AsAdmin, "stock.location", "write", FJsonDoc{{"ids", {Top}}, {"values", {{"location_id", Ancestor}}}});
				CHECK_EQ(Refused.Status, 422);
				CHECK(Has(Refused.Body.dump(), "cannot be put below itself"));
			}
			const FRemote Upward = On(World.AsAdmin, "stock.location", "write", FJsonDoc{{"ids", {Top}}, {"values", {{"location_id", Leaf}}}});
			CHECK_EQ(Upward.Status, 422);
			CHECK(Has(Upward.Body.dump(), "cannot be put below itself"));
			CHECK(On(World.AsAdmin, "stock.location", "read", FJsonDoc{{"ids", {Top}}, {"fields", {"location_id"}}}).Body.at("records").at(0).at("location_id").is_null());
			CHECK_EQ(FLocationWorld::CompleteName(World.AsAdmin, Leaf), "Loop top/Loop middle/Loop leaf");
		});
	}

	void FixedLocationTests()
	{
		Run("stock: the fixed locations are there with their xml ids, usages and parents", []
		{
			const FLocationWorld World;
			AsSystem([&](FEnv& Env)
			{
				const auto Check = [&](const char* XmlId, const char* Name, const char* Usage, const char* Parent)
				{
					const FRecordset Place = Env.Ref(std::string("stock.") + XmlId);
					CHECK(!Place.IsEmpty());
					CHECK_EQ(std::string(Place.Get("name").AsStr()), Name);
					CHECK_EQ(std::string(Place.Get("usage").AsStr()), Usage);
					CHECK(Place.Related("company_id").IsEmpty());
					CHECK_EQ(Place.Related("location_id").IsEmpty(), Parent == nullptr);
					if (Parent)
					{
						CHECK_EQ(Place.Related("location_id").Id(), Env.Ref(std::string("stock.") + Parent).Id());
					}
				};
				Check("stock_location_locations", "Physical Locations", "view", nullptr);
				Check("stock_location_locations_partner", "Partners", "view", nullptr);
				Check("stock_location_suppliers", "Vendors", "supplier", "stock_location_locations_partner");
				Check("stock_location_customers", "Customers", "customer", "stock_location_locations_partner");
				Check("stock_location_locations_virtual", "Virtual Locations", "view", nullptr);
				Check("stock_location_inventory", "Inventory adjustment", "inventory", "stock_location_locations_virtual");
				Check("location_production", "Production", "production", "stock_location_locations_virtual");
				Check("stock_location_inter_company", "Inter-company transit", "transit", "stock_location_locations_virtual");
				// These eight are every company's; besides, each of the two companies has its own for losses and for scrap, and its warehouse's: the view and the stock in use.
				const FRecordset Places = Env["stock.location"];
				CHECK_EQ(Base::Search(Places, FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue()}}).Num(), 8U);
				CHECK_EQ(Base::Search(Places, FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Company)}}).Num(), 4U);
				CHECK_EQ(Base::Search(Places, FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.South)}}).Num(), 4U);
				CHECK_EQ(Base::Search(Places, FDomain()).Num(), 16U);
				CHECK_EQ(std::string(Env.Ref("stock.stock_location_customers").Get("complete_name").AsStr()), "Partners/Customers");
				CHECK_EQ(std::string(Env.Ref("stock.location_production").Get("complete_name").AsStr()), "Virtual Locations/Production");
				CHECK_ERROR("The inventory frequency cannot be negative.", Env.Atomic([&]
				{ Base::Create(Env["stock.location"], Env.Vals({{"name", "Negative count"}, {"cyclic_inventory_frequency", -1}})); }));
				const st_id Never = Base::Create(Env["stock.location"], Env.Vals({{"name", "Never counted"}, {"cyclic_inventory_frequency", 0}})).Id();
				CHECK_EQ(Env["stock.location"].Browse({Never}).Get("cyclic_inventory_frequency").AsInt(), int64_t(0));
			});
			const FRemote Seen = On(World.AsClerk, "stock.location", "search_read", FJsonDoc{{"fields", {"name", "usage", "company_id"}}});
			CHECK_EQ(Seen.Status, 200);
			CHECK_EQ(Seen.Body["records"].size(), size_t(12)); // every company's, and those of the clerk's own
			for (const FJsonDoc& Place : Seen.Body["records"])
			{
				CHECK(Place["company_id"].is_null() || Place["company_id"]["id"] == World.Company);
			}
		});
	}

	void WarehouseUniqueTests()
	{
		Run("stock: warehouse name and code are unique per company but may repeat in another company", []
		{
			const FLocationWorld World;
			const FRemote First = On(World.AsAdmin, "stock.warehouse", "create", FJsonDoc{{"values", {{"name", "North"}, {"code", "NORTH"}}}});
			CHECK_EQ(First.Status, 200);
			const st_id North = First.Body["id"].get<st_id>();
			const FRemote Seen = On(World.AsAdmin, "stock.warehouse", "read", FJsonDoc{{"ids", {North}}, {"fields", {"name", "code", "company_id", "sequence", "active", "reception_steps", "delivery_steps", "partner_id"}}});
			CHECK_EQ(Seen.Status, 200);
			const FJsonDoc& Plain = Seen.Body["records"][0];
			CHECK(Plain["name"] == "North" && Plain["code"] == "NORTH" && Plain["company_id"]["id"] == World.Company);
			CHECK(Plain["sequence"] == 10 && Plain["active"] == true && Plain["partner_id"].is_null());
			CHECK(Plain["reception_steps"] == "one_step" && Plain["delivery_steps"] == "ship_only");
			// A warehouse made without a short name takes the next free one: the company has one from the start.
			const FRemote Defaulted = On(World.AsAdmin, "stock.warehouse", "create", FJsonDoc{{"values", {{"name", "Defaulted"}}}});
			CHECK_EQ(Defaulted.Status, 200);
			CHECK(On(World.AsAdmin, "stock.warehouse", "read", FJsonDoc{{"ids", {Defaulted.Body["id"]}}, {"fields", {"code"}}}).Body.at("records").at(0).at("code") == "WH002");
			const FRemote DefaultedAgain = On(World.AsAdmin, "stock.warehouse", "create", FJsonDoc{{"values", {{"name", "Defaulted Again"}}}});
			CHECK_EQ(DefaultedAgain.Status, 200);
			CHECK(On(World.AsAdmin, "stock.warehouse", "read", FJsonDoc{{"ids", {DefaultedAgain.Body["id"]}}, {"fields", {"code"}}}).Body.at("records").at(0).at("code") == "WH003");
			// An archived warehouse keeps its short name; a default skips past it.
			const FRemote Archived = On(World.AsAdmin, "stock.warehouse", "create", FJsonDoc{{"values", {{"name", "Archived code"}, {"code", "WH004"}}}});
			CHECK_EQ(Archived.Status, 200);
			CHECK_EQ(On(World.AsAdmin, "stock.warehouse", "write", FJsonDoc{{"ids", {Archived.Body["id"]}}, {"values", {{"active", false}}}}).Status, 200);
			const FRemote AfterArchive = On(World.AsAdmin, "stock.warehouse", "create", FJsonDoc{{"values", {{"name", "Defaulted After Archive"}}}});
			CHECK_EQ(AfterArchive.Status, 200);
			CHECK(On(World.AsAdmin, "stock.warehouse", "read", FJsonDoc{{"ids", {AfterArchive.Body["id"]}}, {"fields", {"code"}}}).Body.at("records").at(0).at("code") == "WH005");
			// The next default in another company goes on after its own first one.
			st_id SouthDefault = 0;
			AsSystem([&](FEnv& Env)
			{
				const FContextScope InSouth = Env.WithCompany(Env["res.company"].Browse({World.South}));
				SouthDefault = Base::Create(Env["stock.warehouse"], Env.Vals({{"name", "South defaulted"}, {"company_id", FValue::Ref(World.South)}})).Id();
				Env.Commit();
			});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Made = Env["stock.warehouse"].Browse({SouthDefault});
				CHECK_EQ(std::string(Made.Get("code").AsStr()), "WH002");
				CHECK_EQ(Made.Related("company_id").Id(), World.South);
			});
			const FRemote Fifth = On(World.AsAdmin, "stock.warehouse", "create", FJsonDoc{{"values", {{"name", "Defaulted Fifth"}}}});
			CHECK_EQ(Fifth.Status, 200);
			CHECK(On(World.AsAdmin, "stock.warehouse", "read", FJsonDoc{{"ids", {Fifth.Body["id"]}}, {"fields", {"code"}}}).Body.at("records").at(0).at("code") == "WH006");

			// A warehouse longer than five code characters keeps only the first five.
			const FRemote Cut = On(World.AsAdmin, "stock.warehouse", "create", FJsonDoc{{"values", {{"name", "South warehouse"}, {"code", "ABCDEFGH"}}}});
			CHECK_EQ(Cut.Status, 200);
			CHECK(On(World.AsAdmin, "stock.warehouse", "read", FJsonDoc{{"ids", {Cut.Body["id"]}}, {"fields", {"code"}}}).Body.at("records").at(0).at("code") == "ABCDE");

			const FRemote SameName = On(World.AsAdmin, "stock.warehouse", "create", FJsonDoc{{"values", {{"name", "North"}, {"code", "OTHER"}}}});
			CHECK_EQ(SameName.Status, 422);
			CHECK(Has(SameName.Body.dump(), "Another warehouse of this company has this name already."));
			const FRemote SameCode = On(World.AsAdmin, "stock.warehouse", "create", FJsonDoc{{"values", {{"name", "Other"}, {"code", "NORTH"}}}});
			CHECK_EQ(SameCode.Status, 422);
			CHECK(Has(SameCode.Body.dump(), "Another warehouse of this company has this short name already."));
			// With several companies on, the administrator works in South too (the world), and says so: a warehouse is made
			// only in a company the user works in.
			MultiCompany(true);
			st_id Main = 0;
			AsSystem([&](FEnv& Env)
			{ Main = Env.Ref("base.main_company").Id(); });
			const FJsonDoc BothCompanies = {{"allowed_company_ids", {Main, World.South}}};
			const FRemote OtherCompany = On(World.AsAdmin, "stock.warehouse", "create", FJsonDoc{{"values", {{"name", "North"}, {"code", "NORTH"}, {"company_id", World.South}}}, {"context", BothCompanies}});
			CHECK_EQ(OtherCompany.Status, 200);
			CHECK(OtherCompany.Body["id"].get<st_id>() != North);
			CHECK(On(World.AsAdmin, "stock.warehouse", "read", FJsonDoc{{"ids", {OtherCompany.Body["id"]}}, {"fields", {"company_id"}}, {"context", BothCompanies}}).Body.at("records").at(0).at("company_id").at("id") == World.South);
			// Without South among the companies it works in now, the same request is refused.
			CHECK_EQ(On(World.AsAdmin, "stock.warehouse", "create", FJsonDoc{{"values", {{"name", "Third"}, {"code", "THIRD"}, {"company_id", World.South}}}}).Status, 403);
		});
	}

	void LocationAccessTests()
	{
		Run("stock: a stock user may read locations and not change them, a stock administrator may", []
		{
			const FLocationWorld World;
			const st_id Place = FLocationWorld::Make("stock.location", {{"name", "Read only place"}});
			CHECK_EQ(On(World.AsClerk, "stock.location", "read", FJsonDoc{{"ids", {Place}}, {"fields", {"name", "complete_name", "usage"}}}).Status, 200);
			CHECK_EQ(On(World.AsClerk, "stock.location", "search", FJsonDoc::object()).Status, 200);
			CHECK_EQ(On(World.AsClerk, "stock.location", "write", FJsonDoc{{"ids", {Place}}, {"values", {{"name", "Changed by a clerk"}}}}).Status, 403);
			CHECK_EQ(On(World.AsClerk, "stock.location", "create", FJsonDoc{{"values", {{"name", "Mine"}}}}).Status, 403);
			CHECK_EQ(On(World.AsClerk, "stock.location", "unlink", FJsonDoc{{"ids", {Place}}}).Status, 403);
			CHECK_EQ(On(World.AsAdmin, "stock.location", "write", FJsonDoc{{"ids", {Place}}, {"values", {{"name", "Changed by an administrator"}}}}).Status, 200);
			const FRemote Made = On(World.AsAdmin, "stock.location", "create", FJsonDoc{{"values", {{"name", "Made by an administrator"}, {"usage", "internal"}}}});
			CHECK_EQ(Made.Status, 200);
			CHECK_EQ(On(World.AsAdmin, "stock.location", "unlink", FJsonDoc{{"ids", {Made.Body["id"]}}}).Status, 200);
			// A plain internal user reads locations, warehouses and routes too, and changes none of them.
			const st_id Warehouse = FLocationWorld::Make("stock.warehouse", {{"name", "Plain Warehouse"}, {"code", "PLAIN"}});
			const st_id Route = FLocationWorld::Make("stock.route", {{"name", "Plain Route"}});
			CHECK_EQ(On(World.AsNobody, "stock.location", "search", FJsonDoc::object()).Status, 200);
			CHECK_EQ(On(World.AsNobody, "stock.warehouse", "read", FJsonDoc{{"ids", {Warehouse}}, {"fields", {"name", "code"}}}).Status, 200);
			CHECK_EQ(On(World.AsNobody, "stock.route", "read", FJsonDoc{{"ids", {Route}}, {"fields", {"name"}}}).Status, 200);
			CHECK_EQ(On(World.AsNobody, "stock.location", "write", FJsonDoc{{"ids", {Place}}, {"values", {{"name", "Not allowed"}}}}).Status, 403);
			CHECK_EQ(On(World.AsNobody, "stock.warehouse", "write", FJsonDoc{{"ids", {Warehouse}}, {"values", {{"name", "Not allowed"}}}}).Status, 403);
			CHECK_EQ(On(World.AsNobody, "stock.route", "write", FJsonDoc{{"ids", {Route}}, {"values", {{"name", "Not allowed"}}}}).Status, 403);
			CHECK_EQ(On(World.AsAdmin, "stock.location", "unlink", FJsonDoc{{"ids", {Place}}}).Status, 200);
			// Locations have record rules: a record that is gone is out of reach like a hidden one (EnvRead.cpp, KeepReadable).
			CHECK_EQ(On(World.AsAdmin, "stock.location", "read", FJsonDoc{{"ids", {Place}}, {"fields", {"name"}}}).Status, 403);
			AsSystem([&](FEnv& Env)
			{ CHECK(Env["stock.location"].Browse({Place}).Exists().IsEmpty()); });
		});
	}

	void PickingTypeAndRuleAccessTests()
	{
		Run("stock: a user without Inventory cannot read operation types or rules", []
		{
			const FLocationWorld World;
			const st_id Source = FLocationWorld::Make("stock.location", {{"name", "Rule source"}});
			const st_id Destination = FLocationWorld::Make("stock.location", {{"name", "Rule destination"}});
			const st_id Type = FLocationWorld::Make("stock.picking.type", {{"name", "Receipts"}, {"code", "incoming"}, {"sequence_code", "IN"}});
			const st_id Route = FLocationWorld::Make("stock.route", {{"name", "Receipt route"}});
			const st_id Rule = FLocationWorld::Make("stock.rule", {{"name", "Receive at the door"}, {"action", "pull"}, {"location_src_id", FValue::Ref(Source)}, {"location_dest_id", FValue::Ref(Destination)}, {"route_id", FValue::Ref(Route)}, {"picking_type_id", FValue::Ref(Type)}});
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Env["stock.picking.type"].Browse({Type}).Get("company_id").AsInt(), int64_t(World.Company));
				CHECK_EQ(Env["stock.picking.type"].Browse({Type}).Get("active").AsBool(), true);
				CHECK_EQ(Env["stock.picking.type"].Browse({Type}).Get("reservation_method").AsStr(), std::string_view("at_confirm"));
				CHECK_EQ(Env["stock.picking.type"].Browse({Type}).Get("move_type").AsStr(), std::string_view("direct"));
				CHECK_EQ(Env["stock.picking.type"].Browse({Type}).Get("create_backorder").AsStr(), std::string_view("ask"));
				CHECK_EQ(Env["stock.rule"].Browse({Rule}).Get("procure_method").AsStr(), std::string_view("make_to_stock"));
				CHECK_EQ(Env["stock.rule"].Browse({Rule}).Get("auto").AsStr(), std::string_view("manual"));
				CHECK_EQ(Env["stock.rule"].Browse({Rule}).Get("active").AsBool(), true);
			});
			for (const char* Model : {"stock.picking.type", "stock.rule"})
			{
				const st_id One = std::string_view(Model) == "stock.picking.type" ? Type : Rule;
				const FRemote PlainRead = On(World.AsNobody, Model, "read", FJsonDoc{{"ids", {One}}, {"fields", {"name"}}});
				CHECK_EQ(PlainRead.Status, 404);
				CHECK_EQ(On(World.AsNobody, Model, "search", FJsonDoc::object()).Status, 404);
				CHECK_EQ(On(World.AsNobody, Model, "create", FJsonDoc{{"values", {{"name", "Mine"}}}}).Status, 404);
				CHECK_EQ(On(World.AsNobody, Model, "write", FJsonDoc{{"ids", {One}}, {"values", {{"name", "Mine"}}}}).Status, 404);
				CHECK_EQ(On(World.AsNobody, Model, "unlink", FJsonDoc{{"ids", {One}}}).Status, 404);
				// An Inventory user reads both, and only an administrator changes them.
				CHECK_EQ(On(World.AsClerk, Model, "read", FJsonDoc{{"ids", {One}}, {"fields", {"name"}}}).Status, 200);
				CHECK_EQ(On(World.AsClerk, Model, "write", FJsonDoc{{"ids", {One}}, {"values", {{"name", "Changed by a clerk"}}}}).Status, 403);
				CHECK_EQ(On(World.AsClerk, Model, "unlink", FJsonDoc{{"ids", {One}}}).Status, 403);
			}
			CHECK_EQ(On(World.AsAdmin, "stock.picking.type", "write", FJsonDoc{{"ids", {Type}}, {"values", {{"name", "Receipts at the door"}}}}).Status, 200);
			CHECK_EQ(On(World.AsAdmin, "stock.rule", "write", FJsonDoc{{"ids", {Rule}}, {"values", {{"name", "Receive at the door now"}}}}).Status, 200);
		});
	}

	void RouteCascadeTests()
	{
		Run("stock: deleting a route deletes its rules", []
		{
			const FLocationWorld World;
			const st_id Source = FLocationWorld::Make("stock.location", {{"name", "Cascade source"}});
			const st_id Destination = FLocationWorld::Make("stock.location", {{"name", "Cascade destination"}});
			const st_id Type = FLocationWorld::Make("stock.picking.type", {{"name", "Internal"}, {"code", "internal"}, {"sequence_code", "INT"}});
			const st_id Route = FLocationWorld::Make("stock.route", {{"name", "Cascade route"}});
			const st_id OtherRoute = FLocationWorld::Make("stock.route", {{"name", "Remaining route"}});
			const auto RuleOn = [&](st_id OnRoute, const char* Name)
			{
				return FLocationWorld::Make("stock.rule", {{"name", Name}, {"action", "pull"}, {"location_src_id", FValue::Ref(Source)}, {"location_dest_id", FValue::Ref(Destination)}, {"route_id", FValue::Ref(OnRoute)}, {"picking_type_id", FValue::Ref(Type)}});
			};
			const st_id First = RuleOn(Route, "Cascade first");
			const st_id Second = RuleOn(Route, "Cascade second");
			const st_id Remains = RuleOn(OtherRoute, "Remains");
			CHECK_EQ(On(World.AsAdmin, "stock.rule", "read", FJsonDoc{{"ids", {First, Second}}, {"fields", {"name"}}}).Status, 200);
			CHECK_EQ(On(World.AsAdmin, "stock.route", "unlink", FJsonDoc{{"ids", {Route}}}).Status, 200);
			AsSystem([&](FEnv& Env)
			{
				CHECK(Base::Search(Env["stock.rule"], FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = First}}).IsEmpty());
				CHECK(Base::Search(Env["stock.rule"], FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = Second}}).IsEmpty());
				CHECK(!Base::Search(Env["stock.rule"], FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = Remains}}).IsEmpty());
				CHECK(!Base::Search(Env["stock.route"], FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = OtherRoute}}).IsEmpty());
			});
		});
	}

	void RuleRequiredTests()
	{
		Run("stock: a rule needs a route, a destination and an operation type", []
		{
			const FLocationWorld World;
			const st_id Source = FLocationWorld::Make("stock.location", {{"name", "Needs source"}});
			const st_id Destination = FLocationWorld::Make("stock.location", {{"name", "Needs destination"}});
			const st_id Type = FLocationWorld::Make("stock.picking.type", {{"name", "Outgoing"}, {"code", "outgoing"}, {"sequence_code", "OUT"}});
			const st_id Route = FLocationWorld::Make("stock.route", {{"name", "Needs route"}});
			const auto Create = [&](FJsonDoc Values)
			{
				return On(World.AsAdmin, "stock.rule", "create", FJsonDoc{{"values", Values}});
			};
			const FJsonDoc Whole{{"name", "Complete rule"}, {"action", "pull"}, {"location_src_id", Source}, {"location_dest_id", Destination}, {"route_id", Route}, {"picking_type_id", Type}};
			const FRemote Made = Create(Whole);
			CHECK_EQ(Made.Status, 200);
			const FRemote Seen = On(World.AsAdmin, "stock.rule", "read", FJsonDoc{{"ids", {Made.Body["id"]}}, {"fields", {"action", "location_src_id", "location_dest_id", "route_id", "picking_type_id", "procure_method", "auto", "active"}}});
			CHECK_EQ(Seen.Status, 200);
			const FJsonDoc& Rule = Seen.Body["records"][0];
			CHECK(Rule["action"] == "pull" && Rule["location_src_id"]["id"] == Source && Rule["location_dest_id"]["id"] == Destination);
			CHECK(Rule["route_id"]["id"] == Route && Rule["picking_type_id"]["id"] == Type);
			CHECK(Rule["procure_method"] == "make_to_stock" && Rule["auto"] == "manual" && Rule["active"] == true);

			for (const auto& [Missing, Label] : std::vector<std::pair<const char*, const char*>>{{"route_id", "Route"}, {"location_dest_id", "Destination Location"}, {"picking_type_id", "Operation Type"}})
			{
				FJsonDoc Without = Whole;
				Without.erase(Missing);
				const FRemote Refused = Create(Without);
				CHECK_EQ(Refused.Status, 422);
				CHECK(Has(Refused.Body.dump(), std::string("'") + Label + "' is required on Rule"));
			}
		});
	}

	void SettingTests()
	{
		Run("stock: Storage Locations is off by default and shows the location, route and rule screens and menus when on", []
		{
			const FLocationWorld World;
			const Server::FHeaders& Admin = World.AsAdmin;
			const Server::FHeaders& Clerk = World.AsClerk;
			CHECK(HasMenu(AskAs(Admin, "GET", "/api/menus").Body, {"Inventory", "Configuration", "Warehouse Management", "Warehouses"}));
			CHECK(HasMenu(AskAs(Admin, "GET", "/api/menus").Body, {"Inventory", "Configuration", "Warehouse Management", "Operation Types"}));
			CHECK(!HasMenu(AskAs(Admin, "GET", "/api/menus").Body, {"Inventory", "Configuration", "Warehouse Management", "Locations"}));
			CHECK(!HasMenu(AskAs(Admin, "GET", "/api/menus").Body, {"Inventory", "Configuration", "Warehouse Management", "Routes"}));
			CHECK(!HasMenu(AskAs(Admin, "GET", "/api/menus").Body, {"Inventory", "Configuration", "Warehouse Management", "Rules"}));
			CHECK(!HasMenu(AskAs(Clerk, "GET", "/api/menus").Body, {"Inventory", "Configuration", "Warehouse Management", "Warehouses"}));
			const FRemote Shown = On(Admin, "res.config.settings", "default_get");
			CHECK(Shown.Status == 200 && Shown.Body["values"]["group_stock_multi_locations"] == false);
			CHECK(Has(FLocationWorld::Screen(Admin, "res.config.settings", "form"), "name=\"group_stock_multi_locations\""));
			for (const char* Model : {"stock.location", "stock.route", "stock.rule"})
			{
				CHECK(!Has(FLocationWorld::Screen(Admin, Model, "list"), "<field"));
				CHECK(!Has(FLocationWorld::Screen(Admin, Model, "search"), "<field"));
				CHECK(!Has(FLocationWorld::Screen(Clerk, Model, "form"), "<field"));
			}
			CHECK(Has(FLocationWorld::Screen(Admin, "stock.warehouse", "form"), "name=\"name\""));
			// Only whoever may change settings may turn it on.
			const auto Save = [&](const Server::FHeaders& Who, bool bOn)
			{
				return On(Who, "res.config.settings", "call/set_values", FJsonDoc{{"args", FJsonDoc::array({FJsonDoc{{"group_stock_multi_locations", bOn}}})}});
			};
			CHECK(Save(Clerk, true).Status >= 400);
			CHECK_EQ(Save(Admin, true).Status, 200);
			CHECK(On(Admin, "res.config.settings", "default_get").Body.at("values").at("group_stock_multi_locations") == true);
			CHECK(HasMenu(AskAs(Admin, "GET", "/api/menus").Body, {"Inventory", "Configuration", "Warehouse Management", "Locations"}));
			CHECK(HasMenu(AskAs(Admin, "GET", "/api/menus").Body, {"Inventory", "Configuration", "Warehouse Management", "Routes"}));
			CHECK(HasMenu(AskAs(Admin, "GET", "/api/menus").Body, {"Inventory", "Configuration", "Warehouse Management", "Rules"}));
			CHECK(HasMenu(AskAs(Admin, "GET", "/api/menus").Body, {"Inventory", "Configuration", "Warehouse Management", "Warehouses"}));
			CHECK(HasMenu(AskAs(Admin, "GET", "/api/menus").Body, {"Inventory", "Configuration", "Warehouse Management", "Operation Types"}));
			CHECK(Has(FLocationWorld::Screen(Admin, "stock.location", "list"), "name=\"complete_name\""));
			CHECK(Has(FLocationWorld::Screen(Admin, "stock.route", "form"), "name=\"name\""));
			CHECK(Has(FLocationWorld::Screen(Admin, "stock.rule", "form"), "name=\"name\""));
			CHECK(Has(FLocationWorld::Screen(Clerk, "stock.location", "form"), "name=\"location_id\""));
			CHECK(Has(FLocationWorld::Screen(Clerk, "stock.route", "search"), "name=\"archived\""));
			CHECK(Has(FLocationWorld::Screen(Admin, "product.product", "form"), "name=\"route_ids\""));
			CHECK(Has(FLocationWorld::Screen(Admin, "product.category", "form"), "name=\"route_ids\""));
			AsSystem([&](FEnv& Env)
			{
				CHECK(Env.Ref("stock.group_stock_user").Related("implied_ids").Contains(Env.Ref("stock.group_stock_multi_locations").Id()));
			});
			// Off again: the role, the menus and the fields of those screens are gone.
			CHECK_EQ(Save(Admin, false).Status, 200);
			CHECK(!HasMenu(AskAs(Admin, "GET", "/api/menus").Body, {"Inventory", "Configuration", "Warehouse Management", "Locations"}));
			CHECK(!HasMenu(AskAs(Admin, "GET", "/api/menus").Body, {"Inventory", "Configuration", "Warehouse Management", "Routes"}));
			CHECK(!HasMenu(AskAs(Admin, "GET", "/api/menus").Body, {"Inventory", "Configuration", "Warehouse Management", "Rules"}));
			CHECK(!Has(FLocationWorld::Screen(Admin, "stock.location", "list"), "<field"));
			CHECK(!Has(FLocationWorld::Screen(Admin, "stock.route", "form"), "<field"));
			CHECK(!Has(FLocationWorld::Screen(Admin, "stock.rule", "form"), "<field"));
			CHECK(!Has(FLocationWorld::Screen(Admin, "product.product", "form"), "name=\"route_ids\""));
			AsSystem([&](FEnv& Env)
			{
				CHECK(!Env.Ref("stock.group_stock_user").Related("implied_ids").Contains(Env.Ref("stock.group_stock_multi_locations").Id()));
			});
		});
	}

	void RouteFieldTests()
	{
		Run("stock: a product and a product category may choose routes", []
		{
			const FLocationWorld World;
			const st_id Route = FLocationWorld::Make("stock.route", {{"name", "Buy"}, {"product_selectable", true}, {"product_categ_selectable", true}});
			const FRemote Product = On(World.AsAdmin, "product.product", "create", FJsonDoc{{"values", {{"name", "Routed product"}, {"route_ids", FJsonDoc::array({Route})}}}});
			CHECK_EQ(Product.Status, 200);
			const FRemote SeenProduct = On(World.AsClerk, "product.product", "read", FJsonDoc{{"ids", {Product.Body["id"]}}, {"fields", {"route_ids"}}});
			CHECK_EQ(SeenProduct.Status, 200);
			CHECK_EQ(SeenProduct.Body["records"][0]["route_ids"].size(), size_t(1));
			CHECK_EQ(SeenProduct.Body["records"][0]["route_ids"][0].get<st_id>(), Route);
			const FRemote Category = On(World.AsAdmin, "product.category", "create", FJsonDoc{{"values", {{"name", "Routed category"}, {"route_ids", FJsonDoc::array({Route})}}}});
			CHECK_EQ(Category.Status, 200);
			const FRemote SeenCategory = On(World.AsAdmin, "product.category", "read", FJsonDoc{{"ids", {Category.Body["id"]}}, {"fields", {"route_ids"}}});
			CHECK_EQ(SeenCategory.Status, 200);
			CHECK_EQ(SeenCategory.Body["records"][0]["route_ids"].size(), size_t(1));
			CHECK_EQ(SeenCategory.Body["records"][0]["route_ids"][0].get<st_id>(), Route);
			AsSystem([&](FEnv& Env)
			{
				CHECK(Env["stock.route"].Browse({Route}).Get("product_selectable").AsBool());
				CHECK(Env["stock.route"].Browse({Route}).Get("product_categ_selectable").AsBool());
			});
		});
	}

	void FormTests()
	{
		Run("stock: Warehouse Management has search, list and form views for all five, with steps as radio buttons and an Archived filter", []
		{
			const FLocationWorld World;
			CHECK_EQ(On(World.AsAdmin, "res.config.settings", "call/set_values", FJsonDoc{{"args", FJsonDoc::array({FJsonDoc{{"group_stock_multi_locations", true}}})}}).Status, 200);
			const Server::FHeaders& Admin = World.AsAdmin;
			for (const char* Model : {"stock.warehouse", "stock.location", "stock.picking.type", "stock.route", "stock.rule"})
			{
				CHECK(Has(FLocationWorld::Screen(Admin, Model, "search"), "string=\"Archived\""));
				CHECK(Has(FLocationWorld::Screen(Admin, Model, "list"), "<field"));
				CHECK(Has(FLocationWorld::Screen(Admin, Model, "form"), "<sheet"));
			}
			const std::string WarehouseForm = FLocationWorld::Screen(Admin, "stock.warehouse", "form");
			CHECK(Has(WarehouseForm, "name=\"reception_steps\"") && Has(WarehouseForm, "name=\"delivery_steps\""));
			CHECK(Has(WarehouseForm, "widget=\"radio\""));
			CHECK(Has(WarehouseForm, "name=\"resupply_wh_ids\"") && !Has(WarehouseForm, "name=\"user_ids\""));
			CHECK(Has(WarehouseForm, "name=\"name\"") && Has(WarehouseForm, "name=\"code\"") && Has(WarehouseForm, "name=\"partner_id\""));
			const std::string LocationForm = FLocationWorld::Screen(Admin, "stock.location", "form");
			CHECK(Has(LocationForm, "name=\"location_id\"") && Has(LocationForm, "name=\"usage\"") && Has(LocationForm, "name=\"complete_name\""));
			CHECK(Has(LocationForm, "name=\"allow_negative\"") && Has(LocationForm, "name=\"cyclic_inventory_frequency\""));
			const std::string TypeForm = FLocationWorld::Screen(Admin, "stock.picking.type", "form");
			CHECK(Has(TypeForm, "name=\"code\"") && Has(TypeForm, "name=\"sequence_code\"") && Has(TypeForm, "name=\"reservation_method\"") && Has(TypeForm, "name=\"move_type\""));
			const std::string RouteForm = FLocationWorld::Screen(Admin, "stock.route", "form");
			CHECK(Has(RouteForm, "name=\"rule_ids\"") && Has(RouteForm, "name=\"warehouse_ids\""));
			CHECK(Has(RouteForm, "name=\"supplied_wh_id\"") && Has(RouteForm, "name=\"supplier_wh_id\""));
			const std::string RuleForm = FLocationWorld::Screen(Admin, "stock.rule", "form");
			CHECK(Has(RuleForm, "name=\"action\"") && Has(RuleForm, "name=\"location_src_id\"") && Has(RuleForm, "name=\"location_dest_id\"") && Has(RuleForm, "name=\"route_id\"") && Has(RuleForm, "name=\"picking_type_id\"") && Has(RuleForm, "name=\"procure_method\""));
		});
	}

	void AppsStockLocationTestsEach()
	{
		LocationNameTests();
		ViewNameTests();
		LocationTreeTests();
		LocationLoopTests();
		FixedLocationTests();
		WarehouseUniqueTests();
		LocationAccessTests();
		PickingTypeAndRuleAccessTests();
		RouteCascadeTests();
		RuleRequiredTests();
		SettingTests();
		RouteFieldTests();
		FormTests();
	}
} // namespace

extern const FArea AppsStockLocationTests;
constinit const FArea AppsStockLocationTests("stock locations", {}, AppsStockLocationTestsEach);
