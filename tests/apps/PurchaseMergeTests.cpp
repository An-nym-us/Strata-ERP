// Several requests to one vendor made one, by hand: Odoo's own scenario, which lines become one, and what is refused.
#include "Harness.h"
#include "PurchaseWorld.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"
#include "worlds/StockWorld.h"

#include <algorithm>
#include <format>
#include <string>
#include <vector>

using namespace Strata;
using namespace PurchaseWorld;

namespace
{
	FRemote Merge(const Server::FHeaders& Who, const std::vector<st_id>& Orders)
	{
		return On(Who, "purchase.order", "call/action_merge_requests", FJsonDoc{{"ids", Orders}});
	}
	void Change(st_id Order, const FStockValues& Values)
	{
		AsSystem([&](FEnv& Env)
		{
			Base::Write(OrderIn(Env, Order), Env.Vals(Values));
			Env.Commit();
		});
	}
	void ChangeLine(st_id Order, const FStockValues& Values)
	{
		AsSystem([&](FEnv& Env)
		{
			Base::Write(LinesOf(OrderIn(Env, Order)), Env.Vals(Values));
			Env.Commit();
		});
	}
	std::string TextOf(st_id Order, const char* Field)
	{
		std::string Out;
		AsSystem([&](FEnv& Env)
		{ Out = OrderIn(Env, Order).Get(Field).AsStr(); });
		return Out;
	}
	// The lines of an order as "Lamp 6 at 100", in the order they were made.
	FStrings LinesIn(st_id Order)
	{
		FStrings Out;
		AsSystem([&](FEnv& Env)
		{
			std::vector<st_id> Ids = LinesOf(OrderIn(Env, Order)).Ids();
			std::ranges::stable_sort(Ids);
			for (const FRecordset&& Line : Env["purchase.order.line"].Browse(Ids))
			{
				Out.push_back(std::format("{} {} at {}", Line.Related("product_id").Get("name").AsStr(), Line.Get("product_qty").AsFloat(), Line.Get("price_unit").AsFloat()));
			}
		});
		return Out;
	}

	void MergingTests()
	{
		// Odoo's test_merge_purchase_order
		Run("purchase merge: the request with the earliest deadline takes the others' lines, sources and references, and they are cancelled", []
		{
			const FPurchaseWorld World;
			const st_id Shade = FPurchaseWorld::Make("product.product", {{"name", "Shade"}});
			const st_id First = World.KeptRequest({{.Product = World.Product, .Quantity = 1, .Price = 100}});
			const st_id Second = World.KeptRequest({{.Product = World.Product, .Quantity = 5, .Price = 100}, {.Product = Shade, .Quantity = 5, .Price = 500}});
			Change(First, {{"partner_ref", "azure"}, {"origin", "s0003"}, {"user_id", FValue::Ref(World.Nia)}, {"date_order", FValue(Now().AddDays(-1))}});
			Change(Second, {{"partner_ref", "wood corner"}, {"origin", "s0004"}, {"user_id", FValue::Ref(World.Admin)}});

			CHECK_EQ(Merge(World.AsBuyer, {First}).Status, 422);
			const FRemote Made = Merge(World.AsBuyer, {Second, First});
			CHECK_EQ(Made.Status, 200);
			CHECK_EQ(Made.Body.at("result").at("res_id").get<st_id>(), First);
			CHECK_EQ(LinesIn(First), (FStrings{"Lamp 6 at 100", "Shade 5 at 500"}));
			CHECK_EQ(TextOf(First, "partner_ref"), "azure, wood corner");
			CHECK_EQ(TextOf(First, "origin"), "s0003, s0004");
			CHECK_EQ(TextOf(First, "state"), "draft");
			CHECK_EQ(TextOf(Second, "state"), "cancel");
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(OrderIn(Env, First).Related("user_id").Id(), World.Nia);
				CHECK_EQ(OrderIn(Env, First).Get("amount_untaxed").AsFloat(), 3100.0);
			});
		});

		Run("purchase merge: lines become one where product, unit, discount and day are the same, at the lower price", []
		{
			const FPurchaseWorld World;
			const auto Lamps = [&](double Quantity, double Price)
			{ return World.KeptRequest({{.Product = World.Product, .Quantity = Quantity, .Price = Price}}); };
			const st_id Stays = Lamps(1, 10);
			const FDatetimeValue Day = Now().AddDays(20);
			const auto On = [&](double Seconds) noexcept
			{ return FValue(Day.AddSeconds(Seconds)); };
			ChangeLine(Stays, {{"date_planned", On(0)}});
			const st_id Cheaper = Lamps(2, 8);
			ChangeLine(Cheaper, {{"date_planned", On(86400)}});
			const st_id Dearer = Lamps(4, 12);
			ChangeLine(Dearer, {{"date_planned", On(-86400)}});
			const st_id Later = Lamps(8, 1);
			ChangeLine(Later, {{"date_planned", On(86401)}});
			const st_id Less = Lamps(16, 2);
			ChangeLine(Less, {{"date_planned", On(0)}, {"discount", 5.0}});
			CHECK_EQ(Merge(World.AsBuyer, {Stays, Cheaper, Dearer, Later, Less}).Status, 200);
			CHECK_EQ(LinesIn(Stays), (FStrings{"Lamp 7 at 8", "Lamp 8 at 1", "Lamp 16 at 2"}));
		});

		Run("purchase merge: of requests to several vendors each vendor's become one, and a confirmed one is left out", []
		{
			const FPurchaseWorld World;
			const auto Lamps = [&](st_id Vendor)
			{
				const st_id Order = World.KeptRequest({{.Product = World.Product, .Quantity = 1, .Price = 3}});
				Change(Order, {{"partner_id", FValue::Ref(Vendor)}});
				return Order;
			};
			const st_id Acmes = Lamps(World.Acme);
			const st_id AcmesToo = Lamps(World.Acme);
			const st_id Bolts = Lamps(World.Bolt);
			CHECK_EQ(Merge(World.AsBuyer, {Acmes, Bolts}).Status, 422); // nothing they share
			const st_id BoltsToo = Lamps(World.Bolt);
			const st_id Placed = Lamps(World.Acme);
			CHECK_EQ(Press(World.AsBuyer, "button_confirm", Placed).Status, 200);
			CHECK_EQ(Merge(World.AsBuyer, {Acmes, Placed}).Status, 422);

			const FRemote Made = Merge(World.AsBuyer, {Acmes, AcmesToo, Bolts, BoltsToo, Placed});
			CHECK_EQ(Made.Status, 200);
			CHECK_EQ(Made.Body.at("result").at("res_ids").size(), 2U);
			CHECK_EQ(LinesIn(Acmes), (FStrings{"Lamp 2 at 3"}));
			CHECK_EQ(LinesIn(Bolts), (FStrings{"Lamp 2 at 3"}));
			CHECK_EQ(LinesIn(Placed), (FStrings{"Lamp 1 at 3"}));
			CHECK_EQ(TextOf(Placed, "state"), "purchase");
			CHECK_EQ(Merge(World.AsOutsider, {Acmes, Bolts}).Status, 404);
		});
	}

	void WaitingTests()
	{
		Run("purchase merge: a delivery that waits for the goods of a merged request gets them from the one that stays", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 2);
			const st_id Stays = World.KeptRequest({{.Product = World.Product, .Quantity = 4, .Price = 2}});
			st_id Waiting = 0;
			st_id Needed = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Delivery = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 5)});
				Base::Write(Delivery, Env.Vals({{"procure_method", "make_to_order"}, {"origin", "S1"}, {"warehouse_id", FValue::Ref(World.Warehouse)}}));
				Delivery.Call(Stock::ConfirmMoves);
				Waiting = Delivery.Id();
				Needed = Delivery.Related("created_purchase_line_id").Related("order_id").Id();
				Env.Commit();
			});
			CHECK(Needed != 0 && Needed != Stays);
			const FValue Day(Now().AddDays(3));
			ChangeLine(Stays, {{"date_planned", Day}});
			ChangeLine(Needed, {{"date_planned", Day}});
			Change(Stays, {{"date_order", FValue(Now().AddDays(-2))}});
			CHECK_EQ(Merge(World.AsBuyer, {Stays, Needed}).Status, 200);
			CHECK_EQ(LinesIn(Stays), (FStrings{"Lamp 9 at 2"}));
			CHECK_EQ(Press(World.AsBuyer, "button_confirm", Stays).Status, 200);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Delivery = Env["stock.move"].Browse({Waiting});
				CHECK_EQ(StateOf(Delivery), "waiting");
				CHECK_EQ(Delivery.Get("procure_method").AsStr(), "make_to_order");
				CHECK(OrderIn(Env, Needed).Related("picking_ids").IsEmpty());
				OrderIn(Env, Stays).Related("picking_ids").Call(Stock::ValidateTransfer);
				CHECK_EQ(StateOf(Delivery), "assigned");
			});
		});

		Run("purchase merge: a request that received goods before it was reopened is not merged", []
		{
			const FPurchaseWorld World;
			const st_id Came = World.KeptRequest({{.Product = World.Product, .Quantity = 4, .Price = 2}});
			const st_id Other = World.KeptRequest({{.Product = World.Product, .Quantity = 1, .Price = 2}});
			CHECK_EQ(Press(World.AsBuyer, "button_confirm", Came).Status, 200);
			AsSystem([&](FEnv& Env)
			{
				OrderIn(Env, Came).Related("picking_ids").Call(Stock::ValidateTransfer);
				Env.Commit();
			});
			CHECK_EQ(Press(World.AsBuyer, "button_cancel", Came).Status, 200);
			CHECK_EQ(Press(World.AsBuyer, "button_draft", Came).Status, 200);
			CHECK_EQ(Merge(World.AsBuyer, {Came, Other}).Status, 422);
			CHECK_EQ(TextOf(Other, "state"), "draft");
		});
	}

	void AppsPurchaseMergeTestsEach()
	{
		WaitingTests();
		MergingTests();
	}
} // namespace

extern const FArea AppsPurchaseMergeTests;
constinit const FArea AppsPurchaseMergeTests("purchase merge", {}, AppsPurchaseMergeTestsEach);
