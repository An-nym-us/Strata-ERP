// Purchase orders and Inventory: the receipt a confirmed order makes, what of it came and went back, how it follows the
// order, what is cancelled, and what a buyer who is not of the warehouse sees of it.
#include "Harness.h"
#include "PurchaseWorld.h"
#include "StockChainWorld.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "apps/StockEngineWorld.h"
#include "purchase/Purchase.h"
#include "stock/StockCorrect.h"
#include "stock/StockMoves.h"
#include "stock/StockReturn.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

using namespace Strata;
using namespace PurchaseWorld;
using StockChainWorld::CheckStockHolds;
using StockChainWorld::DoSome;
using StockChainWorld::StatesOf;

namespace
{
	// Records in the order they were made in.
	st_id AsMade(const FRecordset& One)
	{
		return One.Id();
	}
	FRecordset MovesOf(const FRecordset& Order)
	{
		return Order.Sudo().Mapped("order_line.move_ids").Sorted(AsMade);
	}
	FRecordset ReceiptsOf(const FRecordset& Order)
	{
		return Order.Sudo().Related("picking_ids").Sorted(AsMade);
	}
	std::string ReceiptState(const FRecordset& Order)
	{
		return std::string(Order.Get("receipt_status").AsStr());
	}
	double Received(const FRecordset& Line)
	{
		return Line.Get("qty_received").AsFloat();
	}
	// Orders another quantity on a line.
	void AskFor(const FRecordset& Line, double Quantity)
	{
		Base::Write(Line, Line.Env().Vals({{"product_qty", FValue(Quantity)}}));
	}
	void Validate(const FRecordset& Transfer)
	{
		Transfer.Call(Stock::ValidateTransfer);
	}
	// An order confirmed and kept: its id.
	st_id Placed(const FPurchaseWorld& World, const std::vector<FPurchaseWorld::FAsked>& Lines)
	{
		const st_id Made = World.KeptRequest(Lines);
		FPurchaseWorld::Keep(World.Nia, [&](FEnv& Env)
		{ OrderIn(Env, Made).Call(Purchase::ConfirmOrder); });
		return Made;
	}

	void ConfirmingTests()
	{
		Run("purchase receipts: a confirmed order makes one receipt of its goods, and none of services", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Keep(World.Admin, [&](FEnv& Env)
			{ Base::Create(Env["product.product"], Env.Vals({{"name", "Advice"}, {"type", "service"}})); });
			AsUser(World.Nia, [&](FEnv& Env)
			{
				const st_id Advice = Base::Search(Env["product.product"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "Advice"}}).Id();
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 2, .Unit = World.Dozens}, {.Product = World.Desk, .Quantity = 3}, {.Product = Advice, .Quantity = 1}});
				CHECK(ReceiptsOf(Order).IsEmpty());
				CHECK_EQ(ReceiptState(Order), "");
				Order.Call(Purchase::ConfirmOrder);
				const FRecordset Transfer = ReceiptsOf(Order);
				CHECK_EQ(Transfer.Num(), uint32_t{1});
				CHECK_EQ(Order.Get("incoming_picking_count").AsInt(), 1);
				CHECK_EQ(Transfer.Related("picking_type_id").Id(), World.Receipts);
				CHECK_EQ(Transfer.Related("location_id").Id(), World.Vendors);
				CHECK_EQ(Transfer.Related("location_dest_id").Id(), World.Shelf);
				CHECK_EQ(Transfer.Related("partner_id").Id(), World.Acme);
				CHECK_EQ(std::string(Transfer.Get("origin").AsStr()), "P00001");
				CHECK_EQ(Transfer.Related("purchase_id").Id(), Order.Id());
				CHECK(Transfer.Related("user_id").IsEmpty());
				CHECK_EQ(StateOf(Transfer), "assigned");
				const FRecordset Moves = MovesOf(Order);
				CHECK_EQ(Moves.Num(), uint32_t{2});
				CHECK_EQ(Moves[0].Related("uom_id").Id(), World.Dozens);
				CHECK_EQ(Moves[0].Get("product_uom_qty").AsFloat(), 2.0);
				CHECK_EQ(Moves[0].Related("purchase_line_id").Id(), LinesOf(Order)[0].Id());
				CHECK_EQ(Moves[1].Get("product_uom_qty").AsFloat(), 3.0);
				CHECK_EQ(ReceiptState(Order), "pending");
				Order.Call(Purchase::ConfirmOrder);
				CHECK_EQ(MovesOf(Order).Num(), uint32_t{2});
			});
		});

		Run("purchase receipts: orders confirmed together get a receipt each, and the one that needs approval gets none yet", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Keep(World.Admin, [&](FEnv& Env)
			{ Env["res.config.settings"].Call(TMethod<bool(FVals)>{"set_values"}, Env.Vals({{"po_order_approval", true}, {"po_double_validation_amount", 100.0}})); });
			AsUser(World.Nia, [&](FEnv& Env)
			{
				const FRecordset First = World.Request(Env, {{.Product = World.Product, .Quantity = 2, .Price = 1}, {.Product = World.Desk, .Quantity = 3, .Price = 1}});
				const FRecordset Dear = World.Request(Env, {{.Product = World.Product, .Quantity = 1, .Price = 100}});
				const FRecordset Second = World.Request(Env, {{.Product = World.Product, .Quantity = 4, .Price = 1}});
				(First | Dear | Second).Call(Purchase::ConfirmOrder);
				CHECK_EQ(std::string(Dear.Get("state").AsStr()), "to approve");
				CHECK(ReceiptsOf(Dear).IsEmpty() && ReceiptState(Dear).empty());
				for (const FRecordset&& Order : First | Second)
				{
					CHECK_EQ(std::string(Order.Get("state").AsStr()), "purchase");
					CHECK_EQ(ReceiptsOf(Order).Num(), 1U);
					CHECK_EQ(ReceiptsOf(Order).Related("move_ids").Num(), Order.Related("order_line").Num());
					CHECK_EQ(ReceiptState(Order), "pending");
				}
				CHECK_EQ(MovesOf(Second).Get("product_uom_qty").AsFloat(), 4.0);
				Validate(ReceiptsOf(First));
				CHECK_EQ(ReceiptState(First), "full");
				CHECK_EQ(ReceiptState(Second), "pending");
			});
		});

		Run("purchase receipts: what was received of a service is typed, of goods it is counted", []
		{
			const FPurchaseWorld World;
			st_id Goods = 0;
			st_id Work = 0;
			FPurchaseWorld::Keep(World.Admin, [&](FEnv& Env)
			{
				const st_id Advice = Base::Create(Env["product.product"], Env.Vals({{"name", "Advice"}, {"type", "service"}})).Id();
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 5}, {.Product = Advice, .Quantity = 3}});
				Goods = LinesOf(Order)[0].Id();
				Work = LinesOf(Order)[1].Id();
				Order.Call(Purchase::ConfirmOrder);
			});
			const auto Type = [&](st_id Line, double Quantity)
			{ return On(World.AsBuyer, "purchase.order.line", "write", FJsonDoc{{"ids", {Line}}, {"values", {{"qty_received", Quantity}}}}).Status; };
			CHECK_EQ(Type(Work, 2), 200);
			CHECK_EQ(Type(Goods, 0), 200); // what stands there
			CHECK_EQ(Type(Goods, 1), 422);
			AsSystem([&](const FEnv& Env)
			{
				const FRecordset Line = Env["purchase.order.line"].Browse({Work});
				CHECK_EQ(Line.Get("qty_received").AsFloat(), 2.0);
				CHECK_EQ(std::string(Line.Get("qty_received_method").AsStr()), "manual");
				const FRecordset Order = Line.Related("order_id");
				CHECK_EQ(ReceiptState(Order), "pending");
				ReceiptsOf(Order).Call(Stock::ValidateTransfer);
				CHECK_EQ(ReceiptState(Order), "full");
				CHECK_EQ(Line.Get("qty_received").AsFloat(), 2.0); // the receipt says nothing of it
				CHECK_EQ(LinesOf(Order)[0].Get("qty_received").AsFloat(), 5.0);
				CHECK_ERROR("typed for services alone", Base::Create(Env["purchase.order.line"], Env.Vals({{"order_id", FValue::Ref(Order.Id())}, {"product_id", FValue::Ref(World.Product)}, {"product_qty", 1.0}, {"qty_received", 1.0}})));
			});
		});

		Run("purchase receipts: an order for nothing, or for services alone, waits for no receipt", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Advice = Base::Create(Env["product.product"], Env.Vals({{"name", "Advice"}, {"type", "service"}})).Id();
				const FRecordset Order = World.Request(Env, {{.Product = Advice, .Quantity = 1}, {.Product = World.Product, .Quantity = 0}});
				Order.Call(Purchase::ConfirmOrder);
				CHECK(ReceiptsOf(Order).IsEmpty());
				CHECK_EQ(ReceiptState(Order), "");
			});
		});

		Run("purchase receipts: two who confirm at the same time make one receipt", []
		{
			const FPurchaseWorld World;
			const st_id Order = World.KeptRequest({{.Product = World.Product, .Quantity = 5}});
			const auto Confirm = [Order](FEnv& Env)
			{ OrderIn(Env, Order).Call(Purchase::ConfirmOrder); };
			CHECK_EQ(AtOnce(Confirm, Confirm, true, World.Admin, World.Nia), "");
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(MovesOf(OrderIn(Env, Order)).Num(), uint32_t{1});
				CHECK_EQ(ReceiptsOf(OrderIn(Env, Order)).Num(), uint32_t{1});
				CHECK_EQ(MovesOf(OrderIn(Env, Order)).Get("product_uom_qty").AsFloat(), 5.0);
			});
		});

		Run("purchase receipts: goods come in by the steps of the warehouse, and count once they came from the vendor", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["stock.warehouse"].Browse({World.Warehouse}), Env.Vals({{"reception_steps", "two_steps"}}));
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 4}});
				Order.Call(Purchase::ConfirmOrder);
				const FRecordset Move = MovesOf(Order);
				CHECK_EQ(Move.Num(), uint32_t{1});
				CHECK_EQ(Move.Related("location_dest_id").Id(), Env["stock.warehouse"].Browse({World.Warehouse}).Related("wh_input_stock_loc_id").Id());
				Validate(Move.Related("picking_id"));
				CHECK_EQ(Received(LinesOf(Order)), 4.0);
				CHECK_EQ(ReceiptState(Order), "full");
				const FRecordset Onward = Move.Related("move_dest_ids");
				CHECK_EQ(Onward.Num(), uint32_t{1});
				Validate(Onward.Related("picking_id"));
				CHECK_EQ(Received(LinesOf(Order)), 4.0);
				CHECK_EQ(World.OnShelf(Env).first, 4.0);
				CheckStockHolds(Env);
			});
		});
	}

	void ReceivedTests()
	{
		Run("purchase receipts: what came is counted in the line's unit, and the rest waits or is given up", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 2, .Unit = World.Dozens}});
				Order.Call(Purchase::ConfirmOrder);
				DoSome(Env, MovesOf(Order).Id(), 0.5);
				CHECK_EQ(Received(LinesOf(Order)), 0.5);
				CHECK_EQ(World.OnShelf(Env).first, 6.0);
				CHECK_EQ(ReceiptState(Order), "partial");
				CHECK_EQ(ReceiptsOf(Order).Num(), uint32_t{2});
				const FRecordset Rest = MovesOf(Order)[1];
				CHECK_EQ(Rest.Get("product_qty").AsFloat(), 18.0);
				CHECK_EQ(Rest.Related("purchase_line_id").Id(), LinesOf(Order).Id());
				Rest.Call(Stock::CancelMoves);
				CHECK_EQ(ReceiptState(Order), "full");
				CHECK_EQ(Received(LinesOf(Order)), 0.5);
			});
		});

		Run("purchase receipts: a return to the vendor is taken off, unless it says that the order stays as it is", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 10}});
				Order.Call(Purchase::ConfirmOrder);
				const st_id Transfer = ReceiptsOf(Order).Id();
				Validate(ReceiptsOf(Order));
				CHECK_EQ(Received(LinesOf(Order)), 10.0);
				FPurchaseWorld::Returned(Env, Transfer, 3, false);
				CHECK_EQ(Received(LinesOf(Order)), 10.0); // not gone yet
				FPurchaseWorld::Returned(Env, Transfer, 2, true);
				CHECK_EQ(Received(LinesOf(Order)), 8.0);
				CHECK_EQ(ReceiptState(Order), "full");
				const FRecordset Kept = FPurchaseWorld::Return(Env, Transfer, 1);
				Base::Write(Kept.Related("line_ids"), Env.Vals({{"to_refund", false}}));
				Kept.Call(Stock::CreateReturn);
				Validate(Kept.Related("new_picking_id"));
				CHECK_EQ(Received(LinesOf(Order)), 8.0);
				CHECK_EQ(World.OnShelf(Env).first, 7.0);
				CheckStockHolds(Env);
			});
		});

		Run("purchase receipts: goods sent in exchange count as those they replace do", []
		{
			// Of ten lamps some go back and are sent again: so many with the order told of it, so many without.
			const auto Exchange = [](const FEnv& Env, const FRecordset& Transfer, double Told, double Untold)
			{
				const FRecordset Wizard = FPurchaseWorld::Return(Env, Transfer.Id(), Told);
				Base::Copy(Wizard.Related("line_ids"), Env.Vals({{"quantity", FValue(Untold)}, {"to_refund", false}}));
				Wizard.Call(Stock::CreateExchange);
				Validate(Wizard.Related("new_picking_id"));
				return Wizard.Related("exchange_picking_id");
			};
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 10}});
				Order.Call(Purchase::ConfirmOrder);
				const FRecordset Receipt = ReceiptsOf(Order);
				Validate(Receipt);
				const FRecordset Untold = Exchange(Env, Receipt, 0, 2);
				CHECK_EQ(Received(LinesOf(Order)), 10.0);
				const FRecordset Sent = Untold.Related("move_ids");
				AskFor(LinesOf(Order), 11); // one more is expected beside the two
				CHECK_EQ(Sent.Get("product_qty").AsFloat(), 2.0);
				AskFor(LinesOf(Order), 10);
				CHECK_EQ(StateOf(Sent), "assigned");
				DoSome(Env, Sent.Id(), 1);
				CHECK_EQ(Received(LinesOf(Order)), 10.0);
				Validate(ReceiptsOf(Order)[ReceiptsOf(Order).Num() - 1]); // the rest of it counts no more than the first
				CHECK_EQ(Received(LinesOf(Order)), 10.0);
				CHECK_EQ(World.OnShelf(Env).first, 10.0);

				const FRecordset Told = Exchange(Env, Untold, 1, 0); // of what counted for nothing one goes back, and is taken off
				CHECK_EQ(Received(LinesOf(Order)), 9.0);
				Validate(Told);
				CHECK_EQ(Received(LinesOf(Order)), 10.0);

				const FRecordset Both = Exchange(Env, Receipt, 3, 4);
				CHECK_EQ(Received(LinesOf(Order)), 7.0);
				CHECK_EQ(Both.Related("move_ids").Num(), uint32_t{2});
				Validate(Both);
				CHECK_EQ(Received(LinesOf(Order)), 10.0);
				CHECK_EQ(World.OnShelf(Env).first, 10.0);
				CheckStockHolds(Env);
			});
		});

		Run("purchase receipts: whoever receives and returns the goods needs no role of Purchase, and the order knows of it", []
		{
			const FPurchaseWorld World;
			const st_id Order = Placed(World, {{.Product = World.Product, .Quantity = 5}});
			st_id Transfer = 0;
			AsSystem([&](FEnv& Env)
			{ Transfer = ReceiptsOf(OrderIn(Env, Order)).Id(); });
			FPurchaseWorld::Keep(World.Sal, [&](FEnv& Env)
			{
				DoSome(Env, Env["stock.picking"].Browse({Transfer}).Related("move_ids").Id(), 4);
				FPurchaseWorld::Returned(Env, Transfer, 1, true);
			});
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Received(LinesOf(OrderIn(Env, Order))), 3.0);
				CHECK_EQ(ReceiptState(OrderIn(Env, Order)), "partial");
			});
		});

		Run("purchase receipts: a correction of a receipt changes what the order received", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 10}});
				Order.Call(Purchase::ConfirmOrder);
				Validate(ReceiptsOf(Order));
				for (const double Counted : {7.0, 9.0})
				{
					const FRecordset Correction = Base::Create(Env["stock.correction"], Env.Vals({{"picking_id", FValue::Ref(ReceiptsOf(Order).Id())}, {"reason", "Counted wrong"}}));
					Base::Write(Correction.Related("line_ids"), Env.Vals({{"quantity", FValue(Counted)}}));
					Correction.Call(Stock::ValidateCorrection);
					CHECK_EQ(Received(LinesOf(Order)), Counted);
				}
			});
		});
	}

	void FollowingTests()
	{
		Run("purchase receipts: the buyer is told what will not come any more, and nobody of what still does", []
		{
			const FPurchaseWorld World;
			const st_id Order = Placed(World, {{.Product = World.Product, .Quantity = 10}, {.Product = World.Desk, .Quantity = 3}});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Moves = MovesOf(OrderIn(Env, Order));
				DoSome(Env, Moves[0].Id(), 4); // the desks and six lamps go to a backorder
				CHECK(OrderIn(Env, Order).Related("activity_ids").IsEmpty());
				Env.Commit();
			});
			FPurchaseWorld::Keep(World.Sal, [&](FEnv& Env)
			{
				const FRecordset Rest = ReceiptsOf(OrderIn(Env, Order))[1].Sudo(false);
				Base::Write(Rest.Related("move_ids").Filtered([&](const FRecordset& Move)
				{ return Move.Related("product_id").Id() == World.Product; }),
				            Env.Vals({{"quantity", 2.0}}));
				const auto GivenUp = Env.WithContext({{"cancel_backorder", true}});
				Validate(Rest);
			});
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(ReceiptState(OrderIn(Env, Order)), "full");
				const FRecordset Told = OrderIn(Env, Order).Related("activity_ids");
				CHECK_EQ(Told.Num(), uint32_t{1});
				CHECK_EQ(Told.Related("user_id").Id(), World.Nia);
				CHECK_EQ(std::string(Told.Get("note").AsStr()), "4 Units Lamp");

				const FRecordset Nobodys = World.Request(Env, {{.Product = World.Product, .Quantity = 2}});
				Nobodys.Call(Purchase::ConfirmOrder);
				Base::Write(MovesOf(Nobodys), Env.Vals({{"quantity", 0.5}}));
				MovesOf(Nobodys).Call(Stock::FinishMoves, true);
				CHECK(Nobodys.Related("activity_ids").IsEmpty());
				CHECK(!Nobodys.Related("message_ids").Filtered([](const FRecordset& Note)
				{ return Has(std::string(Note.Get("body").AsStr()), "1.5 Units Lamp"); })
				           .IsEmpty());
			});
		});

		Run("purchase receipts: more ordered is expected in the open receipt, or in one of its own once that is done", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 2, .Unit = World.Dozens}});
				Order.Call(Purchase::ConfirmOrder);
				const FRecordset Line = LinesOf(Order);
				AskFor(Line, 3);
				CHECK_EQ(MovesOf(Order).Num(), uint32_t{1});
				CHECK_EQ(MovesOf(Order).Get("product_uom_qty").AsFloat(), 3.0);
				Validate(ReceiptsOf(Order));
				AskFor(Line, 4);
				CHECK_EQ(MovesOf(Order).Num(), uint32_t{2});
				CHECK_EQ(MovesOf(Order)[1].Get("product_qty").AsFloat(), 12.0);
				CHECK_EQ(ReceiptState(Order), "partial");
				AskFor(Line, 4); // the same again changes nothing
				CHECK_EQ(MovesOf(Order).Num(), uint32_t{2});
			});
		});

		Run("purchase receipts: less ordered is taken from what is open, never from what came", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 10}});
				Order.Call(Purchase::ConfirmOrder);
				const FRecordset Line = LinesOf(Order);
				DoSome(Env, MovesOf(Order).Id(), 4);
				AskFor(Line, 7);
				CHECK_EQ(MovesOf(Order)[1].Get("product_uom_qty").AsFloat(), 3.0);
				AskFor(Line, 3); // as Odoo: allowed, and nothing goes back by itself
				CHECK_EQ(StatesOf(Env, MovesOf(Order).Ids()), "done cancel");
				CHECK_EQ(ReceiptState(Order), "full");
				CHECK_EQ(Received(Line), 4.0);
				CHECK_ERROR("it cannot be ordered back", Env.Atomic([&]
				{ AskFor(Line, -1); }));
				AskFor(Line, 4);
				CHECK_EQ(ReceiptState(Order), "full");
				AskFor(Line, 6);
				CHECK_EQ(StatesOf(Env, MovesOf(Order).Ids()), "done cancel assigned");
				CHECK_EQ(MovesOf(Order)[2].Get("product_uom_qty").AsFloat(), 2.0);
			});
		});

		Run("purchase receipts: an order cancelled, reopened for less than was received and placed again sends the rest back", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 10}, {.Product = World.Desk, .Quantity = 2}});
				Order.Call(Purchase::ConfirmOrder);
				Validate(ReceiptsOf(Order));
				const FRecordset Line = LinesOf(Order)[0];
				Order.Call(Purchase::CancelOrder);
				Order.Call(Purchase::ReopenOrder);
				AskFor(Line, 4);
				CHECK_EQ(MovesOf(Order).Num(), uint32_t{2}); // nothing yet
				Order.Call(Purchase::ConfirmOrder);
				CHECK_EQ(StatesOf(Env, MovesOf(Order).Ids()), "done done assigned");
				const FRecordset Back = MovesOf(Order)[2];
				CHECK_EQ(Back.Get("product_uom_qty").AsFloat(), 6.0);
				CHECK_EQ(Back.Related("location_dest_id").Get("usage").AsStr(), "supplier");
				Validate(Back.Related("picking_id"));
				CHECK_EQ(Received(Line), 4.0);
				CheckStockHolds(Env);
			});
		});

		Run("purchase receipts: what the warehouse gave up does not come back because less is ordered", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 10}});
				Order.Call(Purchase::ConfirmOrder);
				DoSome(Env, MovesOf(Order).Id(), 4);
				MovesOf(Order)[1].Call(Stock::CancelMoves);
				AskFor(LinesOf(Order), 8);
				CHECK_EQ(StatesOf(Env, MovesOf(Order).Ids()), "done cancel");
			});
		});

		Run("purchase receipts: goods added to a return come off the order, on a line of their own when it bought none", []
		{
			const FPurchaseWorld World;
			World.Receive(5, World.Desk);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 10}});
				Order.Call(Purchase::ConfirmOrder);
				Validate(ReceiptsOf(Order));
				const FRecordset Line = LinesOf(Order);
				const FRecordset Back = Env["stock.picking"].Browse({FPurchaseWorld::Returned(Env, ReceiptsOf(Order).Id(), 1, false)});
				for (const st_id Item : {World.Product, World.Desk})
				{
					const FRecordset Added = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Vendors, Back.Related("picking_type_id").Id(), 2, 0, Item)});
					Base::Write(Added, Env.Vals({{"picking_id", FValue::Ref(Back.Id())}}));
				}
				Validate(Back);
				CHECK_EQ(Received(Line), 7.0);
				const FRecordset Desk = LinesOf(Order) - Line;
				CHECK_EQ(Desk.Num(), 1U);
				CHECK_EQ(Desk.Get("product_qty").AsFloat(), 0.0);
				CHECK_EQ(Received(Desk), -2.0);
				CheckStockHolds(Env);
			});
		});

		Run("purchase receipts: a line added to a confirmed order joins its receipt, and another day moves it", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 1}});
				Base::Write(LinesOf(Order), Env.Vals({{"date_planned", FValue(FDatetimeValue::Of(2027, 5, 8))}}));
				Order.Call(Purchase::ConfirmOrder);
				CHECK(ReceiptsOf(Order).Get("scheduled_date").AsDatetime() == FDatetimeValue::Of(2027, 5, 8));
				Base::Create(Env["purchase.order.line"], Env.Vals({{"order_id", FValue::Ref(Order.Id())}, {"product_id", FValue::Ref(World.Desk)}, {"product_qty", 2.0}, {"date_planned", FValue(FDatetimeValue::Of(2027, 5, 6))}}));
				CHECK_EQ(ReceiptsOf(Order).Num(), uint32_t{1});
				CHECK_EQ(MovesOf(Order).Num(), uint32_t{2});
				CHECK(ReceiptsOf(Order).Get("scheduled_date").AsDatetime() == FDatetimeValue::Of(2027, 5, 6));
				Base::Write(LinesOf(Order), Env.Vals({{"date_planned", FValue(FDatetimeValue::Of(2027, 6, 1))}}));
				for (const FRecordset&& Move : MovesOf(Order))
				{
					CHECK(Move.Get("date").AsDatetime() == FDatetimeValue::Of(2027, 6, 1));
					CHECK(Move.Get("date_deadline").AsDatetime() < FDatetimeValue::Of(2027, 5, 9)); // as Odoo: what was promised stays
				}
				CHECK(ReceiptsOf(Order).Get("scheduled_date").AsDatetime() == FDatetimeValue::Of(2027, 6, 1));
			});
		});

		Run("purchase receipts: a receipt names the vendor's number beside the order's, and a placed order says what was changed on it", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 5}});
				const auto Saying = [&](const std::string& Words)
				{
					return Order.Related("message_ids").Filtered([&](const FRecordset& Note)
					{ return Has(std::string(Note.Get("body").AsStr()), Words); })
					    .Num();
				};
				const std::string Name(Order.Get("name").AsStr());
				Base::Write(Order, Env.Vals({{"partner_ref", "A-77"}}));
				Base::Write(LinesOf(Order), Env.Vals({{"product_qty", 4.0}}));
				CHECK_EQ(Saying("Quantity:"), uint32_t{0}); // a request says nothing
				Order.Call(Purchase::ConfirmOrder);
				CHECK_EQ(std::string(MovesOf(Order).Get("origin").AsStr()), Name + " - A-77");
				const FRecordset Line = LinesOf(Order);
				Base::Write(Line, Env.Vals({{"product_qty", 6.0}, {"price_unit", 3.5}}));
				CHECK_EQ(Saying("Quantity: 4 -> 6"), uint32_t{1});
				CHECK_EQ(Saying("Unit Price:"), uint32_t{1});
				Base::Write(Line, Env.Vals({{"product_qty", 6.0}, {"price_unit", 3.5}})); // as it is
				CHECK_EQ(Saying("Unit Price:"), uint32_t{1});
				Base::Create(Env["purchase.order.line"], Env.Vals({{"order_id", FValue::Ref(Order.Id())}, {"product_id", FValue::Ref(World.Desk)}, {"product_qty", 2.0}}));
				CHECK_EQ(Saying("Added to the order:"), uint32_t{1});
				const FRecordset Plain = World.Request(Env, {{.Product = World.Product, .Quantity = 1}});
				Plain.Call(Purchase::ConfirmOrder);
				CHECK_EQ(std::string(MovesOf(Plain).Get("origin").AsStr()), std::string(Plain.Get("name").AsStr()));
			});
		});

		Run("purchase receipts: another day given to the order is its lines' and its open receipts'", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 1}, {.Product = World.Desk, .Quantity = 1}});
				const auto IsExpectedOn = [&](const FRecordset& One, const char* Field, int Day)
				{ return One.Get(Field).AsDatetime() == FDatetimeValue::Of(2027, 5, Day); };
				const auto Give = [&](int Day, const FVals& More)
				{
					FVals Values = More;
					Values.Set("date_planned", FValue(FDatetimeValue::Of(2027, 5, Day)));
					Base::Write(Order, Values);
				};
				Order.Call(Purchase::ConfirmOrder);
				Give(8, Env.Vals({}));
				for (const FRecordset&& Line : LinesOf(Order))
				{
					CHECK(IsExpectedOn(Line, "date_planned", 8));
				}
				CHECK(IsExpectedOn(ReceiptsOf(Order), "scheduled_date", 8));
				CHECK(IsExpectedOn(MovesOf(Order)[1], "date", 8));
				Base::Write(LinesOf(Order)[1], Env.Vals({{"date_planned", FValue(FDatetimeValue::Of(2027, 5, 6))}}));
				CHECK(IsExpectedOn(Order, "date_planned", 6)); // still the first of its lines
				Order.Call(Purchase::LockOrder);
				CHECK_ERROR("its lines stay as they are", Give(9, Env.Vals({})));
				CHECK(IsExpectedOn(LinesOf(Order)[0], "date_planned", 8));
			});
			const auto Line = [&](st_id Product)
			{ return FJsonDoc::array({0, 0, {{"product_id", Product}, {"product_qty", 1}}}); };
			const FRemote Made = On(World.AsBuyer, "purchase.order", "create", FJsonDoc{{"values", {{"partner_id", World.Acme}, {"picking_type_id", World.Receipts}, {"date_planned", "2027-05-08 00:00:00"}, {"order_line", FJsonDoc::array({Line(World.Product), Line(World.Desk)})}}}});
			CHECK_EQ(Made.Status, 200);
			const st_id Order = Made.Body.at("id").get<st_id>();
			const auto AreExpectedOn = [&](int First, int Last)
			{
				AsSystem([&](FEnv& Env)
				{
					const FRecordset Lines = LinesOf(OrderIn(Env, Order));
					CHECK(Lines[0].Get("date_planned").AsDatetime() == FDatetimeValue::Of(2027, 5, First));
					CHECK(Lines[1].Get("date_planned").AsDatetime() == FDatetimeValue::Of(2027, 5, Last));
				});
			};
			AreExpectedOn(8, 8);
			st_id Second = 0;
			AsSystem([&](FEnv& Env)
			{ Second = LinesOf(OrderIn(Env, Order))[1].Id(); });
			const FJsonDoc Own = FJsonDoc::array({FJsonDoc::array({1, Second, {{"date_planned", "2027-05-20 00:00:00"}}})});
			CHECK_EQ(On(World.AsBuyer, "purchase.order", "write", FJsonDoc{{"ids", {Order}}, {"values", {{"date_planned", "2027-05-12 00:00:00"}, {"order_line", Own}}}}).Status, 200);
			AreExpectedOn(12, 20);
		});

		Run("purchase receipts: a day given to a new order leaves the lines that were given a day of their own", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 2, {{"delay", 3}});
			const auto Line = [&](const char* Day, const char* Filled)
			{ return FJsonDoc::array({0, 0, {{"product_id", World.Product}, {"product_qty", 1}, {"date_planned", Day}, {"technical_date_planned", Filled}}}); };
			// As the form sends them: the order's own day, the vendor's three days later, and one typed by hand.
			const auto Lines = FJsonDoc::array({Line("2027-04-01 08:00:00", "2027-04-01 08:00:00"), Line("2027-04-04 08:00:00", "2027-04-04 08:00:00"), Line("2027-04-20 00:00:00", "2027-04-04 08:00:00")});
			const FRemote Made = On(World.AsBuyer, "purchase.order", "create", FJsonDoc{{"values", {{"partner_id", World.Acme}, {"picking_type_id", World.Receipts}, {"date_order", "2027-04-01 08:00:00"}, {"date_planned", "2027-05-08 00:00:00"}, {"order_line", Lines}}}});
			CHECK_EQ(Made.Status, 200);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Kept = LinesOf(OrderIn(Env, Made.Body.at("id").get<st_id>()));
				CHECK(Kept[0].Get("date_planned").AsDatetime() == FDatetimeValue::Of(2027, 5, 8));
				CHECK(Kept[1].Get("date_planned").AsDatetime() == FDatetimeValue::Of(2027, 5, 8));
				CHECK(Kept[2].Get("date_planned").AsDatetime() == FDatetimeValue::Of(2027, 4, 20));
			});
		});

		Run("purchase receipts: a day given to an order holds for lines added and for a vendor changed in the same save", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Bolt, World.Product, 2, {{"delay", 6}});
			const auto Line = [&](const char* Day, const char* Filled)
			{ return FJsonDoc::array({0, 0, {{"product_id", World.Product}, {"product_qty", 1}, {"price_unit", 3}, {"date_planned", Day}, {"technical_date_planned", Filled}}}); };
			const auto Save = [&](st_id Order, FJsonDoc Values)
			{
				Values["date_planned"] = "2027-05-31 00:00:00";
				CHECK_EQ(On(World.AsBuyer, "purchase.order", "write", FJsonDoc{{"ids", {Order}}, {"values", Values}}).Status, 200);
			};
			const auto IsOnThe31st = [](const FRecordset& One, const char* Field)
			{ return One.Get(Field).AsDatetime() == FDatetimeValue::Of(2027, 5, 31); };
			// One line there is and one added, whose day was filled in; and one added with a day of its own.
			const st_id Confirmed = Placed(World, {{.Product = World.Product, .Quantity = 1}});
			Save(Confirmed, {{"order_line", FJsonDoc::array({Line("2027-05-02 08:00:00", "2027-05-02 08:00:00"), Line("2027-05-03 08:00:00", "2027-05-02 08:00:00")})}});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Lines = LinesOf(OrderIn(Env, Confirmed));
				const FRecordset Moves = MovesOf(OrderIn(Env, Confirmed));
				CHECK_EQ(Lines.Num(), uint32_t{3});
				CHECK(IsOnThe31st(Lines[0], "date_planned") && IsOnThe31st(Lines[1], "date_planned"));
				CHECK(IsOnThe31st(Moves[0], "date") && IsOnThe31st(Moves[1], "date"));
				CHECK(Lines[2].Get("date_planned").AsDatetime() == FDatetimeValue::Of(2027, 5, 3, 8));
			});
			const st_id Asked = World.KeptRequest({{.Product = World.Product, .Quantity = 1}});
			AsSystem([&](FEnv& Env)
			{
				Base::Write(LinesOf(OrderIn(Env, Asked)), Env.Vals({{"price_unit", 0.0}}));
				Env.Commit();
			});
			Save(Asked, {{"partner_id", World.Bolt}});
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(LinesOf(OrderIn(Env, Asked)).Get("price_unit").AsFloat(), 2.0);
				CHECK(IsOnThe31st(LinesOf(OrderIn(Env, Asked)), "date_planned"));
				CHECK(IsOnThe31st(OrderIn(Env, Asked), "date_planned"));
			});
		});

		Run("purchase receipts: a copy of a receipt is expected too, until it is deleted", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 2}});
				Order.Call(Purchase::ConfirmOrder);
				Validate(ReceiptsOf(Order));
				CHECK_EQ(ReceiptState(Order), "full");
				const FRecordset Copy = Base::Copy(ReceiptsOf(Order), Env.Vals({}));
				CHECK_EQ(MovesOf(Order).Num(), uint32_t{2});
				CHECK_EQ(ReceiptState(Order), "partial");
				Base::Unlink(MovesOf(Order)[1]);
				CHECK_EQ(ReceiptState(Order), "full");
				Base::Unlink(Copy);
				CHECK_EQ(Received(LinesOf(Order)), 2.0);
			});
		});

		Run("purchase receipts: what came is said in the unit the reopened order is written in", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 24}});
				Order.Call(Purchase::ConfirmOrder);
				DoSome(Env, MovesOf(Order).Id(), 6);
				Order.Call(Purchase::CancelOrder);
				Order.Call(Purchase::ReopenOrder);
				Base::Write(LinesOf(Order), Env.Vals({{"uom_id", FValue::Ref(World.Dozens)}, {"product_qty", FValue(1.0)}}));
				CHECK_EQ(Received(LinesOf(Order)), 0.5);
				Order.Call(Purchase::ConfirmOrder);
				CHECK_EQ(MovesOf(Order)[2].Get("product_qty").AsFloat(), 6.0);
			});
		});

		Run("purchase receipts: a reopened order keeps the lines goods came for, with their product", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 10}, {.Product = World.Desk, .Quantity = 2}});
				Order.Call(Purchase::ConfirmOrder);
				DoSome(Env, MovesOf(Order)[0].Id(), 4);
				Order.Call(Purchase::CancelOrder);
				Order.Call(Purchase::ReopenOrder);
				const FRecordset Lamps = LinesOf(Order)[0];
				CHECK_ERROR("Goods were received for the line of Lamp", Base::Write(Lamps, Env.Vals({{"product_id", FValue::Ref(World.Desk)}})));
				Base::Write(Lamps, Env.Vals({{"product_id", FValue::Ref(World.Product)}, {"product_qty", 9.0}})); // the same is no other
				CHECK_ERROR("Goods were received for the line of Lamp", Base::Unlink(Lamps));
				Base::Write(LinesOf(Order)[1], Env.Vals({{"product_id", FValue::Ref(World.Product)}})); // nothing came for it
				Base::Unlink(LinesOf(Order)[1]);
				CHECK_EQ(LinesOf(Order).Num(), uint32_t{1});
				CHECK_EQ(Received(Lamps), 4.0);
			});
		});

		Run("purchase receipts: goods added by hand to a receipt count on the order's line of the same product, or on a new one that asked for none", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 2}});
				Order.Call(Purchase::ConfirmOrder);
				const FRecordset Receipt = ReceiptsOf(Order);
				const st_id More = World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 3);
				const st_id Desks = World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 4, 0, World.Desk);
				Base::Write(Env["stock.move"].Browse({More, Desks}), Env.Vals({{"picking_id", FValue::Ref(Receipt.Id())}}));
				Validate(Receipt);
				CHECK_EQ(LinesOf(Order).Num(), uint32_t{2});
				const FRecordset Lamps = LinesOf(Order).Filtered([&](const FRecordset& Line)
				{ return Line.Related("product_id").Id() == World.Product; });
				const FRecordset Added = LinesOf(Order) - Lamps;
				CHECK_EQ(Received(Lamps), 5.0);
				CHECK_EQ(Lamps.Get("product_qty").AsFloat(), 2.0);
				CHECK_EQ(Received(Added), 4.0);
				CHECK_EQ(Added.Get("product_qty").AsFloat(), 0.0);
				CHECK_EQ(ReceiptState(Order), "full");
				CHECK_EQ(ReceiptsOf(Order).Num(), uint32_t{1});
				CheckStockHolds(Env);
			});
		});

		Run("purchase receipts: another product brought by a copied receipt counts for nothing", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 2}});
				Order.Call(Purchase::ConfirmOrder);
				Validate(ReceiptsOf(Order));
				const FRecordset Copy = Base::Copy(ReceiptsOf(Order), Env.Vals({}));
				Base::Write(Copy.Related("move_ids"), Env.Vals({{"product_id", FValue::Ref(World.Desk)}}));
				Validate(Copy);
				CHECK_EQ(StatesOf(Env, MovesOf(Order).Ids()), "done done");
				CHECK_EQ(Received(LinesOf(Order)), 2.0);
			});
		});

		Run("purchase receipts: a copied receipt of something else, in another kind of unit, stands in no other's way", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FValue Kilos = FValue::Ref(Env.Ref("stock.uom_kg").Id());
				const st_id Paint = Base::Create(Env["product.product"], Env.Vals({{"name", "Paint"}, {"uom_id", Kilos}, {"is_storable", true}})).Id();
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 10}});
				Order.Call(Purchase::ConfirmOrder);
				const auto CopyOf = [&](const FRecordset& Receipt, double Quantity)
				{
					const FRecordset Copy = Base::Copy(Receipt, Env.Vals({}));
					Base::Write(Copy.Related("move_ids"), Env.Vals({{"product_id", FValue::Ref(Paint)}, {"uom_id", Kilos}, {"product_uom_qty", FValue(Quantity)}}));
					return Copy;
				};
				DoSome(Env, MovesOf(Order)[0].Id(), 4);
				Validate(CopyOf(ReceiptsOf(Order)[0], 5));
				const FRecordset Open = CopyOf(ReceiptsOf(Order)[0], 5);
				Open.Related("move_ids").Call(Stock::ConfirmMoves);
				AskFor(LinesOf(Order), 12); // the lamps' own backorder brings the two more, not the paint
				CHECK_EQ(MovesOf(Order)[1].Get("product_qty").AsFloat(), 8.0);
				AskFor(LinesOf(Order), 10);
				CHECK_EQ(Open.Related("move_ids").Get("product_qty").AsFloat(), 5.0);
				Validate(ReceiptsOf(Order)[1]);
				CHECK_EQ(Received(LinesOf(Order)), 10.0);

				// Of paint given up nobody is told that lamps are missing.
				const auto OfLamps = [&]
				{ return Order.Related("message_ids").Filtered([](const FRecordset& Note)
				  { return Has(std::string(Note.Get("body").AsStr()), "Lamp"); })
					  .Num(); };
				const uint32_t Before = OfLamps();
				Base::Write(Open.Related("move_ids"), Env.Vals({{"quantity", 1.0}}));
				Open.Related("move_ids").Call(Stock::FinishMoves, true);
				CHECK(Order.Related("activity_ids").IsEmpty());
				CHECK_EQ(OfLamps(), Before);
			});
		});

		Run("purchase receipts: a hidden move is deleted by nobody and answered as none, and a hidden warehouse keeps its rules", []
		{
			const FPurchaseWorld World;
			st_id Hidden = 0;
			st_id Warehouse = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = Base::Create(Env["purchase.order"], Env.Vals({{"partner_id", FValue::Ref(World.Acme)}, {"company_id", FValue::Ref(World.South)}}));
				Base::Create(Env["purchase.order.line"], Env.Vals({{"order_id", FValue::Ref(Order.Id())}, {"product_id", FValue::Ref(World.Product)}}));
				Order.Call(Purchase::ConfirmOrder);
				Hidden = MovesOf(Order).Id();
				Warehouse = Env["stock.picking.type"].Browse({World.SouthDock}).Related("warehouse_id").Id();
				Env.Commit();
			});
			AsUser(World.Sal, [&](FEnv& Env)
			{
				const auto Refused = [&](st_id Move)
				{ return RefusalOf([&]
				  { Base::Unlink(Env["stock.move"].Browse({Move})); }); };
				CHECK(!Refused(Hidden).empty());
				CHECK_EQ(Refused(Hidden), Refused(st_id{987654321}));
				CHECK(!RefusalOf([&]
				{ Env["stock.warehouse"].Browse({Warehouse}).CallDynamic("_apply_buy_rules"); })
				           .empty());
			});
		});

		Run("purchase receipts: cancelling gives up what has not come, and confirming again asks for the rest alone", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 10}});
				Order.Call(Purchase::ConfirmOrder);
				DoSome(Env, MovesOf(Order).Id(), 4);
				Order.Call(Purchase::CancelOrder);
				CHECK_EQ(StatesOf(Env, MovesOf(Order).Ids()), "done cancel");
				CHECK_EQ(Received(LinesOf(Order)), 4.0);
				CHECK_ERROR("Goods were received", Base::Unlink(Order));
				const auto IsTold = [&](const FRecordset& Transfer)
				{
					return !Transfer.Related("message_ids").Filtered([&](const FRecordset& Note)
					{ return Has(std::string(Note.Get("body").AsStr()), std::string(Order.Get("name").AsStr()) + ", which this belongs to, was cancelled"); })
					            .IsEmpty();
				};
				CHECK(IsTold(ReceiptsOf(Order)[0]));
				CHECK(!IsTold(ReceiptsOf(Order)[1])); // cancelled itself
				Order.Call(Purchase::ReopenOrder);
				Order.Call(Purchase::ConfirmOrder);
				CHECK_EQ(StatesOf(Env, MovesOf(Order).Ids()), "done cancel assigned");
				CHECK_EQ(MovesOf(Order)[2].Get("product_uom_qty").AsFloat(), 6.0);
				const FRecordset Other = World.Request(Env, {{.Product = World.Product, .Quantity = 1}});
				Other.Call(Purchase::ConfirmOrder);
				Other.Call(Purchase::CancelOrder);
				const FRecordset Left = ReceiptsOf(Other);
				Base::Unlink(Other);
				CHECK(Left.Related("purchase_id").IsEmpty());
				CHECK_EQ(StateOf(Left), "cancel");
			});
		});

		Run("purchase receipts: who orders less waits for who receives, and is told what came", []
		{
			const FPurchaseWorld World;
			const st_id Order = Placed(World, {{.Product = World.Product, .Quantity = 10}});
			const auto Receive = [Order](FEnv& Env)
			{ Validate(ReceiptsOf(OrderIn(Env, Order))); };
			const auto OrderLess = [Order](FEnv& Env)
			{ AskFor(LinesOf(OrderIn(Env, Order)), 5); };
			CHECK_EQ(AtOnce(Receive, OrderLess, true, World.Nia), "");
			const st_id Second = Placed(World, {{.Product = World.Product, .Quantity = 10}});
			const auto SecondLess = [Second](FEnv& Env)
			{ AskFor(LinesOf(OrderIn(Env, Second)), 5); };
			const auto ReceiveSecond = [Second](FEnv& Env)
			{ Validate(ReceiptsOf(OrderIn(Env, Second))); };
			CHECK_EQ(AtOnce(SecondLess, ReceiveSecond, true, 0, World.Nia), "");
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Received(LinesOf(OrderIn(Env, Order))), 10.0);
				CHECK_EQ(Received(LinesOf(OrderIn(Env, Second))), 5.0);
				CheckStockHolds(Env);
			});
		});
	}

	void RightsTests()
	{
		Run("purchase receipts: a buyer without a role of Inventory sees the receipts of orders alone, and changes none", []
		{
			const FPurchaseWorld World;
			const st_id Order = Placed(World, {{.Product = World.Product, .Quantity = 5}});
			st_id Mine = 0;
			st_id Move = 0;
			st_id Lines = 0;
			AsSystem([&](FEnv& Env)
			{
				Lines = MovesOf(OrderIn(Env, Order)).Related("move_line_ids").Id();
				Mine = ReceiptsOf(OrderIn(Env, Order)).Id();
				Move = MovesOf(OrderIn(Env, Order)).Id();
			});
			const st_id Other = World.Done(true, 3);
			CHECK_EQ(On(World.AsBuyer, "stock.picking", "search", FJsonDoc::object()).Body.at("ids"), IdList({Mine}));
			CHECK_EQ(On(World.AsBuyer, "stock.move", "search", FJsonDoc::object()).Body.at("ids"), IdList({Move}));
			CHECK(On(World.AsBuyer, "stock.picking", "read", {{"ids", {Other}}}).Status != 200);
			CHECK(On(World.AsBuyer, "stock.picking", "read", {{"ids", {Mine}}}).Status == 200);
			for (const char* Button : {"button_validate", "action_validate", "action_cancel", "action_confirm", "action_assign", "do_unreserve", "action_put_in_batch", "action_open_packing", "action_put_in_pack", "action_number_lines", "action_ask_approval", "action_send_approval_back"})
			{
				CHECK_EQ(Button + std::string(" ") + std::to_string(On(World.AsBuyer, "stock.picking", std::string("call/") + Button, {{"ids", {Mine}}}).Status), Button + std::string(" 403"));
			}
			CHECK_EQ(On(World.AsBuyer, "stock.move", "call/action_number_lines", {{"ids", {Move}}}).Status, 403);
			for (const char* Button : {"action_put_in_pack", "action_take_out_of_pack"})
			{
				CHECK_EQ(On(World.AsBuyer, "stock.move.line", std::string("call/") + Button, {{"ids", {Lines}}}).Status, 403);
			}
			for (const char* Button : {"action_confirm", "action_assign", "action_number_lines"}) // a clerk's as before
			{
				CHECK_EQ(On(World.AsClerk, "stock.picking", std::string("call/") + Button, {{"ids", {Mine}}}).Status, 200);
			}
			CHECK(On(World.AsBuyer, "stock.picking", "write", {{"ids", {Mine}}, {"values", {{"note", "x"}}}}).Status != 200);
			CHECK(On(World.AsBuyer, "stock.move", "write", {{"ids", {Move}}, {"values", {{"product_uom_qty", 1}}}}).Status != 200);
			CHECK_EQ(On(World.AsBuyer, "stock.quant", "search", FJsonDoc::object()).Status, 404);
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(StatesOf(Env, {Move}), "assigned"); });

			// Whoever works in Inventory sees all of it as before, with a role of Purchase or without.
			CHECK_EQ(On(World.AsAdmin, "stock.picking", "search", FJsonDoc::object()).Body.at("ids").size(), size_t{2});
			CHECK_EQ(On(World.AsClerk, "stock.picking", "search", FJsonDoc::object()).Body.at("ids").size(), size_t{2});
			CHECK_EQ(On(World.AsClerk, "purchase.order", "search", FJsonDoc::object()).Status, 404);
		});

		Run("purchase receipts: a buyer is offered nothing on a transfer that they may not do, and a clerk is as before", []
		{
			const FPurchaseWorld World;
			const auto FormFor = [](const Server::FHeaders& Who)
			{ return On(Who, "stock.picking", "get_views", FJsonDoc{{"views", FJsonDoc::array({FJsonDoc::array({false, "form"})})}}).Body.at("views").at("form").at("arch").get<std::string>(); };
			const std::string Buyers = FormFor(World.AsBuyer);
			const std::string Clerks = FormFor(World.AsClerk);
			for (const char* Words : {"\"Validate\"", "\"Scrap\"", "\"Returns\"", "\"Corrections\""})
			{
				CHECK(!Has(Buyers, Words));
				CHECK(Has(Clerks, Words));
			}
			CHECK(Has(Buyers, "action_view_purchase"));
			CHECK(!Has(Clerks, "action_view_purchase"));
		});

		Run("purchase receipts: only a placed order is shown and found as received", []
		{
			const FPurchaseWorld World;
			const auto Arch = [&](const char* Kind)
			{ return On(World.AsBuyer, "purchase.order", "get_views", FJsonDoc{{"views", FJsonDoc::array({FJsonDoc::array({false, Kind})})}}).Body.at("views").at(Kind).at("arch").get<std::string>(); };
			CHECK(Has(Arch("form"), "not receipt_status or state not in ('purchase', 'locked')"));
			CHECK(Has(Arch("search"), "('receipt_status', '=', 'full'), ('state', 'in', ['purchase', 'locked'])"));
		});

		Run("purchase receipts: the order leads to its receipts and a receipt to its order", []
		{
			const FPurchaseWorld World;
			const st_id Order = Placed(World, {{.Product = World.Product, .Quantity = 5}});
			const FJsonDoc One = Press(World.AsBuyer, "action_view_picking", Order).Body.at("result");
			CHECK_EQ(One.at("view_mode"), ParseJson(R"(["form"])"));
			CHECK_EQ(One.at("res_model"), "stock.picking");
			const st_id Transfer = One.at("res_id").get<st_id>();
			const FJsonDoc Back = On(World.AsBuyer, "stock.picking", "call/action_view_purchase", {{"ids", {Transfer}}}).Body.at("result");
			CHECK_EQ(Back.at("res_model"), "purchase.order");
			CHECK_EQ(Back.at("res_id").get<st_id>(), Order);
			AsSystem([&](FEnv& Env)
			{
				DoSome(Env, MovesOf(OrderIn(Env, Order)).Id(), 2);
				Env.Commit();
			});
			const FJsonDoc Two = Press(World.AsBuyer, "action_view_picking", Order).Body.at("result");
			CHECK_EQ(Two.at("res_ids").size(), size_t{2});
			CHECK_EQ(Two.at("view_mode").size(), size_t{3});
		});

		Run("purchase receipts: nobody ties a move to an order line by hand", []
		{
			const FPurchaseWorld World;
			const st_id Order = Placed(World, {{.Product = World.Product, .Quantity = 5}});
			st_id Line = 0;
			AsSystem([&](FEnv& Env)
			{ Line = LinesOf(OrderIn(Env, Order)).Id(); });
			const FJsonDoc Values{{"product_id", World.Product}, {"uom_id", World.Units}, {"product_uom_qty", 9}, {"location_id", World.Vendors}, {"location_dest_id", World.Shelf}, {"purchase_line_id", Line}};
			CHECK(On(World.AsClerk, "stock.move", "create", {{"values", Values}}).Status != 200);
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(MovesOf(OrderIn(Env, Order)).Num(), uint32_t{1}); });
		});
	}

	void AppsPurchaseReceiptTestsEach()
	{
		ConfirmingTests();
		ReceivedTests();
		FollowingTests();
		RightsTests();
	}
} // namespace

extern const FArea AppsPurchaseReceiptTests;
constinit const FArea AppsPurchaseReceiptTests("purchase receipts", {}, AppsPurchaseReceiptTestsEach);
