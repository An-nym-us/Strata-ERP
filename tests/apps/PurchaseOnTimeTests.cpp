// How often a vendor delivers by the day they promised: Odoo's own scenario, what counts, and what the promise is.
#include "Harness.h"
#include "PurchaseWorld.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "purchase/Purchase.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"
#include "worlds/StockWorld.h"

using namespace Strata;
using namespace PurchaseWorld;

namespace
{
	double RateOf(st_id Vendor)
	{
		double Out = 0;
		AsSystem([&](FEnv& Env)
		{ Out = Env["res.partner"].Browse({Vendor}).Get("on_time_rate").AsFloat(); });
		return Out;
	}
	void Confirm(const FPurchaseWorld& World, st_id Order)
	{
		CHECK_EQ(Press(World.AsBuyer, "button_confirm", Order).Status, 200);
	}
	// So much of each line of an order comes; the rest is a backorder.
	void Receive(st_id Order, double Quantity)
	{
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Open = OrderIn(Env, Order).Mapped("picking_ids.move_ids").Filtered([](const FRecordset& Move)
			{ return Move.Get("state").AsStr() != "done" && Move.Get("state").AsStr() != "cancel"; });
			Base::Write(Open, Env.Vals({{"quantity", Quantity}}));
			Open.Mapped("picking_id").Call(Stock::ValidateTransfer);
			Env.Commit();
		});
	}
	void WriteLines(st_id Order, FStockValues Values)
	{
		AsSystem([&](FEnv& Env)
		{
			Base::Write(LinesOf(OrderIn(Env, Order)), Env.Vals(Values));
			Env.Commit();
		});
	}

	void RateTests()
	{
		// Odoo's test_06_on_time_rate
		Run("purchase on time: of what was ordered, how many of a hundred came by the promised day", []
		{
			const FPurchaseWorld World;
			const st_id Shade = FPurchaseWorld::Make("product.product", {{"name", "Shade"}});
			CHECK_EQ(RateOf(World.Acme), -1.0);
			const st_id Order = World.KeptRequest({{.Product = World.Product, .Quantity = 10, .Price = 1}, {.Product = Shade, .Quantity = 10, .Price = 1}});
			WriteLines(Order, {{"date_planned", FValue(Now())}});
			Confirm(World, Order);
			CHECK_EQ(RateOf(World.Acme), -1.0); // nothing came yet
			Receive(Order, 9);
			CHECK_EQ(RateOf(World.Acme), 90.0);
			CHECK_EQ(RateOf(World.Bolt), -1.0);

			const st_id Late = World.KeptRequest({{.Product = World.Product, .Quantity = 20, .Price = 1}});
			Confirm(World, Late);
			WriteLines(Late, {{"date_promised", FValue(Now().AddDays(-1))}});
			Receive(Late, 20);
			CHECK_EQ(RateOf(World.Acme), 45.0); // 18 of 40
			const FRemote Shown = On(World.AsBuyer, "res.partner", "read", FJsonDoc{{"ids", {World.Acme}}, {"fields", {"on_time_rate"}}});
			CHECK_EQ(Shown.Body.at("records").at(0).at("on_time_rate").get<double>(), 45.0);
		});

		Run("purchase on time: a dozen counts as twelve, and orders older than a year are not judged", []
		{
			const FPurchaseWorld World;
			const st_id Dozens = World.KeptRequest({{.Product = World.Product, .Quantity = 1, .Price = 1, .Unit = World.Dozens}});
			WriteLines(Dozens, {{"date_planned", FValue(Now())}});
			Confirm(World, Dozens);
			Receive(Dozens, 1);
			CHECK_EQ(RateOf(World.Acme), 100.0);
			AsSystem([&](FEnv& Env)
			{
				Base::Write(OrderIn(Env, Dozens), Env.Vals({{"date_order", FValue(Now().AddDays(-366))}}));
				Env.Commit();
			});
			CHECK_EQ(RateOf(World.Acme), -1.0);
		});
	}

	void PromiseTests()
	{
		Run("purchase on time: the promise is the day expected when the order is confirmed; another day expected leaves it", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				Env["res.config.settings"].Call(TMethod<bool(FVals)>{"set_values"}, Env.Vals({{"po_lock", "lock"}}));
				Env.Commit();
			});
			const st_id Locked = World.KeptRequest({{.Product = World.Product, .Quantity = 1, .Price = 1}});
			Confirm(World, Locked);
			AsSystem([&](FEnv& Env)
			{
				CHECK(!LinesOf(OrderIn(Env, Locked)).Get("date_promised").IsNull());
				Env["res.config.settings"].Call(TMethod<bool(FVals)>{"set_values"}, Env.Vals({{"po_lock", "edit"}}));
				Env.Commit();
			});

			const st_id Order = World.KeptRequest({{.Product = World.Product, .Quantity = 1, .Price = 1}});
			const FDatetimeValue First = FDatetimeValue::Of(2030, 5, 6, 7, 8, 9);
			const FDatetimeValue Second = FDatetimeValue::Of(2030, 6, 7, 8, 9, 10);
			WriteLines(Order, {{"date_planned", FValue(First)}});
			Confirm(World, Order);
			WriteLines(Order, {{"date_planned", FValue(Second)}});
			const auto Days = [&]
			{
				FStrings Out;
				AsSystem([&](FEnv& Env)
				{
					const FRecordset Line = LinesOf(OrderIn(Env, Order))[0];
					Out = {Line.Get("date_promised").AsDatetime().ToString(), Line.Related("move_ids").Get("date_deadline").AsDatetime().ToString()};
				});
				return Out;
			};
			CHECK_EQ(Days(), (FStrings{First.ToString(), First.ToString()}));
			WriteLines(Order, {{"date_promised", FValue(Second)}});
			CHECK_EQ(Days(), (FStrings{Second.ToString(), Second.ToString()}));

			AsSystem([&](FEnv& Env) { // a line added to a placed order is promised for its own day
				const FRecordset Added = Base::Create(Env["purchase.order.line"], Env.Vals({{"order_id", FValue::Ref(Order)}, {"product_id", FValue::Ref(World.Product)}, {"date_planned", FValue(First)}}));
				CHECK_EQ(Added.Get("date_promised").AsDatetime().ToString(), First.ToString());
			});
		});

		Run("purchase on time: each line of an order is promised for its own day, two of the same day alike", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 1}, {.Product = World.Desk, .Quantity = 1}, {.Product = World.Product, .Quantity = 2}});
				const FRecordset Lines = LinesOf(Order);
				const FDatetimeValue First = FDatetimeValue::Of(2030, 5, 6, 7, 8, 9);
				const FDatetimeValue Second = FDatetimeValue::Of(2030, 6, 7, 8, 9, 10);
				Base::Write(Lines[0] | Lines[2], Env.Vals({{"date_planned", FValue(First)}}));
				Base::Write(Lines[1], Env.Vals({{"date_planned", FValue(Second)}}));
				Order.Call(Purchase::ConfirmOrder);
				FStrings Days;
				for (const FRecordset&& Line : Lines)
				{
					Days.push_back(Line.Get("date_promised").AsDatetime().ToString());
				}
				CHECK_EQ(Days, (FStrings{First.ToString(), Second.ToString(), First.ToString()}));
			});
		});
	}

	void FormTests()
	{
		Run("purchase on time: whoever does not buy starts a new contact all the same, and is told no rate", []
		{
			const FPurchaseWorld World;
			const auto Started = [](const Server::FHeaders& Who, const char* Model)
			{ return On(Who, Model, "onchange", FJsonDoc{{"values", {{"name", "New one"}}}}); };
			const FRemote Outsider = Started(World.AsOutsider, "res.partner"); // may make contacts, and has no role of Purchase
			CHECK_EQ(Outsider.Status, 200);
			CHECK(!Outsider.Body.at("value").contains("on_time_rate"));
			CHECK_EQ(Started(World.AsOutsider, "res.users").Status, 200); // a user is a contact too
			const FRemote Buyer = Started(World.AsBuyer, "res.partner");
			CHECK_EQ(Buyer.Status, 200);
			CHECK_EQ(Buyer.Body.at("value").at("on_time_rate"), FJsonDoc(-1.0));
		});
	}

	void AppsPurchaseOnTimeTestsEach()
	{
		RateTests();
		PromiseTests();
		FormTests();
	}
} // namespace

extern const FArea AppsPurchaseOnTimeTests;
constinit const FArea AppsPurchaseOnTimeTests("purchase on time", {}, AppsPurchaseOnTimeTestsEach);
