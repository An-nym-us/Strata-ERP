// Orders and their deliveries (apps/sale with apps/stock): confirming asks Inventory for the goods once, by a salesperson
// who has no role there; what was delivered, in parts, in other units, returned or corrected; a changed quantity, a
// cancelled order and one set back to a draft; and who gets to see what.
#include "SaleStockWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "apps/StockChainWorld.h"
#include "apps/StockEngineWorld.h"
#include "sale/Sale.h"
#include "stock/StockCorrect.h"
#include "stock/StockMoves.h"
#include "stock/StockReturn.h"
#include "worlds/LoginWorld.h"

#include <functional>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace SaleStockWorld;

namespace
{
	// The states of an order's transfers, in the order they were made, joined by a space.
	std::string TransfersOf(const FRecordset& Order)
	{
		std::string All;
		for (const FRecordset&& Transfer : Base::Search(Order.Env().Sudo()["stock.picking"], FDomain{{.Field = "sale_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Order.Id())}}.OrderBy("id")))
		{
			All += (All.empty() ? "" : " ") + StateOf(Transfer);
		}
		return All;
	}
	double Delivered(const FRecordset& Order)
	{
		return Order.Related("line_ids").Get(Sale::QtyDelivered);
	}

	// Makes a return of so much of a done transfer, which the order follows (`bRefund`) or not, and validates it.
	FRecordset SendBack(const FRecordset& Transfer, double Quantity, bool bRefund)
	{
		const FEnv Env = Transfer.Env();
		const FRecordset Wizard = Base::Create(Env["stock.return.picking"], Env.Vals({{"picking_id", FValue::Ref(Transfer.Id())}}));
		Base::Write(Wizard.Related("line_ids"), Env.Vals({{"quantity", FValue(Quantity)}, {"to_refund", bRefund}}));
		Wizard.Call(Stock::CreateReturn);
		const FRecordset Made = Wizard.Related("new_picking_id");
		Made.Call(Stock::ValidateTransfer);
		return Made;
	}
	// Corrects what a done transfer of one product moved.
	void CorrectTo(const FRecordset& Transfer, double Quantity)
	{
		const FEnv Env = Transfer.Env();
		const FRecordset Made = Base::Create(Env["stock.correction"], Env.Vals({{"picking_id", FValue::Ref(Transfer.Id())}, {"reason", "Counted wrong"}}));
		Base::Write(Made.Related("line_ids"), Env.Vals({{"quantity", FValue(Quantity)}}));
		Made.Call(Stock::ValidateCorrection);
	}

	void ConfirmTests()
	{
		Run("sale deliveries: a salesperson with no role in Inventory confirms, and one delivery of the goods is made for the order's address", []
		{
			const FSaleWorld World;
			World.Receive(10);
			st_id Order = 0;
			st_id Dock = 0;
			AsSystem([&](FEnv& Env)
			{
				Dock = Base::Create(Env["res.partner"], Env.Vals({{"name", "Dock 4"}, {"parent_id", FValue::Ref(World.Partner)}, {"type", "delivery"}})).Id();
				Base::Create(Env["product.product"], Env.Vals({{"name", "Advice"}, {"type", "service"}}));
				Env.Commit();
			});
			FSaleWorld::Keep(World.Sam, [&](FEnv& Env)
			{
				const FRecordset Made = World.MakeOrder(Env);
				CHECK_EQ(Made.Related("partner_shipping_id").Id(), Dock);
				CHECK_EQ(Made.Related("warehouse_id").Id(), World.Warehouse);
				World.AddLine(Made, 4);
				World.AddLine(Made, 1, Base::Search(Env["product.product"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "Advice"}}).Id());
				CHECK(Made.Get("delivery_status").IsNull());
				CHECK(Made.Get("date_confirmed").IsNull());
				CHECK(Sale::Confirm(Made));
				CHECK_EQ(DeliveryStatusOf(Made), "pending");
				CHECK(!Made.Get("date_confirmed").IsNull());
				Order = Made.Id();
			});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Made = OrderOf(Env, Order);
				const FRecordset Transfer = Made.Related("picking_ids");
				CHECK_EQ(Transfer.Num(), 1U);
				CHECK_EQ(StateOf(Transfer), "assigned");
				CHECK_EQ(Transfer.Related("partner_id").Id(), Dock);
				CHECK(Transfer.Related("user_id").IsEmpty()); // whoever takes it, not who sold it
				CHECK_EQ(std::string(Transfer.Get("origin").AsStr()), std::string(Made.Get("name").AsStr()));
				CHECK_EQ(Transfer.Related("picking_type_id").Id(), World.Deliveries);
				CHECK_EQ(Transfer.Related("move_ids").Num(), 1U); // the service is not delivered
				CHECK_EQ(NumberOf(Transfer.Related("move_ids"), "product_uom_qty"), 4.0);
				CHECK(World.OnShelf(Env) == std::make_pair(10.0, 4.0));
				CHECK_ERROR("is confirmed already", Env.Atomic([&]
				{ Sale::Confirm(Made); }));
				Base::Write(Made, Env.Vals({{"state", "sale"}}));
				CHECK_EQ(TransfersOf(Made), "assigned");
				CHECK_EQ(OpenDemand(Made), 4.0);
			});
		});

		Run("sale deliveries: two who confirm an order at once make one delivery", []
		{
			const FSaleWorld World;
			st_id Order = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Made = World.MakeOrder(Env);
				World.AddLine(Made, 4);
				Base::Write(Made, Env.Vals({{"user_id", FValue()}})); // nobody's yet: both may confirm it
				Order = Made.Id();
				Env.Commit();
			});
			const auto Confirm = [Order](FEnv& Env)
			{ Sale::Confirm(OrderOf(Env, Order)); };
			CHECK(Has(AtOnce(Confirm, Confirm, true, World.Sam, World.Sal), "is confirmed already")); // whoever comes second is told
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(OpenDemand(OrderOf(Env, Order)), 4.0);
				CHECK_EQ(OrderOf(Env, Order).Related("picking_ids").Num(), 1U);
			});
		});

		Run("sale deliveries: an order made confirmed, or confirmed along with its lines, asks for each of them once", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Order = On(World.AsAdmin, "sale.order", "create", FJsonDoc{{"values", {{"partner_id", World.Partner}, {"state", "sale"}, {"line_ids", {{0, 0, {{"product_id", World.Product}, {"product_uom_qty", 3}}}}}}}}).Body.at("id").get<st_id>();
				CHECK_EQ(std::string(OrderOf(Env, Order).Get(Sale::State)), "sale");
				CHECK_EQ(OpenDemand(OrderOf(Env, Order)), 3.0);
				const st_id Draft = On(World.AsAdmin, "sale.order", "create", FJsonDoc{{"values", {{"partner_id", World.Partner}}}}).Body.at("id").get<st_id>();
				CHECK_EQ(On(World.AsAdmin, "sale.order", "write", FJsonDoc{{"ids", {Draft}}, {"values", {{"state", "sale"}, {"line_ids", {{0, 0, {{"product_id", World.Product}, {"product_uom_qty", 2}}}}}}}}).Status, 200);
				CHECK_EQ(OpenDemand(OrderOf(Env, Draft)), 2.0);
			});
		});

		Run("sale deliveries: what cannot be delivered is not confirmed, in words, while an order of services needs no warehouse", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Base::Search(Env["stock.warehouse"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.South)}}), Env.Vals({{"active", false}}));
				const auto SouthOrder = [&]
				{ return Base::Create(Env["sale.order"], Env.Vals({{"partner_id", FValue::Ref(World.Partner)}, {"company_id", FValue::Ref(World.South)}})); };
				const FRecordset Goods = SouthOrder();
				World.AddLine(Goods, 1);
				CHECK_ERROR("and South has no warehouse yet: make one in Inventory first.", Sale::Confirm(Goods));
				CHECK_EQ(std::string(Goods.Get(Sale::State)), "draft");
				const FRecordset Words = SouthOrder();
				Base::Create(Env["sale.order.line"], Env.Vals({{"name", "Advice"}, {"order_id", FValue::Ref(Words.Id())}, {"price", 5.0}}));
				CHECK(Sale::Confirm(Words));
				const st_id Theirs = Base::Create(Env["stock.warehouse"], Env.Vals({{"name", "Away"}, {"code", "AWAY"}, {"company_id", FValue::Ref(World.South)}})).Id();
				CHECK(Sale::Confirm(Goods)); // from the one that was made meanwhile
				CHECK_EQ(Goods.Related("warehouse_id").Id(), Theirs);
				CHECK_EQ(OpenDemand(Goods), 1.0);
			});
		});

		Run("sale deliveries: an order given to another company takes that one's first warehouse, unless one is named or it has one there", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				const auto Warehouse = [&](const char* Code)
				{ return Base::Create(Env["stock.warehouse"], Env.Vals({{"name", Code}, {"code", Code}, {"company_id", FValue::Ref(World.South)}})).Id(); };
				const auto Order = [&](st_id Company)
				{ return Base::Create(Env["sale.order"], Env.Vals({{"partner_id", FValue::Ref(World.Partner)}, {"company_id", FValue::Ref(Company)}})); };
				Base::Write(Base::Search(Env["stock.warehouse"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.South)}}), Env.Vals({{"active", false}}));
				const FRecordset Alone = Order(World.Company);
				const st_id Home = Alone.Related("warehouse_id").Id();
				CHECK(Home != 0);
				Base::Write(Alone, Env.Vals({{"company_id", FValue::Ref(World.South)}}));
				CHECK(Alone.Related("warehouse_id").IsEmpty()); // that company has none in use
				Base::Write(Alone, Env.Vals({{"company_id", FValue::Ref(World.Company)}, {"warehouse_id", FValue::Ref(Home)}}));
				const st_id First = Warehouse("SO1");
				const st_id Second = Warehouse("SO2");
				const FRecordset There = Order(World.South);
				Base::Write(There, Env.Vals({{"warehouse_id", FValue::Ref(Second)}}));
				CHECK(Base::Write(Alone | There, Env.Vals({{"company_id", FValue::Ref(World.South)}})));
				CHECK_EQ(Alone.Related("warehouse_id").Id(), First);
				CHECK_EQ(There.Related("warehouse_id").Id(), Second);
				CHECK_ERROR("Warehouse", Env.Atomic([&]
				{ Base::Write(Alone, Env.Vals({{"company_id", FValue::Ref(World.Company)}, {"warehouse_id", FValue::Ref(Second)}})); }));
			});
		});
	}

	void StepTests()
	{
		Run("sale deliveries: a warehouse that picks first makes the pick alone, the delivery when that is done, and only the delivery delivers", []
		{
			const FSaleWorld World("pick_ship");
			World.Receive(10);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				World.AddLine(Order, 4);
				Sale::Confirm(Order);
				CHECK_EQ(Order.Get("delivery_count").AsInt(), 1);
				CHECK_EQ(OpenDemand(Order, "internal"), 4.0);
				CHECK_EQ(OpenDemand(Order), 0.0);
				CHECK_EQ(DeliveryStatusOf(Order), "pending");
				Do(Order, 4, "internal");
				CHECK_EQ(Order.Get("delivery_count").AsInt(), 2);
				CHECK_EQ(OpenDemand(Order), 4.0);
				CHECK_EQ(Delivered(Order), 0.0);
				CHECK_EQ(DeliveryStatusOf(Order), "started");
				Do(Order, 4);
				CHECK_EQ(Delivered(Order), 4.0);
				CHECK_EQ(DeliveryStatusOf(Order), "full");
				CheckStockHolds(Env);
			});
		});
	}

	void PartPickedTests()
	{
		Run("sale deliveries: with a part picked, less is taken off what is not picked yet, and only then off what waits at the door", []
		{
			const FSaleWorld World("pick_ship");
			World.Receive(20);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				const FRecordset Line = World.AddLine(Order, 10);
				const auto Ask = [&](double Quantity)
				{ Base::Write(Line, Env.Vals({{"product_uom_qty", Quantity}})); };
				Sale::Confirm(Order);
				Do(Order, 6, "internal");
				CHECK_EQ(OpenDemand(Order), 6.0);
				CHECK_EQ(OpenDemand(Order, "internal"), 4.0);
				Ask(7);
				CHECK_EQ(OpenDemand(Order), 6.0);
				CHECK_EQ(OpenDemand(Order, "internal"), 1.0);
				Ask(6);
				CHECK_EQ(OpenDemand(Order), 6.0);
				CHECK_EQ(OpenDemand(Order, "internal"), 0.0);
				Do(Order, 6);
				CHECK_EQ(Delivered(Order), 6.0);
				CHECK_EQ(DeliveryStatusOf(Order), "full");
				CheckStockHolds(Env);
			});
		});
	}

	// What is planned to be done about a record: for whom, and about what.
	std::string TasksOf(const FRecordset& Record)
	{
		std::string Said;
		for (const FRecordset&& Task : Record.Sudo().Related("activity_ids"))
		{
			Said += (Said.empty() ? "" : " | ") + std::string(Task.Related("user_id").Get("login").AsStr()) + ": " + std::string(Task.Get("summary").AsStr()) + ": " + std::string(Task.Get("note").AsStr());
		}
		return Said;
	}

	void ToldTests()
	{
		Run("sale deliveries: a rest that is given up is told to the salesperson, one that is left for later is not", []
		{
			const FSaleWorld World;
			World.Receive(20);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				World.AddLine(Order, 10);
				Sale::Confirm(Order);
				Do(Order, 4); // the other six on a backorder
				CHECK_EQ(TasksOf(Order), "");
				const FRecordset Rest = OpenTransfers(Order).Related("move_ids");
				Base::Write(Rest, Env.Vals({{"quantity", FValue(5.0)}}));
				Rest.Call(Stock::FinishMoves, true);
				CHECK_EQ(Delivered(Order), 9.0);
				CHECK_EQ(TasksOf(Order), "sam: Less was sent than ordered: the rest is not sent any more: 1 Units of Lamp");

				const FRecordset Whole = World.MakeOrder(Env);
				World.AddLine(Whole, 2);
				Sale::Confirm(Whole);
				OpenTransfers(Whole).Related("move_ids").Call(Stock::FinishMoves, true);
				CHECK_EQ(TasksOf(Whole), "");
			});
		});

		Run("sale deliveries: whoever answers for the goods is told on the transfer that an order asks for less, or was cancelled after they were sent", []
		{
			const FSaleWorld World;
			World.Receive(20);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Lamp = Env["product.product"].Browse({World.Product});
				Base::Write(Lamp, Env.Vals({{"responsible_id", FValue::Ref(World.Admin)}}));
				const FRecordset Order = World.MakeOrder(Env);
				const FRecordset Line = World.AddLine(Order, 10);
				Sale::Confirm(Order);
				const std::string Name(Order.Get("name").AsStr());
				const FRecordset Delivery = OpenTransfers(Order);
				Base::Write(Line, Env.Vals({{"product_uom_qty", 12.0}}));
				CHECK_EQ(TasksOf(Delivery), ""); // more is asked for by the transfer itself
				Base::Write(Line, Env.Vals({{"product_uom_qty", 7.0}}));
				CHECK_EQ(TasksOf(Delivery), "admin: " + Name + " asks for less now: 5 Units of Lamp");
				Do(Order, 3);
				const FRecordset Rest = OpenTransfers(Order);
				Sale::Cancel(Order);
				CHECK_EQ(StateOf(Rest), "cancel");
				CHECK_EQ(TasksOf(Rest), "");
				CHECK(TasksOf(Delivery).ends_with("admin: " + Name + " was cancelled after this was done: 3 Units of Lamp"));

				// Nobody answers for them: it stands below the transfer.
				Base::Write(Lamp, Env.Vals({{"responsible_id", FValue()}}));
				const FRecordset Second = World.MakeOrder(Env);
				const FRecordset SecondLine = World.AddLine(Second, 4);
				Sale::Confirm(Second);
				const FRecordset Transfer = OpenTransfers(Second);
				Base::Write(SecondLine, Env.Vals({{"product_uom_qty", 3.0}}));
				CHECK_EQ(TasksOf(Transfer), "");
				CHECK_EQ(Base::SearchCount(Env["stock.picking.message"], FDomain{{.Field = "res_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Transfer.Id())}, {.Field = "body", .OperatorCode = ST_LIKE, .Value = "asks for less now"}}), 1);
			});
		});
	}

	void DeliveredTests()
	{
		Run("sale deliveries: what was delivered grows with each part, in the line's own unit, and is full with the last", []
		{
			const FSaleWorld World;
			World.Receive(30);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				World.AddLine(Order, 2, 0, World.Dozens);
				Sale::Confirm(Order);
				CHECK_EQ(OpenDemand(Order), 24.0);
				const FRecordset First = OpenTransfers(Order).Related("move_ids");
				CHECK_EQ(First.Related("uom_id").Id(), World.Units); // the product's own, whatever the line says
				Do(Order, 12.0);
				CHECK_EQ(Delivered(Order), 1.0);
				CHECK_EQ(DeliveryStatusOf(Order), "partial");
				CHECK_EQ(OpenDemand(Order), 12.0); // the backorder is the order's too
				OpenTransfers(Order).Call(Stock::ValidateTransfer);
				CHECK_EQ(Delivered(Order), 2.0);
				CHECK_EQ(DeliveryStatusOf(Order), "full");
				CHECK_EQ(TransfersOf(Order), "done done");
			});
		});

		Run("sale deliveries: of orders whose deliveries change together, each is told how far its own are", []
		{
			const FSaleWorld World;
			World.Receive(30);
			AsSystem([&](FEnv& Env)
			{
				std::vector<st_id> Ids;
				for (int Number = 0; Number < 4; ++Number)
				{
					const FRecordset Order = World.MakeOrder(Env);
					World.AddLine(Order, 2);
					World.AddLine(Order, 3);
					Ids.push_back(Order.Id());
				}
				const FRecordset Orders = Env["sale.order"].Browse(Ids);
				const auto Told = [&]
				{ return FStrings{DeliveryStatusOf(Orders[0]), DeliveryStatusOf(Orders[1]), DeliveryStatusOf(Orders[2]), DeliveryStatusOf(Orders[3])}; };
				Sale::Confirm(Orders);
				CHECK_EQ(Told(), (FStrings{"pending", "pending", "pending", "pending"}));
				CHECK_EQ(Orders.Mapped("picking_ids").Num(), 4U);
				Base::Write(OpenTransfers(Orders[1]).Related("move_ids")[0], Env.Vals({{"quantity", 1.0}})); // the rest of it waits
				(OpenTransfers(Orders[0]) | OpenTransfers(Orders[1])).Call(Stock::ValidateTransfer);
				OpenTransfers(Orders[2]).Related("move_ids").Call(Stock::CancelMoves);
				CHECK_EQ(Told(), (FStrings{"full", "partial", "cancelled", "pending"}));
			});
		});

		Run("sale deliveries: a rest that is given up is waited for no longer, and asking for more brings it again", []
		{
			const FSaleWorld World;
			World.Receive(3);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				const FRecordset Line = World.AddLine(Order, 5);
				Sale::Confirm(Order);
				{
					const auto GivenUp = Env.WithContext({{"cancel_backorder", true}});
					OpenTransfers(Order).Call(Stock::ValidateTransfer);
				}
				CHECK_EQ(Delivered(Order), 3.0);
				CHECK_EQ(DeliveryStatusOf(Order), "full");
				CHECK_EQ(OpenDemand(Order), 0.0);
				Base::Write(Line, Env.Vals({{"product_uom_qty", 6.0}}));
				CHECK_EQ(OpenDemand(Order), 3.0);
				CHECK_EQ(DeliveryStatusOf(Order), "partial");
			});
		});

		Run("sale deliveries: a return is taken off once it is back, unless its maker says otherwise, and an exchange leaves it as it was", []
		{
			const FSaleWorld World;
			World.Receive(20);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				World.AddLine(Order, 10);
				Sale::Confirm(Order);
				const FRecordset Delivery = OpenTransfers(Order);
				Delivery.Call(Stock::ValidateTransfer);
				const auto Return = [&](double Quantity, bool bRefund, const TMethod<bool()>& Make)
				{
					const FRecordset Wizard = Base::Create(Env["stock.return.picking"], Env.Vals({{"picking_id", FValue::Ref(Delivery.Id())}}));
					Base::Write(Wizard.Related("line_ids"), Env.Vals({{"quantity", FValue(Quantity)}, {"to_refund", bRefund}}));
					Wizard.Call(Make);
					return Wizard;
				};
				const FRecordset Back = Return(2, true, Stock::CreateReturn).Related("new_picking_id");
				CHECK_EQ(Back.Related("sale_id").Id(), Order.Id());
				CHECK_EQ(Delivered(Order), 10.0); // under way
				CHECK_EQ(DeliveryStatusOf(Order), "partial");
				Back.Call(Stock::ValidateTransfer);
				CHECK_EQ(Delivered(Order), 8.0);
				CHECK_EQ(DeliveryStatusOf(Order), "full"); // nothing is left to do
				Return(1, false, Stock::CreateReturn).Related("new_picking_id").Call(Stock::ValidateTransfer);
				CHECK_EQ(Delivered(Order), 8.0);
				const FRecordset Exchange = Return(3, true, Stock::CreateExchange);
				Exchange.Related("new_picking_id").Call(Stock::ValidateTransfer);
				CHECK_EQ(Delivered(Order), 5.0);
				Exchange.Related("exchange_picking_id").Call(Stock::ValidateTransfer);
				CHECK_EQ(Delivered(Order), 8.0);
				// What came back is not sent again by itself: only when the order asks for more.
				Base::Write(Order.Related("line_ids"), Env.Vals({{"product_uom_qty", 11.0}}));
				CHECK_EQ(OpenDemand(Order), 3.0);
				OpenTransfers(Order).Related("move_ids").Call(Stock::CancelMoves);
				CHECK_EQ(DeliveryStatusOf(Order), "full");
			});
		});

		Run("sale deliveries: a delivery that was counted wrong and corrected counts as corrected", []
		{
			const FSaleWorld World;
			World.Receive(20);
			const st_id Order = World.Sold(10);
			FSaleWorld::Keep(World.Admin, [&](FEnv& Env)
			{
				const FRecordset Delivery = OrderOf(Env, Order).Related("picking_ids");
				Delivery.Call(Stock::ValidateTransfer);
				const auto Correct = [&](double Quantity)
				{
					const FRecordset Made = Base::Create(Env["stock.correction"], Env.Vals({{"picking_id", FValue::Ref(Delivery.Id())}, {"reason", "Counted wrong"}}));
					Base::Write(Made.Related("line_ids"), Env.Vals({{"quantity", FValue(Quantity)}}));
					Made.Call(Stock::ValidateCorrection);
				};
				Correct(7);
				CHECK_EQ(Delivered(OrderOf(Env, Order)), 7.0);
				Correct(12);
				CHECK_EQ(Delivered(OrderOf(Env, Order)), 12.0);
				CHECK_EQ(DeliveryStatusOf(OrderOf(Env, Order)), "full");
			});
		});
	}

	void ReturnTests()
	{
		Run("sale deliveries: an order whose goods all came back has nothing left to deliver, until it asks for them again", []
		{
			const FSaleWorld World;
			World.Receive(10);
			const st_id Sold = World.Sold(4);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = OrderOf(Env, Sold);
				const FRecordset Delivery = Order.Related("picking_ids");
				Delivery.Call(Stock::ValidateTransfer);
				CHECK_EQ(DeliveryStatusOf(Order), "full");
				SendBack(Delivery, 4, true);
				CHECK_EQ(Delivered(Order), 0.0);
				CHECK(Order.Get("delivery_status").IsNull());
				Base::Write(Order.Related("line_ids"), Env.Vals({{"product_uom_qty", 5.0}}));
				CHECK_EQ(OpenDemand(Order), 5.0);
				CHECK_EQ(DeliveryStatusOf(Order), "started"); // as Odoo: a transfer was done, and nothing is with the customer
			});
		});

		Run("sale deliveries: a return that is corrected, or sent out again, counts as its maker said of it", []
		{
			const FSaleWorld World;
			World.Receive(40);
			const st_id Order = World.Sold(10);
			const st_id Quiet = World.Sold(10);
			FSaleWorld::Keep(World.Admin, [&](FEnv& Env)
			{
				const FRecordset Followed = OrderOf(Env, Order);
				const FRecordset Delivery = Followed.Related("picking_ids");
				Delivery.Call(Stock::ValidateTransfer);
				const FRecordset Back = SendBack(Delivery, 2, true);
				CHECK_EQ(Delivered(Followed), 8.0);
				CorrectTo(Back, 3);
				CHECK_EQ(Delivered(Followed), 7.0);
				CorrectTo(Back, 1);
				CHECK_EQ(Delivered(Followed), 9.0);
				SendBack(Back, 1, true); // to the customer again
				CHECK_EQ(Delivered(Followed), 10.0);
				CHECK_EQ(OpenDemand(Followed), 0.0);

				const FRecordset Unmoved = OrderOf(Env, Quiet);
				const FRecordset Other = Unmoved.Related("picking_ids");
				Other.Call(Stock::ValidateTransfer);
				const FRecordset Kept = SendBack(Other, 2, false);
				CHECK_EQ(Delivered(Unmoved), 10.0);
				CorrectTo(Kept, 1);
				CHECK_EQ(Delivered(Unmoved), 10.0);
				CorrectTo(Kept, 3);
				CHECK_EQ(Delivered(Unmoved), 10.0);
				SendBack(Kept, 1, false);
				CHECK_EQ(Delivered(Unmoved), 10.0);
				Base::Write(Unmoved.Related("line_ids"), Env.Vals({{"product_uom_qty", 11.0}}));
				CHECK_EQ(OpenDemand(Unmoved), 1.0);
			});
		});
	}

	// Makes an exchange of a done transfer of one product: of `Told` the order follows the return, of `Untold` not. Gives the
	// transfer that sends as much again; the one that takes back is done.
	FRecordset SendInExchange(const FRecordset& Transfer, double Told, double Untold)
	{
		const FEnv Env = Transfer.Env();
		const FRecordset Wizard = Base::Create(Env["stock.return.picking"], Env.Vals({{"picking_id", FValue::Ref(Transfer.Id())}}));
		const FRecordset Line = Wizard.Related("line_ids");
		Base::Copy(Line, Env.Vals({{"quantity", FValue(Untold)}, {"to_refund", false}}));
		Base::Write(Line, Env.Vals({{"quantity", FValue(Told)}, {"to_refund", true}}));
		Wizard.Call(Stock::CreateExchange);
		const FRecordset Sent = Wizard.Related("exchange_picking_id");
		const FRecordset First = Sent.Related("move_ids")[0];
		CHECK(Sent.Related("move_ids").Filtered([&](const FRecordset& Move) // all hold their goods, or all wait for a step before
		{ return StateOf(Move) != StateOf(First); })
		          .IsEmpty());
		Wizard.Related("new_picking_id").Call(Stock::ValidateTransfer);
		return Sent;
	}

	void ExchangeTests()
	{
		for (const bool bPicked : {false, true})
		{
			Run(bPicked ? "sale deliveries: goods picked and sent in exchange count as those they replace do" : "sale deliveries: goods sent in exchange count as those they replace do", [bPicked]
			{
				const FSaleWorld World(bPicked ? "pick_ship" : "ship_only");
				World.Receive(40);
				const st_id Sold = World.Sold(10);
				FSaleWorld::Keep(World.Admin, [&](FEnv& Env)
				{
					const FRecordset Order = OrderOf(Env, Sold);
					const auto DoAll = [&]
					{
						const auto Ready = [&]
						{ return OpenTransfers(Order).Filtered([](const FRecordset& One)
						  { return StateOf(One) == "assigned"; }); };
						for (FRecordset Next = Ready(); !Next.IsEmpty(); Next = Ready())
						{
							Next[0].Call(Stock::ValidateTransfer);
						}
						CHECK(OpenTransfers(Order).IsEmpty());
					};
					DoAll();
					const FRecordset Delivery = Order.Sudo(false).Related("picking_ids").Filtered([](const FRecordset& One)
					{ return One.Related("picking_type_id").Get("code").AsStr() == "outgoing"; });
					CHECK_EQ(Delivered(Order), 10.0);
					const FRecordset Untold = SendInExchange(Delivery, 0, 2);
					CHECK_EQ(Delivered(Order), 10.0);
					DoAll();
					CHECK_EQ(StateOf(Untold), "done");
					CHECK_EQ(Delivered(Order), 10.0); // not 12
					CHECK_EQ(DeliveryStatusOf(Order), "full");
					const FRecordset Both = SendInExchange(Delivery, 3, 4);
					CHECK_EQ(Delivered(Order), 7.0);
					CHECK_EQ(Both.Related("move_ids").Num(), 2U);
					CHECK_EQ(OpenDemand(Order, bPicked ? "internal" : "outgoing"), 7.0); // picked first, then delivered
					Base::Write(Order.Related("line_ids"), Env.Vals({{"product_uom_qty", 11.0}}));
					CHECK_EQ(OpenDemand(Order, bPicked ? "internal" : "outgoing"), 8.0); // one more than what is on its way already
					DoAll();
					CHECK_EQ(Delivered(Order), 11.0);
					// Of what replaced one goes back itself: it is taken off, and the next one counts.
					const FRecordset After = Untold.Related("move_ids").Mapped("move_dest_ids").Mapped("picking_id");
					SendInExchange(After.IsEmpty() ? Untold : After, 1, 0);
					CHECK_EQ(Delivered(Order), 10.0);
					DoAll();
					CHECK_EQ(Delivered(Order), 11.0);
					CheckStockHolds(Env);
				});
			});
		}
	}

	void LeadTimeTests()
	{
		Run("sale deliveries: a delivery is planned as many days after the confirmation as its line says", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Lamp = Env["product.product"].Browse({World.Product});
				Base::Write(Lamp, Env.Vals({{"sale_delay", 6}}));
				const FRecordset Order = World.MakeOrder(Env);
				const FRecordset Late = World.AddLine(Order, 5);
				CHECK_EQ(Late.Get(Sale::CustomerLead), 6);
				const FRecordset Early = World.AddLine(Order, 2, World.Desk);
				CHECK_EQ(Early.Get(Sale::CustomerLead), 0);
				Base::Write(Early, Env.Vals({{"customer_lead", 2}}));
				CHECK_ERROR("cannot get the goods before the order", Env.Atomic([&]
				{ Base::Write(Early, Env.Vals({{"customer_lead", -1}})); }));
				Sale::Confirm(Order);
				const FDatetimeValue Confirmed = Order.Get("date_confirmed").AsDatetime();
				const auto DayOf = [](const FRecordset& Line)
				{
					CHECK(Line.Related("move_ids").Get("date_deadline").AsDatetime() == Line.Related("move_ids").Get("date").AsDatetime());
					return Line.Related("move_ids").Get("date").AsDatetime();
				};
				CHECK(DayOf(Late) == Confirmed.AddDays(6));
				CHECK(DayOf(Early) == Confirmed.AddDays(2));
				CHECK_EQ(OpenTransfers(Order).Num(), 1U);
				CHECK(OpenTransfers(Order).Get("scheduled_date").AsDatetime() == Confirmed.AddDays(2)); // the first of them
				Base::Write(Late, Env.Vals({{"customer_lead", 9}}));
				CHECK(Late.Related("move_ids").Get("date_deadline").AsDatetime() == Confirmed.AddDays(9));
				CHECK(DayOf(Early) == Confirmed.AddDays(2));
			});
		});
	}

	void AtOnceTests()
	{
		Run("sale deliveries: two who validate the parts of one order at once are both counted", []
		{
			const FSaleWorld World;
			World.Receive(20);
			const st_id Order = World.Sold(5);
			std::vector<st_id> Parts;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Made = OrderOf(Env, Order);
				Do(Made, 1);
				const FRecordset Rest = OpenTransfers(Made);
				const st_id Other = Base::Copy(Rest.Related("move_ids"), Env.Vals({{"picking_id", FValue()}, {"product_uom_qty", 3.0}})).Id(); // three more, sent apart
				MoveOf(Env, Other).Call(Stock::ConfirmMoves);
				MoveOf(Env, Other).Call(Stock::ReserveMoves);
				Rest.Call(Stock::ReserveTransfer);
				Parts = {Rest.Related("move_ids").Id(), Other};
				Env.Commit();
			});
			CHECK_EQ(AtOnce(FinishOne(Parts.front()), FinishOne(Parts.back())), "");
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Delivered(OrderOf(Env, Order)), 8.0); });
		});
	}

	void AddedTests()
	{
		Run("sale deliveries: goods added by hand to a delivery count on the line of the same product, and others come onto the order as a line that asks for none and costs nothing", []
		{
			const FSaleWorld World;
			World.Receive(20);
			World.Receive(5, World.Desk);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				World.AddLine(Order, 5);
				Sale::Confirm(Order);
				const double Before = Order.Get(Sale::TotalAmount);
				const FRecordset Delivery = OpenTransfers(Order);
				const st_id Added = World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1, World.Dozens);
				Base::Write(MoveOf(Env, Added), Env.Vals({{"picking_id", FValue::Ref(Delivery.Id())}}));
				Delivery.Call(Stock::ValidateTransfer);
				CHECK_EQ(Order.Related("line_ids").Num(), 1U);
				CHECK_EQ(MoveOf(Env, Added).Related("sale_line_id").Id(), Order.Related("line_ids").Id());
				CHECK_EQ(Delivered(Order), 17.0); // five and a dozen
				CHECK_EQ(Order.Get(Sale::TotalAmount), Before);
				CHECK_EQ(DeliveryStatusOf(Order), "full");
				CHECK_EQ(OpenDemand(Order), 0.0);
				// A desk that went along is found out after: a correction names it, and another takes one of two back.
				const FRecordset Found = Base::Create(Env["stock.correction"], Env.Vals({{"picking_id", FValue::Ref(Delivery.Id())}, {"reason", "A desk went along"}}));
				Base::Create(Env["stock.correction.line"], Env.Vals({{"correction_id", FValue::Ref(Found.Id())}, {"product_id", FValue::Ref(World.Desk)}, {"location_id", FValue::Ref(World.Shelf)}, {"location_dest_id", FValue::Ref(World.Customers)}, {"quantity", 2.0}}));
				Found.Call(Stock::ValidateCorrection);
				CHECK_EQ(Order.Related("line_ids").Num(), 2U);
				const auto DeskLine = [&]
				{ return Order.Related("line_ids").Filtered([&](const FRecordset& One)
				  { return One.Related("product_id").Id() == World.Desk; }); };
				CHECK_EQ(DeskLine().Get(Sale::QtyDelivered), 2.0);
				CHECK_EQ(DeskLine().Get(Sale::QtyOrdered), 0.0);
				for (const double Right : {1.0, 3.0})
				{
					const FRecordset Again = Base::Create(Env["stock.correction"], Env.Vals({{"picking_id", FValue::Ref(Delivery.Id())}, {"reason", "Counted anew"}}));
					Base::Write(Again.Related("line_ids").Filtered([&](const FRecordset& One)
					{ return One.Related("product_id").Id() == World.Desk; }),
					            Env.Vals({{"quantity", FValue(Right)}}));
					Again.Call(Stock::ValidateCorrection);
					CHECK_EQ(DeskLine().Get(Sale::QtyDelivered), Right);
					CHECK_EQ(Order.Related("line_ids").Num(), 2U);
				}
			});
		});
	}

	void QuantityTests()
	{
		Run("sale deliveries: a confirmed line's new quantity moves its open delivery along, and never asks for less than went out", []
		{
			const FSaleWorld World;
			World.Receive(20);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				const FRecordset Line = World.AddLine(Order, 5);
				Sale::Confirm(Order);
				const auto Ask = [&](double Quantity)
				{ Base::Write(Line, Env.Vals({{"product_uom_qty", FValue(Quantity)}})); };
				Ask(8);
				CHECK_EQ(OpenDemand(Order), 8.0);
				CHECK_EQ(OpenTransfers(Order).Related("move_ids").Num(), 1U);
				CHECK(World.OnShelf(Env) == std::make_pair(20.0, 8.0));
				Ask(6);
				CHECK_EQ(OpenDemand(Order), 6.0);
				CHECK(World.OnShelf(Env) == std::make_pair(20.0, 6.0));
				Do(Order, 4);
				CHECK_EQ(OpenDemand(Order), 2.0);
				CHECK_ERROR("4 Units of Lamp were delivered already, so the order cannot ask for 3.", Ask(3));
				CHECK_EQ(Line.Get(Sale::QtyOrdered), 6.0);
				Ask(5);
				CHECK_EQ(OpenDemand(Order), 1.0);
				Ask(4);
				CHECK_EQ(OpenDemand(Order), 0.0);
				CHECK_EQ(DeliveryStatusOf(Order), "full");
				CHECK_EQ(TransfersOf(Order), "done cancel");
				Ask(7);
				CHECK_EQ(OpenDemand(Order), 3.0);
				CHECK_EQ(DeliveryStatusOf(Order), "partial");
				CheckStockHolds(Env);
			});
		});

		// Odoo's test_return_multisteps_receipt
		Run("sale deliveries: goods the customer adds to a return come off the order, on a line of their own when it sold none", []
		{
			const FSaleWorld World;
			World.Receive(20);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				const FRecordset Line = World.AddLine(Order, 5);
				Sale::Confirm(Order);
				const FRecordset Delivery = OpenTransfers(Order);
				Delivery.Call(Stock::ValidateTransfer);
				const FRecordset Wizard = Base::Create(Env["stock.return.picking"], Env.Vals({{"picking_id", FValue::Ref(Delivery.Id())}}));
				Base::Write(Wizard.Related("line_ids"), Env.Vals({{"quantity", 1.0}}));
				Wizard.Call(Stock::CreateReturn);
				const FRecordset Back = Wizard.Related("new_picking_id");
				for (const st_id Item : {World.Product, World.Desk})
				{
					const FRecordset Added = MoveOf(Env, World.MakeMove(Env, World.Customers, World.Shelf, Back.Related("picking_type_id").Id(), 2, 0, Item));
					Base::Write(Added, Env.Vals({{"picking_id", FValue::Ref(Back.Id())}}));
				}
				Back.Call(Stock::ValidateTransfer);
				CHECK_EQ(Line.Get("qty_delivered").AsFloat(), 2.0); // five, less the one returned and the two that came along
				const FRecordset Lines = Order.Related("line_ids");
				CHECK_EQ(Lines.Num(), 2U);
				const FRecordset Desk = Lines - Line;
				CHECK_EQ(Desk.Related("product_id").Id(), World.Desk);
				CHECK_EQ(Desk.Get(Sale::QtyOrdered), 0.0);
				CHECK_EQ(Desk.Get("qty_delivered").AsFloat(), -2.0);
				CheckStockHolds(Env);
			});
		});

		// Odoo's test_return_from_reduced_order_qty_decrements_delivered
		Run("sale deliveries: an order cancelled, set back for less than was delivered and confirmed again takes the rest back", []
		{
			const FSaleWorld World;
			World.Receive(20);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				const FRecordset Line = World.AddLine(Order, 10);
				Sale::Confirm(Order);
				Do(Order, 10);
				Sale::Cancel(Order);
				Sale::SetToDraft(Order);
				Base::Write(Line, Env.Vals({{"product_uom_qty", 4.0}}));
				CHECK(OpenTransfers(Order).IsEmpty()); // nothing yet
				Sale::Confirm(Order);
				CHECK_EQ(OpenDemand(Order, "incoming"), 6.0);
				CHECK_EQ(OpenTransfers(Order).Num(), 1U);
				Do(Order, 6, "incoming");
				CHECK_EQ(Line.Get("qty_delivered").AsFloat(), 4.0);
				CHECK(World.OnShelf(Env) == std::make_pair(16.0, 0.0));
				CheckStockHolds(Env);
			});
		});

		Run("sale deliveries: with a step before the delivery, the one that is open asks for more and for less, and what is picked too much goes back", []
		{
			const FSaleWorld World("pick_ship");
			World.Receive(20);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				const FRecordset Line = World.AddLine(Order, 5);
				Sale::Confirm(Order);
				const auto Ask = [&](double Quantity)
				{ Base::Write(Line, Env.Vals({{"product_uom_qty", FValue(Quantity)}})); };
				Ask(8);
				CHECK_EQ(OpenDemand(Order, "internal"), 8.0);
				CHECK_EQ(OpenTransfers(Order).Num(), 1U); // the pick that is open takes the three on
				Ask(6);
				CHECK_EQ(OpenDemand(Order, "internal"), 6.0);
				Ask(4);
				CHECK_EQ(OpenDemand(Order, "internal"), 4.0);
				CHECK_EQ(OpenDemand(Order), 0.0);
				OpenTransfers(Order).Filtered([](const FRecordset& One)
				{ return One.Related("picking_type_id").Get("code").AsStr() == "internal"; })
					.Call(Stock::ValidateTransfer);
				CHECK_EQ(OpenDemand(Order, "internal"), 0.0);
				CHECK_EQ(OpenDemand(Order), 4.0);
				Ask(6); // two more, which nobody picked yet
				CHECK_EQ(OpenDemand(Order, "internal"), 2.0);
				CHECK_EQ(OpenDemand(Order), 4.0);
				Ask(4);
				CHECK_EQ(OpenDemand(Order, "internal"), 0.0);
				CHECK_EQ(OpenDemand(Order), 4.0);
				Ask(3); // one more is picked than goes out: it is proposed back to stock at once, as in Odoo
				CHECK_EQ(OpenDemand(Order), 3.0);
				CHECK_EQ(OpenDemand(Order, "internal"), 1.0);
				CHECK(OpenTransfers(Order).Filtered([](const FRecordset& One)
				{ return StateOf(One) != "assigned"; })
				          .IsEmpty()); // the way back holds its goods, ready to be carried
				CheckStockHolds(Env);
				for (const FRecordset&& Transfer : OpenTransfers(Order).Filtered([](const FRecordset& One)
				{ return One.Related("picking_type_id").Get("code").AsStr() == "outgoing"; }))
				{
					Transfer.Call(Stock::ValidateTransfer);
				}
				CHECK_EQ(Delivered(Order), 3.0);
				CHECK_EQ(DeliveryStatusOf(Order), "full");
				CHECK_EQ(OpenDemand(Order, "internal"), 1.0); // and not once more now that the rest went out
				CheckStockHolds(Env);
			});
		});

		Run("sale deliveries: goods picked too many go back once, however often the order asks for less, and when it is cancelled the rest", []
		{
			const FSaleWorld World("pick_pack_ship");
			World.Receive(20);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				const FRecordset Line = World.AddLine(Order, 9);
				Sale::Confirm(Order);
				OpenTransfers(Order).Call(Stock::ValidateTransfer); // the pick
				const auto GoingBack = [&]
				{
					double Sum = 0;
					for (const FRecordset&& Move : Base::Search(Env["stock.move"], FDomain{{.Field = "origin_returned_move_id", .OperatorCode = ST_NE, .Value = FValue()}} && FDomain::In("state", {"draft", "assigned"})))
					{
						Sum += Move.Get("product_qty").AsFloat();
					}
					return Sum;
				};
				CHECK_EQ(GoingBack(), 0.0);
				Base::Write(Line, Env.Vals({{"product_uom_qty", 7.0}}));
				CHECK_EQ(GoingBack(), 2.0);
				Base::Write(Line, Env.Vals({{"product_uom_qty", 4.0}}));
				CHECK_EQ(GoingBack(), 5.0);
				CheckStockHolds(Env);
				Sale::Cancel(Order);
				CHECK_EQ(GoingBack(), 9.0);
				CheckStockHolds(Env);
			});
		});

		Run("sale deliveries: a line added to a confirmed order is delivered; goods under way are not swapped, moved or deleted", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				const FRecordset Line = World.AddLine(Order, 5);
				Sale::Confirm(Order);
				const FRecordset Added = World.AddLine(Order, 2, World.Desk);
				CHECK_EQ(OpenDemand(Order), 7.0);
				CHECK_EQ(TransfersOf(Order).find(' '), std::string::npos); // in the same delivery
				const auto Give = [&](const char* Field, st_id Id)
				{ Env.Atomic([&]
				  { Base::Write(Line, Env.Vals({{Field, FValue::Ref(Id)}})); }); };
				CHECK_ERROR("its product and unit stay", Give("product_id", World.Desk));
				CHECK_ERROR("its product and unit stay", Give("product_uom_id", World.Dozens));
				CHECK_ERROR("it stays in its order", Give("order_id", World.Own));
				CHECK(!Line.Get("product_updatable").AsBool());
				Give("product_id", World.Product); // as it is
				CHECK_ERROR("set the quantity of the line to 0 instead of deleting it", Base::Unlink(Added));
				CHECK_ERROR("it can be cancelled, not deleted", Base::Unlink(Order));
				Base::Write(Added, Env.Vals({{"product_uom_qty", 0.0}}));
				CHECK_EQ(OpenDemand(Order), 5.0);
				CHECK_ERROR("set the quantity of the line to 0 instead of deleting it", Base::Unlink(Added)); // as in Odoo, though nothing moves for it
				const st_id Far = Env["stock.location"].Browse({Base::Create(Env["stock.warehouse"], Env.Vals({{"name", "Far"}, {"code", "FAR"}})).Related("lot_stock_id").Id()}).Related("warehouse_id").Id();
				CHECK_ERROR("its warehouse and company stay", Env.Atomic([&]
				{ Base::Write(Order, Env.Vals({{"warehouse_id", FValue::Ref(Far)}})); }));
				const st_id Other = Base::Create(Env["res.partner"], Env.Vals({{"name", "Neighbour"}})).Id();
				CHECK_ERROR("its customer stays", Env.Atomic([&]
				{ Base::Write(Order, Env.Vals({{"partner_id", FValue::Ref(Other)}})); }));
				Base::Write(Order, Env.Vals({{"partner_id", FValue::Ref(World.Partner)}})); // as it is
				Base::Write(Order, Env.Vals({{"partner_shipping_id", FValue::Ref(Other)}}));
				CHECK_EQ(OpenTransfers(Order).Related("partner_id").Id(), Other);
				CHECK_EQ(OpenTransfers(Order).Related("move_ids").Related("partner_id").Id(), Other);
				Sale::Cancel(Order);
				CHECK_ERROR("its customer stays", Env.Atomic([&]
				{ Base::Write(Order, Env.Vals({{"partner_id", FValue::Ref(Other)}})); }));
				Sale::SetToDraft(Order);
				Base::Write(Order, Env.Vals({{"partner_id", FValue::Ref(Other)}}));
				CHECK_EQ(Order.Related("partner_id").Id(), Other);
			});
		});

		// Odoo lets a confirmed line sell something else while nothing of it is under way.
		Run("sale deliveries: a confirmed line whose delivery was cancelled may sell another product, which is delivered", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				const FRecordset Line = World.AddLine(Order, 5);
				const FRecordset Kept = World.AddLine(Order, 3);
				CHECK(Line.Get("product_updatable").AsBool());
				Sale::Confirm(Order);
				CHECK(!Line.Get("product_updatable").AsBool());
				Line.Related("move_ids").Call(Stock::CancelMoves);
				CHECK_EQ(OpenDemand(Order), 3.0);
				CHECK(Line.Get("product_updatable").AsBool() && !Kept.Get("product_updatable").AsBool());
				Base::Write(Line, Env.Vals({{"product_id", FValue::Ref(World.Desk)}}));
				CHECK_EQ(OpenDemand(Order), 8.0);
				CHECK_EQ(OpenDemand(Order, "outgoing"), 8.0);
				CHECK_EQ(Line.Related("move_ids").Filtered([](const FRecordset& Move)
				{ return Move.Get("state").AsStr() != "cancel"; })
				             .Related("product_id")
				             .Id(),
				         World.Desk);
				CHECK(!Line.Get("product_updatable").AsBool());
				CHECK_ERROR("its product and unit stay", Env.Atomic([&]
				{ Base::Write(Line, Env.Vals({{"product_id", FValue::Ref(World.Product)}})); }));
			});
		});

		Run("sale deliveries: a service is another one until some of it was delivered", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Fitting = Base::Create(Env["product.product"], Env.Vals({{"name", "Fitting"}, {"type", "service"}})).Id();
				const FRecordset Order = World.MakeOrder(Env);
				const FRecordset Line = World.AddLine(Order, 2, Fitting);
				Sale::Confirm(Order);
				Base::Write(Line, Env.Vals({{"product_id", FValue::Ref(World.Product)}}));
				CHECK_EQ(OpenDemand(Order), 2.0);
				const FRecordset Second = World.AddLine(Order, 2, Fitting);
				Base::Write(Second, Env.Vals({{"qty_delivered", 1.0}}));
				CHECK(!Second.Get("product_updatable").AsBool());
				CHECK_ERROR("its product and unit stay", Env.Atomic([&]
				{ Base::Write(Second, Env.Vals({{"product_id", FValue::Ref(World.Desk)}})); }));
			});
		});

		Run("sale deliveries: a quantity changed while the delivery is validated waits for it, and counts what it delivered", []
		{
			const FSaleWorld World;
			World.Receive(10);
			const st_id Order = World.Sold(5);
			const auto Validate = [Order](FEnv& Env)
			{ OrderOf(Env, Order).Related("picking_ids").Call(Stock::ValidateTransfer); };
			const auto AskForLess = [Order](FEnv& Env)
			{ Base::Write(OrderOf(Env, Order).Related("line_ids"), Env.Vals({{"product_uom_qty", 4.0}})); };
			CHECK(Has(AtOnce(Validate, AskForLess), "5 Units of Lamp were delivered already"));
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(DeliveryStatusOf(OrderOf(Env, Order)), "full"); });
		});
	}

	void CancelTests()
	{
		Run("sale deliveries: a cancelled order cancels what did not go out and says what did, and confirmed anew it asks for the rest", []
		{
			const FSaleWorld World;
			World.Receive(20);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				World.AddLine(Order, 5);
				CHECK_ERROR("Only a cancelled order, or a quotation that was sent, is set back to a draft", Sale::SetToDraft(Order));
				Sale::Confirm(Order);
				CHECK_ERROR("Only a cancelled order, or a quotation that was sent, is set back to a draft", Sale::SetToDraft(Order));
				CHECK_ERROR("Only a cancelled order, or a quotation that was sent, is set back to a draft", Base::Write(Order, Env.Vals({{"state", "draft"}}))); // nor past the button (501)
				CHECK_EQ(std::string(Order.Get(Sale::State)), "sale");
				CHECK_EQ(OpenDemand(Order), 5.0);
				Do(Order, 2);
				CHECK(Sale::Cancel(Order));
				CHECK_EQ(std::string(Order.Get(Sale::State)), "cancel");
				CHECK_EQ(TransfersOf(Order), "done cancel");
				CHECK_EQ(Delivered(Order), 2.0);
				CHECK_EQ(DeliveryStatusOf(Order), "full");
				CHECK(World.OnShelf(Env) == std::make_pair(18.0, 0.0));
				const FRecordset Said = Base::Search(Env["sale.order.message"], FDomain{{.Field = "body", .OperatorCode = ST_ILIKE, .Value = "Delivered before the order was cancelled: 2 Units of Lamp."}});
				CHECK_EQ(Said.Num(), 1U);
				CHECK_ERROR("is cancelled: set it back to a draft before it is confirmed", Sale::Confirm(Order));
				CHECK(Sale::SetToDraft(Order));
				CHECK(Order.Get("date_confirmed").IsNull());
				CHECK(Sale::Confirm(Order));
				CHECK_EQ(OpenDemand(Order), 3.0);
				CHECK_EQ(DeliveryStatusOf(Order), "partial");
				CHECK_ERROR("it can be cancelled, not deleted", Base::Unlink(Order));
			});
		});

		Run("sale deliveries: goods added by hand to a delivery are cancelled with their order, and it is not deleted from under them", []
		{
			const FSaleWorld World;
			World.Receive(20);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				const FRecordset Line = World.AddLine(Order, 5);
				Sale::Confirm(Order);
				const FRecordset Delivery = OpenTransfers(Order);
				const st_id Added = World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1);
				Base::Write(MoveOf(Env, Added), Env.Vals({{"picking_id", FValue::Ref(Delivery.Id())}}));
				Delivery.Call(Stock::ReserveTransfer);
				Base::Write(Line, Env.Vals({{"product_uom_qty", 0.0}}));
				CHECK_EQ(OpenDemand(Order), 1.0);
				CHECK_ERROR("it can be cancelled, not deleted", Env.Atomic([&]
				{ Base::Unlink(Order); }));
				Base::Write(Line, Env.Vals({{"product_uom_qty", 5.0}}));
				Sale::Cancel(Order);
				CHECK_EQ(StateOf(Delivery), "cancel");
				CHECK_EQ(StateOf(MoveOf(Env, Added)), "cancel");
				CHECK(World.OnShelf(Env) == std::make_pair(20.0, 0.0));
				CHECK(Base::Unlink(Order));
			});
		});

		Run("sale deliveries: an order cancelled after its goods were picked leaves no step open that would deliver them", []
		{
			const FSaleWorld World("pick_ship");
			World.Receive(20);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				World.AddLine(Order, 5);
				Sale::Confirm(Order);
				Do(Order, 2, "internal");
				Sale::Cancel(Order);
				CHECK_EQ(OpenDemand(Order), 0.0);
				CHECK(Order.Get("delivery_status").IsNull());
				CheckStockHolds(Env);
				const FRecordset Untouched = World.MakeOrder(Env);
				World.AddLine(Untouched, 1);
				Sale::Confirm(Untouched);
				Sale::Cancel(Untouched);
				CHECK_EQ(DeliveryStatusOf(Untouched), "cancelled"); // nothing of it was ever moved
				const FRecordset Copy = Base::Copy(Order, Env.Vals({}));
				CHECK_EQ(std::string(Copy.Get(Sale::State)), "draft");
			});
		});
	}

	void RightsTests()
	{
		Run("sale deliveries: a salesperson reads how far an order is and nothing else of Inventory; who works there gets the way back to the order only if they sell", []
		{
			const FSaleWorld World;
			World.Receive(20);
			const st_id Order = World.Sold(5);
			st_id Transfer = 0;
			st_id Clerk = 0;
			AsSystem([&](FEnv& Env)
			{
				Transfer = OrderOf(Env, Order).Related("picking_ids").Id();
				Clerk = Base::Create(Env["res.users"], Env.Vals({{"name", "Cleo"}, {"login", "cleo"}, {"group_ids", FValue::Ids({Env.Ref("stock.group_stock_user").Id()})}, {"company_id", FValue::Ref(World.Company)}, {"company_ids", FValue::Ids({World.Company})}})).Id();
				Env.Commit();
			});
			const auto Read = [&](const Server::FHeaders& Who, const char* Model, st_id Id, const char* Field)
			{ return On(Who, Model, "read", FJsonDoc{{"ids", {Id}}, {"fields", {Field}}}); };
			CHECK_EQ(Read(World.AsSam, "sale.order", Order, "delivery_status").Body["records"][0]["delivery_status"], "pending");
			for (const char* Field : {"delivery_count", "picking_ids"})
			{
				CHECK(Read(World.AsSam, "sale.order", Order, Field).Status != 200);
			}
			for (const char* Model : {"stock.picking", "stock.move", "stock.move.line", "stock.quant"})
			{
				CHECK_EQ(On(World.AsSam, Model, "search_read", FJsonDoc{{"fields", {"id"}}}).Status, 404); // may read none: there is no such model
			}
			CHECK(Read(World.AsSam, "product.product", World.Product, "qty_available").Status != 200);
			CHECK(On(World.AsSam, "product.product", "write", FJsonDoc{{"ids", {World.Product}}, {"values", {{"list_price", 1}}}}).Status != 200);
			CHECK(!Has(FSaleWorld::Screen(World.AsSam, "sale.order", "form"), "delivery_count"));
			CHECK(Has(FSaleWorld::Screen(World.AsClerk, "sale.order", "form"), "delivery_count"));
			// Sal sells and works in the warehouse: from the transfer to its order.
			const FJsonDoc Opened = On(World.AsClerk, "stock.picking", "call/action_view_sale", FJsonDoc{{"ids", {Transfer}}}).Body.at("result");
			CHECK_EQ(Opened["res_model"], "sale.order");
			CHECK_EQ(Opened["res_id"], Order);
			CHECK(On(World.AsClerk, "stock.move", "write", FJsonDoc{{"ids", {1}}, {"values", {{"sale_line_id", 1}}}}).Status != 200);
			// Cleo does not sell: they see no order, and their validation counts all the same.
			FSaleWorld::Keep(Clerk, [&](FEnv& Env)
			{
				CHECK_ACCESS("", OrderOf(Env, Order).Get("name"));
				Env["stock.picking"].Browse({Transfer}).Call(Stock::ValidateTransfer);
			});
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(DeliveryStatusOf(OrderOf(Env, Order)), "full"); });
		});
	}

	void AppsSaleDeliveryTestsEach()
	{
		ConfirmTests();
		StepTests();
		PartPickedTests();
		ToldTests();
		DeliveredTests();
		ReturnTests();
		ExchangeTests();
		LeadTimeTests();
		AtOnceTests();
		AddedTests();
		QuantityTests();
		CancelTests();
		RightsTests();
	}
} // namespace

extern const FArea AppsSaleDeliveryTests;
constinit const FArea AppsSaleDeliveryTests("sale deliveries", {}, AppsSaleDeliveryTestsEach);
