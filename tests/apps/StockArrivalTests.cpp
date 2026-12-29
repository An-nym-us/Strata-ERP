// Goods that arrive are held at once for the deliveries that wait for them, as Odoo's _trigger_assign does: told again in our
// words from addons/stock/tests/test_move.py (test_availability, test_putaway, test_reservation_date).
#include "Harness.h"
#include "StockEngineWorld.h"
#include "Strata/Base.h"
#include "Strata/Sdk.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"

#include <cstdint>
#include <string>
#include <utility>

using namespace Strata;
using namespace StockEngineWorld;

namespace
{
	// A confirmed delivery of so many lamps, one of the urgent or not: its move.
	FRecordset Promise(const FEngineWorld& World, const FEnv& Env, double Quantity, bool bUrgent = false, double InDays = 0)
	{
		const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, Quantity)});
		Base::Write(Move, Env.Vals({{"priority", bUrgent ? "1" : "0"}, {"date", FValue(Now().AddDays(InDays))}}));
		Move.Call(Stock::ConfirmMoves);
		return Move;
	}
	double HeldBy(const FRecordset& Move)
	{
		return Move.Get("quantity").AsFloat();
	}
	void Bring(const FEngineWorld& World, const FEnv& Env, double Quantity, st_id Place = 0, st_id Item = 0)
	{
		Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, Place != 0 ? Place : World.Shelf, World.Receipts, Quantity, 0, Item)}).Call(Stock::FinishMoves, false);
	}

	void ArrivalTests()
	{
		Run("stock arrival: what comes in is held for the deliveries that wait, the urgent first and then the earliest", []
		{
			const FEngineWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Late = Promise(World, Env, 4, false, 3);
				const FRecordset Early = Promise(World, Env, 4, false, 1);
				const FRecordset Urgent = Promise(World, Env, 4, true, 5);
				CHECK_EQ(StateOf(Early), "confirmed");
				Bring(World, Env, 9, 0, World.Desk); // another product serves none of them
				CHECK_EQ(HeldBy(Urgent), 0.0);
				Bring(World, Env, 6);
				CHECK_EQ(StateOf(Urgent), "assigned");
				CHECK_EQ(HeldBy(Urgent), 4.0);
				CHECK_EQ(StateOf(Early), "partially_available");
				CHECK_EQ(HeldBy(Early), 2.0);
				CHECK_EQ(StateOf(Late), "confirmed");
				Bring(World, Env, 5);
				CHECK_EQ(StateOf(Early), "assigned");
				CHECK_EQ(HeldBy(Late), 3.0);
				CHECK(World.OnShelf(Env) == std::make_pair(11.0, 11.0));
				Bring(World, Env, 5);
				CHECK_EQ(StateOf(Late), "assigned");
				CHECK(World.OnShelf(Env) == std::make_pair(16.0, 12.0));
			});
		});

		Run("stock arrival: goods the first in line cannot take are held for the next that can", []
		{
			const FEngineWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Picky = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 6)});
				Base::Write(Picky, Env.Vals({{"restrict_partner_id", FValue::Ref(Base::Create(Env["res.partner"], Env.Vals({{"name", "Keeper"}})).Id())}}));
				Picky.Call(Stock::ConfirmMoves);
				const FRecordset Next = Promise(World, Env, 4, false, 1);
				const FRecordset Last = Promise(World, Env, 4, false, 2);
				Bring(World, Env, 5);
				CHECK_EQ(HeldBy(Picky), 0.0);
				CHECK_EQ(HeldBy(Next), 4.0);
				CHECK_EQ(HeldBy(Last), 1.0);
			});
		});

		Run("stock arrival: a delivery reserved by hand, or whose day has not come, or that takes from elsewhere, goes on waiting", []
		{
			const FEngineWorld World;
			const st_id Elsewhere = FEngineWorld::MakeOtherWarehouse();
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Type = Env["stock.picking.type"].Browse({World.Deliveries});
				World.ReserveDeliveriesByHand(Env);
				const FRecordset Waits = Promise(World, Env, 4);
				Bring(World, Env, 2);
				CHECK_EQ(HeldBy(Waits), 0.0);
				Base::Write(Type, Env.Vals({{"reservation_method", "by_date"}, {"reservation_days_before", int64_t{2}}}));
				Base::Write(Waits, Env.Vals({{"date", FValue(Now().AddDays(9))}}));
				Bring(World, Env, 2);
				CHECK_EQ(HeldBy(Waits), 0.0);
				Base::Write(Waits, Env.Vals({{"date", FValue(Now().AddDays(1))}}));
				Bring(World, Env, 9, Elsewhere);
				CHECK_EQ(HeldBy(Waits), 0.0);
				Bring(World, Env, 1);
				CHECK_EQ(HeldBy(Waits), 4.0);
			});
		});

		Run("stock arrival: goods put on a shelf below the one a delivery takes from serve it, and so does what a count finds", []
		{
			const FEngineWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Below = World.MakePlace(Env, "Rack");
				const FRecordset Waits = Promise(World, Env, 5);
				Bring(World, Env, 2, Below);
				CHECK_EQ(HeldBy(Waits), 2.0);
				const FRecordset Loss = Base::Search(Env["stock.location"], FDomain{{.Field = "usage", .OperatorCode = ST_EQ, .Value = "inventory"}, {.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Company)}});
				Env["stock.move"].Browse({World.MakeMove(Env, Loss[0].Id(), World.Shelf, 0, 3)}).Call(Stock::FinishMoves, false);
				CHECK_EQ(StateOf(Waits), "assigned");
			});
		});

		Run("stock arrival: two receipts at the same moment serve a waiting delivery together, and hold nothing twice", []
		{
			const FEngineWorld World;
			st_id Waiting = 0;
			AsSystem([&](FEnv& Env)
			{
				Waiting = Promise(World, Env, 5).Id();
				Env.Commit();
			});
			const auto Two = [&World](FEnv& Env)
			{ Bring(World, Env, 3); };
			CHECK_EQ(AtOnce(Two, Two), "");
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(HeldBy(Env["stock.move"].Browse({Waiting})), 5.0);
				CHECK(World.OnShelf(Env) == std::make_pair(6.0, 5.0));
			});
		});
	}

	void Each()
	{
		ArrivalTests();
	}
} // namespace

extern const FArea AppsStockArrivalTests;
constinit const FArea AppsStockArrivalTests("stock-arrival", {}, Each);
