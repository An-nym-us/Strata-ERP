// Pick rounds: what a batch's state follows, the picker's merged lines, picking on them, finishing, and two people at once.
#include "StockBatchWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"
#include "worlds/OfTest.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockBatchWorld;

namespace
{
	// What a test does while a move is being written, within the step that writes it.
	constinit TOfTest<std::function<void()>> GWhileMoving;
} // namespace

struct FTMoveWatched : TModel<FTMoveWatched>
{
	STRATA_MODEL_CLASS(FTMoveWatched)
	static constexpr auto _inherit = "stock.move";

	STRATA_CONSTRAINS("_t_check_moving", CheckMoving, "product_uom_qty")
	void CheckMoving_Implementation()
	{
		if (const std::function<void()> Work = std::exchange(*GWhileMoving, {})) // once
		{
			Work();
		}
	}
};

STRATA_STATIC_APP(AppTmoving, "tmoving", "1.0", "stock")
{
	App.Register<FTMoveWatched>();
}

namespace
{
	void RoundTests()
	{
		Run("stock batch: its state follows its transfers and is nobody's to write", []
		{
			const FBatchWorld World;
			const st_id First = World.Ready({{World.Product, 2}});
			const st_id Second = World.Ready({{World.Product, 3}});
			const st_id Batch = FBatchWorld::Batch({First, Second}, false);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Round = Env["stock.picking.batch"].Browse({Batch});
				CHECK_EQ(StateOf(Round), "draft");
				CHECK_EQ(Round.Get("picking_count").AsInt(), 2);
				CHECK(RowsOf(Env, Batch).IsEmpty()); // the picker's lines come with the start
				CHECK_EQ(Env["stock.picking"].Browse({First}).Get("batch_slot").AsInt(), 1);
				CHECK_EQ(Env["stock.picking"].Browse({Second}).Get("batch_slot").AsInt(), 2);
				Round.Call(StartBatch);
				CHECK_EQ(StateOf(Round), "in_progress");
				Env["stock.picking"].Browse({First}).Call(CancelTransfer);
				CHECK_EQ(StateOf(Round), "in_progress");
				Env["stock.picking"].Browse({Second}).Call(Stock::ValidateTransfer); // by itself, not through the batch
				CHECK_EQ(StateOf(Round), "done");
				CHECK(!Round.Get("date_done").IsNull());
				Env.Commit();
			});
			const FRemote Written = On(World.AsClerk, "stock.picking.batch", "write", FJsonDoc{{"ids", {Batch}}, {"values", {{"state", "draft"}}}});
			CHECK(Written.Status >= 400);
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(StateOf(Env["stock.picking.batch"].Browse({Batch})), "done"); });
		});

		Run("stock batch: with every transfer cancelled it is cancelled, and one of no transfers does not start", []
		{
			const FBatchWorld World;
			const st_id Only = World.Ready({{World.Product, 2}});
			const st_id Batch = FBatchWorld::Batch({Only});
			AsSystem([&](FEnv& Env)
			{
				Env["stock.picking"].Browse({Only}).Call(CancelTransfer);
				CHECK_EQ(StateOf(Env["stock.picking.batch"].Browse({Batch})), "cancel");
				const FRecordset Empty = Base::Create(Env["stock.picking.batch"], Env.Vals({{"picking_type_id", FValue::Ref(World.Deliveries)}}));
				CHECK_EQ(StateOf(Empty), "draft");
				CHECK(RefusalOf([&]
				{ Empty.Call(StartBatch); })
				          .starts_with("There is nothing to pick"));
			});
		});

		Run("stock batch: a transfer joins and leaves until the round is over, of the batch's type and company, in a slot of its own", []
		{
			const FBatchWorld World;
			const st_id First = World.Ready({{World.Product, 1}});
			const st_id Second = World.Ready({{World.Product, 1}});
			const st_id Third = World.Ready({{World.Product, 1}});
			const st_id Batch = FBatchWorld::Batch({First, Second}, false);
			AsSystem([&](FEnv& Env)
			{
				const auto Transfer = [&](st_id Id)
				{ return Env["stock.picking"].Browse({Id}); };
				const auto Slot = [&](st_id Id)
				{ return Transfer(Id).Get("batch_slot").AsInt(); };
				Base::Write(Transfer(Second), Env.Vals({{"batch_slot", FValue(1)}})); // the two change places
				CHECK_EQ(Slot(First), 2);
				CHECK_EQ(Slot(Second), 1);
				CHECK(!RefusalOf([&]
				{ Base::Write(Transfer(Second), Env.Vals({{"batch_slot", FValue(0)}})); })
				           .empty());
				Base::Write(Transfer(Second), Env.Vals({{"batch_id", FValue()}}));
				CHECK(Transfer(Second).Get("batch_slot").IsNull() || Slot(Second) == 0);
				Base::Write(Transfer(Third), Env.Vals({{"batch_id", FValue::Ref(Batch)}}));
				CHECK_EQ(Slot(Third), 1); // the lowest free
				CHECK_EQ(Env["stock.picking.batch"].Browse({Batch}).Get("picking_count").AsInt(), 2);
				const st_id Receipt = Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref(World.Receipts)}, {"location_id", FValue::Ref(World.Vendors)}, {"location_dest_id", FValue::Ref(World.Shelf)}})).Id();
				CHECK(RefusalOf([&]
				{ Base::Write(Transfer(Receipt), Env.Vals({{"batch_id", FValue::Ref(Batch)}})); })
				          .starts_with("The transfers of a batch are all"));
				const FRecordset Round = Env["stock.picking.batch"].Browse({Batch});
				const auto Asked = [&]
				{ return RowOf(Env, Batch, World.Product).Get("quantity").AsFloat(); };
				Round.Call(StartBatch);
				CHECK_EQ(Asked(), 2.0);
				Base::Write(Transfer(Second), Env.Vals({{"batch_id", FValue::Ref(Batch)}})); // as in Odoo: onto the picker's list
				CHECK_EQ(Slot(Second), 3);
				CHECK(Transfer(Second).Get("being_picked").AsBool());
				CHECK_EQ(Asked(), 3.0);
				Base::Write(Transfer(First), Env.Vals({{"batch_id", FValue()}}));
				CHECK_EQ(BatchOf(Env, First), 0);
				CHECK(!Transfer(First).Get("being_picked").AsBool());
				CHECK_EQ(Asked(), 2.0);
				CHECK_EQ(StateOf(Round), "in_progress");
				Round.Call(CallOff);
				CHECK(RefusalOf([&]
				{ Base::Write(Transfer(First), Env.Vals({{"batch_id", FValue::Ref(Batch)}})); })
				          .starts_with("This batch is over"));
				CHECK_EQ(BatchOf(Env, First), 0);
			});
		});

		// Odoo's test_batch_merge: one alone and one under way are refused; of three, the first stays, and says what the one planned first said.
		Run("stock batch: several become the first of them, with the person and the note of the one planned first", []
		{
			const FBatchWorld World;
			const std::vector<st_id> Transfers = {World.Ready({{World.Product, 1}}), World.Ready({{World.Product, 1}}), World.Ready({{World.Desk, 1}}), World.Ready({{World.Desk, 1}})};
			const st_id First = FBatchWorld::Batch({Transfers.at(0)}, false);
			const st_id Second = FBatchWorld::Batch({Transfers.at(1)}, false);
			const st_id Third = FBatchWorld::Batch({Transfers.at(2)}, false);
			const st_id Started = FBatchWorld::Batch({Transfers.at(3)});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Batches = Env["stock.picking.batch"];
				const auto Refusal = [&](const std::vector<st_id>& Of)
				{ return RefusalOf([&]
				  { Batches.Browse(Of).Call(MergeBatches); }); };
				CHECK(Refusal({First}).starts_with("Choose two batches"));
				CHECK(Refusal({First, Started}).starts_with("Only batches that have not started"));
				const st_id Incoming = Base::Create(Batches, Env.Vals({{"picking_type_id", FValue::Ref(World.Receipts)}})).Id();
				CHECK(Refusal({First, Incoming}).starts_with("Only batches of one operation type"));
				Base::Write(Batches.Browse({First}), Env.Vals({{"note", "Take the small cart"}}));
				Base::Write(Batches.Browse({Second}), Env.Vals({{"note", "Mind the wet floor"}, {"user_id", FValue::Ref(Env.Ref("base.user_admin").Id())}}));
				Base::Write(Env["stock.picking"].Browse({Transfers.at(1)}), Env.Vals({{"scheduled_date", FValue(Now().AddDays(-1))}}));
				const st_id Over = Base::Create(Batches, Env.Vals({{"picking_type_id", FValue::Ref(World.Deliveries)}})).Id();
				Batches.Browse({Over}).Call(CallOff);
				CHECK(Refusal({First, Over}).starts_with("A batch that is done or cancelled"));
				CHECK(!Batches.Browse({First, Second, Third}).Call(MergeBatches).empty());
				const FRecordset Merged = Batches.Browse({First});
				CHECK_EQ(Batches.Browse({First, Second, Third}).Exists().Ids(), std::vector<st_id>({First}));
				CHECK_EQ(Merged.Get("picking_count").AsInt(), 3);
				CHECK_EQ(StateOf(Merged), "draft");
				CHECK_EQ(Merged.Get("note").AsStr(), "Mind the wet floor");
				CHECK_EQ(Merged.Related("user_id").Id(), Env.Ref("base.user_admin").Id());
				CHECK_EQ(Merged.Get("scheduled_date").AsInt(), Env["stock.picking"].Browse({Transfers.at(1)}).Get("scheduled_date").AsInt());
				std::set<int64_t> Slots;
				for (const FRecordset&& Transfer : Merged.Related("picking_ids"))
				{
					Slots.insert(Transfer.Get("batch_slot").AsInt());
				}
				CHECK(Slots == std::set<int64_t>({1, 2, 3}));
			});
		});

		Run("stock batch: a day typed on it is every open transfer's, the earliest of theirs is its own, and a finished one keeps its day", []
		{
			const FBatchWorld World;
			const st_id One = World.Ready({{World.Product, 1}});
			const st_id Two = World.Ready({{World.Product, 1}});
			const st_id Batch = FBatchWorld::Batch({One, Two});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Round = Env["stock.picking.batch"].Browse({Batch});
				const auto DayOf = [](const FRecordset& Record)
				{ return Record.Get("scheduled_date").AsDatetime().ToString(); };
				const FRecordset First = Env["stock.picking"].Browse({One});
				const FRecordset Second = Env["stock.picking"].Browse({Two});
				const FDatetimeValue Typed = FDatetimeValue::Of(2030, 5, 6, 7, 8, 9);
				Base::Write(Round, Env.Vals({{"scheduled_date", FValue(Typed)}}));
				CHECK_EQ((FStrings{DayOf(Round), DayOf(First), DayOf(Second)}), FStrings(3, Typed.ToString()));
				const FDatetimeValue Earlier = FDatetimeValue::Of(2030, 1, 2, 3, 4, 5);
				Base::Write(Second, Env.Vals({{"scheduled_date", FValue(Earlier)}}));
				CHECK_EQ(DayOf(Round), Earlier.ToString());
				Base::Write(Round, Env.Vals({{"scheduled_date", FValue()}}));
				CHECK_EQ((FStrings{DayOf(Round), DayOf(First)}), (FStrings{Earlier.ToString(), Typed.ToString()}));
				Round.Call(CallOff);
				CHECK(!RefusalOf([&]
				{ Base::Write(Round, Env.Vals({{"scheduled_date", FValue(Typed)}})); })
				           .empty());
			});
		});

		Run("stock batch: two under way become one, and what was picked for either stays picked", []
		{
			const FBatchWorld World;
			const st_id One = World.Ready({{World.Product, 1}});
			const st_id Two = World.Ready({{World.Product, 2}});
			const st_id First = FBatchWorld::Batch({One});
			const st_id Second = FBatchWorld::Batch({Two});
			AsSystem([&](FEnv& Env)
			{
				Pick(Env, RowOf(Env, Second, World.Product), 2);
				Env["stock.picking.batch"].Browse({First, Second}).Call(MergeBatches);
				CHECK(Env["stock.picking.batch"].Browse({Second}).Exists().IsEmpty());
				CHECK_EQ(StateOf(Env["stock.picking.batch"].Browse({First})), "in_progress");
				const FRecordset Row = RowOf(Env, First, World.Product);
				CHECK_EQ(Row.Get("quantity").AsFloat(), 3.0);
				CHECK_EQ(Row.Get("quantity_picked").AsFloat(), 2.0);
				CHECK_EQ(BatchOf(Env, Two), First);
				CHECK(Env["stock.picking"].Browse({Two}).Get("being_picked").AsBool());
			});
		});

		Run("stock batch: called off or deleted, it lets its transfers go; one under way is not deleted", []
		{
			const FBatchWorld World;
			const st_id First = World.Ready({{World.Product, 2}});
			const st_id Second = World.Ready({{World.Product, 2}});
			const st_id Batch = FBatchWorld::Batch({First});
			const st_id Draft = FBatchWorld::Batch({Second}, false);
			AsSystem([&](FEnv& Env)
			{
				Pick(Env, RowOf(Env, Batch, World.Product), 1);
				CHECK(!RefusalOf([&]
				{ Base::Unlink(Env["stock.picking.batch"].Browse({Batch})); })
				           .empty());
				Env["stock.picking.batch"].Browse({Batch}).Call(CallOff);
				CHECK_EQ(StateOf(Env["stock.picking.batch"].Browse({Batch})), "cancel");
				CHECK_EQ(BatchOf(Env, First), 0);
				CHECK(!Env["stock.picking"].Browse({First}).Get("being_picked").AsBool());
				CHECK(HeldFor(Env, First) == std::make_pair(1.0, 1.0)); // what was picked stays marked
				CHECK(RowsOf(Env, Batch).IsEmpty());
				CHECK(!RefusalOf([&]
				{ Env["stock.picking.batch"].Browse({Batch}).Call(CallOff); })
				           .empty());
				Base::Unlink(Env["stock.picking.batch"].Browse({Draft}));
				CHECK_EQ(BatchOf(Env, Second), 0);
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({Second})), "assigned");
			});
		});

		Run("stock batch: once started, its transfers take no new moves, by hand or by a confirmation; before, they do", []
		{
			const FBatchWorld World;
			st_id Open = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1)});
				Move.Call(Stock::ConfirmMoves);
				Open = Move.Related("picking_id").Id();
				Env.Commit();
			});
			const st_id Batch = FBatchWorld::Batch({Open}, false);
			const auto Confirmed = [&](FEnv& Env)
			{
				const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1)});
				Move.Call(Stock::ConfirmMoves);
				return Move.Related("picking_id").Id();
			};
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Confirmed(Env), Open);
				Env["stock.picking.batch"].Browse({Batch}).Call(StartBatch);
				CHECK(Confirmed(Env) != Open);
				const FRecordset LooseMove = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1)});
				CHECK(RefusalOf([&]
				{ Base::Write(LooseMove, Env.Vals({{"picking_id", FValue::Ref(Open)}})); })
				          .starts_with("This transfer is being picked"));
				CHECK(RefusalOf([&]
				{ Base::Create(Env["stock.move.line"], Env.Vals({{"picking_id", FValue::Ref(Open)}, {"company_id", FValue::Ref(World.Company)}, {"product_id", FValue::Ref(World.Desk)}, {"uom_id", FValue::Ref(World.Units)}, {"quantity", FValue(1.0)}, {"location_id", FValue::Ref(World.Far)}, {"location_dest_id", FValue::Ref(World.Customers)}})); })
				          .starts_with("This transfer is being picked"));
			});
		});
	}

	void PickTests()
	{
		Run("stock batch: the lines of all transfers are merged by place and product, in walking order, with their slots", []
		{
			const FBatchWorld World;
			const st_id First = World.Ready({{World.Desk, 1}, {World.Product, 2}});
			const st_id Second = World.Ready({{World.Product, 3}});
			const st_id Batch = FBatchWorld::Batch({First, Second});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Rows = RowsOf(Env, Batch);
				CHECK_EQ(Rows.Ids().size(), size_t(2));
				CHECK_EQ(Rows[0].Related("location_id").Id(), World.Near); // the place's sequence, not its name
				CHECK_EQ(Rows[1].Related("location_id").Id(), World.Far);
				CHECK_EQ(Rows[0].Get("quantity").AsFloat(), 5.0);
				CHECK_EQ(TextIn(Rows[0], "slots"), "#1: 2, #2: 3");
				CHECK_EQ(TextIn(Rows[1], "slots"), "#1: 1");
				CHECK_EQ(TextIn(Rows[0], "pick_state"), "to_pick");
				CHECK_EQ(Env["stock.picking.batch"].Browse({Batch}).Get("line_count").AsInt(), 2);
			});
		});

		Run("stock batch: what is picked is written to each transfer's lines, and the last slots go short", []
		{
			const FBatchWorld World;
			const st_id First = World.Ready({{World.Product, 2}});
			const st_id Second = World.Ready({{World.Product, 3}});
			const st_id Batch = FBatchWorld::Batch({First, Second});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Row = RowOf(Env, Batch, World.Product);
				Pick(Env, Row, 4);
				CHECK(HeldFor(Env, First) == std::make_pair(2.0, 0.0));
				CHECK(HeldFor(Env, Second) == std::make_pair(2.0, 1.0));
				CHECK_EQ(TextIn(Row, "pick_state"), "short");
				CHECK_EQ(Row.Get("quantity").AsFloat(), 5.0);
				CHECK(FEngineWorld::OnShelf(Env, World.Near, World.Product) == std::make_pair(10.0, 5.0)); // all still held back
				Pick(Env, Row, 1);                                                                         // said otherwise
				CHECK(HeldFor(Env, First) == std::make_pair(1.0, 1.0));
				CHECK(HeldFor(Env, Second) == std::make_pair(0.0, 3.0));
				Row.Call(PickAll);
				CHECK(HeldFor(Env, Second) == std::make_pair(3.0, 0.0));
				CHECK_EQ(TextIn(Row, "pick_state"), "picked");
				CHECK(!Row.Get("picked_by").IsNull() && !Row.Get("picked_on").IsNull());
				CHECK_EQ(Env["stock.picking.batch"].Browse({Batch}).Get("picked_count").AsInt(), 1);
				Row.Call(PickNone);
				CHECK(HeldFor(Env, First) == std::make_pair(0.0, 2.0));
				CHECK(Row.Get("picked_by").IsNull());
				CHECK(FEngineWorld::OnShelf(Env, World.Near, World.Product) == std::make_pair(10.0, 5.0));
			});
		});

		Run("stock batch: the picker may say which slot goes short", []
		{
			const FBatchWorld World;
			const st_id First = World.Ready({{World.Product, 2}});
			const st_id Second = World.Ready({{World.Product, 3}});
			const st_id Batch = FBatchWorld::Batch({First, Second});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Row = RowOf(Env, Batch, World.Product);
				const FRecordset Slots = Row.Related("slot_ids");
				CHECK_EQ(Slots.Ids().size(), size_t(2));
				CHECK_EQ(Slots[1].Related("picking_id").Id(), Second);
				Pick(Env, Slots[1], 3);
				CHECK(HeldFor(Env, First) == std::make_pair(0.0, 2.0));
				CHECK(HeldFor(Env, Second) == std::make_pair(3.0, 0.0));
				CHECK_EQ(Row.Get("quantity_picked").AsFloat(), 3.0);
				CHECK(RefusalOf([&]
				{ Pick(Env, Row, 6); })
				          .starts_with("Only 5 are asked for")); // for which of the two?
				Pick(Env, Slots[0], 4);
				CHECK(HeldFor(Env, First) == std::make_pair(4.0, 0.0));
				CHECK(HeldFor(Env, Second) == std::make_pair(3.0, 0.0));
				CHECK_EQ(Row.Get("quantity").AsFloat(), 7.0);
				CHECK(FEngineWorld::OnShelf(Env, World.Near, World.Product) == std::make_pair(10.0, 7.0));
			});
		});

		Run("stock batch: more than asked for can be picked, and what the shelf does not have does not go out; saying less later holds no more than was asked", []
		{
			const FBatchWorld World;
			const st_id Only = World.Ready({{World.Product, 2}});
			const st_id Batch = FBatchWorld::Batch({Only});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Row = RowOf(Env, Batch, World.Product);
				const auto Held = [&]
				{ return FEngineWorld::OnShelf(Env, World.Near, World.Product).second; };
				Pick(Env, Row, 5);
				CHECK(HeldFor(Env, Only) == std::make_pair(5.0, 0.0));
				CHECK_EQ(TextIn(Row, "pick_state"), "picked");
				CHECK_EQ(Held(), 5.0);
				Pick(Env, Row, 11); // ten are there
				CHECK_EQ(Held(), 10.0);
				CHECK(RefusalOf([&]
				{ Env.Atomic([&]
				  { Env["stock.picking"].Browse({Only}).Call(Stock::ValidateTransfer); }); })
				          .starts_with("There is not enough stock of Lamp"));
				Pick(Env, Row, 4);
				CHECK(HeldFor(Env, Only) == std::make_pair(4.0, 0.0));
				CHECK_EQ(Held(), 4.0);
				Pick(Env, Row, 1);
				CHECK(HeldFor(Env, Only) == std::make_pair(1.0, 1.0));
				CHECK_EQ(Held(), 2.0);
				Pick(Env, Row, 3);
				Row.Call(PickNone);
				CHECK(HeldFor(Env, Only) == std::make_pair(0.0, 2.0));
				CHECK_EQ(Held(), 2.0);
			});
		});

		Run("stock batch: goods taken from another shelf make a stop there, and the first one goes", []
		{
			const FBatchWorld World;
			World.Receive(4, World.Product, World.Far);
			const st_id Only = World.Ready({{World.Product, 2}});
			const st_id Batch = FBatchWorld::Batch({Only});
			AsSystem([&](FEnv& Env) { // whichever of the two shelves it was held on
				const FRecordset Row = RowOf(Env, Batch, World.Product);
				const st_id From = Row.Related("location_id").Id();
				const st_id To = (From == World.Near) ? World.Far : World.Near;
				const FVals Opened = Row.Call(TMethod<FVals()>{"action_stop_lines"});
				CHECK_EQ(Opened.Get("res_ids").Count(), 1U);
				const FRecordset Line = Env["stock.move.line"].Browse({Opened.Get("res_ids").IdAt(0)});
				Base::Write(Line, Env.Vals({{"location_id", FValue::Ref(To)}}));
				CHECK_EQ(FEngineWorld::OnShelf(Env, From, World.Product).second, 0.0);
				CHECK_EQ(FEngineWorld::OnShelf(Env, To, World.Product).second, 2.0);
				const FRecordset Now = RowOf(Env, Batch, World.Product); // the one stop there is
				CHECK_EQ(Now.Related("location_id").Id(), To);
				Pick(Env, Now, 2);
				CHECK(HeldFor(Env, Only) == std::make_pair(2.0, 0.0));
			});
			CHECK(On(World.AsNobody, "stock.picking.batch.line", "call/action_stop_lines", FJsonDoc{{"ids", {1}}}).Status >= 400);
		});

		Run("stock batch: nothing finer than the unit is counted in is picked, nor less than nothing, nor by whom may not", []
		{
			const FBatchWorld World;
			const st_id Only = World.Ready({{World.Product, 2}});
			const st_id Batch = FBatchWorld::Batch({Only});
			st_id Row = 0;
			AsSystem([&](FEnv& Env)
			{
				Row = RowOf(Env, Batch, World.Product).Id();
				CHECK(RefusalOf([&]
				{ Pick(Env, RowsOf(Env, Batch), 2.005); })
				          .starts_with("This quantity is finer"));
				CHECK(RefusalOf([&]
				{ Pick(Env, RowsOf(Env, Batch), -1); })
				          .starts_with("The quantity picked is nothing or more"));
			});
			const auto Say = [&](const Strata::Server::FHeaders& Who, const char* Field, double Quantity)
			{ return On(Who, "stock.picking.batch.line", "write", FJsonDoc{{"ids", {Row}}, {"values", {{Field, Quantity}}}}).Status; };
			CHECK(Say(World.AsNobody, "quantity_picked", 1) >= 400);
			CHECK(Say(World.AsClerk, "quantity", 1) >= 400);
			CHECK_EQ(Say(World.AsClerk, "quantity_picked", 1), 200);
			AsSystem([&](FEnv& Env)
			{
				CHECK(HeldFor(Env, Only) == std::make_pair(1.0, 1.0));
				CHECK_EQ(Env["stock.picking.batch.line"].Browse({Row}).Related("picked_by").Id(), World.Sal);
			});
		});

		Run("stock batch: a transfer cancelled meanwhile leaves the picker's line, which then wants a number said", []
		{
			const FBatchWorld World;
			const st_id First = World.Ready({{World.Product, 2}});
			const st_id Second = World.Ready({{World.Product, 3}});
			const st_id Batch = FBatchWorld::Batch({First, Second});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Row = RowOf(Env, Batch, World.Product);
				Env["stock.picking"].Browse({First}).Call(CancelTransfer);
				CHECK_EQ(Row.Get("quantity").AsFloat(), 3.0);
				CHECK_EQ(TextIn(Row, "slots"), "#2: 3");
				CHECK(Row.Get("changed").AsBool());
				CHECK(RefusalOf([&]
				{ Row.Call(PickAll); })
				          .starts_with("The quantity asked for changed"));
				Pick(Env, Row, 3);
				CHECK(!Row.Get("changed").AsBool());
				CHECK(HeldFor(Env, Second) == std::make_pair(3.0, 0.0));
			});
		});

		Run("stock batch: a transfer finished by itself keeps what it had, whatever is said of the line afterwards", []
		{
			const FBatchWorld World;
			const st_id First = World.Ready({{World.Product, 2}});
			const st_id Second = World.Ready({{World.Product, 3}});
			const st_id Batch = FBatchWorld::Batch({First, Second});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Row = RowOf(Env, Batch, World.Product);
				Env["stock.picking"].Browse({First}).Call(Stock::ValidateTransfer);
				CHECK_EQ(Row.Get("quantity").AsFloat(), 5.0);
				CHECK_EQ(Row.Get("quantity_picked").AsFloat(), 2.0);
				CHECK(RefusalOf([&]
				{ Pick(Env, Row, 1); })
				          .starts_with("More than that went out already"));
				Pick(Env, Row, 4);
				CHECK(HeldFor(Env, First) == std::make_pair(2.0, 0.0));
				CHECK(HeldFor(Env, Second) == std::make_pair(2.0, 1.0));
			});
		});
	}

	void FinishTests()
	{
		Run("stock batch: finishing moves what was picked, sends the rest to a backorder, and lets go of whom nothing was picked for", []
		{
			const FBatchWorld World;
			const st_id First = World.Ready({{World.Product, 2}});
			const st_id Second = World.Ready({{World.Product, 3}});
			const st_id Third = World.Ready({{World.Desk, 1}});
			const st_id Batch = FBatchWorld::Batch({First, Second, Third});
			AsSystem([&](FEnv& Env)
			{
				Pick(Env, RowOf(Env, Batch, World.Product), 4);
				const std::string Told = FinishBatch(Env, Batch);
				CHECK(Told.starts_with("Transfers done: 2."));
				CHECK(Told.find(TextIn(Env["stock.picking"].Browse({Third}), "name")) != std::string::npos);
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({First})), "done");
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({Second})), "done");
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({Third})), "assigned"); // not cancelled, on its own again
				CHECK_EQ(BatchOf(Env, Third), 0);
				CHECK_EQ(StateOf(Env["stock.picking.batch"].Browse({Batch})), "done");
				const FRecordset Backorder = Base::Search(Env["stock.picking"], FDomain{{.Field = "backorder_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Second)}});
				CHECK_EQ(Backorder.Ids().size(), size_t(1));
				CHECK(HeldFor(Env, Backorder.Id()) == std::make_pair(0.0, 1.0));
				CHECK(Backorder.Related("batch_id").IsEmpty());
				CHECK(FEngineWorld::OnShelf(Env, World.Near, World.Product) == std::make_pair(6.0, 1.0));
				CHECK_EQ(RowOf(Env, Batch, World.Product).Get("quantity_picked").AsFloat(), 4.0); // what was done stays to be read
				CHECK(!RefusalOf([&]
				{ FinishBatch(Env, Batch); })
				           .empty());
			});
		});

		Run("stock batch: finishing with nothing picked does all that is held back; the rest is cancelled when so chosen", []
		{
			const FBatchWorld World;
			const st_id First = World.Ready({{World.Product, 2}});
			const st_id Second = World.Ready({{World.Desk, 12}});
			const st_id Batch = FBatchWorld::Batch({First, Second});
			AsSystem([&](FEnv& Env)
			{
				FinishBatch(Env, Batch, WithoutBackorders);
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({First})), "done");
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({Second})), "done");
				CHECK(Base::Search(Env["stock.picking"], FDomain{{.Field = "backorder_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Second)}}).IsEmpty());
				CHECK(FEngineWorld::OnShelf(Env, World.Far, World.Desk) == std::make_pair(0.0, 0.0));
			});
		});

		Run("stock batch: of a package that was to go whole, what is picked goes loose when something of it stays", []
		{
			const FBatchWorld World;
			const st_id Whole = World.Ready({{World.Product, 1}});
			const st_id Opened = World.Ready({{World.Product, 3}});
			AsSystem([&](FEnv& Env) { // two boxes on the near shelf, one for each transfer
				for (const auto& [Transfer, Quantity] : {std::pair(Whole, 1.0), std::pair(Opened, 3.0)})
				{
					const FRecordset Box = Base::Create(Env["stock.package"], Env.Vals({{"name", "Box " + std::to_string(Transfer)}}));
					const FRecordset In = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Near, World.Receipts, Quantity)});
					Base::Write(FEngineWorld::MakeLine(Env, In, World.Vendors, Quantity), Env.Vals({{"result_package_id", FValue::Ref(Box.Id())}}));
					In.Call(Stock::FinishMoves, false);
					Base::Write(Env["stock.picking"].Browse({Transfer}).Related("move_line_ids"), Env.Vals({{"package_id", FValue::Ref(Box.Id())}, {"result_package_id", FValue::Ref(Box.Id())}}));
				}
				Env.Commit();
			});
			const st_id Batch = FBatchWorld::Batch({Whole, Opened});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Rows = RowsOf(Env, Batch);
				CHECK_EQ(Rows.Ids().size(), size_t(2)); // each package is a stop of its own
				for (const FRecordset&& Row : Rows)
				{
					Pick(Env, Row, 1);
				}
				FinishBatch(Env, Batch);
				const auto BoxOf = [&](st_id Transfer)
				{ return Env["stock.picking"].Browse({Transfer}).Related("move_line_ids").Filtered([](const FRecordset& Line)
				  { return StateOf(Line) == "done"; })
					  .Related("result_package_id"); };
				CHECK(!BoxOf(Whole).IsEmpty());
				CHECK(BoxOf(Opened).IsEmpty());
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({Opened})), "done");
			});
		});

		Run("stock batch: of a pallet named to go whole, the box picked goes and the pallet stays with the others", []
		{
			const FBatchWorld World;
			st_id Pallet = 0;
			st_id Transfer = 0;
			std::vector<st_id> Boxes;
			AsSystem([&](FEnv& Env)
			{
				Pallet = Base::Create(Env["stock.package"], Env.Vals({{"name", "Pallet"}})).Id();
				for (const double Quantity : {1.0, 2.0})
				{
					const FRecordset Box = Base::Create(Env["stock.package"], Env.Vals({{"name", "Box"}, {"parent_package_id", FValue::Ref(Pallet)}}));
					const FRecordset In = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Near, World.Receipts, Quantity)});
					Base::Write(FEngineWorld::MakeLine(Env, In, World.Vendors, Quantity), Env.Vals({{"result_package_id", FValue::Ref(Box.Id())}}));
					In.Call(Stock::FinishMoves, false);
					Boxes.push_back(Box.Id());
				}
				Transfer = Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref(World.Deliveries)}, {"location_id", FValue::Ref(World.Shelf)}, {"location_dest_id", FValue::Ref(World.Customers)}, {"package_ids", FValue::Ids(&Pallet, 1)}})).Id();
				Env["stock.picking"].Browse({Transfer}).Call(ConfirmTransfer);
				Env.Commit();
			});
			const st_id Batch = FBatchWorld::Batch({Transfer});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Taken = Env["stock.package"].Browse({Boxes.at(0)});
				const FRecordset Left = Env["stock.package"].Browse({Boxes.at(1)});
				Pick(Env, RowsOf(Env, Batch).Filtered([&](const FRecordset& Row)
				{ return Row.Related("package_id").Id() == Boxes.at(0); }),
				     1);
				FinishBatch(Env, Batch);
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({Transfer})), "done");
				CHECK(Env["stock.picking"].Browse({Transfer}).Related("package_ids").IsEmpty());
				CHECK_EQ(Taken.Related("location_id").Id(), World.Customers);
				CHECK(Taken.Related("parent_package_id").IsEmpty());
				CHECK_EQ(Left.Related("location_id").Id(), World.Near);
				CHECK_EQ(Left.Related("parent_package_id").Id(), Pallet);
			});
		});

		Run("stock batch: switched off, open batches are called off, what was picked stays picked and the transfers take new products", []
		{
			const FBatchWorld World;
			const st_id First = World.Ready({{World.Product, 2}});
			const st_id Second = World.Ready({{World.Product, 2}});
			const st_id Third = World.Ready({{World.Product, 1}});
			const st_id Started = FBatchWorld::Batch({First});
			const st_id Draft = FBatchWorld::Batch({Second}, false);
			const st_id Over = FBatchWorld::Batch({Third});
			AsSystem([&](FEnv& Env)
			{
				Pick(Env, RowOf(Env, Started, World.Product), 1);
				FinishBatch(Env, Over);
				Env.Commit();
			});
			World.SwitchParts({{"group_uom", true}}); // another switch leaves them alone
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(StateOf(Env["stock.picking.batch"].Browse({Started})), "in_progress"); });
			World.SwitchBatching(false);
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(StateOf(Env["stock.picking.batch"].Browse({Started})), "cancel");
				CHECK_EQ(StateOf(Env["stock.picking.batch"].Browse({Draft})), "cancel");
				CHECK_EQ(StateOf(Env["stock.picking.batch"].Browse({Over})), "done"); // what was done stays
				CHECK_EQ(BatchOf(Env, Third), Over);
				for (const st_id Transfer : {First, Second})
				{
					CHECK_EQ(BatchOf(Env, Transfer), 0);
					CHECK_EQ(StateOf(Env["stock.picking"].Browse({Transfer})), "assigned");
				}
				CHECK(HeldFor(Env, First) == std::make_pair(1.0, 1.0));
				const FRecordset Added = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1, 0, World.Desk)});
				Base::Write(Added, Env.Vals({{"picking_id", FValue::Ref(First)}}));
				CHECK_EQ(Added.Related("picking_id").Id(), First);
			});
		});

		Run("stock batch: an operation type that always keeps the rest makes a backorder without a question", []
		{
			const FBatchWorld World;
			World.SetType({{"create_backorder", "always"}});
			const st_id Only = World.Ready({{World.Product, 12}});
			const st_id Batch = FBatchWorld::Batch({Only});
			AsSystem([&](FEnv& Env)
			{
				CHECK(!Env["stock.picking.batch"].Browse({Batch}).Call(ValidateBatch).Has("type")); // asks nothing and has nothing to tell
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({Only})), "done");
				CHECK_EQ(Base::Search(Env["stock.picking"], FDomain{{.Field = "backorder_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Only)}}).Ids().size(), size_t(1));
			});
		});

		Run("stock batch: a transfer that cannot be done is named and left whole, and the others go", []
		{
			const FBatchWorld World;
			const st_id Good = World.Ready({{World.Product, 2}});
			const st_id Bad = World.Ready({{World.Product, 1}});
			AsSystem([&](FEnv& Env) { // two desks said to be taken from where none are
				const FRecordset Line = FEngineWorld::MakeLine(Env, Env["stock.picking"].Browse({Bad}).Related("move_ids"), World.Output, 2);
				CHECK_EQ(Line.Get("quantity_held").AsFloat(), 0.0);
				Env.Commit();
			});
			const st_id Batch = FBatchWorld::Batch({Good, Bad});
			AsSystem([&](FEnv& Env)
			{
				const std::string Told = FinishBatch(Env, Batch);
				CHECK(Told.starts_with("Transfers done: 1."));
				CHECK(Told.find(TextIn(Env["stock.picking"].Browse({Bad}), "name") + " could not be done") != std::string::npos);
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({Good})), "done");
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({Bad})), "assigned");
				CHECK(HeldFor(Env, Bad) == std::make_pair(0.0, 3.0)); // no line of it was even marked
				CHECK_EQ(BatchOf(Env, Bad), Batch);
				CHECK_EQ(StateOf(Env["stock.picking.batch"].Browse({Batch})), "in_progress");
				CHECK(FEngineWorld::OnShelf(Env, World.Near, World.Product) == std::make_pair(8.0, 1.0));
			});
		});

		Run("stock batch: a step in another environment, within one of this thread, is followed at its own end", []
		{
			const FBatchWorld World;
			CHECK(Install({"tmoving"}));
			const st_id Other = World.Ready({{World.Desk, 1}});
			const st_id Batch = FBatchWorld::Batch({Other});
			std::string Within;
			AsSystem([&](FEnv& Env)
			{
				*GWhileMoving = [&]
				{
					AsSystem([&](FEnv& Apart)
					{
						Apart["stock.picking"].Browse({Other}).Call(CancelTransfer);
						Within = StateOf(Apart["stock.picking.batch"].Browse({Batch}));
						Apart.Commit();
					});
				};
				World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1);
			});
			CHECK_EQ(Within, "cancel");
		});

		Run("stock batch: a step that is refused leaves nothing behind: the next one in the same thread is followed at once", []
		{
			const FBatchWorld World;
			const st_id Only = World.Ready({{World.Product, 2}});
			const st_id Batch = FBatchWorld::Batch({Only});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset LooseMove = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1)});
				for (int Nth = 0; Nth < 2; ++Nth)
				{
					CHECK(RefusalOf([&]
					{ Base::Write(LooseMove, Env.Vals({{"picking_id", FValue::Ref(Only)}})); })
					          .starts_with("This transfer is being picked"));
				}
				Env["stock.picking"].Browse({Only}).Call(CancelTransfer); // were the refused step still the outermost, the batch would wait for its end
				CHECK_EQ(StateOf(Env["stock.picking.batch"].Browse({Batch})), "cancel");
			});
		});
	}

	void TogetherTests()
	{
		Run("stock batch: of two who pick the same line at once, the second is told, and nothing counts twice", []
		{
			const FBatchWorld World;
			const st_id First = World.Ready({{World.Product, 2}});
			const st_id Second = World.Ready({{World.Product, 3}});
			const st_id Batch = FBatchWorld::Batch({First, Second});
			st_id Row = 0;
			AsSystem([&](FEnv& Env)
			{ Row = RowOf(Env, Batch, World.Product).Id(); });
			const auto PickThere = [Row](double Quantity)
			{ return [Row, Quantity](FEnv& Env)
			  { Pick(Env, Env["stock.picking.batch.line"].Browse({Row}), Quantity); }; };
			CHECK(AtOnce(PickThere(3), PickThere(5)).starts_with(OnPostgres() ? "This line changed while you were at it: 3 of 5" : ""));
			AsSystem([&](FEnv& Env)
			{
				const auto [Picked, Rest] = HeldFor(Env, First);
				const auto [PickedToo, RestToo] = HeldFor(Env, Second);
				CHECK_EQ(Picked + Rest + PickedToo + RestToo, 5.0);
				CHECK_EQ(Env["stock.picking.batch.line"].Browse({Row}).Get("quantity_picked").AsFloat(), Picked + PickedToo);
				CHECK(FEngineWorld::OnShelf(Env, World.Near, World.Product) == std::make_pair(10.0, 5.0));
			});
		});

		Run("stock batch: two who pick different lines at once both count", []
		{
			const FBatchWorld World;
			const st_id Only = World.Ready({{World.Product, 2}, {World.Desk, 1}});
			const st_id Batch = FBatchWorld::Batch({Only});
			const auto PickOf = [Batch](st_id Item, double Quantity)
			{ return [Batch, Item, Quantity](FEnv& Env)
			  { Pick(Env, RowOf(Env, Batch, Item), Quantity); }; };
			CHECK_EQ(AtOnce(PickOf(World.Product, 2), PickOf(World.Desk, 1)), "");
			AsSystem([&](FEnv& Env)
			{
				CHECK(HeldFor(Env, Only) == std::make_pair(3.0, 0.0));
				CHECK_EQ(Env["stock.picking.batch"].Browse({Batch}).Get("picked_count").AsInt(), 2);
			});
		});

		Run("stock batch: two who pick for different transfers at once both count, and none waits for the other's lines", []
		{
			const FBatchWorld World;
			const st_id First = World.Ready({{World.Product, 2}});
			const st_id Second = World.Ready({{World.Desk, 1}});
			const st_id Batch = FBatchWorld::Batch({First, Second});
			const auto Picks = [Batch](st_id Item, double Quantity)
			{ return [Batch, Item, Quantity](FEnv& Env)
			  {
				  for (const FRecordset&& Line : Base::Search(Env["stock.move.line"], FDomain{{.Field="picking_id.batch_id", .OperatorCode=ST_EQ, .Value=FValue::Ref(Batch)}}))
				  {
					  std::ignore = Line.Get("picked"); // what was read before the wait is not what counts after it
				  }
				  Pick(Env, RowOf(Env, Batch, Item), Quantity); }; };
			if (OnPostgres())
			{ // the other picker keeps their transfer's line, and is about to ask for the batch
				st_id Kept = 0;
				AsSystem([&](FEnv& Env)
				{ Kept = Base::Search(Env["stock.move.line"], FDomain{{.Field = "picking_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Second)}}).Id(); });
				FRowKeeper Other;
				CHECK(Other.Keep("stock_move_line", Kept).empty());
				std::atomic<bool> bDone = false;
				std::thread One([&]
				{
					CHECK_EQ(RefusalOf([&]
					{ AsSystem(Picks(World.Product, 1)); }),
					         "");
					bDone = true;
				});
				CHECK(Becomes([&]
				{ return bDone || SomeoneWaitsForALock(Program().Opened); }));
				CHECK(bDone);
				Other.Commit();
				One.join();
			}
			CHECK_EQ(AtOnce(Picks(World.Product, 2), Picks(World.Desk, 1)), "");
			AsSystem([&](FEnv& Env)
			{
				CHECK(HeldFor(Env, First) == std::make_pair(2.0, 0.0) && HeldFor(Env, Second) == std::make_pair(1.0, 0.0));
				CHECK_EQ(Env["stock.picking.batch"].Browse({Batch}).Get("picked_count").AsInt(), 2);
			});
		});

		Run("stock batch: a pick and a cancel of the transfer at once: the later one is told or the line follows", []
		{
			const FBatchWorld World;
			const st_id First = World.Ready({{World.Product, 2}});
			const st_id Second = World.Ready({{World.Product, 3}});
			const st_id Batch = FBatchWorld::Batch({First, Second});
			const std::string Told = AtOnce([First](FEnv& Env)
			{ Env["stock.picking"].Browse({First}).Call(CancelTransfer); }, [Batch, Item = World.Product](FEnv& Env)
			{
				const FRecordset Row = RowOf(Env, Batch, Item);
				Pick(Env, Row, Row.Get("quantity").AsFloat()); // all that the picker sees
			});
			// In memory they see what is not saved yet: the line that has followed.
			CHECK_EQ(Told.empty(), !OnPostgres());
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(RowOf(Env, Batch, World.Product).Get("quantity").AsFloat(), 3.0);
				CHECK(HeldFor(Env, Second) == (Told.empty() ? std::make_pair(3.0, 0.0) : std::make_pair(0.0, 3.0)));
				CHECK(FEngineWorld::OnShelf(Env, World.Near, World.Product) == std::make_pair(10.0, 3.0));
			});
		});

		Run("stock batch: two transfers of a batch finished at once leave it done", []
		{
			const FBatchWorld World;
			const st_id First = World.Ready({{World.Product, 2}});
			const st_id Second = World.Ready({{World.Desk, 1}});
			const st_id Batch = FBatchWorld::Batch({First, Second});
			CHECK_EQ(AtOnce(ValidateThem({First}), ValidateThem({Second})), "");
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(StateOf(Env["stock.picking.batch"].Browse({Batch})), "done"); });
		});

		Run("stock batch: started while a confirmation waits, its transfer is left alone and the move gets another", []
		{
			const FBatchWorld World;
			st_id Open = 0;
			st_id Late = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1)});
				Move.Call(Stock::ConfirmMoves);
				Open = Move.Related("picking_id").Id();
				Late = World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1);
				Env.Commit();
			});
			const st_id Batch = FBatchWorld::Batch({Open}, false);
			CHECK_EQ(AtOnce([Batch](FEnv& Env)
			{ Env["stock.picking.batch"].Browse({Batch}).Call(StartBatch); }, StepOn(Stock::ConfirmMoves, Late)),
			         "");
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Transfer = Env["stock.move"].Browse({Late}).Related("picking_id");
				CHECK(!Transfer.IsEmpty() && Transfer.Id() != Open);
			});
		});
	}

	void CompanyTests()
	{
		Run("stock batch: another company's batches, lines and slots are not there for a user, and take none of theirs", []
		{
			const FBatchWorld World;
			const st_id Mine = World.Ready({{World.Product, 1}});
			st_id Batch = 0;
			st_id Row = 0;
			st_id Slot = 0;
			st_id Draft = 0;
			AsSystem([&](FEnv& Env) { // South's warehouse, with a round under way
				const FRecordset South = Base::Create(Env["stock.warehouse"], Env.Vals({{"name", "Southern"}, {"code", "STH"}, {"company_id", FValue::Ref(World.South)}}));
				const st_id Type = South.Related("out_type_id").Id();
				const st_id Shelf = South.Related("lot_stock_id").Id();
				const auto Values = [&](st_id From, st_id To, st_id Operation)
				{ return Env.Vals({{"product_id", FValue::Ref(World.Product)}, {"uom_id", FValue::Ref(World.Units)}, {"product_uom_qty", FValue(2.0)}, {"location_id", FValue::Ref(From)}, {"location_dest_id", FValue::Ref(To)}, {"picking_type_id", FValue::Ref(Operation)}, {"company_id", FValue::Ref(World.South)}, {"date", FValue(Now())}}); };
				Base::Create(Env["stock.move"], Values(World.Vendors, Shelf, South.Related("in_type_id").Id())).Call(Stock::FinishMoves, false);
				const FRecordset Move = Base::Create(Env["stock.move"], Values(Shelf, World.Customers, Type));
				Move.Call(Stock::ConfirmMoves);
				Move.Related("picking_id").Call(PutInBatch);
				Batch = Move.Related("picking_id").Related("batch_id").Id();
				Env["stock.picking.batch"].Browse({Batch}).Call(StartBatch);
				Row = RowsOf(Env, Batch).Id();
				Slot = Env["stock.picking.batch.line"].Browse({Row}).Related("slot_ids").Id();
				Draft = Base::Create(Env["stock.picking.batch"], Env.Vals({{"picking_type_id", FValue::Ref(Type)}})).Id();
				CHECK_EQ(Env["stock.picking.batch"].Browse({Draft}).Related("company_id").Id(), World.South);
				Env.Commit();
			});
			const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
			FEnv Sal(Handle.get());
			for (const char* Model : {"stock.picking.batch", "stock.picking.batch.line", "stock.picking.batch.line.slot"})
			{
				CHECK(Base::Search(Sal[Model], FDomain()).IsEmpty());
			}
			for (const char* Method : {"action_start", "action_call_off"})
			{
				CHECK(!RefusalOf([&]
				{ Sal["stock.picking.batch"].Browse({Batch}).CallDynamic(Method); })
				           .empty());
			}
			const std::string Hidden = RefusalOf([&]
			{ Base::Write(Sal["stock.picking"].Browse({Mine}), Sal.Vals({{"batch_id", FValue::Ref(Draft)}})); });
			CHECK_EQ(Hidden, OutOfReach);
			CHECK_EQ(RefusalOf([&]
			{ Base::Write(Sal["stock.picking"].Browse({Mine}), Sal.Vals({{"batch_id", FValue::Ref(999999)}})); }),
			         Hidden); // one not there is answered alike
			CHECK_EQ(RefusalOf([&]
			{ Pick(Sal, Sal["stock.picking.batch.line"].Browse({Row}), 1); }),
			         OutOfReach);
			CHECK_EQ(RefusalOf([&]
			{ Pick(Sal, Sal["stock.picking.batch.line.slot"].Browse({Slot}), 1); }),
			         OutOfReach);
			// Nor is a round of South given to somebody who does not work there.
			AsSystem([&](FEnv& Env)
			{
				CHECK(RefusalOf([&]
				{ Base::Write(Env["stock.picking.batch"].Browse({Draft}), Env.Vals({{"user_id", FValue::Ref(World.Sal)}})); })
				          .starts_with("The person a batch is given to"));
				CHECK_EQ(Env["stock.picking.batch.line"].Browse({Row}).Get("quantity_picked").AsFloat(), 0.0);
			});
		});
	}

	void AppsStockBatchTestsEach()
	{
		RoundTests();
		PickTests();
		FinishTests();
		TogetherTests();
		CompanyTests();
	}
} // namespace

extern const FArea AppsStockBatchTests;
constinit const FArea AppsStockBatchTests("stock batches", {&AppTmoving}, AppsStockBatchTestsEach);
