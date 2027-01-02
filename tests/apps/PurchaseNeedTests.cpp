// Buying what is needed: a need a rule answers by buying, deliveries made to order, the draft orders both are put on, and
// the least and the most a warehouse should have.
#include "Harness.h"
#include "PurchaseWorld.h"
#include "StockChainWorld.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "apps/StockEngineWorld.h"
#include "base/models/ir_model.h"
#include "mounting/ServersAtStart.h"
#include "purchase/Purchase.h"
#include "records/Environment.h"
#include "stock/StockMoves.h"
#include "stock/StockReplenish.h"
#include "stock/StockSteps.h"
#include "worlds/LoginWorld.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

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
	void RemoveAll(const FEnv& Env)
	{
		const FRecordset All = Orders(Env);
		All.CallDynamic("button_cancel");
		Base::Unlink(All);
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

		// Odoo's group_rfq
		Run("purchase needs: what an order waits for is asked for with that order alone, unless the vendor takes every need at once", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 2);
			AsSystem([&](FEnv& Env)
			{
				const auto DeliverFor = [&](int64_t Sale)
				{
					const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1)});
					Base::Write(Move, Env.Vals({{"procure_method", "make_to_order"}, {"origin_model", "sale.order"}, {"origin_id", Sale}, {"warehouse_id", FValue::Ref(World.Warehouse)}}));
					Move.Call(Stock::ConfirmMoves);
					return Move.Related("created_purchase_line_id").Related("order_id").Id();
				};
				const st_id First = DeliverFor(1);
				const st_id Second = DeliverFor(2);
				CHECK(First != Second);
				CHECK_EQ(DeliverFor(1), First);
				Need(World, Env, World.Product, 5); // of nobody: with neither
				Need(World, Env, World.Product, 6);
				CHECK_EQ(Orders(Env).Num(), 3U);
				CHECK_EQ(LinesOf(Orders(Env)[2]).Get("product_qty").AsFloat(), 11.0);
				Base::Write(Env["res.partner"].Browse({World.Acme}), Env.Vals({{"group_rfq", "all"}}));
				CHECK_EQ(DeliverFor(3), First);
				Need(World, Env, World.Product, 1);
				CHECK_EQ(Orders(Env).Num(), 3U);
			});
		});

		Run("purchase needs: a vendor's needs of one day, or of one week, or for one day of the week, go together", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 2);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Vendor = Env["res.partner"].Browse({World.Acme});
				// 4 March 2040 is a Sunday
				const auto NeedOn = [&](int Day, int Hour)
				{
					const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Shelf, 0, 1, 0, World.Product)});
					Base::Write(Move, Env.Vals({{"warehouse_id", FValue::Ref(World.Warehouse)}, {"date", FValue(FDatetimeValue::Of(2040, 3, Day).AddSeconds(Hour * 3600.0))}}));
					Move.Call(Stock::FulfilNeeds);
					return Orders(Env).Num();
				};
				Base::Write(Vendor, Env.Vals({{"group_rfq", "day"}}));
				CHECK_EQ(NeedOn(6, 23), 1U);
				CHECK_EQ(NeedOn(6, 0), 1U);
				CHECK_EQ(NeedOn(7, 0), 2U);
				CHECK_EQ(NeedOn(5, 23), 3U);
				RemoveAll(Env);
				Base::Write(Vendor, Env.Vals({{"group_rfq", "week"}}));
				CHECK_EQ(NeedOn(7, 12), 1U);
				CHECK_EQ(NeedOn(4, 0), 1U);
				CHECK_EQ(NeedOn(10, 23), 1U);
				CHECK_EQ(NeedOn(11, 0), 2U);
				CHECK_EQ(NeedOn(3, 23), 3U);
				RemoveAll(Env);
				Base::Write(Vendor, Env.Vals({{"group_on", "5"}})); // comes on Fridays
				CHECK_EQ(NeedOn(7, 12), 1U);
				CHECK_EQ(Orders(Env).Get("date_planned").AsDatetime().Micros, FDatetimeValue::Of(2040, 3, 9).AddSeconds(12 * 3600.0).Micros);
				CHECK_EQ(NeedOn(9, 0), 1U);
				CHECK_EQ(NeedOn(10, 0), 2U); // the Friday after
				CHECK_EQ(NeedOn(3, 0), 2U);
				Base::Write(Vendor, Env.Vals({{"group_on", "7"}}));
				CHECK_EQ(NeedOn(4, 5), 3U);
				CHECK_EQ(Orders(Env)[2].Get("date_planned").AsDatetime().Micros, FDatetimeValue::Of(2040, 3, 4).AddSeconds(5 * 3600.0).Micros);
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
				Env["stock.warehouse.orderpoint"].Browse({Rule}).Call(Stock::Replenish);
				CHECK_EQ(LinesOf(Orders(Env)).Get("product_qty").AsFloat(), 14.0);
				Env["stock.warehouse.orderpoint"].Browse({Rule}).Call(Stock::Replenish);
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
				Low.Call(Stock::Replenish);
				const FRecordset Line = LinesOf(Orders(Env));
				CHECK_EQ(Line.Get("product_qty").AsFloat(), 14.0);
				CHECK(Line.Get("date_planned").AsDatetime() > Now().AddDays(3.9));
				CHECK_EQ(std::string(Orders(Env).Get("origin").AsStr()), std::string(Low.Get("name").AsStr()));
				const FRecordset Again = Env["stock.warehouse.orderpoint"].Browse({Rule});
				Again.Call(Stock::Replenish);
				CHECK_EQ(Line.Get("product_qty").AsFloat(), 14.0);
				Orders(Env).Call(Purchase::ConfirmOrder);
				Again.Call(Stock::Replenish);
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
						Env["stock.warehouse.orderpoint"].Browse({Rule}).Call(Stock::Replenish);
						CHECK_EQ(Orders(Env).Num(), uint32_t{1});
						CHECK_EQ(LinesOf(Orders(Env)).Get("product_qty").AsFloat(), 20.0);
						CHECK_EQ(Env["stock.warehouse.orderpoint"].Browse({Rule}).Get("qty_forecast").AsFloat(), 20.0);
					};
					Look();
					Orders(Env).Call(Purchase::ConfirmOrder);
					Look();
					for (FRecordset Open = Base::Search(Env["stock.picking"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "assigned"}}); !Open.IsEmpty(); Open = Base::Search(Env["stock.picking"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "assigned"}}))
					{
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

		// Odoo's test_multi_locations_and_reordering_rule
		Run("purchase needs: a rule for one shelf counts that shelf alone, and what it orders is brought there, in one step or two", []
		{
			for (const char* const Steps : {"one_step", "two_steps"})
			{
				const FPurchaseWorld World;
				KeepsStock(World);
				FPurchaseWorld::Charges(World.Acme, World.Product, 2);
				World.Receive(10);
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Env["stock.warehouse"].Browse({World.Warehouse}), Env.Vals({{"reception_steps", Steps}}));
					const st_id Rack = World.MakePlace(Env, "Rack");
					const auto Make = [&](st_id Place)
					{ return Base::Create(Env["stock.warehouse.orderpoint"], Env.Vals({{"product_id", FValue::Ref(World.Product)}, {"location_id", FValue::Ref(Place)}, {"product_min_qty", 2.0}, {"product_max_qty", 5.0}})); };
					const FRecordset OfStock = Make(World.Shelf);
					const FRecordset OfRack = Make(Rack);
					CHECK_EQ(OfRack.Related("warehouse_id").Id(), World.Warehouse);
					CHECK_ERROR("one replenishment rule for each product", Env.Atomic([&]
					{ Make(Rack); }));
					CHECK_ERROR("a place in its warehouse's stock", Env.Atomic([&]
					{ Make(World.Output); }));
					CHECK_EQ(OfStock.Get("qty_to_order").AsFloat(), 0.0);
					CHECK_EQ(OfRack.Get("qty_to_order").AsFloat(), 5.0);
					OfRack.CallDynamic("_cron_replenish");
					CHECK_EQ(LinesOf(Orders(Env)).Get("product_qty").AsFloat(), 5.0);
					CHECK_EQ(OfRack.Get("qty_forecast").AsFloat(), 5.0); // asked for
					CHECK_EQ(OfStock.Get("qty_forecast").AsFloat(), 15.0);
					Orders(Env).Call(Purchase::ConfirmOrder);
					CHECK_EQ(OfRack.Get("qty_forecast").AsFloat(), 5.0); // on its way
					const FDomain Coming{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Product)}, {.Field = "state", .OperatorCode = ST_NE, .Value = "done"}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}};
					for (FRecordset Next = Base::Search(Env["stock.move"], Coming); !Next.IsEmpty(); Next = Base::Search(Env["stock.move"], Coming))
					{
						CHECK_EQ(Next.Num(), 1U);
						Base::Write(Next, Env.Vals({{"picked", true}}));
						Next.Call(Stock::FinishMoves, false);
					}
					CHECK_EQ(FPurchaseWorld::OnShelf(Env, Rack, World.Product).first, 5.0);
					CHECK_EQ(FPurchaseWorld::OnShelf(Env, World.Shelf, World.Product).first, 10.0);
					OfRack.CallDynamic("_cron_replenish");
					CHECK_EQ(Orders(Env).Num(), 1U);
				});
			}
		});

		Run("purchase needs: a rule is for the whole stock until a place is named, and needs of two places are two lines", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			FPurchaseWorld::Charges(World.Acme, World.Product, 2);
			const st_id FarShelf = StockChainWorld::FChainWorld::MakeOtherWarehouse();
			const st_id Id = Limits(World, 2, 5);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Rule = Env["stock.warehouse.orderpoint"].Browse({Id});
				CHECK_EQ(Rule.Related("location_id").Id(), World.Shelf);
				const st_id Rack = World.MakePlace(Env, "Rack");
				Base::Create(Env["stock.warehouse.orderpoint"], Env.Vals({{"product_id", FValue::Ref(World.Product)}, {"location_id", FValue::Ref(Rack)}, {"product_min_qty", 1.0}, {"product_max_qty", 1.0}}));
				Rule.CallDynamic("_cron_replenish");
				CHECK_EQ(LinesOf(Orders(Env)).Num(), 2U);
				Base::Write(Rule, Env.Vals({{"warehouse_id", Env["stock.location"].Browse({FarShelf}).Get("warehouse_id")}}));
				CHECK_EQ(Rule.Related("location_id").Id(), FarShelf);
			});
		});

		// Odoo's replenish_location
		Run("purchase needs: the list shows what runs short on a shelf that says so, though the warehouse has enough", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			FPurchaseWorld::Charges(World.Acme, World.Product, 2);
			World.Receive(10);
			AsSystem([&](FEnv& Env)
			{
				const st_id Rack = World.MakePlace(Env, "Rack");
				Env["stock.move"].Browse({World.MakeMove(Env, Rack, World.Customers, 0, 3)}).Call(Stock::ConfirmMoves);
				const auto Listed = [&]
				{
					Env["stock.warehouse.orderpoint"].CallDynamic("action_open_orderpoints");
					return Base::Search(Env["stock.warehouse.orderpoint"], FDomain());
				};
				CHECK(Listed().IsEmpty());
				Base::Write(Env["stock.location"].Browse({Rack}), Env.Vals({{"replenish_location", true}}));
				CHECK_EQ(Listed().Related("location_id").Id(), Rack);
				CHECK_EQ(Listed().Get("qty_to_order").AsFloat(), 3.0);
				Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, Rack, World.Receipts, 4)}).Call(Stock::FinishMoves, false);
				CHECK(Listed().IsEmpty());
			});
		});

		// Odoo's test_replenish_report_1 and test_orderpoint_replenishment_view
		Run("purchase needs: the list shows what runs short without a rule, until it is ordered, and once", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			FPurchaseWorld::Charges(World.Acme, World.Product, 2);
			World.Receive(10);
			const auto Send = [&](double Quantity)
			{
				AsSystem([&](FEnv& Env)
				{
					Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, Quantity)}).Call(Stock::ConfirmMoves);
					Env.Commit();
				});
			};
			const auto Open = [](const auto& Who)
			{ return On(Who, "stock.warehouse.orderpoint", "call/action_open_orderpoints", FJsonDoc{{"ids", FJsonDoc::array()}, {"args", FJsonDoc::array()}}).Status; };
			const auto Shown = [&]
			{
				std::string All;
				CHECK_EQ(Open(World.AsBuyer), 200);
				AsSystem([&](FEnv& Env)
				{
					const FContextScope Archived = Env.WithContext({{"active_test", false}});
					for (const FRecordset&& Rule : Base::Search(Env["stock.warehouse.orderpoint"], FDomain()))
					{
						All += std::string(Rule.Get("trigger").AsStr()) + " " + std::to_string(std::lround(Rule.Get("qty_to_order").AsFloat())) + ";";
					}
				});
				return All;
			};
			Send(10);
			CHECK_EQ(Shown(), ""); // all of it leaves, and nothing is short
			Send(4);
			CHECK(Open(World.AsOutsider) >= 400);
			CHECK_EQ(Shown(), "manual 4;");
			CHECK_EQ(Shown(), "manual 4;"); // looked at twice, made once
			AsSystem([&](FEnv& Env)
			{
				Env["stock.warehouse.orderpoint"].Browse(Base::Search(Env["stock.warehouse.orderpoint"], FDomain()).Ids()).Call(Stock::Replenish);
				CHECK_EQ(LinesOf(Orders(Env)).Get("product_qty").AsFloat(), 4.0);
				Env.Commit();
			});
			CHECK_EQ(Shown(), ""); // asked for: the rule made for it goes
			const st_id Own = Limits(World, 0, 0, "manual");
			Send(3);
			CHECK_EQ(Shown(), "manual 3;"); // a person's own rule is shown, and stays
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["stock.warehouse.orderpoint"].Browse({Own}), Env.Vals({{"active", false}}));
				Env.Commit();
			});
			CHECK_EQ(Shown(), "manual 3;"); // put away: no other is made in its place
			World.Receive(7);
			CHECK_EQ(Shown(), "manual 0;");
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

		Run("purchase needs: a rule buys from the vendor it names, while they are in use, and in whole ones of its multiple", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			FPurchaseWorld::Charges(World.Acme, World.Product, 2);
			const st_id Dear = FPurchaseWorld::Charges(World.Bolt, World.Product, 30, {{"uom_id", FValue::Ref(World.Dozens)}, {"delay", 9}});
			const st_id OfDesk = FPurchaseWorld::Charges(World.Bolt, World.Desk, 3);
			const st_id Id = Limits(World, 5, 13);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Rule = Env["stock.warehouse.orderpoint"].Browse({Id});
				const auto Orders13 = [&]
				{ return std::pair(Rule.Related("vendor_id").Id(), Rule.Get("qty_to_order").AsFloat()); };
				CHECK(Orders13() == std::pair(World.Acme, 13.0)); // sold by the unit
				Base::Write(Rule, Env.Vals({{"supplier_id", FValue::Ref(Dear)}}));
				CHECK(Orders13() == std::pair(World.Bolt, 24.0)); // two dozens: past the most, as in Odoo
				Base::Write(Rule, Env.Vals({{"replenishment_uom_id", FValue::Ref(World.Units)}}));
				CHECK(Orders13() == std::pair(World.Bolt, 13.0));
				Base::Write(Rule, Env.Vals({{"product_max_qty", 12.0}, {"replenishment_uom_id", FValue::Ref(World.Dozens)}}));
				CHECK(Orders13() == std::pair(World.Bolt, 12.0)); // a whole dozen already
				Base::Write(Env["res.partner"].Browse({World.Bolt}), Env.Vals({{"active", false}}));
				CHECK_EQ(Rule.Related("vendor_id").Id(), World.Acme);
				Base::Write(Env["res.partner"].Browse({World.Bolt}), Env.Vals({{"active", true}}));
				CHECK_ERROR("for another product", Env.Atomic([&]
				{ Base::Write(Rule, Env.Vals({{"supplier_id", FValue::Ref(OfDesk)}})); }));

				CHECK_ERROR("does not convert", Env.Atomic([&]
				{ Base::Write(Rule, Env.Vals({{"replenishment_uom_id", FValue::Ref(Env.Ref("stock.uom_kg").Id())}})); }));
				Rule.Call(Stock::Replenish);
				CHECK_EQ(Orders(Env).Num(), 1U);
				CHECK_EQ(Orders(Env).Related("partner_id").Id(), World.Bolt);
				CHECK_EQ(LinesOf(Orders(Env)).Get("product_qty").AsFloat() * (LinesOf(Orders(Env)).Related("uom_id").Id() == World.Dozens ? 12.0 : 1.0), 12.0);
				CHECK_EQ(Rule.Get("qty_to_order").AsFloat(), 0.0);
				Rule.Call(Stock::Replenish);
				CHECK_EQ(Orders(Env).Num(), 1U);
			});
		});

		// Odoo's test_purchase_delay
		Run("purchase needs: what a rule orders is due once the days to purchase are over, and comes the vendor's days later", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			FPurchaseWorld::Charges(World.Acme, World.Product, 2, {{"delay", 3}});
			const st_id Id = Limits(World, 5, 10, "manual");
			AsSystem([&](FEnv& Env)
			{
				Env.SetSetting("days_to_purchase", 5.0);
				Env["stock.warehouse.orderpoint"].Browse({Id}).Call(Stock::Replenish);
				const auto IsIn = [&](const char* Field, double Days)
				{
					const FDatetimeValue Day = Orders(Env).Get(Field).AsDatetime();
					return Day > Now().AddDays(Days - 0.1) && Day < Now().AddDays(Days + 0.1);
				};
				CHECK(IsIn("date_order", 5));
				CHECK(IsIn("date_planned", 8));
			});
		});

		// Odoo's test_reordering_rule_horizon_days
		Run("purchase needs: a rule looks ahead as many days as the company says, beyond the vendor's own", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			FPurchaseWorld::Charges(World.Acme, World.Product, 2, {{"delay", 3}});
			const st_id Id = Limits(World, 0, 0, "manual");
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 5)});
				Base::Write(Move, Env.Vals({{"date", FValue(Now().AddDays(10))}}));
				Move.Call(Stock::ConfirmMoves);
				const auto Orders5 = [&](double Days)
				{
					Env.SetSetting("horizon_days", Days);
					const FRecordset Rule = Env["stock.warehouse.orderpoint"].Browse({Id});
					Base::Write(Rule, Env.Vals({{"product_max_qty", Rule.Get("product_max_qty")}, {"product_min_qty", 0.0}})); // worked out again
					return Rule.Get("qty_to_order").AsFloat();
				};
				CHECK_EQ(Orders5(365), 5.0);
				CHECK_EQ(Orders5(6), 0.0);
				CHECK_EQ(Orders5(8), 5.0);
				CHECK_EQ(Orders5(-20), 0.0); // less than nothing counts as nothing
			});
		});

		// Odoo's test_orderpoint_deadline_date and test_reordering_rule_triggered_two_times
		Run("purchase needs: a rule says by which day to order, as long before the goods run short as they take to come", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			World.Receive(20);
			const st_id Id = Limits(World, 10, 10, "manual");
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Rule = Env["stock.warehouse.orderpoint"].Browse({Id});
				const auto Planned = [&](st_id From, st_id To, double Quantity, double Days)
				{
					const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, From, To, 0, Quantity)});
					Base::Write(Move, Env.Vals({{"date", FValue(Now().AddDays(Days))}}));
					Move.Call(Stock::ConfirmMoves);
					return Move;
				};
				const auto IsIn = [&](int64_t Days)
				{ return !Rule.Get("deadline_date").IsNull() && Rule.Get("deadline_date").AsDate() == Today() + Days; };
				CHECK(Rule.Get("deadline_date").IsNull());
				std::ignore = Planned(World.Shelf, World.Customers, 10, 25);
				CHECK(Rule.Get("deadline_date").IsNull()); // ten are left, which is the least
				const FRecordset Second = Planned(World.Shelf, World.Customers, 5, 35);
				CHECK(IsIn(35));
				const FRecordset Coming = Planned(World.Vendors, World.Shelf, 5, 35);
				CHECK(Rule.Get("deadline_date").IsNull()); // what comes the same day makes up for it
				Base::Write(Coming, Env.Vals({{"date", FValue(Now().AddDays(36))}}));
				CHECK(IsIn(35));
				Env.SetSetting("horizon_days", 35.0);
				Base::Write(Rule, Env.Vals({{"product_min_qty", 9.0}})); // worked out again
				CHECK(Rule.Get("deadline_date").IsNull());
				Env.SetSetting("horizon_days", 36.0);
				Base::Write(Rule, Env.Vals({{"product_min_qty", 10.0}}));
				CHECK(IsIn(35));
				Base::Write(Second, Env.Vals({{"date", FValue(Now().AddDays(-2))}})); // late: it goes any moment
				CHECK(IsIn(25));
				Base::Write(Rule, Env.Vals({{"product_min_qty", 16.0}, {"product_max_qty", 16.0}}));
				CHECK(IsIn(-2));
				Base::Write(Rule, Env.Vals({{"product_max_qty", 21.0}, {"product_min_qty", 21.0}}));
				CHECK(IsIn(0)); // less is there already
			});
		});

		Run("purchase needs: the day to order by goes by the vendor's days and by those the company takes", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			FPurchaseWorld::Charges(World.Acme, World.Product, 2, {{"delay", 3}});
			const st_id Id = Limits(World, 0, 0, "manual");
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Rule = Env["stock.warehouse.orderpoint"].Browse({Id});
				const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 1)});
				Move.Call(Stock::ConfirmMoves);
				CHECK(Rule.Get("deadline_date").AsDate() == Today() - 3);
				Base::Write(Move, Env.Vals({{"date", FValue(Now().AddDays(4))}}));
				CHECK(Rule.Get("deadline_date").AsDate() == Today() + 1);
				Env.SetSetting("days_to_purchase", 2.0);
				Base::Write(Move, Env.Vals({{"date", FValue(Now().AddDays(5))}}));
				CHECK(Rule.Get("deadline_date").AsDate() == Today());
			});
		});

		// Odoo's test_reordering_rule_2 of routes: what the rule says goes before the product's own
		Run("purchase needs: a rule with a route of its own has the goods brought by it, and names no vendor then", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			FPurchaseWorld::Charges(World.Acme, World.Product, 2);
			const st_id FarShelf = StockChainWorld::FChainWorld::MakeOtherWarehouse();
			World.Receive(20, 0, FarShelf);
			const st_id Id = Limits(World, 5, 8, "manual");
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Hub = Env["stock.warehouse"].Browse({World.Warehouse});
				const st_id Far = Env["stock.location"].Browse({FarShelf}).Related("warehouse_id").Id();
				Base::Write(Hub, Env.Vals({{"resupply_wh_ids", FValue::Ids(&Far, 1)}}));
				const FRecordset Rule = Env["stock.warehouse.orderpoint"].Browse({Id});
				CHECK_EQ(Rule.Related("vendor_id").Id(), World.Acme);
				Base::Write(Rule, Env.Vals({{"route_id", FValue::Ref(Hub.Related("resupply_route_ids").Id())}}));
				CHECK(Rule.Related("vendor_id").IsEmpty());
				Rule.Call(Stock::Replenish);
				CHECK(Orders(Env).IsEmpty());
				CHECK_EQ(FPurchaseWorld::OnShelf(Env, FarShelf, World.Product).second, 8.0); // held there for this warehouse
				CHECK_EQ(Rule.Get("qty_to_order").AsFloat(), 0.0);
				Base::Write(Rule, Env.Vals({{"route_id", FValue()}, {"product_max_qty", 9.0}}));
				Rule.Call(Stock::Replenish);
				CHECK_EQ(LinesOf(Orders(Env)).Get("product_qty").AsFloat(), 1.0); // bought again
			});
		});

		Run("purchase needs: a person types how many a manual rule orders, once; an automatic one orders what it finds", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			FPurchaseWorld::Charges(World.Acme, World.Product, 2);
			const st_id Id = Limits(World, 5, 10, "manual");
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Rule = Env["stock.warehouse.orderpoint"].Browse({Id});
				const auto Type = [&](double Quantity)
				{
					Base::Write(Rule, Env.Vals({{"qty_to_order", FValue(Quantity)}}));
					return Rule.Get("qty_to_order_manual").AsFloat();
				};
				CHECK_EQ(Type(10), 0.0); // as the rule has it
				CHECK_EQ(Type(3), 3.0);
				CHECK_EQ(Rule.Get("qty_to_order").AsFloat(), 3.0);
				CHECK_ERROR("Less than nothing", Env.Atomic([&]
				{ Type(-1); }));
				Rule.Call(Stock::Replenish);
				CHECK_EQ(LinesOf(Orders(Env)).Get("product_qty").AsFloat(), 3.0);
				CHECK_EQ(Rule.Get("qty_to_order").AsFloat(), 7.0); // the three are forecasted now, still less than the least
				Rule.Call(Stock::Replenish);
				CHECK_EQ(LinesOf(Orders(Env)).Get("product_qty").AsFloat(), 10.0);
				CHECK_EQ(Type(4), 4.0); // also where nothing is missing
				Base::Write(Rule, Env.Vals({{"trigger", "auto"}}));
				CHECK_EQ(Rule.Get("qty_to_order").AsFloat(), 0.0);
				CHECK_EQ(Type(4), 0.0);
				Env["stock.warehouse.orderpoint"].CallDynamic("_cron_replenish");
				CHECK_EQ(LinesOf(Orders(Env)).Get("product_qty").AsFloat(), 10.0);
			});
		});

		Run("purchase needs: a manual rule is snoozed for a day, a week, a month or until a day; an automatic one is not", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			const st_id Manual = Limits(World, 5, 10, "manual");
			const FRemote Opened = On(World.AsBuyer, "stock.warehouse.orderpoint", "call/open_snooze", FJsonDoc{{"ids", {Manual}}, {"args", FJsonDoc::array()}});
			CHECK_EQ(Opened.Status, 200);
			st_id Window = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Question = Base::Search(Env["stock.orderpoint.snooze"], FDomain());
				Window = Question.Id();
				CHECK_EQ(Question.Related("orderpoint_ids").Id(), Manual);
				const auto Chosen = [&](const char* For)
				{
					Base::Write(Question, Env.Vals({{"predefined_date", For}, {"snoozed_until", FValue(FDateValue::Of(2040, 1, 1))}}));
					Question.CallDynamic("_onchange_predefined_date");
					return Question.Get("snoozed_until").AsDate();
				};
				const FDateValue Today = FDateValue::Today();
				CHECK_EQ((Chosen("day") - Today), 1);
				CHECK_EQ((Chosen("week") - Today), 7);
				const FDateValue Later = Chosen("month");
				CHECK((Later.Year() * 12) + Later.Month() == (Today.Year() * 12) + Today.Month() + 1);
				CHECK(Later.Day() == Today.Day() || (Later + 1).Day() == 1);
				CHECK_EQ(Chosen("custom").ToString(), "2040-01-01");
				Env.Commit();
			});
			CHECK(On(World.AsOutsider, "stock.orderpoint.snooze", "call/action_snooze", FJsonDoc{{"ids", {Window}}, {"args", FJsonDoc::array()}}).Status >= 400);
			CHECK_EQ(On(World.AsBuyer, "stock.orderpoint.snooze", "call/action_snooze", FJsonDoc{{"ids", {Window}}, {"args", FJsonDoc::array()}}).Status, 200);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Rule = Env["stock.warehouse.orderpoint"].Browse({Manual});
				CHECK_EQ(Rule.Get("snoozed_until").AsDate().ToString(), "2040-01-01");
				CHECK_ERROR("Only a manual rule can be snoozed", Env.Atomic([&]
				{ Base::Write(Rule, Env.Vals({{"trigger", "auto"}})); }));
				Base::Write(Rule, Env.Vals({{"trigger", "auto"}, {"snoozed_until", FValue()}}));
				const FRecordset Question = Env["stock.orderpoint.snooze"].Browse({Window});
				CHECK_ERROR("Only a manual rule can be snoozed", Env.Atomic([&]
				{ Question.CallDynamic("action_snooze"); }));
				Base::Write(Question, Env.Vals({{"snoozed_until", FValue()}}));
				CHECK_ERROR("Say until which day", Question.CallDynamic("action_snooze"));
			});
		});

		// Odoo's test_replenish_wizard.py
		Run("purchase needs: Replenish on a product orders so much of it now, from the vendor named there, by its rule, or first", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			FPurchaseWorld::Charges(World.Acme, World.Product, 2, {{"delay", 10}});
			const st_id OfBolt = FPurchaseWorld::Charges(World.Bolt, World.Product, 3, {{"delay", 4}});
			const st_id OfDesk = FPurchaseWorld::Charges(World.Bolt, World.Desk, 3);
			const st_id Rule = Limits(World, 0, 0, "manual");
			const auto Launch = [&](const Server::FHeaders& Who, FJsonDoc Values)
			{
				Values["product_id"] = World.Product;
				Values["warehouse_id"] = World.Warehouse;
				FRemote Made = On(Who, "product.replenish", "create", FJsonDoc{{"values", Values}});
				if (Made.Status == 200)
				{
					Made = On(Who, "product.replenish", "call/launch_replenishment", FJsonDoc{{"ids", {Made.Body.at("id")}}, {"args", FJsonDoc::array()}});
				}
				return Made;
			};
			const FRemote First = Launch(World.AsBuyer, {{"quantity", 42}});
			CHECK_EQ(First.Status, 200);
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Orders(Env).Num(), 1U);
				CHECK_EQ(Orders(Env).Related("partner_id").Id(), World.Acme);
				CHECK_EQ(LinesOf(Orders(Env)).Get("product_qty").AsFloat(), 42.0);
				CHECK_EQ(std::string(Orders(Env).Get("origin").AsStr()), "Manual Replenishment");
				CHECK_EQ(First.Body.at("result").at("res_model").get<std::string>(), "purchase.order");
				CHECK_EQ(First.Body.at("result").at("res_id").get<st_id>(), Orders(Env).Id());
			});
			CHECK_EQ(Launch(World.AsBuyer, {{"quantity", 1}, {"supplier_id", OfBolt}}).Status, 200);
			CHECK_EQ(Launch(World.AsBuyer, {{"quantity", 0}}).Status, 422);
			CHECK(Launch(World.AsOutsider, {{"quantity", 1}}).Status >= 400);
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Orders(Env).Num(), 2U);
				CHECK_EQ(Orders(Env)[1].Related("partner_id").Id(), World.Bolt);
				Base::Write(Env["stock.warehouse.orderpoint"].Browse({Rule}), Env.Vals({{"supplier_id", FValue::Ref(OfBolt)}}));
				Env.Commit();
			});
			CHECK_EQ(Launch(World.AsBuyer, {{"quantity", 5}}).Status, 200);                          // whom the rule names
			CHECK_EQ(Launch(World.AsBuyer, {{"quantity", 7}, {"supplier_id", OfDesk}}).Status, 200); // a price of something else counts for nothing
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Orders(Env).Num(), 2U);
				CHECK_EQ(LinesOf(Orders(Env)[1]).Get("product_qty").AsFloat(), 13.0);
				// what the window begins with: what is missing, and the day the vendor can bring it
				const FRecordset Window = Base::Create(Env["product.replenish"], Env.Vals({{"product_id", FValue::Ref(World.Product)}, {"warehouse_id", FValue::Ref(World.Warehouse)}, {"supplier_id", FValue::Ref(OfBolt)}}));
				Window.CallDynamic("_onchange_goods");
				CHECK_EQ(Window.Get("forecasted_quantity").AsFloat(), 55.0); // asked for already
				CHECK_EQ(Window.Get("quantity").AsFloat(), 1.0);
				CHECK_EQ(Window.Related("uom_id").Id(), World.Units);
				Window.CallDynamic("_onchange_vendor");
				CHECK(Window.Get("date_planned").AsDatetime() > Now().AddDays(3.9));
				CHECK(Window.Get("date_planned").AsDatetime() < Now().AddDays(4.1));
				World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 60);
				Base::Search(Env["stock.move"], FDomain()).Call(Stock::ConfirmMoves);
				Window.CallDynamic("_onchange_goods");
				CHECK_EQ(Window.Get("quantity").AsFloat(), 5.0);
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

		Run("purchase needs: a manual rule that is automated orders now what was typed, and by itself from then on", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			FPurchaseWorld::Charges(World.Acme, World.Product, 2);
			const st_id Rule = Limits(World, 2, 5, "manual");
			const char* const Model = "stock.warehouse.orderpoint";
			CHECK_EQ(On(World.AsBuyer, Model, "write", {{"ids", {Rule}}, {"values", {{"qty_to_order", 7}, {"snoozed_until", (FDateValue::Today() + 3).ToString()}}}}).Status, 200);
			CHECK(On(World.AsClerk, Model, "call/action_replenish_auto", {{"ids", {Rule}}}).Status != 200);
			CHECK_EQ(On(World.AsBuyer, Model, "call/action_replenish_auto", {{"ids", {Rule}}}).Status, 200);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Kept = Env[Model].Browse({Rule});
				CHECK(Kept.Get("trigger").AsStr() == "auto" && Kept.Get("snoozed_until").IsNull());
				CHECK_EQ(LinesOf(Orders(Env)).Get("product_qty").AsFloat(), 7.0);
				RemoveAll(Env);
				Kept.CallDynamic("_cron_replenish");
			});
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(LinesOf(Orders(Env)).Get("product_qty").AsFloat(), 5.0); });
		});

		Run("purchase needs: a product's form leads to its reordering rules, counted", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			Limits(World, 1, 5);
			const auto Rules = [&](const Server::FHeaders& Who, st_id Product)
			{ return On(Who, "product.product", "linked_counts", FJsonDoc{{"id", Product}, {"links", {"stock.warehouse.orderpoint.product_id"}}}).Body["counts"]["stock.warehouse.orderpoint.product_id"]["count"]; };
			CHECK_EQ(Rules(World.AsBuyer, World.Product), FJsonDoc(1));
			CHECK_EQ(Rules(World.AsBuyer, World.Desk), FJsonDoc(0));
			CHECK(Has(FPurchaseWorld::Screen(World.AsBuyer, "product.product", "form"), "stock.warehouse.orderpoint.product_id"));
			for (const char* Kind : {"list", "form"}) // and they use the rules as Inventory's managers do
			{
				for (const char* Button : {"name=\"action_replenish\"", "name=\"action_replenish_auto\"", "name=\"open_snooze\""})
				{
					CHECK(Has(FPurchaseWorld::Screen(World.AsBuyer, "stock.warehouse.orderpoint", Kind), Button));
				}
			}
			CHECK(Has(FPurchaseWorld::Screen(World.AsBuyer, "stock.warehouse.orderpoint", "form"), "action_replenishment_info"));
		});
	}

	// The rules, their numbers and their screens were Purchase's until version 1.4 of both apps.
	// The database as the version before left it, whose Purchase had the reordering rules: the ids that were Purchase's then, the
	// record rule as well, and the older versions.
	void BeforeTheMove(const FEnv& Env)
	{
		const FRecordset Ids = Env["ir.model.data"];
		Base::Unlink(Base::Search(Ids, FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = "stock"}, {.Field = "name", .OperatorCode = ST_EQ, .Value = "model_stock_warehouse_orderpoint"}}));
		for (const char* const Name : {"stock_warehouse_orderpoint_company_rule", "seq_orderpoint", "ir_cron_replenish", "view_orderpoint_list", "menu_stock_replenish"})
		{
			Base::Write(Base::Search(Ids, FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = "stock"}, {.Field = "name", .OperatorCode = ST_EQ, .Value = Name}}), Env.Vals({{"module", "purchase"}}));
		}
		Base::Write(Base::Search(Env["ir.module.module"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "stock"}} || FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "purchase"}}), Env.Vals({{"latest_version", "1.0"}}));
	}

	void MovedTests()
	{
		Run("purchase needs: the update that gives the rules to Inventory hides none of them from anybody (1121)", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			const st_id Rule = Limits(World, 5, 8, "manual");
			AsSystem([](FEnv& Env)
			{
				BeforeTheMove(Env);
				Base::Write(Env.Ref("base.group_user"), Env.Vals({{"rule_groups", FValue::Link(Env.Ref("purchase.stock_warehouse_orderpoint_company_rule"))}}));
				Env.Commit();
			});
			std::string Why;
			CHECK(Host::Upgrade({"stock", "purchase"}, Why));
			CHECK_EQ(Why, std::string());
			AsSystem([&](FEnv& Env)
			{
				CHECK(Env.Ref("purchase.stock_warehouse_orderpoint_company_rule", false).IsEmpty());
				CHECK_EQ(Base::SearchCount(Env["ir.rule"], FDomain{{.Field = "model_id.model", .OperatorCode = ST_EQ, .Value = "stock.warehouse.orderpoint"}}), 1);
				const std::vector<st_id> On = Env.Ref("base.group_user").Related("rule_groups").Ids();
				CHECK(std::ranges::find(On, Env.Ref("stock.stock_warehouse_orderpoint_company_rule").Id()) != On.end());
				Core::WorkAsUser(*Core::Owner(Env.Raw()), Env.Ref("base.user_admin").Id(), [&](Core::FEnv& Theirs)
				{ CHECK_EQ(Base::Search(FEnv(&Theirs.Abi)["stock.warehouse.orderpoint"], FDomain()).Ids(), std::vector<st_id>{Rule}); });
			});
		});

		Run("purchase needs: the update opens a database whose Purchase is switched off, and what moves to Inventory is there once", []
		{
			const std::string Storage = Reopenable("purchaseoff");
			std::string Why;
			CHECK_EQ(Reopen(Storage), std::string());
			CHECK(Install({"purchase"}, &Why));
			st_id List = 0;
			AsSystem([&](FEnv& Env)
			{
				BeforeTheMove(Env);
				List = Env.Ref("purchase.view_orderpoint_list").Id();
				Env.Commit();
			});
			CHECK(Host::Close(Why));
			FStrings Changed;
			CHECK(Host::ChooseForApp(Storage, "purchase", "off", Changed, Why));
			CHECK_EQ(Reopen(Storage), std::string());
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Env.Ref("stock.view_orderpoint_list").Id(), List);
				CHECK_EQ(Base::SearchCount(Env["ir.model.data"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "stock_warehouse_orderpoint_company_rule"}}), 1); // Purchase's rule has gone on as Inventory's
				CHECK_EQ(Base::SearchCount(Env["ir.sequence"], FDomain{{.Field = "code", .OperatorCode = ST_EQ, .Value = "stock.orderpoint"}}), 1);
				CHECK_EQ(Base::SearchCount(Env["ir.model"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = "stock.warehouse.orderpoint"}}), 1);
			});
			CHECK(Host::Close(Why));
			CHECK(Host::ChooseForApp(Storage, "purchase", "on", Changed, Why));
			CHECK_EQ(Reopen(Storage), std::string());
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Base::SearchCount(Env["ir.sequence"], FDomain{{.Field = "code", .OperatorCode = ST_EQ, .Value = "stock.orderpoint"}}), 1);
				CHECK(Env.Ref("purchase.stock_warehouse_orderpoint_company_rule", false).IsEmpty());
			});
		});

		Run("purchase needs: the update that gives the rules to Inventory keeps every rule, number, screen and job there is", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			FPurchaseWorld::Charges(World.Acme, World.Product, 2);
			const st_id Rule = Limits(World, 5, 8, "manual");
			const std::vector<std::string> Moved{"seq_orderpoint", "ir_cron_replenish", "view_orderpoint_search", "view_orderpoint_list", "view_orderpoint_form", "action_orderpoints", "action_server_open_orderpoints", "menu_stock_replenish"};
			std::vector<st_id> Before;
			const auto BuyRules = [&](const FEnv& Env, st_id House)
			{ return Base::Search(Env["stock.rule"], FDomain{{.Field = "route_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Env.Ref("purchase.route_warehouse0_buy").Id())}, {.Field = "warehouse_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(House)}}.WithArchived()); };
			st_id Far = 0;
			const st_id FarShelf = StockChainWorld::FChainWorld::MakeOtherWarehouse();
			AsSystem([&](FEnv& Env)
			{
				// What people made of the ways to buy.
				Far = Env["stock.location"].Browse({FarShelf}).Related("warehouse_id").Id();
				CHECK_EQ(BuyRules(Env, Far).Num(), 1U);
				Base::Unlink(BuyRules(Env, Far));
				Base::Write(BuyRules(Env, World.Warehouse), Env.Vals({{"procure_method", "make_to_order"}}));
				for (const std::string& Name : Moved) // as they were before
				{
					Before.push_back(Env.Ref("stock." + Name).Id());
					const FRecordset Row = Base::Search(Env["ir.model.data"], FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = "stock"}, {.Field = "name", .OperatorCode = ST_EQ, .Value = Name}});
					Base::Write(Row, Env.Vals({{"module", "purchase"}}));
				}
				Base::Write(Base::Search(Env["ir.module.module"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "stock"}} || FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "purchase"}}), Env.Vals({{"latest_version", "1.3"}}));
				Env.Commit();
			});
			std::string Why;
			CHECK(Host::Upgrade({"stock", "purchase"}, Why));
			CHECK_EQ(Why, std::string());
			AsSystem([&](FEnv& Env)
			{
				std::vector<st_id> After;
				for (const std::string& Name : Moved)
				{
					After.push_back(Env.Ref("stock." + Name).Id());
					CHECK(Env.Ref("purchase." + Name, false).IsEmpty());
				}
				CHECK_EQ(After, Before);
				CHECK(BuyRules(Env, Far).IsEmpty());
				CHECK_EQ(std::string(BuyRules(Env, World.Warehouse).Get("procure_method").AsStr()), "make_to_order");
				const FRecordset Kept = Env["stock.warehouse.orderpoint"].Browse({Rule});
				CHECK_EQ(std::string(Kept.Get("name").AsStr()), "OP/00001");
				CHECK_EQ(Kept.Get("product_max_qty").AsFloat(), 8.0);
				CHECK_EQ(Kept.Related("vendor_id").Id(), World.Acme);
				const st_id Rack = World.MakePlace(Env, "Rack");
				const FRecordset Next = Base::Create(Env["stock.warehouse.orderpoint"], Env.Vals({{"product_id", FValue::Ref(World.Product)}, {"location_id", FValue::Ref(Rack)}, {"product_max_qty", 1.0}}));
				CHECK_EQ(std::string(Next.Get("name").AsStr()), "OP/00002"); // the numbers go on
			});
		});

		Run("purchase needs: what somebody set on the rule by which a warehouse buys stays, whatever is changed of the warehouse", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset House = Env["stock.warehouse"].Browse({World.Warehouse});
				const auto Write = [&](const char* Field, const FValue& Value)
				{ Base::Write(House, Env.Vals({{Field, Value}})); };
				const auto Rules = [&]
				{ return Base::Search(Env["stock.rule"], FDomain{{.Field = "route_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Env.Ref("purchase.route_warehouse0_buy").Id())}, {.Field = "warehouse_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Warehouse)}}.WithArchived()); };
				Write("code", "BUY");
				const FRecordset Buys = Rules();
				CHECK_EQ(Buys.Num(), 1U);
				CHECK_EQ(std::string(Buys.Get("name").AsStr()), "BUY: Buy");
				const st_id Rack = World.MakePlace(Env, "Rack");
				const FRecordset Own = Base::Create(Env["stock.rule"], Env.Vals({{"name", "From the attic"}, {"action", "pull"}, {"sequence", -1}, {"route_id", Buys.Get("route_id")}, {"warehouse_id", FValue::Ref(World.Warehouse)}, {"company_id", House.Get("company_id")}, {"location_src_id", House.Get("lot_stock_id")}, {"location_dest_id", FValue::Ref(Rack)}, {"picking_type_id", House.Get("int_type_id")}}));
				Base::Write(Buys, Env.Vals({{"procure_method", "make_to_order"}, {"location_dest_id", FValue::Ref(Rack)}}));

				Write("code", "BU2");
				CHECK_EQ(std::string(Buys.Get("name").AsStr()), "BU2: Buy");
				Write("buy_to_resupply", false);
				CHECK(!Buys.Get("active").AsBool() && Own.Get("active").AsBool());
				Write("buy_to_resupply", true);
				CHECK(Buys.Get("active").AsBool());
				CHECK_EQ(Rules().Num(), 2U);
				CHECK_EQ(std::string(Own.Get("action").AsStr()), "pull");
				CHECK_EQ(std::string(Buys.Get("procure_method").AsStr()), "make_to_order");
				CHECK_EQ(Buys.Related("location_dest_id").Id(), Rack);

				// Another place for the stock: a rule that brought to the former one follows, one that somebody sent elsewhere does not.
				const st_id Hall = World.MakePlace(Env, "Hall");
				Write("lot_stock_id", FValue::Ref(Hall));
				CHECK_EQ(Buys.Related("location_dest_id").Id(), Rack);
				Base::Write(Buys, Env.Vals({{"location_dest_id", FValue::Ref(Hall)}}));
				Write("lot_stock_id", FValue::Ref(Rack));
				CHECK_EQ(Buys.Related("location_dest_id").Id(), Rack);
				const st_id Other = Base::Create(Env["stock.picking.type"], Env.Vals({{"name", "By lorry"}, {"code", "incoming"}, {"sequence_code", "LO"}, {"warehouse_id", FValue::Ref(World.Warehouse)}, {"company_id", House.Get("company_id")}})).Id();
				Write("in_type_id", FValue::Ref(Other));
				CHECK_EQ(Buys.Related("picking_type_id").Id(), Other);
			});
		});

		Run("purchase needs: a route that somebody has deleted is made again by an upgrade with the rules of every warehouse", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			std::vector<const char*> const Routes{"stock.route_warehouse0_mto", "purchase.route_warehouse0_buy"};
			AsSystem([&](FEnv& Env)
			{
				for (const char* const Route : Routes)
				{
					Base::Unlink(Env.Ref(Route));
				}
				Env.Commit();
			});
			std::string Why;
			CHECK(Host::Upgrade({"stock", "purchase"}, Why));
			CHECK_EQ(Why, std::string());
			AsSystem([&](FEnv& Env)
			{
				for (const char* const Route : Routes)
				{
					CHECK(!Base::Search(Env["stock.rule"], FDomain{{.Field = "route_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Env.Ref(Route).Id())}, {.Field = "warehouse_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Warehouse)}}).IsEmpty());
				}
			});
		});

		Run("purchase needs: the rules stay and go on when Purchase is uninstalled", []
		{
			const FPurchaseWorld World;
			KeepsStock(World);
			FPurchaseWorld::Charges(World.Acme, World.Product, 2);
			const st_id Rule = Limits(World, 5, 8, "manual");
			const st_id FarShelf = StockChainWorld::FChainWorld::MakeOtherWarehouse();
			World.Receive(20, 0, FarShelf);
			std::string Why;
			CHECK(Host::Uninstall("purchase", Why));
			CHECK_EQ(Why, std::string());
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Kept = Env["stock.warehouse.orderpoint"].Browse({Rule});
				CHECK_EQ(std::string(Kept.Get("name").AsStr()), "OP/00001");
				CHECK_EQ(Kept.Get("qty_to_order").AsFloat(), 8.0);
				const FRecordset Hub = Env["stock.warehouse"].Browse({World.Warehouse});
				const st_id Far = Env["stock.location"].Browse({FarShelf}).Related("warehouse_id").Id();
				Base::Write(Hub, Env.Vals({{"resupply_wh_ids", FValue::Ids(&Far, 1)}}));
				Base::Write(Kept, Env.Vals({{"route_id", FValue::Ref(Hub.Related("resupply_route_ids").Id())}}));
				Kept.Call(Stock::Replenish);
				CHECK_EQ(FPurchaseWorld::OnShelf(Env, FarShelf, World.Product).second, 8.0);
			});
		});
	}

	void AppsPurchaseNeedTestsEach()
	{
		NeedTests();
		ToOrderTests();
		ReplenishTests();
		MovedTests();
	}
} // namespace

extern const FArea AppsPurchaseNeedTests;
constinit const FArea AppsPurchaseNeedTests("purchase needs", {}, AppsPurchaseNeedTestsEach);
