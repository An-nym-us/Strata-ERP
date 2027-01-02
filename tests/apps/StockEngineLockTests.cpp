// The order the stock engine keeps rows in (the top of StockEngine.cpp), tested on PostgreSQL by one who keeps rows outside
// the engine in that order: a step that kept them otherwise would wait for it in a circle, which PostgreSQL ends by
// refusing one of the two (in memory, only the steps' ends are checked). And two moves after the same one reserving at
// once.
#include "StockEngineWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngineWorld;

namespace
{
	// The quant of a product at a place.
	st_id QuantAt(const FEnv& Env, st_id Place, st_id Item)
	{
		return Base::Search(Env["stock.quant"], FDomain{{.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Place)}, {.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Item)}}.Limit(1)).Id();
	}
	// A transfer's "Mark as To Do" button.
	constexpr TMethod<bool()> MarkAsToDo{"action_confirm"};
	// Neither the keeper nor the engine's step was refused: nobody waited in a circle.
	void CheckNoCircle(const std::pair<std::string, std::string>& Refused)
	{
		CHECK_EQ(Refused.first, "");
		CHECK_EQ(Refused.second, "");
	}

	void OrderTests()
	{
		Run("stock engine: short of the stock nobody keeps, a reservation keeps none it took while it waits for the rest", []
		{
			const FEngineWorld World;
			st_id Move = 0;
			st_id Newer = 0;
			st_id Older = 0;
			st_id First = 0;
			st_id Second = 0;
			AsSystem([&](FEnv& Env)
			{
				First = World.MakePlace(Env, "Bin 1");
				Second = World.MakePlace(Env, "Bin 2");
				Env.Commit();
			});
			World.Receive(1, 0, First);
			World.Receive(1, 0, Second);
			AsSystem([&](FEnv& Env)
			{
				Newer = QuantAt(Env, First, World.Product);
				Older = QuantAt(Env, Second, World.Product);
				Base::Write(Env["stock.quant"].Browse({Newer}), Env.Vals({{"in_date", FValue(Now().AddDays(1))}})); // the first id came in last
				Move = World.MakeMove(Env, World.Shelf, World.Customers, 0, 2);
				Env.Commit();
			});
			CheckNoCircle(StandBetween({"stock_quant", Newer}, StepOn(Stock::ConfirmMoves, Move), {"stock_quant", Older}));
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(StateOf(Env["stock.move"].Browse({Move})), "assigned"); });
		});

		Run("stock engine: many moves reserve in one step as they would one after the other: the first asked is the first served", []
		{
			const FEngineWorld World;
			AsSystem([&](FEnv& Env)
			{
				const auto Item = [&](const char* Name)
				{ return Base::Create(Env["product.product"], Env.Vals({{"name", Name}, {"is_storable", true}})).Id(); };
				const st_id Bulb = Item("Bulb");
				const st_id Bin = World.MakePlace(Env, "Bin 1");
				Env.Commit();
				World.Receive(5);
				World.Receive(3, Bulb, Bin);
				std::vector<st_id> Moves;
				const auto Wants = [&](st_id Product, double Quantity)
				{ Moves.push_back(World.MakeMove(Env, World.Shelf, World.Customers, 0, Quantity, 0, Product)); };
				Wants(World.Product, 2);
				Wants(Bulb, 3);
				Wants(World.Product, 2);
				Wants(World.Product, 2);
				Wants(Bulb, 1);
				const FRecordset Asked = Env["stock.move"].Browse(Moves);
				Asked.Call(Stock::ConfirmMoves);
				Asked.Call(Stock::ReserveMoves);
				std::string Held;
				for (const FRecordset&& Move : Asked)
				{
					Held += std::to_string(static_cast<int>(Move.Get("quantity").AsFloat())) + " " + StateOf(Move) + ", ";
				}
				CHECK_EQ(Held, "2 assigned, 3 assigned, 2 assigned, 1 partially_available, 0 confirmed, ");
				CHECK((World.OnShelf(Env) == std::pair(5.0, 5.0)));
				Env.Rollback();
			});
		});

		Run("stock engine: many moves reserving at once pass over stock somebody keeps, and wait for nobody while other stock is enough", []
		{
			const FEngineWorld World;
			st_id Bulb = 0;
			st_id Bin = 0;
			AsSystem([&](FEnv& Env)
			{
				Bulb = Base::Create(Env["product.product"], Env.Vals({{"name", "Bulb"}, {"is_storable", true}})).Id();
				Bin = World.MakePlace(Env, "Bin 1");
				Env.Commit();
			});
			World.Receive(5);
			World.Receive(5, 0, Bin);
			World.Receive(5, Bulb);
			const Host::FEnvPtr TheirHandle = Host::NewEnv();
			const FEnv Their(TheirHandle.get());
			Their["stock.quant"].Browse({QuantAt(Their, World.Shelf, World.Product)}).LockForChange();
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Moves = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 2), World.MakeMove(Env, World.Shelf, World.Customers, 0, 2, 0, Bulb)});
				Moves.Call(Stock::ConfirmMoves);
				Moves.Call(Stock::ReserveMoves);
				CHECK_EQ(StateOf(Moves[0]), "assigned");
				CHECK_EQ(StateOf(Moves[1]), "assigned");
				CHECK((FEngineWorld::OnShelf(Env, Bin, World.Product) == std::pair(5.0, 2.0)));
				Env.Rollback();
			});
			Their.Rollback();
		});

		Run("stock engine: a line given another place keeps its move before the quants it holds from", []
		{
			const FEngineWorld World;
			World.Receive(3);
			st_id Move = 0;
			st_id Line = 0;
			st_id Quant = 0;
			st_id Bin = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Made = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 2)});
				Made.Call(Stock::ConfirmMoves);
				Move = Made.Id();
				Line = Made.Related("move_line_ids").Id();
				Quant = QuantAt(Env, World.Shelf, World.Product);
				Bin = World.MakePlace(Env, "Bin");
				Env.Commit();
			});
			// Unlike its quantity, a line's place is written without its move: only the engine's own order keeps it first.
			const auto ToTheBin = [Line, Bin](FEnv& Env)
			{ Base::Write(Env["stock.move.line"].Browse({Line}), Env.Vals({{"location_id", FValue::Ref(Bin)}})); };
			CheckNoCircle(StandBetween({"stock_move", Move}, ToTheBin, {"stock_quant", Quant}));
			AsSystem([&](FEnv& Env)
			{
				CHECK(World.OnShelf(Env) == std::make_pair(3.0, 0.0));
				CHECK(FEngineWorld::OnShelf(Env, Bin, World.Product) == std::make_pair(0.0, 0.0)); // nothing is free there
			});
		});

		Run("stock engine: a move done keeps the moves after it before the quants it changes, alone or by its transfer among others", []
		{
			const FEngineWorld World;
			World.Receive(4);
			World.Receive(1, 0, World.Output);
			st_id Pick = 0;
			st_id Ship = 0;
			st_id OutputQuant = 0;
			st_id Plain = 0;
			st_id Chained = 0;
			st_id AfterTransfer = 0;
			st_id ShelfQuant = 0;
			AsSystem([&](FEnv& Env)
			{
				Pick = World.MakeMove(Env, World.Shelf, World.Output, 0, 2);
				Ship = World.MakeMove(Env, World.Output, World.Customers, 0, 2);
				Base::Write(Env["stock.move"].Browse({Ship}), Env.Vals({{"move_orig_ids", FValue::Ids(std::vector<st_id>{Pick})}}));
				Env["stock.move"].Browse({Pick, Ship}).Call(Stock::ConfirmMoves);
				OutputQuant = QuantAt(Env, World.Output, World.Product);
				ShelfQuant = QuantAt(Env, World.Shelf, World.Product);
				// Two transfers validated together: the second's move has one after it, in a transfer of its own, which reserves
				// at the end.
				Plain = World.MakeTransfer(Env, {{World.Product, 1}});
				Chained = World.MakeTransfer(Env, {{World.Product, 1}});
				const FRecordset After = Env["stock.move"].Browse({World.MakeMove(Env, World.Customers, World.Shelf, World.Receipts, 1)});
				Base::Write(After, Env.Vals({{"move_orig_ids", FValue::Ids(std::vector<st_id>{Env["stock.picking"].Browse({Chained}).Related("move_ids").Id()})}}));
				After.Call(Stock::ConfirmMoves);
				AfterTransfer = After.Related("picking_id").Id();
				Env.Commit();
			});
			CheckNoCircle(StandBetween({"stock_move", Ship}, FinishOne(Pick), {"stock_quant", OutputQuant}));
			CheckNoCircle(StandBetween({"stock_picking", AfterTransfer}, ValidateThem({Plain, Chained}), {"stock_quant", ShelfQuant}));
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(StateOf(Env["stock.move"].Browse({Ship})), "assigned");
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({Chained})), "done");
			});
		});

		Run("stock engine: a move written keeps its transfer first", []
		{
			const FEngineWorld World;
			st_id Transfer = 0;
			st_id Move = 0;
			AsSystem([&](FEnv& Env)
			{
				Transfer = World.MakeTransfer(Env, {{World.Product, 1}});
				Move = Env["stock.picking"].Browse({Transfer}).Related("move_ids").Id();
				Env.Commit();
			});
			const auto WriteIt = [Move](FEnv& Env)
			{ Base::Write(Env["stock.move"].Browse({Move}), Env.Vals({{"date_deadline", FValue(Now())}})); };
			CheckNoCircle(StandBetween({"stock_picking", Transfer}, WriteIt, {"stock_move", Move}));
		});

		Run("stock engine: a move without a transfer done in part keeps, before any quant, the transfer its rest will join", []
		{
			const FEngineWorld World;
			World.Receive(3);
			st_id Move = 0;
			st_id Transfer = 0;
			st_id Quant = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Made = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 2)});
				const FRecordset Other = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1, 0, World.Desk)});
				(Made | Other).Call(Stock::ConfirmMoves); // one transfer for both
				Transfer = Made.Related("picking_id").Id();
				Base::Write(Made, Env.Vals({{"picking_id", FValue()}}));
				Base::Write(Made.Related("move_line_ids"), Env.Vals({{"quantity", FValue(1.0)}}));
				Move = Made.Id();
				Quant = QuantAt(Env, World.Shelf, World.Product);
				Env.Commit();
			});
			CheckNoCircle(StandBetween({"stock_picking", Transfer}, FinishOne(Move), {"stock_quant", Quant}));
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(StateOf(Env["stock.move"].Browse({Move})), "done");
				CHECK_EQ(Base::Search(Env["stock.move"], FDomain{{"picking_id", ST_EQ, FValue::Ref(Transfer)}, {"product_id", ST_EQ, FValue::Ref(World.Product)}}).Ids().size(), size_t(1)); // the rest
			});
		});

		Run("stock engine: a transfer marked to do keeps itself before its moves, as a validation of it does", []
		{
			const FEngineWorld World;
			World.Receive(1);
			st_id Transfer = 0;
			st_id Move = 0;
			AsSystem([&](FEnv& Env)
			{
				Transfer = World.MakeTransfer(Env, {{World.Product, 1}});
				Move = Env["stock.picking"].Browse({Transfer}).Related("move_ids").Id();
				Env.Commit();
			});
			const auto MarkIt = [Transfer](FEnv& Env)
			{ Env["stock.picking"].Browse({Transfer}).Call(MarkAsToDo); };
			CheckNoCircle(StandBetween({"stock_picking", Transfer}, MarkIt, {"stock_move", Move}));
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(StateOf(Env["stock.move"].Browse({Move})), "assigned"); });
		});

		Run("stock engine: a validation keeps the other moves before those after it, and their transfers, before any quant", []
		{
			const FEngineWorld World;
			World.Receive(1);
			st_id First = 0;
			st_id Second = 0;
			st_id Ship = 0;
			st_id Quant = 0;
			AsSystem([&](FEnv& Env)
			{
				// Two receipts, both before one delivery, numbered in that order.
				const auto Receipt = [&]
				{
					const st_id Made = Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref(World.Receipts)}, {"location_id", FValue::Ref(World.Vendors)}, {"location_dest_id", FValue::Ref(World.Shelf)}})).Id();
					Base::Write(Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 1)}), Env.Vals({{"picking_id", FValue::Ref(Made)}}));
					return Env["stock.picking"].Browse({Made});
				};
				const FRecordset FirstReceipt = Receipt();
				const FRecordset SecondReceipt = Receipt();
				const FRecordset Delivery = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 2}})});
				const FRecordset Out = Delivery.Related("move_ids");
				Base::Write(Out, Env.Vals({{"procure_method", "make_to_order"}, {"move_orig_ids", FValue::Ids(FirstReceipt.Related("move_ids") | SecondReceipt.Related("move_ids"))}}));
				(FirstReceipt | SecondReceipt | Delivery).Call(Stock::ReserveTransfer);
				First = FirstReceipt.Id();
				Second = SecondReceipt.Id();
				Ship = Out.Id();
				Quant = QuantAt(Env, World.Shelf, World.Product);
				Env.Commit();
			});
			CheckNoCircle(StandBetween({"stock_picking", Second}, ValidateThem({First}), {"stock_quant", Quant}));
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({First})), "done");
				CHECK_EQ(StateOf(Env["stock.move"].Browse({Ship})), "partially_available"); // what the first brought
			});
		});

		Run("stock engine: a cancel keeps the moves after it before the quants it lets go of", []
		{
			const FEngineWorld World;
			World.Receive(2);
			st_id Pick = 0;
			st_id Ship = 0;
			st_id Quant = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Before = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Output, 0, 2)});
				const FRecordset After = Env["stock.move"].Browse({World.MakeMove(Env, World.Output, World.Customers, 0, 2)});
				Base::Write(Before, Env.Vals({{"propagate_cancel", true}}));
				Base::Write(After, Env.Vals({{"move_orig_ids", FValue::Ids(Before)}}));
				(Before | After).Call(Stock::ConfirmMoves);
				Pick = Before.Id();
				Ship = After.Id();
				Quant = QuantAt(Env, World.Shelf, World.Product);
				Env.Commit();
			});
			CheckNoCircle(StandBetween({"stock_move", Ship}, StepOn(Stock::CancelMoves, Pick), {"stock_quant", Quant}));
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(StateOf(Env["stock.move"].Browse({Ship})), "cancel");
				CHECK(World.OnShelf(Env) == std::make_pair(2.0, 0.0));
			});
		});

		Run("stock engine: a move done, letting go of others' holds on stock gone, may wait in a circle with one who keeps those moves; one is refused, and done again the step ends as alone", []
		{
			const FEngineWorld World;
			World.Receive(6);
			st_id Taking = 0;
			st_id Other = 0;
			st_id Quant = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Made = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 3)});
				Other = World.MakeMove(Env, World.Shelf, World.Customers, 0, 3);
				Made.Call(Stock::ConfirmMoves);
				Env["stock.move"].Browse({Other}).Call(Stock::ConfirmMoves);
				Base::Write(Made.Related("move_line_ids"), Env.Vals({{"quantity", FValue(5.0)}})); // two more than asked, held by the other
				Taking = Made.Id();
				Quant = QuantAt(Env, World.Shelf, World.Product);
				Env.Commit();
			});
			// review: the order at the top of StockEngine.cpp keeps others' moves after the quants here. On PostgreSQL the
			// circle is certain: one of the two is refused, as a clash, and the server runs a refused request again.
			const auto [KeeperRefused, MineRefused] = StandBetween({"stock_move", Other}, FinishOne(Taking), {"stock_quant", Quant});
			CHECK_EQ(OnPostgres(), !(KeeperRefused + MineRefused).empty());
			if (!MineRefused.empty())
			{
				AsSystem([&](FEnv& Env)
				{
					FinishOne(Taking)(Env);
					Env.Commit();
				});
			}
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(StateOf(Env["stock.move"].Browse({Taking})), "done");
				CHECK(World.OnShelf(Env) == std::make_pair(1.0, 1.0));
				CHECK_EQ(Env["stock.move"].Browse({Other}).Get("quantity").AsFloat(), 1.0);
			});
		});

		Run("stock engine: moves put into several transfers take them in one order, whatever order they come in", []
		{
			const FEngineWorld World;
			st_id FirstOrder = 0;
			st_id SecondOrder = 0;
			st_id ForSecond = 0;
			st_id ForFirst = 0;
			AsSystem([&](FEnv& Env)
			{
				// The open transfers of two documents, and a move of each without a transfer, the second document's first.
				const auto Of = [&](std::string_view Model, int64_t Document)
				{ return Env.Vals({{"origin_model", Model}, {"origin_id", FValue(Document)}}); };
				const auto TransferOf = [&](int64_t Document)
				{
					FVals Values = Of("sale.order", Document);
					Values.Set("picking_type_id", FValue::Ref(World.Deliveries));
					Values.Set("location_id", FValue::Ref(World.Shelf));
					Values.Set("location_dest_id", FValue::Ref(World.Customers));
					return Base::Create(Env["stock.picking"], Values).Id();
				};
				FirstOrder = TransferOf(1);
				SecondOrder = TransferOf(2);
				ForSecond = World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1);
				ForFirst = World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1);
				Base::Write(Env["stock.move"].Browse({ForSecond}), Of("sale.order", 2));
				Base::Write(Env["stock.move"].Browse({ForFirst}), Of("sale.order", 1));
				Env.Commit();
			});
			const auto ConfirmBoth = [&](FEnv& Env)
			{ Env["stock.move"].Browse({ForSecond, ForFirst}).Call(Stock::ConfirmMoves); };
			CheckNoCircle(StandBetween({"stock_picking", FirstOrder}, ConfirmBoth, {"stock_picking", SecondOrder}));
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Env["stock.move"].Browse({ForFirst}).Related("picking_id").Id(), FirstOrder);
				CHECK_EQ(Env["stock.move"].Browse({ForSecond}).Related("picking_id").Id(), SecondOrder);
			});
		});
	}

	void ChainTests()
	{
		Run("stock engine: of two moves after the same one reserving at once, the second reads what the first took of what was brought", []
		{
			const FEngineWorld World;
			World.Receive(2);
			World.Receive(2, 0, World.Output); // another order's, at the output already
			st_id First = 0;
			st_id Second = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Pick = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Output, 0, 2)});
				First = World.MakeMove(Env, World.Output, World.Customers, 0, 2);
				Second = World.MakeMove(Env, World.Output, World.Customers, 0, 2);
				const FRecordset Ships = Env["stock.move"].Browse({First, Second});
				Base::Write(Ships, Env.Vals({{"move_orig_ids", FValue::Ids(std::vector<st_id>{Pick.Id()})}}));
				(Pick | Ships).Call(Stock::ConfirmMoves);
				Pick.Call(Stock::FinishMoves, false);
				Ships.Call(Stock::UnreserveMoves);
				CHECK_EQ(StateOf(Ships.Browse({First})), "confirmed");
				Env.Commit();
			});
			CHECK_EQ(AtOnce(StepOn(Stock::ReserveMoves, First), StepOn(Stock::ReserveMoves, Second)), "");
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(StateOf(Env["stock.move"].Browse({First})), "assigned");
				CHECK_EQ(StateOf(Env["stock.move"].Browse({Second})), "confirmed"); // the two brought were the first's
				CHECK(FEngineWorld::OnShelf(Env, World.Output, World.Product) == std::make_pair(4.0, 2.0));
			});
		});

		Run("stock engine: a move confirmed while another request validates or cancels it is not opened again: it stays done, or cancelled, and the stock moves once", []
		{
			const FEngineWorld World;
			World.Receive(4);
			st_id Validated = 0;
			st_id Cancelled = 0;
			AsSystem([&](FEnv& Env)
			{
				// Drafts with lines made by hand: a validation moves what they say, a confirmation would hold it back again.
				const FRecordset First = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 2)});
				FEngineWorld::MakeLine(Env, First, World.Shelf, 2);
				Validated = First.Id();
				Cancelled = World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1);
				Env.Commit();
			});
			// The confirmation reads a draft before the other request is done, then waits for its rows.
			CHECK_EQ(AtOnce([&](FEnv& Env)
			{ Env["stock.move"].Browse({Validated}).Call(Stock::FinishMoves, false); }, StepOn(Stock::ConfirmMoves, Validated)),
			         "");
			CHECK_EQ(AtOnce(StepOn(Stock::CancelMoves, Cancelled), StepOn(Stock::ConfirmMoves, Cancelled)), "");
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(StateOf(Env["stock.move"].Browse({Validated})), "done");
				CHECK_EQ(StateOf(Env["stock.move"].Browse({Cancelled})), "cancel");
				CHECK(World.OnShelf(Env) == std::make_pair(2.0, 0.0));
			});
		});
	}

	void AppsStockEngineLockTestsEach()
	{
		OrderTests();
		ChainTests();
	}
} // namespace

extern const FArea AppsStockEngineLockTests;
constinit const FArea AppsStockEngineLockTests("stock engine locks", {}, AppsStockEngineLockTestsEach);
