// Purchase orders: their number, lines and totals; the states they go through and what each lets change; who may do what,
// in which company; two at once.
#include "Harness.h"
#include "PurchaseWorld.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "apps/StockEngineWorld.h"
#include "documents/Document.h"
#include "purchase/Purchase.h"
#include "worlds/LoginWorld.h"
#include "worlds/StockWorld.h"

#include <cstddef>
#include <string>
#include <vector>

#include <documents/Print.h>

using namespace Strata;
using namespace PurchaseWorld;

namespace
{
	void MakingTests()
	{
		Run("purchase: an order is numbered, starts as its maker's request, and adds up what its lines come to", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Keep(World.Nia, [&](FEnv& Env)
			{
				const FRecordset First = World.Request(Env, {{.Product = World.Product, .Quantity = 3, .Price = 1.115}, {.Product = World.Desk, .Quantity = 2, .Price = 10}});
				const FRecordset Second = World.Request(Env, {});
				CHECK_EQ(std::string(First.Get("name").AsStr()), "P00001");
				CHECK_EQ(std::string(Second.Get("name").AsStr()), "P00002");
				CHECK_EQ(StateOf(First), "draft");
				CHECK_EQ(First.Related("user_id").Id(), World.Nia);
				CHECK_EQ(First.Related("currency_id").Id(), Env.Company().Related("currency_id").Id());
				CHECK(First.Get("date_approve").IsNull());
				CHECK(!First.Get("date_order").IsNull());
				const FRecordset Lamps = LinesOf(First)[0];
				CHECK_EQ(std::string(Lamps.Get("name").AsStr()), "Lamp");
				CHECK_EQ(Lamps.Related("uom_id").Id(), World.Units);
				CHECK_EQ(Lamps.Get("price_subtotal").AsFloat(), 3.35); // 3.345, rounded as the currency is paid
				CHECK_EQ(First.Get("amount_untaxed").AsFloat(), 23.35);
				CHECK_EQ(Second.Get("amount_untaxed").AsFloat(), 0.0);
				Base::Write(Lamps, Env.Vals({{"discount", FValue(50.0)}}));
				CHECK_EQ(First.Get("amount_untaxed").AsFloat(), 21.67);
				Base::Unlink(Lamps);
				CHECK_EQ(First.Get("amount_untaxed").AsFloat(), 20.0);
			});
		});

		Run("purchase: the order is expected on the day of its first line, and on none without lines", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 1}, {.Product = World.Desk, .Quantity = 1}});
				const FRecordset Lines = LinesOf(Order);
				Base::Write(Lines[0], Env.Vals({{"date_planned", FValue(FDatetimeValue::Of(2027, 3, 9))}}));
				Base::Write(Lines[1], Env.Vals({{"date_planned", FValue(FDatetimeValue::Of(2027, 3, 4))}}));
				CHECK(Order.Get("date_planned").AsDatetime() == FDatetimeValue::Of(2027, 3, 4));
				Base::Unlink(Lines);
				CHECK(Order.Get("date_planned").IsNull());
			});
		});

		Run("purchase: a line is refused in a unit of another kind and for what is not bought", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Kilo = Env.Ref("stock.uom_kg").Id();
				CHECK_ERROR("Lamp is not measured in kg", World.Request(Env, {{.Product = World.Product, .Quantity = 1, .Price = 1, .Unit = Kilo}}));
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 0}, {.Product = World.Product, .Quantity = 2, .Price = 5, .Unit = World.Dozens}});
				const FRecordset Line = LinesOf(Order)[1];
				CHECK_EQ(Line.Related("uom_id").Id(), World.Dozens);
				CHECK_ERROR("is not measured in kg", Base::Write(Line, Env.Vals({{"uom_id", FValue::Ref(Kilo)}})));
				Base::Write(Line, Env.Vals({{"discount", FValue(100.0)}}));
				CHECK_EQ(Order.Get("amount_untaxed").AsFloat(), 0.0);
				Base::Write(Env["product.product"].Browse({World.Desk}), Env.Vals({{"purchase_ok", false}}));
				CHECK_ERROR("Desk is not a product that is bought", World.Request(Env, {{.Product = World.Desk, .Quantity = 1}}));
				const st_id Set = Base::Create(Env["product.product"], Env.Vals({{"name", "Set"}, {"type", "combo"}})).Id();
				CHECK_ERROR("Set is not a product that is bought", World.Request(Env, {{.Product = Set, .Quantity = 1}}));
			});
		});

		Run("purchase: a copy is a new request, with the lines and without what became of the first", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 2, .Price = 4}});
				Base::Write(LinesOf(Order), Env.Vals({{"date_planned", FValue(FDatetimeValue::Of(2020, 1, 1))}}));
				Base::Write(Order, Env.Vals({{"partner_ref", "A-1"}, {"origin", "Shop"}}));
				Order.Call(Purchase::ConfirmOrder);
				const FRecordset Again = Base::Copy(Order, Env.Vals());
				CHECK_EQ(StateOf(Again), "draft");
				CHECK_EQ(std::string(Again.Get("name").AsStr()), "P00002");
				CHECK(Again.Get("partner_ref").IsNull() && Again.Get("origin").IsNull() && Again.Get("date_approve").IsNull());
				CHECK_EQ(Again.Get("amount_untaxed").AsFloat(), 8.0);
				CHECK(Again.Get("date_planned").AsDatetime() > FDatetimeValue::Of(2025, 1, 1)); // the old day is over
			});
		});
	}

	void StateTests()
	{
		Run("purchase: an order is confirmed once, and a cancelled one is left as it is until it is a request again", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 1}});
				Order.Call(TMethod<bool()>("action_mark_sent"));
				CHECK_EQ(StateOf(Order), "sent");
				Order.Call(Purchase::ConfirmOrder);
				CHECK_EQ(StateOf(Order), "purchase");
				const FValue Confirmed = Order.Get("date_approve");
				CHECK(!Confirmed.IsNull());
				Order.Call(TMethod<bool()>("action_mark_sent"));
				Order.Call(Purchase::ConfirmOrder);
				CHECK_EQ(StateOf(Order), "purchase");
				CHECK(Order.Get("date_approve").AsDatetime() == Confirmed.AsDatetime());
				CHECK_ERROR("cancel it before you make it a request again", Order.Call(Purchase::ReopenOrder));
				Order.Call(Purchase::CancelOrder);
				CHECK_EQ(StateOf(Order), "cancel");
				Order.Call(Purchase::ConfirmOrder);
				CHECK_EQ(StateOf(Order), "cancel");
				Order.Call(Purchase::ReopenOrder);
				CHECK_EQ(StateOf(Order), "draft");
				CHECK(Order.Get("date_approve").IsNull());
				Order.Call(Purchase::ReopenOrder); // a request already
				CHECK_EQ(StateOf(Order), "draft");
			});
		});

		Run("purchase: what a confirmed, a locked and a cancelled order let change", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 1}});
				const FRecordset Line = LinesOf(Order);
				Base::Write(Order, Env.Vals({{"partner_id", FValue::Ref(World.Bolt)}}));
				CHECK_ERROR("only a confirmed order is locked", Order.Call(Purchase::LockOrder));
				Order.Call(Purchase::ConfirmOrder);
				CHECK_ERROR("is no request any more", Base::Write(Order, Env.Vals({{"partner_id", FValue::Ref(World.Acme)}})));
				CHECK_ERROR("is no request any more", Base::Write(Order, Env.Vals({{"currency_id", FValue::Ref(Env.Ref("base.EUR").Id())}})));
				Base::Write(Order, Env.Vals({{"partner_id", FValue::Ref(World.Bolt)}, {"partner_ref", "B-7"}})); // the same vendor is no change
				CHECK_ERROR("keeps its product and unit", Base::Write(Line, Env.Vals({{"product_id", FValue::Ref(World.Desk)}})));
				CHECK_ERROR("keeps its product and unit", Base::Write(Line, Env.Vals({{"uom_id", FValue::Ref(World.Dozens)}})));
				CHECK_ERROR("set its quantity to 0 instead", Base::Unlink(Line));
				CHECK_ERROR("cancel it before you delete it", Base::Unlink(Order));
				Base::Write(Line, Env.Vals({{"price_unit", FValue(3.0)}}));
				CHECK_EQ(Order.Get("amount_untaxed").AsFloat(), 3.0);

				Order.Call(Purchase::LockOrder);
				CHECK_EQ(StateOf(Order), "locked");
				CHECK_ERROR("its lines stay as they are", Base::Write(Line, Env.Vals({{"price_unit", FValue(4.0)}})));
				CHECK_ERROR("its lines stay as they are", Base::Create(Env["purchase.order.line"], Env.Vals({{"order_id", FValue::Ref(Order.Id())}, {"product_id", FValue::Ref(World.Desk)}})));
				{
					const auto Started = Env.WithContext({{"default_order_id", FValue::Ref(Order.Id())}});
					CHECK_ERROR("its lines stay as they are", Base::Create(Env["purchase.order.line"], Env.Vals({{"product_id", FValue::Ref(World.Desk)}})));
				}
				CHECK_ERROR("is locked", Order.Call(Purchase::CancelOrder));
				Order.Call(Purchase::UnlockOrder);
				CHECK_EQ(StateOf(Order), "purchase");
				Order.Call(Purchase::CancelOrder);
				CHECK_ERROR("its lines stay as they are", Base::Write(Line, Env.Vals({{"price_unit", FValue(4.0)}})));
				Base::Unlink(Order);
				CHECK(Order.Exists().IsEmpty() && Line.Exists().IsEmpty());
			});
		});

		Run("purchase: a line stays with its order", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 1}});
				const FRecordset Other = World.Request(Env, {});
				CHECK_ERROR("A line stays with its order", Base::Write(LinesOf(Order), Env.Vals({{"order_id", FValue::Ref(Other.Id())}})));
				Base::Write(LinesOf(Order), Env.Vals({{"product_id", FValue::Ref(World.Desk)}})); // while it is a request
				CHECK_EQ(LinesOf(Order).Related("product_id").Id(), World.Desk);
				CHECK_ERROR("cancel it before you delete it", Base::Unlink(Other));
			});
		});

		Run("purchase: a company may lock what it confirms, and only that one's is locked", []
		{
			const FPurchaseWorld World;
			CHECK_EQ(On(World.AsAdmin, "res.config.settings", "call/set_values", FJsonDoc{{"args", FJsonDoc::array({FJsonDoc{{"po_lock", "lock"}}})}}).Status, 200);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 1}});
				Order.Call(Purchase::ConfirmOrder);
				CHECK_EQ(StateOf(Order), "locked");
				CHECK(!Order.Get("date_approve").IsNull());
				const FRecordset Away = Base::Create(Env["purchase.order"], Env.Vals({{"partner_id", FValue::Ref(World.Acme)}, {"company_id", FValue::Ref(World.South)}}));
				CHECK_EQ(Away.Related("picking_type_id").Id(), World.SouthDock); // where that company receives
				Base::Create(Env["purchase.order.line"], Env.Vals({{"order_id", FValue::Ref(Away.Id())}, {"product_id", FValue::Ref(World.Product)}}));
				Away.Call(Purchase::ConfirmOrder);
				CHECK_EQ(StateOf(Away), "purchase");
			});
		});

		// Odoo's test_01_check_double_validation, with the amount itself beside it
		Run("purchase: an order worth as much as the company says waits for a Purchase administrator, in the company's own money", []
		{
			const FPurchaseWorld World;
			const auto Settle = [&](const FJsonDoc& Values)
			{ CHECK_EQ(On(World.AsAdmin, "res.config.settings", "call/set_values", FJsonDoc{{"args", FJsonDoc::array({Values})}}).Status, 200); };
			const auto StateNow = [&](st_id Order)
			{
				std::string State;
				AsSystem([&](const FEnv& Env)
				{ State = StateOf(OrderIn(Env, Order)); });
				return State;
			};
			const auto Asked = [&](double Price)
			{ return World.KeptRequest({{.Product = World.Product, .Quantity = 2, .Price = Price}}); };
			const auto Confirmed = [&](st_id Order)
			{
				CHECK_EQ(Press(World.AsBuyer, "button_confirm", Order).Status, 200);
				return StateNow(Order);
			};
			CHECK_EQ(Confirmed(Asked(5000)), "purchase"); // nothing is asked until the company says so
			Settle({{"po_order_approval", true}, {"po_double_validation_amount", 100.0}});
			CHECK_EQ(Confirmed(Asked(49.99)), "purchase");
			const st_id Large = Asked(50);
			CHECK_EQ(Confirmed(Large), "to approve");
			CHECK_EQ(Confirmed(Large), "to approve");
			CHECK_EQ(Press(World.AsBuyer, "button_approve", Large).Status, 403);
			CHECK_EQ(StateNow(Large), "to approve");
			AsSystem([&](const FEnv& Env)
			{ CHECK(OrderIn(Env, Large).Related("picking_ids").IsEmpty()); });
			CHECK_EQ(Press(World.AsAdmin, "button_approve", Large).Status, 200);
			CHECK_EQ(StateNow(Large), "purchase");
			AsSystem([&](const FEnv& Env)
			{
				CHECK_EQ(OrderIn(Env, Large).Related("picking_ids").Num(), 1U);
				CHECK(!OrderIn(Env, Large).Get("date_approve").IsNull());
			});
			const st_id Own = Asked(50);
			CHECK_EQ(Press(World.AsAdmin, "button_confirm", Own).Status, 200);
			CHECK_EQ(StateNow(Own), "purchase"); // who may approve need not ask themself
			// 90 in a currency of which one is worth two of the company's: 180 of its own
			const st_id Foreign = Asked(45);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Coins = Base::Create(Env["res.currency"], Env.Vals({{"name", "ZZD"}, {"symbol", "Z"}}));
				Base::Create(Env["res.currency.rate"], Env.Vals({{"currency_id", FValue::Ref(Coins.Id())}, {"rate", 0.5}, {"name", FValue(FDateValue::Of(2026, 1, 1))}, {"company_id", FValue::Ref(World.Company)}}));
				Base::Write(OrderIn(Env, Foreign), Env.Vals({{"currency_id", FValue::Ref(Coins.Id())}}));
				Env.Commit();
			});
			CHECK_EQ(Confirmed(Foreign), "to approve");
			CHECK_EQ(Press(World.AsBuyer, "button_cancel", Foreign).Status, 200);
			CHECK_EQ(StateNow(Foreign), "cancel");
		});

		Run("purchase: an order is delivered to an operation that receives, of its own company", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {});
				const auto Deliver = [&](st_id To)
				{
					Env.Atomic([&]
					{ Base::Write(Order, Env.Vals({{"picking_type_id", FValue::Ref(To)}})); });
				};
				CHECK_ERROR("an operation type that receives goods", Deliver(World.Deliveries));
				CHECK_ERROR("", Deliver(World.SouthDock));
				CHECK_EQ(Order.Related("picking_type_id").Id(), World.Receipts);
			});
		});

		Run("purchase: a request given to another company is delivered to that one's first warehouse, unless a place is named or it has one there", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Second = Base::Create(Env["stock.warehouse"], Env.Vals({{"name", "South Barn"}, {"code", "SBN"}, {"company_id", FValue::Ref(World.South)}})).Related("in_type_id").Id();
				const FRecordset Order = World.Request(Env, {});
				const FRecordset There = Base::Create(Env["purchase.order"], Env.Vals({{"partner_id", FValue::Ref(World.Acme)}, {"company_id", FValue::Ref(World.South)}, {"picking_type_id", FValue::Ref(Second)}}));
				CHECK(Base::Write(Order | There, Env.Vals({{"company_id", FValue::Ref(World.South)}})));
				CHECK_EQ(Order.Related("picking_type_id").Id(), World.SouthDock);
				CHECK_EQ(There.Related("picking_type_id").Id(), Second);
				Base::Write(Order, Env.Vals({{"company_id", FValue::Ref(World.Company)}, {"picking_type_id", FValue::Ref(World.Receipts)}}));
				CHECK_EQ(Order.Related("picking_type_id").Id(), World.Receipts);
			});
		});
	}

	void PeopleTests()
	{
		Run("purchase: a buyer makes and confirms orders, and unlocks and deletes none", []
		{
			const FPurchaseWorld World;
			const FRemote Made = On(World.AsBuyer, "purchase.order", "create", FJsonDoc{{"values", {{"partner_id", World.Acme}, {"picking_type_id", World.Receipts}, {"order_line", FJsonDoc::array({FJsonDoc::array({0, 0, {{"product_id", World.Product}, {"product_qty", 2}, {"price_unit", 6}}})})}}}});
			CHECK_EQ(Made.Status, 200);
			const st_id Order = Made.Body.at("id").get<st_id>();
			CHECK_EQ(Press(World.AsBuyer, "button_confirm", Order).Status, 200);
			CHECK_EQ(Press(World.AsBuyer, "button_lock", Order).Status, 200);
			CHECK_EQ(Press(World.AsBuyer, "button_unlock", Order).Status, 403);
			CHECK_EQ(On(World.AsBuyer, "purchase.order", "unlink", FJsonDoc{{"ids", {Order}}}).Status, 403);
			CHECK_EQ(Press(World.AsAdmin, "button_unlock", Order).Status, 200);
			CHECK_EQ(Press(World.AsBuyer, "button_cancel", Order).Status, 200);
			CHECK_EQ(On(World.AsBuyer, "purchase.order", "unlink", FJsonDoc{{"ids", {Order}}}).Status, 403);
			CHECK_EQ(On(World.AsAdmin, "purchase.order", "unlink", FJsonDoc{{"ids", {Order}}}).Status, 200);
		});

		Run("purchase: what the buttons decide is not written from outside", []
		{
			const FPurchaseWorld World;
			const st_id Order = World.KeptRequest({{.Product = World.Product, .Quantity = 1}});
			for (const FJsonDoc& Values : {FJsonDoc{{"state", "purchase"}}, FJsonDoc{{"name", "P1"}}, FJsonDoc{{"date_approve", "2026-01-01 00:00:00"}}, FJsonDoc{{"amount_untaxed", 1}}})
			{
				CHECK(On(World.AsAdmin, "purchase.order", "write", FJsonDoc{{"ids", {Order}}, {"values", Values}}).Status != 200);
			}
			FPurchaseWorld::Keep(World.Nia, [&](FEnv& Env)
			{ CHECK_EQ(StateOf(OrderIn(Env, Order)), "draft"); });
		});

		Run("purchase: who has no role of Purchase reads no order, and a buyer none of another company, told as one not there", []
		{
			const FPurchaseWorld World;
			const st_id Order = World.KeptRequest({{.Product = World.Product, .Quantity = 1}});
			const FJsonDoc Read{{"ids", {Order}}, {"fields", {"name"}}};
			for (const Server::FHeaders& Who : {World.AsClerk, World.AsOutsider})
			{
				CHECK_EQ(On(Who, "purchase.order", "read", Read).Status, 404); // not even that there are such things
				CHECK_EQ(Press(Who, "button_confirm", Order).Status, 404);
				CHECK_EQ(On(Who, "product.supplierinfo", "search_read", FJsonDoc{{"fields", {"price"}}}).Status, 404);
			}
			CHECK_EQ(On(World.AsBuyer, "purchase.order", "read", Read).Status, 200);

			const st_id Away = FPurchaseWorld::Make("purchase.order", {{"partner_id", FValue::Ref(World.Acme)}, {"company_id", FValue::Ref(World.South)}});
			const st_id Gone = Away + 1000;
			for (const char* Button : {"action_mark_sent", "button_confirm", "button_cancel", "button_draft", "button_lock"})
			{
				const FRemote Hidden = Press(World.AsBuyer, Button, Away);
				CHECK(Hidden.Status != 200);
				CHECK_EQ(SaidOf(Hidden, Away), SaidOf(Press(World.AsBuyer, Button, Gone), Gone));
			}
			const auto AddTo = [&](st_id Whose)
			{ return On(World.AsBuyer, "purchase.order.line", "create", FJsonDoc{{"values", {{"order_id", Whose}, {"product_id", World.Product}}}}); };
			CHECK(AddTo(Away).Status != 200);
			CHECK_EQ(SaidOf(AddTo(Away), Away), SaidOf(AddTo(Gone), Gone));
		});

		Run("purchase: two confirm at once, and a line changed meanwhile waits and is asked of the order as it is then", []
		{
			const FPurchaseWorld World;
			const st_id Order = World.KeptRequest({{.Product = World.Product, .Quantity = 1}});
			const auto Confirm = [&](FEnv& Env)
			{ OrderIn(Env, Order).Call(Purchase::ConfirmOrder); };
			CHECK_EQ(AtOnce(Confirm, Confirm, true, World.Nia, World.Nia), "");
			const auto Lock = [&](FEnv& Env)
			{ OrderIn(Env, Order).Call(Purchase::LockOrder); };
			const auto Raise = [&](FEnv& Env)
			{ Base::Write(LinesOf(OrderIn(Env, Order)), Env.Vals({{"product_qty", FValue(9.0)}})); };
			CHECK(Has(AtOnce(Lock, Raise, true, World.Nia, World.Nia), "its lines stay as they are"));
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(LinesOf(OrderIn(Env, Order)).Get("product_qty").AsFloat(), 1.0); });
		});
	}

	void ScreenTests()
	{
		Run("purchase: a buyer has the app's menu, forms and settings without an Inventory role, and nobody else has them", []
		{
			const FPurchaseWorld World;
			const FJsonDoc Menus = AskAs(World.AsBuyer, "GET", "/api/menus").Body;
			CHECK(HasMenu(Menus, {"Purchase", "Orders", "Requests for Quotation"}));
			CHECK(HasMenu(Menus, {"Purchase", "Orders", "Purchase Orders"}));
			CHECK(HasMenu(Menus, {"Purchase", "Products", "Products"}));
			CHECK(!HasMenu(Menus, {"Purchase", "Configuration"}));
			CHECK(HasMenu(AskAs(World.AsAdmin, "GET", "/api/menus").Body, {"Purchase", "Configuration", "Vendor Pricelists"}));
			CHECK(!HasMenu(Menus, {"Inventory"}));
			CHECK(!HasMenu(AskAs(World.AsClerk, "GET", "/api/menus").Body, {"Purchase"}));
			const std::string Mine = FPurchaseWorld::Screen(World.AsBuyer, "purchase.order", "form");
			CHECK(Has(Mine, "button_confirm"));
			CHECK(!Has(Mine, "button_unlock"));
			CHECK(Has(FPurchaseWorld::Screen(World.AsAdmin, "purchase.order", "form"), "button_unlock"));
			CHECK(Has(FPurchaseWorld::Screen(World.AsBuyer, "product.product", "form"), "seller_ids"));
			CHECK(!Has(FPurchaseWorld::Screen(World.AsClerk, "product.product", "form"), "seller_ids"));
		});
	}

	void PaperTests()
	{
		Run("purchase: an order is printed as what it is, with prices once it is more than a request, and by nobody else", []
		{
			const FPurchaseWorld World;
			const st_id Order = World.KeptRequest({{.Product = World.Product, .Quantity = 2, .Price = 7}});
			std::string Layout;
			st_id Document = 0;
			AsSystem([&](FEnv& Env)
			{
				Document = Env.Ref("purchase.document_purchase_order").Id();
				Layout = std::string(Base::GetView(Env["purchase.order"], Document, "document").Get("arch").AsStr());
			});
			const auto IsPrintedAs = [&](const char* Title, size_t Columns, size_t Totals)
			{
				const FRemote Printed = On(World.AsBuyer, "purchase.order", "print", FJsonDoc{{"ids", {Order}}, {"document", Document}});
				CHECK_EQ(Printed.Status, 200);
				CHECK_EQ(Printed.Body["name"], FJsonDoc(std::string(Title) + " P00001.pdf"));
				AsSystem([&](FEnv& Env)
				{
					std::vector<size_t> Tables;
					size_t Sums = 0;
					for (const Documents::FPart& Part : Documents::Fill(OrderIn(Env, Order), Layout).Parts)
					{
						if (Part.Kind == Documents::FPart::EKind::Table)
						{
							Tables.push_back(Part.Columns.size());
							CHECK_EQ(Part.Rows.size(), size_t{1});
						}
						Sums += Part.Kind == Documents::FPart::EKind::Totals ? 1 : 0;
					}
					CHECK(Tables == std::vector<size_t>{Columns});
					CHECK_EQ(Sums, Totals);
				});
			};
			IsPrintedAs("Request for Quotation", 4, 0);
			CHECK_EQ(Press(World.AsBuyer, "action_mark_sent", Order).Status, 200);
			IsPrintedAs("Request for Quotation", 4, 0);
			CHECK_EQ(Press(World.AsBuyer, "button_confirm", Order).Status, 200);
			IsPrintedAs("Purchase Order", 6, 1); // its Discount is left out while no line has one
			CHECK_EQ(Press(World.AsBuyer, "button_lock", Order).Status, 200);
			IsPrintedAs("Purchase Order", 6, 1);
			CHECK_EQ(Press(World.AsAdmin, "button_unlock", Order).Status, 200);
			CHECK_EQ(Press(World.AsBuyer, "button_cancel", Order).Status, 200);
			IsPrintedAs("Cancelled Order", 6, 1);
			CHECK_EQ(On(World.AsClerk, "purchase.order", "print", FJsonDoc{{"ids", {Order}}, {"document", Document}}).Status, 404);
		});
	}

	void AppsPurchaseTestsEach()
	{
		MakingTests();
		StateTests();
		PeopleTests();
		ScreenTests();
		PaperTests();
	}
} // namespace

extern const FArea AppsPurchaseTests;
constinit const FArea AppsPurchaseTests("purchase", {}, AppsPurchaseTestsEach);
