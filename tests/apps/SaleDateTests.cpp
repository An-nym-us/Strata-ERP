// When an order goes out, as in Odoo 20: the day promised to the customer, the day its products can be there, the day the
// first of them went, and whether it goes all at once.
#include "Harness.h"
#include "SaleStockWorld.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "apps/StockEngineWorld.h"
#include "sale/Sale.h"
#include "worlds/LoginWorld.h"

#include <cstdint>
#include <set>
#include <string>
#include <string_view>

using namespace Strata;
using namespace SaleStockWorld;

namespace
{
	int64_t DayIn(const FRecordset& One, std::string_view Field)
	{
		const FValue Day = One.Get(Field);
		return Day.IsNull() ? 0 : Day.AsDatetime().Micros;
	}
	FRecordset LineWithLead(const FSaleWorld& World, const FRecordset& Order, st_id Item, int Days)
	{
		const FRecordset Line = World.AddLine(Order, 2, Item);
		Base::Write(Line, Order.Env().Vals({{"customer_lead", Days}}));
		return Line;
	}

	void PromiseTests()
	{
		// Odoo's test_02_delivery_date_propagation
		Run("sale dates: the day promised is the deadline of every open step, and an order that promises none keeps its lead times", []
		{
			const FSaleWorld World("pick_ship");
			World.Receive(10);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				LineWithLead(World, Order, World.Product, 3);
				const FDatetimeValue First = Now().AddDays(10);
				Base::Write(Order, Env.Vals({{"commitment_date", FValue(First)}}));
				Sale::Confirm(Order);
				const auto Deadlines = [&]
				{
					std::set<int64_t> Days;
					for (const FRecordset&& Move : OpenTransfers(Order).Related("move_ids"))
					{
						Days.insert(DayIn(Move, "date_deadline"));
					}
					return Days;
				};
				CHECK(Deadlines() == std::set<int64_t>{First.Micros});
				Do(Order, 1, "internal"); // so that two steps are open: the rest of the pick, and the delivery
				CHECK_EQ(OpenTransfers(Order).Num(), 2U);
				const FDatetimeValue Later = Now().AddDays(20);
				Base::Write(Order, Env.Vals({{"commitment_date", FValue(Later)}}));
				CHECK(Deadlines() == std::set<int64_t>{Later.Micros});
				Base::Write(Order, Env.Vals({{"commitment_date", FValue()}}));
				CHECK(Deadlines() == std::set<int64_t>{Order.Get("date_confirmed").AsDatetime().AddDays(3).Micros});
			});
		});

		// Odoo's security_lead
		Run("sale dates: a delivery is planned the company's days in hand before the day the customer expects it", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				Env.SetSetting("security_lead", FValue(2.0));
				const FRecordset Order = World.MakeOrder(Env);
				LineWithLead(World, Order, World.Product, 3);
				const FDatetimeValue Promised = Now().AddDays(10);
				Base::Write(Order, Env.Vals({{"commitment_date", FValue(Promised)}}));
				Sale::Confirm(Order);
				const FRecordset Move = OpenTransfers(Order).Related("move_ids");
				CHECK_EQ(DayIn(Move, "date"), Promised.AddDays(-2).Micros);
				CHECK_EQ(DayIn(Move, "date_deadline"), Promised.Micros);
			});
		});

		Run("sale dates: a day promised before the products can be there is told, and not refused", []
		{
			const FSaleWorld World;
			st_id Id = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				LineWithLead(World, Order, World.Product, 5);
				Id = Order.Id();
				Env.Commit();
			});
			const auto Promise = [&](int Days)
			{ return On(World.AsSam, "sale.order", "onchange", FJsonDoc{{"id", Id}, {"values", {{"commitment_date", Now().AddDays(Days).ToString()}}}, {"field", "commitment_date"}}).Body.dump(); };
			CHECK(Has(Promise(2), "too soon"));
			CHECK(!Has(Promise(9), "too soon"));
			CHECK_EQ(On(World.AsSam, "sale.order", "write", FJsonDoc{{"ids", {Id}}, {"values", {{"commitment_date", Now().AddDays(2).ToString()}}}}).Status, 200);
		});
	}

	void PolicyTests()
	{
		// Odoo's test_shipping_policy
		Run("sale dates: an order that ships all at once is expected with its last product, and waits for all of them", []
		{
			const FSaleWorld World;
			World.Receive(10);
			AsSystem([&](FEnv& Env)
			{
				for (const std::string_view Policy : {"direct", "one"})
				{
					const FRecordset Order = World.MakeOrder(Env);
					Base::Write(Order, Env.Vals({{"picking_policy", Policy}}));
					CHECK_EQ(DayIn(Order, "expected_date"), int64_t{0}); // nothing is sold yet
					LineWithLead(World, Order, World.Product, 2);
					LineWithLead(World, Order, World.Desk, 6);
					Sale::Confirm(Order);
					const bool bAllAtOnce = Policy == "one";
					CHECK_EQ(DayIn(Order, "expected_date"), Order.Get("date_confirmed").AsDatetime().AddDays(bAllAtOnce ? 6 : 2).Micros);
					const FRecordset Delivery = OpenTransfers(Order);
					CHECK_EQ(std::string(Delivery.Get("move_type").AsStr()), std::string(Policy));
					CHECK_EQ(StateOf(Delivery), bAllAtOnce ? "confirmed" : "assigned"); // there are lamps and no desks
					Sale::Cancel(Order);
					CHECK_EQ(DayIn(Order, "expected_date"), int64_t{0});
				}
			});
		});

		Run("sale dates: the effective date is the day of the first delivery, not of a step before it", []
		{
			const FSaleWorld World("pick_ship");
			World.Receive(10);
			const st_id Placed = World.Sold(5);
			int64_t First = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = Env["sale.order"].Browse({Placed});
				Do(Order, 5, "internal");
				CHECK_EQ(DayIn(Order, "effective_date"), int64_t{0});
				Do(Order, 2, "outgoing");
				First = DayIn(Order, "effective_date");
				CHECK(First > 0);
				Do(Order, 3, "outgoing");
				CHECK_EQ(DayIn(Order, "effective_date"), First);
				Env.Commit();
			});
			// Whoever sells reads it without a role in Inventory.
			FSaleWorld::Keep(World.Sam, [&](const FEnv& Env)
			{ CHECK_EQ(DayIn(Env["sale.order"].Browse({Placed}), "effective_date"), First); });
		});
	}

	std::string RefusalOf(const FRemote& Said)
	{
		return Said.Status == 200 ? std::string() : Said.Body.dump();
	}
	void QuotationTests()
	{
		Run("sale dates: a quotation is good for as many days as the company says, and has expired the day after", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				CHECK_EQ(Order.Get("validity_date").AsDate() - FDateValue::Today(), 30);
				const auto Expired = [&](int Days)
				{
					Base::Write(Order, Env.Vals({{"validity_date", FValue(FDateValue::Today() + Days)}}));
					return Order.Get("is_expired").AsBool();
				};
				CHECK(!Expired(0)); // the last day itself
				CHECK(Expired(-1));
				Order.Call(Sale::MarkSent);
				CHECK(Order.Get("is_expired").AsBool());
				World.AddLine(Order, 1);
				Sale::Confirm(Order); // as in Odoo, an expired one can be confirmed
				CHECK(!Order.Get("is_expired").AsBool());
				Env.SetSetting("quotation_validity_days", FValue(0));
				CHECK(World.MakeOrder(Env).Get("validity_date").IsNull());
			});
		});

		Run("sale dates: a quotation is marked as sent once, is a quotation still, and goes back to a draft", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				World.AddLine(Order, 1);
				Order.Call(Sale::MarkSent);
				CHECK_EQ(StateOf(Order), "sent");
				CHECK_ERROR("not sent yet", Order.Call(Sale::MarkSent));
				Base::Write(Order, Env.Vals({{"partner_id", FValue::Ref(Base::Create(Env["res.partner"], Env.Vals({{"name", "Neighbour"}})).Id())}}));
				Order.Call(Sale::SetToDraft);
				CHECK_EQ(StateOf(Order), "draft");
				Order.Call(Sale::MarkSent);
				Sale::Confirm(Order);
				CHECK_EQ(StateOf(Order), "sale");
				CHECK_EQ(OpenTransfers(Order).Num(), 1U);
				CHECK_ERROR("not sent yet", Order.Call(Sale::MarkSent));
				CHECK_ERROR("is set back to a draft", Order.Call(Sale::SetToDraft));
				CHECK_EQ(OpenTransfers(Order).Num(), 1U);
			});
		});
	}

	void LockTests()
	{
		// What Odoo protects in a locked order, and who unlocks it
		Run("sale dates: a locked order keeps its lines, its address and its state until a Sales administrator unlocks it", []
		{
			const FSaleWorld World;
			const st_id Placed = World.Sold(5);
			st_id Line = 0;
			AsSystem([&](const FEnv& Env)
			{ Line = Env["sale.order"].Browse({Placed}).Related("line_ids").Id(); });
			const auto Press = [&](const Server::FHeaders& Who, const char* Button)
			{ return On(Who, "sale.order", std::string("call/") + Button, FJsonDoc{{"ids", {Placed}}}); };
			const auto Change = [&](const char* Model, st_id Of, const FJsonDoc& Values)
			{ return RefusalOf(On(World.AsSam, Model, "write", FJsonDoc{{"ids", {Of}}, {"values", Values}})); };
			CHECK_EQ(Press(World.AsSam, "action_lock").Status, 403);
			CHECK_EQ(Change("sale.order.line", Line, {{"product_uom_qty", 6}}), "");
			CHECK_EQ(Press(World.AsAdmin, "action_lock").Status, 200);
			const FJsonDoc OfLine{{"product_uom_qty", 7}, {"price", 1.5}, {"name", "Other words"}};
			const FJsonDoc OfOrder{{"amount", 9}, {"picking_policy", "one"}, {"commitment_date", "2030-01-01 00:00:00"}, {"partner_shipping_id", World.Partner}};
			for (const auto& [Field, Value] : OfLine.items())
			{
				CHECK(Has(Change("sale.order.line", Line, FJsonDoc{{Field, Value}}), "is locked"));
			}
			for (const auto& [Field, Value] : OfOrder.items())
			{
				CHECK(Has(Change("sale.order", Placed, FJsonDoc{{Field, Value}}), "is locked"));
			}
			CHECK(!Change("sale.order", Placed, {{"locked", false}}).empty());
			CHECK_EQ(Change("sale.order", Placed, {{"client_order_ref", "PO 12"}}), "");
			CHECK(Has(RefusalOf(On(World.AsSam, "sale.order.line", "create", FJsonDoc{{"values", {{"order_id", Placed}, {"product_id", World.Product}}}})), "is locked"));
			CHECK(Has(RefusalOf(Press(World.AsSam, "action_cancel")), "is locked"));
			CHECK_EQ(Press(World.AsSam, "action_unlock").Status, 403);
			AsSystem([&](const FEnv& Env)
			{ CHECK_EQ(OpenDemand(Env["sale.order"].Browse({Placed}), "outgoing"), 6.0); });
			CHECK_EQ(Press(World.AsAdmin, "action_unlock").Status, 200);
			CHECK_EQ(Change("sale.order.line", Line, {{"product_uom_qty", 7}}), "");
			CHECK_EQ(Press(World.AsSam, "action_cancel").Status, 200);
			CHECK(Has(RefusalOf(Press(World.AsAdmin, "action_lock")), "Only a confirmed order"));
		});

		Run("sale dates: a company may lock what it confirms, whose deliveries go on", []
		{
			const FSaleWorld World;
			World.Receive(5);
			CHECK_EQ(On(World.AsAdmin, "res.config.settings", "call/set_values", FJsonDoc{{"args", FJsonDoc::array({FJsonDoc{{"group_auto_done_setting", true}}})}}).Status, 200);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				World.AddLine(Order, 5);
				Sale::Confirm(Order);
				CHECK(Order.Get("locked").AsBool());
				CHECK_ERROR("is locked", Sale::Cancel(Order));
				Do(Order, 5, "outgoing");
				CHECK_EQ(Order.Related("line_ids").Get(Sale::QtyDelivered), 5.0);
				CHECK_EQ(std::string(Order.Get(Sale::DeliveryStatus)), "full");
			});
		});

		// Odoo's qty_delivered_method "manual"
		Run("sale dates: what was delivered of a service is typed, of goods it is counted, and services do not make a delivery partial", []
		{
			const FSaleWorld World;
			st_id Goods = 0;
			st_id Work = 0;
			st_id Placed = 0;
			AsSystem([&](FEnv& Env)
			{
				const st_id Service = Base::Create(Env["product.product"], Env.Vals({{"name", "Fitting"}, {"type", "service"}})).Id();
				const FRecordset Order = World.MakeOrder(Env);
				Goods = World.AddLine(Order, 5).Id();
				Work = World.AddLine(Order, 3, Service).Id();
				Placed = Order.Id();
				Env.Commit();
			});
			const auto Type = [&](st_id Line, double Quantity)
			{ return RefusalOf(On(World.AsSam, "sale.order.line", "write", FJsonDoc{{"ids", {Line}}, {"values", {{"qty_delivered", Quantity}}}})); };
			CHECK_EQ(Type(Work, 2), "");
			CHECK(Has(Type(Goods, 2), "typed for services alone"));
			CHECK_EQ(Type(Goods, 0), ""); // what stands there
			CHECK(Has(RefusalOf(On(World.AsSam, "sale.order.line", "create", FJsonDoc{{"values", {{"order_id", Placed}, {"product_id", World.Product}, {"qty_delivered", 1}}}})), "typed for services alone"));
			AsSystem([&](const FEnv& Env)
			{
				const FRecordset Order = Env["sale.order"].Browse({Placed});
				Sale::Confirm(Order); // the status is told as its delivery is made
				CHECK_EQ(Env["sale.order.line"].Browse({Work}).Get(Sale::QtyDelivered), 2.0);
				CHECK_EQ(std::string(Env["sale.order.line"].Browse({Work}).Get("qty_delivered_method").AsStr()), "manual");
				CHECK_EQ(std::string(Order.Get(Sale::DeliveryStatus)), "pending");
			});
		});
	}

	void AppsSaleDateTestsEach()
	{
		PromiseTests();
		PolicyTests();
		QuotationTests();
		LockTests();
	}
} // namespace

extern const FArea AppsSaleDateTests;
constinit const FArea AppsSaleDateTests("sale dates", {}, AppsSaleDateTestsEach);
