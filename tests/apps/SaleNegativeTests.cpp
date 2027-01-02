// Order lines that ask for less than nothing: the customer brings goods (Sales), or the vendor is sent some (Purchase).
// What they make in Inventory, what they count, and how a changed quantity is followed, as Odoo turns a negative need around.
#include "PurchaseWorld.h"
#include "Harness.h"
#include "SaleStockWorld.h"
#include "Strata/Base.h"
#include "apps/StockChainWorld.h"
#include "apps/StockEngineWorld.h"
#include "purchase/Purchase.h"
#include "sale/Sale.h"
#include "worlds/LoginWorld.h"

#include <string>
#include <string_view>

using namespace Strata;

namespace
{
	double Counts(const FRecordset& Line, std::string_view Field)
	{
		return Line.Get(Field).AsFloat();
	}
	// The transfer's one open move goes from a place of one usage to one of another.
	void CheckGoes(const FRecordset& Transfer, std::string_view From, std::string_view To)
	{
		const FRecordset Move = Transfer.Related("move_ids");
		CHECK_EQ(Move.Num(), 1U);
		CHECK_EQ(Move.Related("location_id").Get("usage").AsStr(), From);
		CHECK_EQ(Move.Related("location_dest_id").Get("usage").AsStr(), To);
	}

	void SaleTests()
	{
		using namespace SaleStockWorld;

		Run("negative lines: a sales line of less than nothing has the customer bring it, by the operation deliveries go back with", []
		{
			const FSaleWorld World("pick_ship");
			World.Receive(5);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				const FRecordset Line = World.AddLine(Order, -3);
				CHECK_EQ(Order.Get(Sale::TotalAmount), -7.5);
				Sale::Confirm(Order);
				const FRecordset Transfer = OpenTransfers(Order);
				CHECK_EQ(Transfer.Num(), 1U);
				CHECK_EQ(Transfer.Related("picking_type_id").Id(), Env["stock.warehouse"].Browse({World.Warehouse}).Related("out_type_id").Related("return_picking_type_id").Id());
				CheckGoes(Transfer, "customer", "internal");
				CHECK_EQ(OpenDemand(Order, "incoming"), 3.0);
				CHECK_EQ(DeliveryStatusOf(Order), "pending");
				Do(Order, 3, "incoming");
				CHECK_EQ(Counts(Line, "qty_delivered"), -3.0);
				CHECK_EQ(DeliveryStatusOf(Order), "full");
				CHECK_EQ(World.OnShelf(Env, World.Shelf, World.Product).first, 8.0);
				CHECK(OpenTransfers(Order).IsEmpty());
			});
		});

		Run("negative lines: goods that go out and goods that come back on one order are two transfers", []
		{
			const FSaleWorld World;
			World.Receive(5);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				const FRecordset Out = World.AddLine(Order, 2);
				const FRecordset Back = World.AddLine(Order, -1, 0, World.Dozens);
				Sale::Confirm(Order);
				CHECK_EQ(OpenTransfers(Order).Num(), 2U);
				CHECK_EQ(OpenDemand(Order, "outgoing"), 2.0);
				CHECK_EQ(OpenDemand(Order, "incoming"), 12.0);
				Do(Order, 12, "incoming");
				CHECK_EQ(DeliveryStatusOf(Order), "partial");
				CHECK_EQ(Counts(Back, "qty_delivered"), -1.0);
				CHECK_EQ(Counts(Out, "qty_delivered"), 0.0);
				Do(Order, 2);
				CHECK_EQ(DeliveryStatusOf(Order), "full");
			});
		});

		Run("negative lines: what the customer brings follows a changed quantity, over nothing and back", []
		{
			const FSaleWorld World;
			World.Receive(20);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				const FRecordset Line = World.AddLine(Order, -3);
				Sale::Confirm(Order);
				const auto Ask = [&](double Quantity, double Out, double Back)
				{
					Base::Write(Line, Env.Vals({{"product_uom_qty", Quantity}}));
					CHECK_EQ(OpenDemand(Order, "outgoing"), Out);
					CHECK_EQ(OpenDemand(Order, "incoming"), Back);
				};
				Ask(-5, 0, 5);
				CHECK_EQ(OpenTransfers(Order).Num(), 1U); // the open one takes on more
				Ask(-1, 0, 1);
				Ask(0, 0, 0);
				Ask(-4, 0, 4);
				Ask(2, 2, 0);
				Ask(-2, 0, 2);
				Do(Order, 2, "incoming");
				Ask(-3, 0, 1); // two are there already
				Ask(-2, 0, 0);
				Ask(1, 3, 0); // the two that came go back out as well
				Do(Order, 3);
				CHECK_EQ(Counts(Line, "qty_delivered"), 1.0);
				CHECK_ERROR("were delivered already", Env.Atomic([&]
				{ Base::Write(Line, Env.Vals({{"product_uom_qty", -1.0}})); }));
			});
		});

		Run("negative lines: a cancelled order's goods are no longer waited for, and those that came are named", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				World.AddLine(Order, -5);
				Sale::Confirm(Order);
				Do(Order, 2, "incoming");
				CHECK_EQ(OpenDemand(Order, "incoming"), 3.0);
				Sale::Cancel(Order);
				CHECK(OpenTransfers(Order).IsEmpty());
				bool bNamed = false;
				for (const FRecordset&& Message : Base::Search(Env["sale.order.message"], FDomain{{.Field = "res_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Order.Id())}}))
				{
					bNamed = bNamed || Has(std::string(Message.Get("body").AsStr()), "-2 Units of Lamp");
				}
				CHECK(bNamed);
			});
		});
	}

	void PurchaseTests()
	{
		using namespace PurchaseWorld;
		using namespace StockChainWorld;

		// Odoo's test_receive_negative_quantity
		Run("negative lines: a purchase line of less than nothing sends the vendor goods, and counts them as received less", []
		{
			const FPurchaseWorld World;
			World.Receive(20);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = -5, .Price = 2}});
				const FRecordset Line = LinesOf(Order);
				CHECK_EQ(Counts(Order, "amount_untaxed"), -10.0);
				Order.Call(Purchase::ConfirmOrder);
				const FRecordset Transfer = Order.Related("picking_ids");
				CHECK_EQ(Transfer.Num(), 1U);
				CHECK_EQ(Transfer.Related("picking_type_id").Get("code").AsStr(), "outgoing");
				CheckGoes(Transfer, "internal", "supplier");
				CHECK_EQ(Order.Get("receipt_status").AsStr(), "pending");
				DoSome(Env, Transfer.Related("move_ids").Id(), 5);
				CHECK_EQ(Counts(Line, "qty_received"), -5.0);
				CHECK_EQ(Order.Get("receipt_status").AsStr(), "full");
				CHECK_EQ(World.OnShelf(Env, World.Shelf, World.Product).first, 15.0);
			});
		});

		Run("negative lines: what the vendor is sent follows a changed quantity, over nothing and back, and the order's cancel", []
		{
			const FPurchaseWorld World;
			World.Receive(20);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = -3, .Price = 2}});
				const FRecordset Line = LinesOf(Order);
				Order.Call(Purchase::ConfirmOrder);
				const auto OpenOf = [&](std::string_view Usage)
				{
					double Asked = 0;
					for (const FRecordset&& Move : Line.Related("move_ids"))
					{
						const bool bOpen = StateOf(Move) != "done" && StateOf(Move) != "cancel";
						Asked += bOpen && Move.Related("location_dest_id").Get("usage").AsStr() == Usage ? Counts(Move, "product_qty") : 0.0;
					}
					return Asked;
				};
				const auto Ask = [&](double Quantity, double In, double Back)
				{
					Base::Write(Line, Env.Vals({{"product_qty", Quantity}}));
					CHECK_EQ(OpenOf("internal"), In);
					CHECK_EQ(OpenOf("supplier"), Back);
				};
				Ask(-5, 0, 5);
				Ask(-1, 0, 1);
				Ask(2, 2, 0);
				Ask(-2, 0, 2);
				const FRecordset Going = Line.Related("move_ids").Filtered([](const FRecordset& Move)
				{ return StateOf(Move) != "cancel"; });
				DoSome(Env, Going.Id(), 2);
				Ask(-4, 0, 2);
				Ask(1, 3, 0);
				Order.Call(Purchase::CancelOrder);
				CHECK_EQ(OpenOf("internal") + OpenOf("supplier"), 0.0);
			});
		});

		Run("negative lines: goods that are sent back cost what a vendor charges for as many", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 4.0);
			FPurchaseWorld::Charges(World.Acme, World.Product, 3.0, {{"min_qty", 10.0}});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {});
				const auto PriceOf = [&](double Quantity)
				{ return Counts(Base::Create(Env["purchase.order.line"], Env.Vals({{"order_id", FValue::Ref(Order.Id())}, {"product_id", FValue::Ref(World.Product)}, {"product_qty", Quantity}})), "price_unit"); };
				CHECK_EQ(PriceOf(-9), 4.0);
				CHECK_EQ(PriceOf(-10), 3.0);
			});
		});
	}

	void SaleNegativeTestsEach()
	{
		SaleTests();
		PurchaseTests();
	}
} // namespace

extern const FArea AppsSaleNegativeTests;
constinit const FArea AppsSaleNegativeTests("negative lines", {}, SaleNegativeTestsEach);
