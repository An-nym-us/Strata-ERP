// The stock engine (apps/stock/StockEngine.cpp and its parts): what comes in and goes out, what a move holds back and
// lets go of, backorders, stock below zero, two who reserve or validate at once, and who may do it.
#include "StockEngineWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngineWorld;

namespace
{
	struct FRefuse
	{
		[[noreturn]] void operator()() const
		{
			throw FError("not this one");
		}
	};
} // namespace

// An app that tries something beside every line it is told of, and goes on when that is refused.
struct FTLineTried : TModel<FTLineTried>
{
	STRATA_MODEL_CLASS(FTLineTried)
	static constexpr auto _inherit = "stock.move.line";

	STRATA_METHOD("create", TryBeside)
	FRecordset TryBeside_Implementation(FSuper Super, FVals Vals)
	{
		const FRecordset Made = Super(Vals);
		CHECK_ERROR("not this one", Env().Atomic(FRefuse{}));
		return Made;
	}
};

STRATA_STATIC_APP(AppTlinetried, "tlinetried", "1.0", "stock")
{
	App.Register<FTLineTried>();
}

namespace
{
	void InAndOutTests()
	{
		Run("stock engine: a receipt puts stock on the shelf, a delivery holds it back and takes it out, in the move's own unit", []
		{
			const FEngineWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset In = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 2, Env.Ref("stock.uom_dozens").Id())});
				In.Call(Stock::ConfirmMoves);
				const FRecordset Receipt = In.Related("picking_id");
				CHECK(std::string(Receipt.Get("name").AsStr()).starts_with("HUB/IN/")); // numbered by its operation type
				CHECK_EQ(StateOf(In), "assigned");                                      // what comes from a vendor is all there
				CHECK_EQ(StateOf(Receipt), "assigned");
				CHECK_EQ(In.Get("product_qty").AsFloat(), 24.0);
				CHECK_EQ(World.OnShelf(Env).first, 0.0);
				CHECK(Receipt.Get("date_done").IsNull());
				In.Call(Stock::ReserveMoves); // all there already: nothing more is held
				CHECK_EQ(In.Related("move_line_ids").Ids().size(), size_t(1));
				Receipt.Call(Stock::ValidateTransfer);
				CHECK_EQ(StateOf(In), "done");
				CHECK_EQ(StateOf(Receipt), "done");
				CHECK(!Receipt.Get("date_done").IsNull());
				CHECK_EQ(In.Get("quantity").AsFloat(), 2.0); // in dozens, as the move counts
				CHECK(World.OnShelf(Env) == std::make_pair(24.0, 0.0));
				CHECK(Base::Search(Env["stock.quant"], FDomain{{"location_id", ST_EQ, FValue::Ref(World.Vendors)}}).IsEmpty());   // a vendor keeps no stock
				CHECK(Base::Search(Env["stock.picking"], FDomain{{"backorder_id", ST_EQ, FValue::Ref(Receipt.Id())}}).IsEmpty()); // all of it was done
				const st_id Company = Env["stock.warehouse"].Browse({World.Warehouse}).Related("company_id").Id();
				CHECK_EQ(Base::Search(Env["stock.quant"], FDomain{{"location_id", ST_EQ, FValue::Ref(World.Shelf)}}).Related("company_id").Id(), Company);

				const FRecordset Out = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 10)});
				Out.Call(Stock::ConfirmMoves); // deliveries reserve at confirmation
				CHECK_EQ(StateOf(Out), "assigned");
				Out.Call(Stock::ConfirmMoves); // confirmed already: it stays as it is
				CHECK_EQ(StateOf(Out), "assigned");
				CHECK(World.OnShelf(Env) == std::make_pair(24.0, 10.0));
				CHECK_EQ(Out.Related("move_line_ids").Ids().size(), size_t(1));
				CHECK_EQ(Out.Related("move_line_ids").Related("location_id").Id(), World.Shelf);
				Out.Related("picking_id").Call(Stock::ValidateTransfer);
				CHECK(World.OnShelf(Env) == std::make_pair(14.0, 0.0));
				CHECK_EQ(StateOf(Out.Related("move_line_ids")), "done");
				// A second delivery of the same order and places joins an open one, and a new one is made once it is done.
				const FRecordset Next = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1)});
				Next.Call(Stock::ConfirmMoves);
				CHECK(Next.Related("picking_id").Id() != Out.Related("picking_id").Id());
				const FRecordset Third = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1)});
				Third.Call(Stock::ConfirmMoves);
				CHECK_EQ(Third.Related("picking_id").Id(), Next.Related("picking_id").Id());
			});
		});

		Run("stock engine: what several moves hold is held once, also where an app's own step beside each line is refused", []
		{
			const FEngineWorld World;
			CHECK(Install({"tlinetried"}));
			World.Receive(10, World.Product, World.Shelf);
			World.Receive(10, World.Desk, World.Shelf);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Transfer = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 3}, {World.Desk, 4}})});
				Transfer.Call(TMethod<bool()>{"action_confirm"});
				CHECK_EQ(StateOf(Transfer), "assigned");
				CHECK_EQ(Transfer.Related("move_line_ids").Num(), 2U);
				CHECK(World.OnShelf(Env) == std::make_pair(10.0, 3.0));
				CHECK(FEngineWorld::OnShelf(Env, World.Shelf, World.Desk) == std::make_pair(10.0, 4.0));
				Transfer.Call(Stock::ValidateTransfer);
				CHECK(World.OnShelf(Env) == std::make_pair(7.0, 0.0));
				CHECK(FEngineWorld::OnShelf(Env, World.Shelf, World.Desk) == std::make_pair(6.0, 0.0));
			});
		});

		Run("stock engine: moves of several documents confirmed at once get a transfer for each document, every one with a number of its own", []
		{
			const FEngineWorld World;
			World.Receive(50);
			AsSystem([&](FEnv& Env)
			{
				// Receipts are numbered as deliveries are, from 1 on both; and somebody typed one of the numbers that come.
				const auto NumberingOf = [&](st_id Type)
				{ return Env["stock.picking.type"].Browse({Type}).Related("sequence_id"); };
				Base::Write(NumberingOf(World.Deliveries), Env.Vals({{"prefix", "BOTH/"}, {"number_next", 1}}));
				Base::Write(NumberingOf(World.Receipts), Env.Vals({{"prefix", "BOTH/"}, {"number_next", 1}}));
				const std::string Typed = "BOTH/00002";
				CHECK_EQ(NumberingOf(World.Deliveries).Get("padding").AsInt(), int64_t(5));
				CHECK(World.MakeTransfer(Env, {}, Typed) != 0);
				const auto MoveFor = [&](int64_t Document, bool bReceipt)
				{
					const st_id Made = bReceipt ? World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 1) : World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1);
					Base::Write(Env["stock.move"].Browse({Made}), Env.Vals({{"origin_model", "t.document"}, {"origin_id", Document}}));
					return Made;
				};
				const FRecordset Moves = Env["stock.move"].Browse({MoveFor(501, false), MoveFor(501, false), MoveFor(502, false), MoveFor(503, true), MoveFor(504, true)});
				Moves.Call(Stock::ConfirmMoves);
				const auto TransferOf = [&](uint32_t Index)
				{ return Moves[Index].Related("picking_id"); };
				CHECK_EQ(TransferOf(0).Id(), TransferOf(1).Id());
				CHECK_EQ(Moves.Mapped("picking_id").Num(), 4U);
				CHECK_EQ(TransferOf(2).Get("origin_id").AsInt(), int64_t(502)); // each its own document's
				CHECK_EQ(TransferOf(3).Related("picking_type_id").Id(), World.Receipts);
				std::set<std::string> Numbers{Typed};
				for (const FRecordset&& Transfer : Moves.Mapped("picking_id"))
				{
					CHECK(Numbers.emplace(Transfer.Get("name").AsStr()).second);
					CHECK_EQ(Transfer.Get("unique_number").AsStr(), Transfer.Get("name").AsStr());
					CHECK(Transfer.Get("name").AsStr().starts_with("BOTH/"));
				}
				CHECK_EQ(StateOf(Moves[2]), "assigned");
				// What comes later for two of the documents joins the open transfer of each.
				const FRecordset Later = Env["stock.move"].Browse({MoveFor(502, false), MoveFor(501, false)});
				Later.Call(Stock::ConfirmMoves);
				CHECK_EQ(Later[0].Related("picking_id").Id(), TransferOf(2).Id());
				CHECK_EQ(Later[1].Related("picking_id").Id(), TransferOf(0).Id());
			});
		});

		Run("stock engine: short of stock a move holds what there is; the rest goes to a backorder, or is cancelled", []
		{
			const FEngineWorld World;
			World.Receive(3);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Out = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 5)});
				Out.Call(Stock::ConfirmMoves);
				CHECK_EQ(StateOf(Out), "partially_available");
				CHECK_EQ(Out.Get("quantity").AsFloat(), 3.0);
				const FRecordset Delivery = Out.Related("picking_id");
				CHECK_EQ(StateOf(Delivery), "assigned"); // ships what it can, as soon as it can
				Delivery.Call(Stock::ValidateTransfer);
				CHECK_EQ(StateOf(Out), "done");
				CHECK_EQ(Out.Get("product_uom_qty").AsFloat(), 3.0);
				const FRecordset Backorder = Base::Search(Env["stock.picking"], FDomain{{.Field = "backorder_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Delivery.Id())}});
				CHECK_EQ(Backorder.Ids().size(), size_t(1));
				const FRecordset Rest = Backorder.Related("move_ids");
				CHECK_EQ(Rest.Get("product_uom_qty").AsFloat(), 2.0);
				CHECK_EQ(StateOf(Rest), "confirmed"); // nothing is left to hold back
				CHECK_EQ(StateOf(Backorder), "confirmed");
				CHECK(World.OnShelf(Env) == std::make_pair(0.0, 0.0));
				// An operation that never makes backorders cancels the rest.
				Base::Write(Env["stock.picking.type"].Browse({World.Deliveries}), Env.Vals({{"create_backorder", "never"}}));
				Env.Commit();
				World.Receive(1);
				Backorder.Call(Stock::ReserveTransfer);
				CHECK_EQ(StateOf(Rest), "partially_available");
				Backorder.Call(Stock::ValidateTransfer);
				CHECK_EQ(StateOf(Backorder), "done");
				CHECK(Base::Search(Env["stock.picking"], FDomain{{"backorder_id", ST_EQ, FValue::Ref(Backorder.Id())}}).IsEmpty());
				CHECK_EQ(Base::Search(Env["stock.move"], FDomain{{"picking_id", ST_EQ, FValue::Ref(Backorder.Id())}, {"state", ST_EQ, "cancel"}}).Get("product_uom_qty").AsFloat(), 1.0);
			});
		});
	}

	void HoldTests()
	{
		Run("stock engine: a line holds back what it takes, whoever writes or deletes it; unreserve and cancel let it go", []
		{
			const FEngineWorld World;
			World.Receive(6);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Out = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 4)});
				Out.Call(Stock::ConfirmMoves);
				const FRecordset Line = Out.Related("move_line_ids");
				Base::Write(Line, Env.Vals({{"quantity", FValue(5.0)}}));
				CHECK(World.OnShelf(Env) == std::make_pair(6.0, 5.0));
				Base::Write(Line, Env.Vals({{"picked", true}})); // what does not change the hold leaves it
				CHECK(World.OnShelf(Env) == std::make_pair(6.0, 5.0));
				Base::Unlink(Line);
				CHECK(World.OnShelf(Env) == std::make_pair(6.0, 0.0));
				Out.Call(Stock::ReserveMoves);
				CHECK(World.OnShelf(Env) == std::make_pair(6.0, 4.0));
				Out.Call(Stock::UnreserveMoves);
				CHECK(World.OnShelf(Env) == std::make_pair(6.0, 0.0));
				CHECK_EQ(StateOf(Out), "confirmed");
				CHECK_EQ(Out.Get("quantity").AsFloat(), 0.0);
				Out.Call(Stock::ReserveMoves);
				Out.Call(Stock::CancelMoves);
				CHECK(World.OnShelf(Env) == std::make_pair(6.0, 0.0));
				CHECK_EQ(StateOf(Out), "cancel");
				CHECK_EQ(StateOf(Out.Related("picking_id")), "cancel");
			});
		});

		Run("stock engine: a confirmed line is deleted and lets go of its goods, unless another step goes on with them", []
		{
			const FEngineWorld World;
			World.Receive(9);
			World.Receive(3, World.Desk);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Transfer = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 4}, {World.Desk, 1}})});
				Transfer.Related("move_ids").Call(Stock::ConfirmMoves);
				CHECK(World.OnShelf(Env) == std::make_pair(9.0, 4.0));
				Base::Unlink(Transfer.Related("move_ids").Filtered([&](const FRecordset& Move)
				{ return Move.Related("product_id").Id() == World.Product; }));
				CHECK_EQ(Transfer.Related("move_ids").Num(), 1U);
				CHECK_EQ(StateOf(Transfer), "assigned");
				CHECK(World.OnShelf(Env) == std::make_pair(9.0, 0.0));

				const FRecordset First = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Output, 0, 2)});
				const FRecordset Next = Env["stock.move"].Browse({World.MakeMove(Env, World.Output, World.Customers, World.Deliveries, 2)});
				Base::Write(Next, Env.Vals({{"move_orig_ids", FValue::Ids(First)}, {"procure_method", "make_to_order"}}));
				(First | Next).Call(Stock::ConfirmMoves);
				CHECK_ERROR("Another step goes on with these goods", Env.Atomic([&]
				{ Base::Unlink(First); }));
				CHECK_ERROR("Another step goes on with these goods", Env.Atomic([&]
				{ Base::Unlink(Next); }));
			});
		});

		Run("stock engine: no stock below zero where the place does not allow it; nothing to validate; done stays done", []
		{
			const FEngineWorld World;
			World.Receive(2);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Out = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 2)});
				Out.Call(Stock::ConfirmMoves);
				Base::Write(Out.Related("move_line_ids"), Env.Vals({{"quantity", FValue(5.0)}}));
				CHECK_ERROR("There is not enough stock of Lamp to move", Out.Related("picking_id").Call(Stock::ValidateTransfer));
				CHECK_EQ(StateOf(Out), "assigned");                    // the refused step left nothing behind
				CHECK(World.OnShelf(Env) == std::make_pair(2.0, 2.0)); // said to be 5, it holds back the 2 there are
				Base::Write(Env["stock.location"].Browse({World.Shelf}), Env.Vals({{"allow_negative", true}}));
				Out.Related("picking_id").Call(Stock::ValidateTransfer);
				CHECK(World.OnShelf(Env) == std::make_pair(-3.0, 0.0));
				CHECK_ERROR("You cannot cancel a stock move that has been set to 'Done'", Out.Call(Stock::CancelMoves));
				CHECK_ERROR("a done move cannot be unreserved", Out.Call(Stock::UnreserveMoves));
				CHECK_ERROR("What was done is not deleted", Base::Unlink(Out));
				const FRecordset Empty = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1)});
				Empty.Call(Stock::ConfirmMoves); // nothing free: it holds nothing
				CHECK_ERROR("There is nothing to validate", Empty.Related("picking_id").Call(Stock::ValidateTransfer));
				Empty.Call(Stock::CancelMoves); // or it would take of what comes in
				Base::Write(Env["stock.location"].Browse({World.Shelf}), Env.Vals({{"allow_negative", false}}));
				Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, 0, 1)}).Call(Stock::FinishMoves, false);
				CHECK(World.OnShelf(Env) == std::make_pair(-2.0, 0.0)); // below zero from before, and given to: no refusal
				const st_id Bin = World.MakePlace(Env, "Bin");
				Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, Bin, 0, 5)}).Call(Stock::FinishMoves, false);
				const FRecordset Netted = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 5)});
				Netted.Call(Stock::ConfirmMoves);
				CHECK_EQ(Netted.Get("quantity").AsFloat(), 3.0); // as Odoo: the two below zero on the shelf lessen what the bin gives
			});
		});
	}

	void ByHandTests()
	{
		Run("stock engine: lines made, changed or deleted by hand move the holds, the move and the transfer; a done move's lines stay", []
		{
			const FEngineWorld World;
			World.Receive(6);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Out = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 4)});
				Out.Call(Stock::ConfirmMoves);
				const FRecordset Delivery = Out.Related("picking_id");
				const FRecordset Line = Out.Related("move_line_ids");
				Base::Write(Line, Env.Vals({{"quantity", FValue(5.0)}}));
				CHECK_EQ(Out.Get("quantity").AsFloat(), 5.0); // the move follows its line
				// Taken to a place with less stock, the line holds back what is there, no more; a place with none holds nothing.
				const st_id Bin = World.MakePlace(Env, "Bin");
				const st_id EmptyBin = World.MakePlace(Env, "Empty bin");
				Base::Write(Line, Env.Vals({{"location_id", FValue::Ref(EmptyBin)}}));
				CHECK(Base::Search(Env["stock.quant"], FDomain{{"location_id", ST_EQ, FValue::Ref(EmptyBin)}}).IsEmpty());
				Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, Bin, 0, 1)}).Call(Stock::FinishMoves, false);
				Base::Write(Line, Env.Vals({{"location_id", FValue::Ref(Bin)}}));
				CHECK(FEngineWorld::OnShelf(Env, Bin, World.Product) == std::make_pair(1.0, 1.0));
				CHECK(World.OnShelf(Env) == std::make_pair(6.0, 0.0));
				const st_id Company = Env["stock.warehouse"].Browse({World.Warehouse}).Related("company_id").Id();
				CHECK_EQ(Base::Search(Env["stock.quant"], FDomain{{"location_id", ST_EQ, FValue::Ref(Bin)}}).Related("company_id").Id(), Company);
				Base::Unlink(Line);
				CHECK(FEngineWorld::OnShelf(Env, Bin, World.Product) == std::make_pair(1.0, 0.0));
				CHECK_EQ(StateOf(Out), "confirmed");
				CHECK_EQ(StateOf(Delivery), "confirmed");
				const FRecordset Held = FEngineWorld::MakeLine(Env, Out, World.Shelf, 4);
				CHECK_EQ(StateOf(Out), "assigned");
				CHECK_EQ(StateOf(Delivery), "assigned");
				Base::Write(Held, Env.Vals({{"picked", true}}));
				Out.Call(Stock::UnreserveMoves); // a picked line stays
				CHECK(World.OnShelf(Env) == std::make_pair(6.0, 4.0));
				FEngineWorld::MakeLine(Env, Out, EmptyBin, 0); // a line of nothing makes no quant
				CHECK(Base::Search(Env["stock.quant"], FDomain{{"location_id", ST_EQ, FValue::Ref(EmptyBin)}}).IsEmpty());
				Delivery.Call(Stock::ValidateTransfer);
				CHECK_EQ(Out.Related("move_line_ids").Ids().size(), size_t(1)); // the line of nothing went
				CHECK(World.OnShelf(Env) == std::make_pair(2.0, 0.0));
				CHECK_ERROR("The lines of a done or cancelled move are not changed", Base::Write(Held, Env.Vals({{"quantity", FValue(1.0)}})));
				CHECK_ERROR("The lines of a done or cancelled move are not changed", Base::Unlink(Held));
				CHECK_ERROR("A done or cancelled transfer is not given moves or lines", FEngineWorld::MakeLine(Env, Out, World.Shelf, 1));
				CHECK(World.OnShelf(Env) == std::make_pair(2.0, 0.0));
			});
		});

		Run("stock engine: a transfer made by hand is numbered, keeps its moves, is draft while one is, and follows its policy", []
		{
			const FEngineWorld World;
			World.Receive(5);
			World.Receive(1, World.Desk, World.Output); // not under the shelf, where the desks are taken from
			AsSystem([&](FEnv& Env)
			{
				World.ReserveDeliveriesByHand(Env);
				const FRecordset Alone = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1)});
				Alone.Call(Stock::ConfirmMoves);
				CHECK_EQ(StateOf(Alone), "confirmed"); // reserved only when asked
				CHECK_EQ(StateOf(Alone.Related("picking_id")), "confirmed");
				const FRecordset Transfer = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 1}, {World.Desk, 1}})});
				CHECK(std::string(Transfer.Get("name").AsStr()).starts_with("HUB/OUT/"));
				CHECK_EQ(std::string(Env["stock.picking"].Browse({World.MakeTransfer(Env, {}, "Mine")}).Get("name").AsStr()), "Mine");
				const auto Of = [&](st_id Item)
				{ return Transfer.Related("move_ids").Filtered([&](const FRecordset& Move)
				  { return Move.Related("product_id").Id() == Item; }); };
				const FRecordset Lamp = Of(World.Product);
				const FRecordset FirstDesk = Of(World.Desk);
				// A line made by hand on a draft move holds back and leaves it draft; deleting the move lets go.
				FEngineWorld::MakeLine(Env, FirstDesk, World.Output, 1);
				CHECK_EQ(StateOf(FirstDesk), "draft");
				CHECK(FEngineWorld::OnShelf(Env, World.Output, World.Desk) == std::make_pair(1.0, 1.0));
				Base::Unlink(FirstDesk);
				CHECK(FEngineWorld::OnShelf(Env, World.Output, World.Desk) == std::make_pair(1.0, 0.0));
				const FRecordset Desk = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1, 0, World.Desk)});
				Base::Write(Desk, Env.Vals({{"picking_id", FValue::Ref(Transfer.Id())}}));
				Lamp.Call(Stock::ConfirmMoves);
				CHECK_EQ(Lamp.Related("picking_id").Id(), Transfer.Id()); // not put with the other open delivery
				CHECK_EQ(StateOf(Transfer), "draft");                     // its desk is still draft
				Base::Write(Transfer, Env.Vals({{"move_type", "one"}}));
				Transfer.Call(Stock::ReserveTransfer); // confirms the rest first
				CHECK_EQ(StateOf(Lamp), "assigned");
				CHECK_EQ(StateOf(Desk), "confirmed");     // no desk in stock
				CHECK_EQ(StateOf(Transfer), "confirmed"); // all at once, or not yet
				Desk.Call(Stock::CancelMoves);
				CHECK_EQ(StateOf(Transfer), "assigned");
				Base::Unlink(Desk); // a cancelled move may go
				CHECK(Desk.Exists().IsEmpty());
				Base::Write(Env["stock.picking.type"].Browse({World.Deliveries}), Env.Vals({{"sequence_id", FValue()}}));
				CHECK_EQ(std::string(Env["stock.picking"].Browse({World.MakeTransfer(Env, {})}).Get("name").AsStr()), "/"); // no numbering
			});
		});

		Run("stock engine: a move that waits for another takes what it brings; a cancel goes on to those after it when asked", []
		{
			const FEngineWorld World;
			World.Receive(3);
			World.Receive(1, 0, World.Output); // stock at the output already, which a waiting move leaves alone
			AsSystem([&](FEnv& Env)
			{
				const auto Chain = [&](st_id Item, bool bPropagate)
				{
					const FRecordset Before = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Output, 0, 2)});
					const FRecordset After = Env["stock.move"].Browse({World.MakeMove(Env, World.Output, World.Customers, Item == World.Product ? 0 : World.Deliveries, 2, 0, Item)});
					Base::Write(Before, Env.Vals({{"propagate_cancel", bPropagate}}));
					Base::Write(After, Env.Vals({{"move_orig_ids", FValue::Ids(std::vector<st_id>{Before.Id()})}}));
					(Before | After).Call(Stock::ConfirmMoves);
					return std::make_pair(Before, After);
				};
				const auto [Pick, Ship] = Chain(World.Product, false);
				CHECK_EQ(StateOf(Pick), "assigned");
				CHECK_EQ(StateOf(Ship), "waiting");
				Ship.Call(Stock::ReserveMoves); // what it waits for is still to come
				CHECK_EQ(StateOf(Ship), "waiting");
				CHECK(FEngineWorld::OnShelf(Env, World.Output, World.Product) == std::make_pair(1.0, 0.0));
				Pick.Call(Stock::FinishMoves, false);
				CHECK_EQ(StateOf(Ship), "assigned");
				CHECK(FEngineWorld::OnShelf(Env, World.Output, World.Product) == std::make_pair(3.0, 2.0));
				const auto [Cancelled, Follows] = Chain(World.Desk, true);
				Cancelled.Call(Stock::CancelMoves);
				CHECK_EQ(StateOf(Follows), "cancel");
				const auto [First, Next] = Chain(World.Desk, false);
				CHECK_EQ(StateOf(Next.Related("picking_id")), "waiting");
				First.Call(Stock::CancelMoves);
				CHECK_EQ(StateOf(Next), "confirmed"); // not asked to go on, it waits no more, and there is no desk
				CHECK_EQ(StateOf(Next.Related("picking_id")), "confirmed");
				CHECK_EQ(std::string(Next.Get("procure_method").AsStr()), "make_to_stock");
			});
		});

		Run("stock engine: what is left of several moves goes to one backorder; a move without a transfer keeps its rest beside it", []
		{
			const FEngineWorld World;
			World.Receive(3);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Delivery = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 5}, {World.Desk, 2}})});
				Delivery.Call(Stock::ReserveTransfer);
				const st_id Desk = Delivery.Related("move_ids").Filtered([&](const FRecordset& Move)
				{ return Move.Related("product_id").Id() == World.Desk; })
				                       .Id();
				Delivery.Call(Stock::ValidateTransfer);
				const FRecordset Backorder = Base::Search(Env["stock.picking"], FDomain{{.Field = "backorder_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Delivery.Id())}});
				CHECK_EQ(Backorder.Ids().size(), size_t(1));
				CHECK_EQ(Backorder.Related("move_ids").Ids().size(), size_t(2));
				CHECK_EQ(Env["stock.move"].Browse({Desk}).Related("picking_id").Id(), Backorder.Id()); // nothing of it was done: it went whole
				CHECK_EQ(StateOf(Delivery), "done");
				Backorder.Related("move_ids").Call(Stock::CancelMoves); // or it would take what comes next
				Env.Commit();
			});
			World.Receive(1);
			AsSystem([&](FEnv& Env)
			{
				const size_t Transfers = Base::Search(Env["stock.picking"], FDomain{{.Field = "id", .OperatorCode = ST_GT, .Value = st_id{0}}}).Ids().size();
				const FRecordset WithoutTransfer = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 2)});
				WithoutTransfer.Call(Stock::ConfirmMoves); // holds the one there is
				WithoutTransfer.Call(Stock::FinishMoves, false);
				CHECK_EQ(WithoutTransfer.Get("product_uom_qty").AsFloat(), 1.0);
				const FRecordset Rest = Base::Search(Env["stock.move"], FDomain{{.Field = "product_uom_qty", .OperatorCode = ST_EQ, .Value = 1.0}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "confirmed"}});
				CHECK_EQ(Rest.Ids().size(), size_t(1));
				CHECK(Rest.Related("picking_id").IsEmpty());
				CHECK_EQ(Base::Search(Env["stock.picking"], FDomain{{"id", ST_GT, st_id(0)}}).Ids().size(), Transfers);
			});
		});
	}

	void BackorderTests()
	{
		Run("stock engine: a backorder is nobody's yet, is of the same return, and holds goods back when its operation type says so", []
		{
			for (const bool bByHand : {false, true})
			{
				const FEngineWorld World;
				World.Receive(10);
				AsSystem([&](FEnv& Env)
				{
					const FRecordset Returned = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 1}})});
					const FRecordset Delivery = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 6}})});
					Base::Write(Delivery, Env.Vals({{"user_id", FValue::Ref(Env.Ref("base.user_admin").Id())}, {"return_id", FValue::Ref(Returned.Id())}}));
					Delivery.Call(Stock::ReserveTransfer);
					if (bByHand)
					{
						World.ReserveDeliveriesByHand(Env);
					}
					Base::Write(Delivery.Related("move_ids"), Env.Vals({{"quantity", FValue(2.0)}}));
					Delivery.Related("move_ids").Call(Stock::FinishMoves, false);
					const FRecordset Backorder = Base::Search(Env["stock.picking"], FDomain{{.Field = "backorder_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Delivery.Id())}});
					CHECK(Backorder.Get("user_id").IsNull());
					CHECK_EQ(Backorder.Related("return_id").Id(), Returned.Id());
					CHECK_EQ(StateOf(Backorder), bByHand ? "confirmed" : "assigned");
					CHECK_EQ(Backorder.Related("move_ids").Get("quantity").AsFloat(), bByHand ? 0.0 : 4.0);
				});
			}
		});
	}

	void AtOnceTests()
	{
		Run("stock engine: of two who reserve the last unit at once, one holds it and the other waits for it, then for stock", []
		{
			const FEngineWorld World;
			World.Receive(1);
			st_id First = 0;
			st_id Second = 0;
			AsSystem([&](FEnv& Env)
			{
				First = World.MakeMove(Env, World.Shelf, World.Customers, 0, 1);
				Second = World.MakeMove(Env, World.Shelf, World.Customers, 0, 1);
				Env.Commit();
			});
			CHECK_EQ(AtOnce(StepOn(Stock::ConfirmMoves, First), StepOn(Stock::ConfirmMoves, Second)), "");
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(StateOf(Env["stock.move"].Browse({First})), "assigned");
				CHECK_EQ(StateOf(Env["stock.move"].Browse({Second})), "confirmed"); // read again once it was left: nothing free
				CHECK(World.OnShelf(Env) == std::make_pair(1.0, 1.0));
			});
		});

		Run("stock engine: of two who validate one transfer at once, the second finds it done and moves nothing", []
		{
			const FEngineWorld World;
			World.Receive(5);
			st_id Delivery = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Out = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 5)});
				Out.Call(Stock::ConfirmMoves);
				Delivery = Out.Related("picking_id").Id();
				Env.Commit();
			});
			CHECK_EQ(AtOnce(ValidateThem({Delivery}), ValidateThem({Delivery})), "");
			AsSystem([&](FEnv& Env)
			{
				CHECK(World.OnShelf(Env) == std::make_pair(0.0, 0.0));
				CHECK_EQ(Base::Search(Env["stock.move"], FDomain{{"state", ST_EQ, "done"}, {"location_id", ST_EQ, FValue::Ref(World.Shelf)}}).Ids().size(), size_t(1));
			});
		});
	}

	void TransferAtOnceTests()
	{
		Run("stock engine: two who change the two moves of one transfer at once leave it as one after the other would", []
		{
			const FEngineWorld World;
			World.Receive(5);
			World.Receive(5, World.Desk);
			st_id Transfer = 0;
			st_id Lamp = 0;
			st_id Desk = 0;
			st_id Second = 0;
			std::vector<st_id> SecondMoves;
			AsSystem([&](FEnv& Env)
			{
				World.ReserveDeliveriesByHand(Env);
				const FRecordset Made = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 1}, {World.Desk, 1}})});
				Base::Write(Made, Env.Vals({{"move_type", "one"}}));
				Made.Related("move_ids").Call(Stock::ConfirmMoves);
				Transfer = Made.Id();
				Lamp = Made.Related("move_ids").Filtered([&](const FRecordset& Move)
				{ return Move.Related("product_id").Id() == World.Product; })
				           .Id();
				Desk = Made.Related("move_ids").Filtered([&](const FRecordset& Move)
				{ return Move.Related("product_id").Id() == World.Desk; })
				           .Id();
				const FRecordset Other = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 1}, {World.Desk, 1}})});
				Other.Related("move_ids").Call(Stock::ConfirmMoves);
				Second = Other.Id();
				SecondMoves = Other.Related("move_ids").Ids();
				Env.Commit();
			});
			const auto StateNow = [](st_id Id)
			{
				std::string State;
				AsSystem([&](FEnv& Env)
				{ State = StateOf(Env["stock.picking"].Browse({Id})); });
				return State;
			};
			CHECK_EQ(AtOnce(StepOn(Stock::ReserveMoves, Lamp), StepOn(Stock::ReserveMoves, Desk)), "");
			CHECK_EQ(StateNow(Transfer), "assigned"); // ready only when both are
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["stock.picking"].Browse({Transfer}), Env.Vals({{"move_type", "direct"}}));
				Env.Commit();
			});
			CHECK_EQ(AtOnce(StepOn(Stock::UnreserveMoves, Lamp), StepOn(Stock::UnreserveMoves, Desk)), "");
			CHECK_EQ(StateNow(Transfer), "confirmed");
			AsSystem([&](FEnv& Env)
			{
				Env["stock.move"].Browse({Lamp, Desk}).Call(Stock::ReserveMoves);
				Env.Commit();
			});
			CHECK_EQ(AtOnce(FinishOne(Lamp), FinishOne(Desk)), "");
			CHECK_EQ(StateNow(Transfer), "done");
			CHECK_EQ(AtOnce(StepOn(Stock::CancelMoves, SecondMoves.at(0)), StepOn(Stock::CancelMoves, SecondMoves.at(1))), "");
			CHECK_EQ(StateNow(Second), "cancel");
		});

		Run("stock engine: two who confirm moves of one kind at once share a transfer; two who cancel one move let go once", []
		{
			const FEngineWorld World;
			World.Receive(2);
			st_id First = 0;
			st_id Next = 0;
			st_id WithoutTransfer = 0;
			AsSystem([&](FEnv& Env)
			{
				World.ReserveDeliveriesByHand(Env);
				First = World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1);
				Next = World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1);
				WithoutTransfer = World.MakeMove(Env, World.Shelf, World.Customers, 0, 2);
				Env["stock.move"].Browse({WithoutTransfer}).Call(Stock::ConfirmMoves); // holds both
				Env.Commit();
			});
			CHECK_EQ(AtOnce(StepOn(Stock::ConfirmMoves, First), StepOn(Stock::ConfirmMoves, Next)), "");
			CHECK_EQ(AtOnce(StepOn(Stock::CancelMoves, WithoutTransfer), StepOn(Stock::CancelMoves, WithoutTransfer)), "");
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Transfer = Env["stock.move"].Browse({First}).Related("picking_id");
				CHECK(!Transfer.IsEmpty());
				CHECK_EQ(Env["stock.move"].Browse({Next}).Related("picking_id").Id(), Transfer.Id());
				CHECK(World.OnShelf(Env) == std::make_pair(2.0, 0.0));
				CHECK_EQ(StateOf(Env["stock.move"].Browse({WithoutTransfer})), "cancel");
			});
		});
	}

	void AccessTests()
	{
		Run("stock engine: an Inventory user moves stock by the buttons, but writes neither quants nor states; others cannot", []
		{
			const FEngineWorld World;
			World.Receive(4);
			st_id Delivery = 0;
			st_id Quant = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Out = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 4)});
				Out.Call(Stock::ConfirmMoves);
				Delivery = Out.Related("picking_id").Id();
				Quant = Base::Search(Env["stock.quant"], FDomain{{.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Shelf)}}).Id();
				Env.Commit();
			});
			CHECK_EQ(On(World.AsClerk, "stock.quant", "write", FJsonDoc{{"ids", {Quant}}, {"values", {{"quantity", 100}}}}).Status, 403);
			CHECK(On(World.AsClerk, "stock.picking", "write", FJsonDoc{{"ids", {Delivery}}, {"values", {{"state", "done"}}}}).Status != 200);
			CHECK(On(World.AsClerk, "stock.move", "call/_action_done", FJsonDoc{{"ids", {Delivery}}, {"args", {false}}}).Status != 200); // not a button
			CHECK(On(World.AsNobody, "stock.picking", "call/button_validate", FJsonDoc{{"ids", {Delivery}}}).Status != 200);
			AsSystem([&](FEnv& Env)
			{ CHECK(World.OnShelf(Env) == std::make_pair(4.0, 4.0)); });
			CHECK_EQ(On(World.AsClerk, "stock.picking", "call/do_unreserve", FJsonDoc{{"ids", {Delivery}}}).Status, 200);
			AsSystem([&](FEnv& Env)
			{ CHECK(World.OnShelf(Env) == std::make_pair(4.0, 0.0)); });
			CHECK_EQ(On(World.AsClerk, "stock.picking", "call/action_assign", FJsonDoc{{"ids", {Delivery}}}).Status, 200);
			AsSystem([&](FEnv& Env)
			{ CHECK(World.OnShelf(Env) == std::make_pair(4.0, 4.0)); });
			const FRemote Done = On(World.AsClerk, "stock.picking", "call/button_validate", FJsonDoc{{"ids", {Delivery}}});
			CHECK_EQ(Done.Status, 200);
			AsSystem([&](FEnv& Env)
			{
				CHECK(World.OnShelf(Env) == std::make_pair(0.0, 0.0));
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({Delivery})), "done");
				Delivery = World.MakeTransfer(Env, {{World.Product, 1}});
				Env.Commit();
			});
			CHECK_EQ(On(World.AsClerk, "stock.picking", "call/action_confirm", FJsonDoc{{"ids", {Delivery}}}).Status, 200);
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(StateOf(Env["stock.picking"].Browse({Delivery})), "confirmed"); }); // nothing left to hold
			CHECK_EQ(On(World.AsClerk, "stock.picking", "call/action_cancel", FJsonDoc{{"ids", {Delivery}}}).Status, 200);
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(StateOf(Env["stock.picking"].Browse({Delivery})), "cancel"); });
		});
	}

	void AppsStockEngineTestsEach()
	{
		InAndOutTests();
		HoldTests();
		ByHandTests();
		BackorderTests();
		AtOnceTests();
		TransferAtOnceTests();
		AccessTests();
	}
} // namespace

extern const FArea AppsStockEngineTests;
constinit const FArea AppsStockEngineTests("stock engine", {&AppTlinetried}, AppsStockEngineTestsEach);
