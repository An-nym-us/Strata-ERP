// What an order's lines sell (apps/sale): the words, unit and price a product gives, subtotals in any unit, lines of words
// and a price alone, what there is of a product said while it is typed, and orders from before there were products.
#include "SaleStockWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "apps/StockChainWorld.h"
#include "apps/StockEngineWorld.h"
#include "sale/Sale.h"
#include "stock/StockSteps.h"
#include "worlds/LoginWorld.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;
using namespace SaleStockWorld;

namespace
{
	std::string TextIn(const FRecordset& One, std::string_view Field)
	{
		return std::string(One.Get(Field).AsStr());
	}

	void ProductTests()
	{
		Run("sale lines: a product gives its words, unit and price, in another unit the price of that, and what is given stays", []
		{
			const FSaleWorld World;
			AsUser(World.Sam, [&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				const FRecordset Line = World.AddLine(Order, 3);
				CHECK_EQ(TextIn(Line, "name"), "Lamp");
				CHECK_EQ(Line.Related("product_uom_id").Id(), World.Units);
				CHECK_EQ(Line.Get(Sale::Price), 2.5);
				CHECK_EQ(NumberOf(Line, "price_subtotal"), 7.5);
				const FRecordset InDozens = World.AddLine(Order, 2, 0, World.Dozens);
				CHECK_EQ(InDozens.Get(Sale::Price), 30.0);
				CHECK_EQ(NumberOf(InDozens, "price_subtotal"), 60.0);
				const FRecordset Own = Base::Create(Env["sale.order.line"], Env.Vals({{"order_id", FValue::Ref(Order.Id())}, {"product_id", FValue::Ref(World.Product)}, {"name", "A lamp of old"}, {"price", 9.0}}));
				CHECK_EQ(TextIn(Own, "name"), "A lamp of old");
				CHECK_EQ(NumberOf(Own, "price_subtotal"), 9.0);
				CHECK_EQ(Order.Get(Sale::TotalAmount), 76.5);
				CHECK_EQ(Sale::Total(Order), 76.5);
				Base::Write(Line, Env.Vals({{"product_uom_qty", 0.0}}));
				CHECK_EQ(Order.Get(Sale::TotalAmount), 69.0);
				AsSystem([&](FEnv& System)
				{
					const FRecordset Desk = System["product.product"].Browse({World.Desk});
					Base::Write(Desk, System.Vals({{"default_code", "DSK"}}));
					CHECK_EQ(TextIn(World.AddLine(World.MakeOrder(System), 1, World.Desk), "name"), "[DSK] Desk");
					Base::Write(Desk, System.Vals({{"description_sale", "Oak,\noiled"}}));
					CHECK_EQ(TextIn(World.AddLine(World.MakeOrder(System), 1, World.Desk), "name"), "[DSK] Desk - Oak, oiled");
				});
			});
		});

		Run("sale lines: a subtotal is rounded as the company's currency is, but one of something costs what was typed", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				const FRecordset Line = Base::Create(Env["sale.order.line"], Env.Vals({{"order_id", FValue::Ref(Order.Id())}, {"name", "Hours of work"}, {"price", 0.333}}));
				CHECK_EQ(NumberOf(Line, "product_uom_qty"), 1.0);
				CHECK_EQ(NumberOf(Line, "price_subtotal"), 0.333);
				Base::Write(Line, Env.Vals({{"product_uom_qty", 2.0}}));
				CHECK_EQ(NumberOf(Line, "price_subtotal"), 0.67);
				CHECK(Line.Related("product_uom_id").IsEmpty());
			});
		});

		Run("sale lines: a unit that does not convert to the product's and another company's product are refused", []
		{
			const FSaleWorld World;
			const st_id Theirs = FSaleWorld::Make("product.product", {{"name", "Their lamp"}, {"company_id", FValue::Ref(World.South)}});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				const st_id Kilos = Env.Ref("stock.uom_kg").Id();
				CHECK_ERROR("Lamp is not sold in kg: choose a unit that converts to Units", Env.Atomic([&]
				{ World.AddLine(Order, 1, 0, Kilos); }));
				CHECK_ERROR("Their lamp is not a product of the company that sells it", Env.Atomic([&]
				{ World.AddLine(Order, 1, Theirs); }));
				const FRecordset South = Base::Create(Env["sale.order"], Env.Vals({{"partner_id", FValue::Ref(World.Partner)}, {"company_id", FValue::Ref(World.South)}}));
				World.AddLine(South, 1, Theirs);
				CHECK_EQ(South.Related("warehouse_id").Related("company_id").Id(), World.South); // its own, not ours
				CHECK_ERROR("Their lamp is not a product of the company that sells it", Env.Atomic([&]
				{ Base::Write(South, Env.Vals({{"company_id", FValue::Ref(World.Company)}})); }));
			});
			AsUser(World.Sam, [&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				CHECK_ACCESS("does not exist, or you may not", World.AddLine(Order, 1, Theirs)); // and their lamp is not named
				const FRecordset Line = World.AddLine(Order, 1);
				CHECK_ACCESS("does not exist, or you may not", Base::Write(Line, Env.Vals({{"product_id", FValue::Ref(Theirs)}})));
			});
		});
	}

	void ForSaleTests()
	{
		Run("sale lines: what is not for sale is refused on a line and not offered, and a line that has it already keeps it", []
		{
			const FSaleWorld World;
			st_id Order = 0;
			st_id Old = 0;
			AsSystem([&](FEnv& Env)
			{
				Order = World.MakeOrder(Env).Id();
				Old = World.AddLine(OrderOf(Env, Order), 1, World.Desk).Id();
				Base::Write(Env["product.product"].Browse({World.Desk}), Env.Vals({{"sale_ok", false}}));
				Env.Commit();
			});
			AsUser(World.Sam, [&](FEnv& Env)
			{
				CHECK_ERROR("Desk is not sold", Env.Atomic([&]
				{ World.AddLine(OrderOf(Env, Order), 1, World.Desk); }));
				const FRecordset Line = World.AddLine(OrderOf(Env, Order), 1);
				CHECK_ERROR("Desk is not sold", Env.Atomic([&]
				{ Base::Write(Line, Env.Vals({{"product_id", FValue::Ref(World.Desk)}})); }));
				const FRecordset Kept = Env["sale.order.line"].Browse({Old});
				Base::Write(Kept, Env.Vals({{"product_id", FValue::Ref(World.Desk)}, {"product_uom_qty", 3.0}}));
				CHECK_EQ(NumberOf(Kept, "product_uom_qty"), 3.0);
				const std::string Form(Env.Ref("sale.view_order_form").Sudo().Get("arch").AsStr());
				CHECK(Has(Form, "domain=\"[('sale_ok', '=', True)]\""));
				CHECK(Has(Form, "domain=\"[('category_id', '=', product_uom_category_id)]\"") && Has(Form, "name=\"product_uom_category_id\""));
			});
		});
	}

	// What the server makes of a line of an order not saved yet, as the form asks it.
	FJsonDoc Typed(const FSaleWorld& World, const FJsonDoc& Values, const char* Changed, st_id Warehouse)
	{
		const FRemote Answer = On(World.AsSam, "sale.order.line", "onchange", FJsonDoc{{"values", Values}, {"field", Changed}, {"context", {{"warehouse_id", Warehouse}}}});
		CHECK_EQ(Answer.Status, 200);
		return Answer.Body;
	}

	void TypingTests()
	{
		Run("sale lines: while a line is typed its product fills it, says what there is in the order's warehouse, and warns when that is not enough", []
		{
			const FSaleWorld World;
			World.Receive(24);
			AsSystem([&](FEnv& Env)
			{
				Env["stock.move"].Browse({World.MakeNeed(Env, 6)}).Call(Stock::FulfilNeeds);
				Env.Commit();
			});
			const FJsonDoc Chosen = Typed(World, {{"product_id", World.Product}, {"product_uom_qty", 18}}, "product_id", World.Warehouse);
			CHECK_EQ(Chosen["value"]["name"], "Lamp");
			CHECK_EQ(Chosen["value"]["price"], 2.5);
			CHECK_EQ(Chosen["value"]["qty_available_today"], 24.0);
			CHECK_EQ(Chosen["value"]["virtual_available_at_date"], 18.0);
			CHECK(!Chosen.contains("warning") || Chosen["warning"].is_null()); // exactly as many as there will be
			const FJsonDoc InDozens = Typed(World, {{"product_id", World.Product}, {"product_uom_qty", 2}, {"product_uom_id", World.Dozens}, {"name", "Lamp"}}, "product_uom_id", World.Warehouse);
			CHECK_EQ(InDozens["value"]["price"], 30.0);
			const auto PriceInDozens = [&](double Price, double Proposed)
			{ return Typed(World, {{"product_id", World.Product}, {"product_uom_qty", 2}, {"product_uom_id", World.Dozens}, {"name", "Lamp"}, {"price", Price}, {"price_proposed", Proposed}}, "product_uom_id", World.Warehouse)["value"].value("price", Price); };
			CHECK_EQ(Chosen["value"]["price_proposed"], 2.5);
			CHECK_EQ(PriceInDozens(2.5, 2.5), 30.0);
			CHECK_EQ(PriceInDozens(2.0, 2.5), 2.0); // a price somebody typed stays
			CHECK_EQ(InDozens["value"]["qty_available_today"], 2.0);
			CHECK_EQ(InDozens["value"]["virtual_available_at_date"], 1.5);
			CHECK_EQ(InDozens["warning"]["title"], "Not enough of Lamp");
			CHECK_EQ(InDozens["warning"]["message"], "2 Dozens are needed, but Hub has 2 on hand and 1.5 forecasted.");
			const FJsonDoc OneTooMany = Typed(World, {{"product_id", World.Product}, {"product_uom_qty", 19}, {"product_uom_id", World.Units}, {"name", "Lamp"}}, "product_uom_qty", World.Warehouse);
			CHECK_EQ(OneTooMany["warning"]["type"], "notification");
		});

		// Odoo's _compute_qty_at_date
		Run("sale lines: a quotation counts what there will be on its day, less what the lines before take; a confirmed order counts all", []
		{
			const FSaleWorld World;
			World.Receive(24);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Move = Env["stock.move"].Browse({World.MakeNeed(Env, 6)}); // leaves in ten days
				Base::Write(Move, Env.Vals({{"date", FValue(Now().AddDays(10))}}));
				Move.Call(Stock::FulfilNeeds);
				const FRecordset Order = World.MakeOrder(Env);
				const auto Lead = [&](const FRecordset& Line, int Days)
				{ Base::Write(Line, Env.Vals({{"customer_lead", Days}})); };
				const FRecordset First = World.AddLine(Order, 1, World.Product, World.Dozens);
				const FRecordset Second = World.AddLine(Order, 5);
				const auto Forecast = [](const FRecordset& Line)
				{ return NumberOf(Line, "virtual_available_at_date"); };
				CHECK_EQ(Forecast(First), 2.0); // dozens
				CHECK_EQ(Forecast(Second), 12.0);
				CHECK_EQ(NumberOf(Second, "qty_available_today"), 24.0);
				Lead(Second, 11);
				CHECK_EQ(Forecast(Second), 6.0);
				Lead(First, 12); // taken after the second's day
				CHECK_EQ(Forecast(Second), 18.0);
				Base::Write(Order, Env.Vals({{"commitment_date", FValue(Now().AddDays(3))}}));
				CHECK_EQ(Forecast(Second), 12.0);
				Base::Write(Order, Env.Vals({{"commitment_date", FValue(Now().AddDays(20))}}));
				CHECK_EQ(Forecast(Second), 6.0);
				Sale::Confirm(Order);
				CHECK_EQ(Forecast(Second), 1.0);   // 24, without the 6, the dozen and its own 5
				CHECK_EQ(Forecast(First), 0.0833); // a twelfth of a dozen, in as many digits as a quantity has
				Env.Commit();
			});
			const auto Promised = [&](const std::string& Day)
			{ return On(World.AsSam, "sale.order.line", "onchange", FJsonDoc{{"values", {{"product_id", World.Product}, {"product_uom_qty", 1}}}, {"field", "product_id"}, {"context", {{"warehouse_id", World.Warehouse}, {"commitment_date", Day}}}}); };
			const FRemote Soon = Promised(Now().AddDays(2).ToString());
			const FRemote Later = Promised(Now().AddDays(12).ToString());
			CHECK(Soon.Body["value"]["virtual_available_at_date"].get<double>() > Later.Body["value"]["virtual_available_at_date"].get<double>());
			CHECK_EQ(Promised("not a day").Status, 422);
		});

		Run("sale lines: nobody is told what there is in a warehouse they may not see, nor of a service, nor warned of what is made to order", []
		{
			const FSaleWorld World;
			World.Receive(5);
			const st_id Away = FSaleWorld::MakeOtherWarehouse(World.South);
			World.ReceiveSouth(7, Away);
			st_id AwayWarehouse = 0;
			st_id Advice = 0;
			AsSystem([&](FEnv& Env)
			{
				AwayWarehouse = Env["stock.location"].Browse({Away}).Related("warehouse_id").Id();
				Advice = Base::Create(Env["product.product"], Env.Vals({{"name", "Advice"}, {"type", "service"}})).Id();
				const st_id ToOrder = Env.Ref("stock.route_warehouse0_mto").Id();
				Base::Write(Env["product.product"].Browse({World.Desk}), Env.Vals({{"route_ids", FValue::Ids(&ToOrder, 1)}}));
				Env.Commit();
			});
			const auto Asked = [&](st_id Product, st_id Warehouse)
			{ return Typed(World, {{"product_id", Product}, {"product_uom_qty", 100}}, "product_id", Warehouse); };
			for (const FJsonDoc& Nothing : {Asked(World.Product, AwayWarehouse), Asked(World.Product, 999999), Asked(Advice, World.Warehouse)})
			{
				CHECK(Nothing["value"]["qty_available_today"].is_null());
				CHECK(Nothing["value"]["virtual_available_at_date"].is_null());
				CHECK(!Nothing.contains("warning") || Nothing["warning"].is_null());
			}
			const FJsonDoc ToOrder = Asked(World.Desk, World.Warehouse);
			CHECK(!ToOrder.contains("warning") || ToOrder["warning"].is_null());
			CHECK(!Asked(World.Product, World.Warehouse)["warning"].is_null());
		});

		Run("sale lines: a line typed on a confirmed order, and a customer chosen for one, ask nothing of Inventory until they are saved", []
		{
			const FSaleWorld World;
			World.Receive(5);
			const st_id Order = World.Sold(2);
			const FRemote Line = On(World.AsSam, "sale.order.line", "onchange", FJsonDoc{{"values", {{"order_id", Order}, {"product_id", World.Desk}, {"product_uom_qty", 1}}}, {"field", "product_id"}});
			CHECK_EQ(Line.Status, 200);
			CHECK_EQ(Line.Body["value"]["name"], "Desk");
			CHECK_EQ(Line.Body["value"]["product_uom_id"], World.Units);
			const st_id Next = FSaleWorld::Make("res.partner", {{"name", "Neighbour"}});
			const FRemote Customer = On(World.AsSam, "sale.order", "onchange", FJsonDoc{{"id", Order}, {"values", {{"partner_id", Next}}}, {"field", "partner_id"}});
			CHECK_EQ(Customer.Status, 200);
			CHECK_EQ(Customer.Body["value"]["partner_shipping_id"], Next);
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(OpenDemand(OrderOf(Env, Order)), 2.0);
				CHECK_EQ(OpenTransfers(OrderOf(Env, Order)).Related("partner_id").Id(), World.Partner);
			});
		});

		Run("sale lines: a line under way asks for no more than it did, so only more of it is warned of", []
		{
			const FSaleWorld World;
			World.Receive(5);
			const st_id Order = World.Sold(5);
			st_id Line = 0;
			AsSystem([&](FEnv& Env)
			{ Line = OrderOf(Env, Order).Related("line_ids").Id(); });
			const auto Change = [&](double Quantity)
			{ return On(World.AsSam, "sale.order.line", "onchange", FJsonDoc{{"id", Line}, {"values", {{"product_uom_qty", Quantity}}}, {"field", "product_uom_qty"}, {"context", {{"warehouse_id", World.Warehouse}}}}).Body; };
			CHECK(!Change(5).contains("warning") || Change(5)["warning"].is_null());
			CHECK(Has(Change(6).dump(), "1 Units are needed, but Hub has 5 on hand and 0 forecasted."));
		});
	}

	// Orders from before there were products, and the upgrade of `First` with every app that inherits it.
	void KeepOldOrders(const char* First)
	{
		const FLoginWorld World;
		st_id Confirmed = 0;
		std::vector<st_id> Lines;
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Order = Base::Create(Env["sale.order"], Env.Vals({{"name", "Old"}, {"partner_id", FValue::Ref(World.Partner)}, {"amount", 1.0}}));
			Base::Create(Env["sale.order.line"], Env.Vals({{"name", "Rug"}, {"order_id", FValue::Ref(Order.Id())}, {"price", 12.345}}));
			Base::Create(Env["sale.order.line"], Env.Vals({{"name", "Lamp"}, {"order_id", FValue::Ref(Order.Id())}, {"price", 0.5}}));
			Sale::Confirm(Order);
			Confirmed = Order.Id();
			Lines = Base::Search(Env["sale.order.line"], FDomain()).Ids();
			Base::Write(Base::Search(Env["stock.warehouse"], FDomain()), Env.Vals({{"active", false}})); // nobody has one to deliver from
			Base::Write(Base::Search(Env["ir.module.module"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "sale"}}), Env.Vals({{"latest_version", "1.0"}}));
			Env.Commit();
		});
		// As the version before left them: none of the columns this one brings has a value.
		const auto Forget = [](const char* Table, const std::vector<st_id>& Rows, const FStrings& Columns)
		{
			for (const st_id Row : Rows)
			{
				for (const std::string& Column : Columns)
				{
					PutRaw(Table, Row, Column.c_str(), FValue());
				}
			}
		};
		Forget("sale_order_line", Lines, {"product_uom_qty", "price_subtotal", "qty_delivered"});
		Forget("sale_order", {Confirmed, World.Own, World.Other}, {"partner_shipping_id", "warehouse_id", "date_confirmed", "delivery_status"});
		std::string Why;
		CHECK(Host::Upgrade({First}, Why));
		CHECK_EQ(Why, "");
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Old = OrderOf(Env, Confirmed);
			CHECK_EQ(Old.Get(Sale::TotalAmount), 12.845);
			CHECK_EQ(NumberOf(Old, "amount_total"), 13.845);
			CHECK_EQ(std::string(Old.Get(Sale::State)), "sale");
			CHECK(Old.Get("delivery_status").IsNull()); // words alone are not delivered
			for (const FRecordset&& Line : Old.Related("line_ids"))
			{
				CHECK_EQ(NumberOf(Line, "product_uom_qty"), 1.0);
				CHECK_EQ(NumberOf(Line, "price_subtotal"), Line.Get(Sale::Price));
				CHECK(Line.Related("product_id").IsEmpty());
			}
			CHECK_EQ(OrderOf(Env, World.Other).Get(Sale::TotalAmount), 777.25);
			CHECK(Sale::Confirm(OrderOf(Env, World.Own)));
			CHECK_EQ(Base::SearchCount(Env["stock.picking"], FDomain()), 0);
			CHECK_EQ(Old.Related("partner_shipping_id").Id(), World.Partner);
			// Goods sold on it later go out from the company's warehouse, made meanwhile.
			const st_id Lamp = Base::Create(Env["product.product"], Env.Vals({{"name", "Lamp"}})).Id();
			const st_id Hub = Base::Create(Env["stock.warehouse"], Env.Vals({{"name", "Hub"}, {"code", "HUB"}, {"company_id", Old.Get("company_id")}})).Id();
			CHECK_EQ(OrderOf(Env, World.Other).Related("warehouse_id").Id(), Hub); // every order that waited for one, a draft too
			const st_id Second = Base::Create(Env["stock.warehouse"], Env.Vals({{"name", "Barn"}, {"code", "BRN"}, {"company_id", Old.Get("company_id")}})).Id();
			CHECK_EQ(Base::SearchCount(Env["sale.order"], FDomain{{.Field = "warehouse_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Second)}}), 0);
			Base::Create(Env["sale.order.line"], Env.Vals({{"order_id", FValue::Ref(Confirmed)}, {"product_id", FValue::Ref(Lamp)}, {"product_uom_qty", 2.0}}));
			CHECK_EQ(Old.Related("warehouse_id").Id(), Hub);
			CHECK_EQ(std::string(Old.Get(Sale::DeliveryStatus)), "pending");
			CHECK_EQ(Base::SearchCount(Env["stock.picking"], FDomain()), 1);
		});
	}

	void UpgradeTests()
	{
		Run("sale lines: orders from before there were products keep one of each line, their totals and their state when the app is upgraded", []
		{ KeepOldOrders("sale"); });
		Run("sale lines: orders from before there were products keep theirs too when base, which has a part in every model, is upgraded first", []
		{ KeepOldOrders("base"); });
	}

	void OldOrderTests()
	{
		Run("sale lines: an upgrade gives old orders their company's warehouse and their customer's delivery address, and tells nobody", []
		{
			const FSaleWorld World;
			World.Receive(5);
			st_id Draft = 0;
			st_id Kept = 0;
			st_id Dock = 0;
			st_id AtHome = 0; // has no address but its own
			st_id Fetched = 0;
			st_id Line = 0;
			int64_t Told = 0;
			std::vector<st_id> Every; // a column just made is empty in each of them
			AsSystem([&](FEnv& Env)
			{
				const st_id Loner = Base::Create(Env["res.partner"], Env.Vals({{"name", "Loner"}, {"credit_limit", 10.0}})).Id();
				Draft = World.MakeOrder(Env).Id();
				Line = Base::Create(Env["sale.order.line"], Env.Vals({{"order_id", FValue::Ref(Draft)}, {"name", "Rug"}, {"price", 1.0}})).Id();
				Kept = Base::Create(Env["sale.order"], Env.Vals({{"partner_id", FValue::Ref(Loner)}, {"user_id", FValue::Ref(World.Sam)}})).Id();
				Dock = Base::Create(Env["res.partner"], Env.Vals({{"name", "Dock"}, {"type", "delivery"}, {"parent_id", FValue::Ref(World.Partner)}})).Id();
				Base::Create(Env["res.partner"], Env.Vals({{"name", "Second dock"}, {"type", "delivery"}, {"parent_id", FValue::Ref(World.Partner)}}));
				AtHome = Base::Create(Env["res.partner"], Env.Vals({{"name", "At home"}, {"credit_limit", 10.0}})).Id();
				Base::Create(Env["res.partner"], Env.Vals({{"name", "Its office"}, {"type", "contact"}, {"parent_id", FValue::Ref(AtHome)}}));
				Fetched = Base::Create(Env["sale.order"], Env.Vals({{"partner_id", FValue::Ref(AtHome)}, {"user_id", FValue::Ref(World.Sam)}})).Id();
				// The customer of one is no longer shared with the company that sold to them.
				const st_id Far = Base::Create(Env["res.company"], Env.Vals({{"name", "Far"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
				Base::Write(Env["res.partner"].Browse({Loner}), Env.Vals({{"company_ids", FValue::Ids(&Far, 1)}}));
				Base::Write(Base::Search(Env["ir.module.module"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "sale"}}), Env.Vals({{"latest_version", "1.0"}}));
				Told = Base::SearchCount(Env["sale.order.message"], FDomain());
				for (const FRecordset&& Order : Base::Search(Env["sale.order"], FDomain()))
				{
					Every.push_back(Order.Id());
				}
				Env.Commit();
			});
			for (const st_id Order : Every)
			{
				PutRaw("sale_order", Order, "partner_shipping_id", FValue());
				PutRaw("sale_order", Order, "warehouse_id", FValue());
			}
			std::string Why;
			CHECK(Host::Upgrade({"sale"}, Why));
			CHECK_EQ(Why, "");
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(OrderOf(Env, Draft).Related("partner_shipping_id").Id(), Dock);
				CHECK_EQ(OrderOf(Env, Draft).Related("warehouse_id").Id(), World.Warehouse);
				CHECK_EQ(OrderOf(Env, Fetched).Related("partner_shipping_id").Id(), AtHome);
				CHECK(OrderOf(Env, Kept).Get("warehouse_id").IsNull());
				CHECK_EQ(Base::SearchCount(Env["sale.order.message"], FDomain()), Told);
			});
			AsUser(World.Sam, [&](FEnv& Env) { // what is there is seen on the old order as on a new one
				const FRecordset Sold = Env["sale.order.line"].Browse({Line});
				Base::Write(Sold, Env.Vals({{"product_id", FValue::Ref(World.Product)}}));
				CHECK_EQ(NumberOf(Sold, "qty_available_today"), 5.0);
				CHECK(Sale::Confirm(OrderOf(Env, Draft)));
				CHECK_EQ(OpenTransfers(OrderOf(Env, Draft)).Related("partner_id").Id(), Dock);
			});
		});
	}

	void AppsSaleLineTestsEach()
	{
		ProductTests();
		ForSaleTests();
		TypingTests();
		UpgradeTests();
		OldOrderTests();
	}
} // namespace

extern const FArea AppsSaleLineTests;
constinit const FArea AppsSaleLineTests("sale lines", {}, AppsSaleLineTestsEach);
