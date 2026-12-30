// What a change of an order does beside its quantities: the warehouse a salesperson's order starts in, the transfers that
// follow a new address or lead time, and the notes that say who asked for what. Each as Odoo 20 does it.
#include "Harness.h"
#include "SaleStockWorld.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "apps/StockEngineWorld.h"
#include "sale/Sale.h"
#include "worlds/LoginWorld.h"

#include <cstdint>
#include <string>
#include <vector>

using namespace Strata;
using namespace SaleStockWorld;

namespace
{
	// How many notes of a record say this.
	uint32_t NotesSaying(const FRecordset& Record, const std::string& Words)
	{
		return Record.Related("message_ids").Filtered([&](const FRecordset& Note)
		{ return Has(std::string(Note.Get("body").AsStr()), Words); })
		    .Num();
	}

	void WarehouseTests()
	{
		Run("sale follow: an order starts in the warehouse its salesperson works in, else in the company's first", []
		{
			const FSaleWorld World;
			const st_id Placed = World.Sold(1);
			st_id First = 0;
			st_id Other = 0;
			AsSystem([&](FEnv& Env)
			{
				const auto OrderBy = [&](st_id Salesperson)
				{ return Base::Create(Env["sale.order"], Env.Vals({{"partner_id", FValue::Ref(World.Partner)}, {"user_id", Salesperson == 0 ? FValue() : FValue::Ref(Salesperson)}})).Related("warehouse_id").Id(); };
				First = OrderBy(World.Sam);
				const FRecordset Far = Base::Create(Env["stock.warehouse"], Env.Vals({{"name", "Far"}, {"code", "FAR"}}));
				CHECK_EQ(OrderBy(World.Sam), First);
				Base::Write(Env["res.users"].Browse({World.Sam}), Env.Vals({{"property_warehouse_id", FValue::Ref(Far.Id())}}));
				Other = Far.Id();
				CHECK_EQ(OrderBy(World.Sam), Other);
				CHECK_EQ(OrderBy(World.Sal), First);
				CHECK_EQ(OrderBy(0), First);
				Env.Commit();
			});
			// Whoever types the order is not asked: the salesperson's counts, also for one who has no role in Inventory.
			const auto Typed = [&](const FJsonDoc& Order)
			{ return On(World.AsAdmin, "sale.order", "onchange", FJsonDoc{{"id", Order}, {"values", {{"user_id", World.Sam}}}, {"field", "user_id"}}).Body["value"]["warehouse_id"]; };
			CHECK_EQ(Typed(nullptr), Other);
			CHECK_EQ(Typed(Placed), First); // a confirmed order stays where it is
			FSaleWorld::Keep(World.Sam, [&](const FEnv& Env)
			{ CHECK_EQ(std::string(World.MakeOrder(Env).Related("warehouse_id").Get("name").AsStr()), "Far"); });
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Base::Search(Env["stock.warehouse"], FDomain{{.Field = "code", .OperatorCode = ST_EQ, .Value = "FAR"}}), Env.Vals({{"active", false}}));
				CHECK(std::string(World.MakeOrder(Env).Related("warehouse_id").Get("code").AsStr()) != "FAR");
			});
		});
	}

	void AddressTests()
	{
		Run("sale follow: a new address is written on every open transfer of the order, the pick too, and on none that is done", []
		{
			const FSaleWorld World("pick_ship");
			World.Receive(10);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				World.AddLine(Order, 5);
				Sale::Confirm(Order);
				Do(Order, 2, "internal");
				const FRecordset Done = Order.Sudo().Related("picking_ids").Filtered([](const FRecordset& Transfer)
				{ return StateOf(Transfer) == "done"; });
				CHECK_EQ(Done.Num(), 1U);
				CHECK_EQ(OpenTransfers(Order).Num(), 2U); // the rest of the pick, and the delivery of what is picked
				const st_id Other = Base::Create(Env["res.partner"], Env.Vals({{"name", "Neighbour"}})).Id();
				Base::Write(Order, Env.Vals({{"partner_shipping_id", FValue::Ref(Other)}}));
				for (const FRecordset&& Transfer : OpenTransfers(Order))
				{
					CHECK_EQ(Transfer.Related("partner_id").Id(), Other);
				}
				CHECK(Done.Related("partner_id").Id() != Other);
			});
		});

		Run("sale follow: another lead time moves the day that was promised, not the one the warehouse planned", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				const FRecordset Line = World.AddLine(Order, 5);
				Sale::Confirm(Order);
				const FDatetimeValue Confirmed = Order.Get("date_confirmed").AsDatetime();
				const FDatetimeValue Planned = Line.Related("move_ids").Get("date").AsDatetime();
				Base::Write(Line, Env.Vals({{"customer_lead", 9}}));
				CHECK(Line.Related("move_ids").Get("date").AsDatetime() == Planned);
				CHECK(Line.Related("move_ids").Get("date_deadline").AsDatetime() == Confirmed.AddDays(9));
			});
		});
	}

	void NoteTests()
	{
		Run("sale follow: a confirmed order says below which quantity was changed and what was added, a draft says neither", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				const FRecordset Line = World.AddLine(Order, 5);
				const auto Ask = [&](const FRecordset& Lines, double Quantity)
				{ Base::Write(Lines, Env.Vals({{"product_uom_qty", FValue(Quantity)}})); };
				Ask(Line, 4);
				CHECK_EQ(NotesSaying(Order, "quantity was changed"), 0U);
				CHECK_EQ(NotesSaying(Order, "Added to the order"), 0U);
				Sale::Confirm(Order);
				CHECK_EQ(NotesSaying(Order, "quantity was changed"), 0U);
				Ask(Line, 4); // the same
				CHECK_EQ(NotesSaying(Order, "quantity was changed"), 0U);
				const FRecordset Added = World.AddLine(Order, 2, World.Desk);
				CHECK_EQ(NotesSaying(Order, "Added to the order: Desk"), 1U);
				Ask(Line | Added, 7); // both in one step: one note
				CHECK_EQ(NotesSaying(Order, "quantity was changed"), 1U);
				CHECK_EQ(NotesSaying(Order, "Lamp: 4 -> 7, delivered 0"), 1U);
				CHECK_EQ(NotesSaying(Order, "Desk: 2 -> 7, delivered 0"), 1U);
				Base::Write(Line, Env.Vals({{"price", 3.0}})); // as Odoo: of a price nothing is said
				CHECK_EQ(NotesSaying(Order, "quantity was changed"), 1U);
			});
		});
	}

	void RouteTests()
	{
		// Odoo's test_multiple_warehouses_generate_multiple_pickings
		Run("sale follow: a line with the route of another warehouse is delivered from there, the others from the order's own", []
		{
			const FSaleWorld World;
			World.Receive(9);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Far = Base::Create(Env["stock.warehouse"], Env.Vals({{"name", "Far"}, {"code", "FAR"}}));
				const FRecordset FarRoute = Far.Related("delivery_route_id");
				const FRecordset Order = World.MakeOrder(Env);
				const st_id Own = Order.Related("warehouse_id").Id();
				const FRecordset Here = World.AddLine(Order, 2);
				const FRecordset There = World.AddLine(Order, 3);
				const auto GiveRoutes = [&](const FRecordset& Line, const std::vector<st_id>& Routes)
				{ Base::Write(Line, Env.Vals({{"route_ids", FValue::Ids(Routes)}})); };
				GiveRoutes(There, {FarRoute.Id()});
				CHECK_EQ(There.Get("qty_available_today").AsFloat(), 0.0); // of the warehouse it leaves from
				CHECK_EQ(Here.Get("qty_available_today").AsFloat(), 9.0);
				GiveRoutes(Here, {FarRoute.Id(), Order.Related("warehouse_id").Related("delivery_route_id").Id()}); // the order's own goes before
				Sale::Confirm(Order);
				const FRecordset Deliveries = OpenTransfers(Order);
				CHECK_EQ(Deliveries.Num(), 2U);
				const auto Leaves = [](const FRecordset& Line)
				{ return Line.Related("move_ids").Related("location_id").Related("warehouse_id").Id(); };
				CHECK_EQ(Leaves(Here), Own);
				CHECK_EQ(Leaves(There), Far.Id());
				// More of it with another route is another move; with the same route the open one asks for more.
				Base::Write(There, Env.Vals({{"product_uom_qty", 4.0}}));
				CHECK_EQ(There.Related("move_ids").Num(), 1U);
				GiveRoutes(There, {});
				CHECK_EQ(There.Related("move_ids").Num(), 1U); // the route alone moves nothing
				Base::Write(There, Env.Vals({{"product_uom_qty", 6.0}}));
				CHECK_EQ(There.Related("move_ids").Num(), 2U);
				CHECK_EQ(OpenDemand(Order, "outgoing"), 8.0); // with the two from here
			});
		});

		Run("sale follow: the route of another company is refused, and a line made to order is not warned about", []
		{
			const FSaleWorld World;
			st_id Theirs = 0;
			st_id ToOrder = 0;
			st_id Id = 0;
			AsSystem([&](FEnv& Env)
			{
				Theirs = Base::Create(Env["stock.route"], Env.Vals({{"name", "Their way"}, {"company_id", FValue::Ref(World.South)}})).Id();
				ToOrder = Env.Ref("stock.route_warehouse0_mto").Id();
				CHECK(Env["stock.route"].Browse({ToOrder}).Get("sale_selectable").AsBool());
				const FRecordset Order = World.MakeOrder(Env);
				const FRecordset Line = World.AddLine(Order, 1);
				Id = Line.Id();
				CHECK_ERROR("Their way is a route of another company", Env.Atomic([&]
				{ Base::Write(Line, Env.Vals({{"route_ids", FValue::Ids(&Theirs, 1)}})); }));
				CHECK(Line.Related("route_ids").IsEmpty());
				Env.Commit();
			});
			AsUser(World.Sam, [&](FEnv& Env)
			{ CHECK_ACCESS("does not exist, or you may not", Base::Write(Env["sale.order.line"].Browse({Id}), Env.Vals({{"route_ids", FValue::Ids(&Theirs, 1)}}))); });
			const auto Typed = [&](const std::vector<st_id>& Routes)
			{ return On(World.AsSam, "sale.order.line", "onchange", FJsonDoc{{"values", {{"product_id", World.Product}, {"product_uom_qty", 5}, {"name", "Lamp"}, {"route_ids", Routes}}}, {"field", "product_uom_qty"}, {"context", {{"warehouse_id", World.Warehouse}}}}).Body; };
			CHECK(!Typed({})["warning"].is_null());
			const FJsonDoc MadeToOrder = Typed({ToOrder});
			CHECK(!MadeToOrder.contains("warning") || MadeToOrder["warning"].is_null());
		});
	}

	void AppsSaleFollowTestsEach()
	{
		RouteTests();
		WarehouseTests();
		AddressTests();
		NoteTests();
	}
} // namespace

extern const FArea AppsSaleFollowTests;
constinit const FArea AppsSaleFollowTests("sale follow", {}, AppsSaleFollowTestsEach);
