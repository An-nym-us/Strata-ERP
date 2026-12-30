// What is asked before a place or a product that others work with is changed: a place's type while something uses it,
// deleting a place others lie in or work with, the full names of places nobody in sight reads, and making a product one
// company's own.
#include "StockEngineWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngineWorld;

namespace
{
	// Sal, who works in the first company alone, made an administrator of Inventory.
	void MakeAdministrator(const FEngineWorld& World)
	{
		AsSystem([&](FEnv& Env)
		{
			const st_id Manager = Env.Ref("stock.group_stock_manager").Id();
			Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"group_ids", FValue::Ids(&Manager, 1, ST_IDS_ADD)}}));
			Env.Commit();
		});
	}
	// A place of a company (0: of every company), in another (0: in none).
	FRecordset PlaceIn(const FEnv& Env, std::string_view Name, st_id Parent, st_id Company)
	{
		return Base::Create(Env["stock.location"], Env.Vals({{"name", Name}, {"usage", "internal"}, {"company_id", (Company != 0) ? FValue::Ref(Company) : FValue()}, {"location_id", (Parent != 0) ? FValue::Ref(Parent) : FValue()}}));
	}
	std::string FullName(const FRecordset& Place)
	{
		return std::string(Place.Get("complete_name").AsStr());
	}

	void UsageTests()
	{
		Run("stock places: the type of a place with stock, or with a move past or to come, is not changed, nor that of a company's own places", []
		{
			const FEngineWorld World;
			st_id Unused = 0;
			AsSystem([&](FEnv& Env)
			{
				const auto Give = [&](st_id Place, const char* Usage)
				{ Env.Atomic([&]
				  { Base::Write(Env["stock.location"].Browse({Place}), Env.Vals({{"usage", Usage}})); }); };
				constexpr const char* Refusal = "The type of a location that holds stock";
				// Stock alone, written by hand: no move names the place.
				const st_id Stocked = World.MakePlace(Env, "Stocked");
				const st_id Planned = World.MakePlace(Env, "Planned");
				const st_id Emptied = World.MakePlace(Env, "Emptied");
				Base::Create(Env["stock.quant"], Env.Vals({{"product_id", FValue::Ref(World.Product)}, {"location_id", FValue::Ref(Stocked)}, {"company_id", FValue::Ref(World.Company)}, {"quantity", FValue(3.0)}}));
				for (const char* Usage : {"customer", "supplier", "inventory", "production", "transit", "view"})
				{
					CHECK_ERROR(Refusal, Give(Stocked, Usage));
				}
				Base::Write(Env["stock.location"].Browse({Stocked}), Env.Vals({{"usage", "internal"}, {"name", "Stocked still"}})); // as it is
				CHECK_EQ(std::string(Env["stock.location"].Browse({Stocked}).Get("usage").AsStr()), "internal");
				World.MakeMove(Env, World.Vendors, Planned, 0, 1);
				CHECK_ERROR(Refusal, Give(Planned, "customer"));
				for (const auto& [From, To] : {std::pair(World.Vendors, Emptied), std::pair(Emptied, World.Customers)})
				{
					Env["stock.move"].Browse({World.MakeMove(Env, From, To, 0, 2)}).Call(Stock::FinishMoves, false);
				}
				CHECK_ERROR(Refusal, Give(Emptied, "customer")); // what its done moves meant would change
				Unused = World.MakePlace(Env, "Unused");
				Give(Unused, "transit");
				CHECK_EQ(std::string(Env["stock.location"].Browse({Unused}).Get("usage").AsStr()), "transit");
				const FRecordset Company = Env["res.company"].Browse({World.Company});
				for (const char* Own : {"inventory_loss_location_id", "scrap_location_id"})
				{
					CHECK_ERROR("a company's losses, scrapped goods", Give(Company.Related(Own).Id(), "internal"));
				}
				Env.Commit();
			});
			// Who may not change places is told that, not what lies there.
			AsUser(World.Sal, [&](FEnv& Env)
			{ CHECK_ACCESS("", Base::Write(Env["stock.location"].Browse({World.Shelf}), Env.Vals({{"usage", "customer"}}))); });
		});
	}

	void DeletionTests()
	{
		Run("stock places: a place others lie in, in sight or not, or that a warehouse or an operation works with, is not deleted", []
		{
			const FEngineWorld World;
			MakeAdministrator(World);
			const st_id Away = StockEngineWorld::FEngineWorld::MakeOtherWarehouse(World.South);
			const st_id Alone = StockEngineWorld::FEngineWorld::MakeOtherWarehouse();
			st_id Building = 0;
			st_id Theirs = 0;
			st_id Hall = 0;
			st_id Old = 0;
			st_id Door = 0;
			AsSystem([&](FEnv& Env)
			{
				Building = PlaceIn(Env, "Main Building", 0, 0).Id();
				Theirs = PlaceIn(Env, "Southern secret", Building, World.South).Id();
				Hall = PlaceIn(Env, "Hall", 0, World.Company).Id();
				const FRecordset Archived = PlaceIn(Env, "Old", Hall, World.Company);
				Base::Write(Archived, Env.Vals({{"active", false}}));
				Old = Archived.Id();
				Door = PlaceIn(Env, "Door", 0, 0).Id();
				const FRecordset AwayStock = Env["stock.location"].Browse({Away});
				Base::Write(Base::Search(Env["stock.picking.type"], FDomain{{.Field = "warehouse_id", .OperatorCode = ST_EQ, .Value = AwayStock.Get("warehouse_id")}}.Limit(1)), Env.Vals({{"reject_location_id", FValue::Ref(Door)}}));
				Env.Commit();
			});
			AsUser(World.Sal, [&](FEnv& Env)
			{
				const auto Delete = [&](std::vector<st_id> Places)
				{ Env.Atomic([&]
				  { Base::Unlink(Env["stock.location"].Browse(Places)); }); };
				const std::string Said = RefusalOf([&]
				{ Delete({Building}); });
				CHECK(Has(Said, "This location has other locations in it"));
				CHECK(!Has(Said, "ecret"));
				CHECK_ERROR("This location has other locations in it", Delete({Hall}));        // the archived one
				CHECK_ERROR("a warehouse or an operation type works with it", Delete({Door})); // the other company's operation
				CHECK_ERROR("This location has other locations in it", Delete({Env["stock.location"].Browse({World.Shelf}).Related("location_id").Id()}));
				CHECK_ACCESS(OutOfReach, Delete({Theirs}));
				CHECK_ACCESS(OutOfReach, Delete({987654321}));
				Delete({Hall, Old}); // both named: nothing goes that was not asked for
				CHECK(Env["stock.location"].Browse({Hall, Old}).Exists().IsEmpty());
			});
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Env["stock.location"].Browse({Building, Theirs, Door}).Exists().Ids().size(), size_t(3));
				CHECK_ERROR("a warehouse or an operation type works with it", Base::Unlink(Env["stock.location"].Browse({Alone})));
			});
		});
	}

	void FullNameTests()
	{
		Run("stock places: a rename reaches the full names of archived places and of those the user does not see", []
		{
			const FEngineWorld World;
			MakeAdministrator(World);
			st_id Building = 0;
			st_id Theirs = 0;
			st_id Shelf = 0;
			AsSystem([&](FEnv& Env)
			{
				Building = PlaceIn(Env, "Main Building", 0, 0).Id();
				Theirs = PlaceIn(Env, "South room", Building, World.South).Id();
				Shelf = PlaceIn(Env, "Shelf 1", PlaceIn(Env, "Row", Building, 0).Id(), World.Company).Id();
				Env.Commit();
			});
			AsUser(World.Sal, [&](FEnv& Env)
			{
				Base::Write(Env["stock.location"].Browse({Shelf}), Env.Vals({{"active", false}}));
				Base::Write(Env["stock.location"].Browse({Building}), Env.Vals({{"name", "Old Building"}}));
				CHECK(Env["stock.location"].Browse({Theirs}).Seen().IsEmpty());
				Base::Write(Env["stock.location"].Browse({Shelf}), Env.Vals({{"active", true}}));
				CHECK_EQ(FullName(Env["stock.location"].Browse({Shelf})), "Old Building / Row / Shelf 1");
				CHECK_EQ(FullName(Env.Sudo()["stock.location"].Browse({Theirs})), "Old Building / South room");
			});
		});
	}

	void ProductTests()
	{
		Run("stock places: a product becomes one company's own only while no other company has moved it, stocks it or has lots of it", []
		{
			const FEngineWorld World;
			const st_id Away = StockEngineWorld::FEngineWorld::MakeOtherWarehouse(World.South);
			st_id Moved = 0;
			st_id Planned = 0;
			st_id Lotted = 0;
			st_id Stocked = 0;
			st_id Free = 0;
			AsSystem([&](FEnv& Env)
			{
				const auto Made = [&](const char* Name)
				{ return Base::Create(Env["product.product"], Env.Vals({{"name", Name}})).Id(); };
				Moved = Made("Moved");
				Planned = Made("Planned");
				Lotted = Made("Lotted");
				Stocked = Made("Stocked");
				Free = Made("Free");
				// In the South: moved in and out again, planned, a lot, and stock written by hand.
				for (const auto& [From, To] : {std::pair(World.Vendors, Away), std::pair(Away, World.Customers)})
				{
					Env["stock.move"].Browse({World.MakeMove(Env, From, To, 0, 1, 0, Moved, World.South)}).Call(Stock::FinishMoves, false);
				}
				World.MakeMove(Env, World.Vendors, Away, 0, 1, 0, Planned, World.South);
				Base::Create(Env["stock.lot"], Env.Vals({{"name", "SOUTH-1"}, {"product_id", FValue::Ref(Lotted)}, {"company_id", FValue::Ref(World.South)}}));
				Base::Create(Env["stock.quant"], Env.Vals({{"product_id", FValue::Ref(Stocked)}, {"location_id", FValue::Ref(Away)}, {"company_id", FValue::Ref(World.South)}, {"quantity", FValue(1.0)}}));
				// What is the company's own, a branch's of it, or nobody's, is in nobody's way.
				const st_id Branch = Base::Create(Env["res.company"], Env.Vals({{"name", "Branch"}, {"parent_id", FValue::Ref(World.Company)}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
				World.MakeMove(Env, World.Vendors, World.Shelf, 0, 1, 0, Free);
				World.MakeMove(Env, World.Vendors, World.Shelf, 0, 1, 0, Free, Branch);
				Base::Create(Env["stock.lot"], Env.Vals({{"name", "ALL-1"}, {"product_id", FValue::Ref(Free)}, {"company_id", FValue()}}));
				const st_id Manager = Env.Ref("stock.group_stock_manager").Id(); // who may change a product
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"group_ids", FValue::Ids(&Manager, 1, ST_IDS_ADD)}}));
				Env.Commit();
			});
			AsUser(World.Sal, [&](FEnv& Env)
			{
				const auto Take = [&](st_id Product, FValue Company)
				{ Env.Atomic([&]
				  { Base::Write(Env["product.product"].Browse({Product}), Env.Vals({{"company_id", Company}})); }); };
				for (const st_id Product : {Moved, Planned, Lotted, Stocked})
				{
					const std::string Said = RefusalOf([&]
					{ Take(Product, FValue::Ref(World.Company)); });
					CHECK(Has(Said, "This product cannot be made one company's own"));
					CHECK(!Has(Said, "South") && !Has(Said, "SOUTH"));
					CHECK(Env["product.product"].Browse({Product}).Get("company_id").IsNull());
				}
				Take(Free, FValue::Ref(World.Company));
				CHECK_EQ(Env["product.product"].Browse({Free}).Related("company_id").Id(), World.Company);
				Take(Free, FValue::Ref(World.Company)); // as it is
				Take(Free, FValue());
				CHECK(Env["product.product"].Browse({Free}).Get("company_id").IsNull());
			});
		});
	}

	void AppsStockPlaceTestsEach()
	{
		UsageTests();
		DeletionTests();
		FullNameTests();
		ProductTests();
	}
} // namespace

extern const FArea AppsStockPlaceTests;
constinit const FArea AppsStockPlaceTests("stock places", {}, AppsStockPlaceTestsEach);
