// What Inventory does by the calendar: operation types that reserve before the scheduled date, and goods past their
// expiration date, which leave only once somebody said so. Days are kept a whole day away from every edge, so that a test
// that runs over midnight says the same.
#include "StockBackorderWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "apps/StockBatchWorld.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"

#include <cstdint>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockBackorderWorld;

namespace
{
	namespace
	{
		constexpr TMethod<void()> ReserveByDate{"_cron_reserve_by_date"};
	} // namespace

	void ByDate(const FEnv& Env, st_id Operation, int64_t Days, int64_t UrgentDays)
	{
		Base::Write(Env["stock.picking.type"].Browse({Operation}), Env.Vals({{"reservation_method", "by_date"}, {"reservation_days_before", FValue(Days)}, {"reservation_days_before_priority", FValue(UrgentDays)}}));
	}
	// A confirmed delivery of the lamp planned in so many days.
	FRecordset Planned(const FEnv& Env, const FEngineWorld& World, double Days, double Quantity = 1, bool bUrgent = false)
	{
		const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, Quantity)});
		Base::Write(Move, Env.Vals({{"date", FValue(Now().AddDays(Days))}, {"priority", bUrgent ? "1" : "0"}}));
		Move.Call(Stock::ConfirmMoves);
		return Move;
	}
	// How many days before its date a move's turn comes; -1: it has no day.
	int64_t TurnBefore(const FRecordset& Move)
	{
		const FValue Day = Move.Get("reservation_date");
		return Day.IsNull() ? -1 : Move.Get("date").AsDatetime().Date() - Day.AsDate();
	}

	void ReservationTests()
	{
		Run("stock dates: a type that reserves before the scheduled date holds back stock at once when the day has come, else on its day", []
		{
			const FEngineWorld World;
			World.Receive(10);
			AsSystem([&](FEnv& Env)
			{
				ByDate(Env, World.Deliveries, 3, 8);
				const FRecordset Near = Planned(Env, World, 1);
				const FRecordset Far = Planned(Env, World, 5);
				const FRecordset Urgent = Planned(Env, World, 5, 1, true);
				const FRecordset Later = Planned(Env, World, 12, 1, true);
				CHECK_EQ(StateOf(Near) + " " + StateOf(Far) + " " + StateOf(Urgent) + " " + StateOf(Later), "assigned confirmed assigned confirmed");
				CHECK_EQ(TurnBefore(Far), 3);
				CHECK_EQ(TurnBefore(Later), 8);
				Env["stock.move"].Call(ReserveByDate);
				CHECK_EQ(StateOf(Far) + " " + StateOf(Later), "confirmed confirmed"); // not their day yet
				Base::Write(Later, Env.Vals({{"date", FValue(Now().AddDays(6))}}));   // planned sooner
				ByDate(Env, World.Deliveries, 3, 3);                                  // and the type asks for fewer days
				Env["stock.move"].Call(ReserveByDate);
				CHECK_EQ(StateOf(Later), "confirmed");
				ByDate(Env, World.Deliveries, 7, 3); // more for the others: moves there are already follow
				CHECK_EQ(TurnBefore(Far), 7);
				Env["stock.move"].Call(ReserveByDate);
				CHECK_EQ(StateOf(Far) + " " + StateOf(Later), "assigned confirmed");
				ByDate(Env, World.Deliveries, 0, 8);
				Env["stock.move"].Call(ReserveByDate);
				CHECK_EQ(StateOf(Later), "assigned");
				CHECK(World.OnShelf(Env) == std::make_pair(10.0, 4.0));
			});
		});

		Run("stock dates: the daily job leaves alone drafts, moves reserved by hand and those before their day, and days below none count as none", []
		{
			const FEngineWorld World;
			World.Receive(10);
			AsSystem([&](FEnv& Env)
			{
				World.ReserveDeliveriesByHand(Env);
				const FRecordset ByHand = Planned(Env, World, 1);
				const FRecordset Draft = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1)});
				Env["stock.move"].Call(ReserveByDate);
				CHECK_EQ(StateOf(ByHand) + " " + StateOf(Draft), "confirmed draft");
				CHECK_EQ(TurnBefore(ByHand), -1);
				ByDate(Env, World.Deliveries, -4, 0);
				CHECK_EQ(TurnBefore(ByHand), 0);
				const FRecordset Past = Planned(Env, World, -2);
				CHECK_EQ(StateOf(Past), "assigned"); // with -4 taken as it is, its day would be in two days
				Env["stock.move"].Call(ReserveByDate);
				CHECK_EQ(StateOf(ByHand) + " " + StateOf(Draft), "confirmed draft");
				Past.Call(Stock::CancelMoves);
				CHECK_EQ(TurnBefore(Past), -1); // finished, it waits for no day
			});
		});

		Run("stock dates: the daily job holds what a cancelled delivery let go of for one that waits, also where moves reserve when confirmed", []
		{
			const FEngineWorld World;
			World.Receive(3);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset First = Planned(Env, World, 1, 3);
				const FRecordset Waits = Planned(Env, World, 9, 2);
				CHECK_EQ(StateOf(First) + " " + StateOf(Waits), "assigned confirmed");
				First.Call(Stock::CancelMoves);
				CHECK_EQ(StateOf(Waits), "confirmed");
				Env["stock.move"].Call(ReserveByDate);
				CHECK_EQ(StateOf(Waits), "assigned");
			});
		});

		Run("stock dates: the daily job gives what there is to the urgent first, then to the earliest", []
		{
			const FEngineWorld World;
			World.Receive(3);
			AsSystem([&](FEnv& Env)
			{
				ByDate(Env, World.Deliveries, 0, 0);
				const FRecordset Late = Planned(Env, World, 6, 2);
				const FRecordset Early = Planned(Env, World, 4, 2);
				const FRecordset Urgent = Planned(Env, World, 8, 2, true);
				ByDate(Env, World.Deliveries, 20, 20);
				Env["stock.move"].Call(ReserveByDate);
				CHECK_EQ(StateOf(Urgent) + " " + StateOf(Early) + " " + StateOf(Late), "assigned partially_available confirmed");
			});
		});

		Run("stock dates: a transfer with a star has its turn as an urgent one, with every move of it, and an ordinary one after it", []
		{
			const FEngineWorld World;
			World.Receive(5);
			st_id Starred = 0;
			st_id Ordinary = 0;
			const auto MovesOf = [](FEnv& Env, st_id Transfer)
			{ return Env["stock.picking"].Browse({Transfer}).Related("move_ids"); };
			AsSystem([&](FEnv& Env)
			{
				ByDate(Env, World.Deliveries, 0, 0);
				Ordinary = World.MakeTransfer(Env, {{World.Product, 5}});
				Starred = World.MakeTransfer(Env, {{World.Product, 5}});
				Base::Write(MovesOf(Env, Ordinary), Env.Vals({{"date", FValue(Now().AddDays(2))}}));
				Base::Write(MovesOf(Env, Starred), Env.Vals({{"date", FValue(Now().AddDays(7))}}));
				(MovesOf(Env, Ordinary) | MovesOf(Env, Starred)).Call(Stock::ConfirmMoves);
				ByDate(Env, World.Deliveries, 3, 10);
				Env.Commit();
			});
			const auto Star = [&](const char* Priority)
			{ CHECK_EQ(On(World.AsClerk, "stock.picking", "write", FJsonDoc{{"ids", {Starred}}, {"values", {{"priority", Priority}}}}).Status, 200); };
			Star("1");
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(TurnBefore(MovesOf(Env, Starred)), 10);
				Env["stock.move"].Call(ReserveByDate);
				CHECK_EQ(StateOf(MovesOf(Env, Starred)) + " " + StateOf(MovesOf(Env, Ordinary)), "assigned confirmed");
				const FRecordset Added = Base::Create(Env["stock.move"], Env.Vals({{"picking_id", FValue::Ref(Starred)}, {"product_id", FValue::Ref(World.Desk)}, {"product_uom_qty", FValue(1.0)}}));
				CHECK_EQ(std::string(Added.Get("priority").AsStr()), "1");
				Env.Commit();
			});
			Star("0");
			AsSystem([&](FEnv& Env)
			{
				for (const FRecordset&& Move : MovesOf(Env, Starred))
				{
					CHECK_EQ(std::string(Move.Get("priority").AsStr()), "0");
				}
			});
		});

		Run("stock dates: an urgent move gets a transfer with a star, and what joins that is urgent too", []
		{
			const FEngineWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Urgent = Planned(Env, World, 5, 1, true);
				const FRecordset Joined = Planned(Env, World, 5);
				CHECK_EQ(Joined.Related("picking_id").Id(), Urgent.Related("picking_id").Id());
				CHECK_EQ(std::string(Urgent.Related("picking_id").Get("priority").AsStr()) + std::string(Joined.Get("priority").AsStr()), "11");
			});
		});

		Run("stock dates: the daily job works for every company, each from its own stock, archived operation types too", []
		{
			const FEngineWorld World;
			World.Receive(1);
			const st_id Away = StockEngineWorld::FEngineWorld::MakeOtherWarehouse(World.South);
			World.ReceiveSouth(1, Away);
			AsSystem([&](FEnv& Env)
			{
				const st_id Theirs = Base::Search(Env["stock.picking.type"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.South)}, {.Field = "code", .OperatorCode = ST_EQ, .Value = "outgoing"}}.Limit(1)).Id();
				ByDate(Env, World.Deliveries, 0, 0);
				ByDate(Env, Theirs, 0, 0);
				const FRecordset Ours = Planned(Env, World, 5);
				const FRecordset South = Env["stock.move"].Browse({World.MakeMove(Env, Away, World.Customers, Theirs, 1, 0, 0, World.South)});
				Base::Write(South, Env.Vals({{"date", FValue(Now().AddDays(5))}}));
				South.Call(Stock::ConfirmMoves);
				CHECK_EQ(StateOf(Ours) + " " + StateOf(South), "confirmed confirmed");
				ByDate(Env, World.Deliveries, 9, 9);
				ByDate(Env, Theirs, 9, 9);
				Base::Write(Env["stock.picking.type"].Browse({Theirs}), Env.Vals({{"active", false}}));
				Env["stock.move"].Call(ReserveByDate);
				CHECK_EQ(StateOf(Ours) + " " + StateOf(South), "assigned assigned");
				CHECK_EQ(South.Related("move_line_ids").Related("location_id").Id(), Away);
			});
		});

		Run("stock dates: the daily job comes to the end of more moves than it takes in one go", []
		{
			const FEngineWorld World;
			World.Receive(500);
			AsSystem([&](FEnv& Env)
			{
				ByDate(Env, World.Deliveries, 0, 0);
				std::vector<st_id> Many;
				Many.reserve(201);
				for (int At = 0; At < 201; ++At)
				{
					Many.push_back(World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1));
				}
				const FRecordset Moves = Env["stock.move"].Browse(Many);
				Base::Write(Moves, Env.Vals({{"date", FValue(Now().AddDays(5))}}));
				Moves.Call(Stock::ConfirmMoves);
				CHECK(World.OnShelf(Env) == std::make_pair(500.0, 0.0));
				ByDate(Env, World.Deliveries, 9, 9);
				Env["stock.move"].Call(ReserveByDate);
				CHECK(World.OnShelf(Env) == std::make_pair(500.0, 201.0));
			});
		});
	}

	FRecordset LineOf(const FEnv& Env, const FMilk& Milk, bool bOld)
	{
		return Env["stock.picking"].Browse({Milk.Transfer}).Related("move_line_ids").Filtered([&](const FRecordset& Line)
		{ return (Line.Related("lot_id").Id() == Milk.Old) == bOld; });
	}
	std::string PastDateOf(const FEnv& Env, const FMilk& Milk, bool bOld)
	{
		return std::string(LineOf(Env, Milk, bOld).Get("past_date").AsStr());
	}
	void ExpiryTests()
	{
		Run("stock dates: goods past their expiration date are asked about before they leave, and leave once somebody says so", []
		{
			const FEngineWorld World;
			FMilk Milk;
			AsSystem([&](FEnv& Env)
			{
				Milk = MilkFor(Env, World, -2, 0, World.Customers);
				CHECK_EQ(PastDateOf(Env, Milk, true) + "," + PastDateOf(Env, Milk, false), "expired,");
				CHECK(Env["stock.picking"].Browse({Milk.Transfer}).Get("has_expired_lots").AsBool());
				Env.Commit();
			});
			const st_id Asked = Ask(World.AsClerk, {Milk.Transfer});
			CHECK(Asked != 0);
			CHECK_EQ(StateIs(Milk.Transfer), "assigned");
			CHECK_EQ(RefusedAnswer(World.AsClerk, Asked), std::string());
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Transfer = Env["stock.picking"].Browse({Milk.Transfer});
				CHECK_EQ(StateOf(Transfer), "done");
				CHECK(!Transfer.Get("has_expired_lots").AsBool()); // nothing is left to ask about
				CHECK_EQ(PastDateOf(Env, Milk, true), "");
			});
		});

		Run("stock dates: with lots switched off nobody is held up by the date of a lot they are not shown", []
		{
			const FEngineWorld World;
			FMilk Milk;
			const auto IsAsked = [&]
			{
				bool bAsked = false;
				AsSystem([&](FEnv& Env)
				{ bAsked = Env["stock.picking"].Browse({Milk.Transfer}).Get("has_expired_lots").AsBool(); });
				return bAsked;
			};
			AsSystem([&](FEnv& Env)
			{
				Milk = MilkFor(Env, World, -2, 0, World.Customers, "quantity"); // its lots are from before
				Env.Commit();
			});
			CHECK(IsAsked());
			World.SwitchParts({{"group_stock_production_lot", false}});
			CHECK(!IsAsked());
			CHECK_EQ(Ask(World.AsClerk, {Milk.Transfer}), 0);
			CHECK_EQ(StateIs(Milk.Transfer), "done");
		});

		Run("stock dates: a pick round with expired goods is finished only once somebody says so, and says at which stop they are", []
		{
			const FEngineWorld World;
			World.SwitchParts({{"group_stock_picking_batch", true}});
			for (const bool bLots : {true, false})
			{
				FMilk Milk;
				AsSystem([&](FEnv& Env)
				{
					Milk = MilkFor(Env, World, -2, 0, World.Customers, "quantity");
					Env.Commit();
				});
				const st_id Batch = FBatchWorld::Batch({Milk.Transfer});
				World.SwitchParts({{"group_stock_production_lot", bLots}});
				if (bLots)
				{
					const FRemote Shown = On(World.AsClerk, "stock.picking.batch", "read", FJsonDoc{{"ids", {Batch}}, {"fields", {"has_expired_lots"}}});
					CHECK_EQ(Shown.Status, 200);
					CHECK(Has(Shown.Body.dump(), "\"has_expired_lots\":true"));
				}
				AsSystem([&](FEnv& Env)
				{
					CHECK_EQ(Env["stock.picking.batch"].Browse({Batch}).Get("has_expired_lots").AsBool(), bLots);
					for (const FRecordset&& Row : RowsOf(Env, Batch))
					{
						const bool bSaid = bLots && Row.Related("lot_id").Id() == Milk.Old;
						CHECK_EQ(std::string(Row.Get("past_date").AsStr()), bSaid ? "expired" : "");
					}
				});
				const st_id Asked = AskedIn(Pressed(World.AsClerk, "stock.picking.batch", {Batch}, "action_done"));
				CHECK_EQ(Asked != 0, bLots);
				if (bLots)
				{
					CHECK_EQ(StateIs(Milk.Transfer), "assigned");
					CHECK_EQ(RefusedAnswer(World.AsClerk, Asked), std::string());
				}
				AsSystem([&](FEnv& Env)
				{
					CHECK_EQ(StateOf(Env["stock.picking"].Browse({Milk.Transfer})), "done");
					CHECK(!Env["stock.picking.batch"].Browse({Batch}).Get("has_expired_lots").AsBool());
				});
			}
		});

		Run("stock dates: only what would go is asked about: not a lot past its removal date, an unticked line, or goods back to a vendor or written off", []
		{
			const FEngineWorld World;
			std::vector<st_id> Free;
			AsSystem([&](FEnv& Env)
			{
				const auto Asked = [&](const FMilk& Milk)
				{ return Env["stock.picking"].Browse({Milk.Transfer}).Get("has_expired_lots").AsBool(); };
				const FMilk Good = MilkFor(Env, World, 2, 0, World.Customers);
				CHECK_EQ(PastDateOf(Env, Good, true), "");
				const FMilk Removed = MilkFor(Env, World, 2, -2, World.Customers);
				CHECK_EQ(PastDateOf(Env, Removed, true), "removal");
				const FMilk Back = MilkFor(Env, World, -2, 0, World.Vendors);
				const FMilk Lost = MilkFor(Env, World, -2, 0, Env.Ref("stock.stock_location_inventory").Id());
				CHECK_EQ(PastDateOf(Env, Back, true) + "," + PastDateOf(Env, Lost, true), "expired,expired"); // said, not asked
				const FMilk Ticked = MilkFor(Env, World, -2, 0, World.Customers);
				CHECK(Asked(Ticked));
				Base::Write(LineOf(Env, Ticked, false), Env.Vals({{"picked", true}})); // the good one alone goes
				for (const FMilk& One : {Good, Removed, Back, Lost, Ticked})
				{
					CHECK(!Asked(One));
				}
				Base::Write(LineOf(Env, Ticked, true), Env.Vals({{"picked", true}}));
				CHECK(Asked(Ticked));
				Free = {Good.Transfer, Removed.Transfer};
				Env.Commit();
			});
			for (const st_id Transfer : Free)
			{
				CHECK_EQ(Ask(World.AsClerk, {Transfer}), 0);
			}
		});
	}

	void AppsStockDateTestsEach()
	{
		ReservationTests();
		ExpiryTests();
	}
} // namespace

extern const FArea AppsStockDateTests;
constinit const FArea AppsStockDateTests("stock dates", {}, AppsStockDateTestsEach);
