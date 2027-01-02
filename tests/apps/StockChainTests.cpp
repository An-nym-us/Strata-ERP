// Chains of moves: what the rules make when a move is confirmed, how parts of it go on step by step, what a change or a
// cancel of one end does to the rest, goods that wait for their order, supply between warehouses, dates, and two at once.
#include "StockChainWorld.h"
#include "Harness.h"
#include "StockReturnWorld.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockMoves.h"
#include "stock/StockSteps.h"
#include "worlds/LoginWorld.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockChainWorld;

namespace
{
	size_t CountOf(const FEnv& Env, const char* Model, FDomain Domain)
	{
		return Base::Search(Env[Model], std::move(Domain)).Ids().size();
	}
	int64_t MicrosOf(const FRecordset& One, const char* Field)
	{
		return One.Get(Field).AsDatetime().Micros;
	}
	constexpr int64_t Day = 86400000000;

	void DeliveryTests()
	{
		Run("stock chain: a need is answered step by step from the shelves, the moves of one document together in one transfer for each step", []
		{
			const FChainWorld World("one_step", "pick_pack_ship", EDeliverySteps::AllAtOnce);
			World.Receive(10);
			World.Receive(4, World.Desk);
			AsSystem([&](FEnv& Env)
			{
				const st_id Lamps = World.MakeNeed(Env, 5);
				const st_id Desks = World.MakeNeed(Env, 2, World.Desk);
				const st_id Other = World.MakeNeed(Env, 1, 0, 0, 2);
				Env["stock.move"].Browse({Lamps, Desks, Other}).Call(Stock::FulfilNeeds);
				const std::vector<st_id> Lamp = StockChainWorld::FChainWorld::ChainTo(Env, Lamps);
				const std::vector<st_id> Desk = StockChainWorld::FChainWorld::ChainTo(Env, Desks);
				const std::vector<st_id> Next = StockChainWorld::FChainWorld::ChainTo(Env, Other);
				CHECK_EQ(StatesOf(Env, Lamp), "assigned waiting waiting");
				CHECK_EQ(StatesOf(Env, Desk), "assigned waiting waiting");
				const std::array<std::pair<st_id, st_id>, 3> Places{{{World.Shelf, World.Packing}, {World.Packing, World.Door}, {World.Door, World.Customers}}};
				for (size_t Step = 0; Step < 3; ++Step)
				{
					const FRecordset Move = MoveOf(Env, Lamp.at(Step));
					CHECK_EQ(Move.Related("location_id").Id(), Places.at(Step).first);
					CHECK_EQ(Move.Related("location_dest_id").Id(), Places.at(Step).second);
					CHECK_EQ(NumberOf(Move, "product_uom_qty"), 5.0);
					CHECK_EQ(TransferOf(Env, Lamp.at(Step)).Id(), TransferOf(Env, Desk.at(Step)).Id()); // of one document
					CHECK(TransferOf(Env, Lamp.at(Step)).Id() != TransferOf(Env, Next.at(Step)).Id());  // of another
					CHECK_EQ(std::string(TransferOf(Env, Lamp.at(Step)).Get("origin").AsStr()), "SO1");
				}
				CHECK(TransferOf(Env, Lamp.at(0)).Get("user_id").IsNull()); // whoever takes it
				CheckStockHolds(Env);
			});
		});

		Run("stock chain: a part done at each step goes on, and the rest follows by its backorders, until all is handed over", []
		{
			const FChainWorld World("one_step", "pick_pack_ship", EDeliverySteps::AllAtOnce);
			World.Receive(10);
			AsSystem([&](FEnv& Env)
			{
				const std::vector<st_id> Chain = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 10));
				DoSome(Env, Chain.at(0), 6);
				CHECK_EQ(StatesOf(Env, Chain), "done partially_available waiting");
				CHECK_EQ(NumberOf(MoveOf(Env, Chain.at(1)), "quantity"), 6.0);
				DoSome(Env, Chain.at(1), 4);
				CHECK_EQ(StatesOf(Env, Chain), "done done partially_available");
				DoSome(Env, Chain.at(2), 4);
				CHECK_EQ(StatesOf(Env, Chain), "done done done");
				CheckStockHolds(Env);
				// The rest of every step is open, and goes the same way.
				const FDomain Open{{.Field = "state", .OperatorCode = ST_NE, .Value = "done"}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}};
				for (int Turn = 0; Turn < 6 && CountOf(Env, "stock.move", Open) > 0; ++Turn)
				{
					const FRecordset Ready = Base::Search(Env["stock.picking"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "assigned"}});
					CHECK(!Ready.IsEmpty());
					for (const FRecordset&& Transfer : Ready)
					{
						ValidatePacked(Env, Transfer);
					}
					CheckStockHolds(Env);
				}
				CHECK_EQ(CountOf(Env, "stock.move", Open), size_t(0));
				double HandedOver = 0;
				for (const FRecordset&& Move : Base::Search(Env["stock.move"], FDomain{{.Field = "location_dest_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Customers)}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}}))
				{
					HandedOver += NumberOf(Move, "quantity");
				}
				CHECK(IsNear(HandedOver, 10));
			});
		});

		Run("stock chain: rules that lead back to where they began, and a place no rule brings goods to, are refused with nothing made", []
		{
			const FChainWorld World("one_step", "pick_ship", EDeliverySteps::AllAtOnce);
			st_id Need = 0;
			AsSystem([&](FEnv& Env)
			{
				const st_id Bin = Base::Create(Env["stock.location"], Env.Vals({{"name", "Bin"}, {"company_id", FValue::Ref(World.Company)}, {"location_id", FValue::Ref(World.Output)}})).Id();
				CHECK_ERROR("No rule says how to bring \"Lamp\"", Env["stock.move"].Browse({World.MakeNeed(Env, 1, 0, Bin)}).Call(Stock::FulfilNeeds));
				World.AddRoute(Env, {{World.Output, Bin, World.Receipts, "make_to_order"}, {Bin, World.Output, World.Receipts, "make_to_order"}});
				Need = World.MakeNeed(Env, 1, 0, Bin);
				Env.Commit();
			});
			AsSystem([&](FEnv& Env)
			{
				const size_t Before = CountOf(Env, "stock.move", FDomain());
				const size_t Transfers = CountOf(Env, "stock.picking", FDomain());
				CHECK_ERROR("lead back to where they began", MoveOf(Env, Need).Call(Stock::FulfilNeeds));
				CHECK_EQ(CountOf(Env, "stock.move", FDomain()), Before);
				CHECK_EQ(CountOf(Env, "stock.picking", FDomain()), Transfers);
				CHECK_EQ(StateOf(MoveOf(Env, Need)), "draft");
			});
		});

		Run("stock chain: several hundred needs in one call make their chains in sets, one transfer for each step, all held", []
		{
			const FChainWorld World("one_step", "pick_pack_ship", EDeliverySteps::AllAtOnce);
			World.Receive(1000);
			AsSystem([&](FEnv& Env)
			{
				std::vector<st_id> Needs;
				Needs.reserve(300);
				for (int Index = 0; Index < 300; ++Index)
				{
					Needs.push_back(World.MakeNeed(Env, 1.0 + (Index % 3)));
				}
				Env["stock.move"].Browse(Needs).Call(Stock::FulfilNeeds);
				CHECK_EQ(CountOf(Env, "stock.move", FDomain{{"origin_id", ST_EQ, FValue(int64_t(1))}}), size_t(900));
				CHECK_EQ(CountOf(Env, "stock.picking", FDomain{{"origin_id", ST_EQ, FValue(int64_t(1))}}), size_t(3));
				const FRecordset Pick = TransferOf(Env, StockChainWorld::FChainWorld::ChainTo(Env, Needs.at(0)).at(0));
				CHECK_EQ(StateOf(Pick), "assigned");
				CHECK(World.OnShelf(Env) == std::make_pair(1000.0, 600.0));
				Pick.Call(Stock::ValidateTransfer);
				CHECK_EQ(StateOf(TransferOf(Env, World.ChainTo(Env, Needs.at(0)).at(1))), "assigned");
				CheckStockHolds(Env);
			});
		});
	}

	void ReceiptTests()
	{
		Run("stock chain: what is received goes on to the inspection and the shelves, as much as came, more or less than announced", []
		{
			const FChainWorld World("three_steps");
			AsSystem([&](FEnv& Env)
			{
				const auto AfterOf = [&](st_id Move)
				{ return MoveOf(Env, Move).Related("move_dest_ids"); };
				const st_id Less = World.Announce(Env, 10);
				CHECK_EQ(StateOf(MoveOf(Env, Less)), "assigned");
				CHECK(AfterOf(Less).IsEmpty()); // the next step is made when this one is done
				Base::Write(MoveOf(Env, Less), Env.Vals({{"product_uom_qty", FValue(12.0)}}));
				// 8 come now, 4 are still to come: what came is inspected.
				DoSome(Env, Less, 8);
				const FRecordset Inspect = AfterOf(Less);
				CHECK_EQ(StateOf(Inspect), "assigned");
				CHECK_EQ(Inspect.Related("location_dest_id").Id(), World.Quality);
				CHECK_EQ(NumberOf(Inspect, "product_uom_qty"), 8.0);
				CHECK(AfterOf(Inspect.Id()).IsEmpty());
				// The rest will not come.
				const FRecordset Rest = Base::Search(Env["stock.move"], FDomain{{.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Vendors)}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "assigned"}});
				CHECK_EQ(NumberOf(Rest, "product_uom_qty"), 4.0);
				Rest.Call(Stock::CancelMoves);
				CHECK_EQ(NumberOf(Inspect, "product_uom_qty"), 8.0);
				CHECK_EQ(StateOf(Inspect), "assigned");
				Base::Write(Inspect.Related("move_line_ids"), Env.Vals({{"inspection_result", "accepted"}}));
				Inspect.Call(Stock::FinishMoves, false);
				const FRecordset Store = AfterOf(Inspect.Id());
				CHECK_EQ(StateOf(Store), "assigned");
				CHECK_EQ(NumberOf(Store, "product_uom_qty"), 8.0);
				CHECK_EQ(Store.Related("location_dest_id").Id(), World.Shelf);
				// More comes than was announced.
				const st_id More = World.Announce(Env, 3);
				DoSome(Env, More, 5);
				const FRecordset MoreInspected = AfterOf(More);
				CHECK_EQ(NumberOf(MoreInspected, "product_uom_qty"), 5.0);
				CHECK_EQ(NumberOf(MoreInspected, "quantity"), 5.0);
				CheckStockHolds(Env);
			});
		});

		Run("stock chain: a receipt that is cancelled, or confirmed again, leaves no step after it; one that is done is stored once", []
		{
			const FChainWorld World("two_steps");
			AsSystem([&](FEnv& Env)
			{
				const st_id Receipt = World.Announce(Env, 3);
				MoveOf(Env, Receipt).Call(Stock::ConfirmMoves);
				CHECK(MoveOf(Env, Receipt).Related("move_dest_ids").IsEmpty());
				MoveOf(Env, Receipt).Call(Stock::CancelMoves);
				CHECK_EQ(Base::Search(Env["stock.move"], FDomain()).Num(), uint32_t{1});
				const st_id Second = World.Announce(Env, 3);
				MoveOf(Env, Second).Call(Stock::FinishMoves, false);
				CHECK_EQ(MoveOf(Env, Second).Related("move_dest_ids").Num(), uint32_t{1});
				CHECK_EQ(Base::Search(Env["stock.move"], FDomain()).Num(), uint32_t{3});
			});
		});

		Run("stock chain: a rule without a step of its own takes the goods on in the same move, by its days later", []
		{
			const FChainWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Bin = World.MakePlace(Env, "Bin");
				World.AddRoute(Env, {{World.Shelf, Bin, World.Receipts, "make_to_order"}}, "push");
				Base::Write(Base::Search(Env["stock.rule"], FDomain{{.Field = "location_dest_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Bin)}}), Env.Vals({{"auto", "transparent"}, {"delay", 2}}));
				const FRecordset Receipt = MoveOf(Env, World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 4));
				const int64_t Planned = MicrosOf(Receipt, "date");
				Receipt.Call(Stock::ConfirmMoves);
				CHECK_EQ(Receipt.Related("location_dest_id").Id(), Bin);
				CHECK_EQ(MicrosOf(Receipt, "date"), Planned + (2 * Day));
				CHECK(Receipt.Related("move_dest_ids").IsEmpty());
				Receipt.Call(Stock::FinishMoves, false);
				CHECK(FEngineWorld::OnShelf(Env, Bin, World.Product) == std::make_pair(4.0, 0.0));
			});
		});
	}

	void CancelTests()
	{
		Run("stock chain: an order cancelled at its end cancels the steps before it, and what was brought for it is proposed back to stock", []
		{
			const FChainWorld World("one_step", "pick_pack_ship", EDeliverySteps::AllAtOnce);
			World.Receive(10);
			AsSystem([&](FEnv& Env)
			{
				// Nothing picked yet: all of it ends, and the shelf is free again.
				const std::vector<st_id> Untouched = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 4));
				MoveOf(Env, Untouched.at(2)).Call(Stock::CancelMoves);
				CHECK_EQ(StatesOf(Env, Untouched), "cancel cancel cancel");
				CHECK(World.OnShelf(Env) == std::make_pair(10.0, 0.0));
				// 3 of 5 picked: they lie in the packing zone for nobody.
				const std::vector<st_id> Begun = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 5, 0, 0, 2));
				DoSome(Env, Begun.at(0), 3);
				MoveOf(Env, Begun.at(2)).Call(Stock::CancelMoves);
				CHECK_EQ(StatesOf(Env, Begun), "done cancel cancel");
				CHECK(World.OnShelf(Env) == std::make_pair(7.0, 0.0)); // the backorder of the pick let go
				const FRecordset Back = Base::Search(Env["stock.move"], FDomain{{.Field = "origin_returned_move_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Begun.at(0))}});
				CHECK_EQ(Back.Ids().size(), size_t(1));
				CHECK_EQ(StateOf(Back), "draft"); // proposed: a person decides
				CHECK_EQ(NumberOf(Back, "product_uom_qty"), 3.0);
				CHECK_EQ(Back.Related("location_id").Id(), World.Packing);
				CHECK_EQ(Back.Related("location_dest_id").Id(), World.Shelf);
				CHECK_EQ(std::string(Back.Get("origin").AsStr()), "SO2");
				Back.Related("picking_id").Call(Stock::ValidateTransfer);
				CHECK(World.OnShelf(Env) == std::make_pair(10.0, 0.0));
				CHECK(FEngineWorld::OnShelf(Env, World.Packing, World.Product) == std::make_pair(0.0, 0.0));
				CheckStockHolds(Env);
			});
		});

		Run("stock chain: of two orders one pick was shared by, the other takes what the cancelled one leaves before any goes back", []
		{
			const FChainWorld World("one_step", "pick_ship", EDeliverySteps::AllAtOnce);
			World.Receive(10);
			AsSystem([&](FEnv& Env)
			{
				const st_id Pick = World.MakeMove(Env, World.Shelf, World.Door, 0, 4);
				std::vector<st_id> Ships;
				for (int Index = 0; Index < 2; ++Index)
				{
					Ships.push_back(World.MakeMove(Env, World.Door, World.Customers, 0, 4));
					Base::Write(MoveOf(Env, Ships.back()), Env.Vals({{"move_orig_ids", FValue::Ids(&Pick, 1)}, {"procure_method", "make_to_order"}}));
				}
				Env["stock.move"].Browse({Pick, Ships.at(0), Ships.at(1)}).Call(Stock::ConfirmMoves);
				MoveOf(Env, Pick).Call(Stock::FinishMoves, false);
				CHECK_EQ(StatesOf(Env, Ships), "assigned confirmed"); // the pick is done: the second waits for goods, for no move
				MoveOf(Env, Ships.at(0)).Call(Stock::CancelMoves);
				CHECK_EQ(StatesOf(Env, Ships), "cancel assigned");
				CHECK_EQ(CountOf(Env, "stock.move", FDomain{{"origin_returned_move_id", ST_EQ, FValue::Ref(Pick)}}), size_t(0));
				MoveOf(Env, Ships.at(1)).Call(Stock::CancelMoves);
				const FRecordset Back = Base::Search(Env["stock.move"], FDomain{{.Field = "origin_returned_move_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Pick)}});
				CHECK_EQ(NumberOf(Back, "product_uom_qty"), 4.0);
				// The move back is cancelled: nothing is proposed for it once more.
				Back.Call(Stock::ConfirmMoves);
				Back.Call(Stock::CancelMoves);
				CHECK_EQ(CountOf(Env, "stock.move", FDomain{{"origin_returned_move_id", ST_EQ, FValue::Ref(Pick)}}), size_t(1));
				CheckStockHolds(Env);
			});
		});

		Run("stock chain: stock that waits for an order is not taken from above; a move that starts there takes what nobody holds", []
		{
			const FChainWorld World("one_step", "pick_ship", EDeliverySteps::AllAtOnce);
			World.Receive(4);
			World.Receive(5, 0, World.Door);
			AsSystem([&](FEnv& Env)
			{
				const std::vector<st_id> Order = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 4));
				MoveOf(Env, Order.at(0)).Call(Stock::FinishMoves, false);
				CHECK(FEngineWorld::OnShelf(Env, World.Door, World.Product) == std::make_pair(9.0, 4.0)); // the order's own alone, and the shelf is empty
				const st_id Above = Env["stock.warehouse"].Browse({World.Warehouse}).Related("view_location_id").Id();
				const FRecordset FromAbove = MoveOf(Env, World.MakeMove(Env, Above, World.Customers, 0, 2));
				FromAbove.Call(Stock::ConfirmMoves);
				CHECK_EQ(StateOf(FromAbove), "confirmed");
				CHECK_EQ(NumberOf(FromAbove, "quantity"), 0.0);
				const FRecordset There = MoveOf(Env, World.MakeMove(Env, World.Door, World.Shelf, 0, 9));
				There.Call(Stock::ConfirmMoves);
				CHECK_EQ(StateOf(There), "partially_available");
				CHECK_EQ(NumberOf(There, "quantity"), 5.0); // not the order's four
				CHECK_EQ(StateOf(MoveOf(Env, Order.at(1))), "assigned");
				CheckStockHolds(Env);
			});
		});
	}

	// Every move neither done nor cancelled.
	FDomain StillOpen()
	{
		return {{.Field = "state", .OperatorCode = ST_NE, .Value = "done"}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}};
	}
	// The one open move after another.
	FRecordset OpenAfter(const FEnv& Env, st_id Move)
	{
		const FRecordset After = Base::Search(Env["stock.move"], StillOpen() && FDomain{{.Field = "move_orig_ids", .OperatorCode = ST_EQ, .Value = FValue::Ref(Move)}});
		CHECK_EQ(After.Ids().size(), size_t(1));
		return After;
	}
	// The moves back that were made of what a move brought.
	FRecordset BackOf(const FEnv& Env, st_id Move)
	{
		return Base::Search(Env["stock.move"], FDomain{{.Field = "origin_returned_move_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Move)}});
	}

	// Picks 6 of 10, takes them as far as the customer, and cancels the rest there.
	void CloseWithLess(const char* Steps)
	{
		const FChainWorld World("one_step", Steps, EDeliverySteps::AllAtOnce);
		World.Receive(10);
		AsSystem([&](FEnv& Env)
		{
			const std::vector<st_id> Chain = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 10));
			for (size_t Step = 0; Step + 1 < Chain.size(); ++Step)
			{
				DoSome(Env, Chain.at(Step), 6);
			}
			CHECK(World.OnShelf(Env) == std::make_pair(4.0, 4.0));
			const auto Choice = Env.WithContext({{"cancel_backorder", true}});
			ValidatePacked(Env, TransferOf(Env, Chain.back()));
			CHECK_EQ(StateOf(MoveOf(Env, Chain.back())), "done");
			CHECK_EQ(NumberOf(MoveOf(Env, Chain.back()), "quantity"), 6.0);
			CHECK_EQ(CountOf(Env, "stock.move", StillOpen()), size_t(0));
			CHECK(World.OnShelf(Env) == std::make_pair(4.0, 0.0));
			CheckStockHolds(Env);
		});
	}

	void NobodyTests()
	{
		Run("stock chain: a delivery closed with less than was ordered cancels the pick of the rest: nobody would take it", []
		{ CloseWithLess("pick_ship"); });
		Run("stock chain: a delivery closed with less than was ordered cancels the packing and the pick of the rest", []
		{ CloseWithLess("pick_pack_ship"); });

		Run("stock chain: what lies at the door when the last delivery is done, or is brought there after it, is proposed back to stock, once", []
		{
			const FChainWorld World("one_step", "pick_ship", EDeliverySteps::AllAtOnce);
			World.Receive(20);
			AsSystem([&](FEnv& Env)
			{
				const auto DeliverOnly = [&](st_id Delivery, double Quantity)
				{
					Base::Write(MoveOf(Env, Delivery), Env.Vals({{"product_uom_qty", FValue(Quantity)}}));
					MoveOf(Env, Delivery).Call(Stock::ReserveMoves);
					MoveOf(Env, Delivery).Call(Stock::FinishMoves, false);
				};
				const auto IsProposed = [&](st_id Brought, double Quantity)
				{
					const FRecordset Back = BackOf(Env, Brought);
					return Back.Ids().size() == 1 && StateOf(Back) == "draft" && IsSame(NumberOf(Back, "product_uom_qty"), Quantity) && Back.Related("location_id").Id() == World.Door && Back.Related("location_dest_id").Id() == World.Shelf;
				};
				// Everything is there, and less is asked for: 2 stay.
				const std::vector<st_id> All = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 5));
				MoveOf(Env, All.at(0)).Call(Stock::FinishMoves, false);
				DeliverOnly(All.at(1), 3);
				CHECK(IsProposed(All.at(0), 2));
				// 6 of 10 are there and are all that is asked for: the other 4 come when the delivery is gone.
				const std::vector<st_id> Part = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 10, 0, 0, 2));
				DoSome(Env, Part.at(0), 6);
				DeliverOnly(Part.at(1), 6);
				CHECK(BackOf(Env, Part.at(0)).IsEmpty());
				const FRecordset Rest = Base::Search(Env["stock.move"], StillOpen() && FDomain{{.Field = "location_dest_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Door)}});
				CHECK_EQ(NumberOf(Rest, "product_uom_qty"), 4.0);
				Rest.Call(Stock::FinishMoves, false);
				CHECK(IsProposed(Rest.Id(), 4));
				CHECK(BackOf(Env, Part.at(0)).IsEmpty());
				CHECK_EQ(BackOf(Env, All.at(0)).Ids().size(), size_t(1));
				// An order that is delivered whole leaves nothing to propose.
				const std::vector<st_id> Whole = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 1, 0, 0, 3));
				Env["stock.move"].Browse({Whole.at(0)}).Call(Stock::FinishMoves, false);
				Env["stock.move"].Browse({Whole.at(1)}).Call(Stock::FinishMoves, false);
				CHECK(BackOf(Env, Whole.at(0)).IsEmpty());
				CheckStockHolds(Env);
			});
		});
	}

	void OnwardTests()
	{
		Run("stock chain: goods that arrive when the storage of the others was closed with less are stored by a step for them alone", []
		{
			const FChainWorld World("two_steps");
			AsSystem([&](FEnv& Env)
			{
				// 6 come and 5 are stored, the rest of the storage is cancelled; then the other 4 come.
				const st_id First = World.Announce(Env, 10);
				DoSome(Env, First, 6);
				const FRecordset Store = OpenAfter(Env, First);
				CHECK_EQ(NumberOf(Store, "product_uom_qty"), 6.0);
				Base::Write(Store, Env.Vals({{"quantity", FValue(5.0)}}));
				Store.Call(Stock::FinishMoves, true);
				CHECK(World.OnShelf(Env) == std::make_pair(5.0, 0.0));
				const FRecordset Rest = Base::Search(Env["stock.move"], StillOpen());
				CHECK_EQ(Rest.Ids().size(), size_t(1));
				Rest.Call(Stock::FinishMoves, false);
				const FRecordset Later = OpenAfter(Env, Rest.Id());
				CHECK_EQ(StateOf(Later), "assigned");
				CHECK_EQ(NumberOf(Later, "product_uom_qty"), 4.0);
				Later.Call(Stock::FinishMoves, false);
				CHECK_EQ(CountOf(Env, "stock.move", StillOpen()), size_t(0)); // all stored: nothing is made any more
				CHECK(World.OnShelf(Env) == std::make_pair(9.0, 0.0));
				CheckStockHolds(Env);
			});
		});

		Run("stock chain: with an inspection too: what was accepted is stored by a step made for it, and what was rejected is not", []
		{
			const FChainWorld World("three_steps");
			AsSystem([&](FEnv& Env)
			{
				const st_id Receipt = World.Announce(Env, 5);
				MoveOf(Env, Receipt).Call(Stock::FinishMoves, false);
				const FRecordset Inspect = OpenAfter(Env, Receipt);
				CHECK_EQ(StateOf(Inspect), "assigned");
				CHECK_EQ(Inspect.Related("location_dest_id").Id(), World.Quality);
				// One of the five is broken.
				Base::Write(Inspect.Related("move_line_ids"), Env.Vals({{"quantity", FValue(4.0)}, {"inspection_result", "accepted"}}));
				Base::Write(FEngineWorld::MakeLine(Env, Inspect, World.Input, 1), Env.Vals({{"inspection_result", "rejected"}}));
				Inspect.Call(Stock::FinishMoves, false);
				const FRecordset Again = OpenAfter(Env, Inspect.Id());
				CHECK_EQ(NumberOf(Again, "quantity"), 4.0);
				CHECK_EQ(Again.Related("location_dest_id").Id(), World.Shelf);
				CHECK_EQ(CountOf(Env, "stock.move", StillOpen() && FDomain{{"location_dest_id", ST_EQ, FValue::Ref(World.Shelf)}}), size_t(1));
				CheckStockHolds(Env);
			});
		});

		Run("stock chain: what an inspection rejected asks for nothing of what arrives later: all of that is inspected and stored", []
		{
			const FChainWorld World("three_steps");
			AsSystem([&](FEnv& Env)
			{
				const st_id Receipt = World.Announce(Env, 10);
				DoSome(Env, Receipt, 6);
				const FRecordset Inspect = OpenAfter(Env, Receipt);
				Base::Write(Inspect.Related("move_line_ids"), Env.Vals({{"quantity", FValue(3.0)}, {"inspection_result", "accepted"}}));
				Base::Write(FEngineWorld::MakeLine(Env, Inspect, World.Input, 3), Env.Vals({{"inspection_result", "rejected"}}));
				Inspect.Call(Stock::FinishMoves, true);
				CHECK_EQ(NumberOf(BackOf(Env, Receipt), "product_uom_qty"), 3.0); // proposed to the vendor, from quarantine
				const FRecordset Rest = Base::Search(Env["stock.move"], StillOpen() && FDomain{{.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Vendors)}});
				Rest.Call(Stock::FinishMoves, false);
				const FRecordset Later = OpenAfter(Env, Rest.Id());
				CHECK_EQ(NumberOf(Later, "product_uom_qty"), 4.0);
				CHECK_EQ(StateOf(Later), "assigned");
				Base::Write(Later.Related("move_line_ids"), Env.Vals({{"inspection_result", "accepted"}}));
				Later.Call(Stock::FinishMoves, false);
				CHECK_EQ(NumberOf(OpenAfter(Env, Later.Id()), "product_uom_qty"), 4.0);
				CheckStockHolds(Env);
			});
		});

		Run("stock chain: what a customer sends back is stored as what is received, also what comes after the storage of the others was closed", []
		{
			const FChainWorld World("two_steps");
			World.Receive(15);
			AsSystem([&](FEnv& Env)
			{
				const auto SentBack = [&](double Quantity)
				{
					const st_id Transfer = World.MakeTransfer(Env, {{World.Product, Quantity}});
					Env["stock.picking"].Browse({Transfer}).Call(Stock::ValidateTransfer);
					return Env["stock.picking"].Browse({StockReturnWorld::FReturnWorld::Returned(Env, Transfer, Quantity, false)}).Related("move_ids").Id();
				};
				const st_id Back = SentBack(10);
				CHECK_EQ(MoveOf(Env, Back).Related("location_dest_id").Id(), World.Input);
				DoSome(Env, Back, 6);
				OpenAfter(Env, Back).Call(Stock::FinishMoves, true);
				const FRecordset Rest = Base::Search(Env["stock.move"], StillOpen());
				CHECK_EQ(NumberOf(Rest, "product_uom_qty"), 4.0);
				Rest.Call(Stock::FinishMoves, false);
				const FRecordset Later = OpenAfter(Env, Rest.Id());
				CHECK_EQ(NumberOf(Later, "quantity"), 4.0);
				CHECK_EQ(Later.Related("location_dest_id").Id(), World.Shelf);
				Later.Call(Stock::FinishMoves, false);
				const st_id Again = SentBack(5);
				MoveOf(Env, Again).Call(Stock::FinishMoves, false);
				CHECK_EQ(NumberOf(OpenAfter(Env, Again), "quantity"), 5.0);
				CheckStockHolds(Env);
			});
		});

		Run("stock chain: what is scrapped where goods wait to be stored is not stored, and what comes later is stored with the others", []
		{
			const FChainWorld World("two_steps");
			AsSystem([&](FEnv& Env)
			{
				const st_id Receipt = World.Announce(Env, 10);
				DoSome(Env, Receipt, 6);
				const FRecordset Store = OpenAfter(Env, Receipt);
				CHECK_EQ(NumberOf(Store, "quantity"), 6.0);
				const FRecordset Scrap = MoveOf(Env, World.MakeMove(Env, World.Input, Env.Ref("stock.stock_location_inventory").Id(), 0, 1));
				FEngineWorld::MakeLine(Env, Scrap, World.Input, 1);
				Scrap.Call(Stock::FinishMoves, false);
				CHECK_EQ(NumberOf(Store, "product_uom_qty"), 5.0);
				CHECK_EQ(NumberOf(Store, "quantity"), 5.0);
				Base::Search(Env["stock.move"], StillOpen() && FDomain{{.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Vendors)}}).Call(Stock::FinishMoves, false);
				const FRecordset Both = Base::Search(Env["stock.move"], StillOpen());
				CHECK(Both.Mapped("picking_id").Ids() == Store.Related("picking_id").Ids()); // no second storage
				CHECK_EQ(StateOf(Store.Related("picking_id")), "assigned");
				Both.Call(Stock::FinishMoves, false);
				CHECK_EQ(CountOf(Env, "stock.move", StillOpen()), size_t(0));
				CHECK(World.OnShelf(Env) == std::make_pair(9.0, 0.0));
				CheckStockHolds(Env);
			});
		});

		Run("stock chain: what a count finds stays where it was counted, whatever rule takes on what arrives there", []
		{
			const FChainWorld World("two_steps");
			AsSystem([&](FEnv& Env)
			{
				const st_id Bin = World.MakePlace(Env, "Bin");
				const st_id Lost = Env.Ref("stock.stock_location_inventory").Id();
				World.AddRoute(Env, {{World.Shelf, Bin, World.Receipts, "make_to_order"}}, "push");
				Base::Write(Base::Search(Env["stock.rule"], FDomain{{.Field = "location_dest_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Bin)}}), Env.Vals({{"auto", "transparent"}}));
				const FRecordset Found = MoveOf(Env, World.MakeMove(Env, Lost, World.Shelf, 0, 5));
				const FRecordset AtInput = MoveOf(Env, World.MakeMove(Env, Lost, World.Input, 0, 2));
				(Found | AtInput).Call(Stock::FinishMoves, false);
				CHECK(World.OnShelf(Env) == std::make_pair(5.0, 0.0));
				CHECK(FEngineWorld::OnShelf(Env, World.Input, World.Product) == std::make_pair(2.0, 0.0));
				CHECK_EQ(CountOf(Env, "stock.move", StillOpen()), size_t(0)); // nothing to put away
			});
		});
	}

	void ShortTests()
	{
		Run("stock chain: what is ordered because stock is short is what the move may not take: expired lots, other lots, not a consignment vendor's", []
		{
			const FChainWorld World;
			AsSystem([&](FEnv& Env)
			{
				World.AddRoute(Env, {{World.Vendors, World.Shelf, World.Receipts, "make_to_stock"}});
				const st_id Milk = Base::Create(Env["product.product"], Env.Vals({{"name", "Milk"}, {"store_by", "lot"}})).Id();
				const auto MakeLot = [&](const char* Name)
				{ return Base::Create(Env["stock.lot"], Env.Vals({{"name", Name}, {"product_id", FValue::Ref(Milk)}, {"company_id", FValue::Ref(World.Company)}})).Id(); };
				const auto Bring = [&](st_id Item, double Quantity, const char* Field, st_id Value)
				{
					const FRecordset In = MoveOf(Env, World.MakeMove(Env, World.Vendors, World.Shelf, 0, Quantity, 0, Item));
					In.Call(Stock::ConfirmMoves);
					Base::Write(In.Related("move_line_ids"), Env.Vals({{Field, FValue::Ref(Value)}}));
					In.Call(Stock::FinishMoves, false);
				};
				const auto Draft = [&](st_id Item, double Quantity, const std::vector<st_id>& Lots)
				{
					const FRecordset Move = MoveOf(Env, World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, Quantity, 0, Item));
					Base::Write(Move, Env.Vals({{"procure_method", "mts_else_mto"}, {"restrict_lot_ids", FValue::Ids(Lots)}}));
					return Move;
				};
				const auto Supply = [](const FRecordset& Move)
				{ return std::string(Move.Get("procure_method").AsStr()); };
				const st_id Old = MakeLot("Old");
				const st_id First = MakeLot("First");
				const st_id Second = MakeLot("Second");
				const st_id Never = MakeLot("Never");
				// Only an expired lot is there: all of it is ordered.
				Bring(Milk, 5, "lot_id", Old);
				Base::Write(Env["stock.lot"].Browse({Old}), Env.Vals({{"removal_date", FValue(Now().AddDays(-1))}}));
				const FRecordset Fresh = Draft(Milk, 5, {});
				Fresh.Call(Stock::ConfirmMoves);
				CHECK_EQ(Supply(Fresh), "make_to_order");
				CHECK_EQ(NumberOf(Fresh.Related("move_orig_ids"), "product_uom_qty"), 5.0);
				// Another lot than the one asked for is there: that one is ordered, by its name.
				Bring(Milk, 5, "lot_id", First);
				const FRecordset Asks = Draft(Milk, 2, {Never});
				Asks.Call(Stock::ConfirmMoves);
				CHECK_EQ(Supply(Asks), "make_to_order");
				CHECK(Asks.Related("move_orig_ids").Related("restrict_lot_ids").Ids() == std::vector<st_id>{Never});
				// Two at once, each asking for a lot of its own: neither counts on what the other takes.
				Bring(Milk, 2, "lot_id", Second);
				const FRecordset OfFirst = Draft(Milk, 5, {First});
				const FRecordset OfSecond = Draft(Milk, 2, {Second});
				(OfFirst | OfSecond).Call(Stock::ConfirmMoves);
				CHECK_EQ(Supply(OfFirst) + " " + Supply(OfSecond), "make_to_stock make_to_stock");
				CHECK_EQ(StatesOf(Env, {OfFirst.Id(), OfSecond.Id()}), "assigned assigned");
				// A consignment vendor's stock is used before any is ordered.
				const st_id Vendor = Base::Create(Env["res.partner"], Env.Vals({{"name", "Consigner"}, {"consignment_vendor", true}})).Id();
				Bring(World.Product, 5, "owner_id", Vendor);
				const FRecordset Consigned = Draft(World.Product, 6, {});
				Consigned.Call(Stock::ConfirmMoves);
				CHECK_EQ(Supply(Consigned), "make_to_stock");
				CHECK_EQ(NumberOf(Consigned, "quantity"), 5.0); // and one more is ordered
			});
		});

		Run("stock chain: the pick for a transfer of an owner's goods takes that owner's, and the lots its delivery asks for", []
		{
			const FChainWorld World("one_step", "pick_ship", EDeliverySteps::AllAtOnce);
			AsSystem([&](FEnv& Env)
			{
				const st_id Keeper = Base::Create(Env["res.partner"], Env.Vals({{"name", "Keeper"}})).Id();
				for (const st_id Owner : {st_id{0}, Keeper})
				{
					const FRecordset In = MoveOf(Env, World.MakeMove(Env, World.Vendors, World.Shelf, 0, 3));
					In.Call(Stock::ConfirmMoves);
					Base::Write(In.Related("move_line_ids"), Env.Vals({{"owner_id", Owner ? FValue::Ref(Owner) : FValue()}}));
					In.Call(Stock::FinishMoves, false);
				}
				const st_id Transfer = Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref(World.Deliveries)}, {"location_id", FValue::Ref(World.Door)}, {"location_dest_id", FValue::Ref(World.Customers)}, {"owner_id", FValue::Ref(Keeper)}})).Id();
				const FRecordset Delivery = MoveOf(Env, World.MakeMove(Env, World.Door, World.Customers, World.Deliveries, 3));
				Base::Write(Delivery, Env.Vals({{"picking_id", FValue::Ref(Transfer)}, {"procure_method", "make_to_order"}}));
				Delivery.Call(Stock::ConfirmMoves);
				const FRecordset Pick = Delivery.Related("move_orig_ids");
				CHECK_EQ(StateOf(Pick), "assigned");
				CHECK_EQ(Pick.Related("move_line_ids").Related("owner_id").Id(), Keeper);
				Pick.Call(Stock::FinishMoves, false);
				CHECK_EQ(StateOf(Delivery), "assigned");
			});
		});
	}

	void OrderTests()
	{
		Run("stock chain: what stock has not is ordered, in the same transfer: a rule that takes from stock and orders the rest makes two of a move", []
		{
			const FChainWorld World("one_step", "pick_ship", EDeliverySteps::AllAtOnce);
			World.Receive(3);
			AsSystem([&](FEnv& Env)
			{
				World.AddRoute(Env, {{World.Shelf, World.Door, Env["stock.warehouse"].Browse({World.Warehouse}).Related("pick_type_id").Id(), "mts_else_mto"}, {World.Vendors, World.Shelf, World.Receipts, "make_to_stock"}});
				const st_id Need = World.MakeNeed(Env, 5);
				const st_id Second = World.MakeNeed(Env, 2);
				Env["stock.move"].Browse({Need, Second}).Call(Stock::FulfilNeeds);
				const FRecordset Picks = MoveOf(Env, Need).Related("move_orig_ids");
				CHECK_EQ(Picks.Ids().size(), size_t(2));
				CHECK_EQ(Picks.Mapped("picking_id").Ids().size(), size_t(1));
				double Taken = 0;
				double Ordered = 0;
				for (const FRecordset&& Pick : Picks)
				{
					const bool bOrdered = Pick.Get("procure_method").AsStr() == "make_to_order";
					(bOrdered ? Ordered : Taken) += NumberOf(Pick, "product_uom_qty");
					CHECK_EQ(StateOf(Pick), bOrdered ? "waiting" : "assigned");
				}
				CHECK(IsSame(Taken, 3) && IsSame(Ordered, 2));
				// The second counts what the first takes: nothing is left for it.
				const FRecordset All = MoveOf(Env, Second).Related("move_orig_ids");
				CHECK_EQ(All.Ids().size(), size_t(1));
				CHECK_EQ(std::string(All.Get("procure_method").AsStr()), "make_to_order");
				const FRecordset Receipts = Base::Search(Env["stock.move"], FDomain{{.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Vendors)}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "assigned"}});
				CHECK_EQ(Receipts.Ids().size(), size_t(2));
				Receipts.Call(Stock::FinishMoves, false);
				CHECK_EQ(StatesOf(Env, Picks.Ids()), "assigned assigned");
				CheckStockHolds(Env);
			});
		});

		Run("stock chain: a draft of the user's own that takes from stock and orders the rest becomes two, and both are of its transfer", []
		{
			const FChainWorld World;
			World.Receive(3);
			AsSystem([&](FEnv& Env)
			{
				World.AddRoute(Env, {{World.Vendors, World.Shelf, World.Receipts, "make_to_stock"}});
				const auto Confirmed = [&](double Quantity)
				{
					const FRecordset Move = MoveOf(Env, World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, Quantity));
					Base::Write(Move, Env.Vals({{"procure_method", "mts_else_mto"}}));
					Move.Call(Stock::ConfirmMoves);
					return Move;
				};
				const FRecordset Move = Confirmed(5);
				CHECK_EQ(NumberOf(Move, "product_uom_qty"), 3.0);
				CHECK_EQ(StateOf(Move), "assigned");
				const FRecordset Moves = Move.Related("picking_id").Related("move_ids");
				const FRecordset Part = Moves - Move;
				CHECK_EQ(NumberOf(Part, "product_uom_qty"), 2.0);
				CHECK_EQ(StateOf(Part), "waiting");
				CHECK_EQ(NumberOf(Part.Related("move_orig_ids"), "product_uom_qty"), 2.0);
				const FRecordset AllShort = Confirmed(1);
				CHECK_EQ(std::string(AllShort.Get("procure_method").AsStr()), "make_to_order");
				CHECK_EQ(NumberOf(AllShort, "product_uom_qty"), 1.0);
			});
		});

		Run("stock chain: of two moves confirmed together, one from a place and one from a shelf in it, neither counts on what the other takes (888)", []
		{
			const FChainWorld World;
			st_id Bin = 0;
			AsSystem([&](FEnv& Env)
			{
				Bin = World.MakePlace(Env, "Bin");
				World.AddRoute(Env, {{World.Vendors, World.Shelf, World.Receipts, "make_to_stock"}});
				Env.Commit();
			});
			World.Receive(10, 0, Bin);
			World.Receive(4);
			AsSystem([&](FEnv& Env)
			{
				const auto Ordered = [&](std::initializer_list<std::pair<st_id, double>> Wanted)
				{
					std::vector<st_id> Moves;
					for (const auto& [From, Quantity] : Wanted)
					{
						Moves.push_back(World.MakeMove(Env, From, World.Customers, World.Deliveries, Quantity));
					}
					const FRecordset Drafts = Env["stock.move"].Browse(Moves);
					Base::Write(Drafts, Env.Vals({{"procure_method", "mts_else_mto"}}));
					double Sum = 0;
					CHECK_ERROR("only looked at", Env.Atomic([&]
					{
						Drafts.Call(Stock::ConfirmMoves);
						for (const FRecordset&& Bought : Base::Search(Env["stock.move"], FDomain{{.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Vendors)}, {.Field = "state", .OperatorCode = ST_NE, .Value = "done"}}))
						{
							Sum += NumberOf(Bought, "product_uom_qty");
						}
						throw FError("only looked at");
					}));
					Base::Unlink(Drafts);
					return Sum;
				};
				CHECK_EQ(Ordered({{World.Shelf, 10}, {Bin, 10}}), 6.0); // fourteen are there, ten of them in the bin
				CHECK_EQ(Ordered({{Bin, 10}, {World.Shelf, 10}}), 6.0);
				CHECK_EQ(Ordered({{World.Shelf, 4}, {Bin, 10}}), 0.0);
				CHECK_EQ(Ordered({{World.Shelf, 1}, {Bin, 11}}), 1.0); // no more than the bin has
			});
		});

		Run("stock chain: a product made to order asks for all of it, whatever is in stock; no rule to bring it refuses", []
		{
			const FChainWorld World;
			World.Receive(9);
			AsSystem([&](FEnv& Env)
			{
				const st_id Route = Env.Ref("stock.route_warehouse0_mto").Id();
				Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"route_ids", FValue::Ids(&Route, 1)}}));
				CHECK_ERROR("No rule says how to bring \"Lamp\"", Env["stock.move"].Browse({World.MakeNeed(Env, 2)}).Call(Stock::FulfilNeeds));
				World.AddRoute(Env, {{World.Vendors, World.Shelf, World.Receipts, "make_to_stock"}});
				const std::vector<st_id> Chain = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 2));
				CHECK_EQ(StatesOf(Env, Chain), "assigned waiting");
				CHECK_EQ(MoveOf(Env, Chain.at(0)).Related("location_id").Id(), World.Vendors);
				CHECK(World.OnShelf(Env) == std::make_pair(9.0, 0.0));
				MoveOf(Env, Chain.at(0)).Call(Stock::FinishMoves, false);
				CHECK_EQ(StateOf(MoveOf(Env, Chain.at(1))), "assigned");
			});
		});

		Run("stock chain: a warehouse that ships in one step sends what another one asks for on its way there, not to the customers", []
		{
			const FChainWorld World("one_step");
			const st_id FarShelf = StockChainWorld::FChainWorld::MakeOtherWarehouse();
			World.Receive(6, 0, FarShelf);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Hub = Env["stock.warehouse"].Browse({World.Warehouse});
				const FRecordset Far = Env["stock.location"].Browse({FarShelf}).Related("warehouse_id");
				const st_id FarId = Far.Id();
				Base::Write(Hub, Env.Vals({{"resupply_wh_ids", FValue::Ids(&FarId, 1)}}));
				const st_id RouteId = Hub.Related("resupply_route_ids").Id();
				Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"route_ids", FValue::Ids(&RouteId, 1)}}));
				const st_id Transit = Env["res.company"].Browse({World.Company}).Related("internal_transit_location_id").Id();
				const auto Ask = [&](double Quantity)
				{
					const std::vector<st_id> Chain = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, Quantity, 0, World.Shelf));
					CHECK_EQ(StatesOf(Env, Chain), "assigned waiting");
					CHECK_EQ(MoveOf(Env, Chain.at(0)).Related("location_dest_id").Id(), Transit);
					CHECK_EQ(MoveOf(Env, Chain.at(0)).Related("picking_id").Related("location_dest_id").Id(), Transit);
					for (const st_id Step : Chain)
					{
						CHECK_EQ(StateOf(MoveOf(Env, Step)), "assigned");
						MoveOf(Env, Step).Related("picking_id").Call(Stock::ValidateTransfer);
						CheckStockHolds(Env);
					}
				};
				Ask(4);
				CHECK(World.OnShelf(Env) == std::make_pair(4.0, 0.0));
				CHECK(FEngineWorld::OnShelf(Env, FarShelf, World.Product) == std::make_pair(2.0, 0.0));
				// It picks first for a while, and then no more: the way there is right again.
				Base::Write(Far, Env.Vals({{"delivery_steps", "pick_ship"}}));
				Base::Write(Far, Env.Vals({{"delivery_steps", "ship_only"}}));
				Ask(2);
				CHECK(World.OnShelf(Env) == std::make_pair(6.0, 0.0));
				CHECK_EQ(CountOf(Env, "stock.move", StillOpen()), size_t(0));
			});
		});

		Run("stock chain: one warehouse supplies another by way of the company's transit, one step after the other at both ends", []
		{
			const FChainWorld World("two_steps");
			const st_id FarShelf = StockChainWorld::FChainWorld::MakeOtherWarehouse();
			World.Receive(6, 0, FarShelf);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Hub = Env["stock.warehouse"].Browse({World.Warehouse});
				const FRecordset Far = Env["stock.location"].Browse({FarShelf}).Related("warehouse_id");
				const st_id FarId = Far.Id();
				CHECK_ERROR("other warehouses of its own company", Env.Atomic([&]
				{ Base::Write(Hub, Env.Vals({{"resupply_wh_ids", FValue::Ids(&World.Warehouse, 1)}})); }));
				Base::Write(Far, Env.Vals({{"delivery_steps", "pick_ship"}}));
				Base::Write(Hub, Env.Vals({{"resupply_wh_ids", FValue::Ids(&FarId, 1)}}));
				const FRecordset Route = Hub.Related("resupply_route_ids");
				CHECK_EQ(Route.Related("rule_ids").Ids().size(), size_t(2)); // out of the one and into the other: their own steps come with them
				const st_id RouteId = Route.Id();
				Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"route_ids", FValue::Ids(&RouteId, 1)}}));
				const std::vector<st_id> Chain = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 4, 0, World.Shelf));
				CHECK_EQ(StatesOf(Env, Chain), "assigned waiting");
				const st_id Transit = Env["res.company"].Browse({World.Company}).Related("internal_transit_location_id").Id();
				CHECK_EQ(MoveOf(Env, Chain.at(0)).Related("location_final_id").Id(), Transit);
				CHECK_EQ(MoveOf(Env, Chain.at(0)).Related("warehouse_id").Id(), FarId);
				CHECK_EQ(MoveOf(Env, Chain.at(1)).Related("location_dest_id").Id(), World.Input);
				// The pick, the shipment, the receipt and the storage: one is ready at a time.
				for (int Step = 0; Step < 4; ++Step)
				{
					const FRecordset Ready = Base::Search(Env["stock.move"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "assigned"}});
					CHECK_EQ(Ready.Num(), uint32_t{1});
					Ready.Related("picking_id").Call(Stock::ValidateTransfer);
					CheckStockHolds(Env);
				}
				CHECK_EQ(CountOf(Env, "stock.move", StillOpen()), size_t(0));
				CHECK(World.OnShelf(Env) == std::make_pair(4.0, 0.0));
				CHECK(FEngineWorld::OnShelf(Env, FarShelf, World.Product) == std::make_pair(2.0, 0.0));
				// The steps change with the warehouse, a lead time somebody gave a rule stays, and no supplier, no route.
				Base::Write(Route.Related("rule_ids"), Env.Vals({{"delay", 3}}));
				Base::Write(Far, Env.Vals({{"delivery_steps", "ship_only"}}));
				CHECK_EQ(Route.Related("rule_ids").Ids().size(), size_t(2));
				int64_t Kept = 0;
				for (const FRecordset&& Rule : Route.Related("rule_ids"))
				{
					Kept += Rule.Get("delay").AsInt();
				}
				CHECK_EQ(Kept, int64_t(6));
				Base::Write(Hub, Env.Vals({{"resupply_wh_ids", FValue::Ids(std::vector<st_id>{})}}));
				CHECK(!Route.Get("active").AsBool());
			});
		});
	}

	void DateTests()
	{
		Run("stock chain: each step is planned its rule's days before the next, a deadline moves them all, and what comes too late is said", []
		{
			const FChainWorld World("one_step", "pick_pack_ship", EDeliverySteps::AllAtOnce);
			World.Receive(5);
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["stock.warehouse"].Browse({World.Warehouse}).Related("delivery_route_id").Related("rule_ids"), Env.Vals({{"delay", 1}}));
				const FRecordset Need = MoveOf(Env, World.MakeNeed(Env, 5));
				const int64_t Wanted = MicrosOf(Need, "date");
				Base::Write(Need, Env.Vals({{"date_deadline", FValue(FDatetimeValue{Wanted + (5 * Day)})}}));
				const std::vector<st_id> Chain = StockChainWorld::FChainWorld::Answer(Env, Need.Id());
				for (int Step = 0; Step < 3; ++Step)
				{
					CHECK_EQ(MicrosOf(MoveOf(Env, Chain.at(static_cast<size_t>(Step))), "date"), Wanted - ((int64_t{3} - Step) * Day));
					CHECK_EQ(MicrosOf(MoveOf(Env, Chain.at(static_cast<size_t>(Step))), "date_deadline"), Wanted + ((int64_t{2} + Step) * Day));
				}
				Base::Write(MoveOf(Env, Chain.at(1)), Env.Vals({{"date_deadline", FValue(FDatetimeValue{Wanted + (4 * Day)})}}));
				CHECK_EQ(MicrosOf(MoveOf(Env, Chain.at(0)), "date_deadline"), Wanted + (3 * Day));
				CHECK_EQ(MicrosOf(MoveOf(Env, Chain.at(2)), "date_deadline"), Wanted + (5 * Day));
				// Nobody is late, until the pick is planned after the packing.
				const auto Late = [&]
				{ return Base::Search(Env["stock.picking"], FDomain{{.Field = "delay_alert_date", .OperatorCode = ST_NE, .Value = FValue()}}).Ids(); };
				CHECK(Late().empty());
				Base::Write(MoveOf(Env, Chain.at(0)), Env.Vals({{"date", FValue(FDatetimeValue{Wanted + Day})}}));
				CHECK(Late() == std::vector<st_id>{TransferOf(Env, Chain.at(1)).Id()});
				CHECK_EQ(MicrosOf(TransferOf(Env, Chain.at(1)), "delay_alert_date"), Wanted + Day);
				CHECK(!Base::Search(Env["stock.picking"], FDomain{{"delay_alert_date", ST_EQ, FValue()}}).Contains(TransferOf(Env, Chain.at(1)).Id()));
				const auto IsFound = [&](st_op Comparison, int64_t Days)
				{ return Base::Search(Env["stock.picking"], FDomain{{.Field = "delay_alert_date", .OperatorCode = Comparison, .Value = FValue(FDatetimeValue{Wanted + (Days * Day)})}}).Ids() == std::vector<st_id>{TransferOf(Env, Chain.at(1)).Id()}; };
				for (const int64_t Days : {0, 1, 2})
				{
					CHECK_EQ(IsFound(ST_EQ, Days), Days == 1);
					CHECK_EQ(IsFound(ST_NE, Days), Days != 1);
					CHECK_EQ(IsFound(ST_LT, Days), Days == 2);
					CHECK_EQ(IsFound(ST_LE, Days), Days != 0);
					CHECK_EQ(IsFound(ST_GT, Days), Days == 0);
					CHECK_EQ(IsFound(ST_GE, Days), Days != 2);
				}
				CHECK_ERROR("searched by a date", IsFound(ST_LIKE, 1));
				TransferOf(Env, Chain.at(0)).Call(Stock::ValidateTransfer);
				CHECK(Late().empty()); // it came
			});
		});
	}

	void AtOnceTests()
	{
		Run("stock chain: two who answer needs of one document at once share its transfers, one for each step", []
		{
			const FChainWorld World("one_step", "pick_pack_ship", EDeliverySteps::AllAtOnce);
			World.Receive(10);
			st_id First = 0;
			st_id Second = 0;
			AsSystem([&](FEnv& Env)
			{
				First = World.MakeNeed(Env, 2);
				Second = World.MakeNeed(Env, 3);
				Env.Commit();
			});
			CHECK_EQ(AtOnce(StepOn(Stock::FulfilNeeds, First), StepOn(Stock::FulfilNeeds, Second)), "");
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(CountOf(Env, "stock.picking", FDomain{{"origin_id", ST_EQ, FValue(int64_t(1))}}), size_t(3));
				CHECK_EQ(StatesOf(Env, World.ChainTo(Env, First)), "assigned waiting waiting");
				CHECK_EQ(StatesOf(Env, World.ChainTo(Env, Second)), "assigned waiting waiting");
				CheckStockHolds(Env);
			});
		});

		Run("stock chain: two who confirm one need at once make its chain once", []
		{
			const FChainWorld World("one_step", "pick_ship", EDeliverySteps::AllAtOnce);
			World.Receive(10);
			st_id Need = 0;
			AsSystem([&](FEnv& Env)
			{
				Need = World.MakeMove(Env, World.Door, World.Customers, World.Deliveries, 2);
				Base::Write(MoveOf(Env, Need), Env.Vals({{"procure_method", "make_to_order"}}));
				Env.Commit();
			});
			CHECK_EQ(AtOnce(StepOn(Stock::ConfirmMoves, Need), StepOn(Stock::ConfirmMoves, Need)), "");
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(MoveOf(Env, Need).Related("move_orig_ids").Ids().size(), size_t(1));
				CHECK(World.OnShelf(Env) == std::make_pair(10.0, 2.0));
			});
		});

		Run("stock chain: an order cancelled while its pick is validated: the goods picked are proposed back, once", []
		{
			const FChainWorld World("one_step", "pick_ship", EDeliverySteps::AllAtOnce);
			World.Receive(10);
			std::vector<st_id> Chain;
			AsSystem([&](FEnv& Env)
			{
				Chain = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 4));
				Env.Commit();
			});
			CHECK_EQ(AtOnce(FinishOne(Chain.at(0)), StepOn(Stock::CancelMoves, Chain.at(1))), "");
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(StatesOf(Env, Chain), "done cancel");
				const FRecordset Back = Base::Search(Env["stock.move"], FDomain{{.Field = "origin_returned_move_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Chain.at(0))}});
				CHECK_EQ(Back.Ids().size(), size_t(1));
				CHECK_EQ(NumberOf(Back, "product_uom_qty"), 4.0);
				CheckStockHolds(Env);
				// The other way round: the pick finds itself cancelled.
				Chain = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 4, 0, 0, 2));
				Env.Commit();
			});
			AtOnce(StepOn(Stock::CancelMoves, Chain.at(1)), FinishOne(Chain.at(0)));
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(StatesOf(Env, Chain), "cancel cancel");
				CHECK(World.OnShelf(Env) == std::make_pair(6.0, 0.0));
				CheckStockHolds(Env);
			});
		});
	}

	void CompanyTests()
	{
		Run("stock chain: a need is answered by its own company's rules, and a clerk reaches no chain of another company", []
		{
			const FChainWorld World;
			World.Receive(5);
			const st_id SouthShelf = StockChainWorld::FChainWorld::MakeOtherWarehouse(World.South);
			World.ReceiveSouth(5, SouthShelf);
			st_id SouthMove = 0;
			st_id Mine = 0;
			AsSystem([&](FEnv& Env)
			{
				// Without a warehouse named, every warehouse's rules of the company would do: only the company's are read.
				const st_id SouthRule = Base::Create(Env["stock.route"], Env.Vals({{"name", "South's"}, {"sequence", 1}, {"product_selectable", true}})).Id();
				const FRecordset SouthWarehouse = Env["stock.location"].Browse({SouthShelf}).Related("warehouse_id");
				Base::Create(Env["stock.rule"], Env.Vals({{"name", "From the south"}, {"action", "pull"}, {"location_src_id", FValue::Ref(SouthShelf)}, {"location_dest_id", FValue::Ref(World.Customers)}, {"picking_type_id", FValue::Ref(SouthWarehouse.Related("out_type_id").Id())}, {"route_id", FValue::Ref(SouthRule)}, {"company_id", FValue()}}));
				const FRecordset Need = MoveOf(Env, World.MakeNeed(Env, 1));
				Base::Write(Need, Env.Vals({{"route_ids", FValue::Ids(&SouthRule, 1)}}));
				Need.Call(Stock::FulfilNeeds);
				CHECK_EQ(Need.Related("location_id").Id(), World.Shelf);
				SouthMove = World.MakeSouthMove(Env, SouthShelf, World.Customers, 1);
				Mine = World.MakeNeed(Env, 1);
				Env.Commit();
			});
			const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
			FEnv Clerk(Handle.get());
			CHECK_EQ(RefusalOf([&]
			{ MoveOf(Clerk, SouthMove).Call(Stock::FulfilNeeds); }),
			         OutOfReach);
			CHECK_EQ(RefusalOf([&]
			{ MoveOf(Clerk, SouthMove).Call(Stock::DoPartOfMove); }),
			         OutOfReach);
			MoveOf(Clerk, Mine).Call(Stock::FulfilNeeds); // a clerk's own
			CHECK_EQ(StateOf(MoveOf(Clerk, Mine)), "assigned");
			// From outside none of the inner steps is called.
			CHECK(On(World.AsClerk, "stock.move", "call/_action_fulfil", FJsonDoc{{"ids", {Mine}}}).Status != 200);
			CHECK(On(World.AsClerk, "stock.move", "write", FJsonDoc{{"ids", {Mine}}, {"values", {{"follows_origin", true}}}}).Status != 200);
		});
	}

	void AppsStockChainTestsEach()
	{
		DeliveryTests();
		ReceiptTests();
		CancelTests();
		NobodyTests();
		OnwardTests();
		ShortTests();
		OrderTests();
		DateTests();
		AtOnceTests();
		CompanyTests();
	}
} // namespace

extern const FArea AppsStockChainTests;
constinit const FArea AppsStockChainTests("stock chain", {}, AppsStockChainTestsEach);
