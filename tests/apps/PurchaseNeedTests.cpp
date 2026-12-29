// Buying what is needed: a need a rule answers by buying, deliveries made to order, the draft orders both are put on, and
// the least and the most a warehouse should have.
#include "Harness.h"
#include "PurchaseWorld.h"
#include "StockChainWorld.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "apps/StockEngineWorld.h"
#include "purchase/Purchase.h"
#include "stock/StockMoves.h"
#include "stock/StockSteps.h"
#include "worlds/LoginWorld.h"

#include <purchase/PurchaseNeeds.h>

#include <cstdint>
#include <string>
#include <utility>

using namespace Strata;
using namespace PurchaseWorld;
using StockChainWorld::CheckStockHolds;

namespace
{
	FRecordset Orders(const FEnv& Env)
	{
		return Base::Search(Env["purchase.order"], FDomain().OrderBy("id"));
	}
	// Raises a need of so much of a product at a place, as a scrap to be replaced does.
	void Need(const FPurchaseWorld& World, const FEnv& Env, st_id Item, double Quantity, std::string_view Document = "N1", double InDays = 0)
	{
		const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Shelf, 0, Quantity, 0, Item)});
		Base::Write(Move, Env.Vals({{"warehouse_id", FValue::Ref(World.Warehouse)}, {"origin", Document}, {"date", FValue(Now().AddDays(InDays))}}));
		Move.Call(Stock::FulfilNeeds);
	}
	// A delivery of so much of the lamp to a customer that is made to order.
	FRecordset DeliveryToOrder(const FPurchaseWorld& World, const FEnv& Env, double Quantity)
	{
		const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, Quantity)});
		Base::Write(Move, Env.Vals({{"procure_method", "make_to_order"}, {"origin", "S1"}, {"warehouse_id", FValue::Ref(World.Warehouse)}}));
		Move.Call(Stock::ConfirmMoves);
		return Move;
	}
	FRecordset OrderedIn(const FRecordset& Order)
	{
		return Order.Related("picking_ids");
	}
	// A rule for the lamp in Hub: its id.
	st_id Limits(const FPurchaseWorld& World, double Least, double Most, const char* Trigger = "auto")
	{
		return FPurchaseWorld::Make("stock.warehouse.orderpoint", {{"product_id", FValue::Ref(World.Product)}, {"warehouse_id", FValue::Ref(World.Warehouse)}, {"product_min_qty", FValue(Least)}, {"product_max_qty", FValue(Most)}, {"trigger", Trigger}});
	}
	void KeepsStock(const FPurchaseWorld& World)
	{
		AsSystem([&](FEnv& Env)
		{
			Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"is_storable", true}}));
			Env.Commit();
		});
	}

	void NeedTests()
	{
		Run("purchase needs: a need is put on a draft order for the first vendor, and the next one joins it", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Bolt, World.Product, 9, {{"sequence", 2}});
			FPurchaseWorld::Charges(World.Acme, World.Product, 24, {{"uom_id", FValue::Ref(World.Dozens)}});
			FPurchaseWorld::Charges(World.Acme, World.Product, 12, {{"uom_id", FValue::Ref(World.Dozens)}, {"min_qty", 3.0}});
			AsSystem([&](FEnv& Env)
			{
				Need(World, Env, World.Product, 24, "N1");
				const FRecordset Order = Orders(Env);
				CHECK_EQ(Order.Num(), uint32_t{1});
				CHECK_EQ(StateOf(Order), "draft");
				CHECK_EQ(Order.Related("partner_id").Id(), World.Acme);
				CHECK_EQ(Order.Related("picking_type_id").Id(), World.Receipts);
				CHECK_EQ(Order.Related("company_id").Id(), World.Company);
				CHECK(Order.Related("user_id").IsEmpty());
				CHECK_EQ(std::string(Order.Get("origin").AsStr()), "N1");
				const FRecordset Line = LinesOf(Order);
				CHECK_EQ(Line.Related("uom_id").Id(), World.Dozens);
				CHECK_EQ(Line.Get("product_qty").AsFloat(), 2.0);
				CHECK_EQ(Line.Get("price_unit").AsFloat(), 24.0);
				CHECK(Base::Search(Env["stock.move"], FDomain()).IsEmpty()); // no goods are expected before a buyer confirms

				Need(World, Env, World.Product, 12, "N2");
				CHECK_EQ(Orders(Env).Num(), uint32_t{1});
				CHECK_EQ(LinesOf(Order).Num(), uint32_t{1});
				CHECK_EQ(Line.Get("product_qty").AsFloat(), 3.0);
				CHECK_EQ(Line.Get("price_unit").AsFloat(), 12.0);
				CHECK_EQ(std::string(Order.Get("origin").AsStr()), "N1, N2");

				Need(World, Env, World.Product, 5, "N2"); // no number of dozens
				CHECK_EQ(LinesOf(Order).Num(), uint32_t{2});
				CHECK_EQ(LinesOf(Order)[1].Related("uom_id").Id(), World.Units);
				CHECK_EQ(LinesOf(Order)[1].Get("product_qty").AsFloat(), 5.0);
				CHECK_EQ(std::string(Order.Get("origin").AsStr()), "N1, N2");
			});
		});

		Run("purchase needs: an order that was sent, or goes elsewhere, takes on nothing more", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 2);
			AsSystem([&](FEnv& Env)
			{
				Need(World, Env, World.Product, 1);
				Orders(Env).Call(TMethod<bool()>("action_mark_sent"));
				Need(World, Env, World.Product, 1);
				CHECK_EQ(Orders(Env).Num(), uint32_t{2});
				const FRecordset Far = Base::Create(Env["stock.warehouse"], Env.Vals({{"name", "Far"}, {"code", "FAR"}}));
				Base::Write(Orders(Env)[1], Env.Vals({{"picking_type_id", Far.Get("in_type_id")}}));
				Need(World, Env, World.Product, 1);
				CHECK_EQ(Orders(Env).Num(), uint32_t{3});
			});
		});

		Run("purchase needs: a need of today is priced as of today, though its vendor should have been asked long ago", []
		{
			const FPurchaseWorld World;
			const auto Day = [](int FromToday) noexcept
			{ return FValue(Now().AddDays(FromToday).Date()); };
			FPurchaseWorld::Charges(World.Acme, World.Product, 5, {{"delay", 7}, {"date_end", Day(-4)}});
			FPurchaseWorld::Charges(World.Acme, World.Product, 9, {{"delay", 7}, {"date_start", Day(-3)}, {"product_code", "AC-9"}});
			FPurchaseWorld::Charges(World.Acme, World.Desk, 40, {{"delay", 7}, {"date_end", Day(-4)}, {"min_qty", 1.0}});
			FPurchaseWorld::Charges(World.Acme, World.Desk, 30, {{"delay", 7}, {"date_start", Day(-3)}, {"min_qty", 10.0}});
			AsSystem([&](FEnv& Env)
			{
				Need(World, Env, World.Product, 2);
				CHECK(Orders(Env).Get("date_order").AsDatetime() < Now().AddDays(-6.0));
				const FRecordset Line = LinesOf(Orders(Env));
				CHECK_EQ(Line.Get("price_unit").AsFloat(), 9.0);
				CHECK_EQ(std::string(Line.Get("name").AsStr()), "[AC-9] Lamp");
				Base::Write(Line, Env.Vals({{"price_unit", 5.0}, {"technical_price_unit", 5.0}})); // as if it had been filled in while the older one held
				Need(World, Env, World.Product, 2);                                                // more on the same line is priced so too
				CHECK_EQ(Line.Get("price_unit").AsFloat(), 9.0);
				Need(World, Env, World.Desk, 2); // too few for today's price, and the older one is over
				CHECK_EQ(LinesOf(Orders(Env))[1].Get("price_unit").AsFloat(), 0.0);
				Base::Write(Base::Search(Env["product.supplierinfo"], FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Product)}}), Env.Vals({{"date_start", FValue()}, {"date_end", Day(-1)}}));
				Need(World, Env, World.Product, 3); // all Acme's prices are over: they are asked all the same, as in Odoo
				CHECK_EQ(Orders(Env).Num(), uint32_t{1});
				CHECK_EQ(Line.Get("product_qty").AsFloat(), 7.0);
				CHECK_EQ(Line.Get("price_unit").AsFloat(), 9.0); // as it was, until the buyer gives the new one
			});
		});

		Run("purchase needs: a price filled in on one day is known as such on another, whatever the rate and the list say then", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Bolt, World.Product, 11, {{"sequence", 9}, {"product_code", "B-1"}});
			AsSystem([&](FEnv& Env)
			{
				const st_id Euro = Env.Ref(Env["res.company"].Browse({World.Company}).Related("currency_id").Id() == Env.Ref("base.EUR").Id() ? "base.USD" : "base.EUR").Id();
				const FRecordset Rate = Base::Create(Env["res.currency.rate"], Env.Vals({{"currency_id", FValue::Ref(Euro)}, {"company_id", FValue::Ref(World.Company)}, {"name", FValue(FDateValue::Of(2026, 1, 1))}, {"rate", 0.5}}));
				for (const auto& [Least, Cost] : {std::pair(1.0, 10.0), std::pair(100.0, 8.0)})
				{
					Base::Create(Env["product.supplierinfo"], Env.Vals({{"partner_id", FValue::Ref(World.Acme)}, {"product_id", FValue::Ref(World.Product)}, {"price", Cost}, {"min_qty", Least}, {"currency_id", FValue::Ref(Euro)}, {"product_code", "AC-9"}, {"delay", 7}, {"date_start", FValue(Now().AddDays(-3).Date())}}));
				}
				Need(World, Env, World.Product, 20);
				const FRecordset Line = LinesOf(Orders(Env));
				CHECK_EQ(Orders(Env).Related("currency_id").Id(), Euro); // as Odoo: a vendor is asked in the currency of their price
				CHECK_EQ(Line.Get("price_unit").AsFloat(), 10.0);
				Base::Write(Rate, Env.Vals({{"rate", 0.25}})); // the next day
				Need(World, Env, World.Product, 90);
				CHECK_EQ(Line.Get("product_qty").AsFloat(), 110.0);
				CHECK_EQ(Line.Get("price_unit").AsFloat(), 8.0);
				Base::Write(Orders(Env), Env.Vals({{"partner_id", FValue::Ref(World.Bolt)}})); // whose order's day is before Acme's list
				CHECK_EQ(Line.Get("price_unit").AsFloat(), 2.75);                              // 11 of the company's, at the rate of now
				CHECK_EQ(std::string(Line.Get("name").AsStr()), "[B-1] Lamp");
			});
		});

		Run("purchase needs: the list says from which vendor, and theirs is the best of their own prices", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Bolt, World.Product, 1, {{"sequence", 5}});
			FPurchaseWorld::Charges(World.Acme, World.Product, 9, {{"sequence", 1}});
			FPurchaseWorld::Charges(World.Acme, World.Product, 60, {{"sequence", 7}, {"uom_id", FValue::Ref(World.Dozens)}});
			AsSystem([&](FEnv& Env)
			{
				Need(World, Env, World.Product, 24);
				CHECK_EQ(Orders(Env).Related("partner_id").Id(), World.Acme);
				CHECK_EQ(LinesOf(Orders(Env)).Related("uom_id").Id(), World.Dozens);
				CHECK_EQ(LinesOf(Orders(Env)).Get("price_unit").AsFloat(), 60.0);
			});
		});

		Run("purchase needs: nothing is bought from a vendor who is archived", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 2);
			FPurchaseWorld::Charges(World.Bolt, World.Product, 9, {{"sequence", 2}});
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.partner"].Browse({World.Acme}), Env.Vals({{"active", false}}));
				Need(World, Env, World.Product, 1);
				CHECK_EQ(Orders(Env).Related("partner_id").Id(), World.Bolt);
				Base::Write(Env["res.partner"].Browse({World.Bolt}), Env.Vals({{"active", false}}));
				CHECK_ERROR("Nobody is known to sell Lamp", Need(World, Env, World.Product, 1));
			});
		});

		Run("purchase needs: a request somebody prepares, or one in another currency, is left alone", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 2);
			const st_id Own = World.KeptRequest({{.Product = World.Product, .Quantity = 5}});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Foreign = World.Request(Env, {});
				CHECK(Foreign.Related("user_id").IsEmpty());
				Base::Write(Foreign, Env.Vals({{"currency_id", FValue::Ref(Env.Ref(Foreign.Related("currency_id").Id() == Env.Ref("base.EUR").Id() ? "base.USD" : "base.EUR").Id())}}));
				Need(World, Env, World.Product, 14);
				CHECK_EQ(Orders(Env).Num(), uint32_t{3});
				CHECK_EQ(LinesOf(OrderIn(Env, Own)).Get("product_qty").AsFloat(), 5.0);
				CHECK(LinesOf(Foreign).IsEmpty());
				CHECK_EQ(LinesOf(Orders(Env)[2]).Get("product_qty").AsFloat(), 14.0);
			});
		});

		Run("purchase needs: a request belongs to the buyer the vendor has, and takes on no need while another buyer prepares one", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 2);
			AsSystem([&](FEnv& Env)
			{
				Need(World, Env, World.Product, 3);
				CHECK(Orders(Env).Related("user_id").IsEmpty());
				Base::Write(Env["res.partner"].Browse({World.Acme}), Env.Vals({{"buyer_id", FValue::Ref(World.Nia)}}));
				Need(World, Env, World.Product, 4); // the first is nobody's, so not Nia's
				Need(World, Env, World.Product, 1);
				CHECK_EQ(Orders(Env).Num(), uint32_t{2});
				CHECK_EQ(Orders(Env)[1].Related("user_id").Id(), World.Nia);
				CHECK_EQ(LinesOf(Orders(Env)[1]).Get("product_qty").AsFloat(), 5.0);
			});
		});

		Run("purchase needs: an order is due as early as the most urgent need on it says", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 2, {{"delay", 4}});
			FPurchaseWorld::Charges(World.Acme, World.Desk, 2, {{"delay", 20}});
			AsSystem([&](FEnv& Env)
			{
				const auto IsDueIn = [&](double Days)
				{
					const FDatetimeValue Due = Orders(Env).Get("date_order").AsDatetime();
					return Due > Now().AddDays(Days - 0.1) && Due < Now().AddDays(Days + 0.1);
				};
				Need(World, Env, World.Product, 1, "N1", 30);
				CHECK(IsDueIn(26));
				Need(World, Env, World.Product, 1, "N2", 40); // a later one changes nothing
				CHECK(IsDueIn(26));
				Need(World, Env, World.Desk, 1, "N3", 40); // needed later, but longer on its way
				CHECK(IsDueIn(20));
				Need(World, Env, World.Product, 1, "N4", 5);
				CHECK(IsDueIn(1));
				CHECK_EQ(Orders(Env).Num(), uint32_t{1});
			});
		});

		Run("purchase needs: a hand-typed price stays, and a least quantity not reached still finds its vendor", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 2, {{"min_qty", 10.0}});
			AsSystem([&](FEnv& Env)
			{
				Need(World, Env, World.Product, 4);
				const FRecordset Line = LinesOf(Orders(Env));
				CHECK_EQ(Line.Get("product_qty").AsFloat(), 4.0);
				CHECK_EQ(Line.Get("price_unit").AsFloat(), 0.0);
				Base::Write(Line, Env.Vals({{"price_unit", 2.5}}));
				Need(World, Env, World.Product, 8);
				CHECK_EQ(Line.Get("product_qty").AsFloat(), 12.0);
				CHECK_EQ(Line.Get("price_unit").AsFloat(), 2.5);
			});
		});

		Run("purchase needs: what nobody sells is refused, and so is a warehouse that does not buy", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				CHECK_ERROR("Nobody is known to sell Lamp", Need(World, Env, World.Product, 1));
				const FRecordset Hub = Env["stock.warehouse"].Browse({World.Warehouse});
				Base::Write(Hub, Env.Vals({{"buy_to_resupply", false}}));
				CHECK_ERROR("No rule says how to bring", Need(World, Env, World.Product, 1));
				Base::Write(Hub, Env.Vals({{"buy_to_resupply", true}}));
				CHECK_ERROR("Nobody is known to sell Lamp", Need(World, Env, World.Product, 1));
				CHECK(Orders(Env).IsEmpty());
			});
		});

		Run("purchase needs: two needs at the same time come onto one order", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 2);
			const auto Raise = [&World](FEnv& Env)
			{ Need(World, Env, World.Product, 3); };
			CHECK_EQ(AtOnce(Raise, Raise), "");
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Orders(Env).Num(), uint32_t{1});
				CHECK_EQ(LinesOf(Orders(Env)).Get("product_qty").AsFloat(), 6.0);
			});
		});
	}

	void ToOrderTests()
	{
		Run("purchase needs: a delivery made to order waits for the order's receipt and takes what it brings", []
		{
			for (const char* Steps : {"one_step", "two_steps"})
			{
				const FPurchaseWorld World;
				FPurchaseWorld::Charges(World.Acme, World.Product, 2);
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Env["stock.warehouse"].Browse({World.Warehouse}), Env.Vals({{"reception_steps", Steps}}));
					const FRecordset Delivery = DeliveryToOrder(World, Env, 5);
					const FRecordset Order = Orders(Env);
					CHECK_EQ(LinesOf(Order).Get("product_qty").AsFloat(), 5.0);
					CHECK_EQ(LinesOf(Order).Related("move_dest_ids").Id(), Delivery.Id());
					CHECK(Delivery.Related("move_orig_ids").IsEmpty());
					CHECK(OrderedIn(Order).IsEmpty());
					CHECK_EQ(Base::Search(Env["stock.picking"], FDomain()).Num(), uint32_t{1}); // the delivery alone
					Order.Call(Purchase::ConfirmOrder);
					CHECK_EQ(StateOf(Delivery), "waiting");
					for (const FRecordset&& Transfer : OrderedIn(Order))
					{
						Transfer.Call(Stock::ValidateTransfer);
					}
					for (const FRecordset&& Onward : LinesOf(Order).Mapped("move_ids").Mapped("move_dest_ids") - Delivery)
					{
						Onward.Related("picking_id").Call(Stock::ValidateTransfer);
					}
					CHECK_EQ(StateOf(Delivery), "assigned");
					Delivery.Related("picking_id").Call(Stock::ValidateTransfer);
					CHECK_EQ(StateOf(Delivery), "done");
					CHECK_EQ(LinesOf(Order).Get("qty_received").AsFloat(), 5.0);
					CheckStockHolds(Env);
				});
			}
		});

		Run("purchase needs: a delivery made to order of goods nobody sells takes them from stock, and whoever answers for them is told", []
		{
			const FPurchaseWorld World;
			World.Receive(3);
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"responsible_id", FValue::Ref(World.Admin)}}));
				const FRecordset Delivery = DeliveryToOrder(World, Env, 5);
				CHECK(Orders(Env).IsEmpty());
				CHECK_EQ(StateOf(Delivery), "partially_available");
				CHECK_EQ(Delivery.Get("quantity").AsFloat(), 3.0);
				CHECK_EQ(Base::Search(Env["stock.move"], Stock::OpenMoves()).Num(), uint32_t{1}); // no receipt is left over
				const FRecordset Task = Delivery.Related("picking_id").Related("activity_ids");
				CHECK_EQ(Task.Related("user_id").Id(), World.Admin);
				CHECK_EQ(std::string(Task.Get("summary").AsStr()), "Nobody is known to sell Lamp");
				CheckStockHolds(Env);
			});
		});

		Run("purchase needs: a delivery made to order waits while its goods are only asked for, and takes none from the shelf", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 2);
			World.Receive(10);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Delivery = DeliveryToOrder(World, Env, 5);
				CHECK_EQ(StateOf(Delivery), "waiting");
				Delivery.Call(Stock::ReserveMoves); // Check Availability
				CHECK_EQ(StateOf(Delivery), "waiting");
				CHECK(World.OnShelf(Env) == std::make_pair(10.0, 0.0)); // for others
				Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 1)}).Call(Stock::FinishMoves, false);
				CHECK_EQ(StateOf(Delivery), "waiting");
				Orders(Env).Call(Purchase::ConfirmOrder);
				CHECK_EQ(StateOf(Delivery), "waiting");
				OrderedIn(Orders(Env)).Call(Stock::ValidateTransfer);
				CHECK_EQ(StateOf(Delivery), "assigned");
				CheckStockHolds(Env);
			});
		});

		Run("purchase needs: a delivery that asks for less, or is cancelled, takes it off the request, and tells the buyer of an order placed", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 2);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset First = DeliveryToOrder(World, Env, 5);
				const FRecordset Second = DeliveryToOrder(World, Env, 4);
				const FRecordset Order = Orders(Env);
				const FRecordset Line = LinesOf(Order);
				const auto Asked = [&]
				{ return Line.Get("product_qty").AsFloat(); };
				CHECK_EQ(Asked(), 9.0);
				Base::Write(First, Env.Vals({{"product_uom_qty", 3.0}}));
				CHECK_EQ(Asked(), 7.0);
				Base::Write(First, Env.Vals({{"product_uom_qty", 3.0}})); // as it is
				CHECK_EQ(Asked(), 7.0);
				Second.Call(Stock::CancelMoves);
				CHECK_EQ(Asked(), 3.0);
				CHECK(Second.Related("created_purchase_line_id").IsEmpty());
				Base::Write(Order, Env.Vals({{"user_id", FValue::Ref(World.Nia)}}));
				Order.Call(Purchase::ConfirmOrder);
				Base::Write(First, Env.Vals({{"product_uom_qty", 1.0}}));
				CHECK_EQ(Asked(), 3.0); // the vendor was told already: the buyer decides
				const FRecordset Told = Order.Related("activity_ids");
				CHECK_EQ(Told.Num(), uint32_t{1});
				CHECK_EQ(Told.Related("user_id").Id(), World.Nia);
				CHECK_EQ(std::string(Told.Get("note").AsStr()), "S1: 2 Units Lamp");
			});
		});

		Run("purchase needs: what is left of a delivery made to order goes on waiting for the same order", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 2);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Delivery = DeliveryToOrder(World, Env, 5);
				Orders(Env).Call(Purchase::ConfirmOrder);
				const FRecordset Line = LinesOf(Orders(Env));
				StockChainWorld::DoSome(Env, Line.Related("move_ids").Id(), 2);
				CHECK_EQ(StateOf(Delivery), "partially_available");
				StockChainWorld::DoSome(Env, Delivery.Id(), 2);
				const FRecordset Rest = Line.Related("move_dest_ids") - Delivery;
				CHECK_EQ(Rest.Num(), uint32_t{1});
				CHECK_EQ(Rest.Get("product_uom_qty").AsFloat(), 3.0);
				CHECK_EQ(StateOf(Rest), "waiting");
				Line.Related("move_ids").Filtered([](const FRecordset& Move)
				{ return StateOf(Move) == "assigned"; })
					.Related("picking_id")
					.Call(Stock::ValidateTransfer);
				CHECK_EQ(StateOf(Rest), "assigned");
				CheckStockHolds(Env);
			});
		});

		Run("purchase needs: a cancelled order cancels no delivery: it waits for stock again", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 2);
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["stock.warehouse"].Browse({World.Warehouse}), Env.Vals({{"reception_steps", "two_steps"}}));
				const FRecordset Delivery = DeliveryToOrder(World, Env, 5);
				Orders(Env).Call(Purchase::ConfirmOrder);
				Orders(Env).Call(Purchase::CancelOrder);
				CHECK_EQ(StateOf(Delivery), "confirmed");
				CHECK_EQ(std::string(Delivery.Get("procure_method").AsStr()), "make_to_stock");
				CHECK(Delivery.Related("created_purchase_line_id").IsEmpty());
				for (const FRecordset&& Move : Base::Search(Env["stock.move"], FDomain()) - Delivery)
				{
					CHECK_EQ(StateOf(Move), "cancel");
				}
			});
		});
	}

	void ReplenishTests()
	{
		Run("purchase needs: whoever presses Order gets as many as the most, also while the least is there", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			FPurchaseWorld::Charges(World.Acme, World.Product, 2);
			World.Receive(6);
			const st_id Rule = Limits(World, 5, 20);
			AsSystem([&](FEnv& Env)
			{
				Env["stock.warehouse.orderpoint"].Browse({Rule}).Call(Purchase::Replenish);
				CHECK_EQ(LinesOf(Orders(Env)).Get("product_qty").AsFloat(), 14.0);
				Env["stock.warehouse.orderpoint"].Browse({Rule}).Call(Purchase::Replenish);
				CHECK_EQ(LinesOf(Orders(Env)).Get("product_qty").AsFloat(), 14.0); // there are as many as the most now
			});
		});

		Run("purchase needs: what runs low is ordered up to the most, once, and never while enough is coming", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			FPurchaseWorld::Charges(World.Acme, World.Product, 2, {{"delay", 4}});
			World.Receive(6);
			const st_id Rule = Limits(World, 5, 20);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Low = Env["stock.warehouse.orderpoint"].Browse({Rule});
				CHECK_EQ(Low.Get("qty_forecast").AsFloat(), 6.0);
				CHECK_EQ(Low.Get("qty_to_order").AsFloat(), 0.0);
				Env["stock.warehouse.orderpoint"].CallDynamic("_cron_replenish");
				CHECK(Orders(Env).IsEmpty());
				Base::Write(Low, Env.Vals({{"product_min_qty", 6.0}}));
				CHECK_EQ(Low.Get("qty_to_order").AsFloat(), 0.0); // as many as the least are enough
				Base::Write(Low, Env.Vals({{"product_min_qty", 7.0}}));
				CHECK_EQ(Low.Get("qty_to_order").AsFloat(), 14.0);
				CHECK_EQ(Low.Related("vendor_id").Id(), World.Acme);
				Low.Call(Purchase::Replenish);
				const FRecordset Line = LinesOf(Orders(Env));
				CHECK_EQ(Line.Get("product_qty").AsFloat(), 14.0);
				CHECK(Line.Get("date_planned").AsDatetime() > Now().AddDays(3.9));
				CHECK_EQ(std::string(Orders(Env).Get("origin").AsStr()), std::string(Low.Get("name").AsStr()));
				const FRecordset Again = Env["stock.warehouse.orderpoint"].Browse({Rule});
				Again.Call(Purchase::Replenish);
				CHECK_EQ(Line.Get("product_qty").AsFloat(), 14.0);
				Orders(Env).Call(Purchase::ConfirmOrder);
				Again.Call(Purchase::Replenish);
				CHECK_EQ(Orders(Env).Num(), uint32_t{1});
			});
		});

		for (const char* const Steps : {"two_steps", "three_steps"})
		{
			Run((std::string("purchase needs: what is ordered counts as coming until it is on the shelf, by every step of a warehouse of ") + Steps).c_str(), [Steps]
			{
				const FPurchaseWorld World;
				KeepsStock(World);
				FPurchaseWorld::Charges(World.Acme, World.Product, 2);
				const st_id Rule = Limits(World, 5, 20);
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Env["stock.warehouse"].Browse({World.Warehouse}), Env.Vals({{"reception_steps", Steps}}));
					const auto Look = [&]
					{
						Env["stock.warehouse.orderpoint"].Browse({Rule}).Call(Purchase::Replenish);
						CHECK_EQ(Orders(Env).Num(), uint32_t{1});
						CHECK_EQ(LinesOf(Orders(Env)).Get("product_qty").AsFloat(), 20.0);
						CHECK_EQ(Env["stock.warehouse.orderpoint"].Browse({Rule}).Get("qty_forecast").AsFloat(), 20.0);
					};
					Look();
					Orders(Env).Call(Purchase::ConfirmOrder);
					Look();
					for (FRecordset Open = Base::Search(Env["stock.picking"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "assigned"}}); !Open.IsEmpty(); Open = Base::Search(Env["stock.picking"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "assigned"}}))
					{
						Open.CallDynamic("action_accept_all"); // what is inspected
						Open.Call(Stock::ValidateTransfer);
						Look();
					}
					CHECK(World.OnShelf(Env) == std::make_pair(20.0, 0.0));
				});
			});
		}

		Run("purchase needs: a delivery that leaves too little is followed by an order at once; one that leaves enough, one inside the warehouse and a rule left to people are not", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			FPurchaseWorld::Charges(World.Acme, World.Product, 2);
			World.Receive(20);
			const st_id Rule = Limits(World, 5, 20);
			AsSystem([&](FEnv& Env)
			{
				const auto Send = [&](st_id From, st_id To, double Quantity)
				{ Env["stock.move"].Browse({World.MakeMove(Env, From, To, 0, Quantity)}).Call(Stock::ConfirmMoves); };
				const st_id Rack = World.MakePlace(Env, "Rack");
				Send(World.Shelf, Rack, 18);
				Send(World.Shelf, World.Customers, 15);
				CHECK(Orders(Env).IsEmpty()); // five are left, as many as the least
				Send(World.Shelf, World.Customers, 1);
				CHECK_EQ(LinesOf(Orders(Env)).Get("product_qty").AsFloat(), 16.0);
				Send(World.Shelf, World.Customers, 15); // what is asked for already counts
				CHECK_EQ(LinesOf(Orders(Env)).Get("product_qty").AsFloat(), 16.0);
				Send(World.Shelf, World.Customers, 2);
				CHECK_EQ(LinesOf(Orders(Env)).Get("product_qty").AsFloat(), 33.0);
				Base::Write(Env["stock.warehouse.orderpoint"].Browse({Rule}), Env.Vals({{"trigger", "manual"}}));
				Send(World.Shelf, World.Customers, 19);
				CHECK_EQ(LinesOf(Orders(Env)).Get("product_qty").AsFloat(), 33.0);
			});
		});

		Run("purchase needs: a delivery of goods nobody sells is confirmed all the same, and its rule says why nothing was ordered", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			st_id Rule = 0;
			FPurchaseWorld::Keep(World.Admin, [&](FEnv& Env)
			{ Rule = Base::Create(Env["stock.warehouse.orderpoint"], Env.Vals({{"product_id", FValue::Ref(World.Product)}, {"warehouse_id", FValue::Ref(World.Warehouse)}, {"product_min_qty", 1.0}, {"product_max_qty", 1.0}})).Id(); });
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 2)});
				Move.Call(Stock::ConfirmMoves);
				CHECK_EQ(StateOf(Move), "confirmed");
				CHECK_EQ(Env["stock.warehouse.orderpoint"].Browse({Rule}).Related("activity_ids").Num(), uint32_t{1});
			});
		});

		Run("purchase needs: every day the rules left to themselves are looked at, and one that fails holds up none", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			AsSystem([&](FEnv& Env)
			{
				const st_id Lost = Base::Create(Env["product.product"], Env.Vals({{"name", "Lost"}, {"is_storable", true}})).Id();
				Base::Create(Env["stock.warehouse.orderpoint"], Env.Vals({{"product_id", FValue::Ref(Lost)}, {"warehouse_id", FValue::Ref(World.Warehouse)}, {"product_min_qty", 1.0}, {"product_max_qty", 1.0}}));
				Env.Commit();
			});
			FPurchaseWorld::Charges(World.Acme, World.Product, 2);
			const st_id Rule = Limits(World, 5, 10, "manual");
			const auto Daily = []
			{
				AsSystem([](FEnv& Env)
				{
					Env["stock.warehouse.orderpoint"].CallDynamic("_cron_replenish");
					Env.Commit();
				});
			};
			const auto Set = [](const char* Model, st_id Id, const char* Field, const FValue& Value)
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Env[Model].Browse({Id}), Env.Vals({{Field, Value}}));
					CHECK(Orders(Env).IsEmpty());
					Env.Commit();
				});
			};
			Daily();
			Set("product.product", World.Product, "active", FValue(false));
			Set("stock.warehouse.orderpoint", Rule, "trigger", "auto");
			Daily(); // a product that is archived is not bought any more
			Set("product.product", World.Product, "active", FValue(true));
			Daily();
			Daily();
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Orders(Env).Num(), uint32_t{1});
				CHECK_EQ(LinesOf(Orders(Env)).Get("product_qty").AsFloat(), 10.0);
				CHECK(Env["stock.warehouse.orderpoint"].Browse({Rule}).Related("activity_ids").IsEmpty());
			});
		});

		Run("purchase needs: whoever answers for the product, or made the rule, is told once why nothing is bought", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			st_id Rule = 0;
			FPurchaseWorld::Keep(World.Admin, [&](FEnv& Env)
			{ Rule = Base::Create(Env["stock.warehouse.orderpoint"], Env.Vals({{"product_id", FValue::Ref(World.Product)}, {"warehouse_id", FValue::Ref(World.Warehouse)}, {"product_min_qty", 1.0}, {"product_max_qty", 1.0}})).Id(); });
			const auto Told = [&](st_id Whom, const Server::FHeaders& Who)
			{
				st_id Task = 0;
				AsSystem([&](FEnv& Env)
				{
					Env["stock.warehouse.orderpoint"].CallDynamic("_cron_replenish");
					Env["stock.warehouse.orderpoint"].CallDynamic("_cron_replenish");
					const FRecordset Tasks = Env["stock.warehouse.orderpoint"].Browse({Rule}).Related("activity_ids");
					CHECK_EQ(Tasks.Num(), uint32_t{1});
					CHECK_EQ(Tasks[0].Related("user_id").Id(), Whom);
					CHECK(Has(std::string(Tasks[0].Get("note").AsStr()), "Nobody is known to sell Lamp"));
					Task = Tasks[0].Id();
					Env.Commit();
				});
				CHECK_EQ(On(Who, "stock.warehouse.orderpoint.activity", "call/action_feedback", FJsonDoc{{"ids", {Task}}, {"args", {""}}}).Status, 200); // and can tick it off
				AsSystem([&](FEnv& Env)
				{ CHECK(Env["stock.warehouse.orderpoint"].Browse({Rule}).Related("activity_ids").IsEmpty()); });
			};
			const auto Answers = [&](st_id Person)
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"responsible_id", FValue::Ref(Person)}}));
					Env.Commit();
				});
			};
			Told(World.Admin, World.AsAdmin);
			Answers(World.Nia);
			Told(World.Nia, World.AsBuyer);
			Answers(World.Sal); // who may open the rule and not change it
			Told(World.Admin, World.AsAdmin);
			Answers(World.Eva); // who may not open it either
			Told(World.Admin, World.AsAdmin);

			// Made by somebody who may not change it any more, with nobody else to ask: nobody is given what they cannot finish.
			AsSystem([&](FEnv& Env)
			{
				const st_id Manager = Env.Ref("stock.group_stock_manager").Id();
				const FRecordset Sal = Env["res.users"].Browse({World.Sal});
				Base::Unlink(Env["stock.warehouse.orderpoint"].Browse({Rule}));
				Base::Write(Sal, Env.Vals({{"group_ids", FValue::Ids(&Manager, 1, ST_IDS_ADD)}}));
				Env.Commit();
			});
			FPurchaseWorld::Keep(World.Sal, [&](FEnv& Env)
			{ Rule = Base::Create(Env["stock.warehouse.orderpoint"], Env.Vals({{"product_id", FValue::Ref(World.Product)}, {"warehouse_id", FValue::Ref(World.Warehouse)}, {"product_min_qty", 1.0}, {"product_max_qty", 1.0}})).Id(); });
			AsSystem([&](FEnv& Env)
			{
				const st_id Manager = Env.Ref("stock.group_stock_manager").Id();
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"group_ids", FValue::Ids(&Manager, 1, ST_IDS_REMOVE)}}));
				Env.Commit();
				Env["stock.warehouse.orderpoint"].CallDynamic("_cron_replenish");
				CHECK(Env["stock.warehouse.orderpoint"].Browse({Rule}).Related("activity_ids").IsEmpty());
			});
		});

		Run("purchase needs: a rule has sound limits, one product tracked in stock, and one rule for each", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			Limits(World, 2, 2);
			AsSystem([&](FEnv& Env)
			{
				const auto Make = [&](st_id Item, double Least, double Most)
				{
					Env.Atomic([&]
					{ Base::Create(Env["stock.warehouse.orderpoint"], Env.Vals({{"product_id", FValue::Ref(Item)}, {"warehouse_id", FValue::Ref(World.Warehouse)}, {"product_min_qty", FValue(Least)}, {"product_max_qty", FValue(Most)}})); });
				};
				CHECK_ERROR("one replenishment rule for each product", Make(World.Product, 1, 1));
				Base::Write(Env["product.product"].Browse({World.Desk}), Env.Vals({{"is_storable", false}}));
				CHECK_ERROR("Desk is not tracked in stock", Make(World.Desk, 1, 1));
				Base::Write(Env["product.product"].Browse({World.Desk}), Env.Vals({{"is_storable", true}}));
				CHECK_ERROR("cannot be less than the least", Make(World.Desk, 2, 1.9));
				CHECK_ERROR("cannot be less than nothing", Make(World.Desk, -1, 1));
			});
		});

		Run("purchase needs: a buyer sets the limits there are and orders, others see or change nothing", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			FPurchaseWorld::Charges(World.Acme, World.Product, 2);
			const st_id Rule = Limits(World, 0, 0);
			const char* const Model = "stock.warehouse.orderpoint";
			CHECK_EQ(On(World.AsBuyer, Model, "write", {{"ids", {Rule}}, {"values", {{"product_max_qty", 8}, {"product_min_qty", 3}}}}).Status, 200);
			CHECK(On(World.AsBuyer, Model, "create", {{"values", {{"product_id", World.Desk}, {"warehouse_id", World.Warehouse}}}}).Status != 200);
			CHECK(On(World.AsClerk, Model, "write", {{"ids", {Rule}}, {"values", {{"product_max_qty", 9}}}}).Status != 200);
			CHECK(On(World.AsClerk, Model, "call/action_replenish", {{"ids", {Rule}}}).Status != 200);
			CHECK_EQ(On(World.AsClerk, Model, "read", {{"ids", {Rule}}}).Status, 200);
			CHECK_EQ(On(World.AsOutsider, Model, "search", FJsonDoc::object()).Status, 404);
			CHECK_EQ(On(World.AsBuyer, Model, "call/action_replenish", {{"ids", {Rule}}}).Status, 200);
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(LinesOf(Orders(Env)).Get("product_qty").AsFloat(), 8.0); });
		});
	}

	void AppsPurchaseNeedTestsEach()
	{
		NeedTests();
		ToOrderTests();
		ReplenishTests();
	}
} // namespace

extern const FArea AppsPurchaseNeedTests;
constinit const FArea AppsPurchaseNeedTests("purchase needs", {}, AppsPurchaseNeedTestsEach);
