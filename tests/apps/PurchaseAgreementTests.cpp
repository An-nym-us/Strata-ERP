// Purchase agreements: blanket orders whose prices hold while they are confirmed, templates, and the requests made of both.
// The scenarios are those Odoo tests its own agreements with.
#include "Harness.h"
#include "PurchaseWorld.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "purchase/Purchase.h"
#include "stock/StockSteps.h"
#include "worlds/LoginWorld.h"
#include "worlds/StockWorld.h"

#include <purchase_requisition/PurchaseAgreement.h>

#include <functional>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;
using namespace PurchaseWorld;

namespace
{
	struct FAgreementWorld : FPurchaseWorld
	{
		FAgreementWorld() noexcept(false)
		{
			std::string Why;
			if (!Install({"purchase_requisition"}, &Why))
			{
				throw FError("The agreements could not be installed: " + Why);
			}
		}
		FAgreementWorld(const FAgreementWorld&) = delete;
		FAgreementWorld& operator=(const FAgreementWorld&) = delete;
		FAgreementWorld(FAgreementWorld&&) = delete;
		FAgreementWorld& operator=(FAgreementWorld&&) = delete;
		~FAgreementWorld() = default;

		// An agreement with Acme on these products: its id.
		[[nodiscard]] st_id Agreed(const std::vector<FAsked>& Lines, FStockValues More = {}) const
		{
			st_id Made = 0;
			Keep(Nia, [&](FEnv& Env)
			{
				FVals Values = Env.Vals({{"vendor_id", FValue::Ref(Acme)}, {"company_id", FValue::Ref(Company)}, {"picking_type_id", FValue::Ref(Receipts)}});
				for (const auto& Given : More)
				{
					Values.Set(Given.first, Given.second);
				}
				const FRecordset Agreement = Base::Create(Env["purchase.requisition"], Values);
				for (const FAsked& One : Lines)
				{
					AddTo(Agreement, One);
				}
				Made = Agreement.Id();
			});
			return Made;
		}
		static FRecordset AddTo(const FRecordset& Agreement, const FAsked& One)
		{
			const FEnv Env = Agreement.Env();
			FVals Values = Env.Vals({{"requisition_id", FValue::Ref(Agreement.Id())}, {"product_id", FValue::Ref(One.Product)}, {"product_qty", FValue(One.Quantity)}});
			if (One.Price > 0)
			{
				Values.Set("price_unit", FValue(One.Price));
			}
			if (One.Unit != 0)
			{
				Values.Set("uom_id", FValue::Ref(One.Unit));
			}
			return Base::Create(Env["purchase.requisition.line"], Values);
		}
		// Runs a step on an agreement as the buyer, and keeps what it did.
		void With(st_id Id, const std::function<void(const FRecordset&)>& Step) const
		{
			Keep(Nia, [&](FEnv& Env)
			{ Step(Env["purchase.requisition"].Browse({Id})); });
		}
		[[nodiscard]] st_id Confirmed(const std::vector<FAsked>& Lines, FStockValues More = {}) const
		{
			const st_id Id = Agreed(Lines, More);
			With(Id, [](const FRecordset& Agreement)
			{ Agreement.Call(Agreement::Confirm); });
			return Id;
		}
		// A request made of the agreement by its button: its id.
		[[nodiscard]] st_id Quoted(st_id Id) const
		{
			st_id Made = 0;
			With(Id, [&](const FRecordset& Agreement)
			{ Made = Agreement.Call(Agreement::NewQuotation).Get("res_id").AsInt(); });
			return Made;
		}
		[[nodiscard]] FRemote Pressed(const Server::FHeaders& Who, const char* Button, st_id Id) const
		{
			return On(Who, "purchase.requisition", std::string("call/") + Button, FJsonDoc{{"ids", {Id}}});
		}
	};

	// What the vendors charge because of agreements.
	FRecordset PricesIn(const FEnv& Env)
	{
		return Base::Search(Env["product.supplierinfo"], FDomain{{.Field = "purchase_requisition_line_id", .OperatorCode = ST_NE, .Value = FValue()}}.OrderBy("id"));
	}
	FRecordset LineOf(const FRecordset& Order, st_id Product)
	{
		return LinesOf(Order).Filtered([Product](const FRecordset& Line)
		{ return Line.Related("product_id").Id() == Product; });
	}
	std::string AgreementName(const FRecordset& Agreement)
	{
		return std::string(Agreement.Get("name").AsStr());
	}
	std::string StateIn(const FRecordset& Record)
	{
		return std::string(Record.Get("state").AsStr());
	}

	void BlanketTests()
	{
		Run("purchase agreements: a blanket order's prices are the vendor's while it is confirmed, and gone once it is closed", []
		{
			const FAgreementWorld World;
			const st_id Id = World.Agreed({{.Product = World.Product, .Quantity = 26, .Price = 34}, {.Product = World.Desk, .Quantity = 26, .Price = 62}});
			World.With(Id, [&](const FRecordset& Agreement)
			{
				CHECK(Has(AgreementName(Agreement), "BO0"));
				CHECK(PricesIn(Agreement.Env()).IsEmpty());
				Agreement.Call(Agreement::Confirm);
				Agreement.Call(Agreement::Confirm); // the second of two finds nothing left to do
				const FRecordset Prices = PricesIn(Agreement.Env());
				CHECK_EQ(Prices.Num(), 2);
				CHECK_EQ(Prices[0].Get("price").AsFloat(), 34.0);
				CHECK_EQ(Prices[1].Get("price").AsFloat(), 62.0);
				CHECK_EQ(Prices[1].Related("product_id").Id(), World.Desk);
				CHECK_EQ(Prices[0].Related("partner_id").Id(), World.Acme);
				CHECK_EQ(Prices[0].Related("company_id").Id(), World.Company);
				Agreement.Call(Agreement::Close);
				CHECK_EQ(StateIn(Agreement), "done");
				CHECK(PricesIn(Agreement.Env()).IsEmpty());
				CHECK_ERROR("is closed", Agreement.Call(Agreement::Cancel));
				CHECK_ERROR("only a cancelled agreement", Agreement.Call(Agreement::Reopen));
			});
		});

		Run("purchase agreements: a blanket order is confirmed with a vendor, prices and quantities only", []
		{
			const FAgreementWorld World;
			World.With(World.Agreed({{.Product = World.Product, .Quantity = 1}}), [](const FRecordset& Agreement)
			{ CHECK_ERROR("has no price", Agreement.Call(Agreement::Confirm)); });
			World.With(World.Agreed({{.Product = World.Product, .Quantity = 0, .Price = 2}}), [](const FRecordset& Agreement)
			{ CHECK_ERROR("has no quantity", Agreement.Call(Agreement::Confirm)); });
			World.With(World.Agreed({{.Product = World.Product, .Quantity = 1, .Price = 2}}, {{"vendor_id", FValue()}}), [](const FRecordset& Agreement)
			{ CHECK_ERROR("choose the vendor", Agreement.Call(Agreement::Confirm)); });
			AsSystem([](const FEnv& Env)
			{ CHECK(PricesIn(Env).IsEmpty()); });
		});

		Run("purchase agreements: a request made of a blanket order goes to its vendor at its price, and is counted once it is an order", []
		{
			const FAgreementWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 50);
			const st_id Id = World.Confirmed({{.Product = World.Product, .Quantity = 100, .Price = 21}});
			const st_id Made = World.Quoted(Id);
			World.With(Id, [&](const FRecordset& Agreement)
			{
				const FRecordset Order = OrderIn(Agreement.Env(), Made);
				CHECK_EQ(Order.Related("partner_id").Id(), World.Acme);
				CHECK_EQ(Order.Get("origin").AsStr(), Agreement.Get("name").AsStr());
				CHECK_EQ(Order.Related("picking_type_id").Id(), World.Receipts);
				const FRecordset Line = LinesOf(Order);
				CHECK_EQ(Line.Num(), 1);
				CHECK_EQ(Line.Get("product_qty").AsFloat(), 0.0); // the buyer says how many of the hundred
				CHECK_EQ(Line.Get("price_unit").AsFloat(), 21.0);
				CHECK_ERROR("asks for nothing yet", Order.Call(Purchase::ConfirmOrder));
				Base::Write(Line, Agreement.Env().Vals({{"product_qty", FValue(10.0)}}));
				CHECK_EQ(Line.Get("price_unit").AsFloat(), 21.0); // whatever the quantity
				CHECK_EQ(Agreement.Related("line_ids").Get("qty_ordered").AsFloat(), 0.0);
				Order.Call(Purchase::ConfirmOrder);
				CHECK_EQ(Agreement.Related("line_ids").Get("qty_ordered").AsFloat(), 10.0);
				CHECK_EQ(Agreement.Get("order_count").AsInt(), 1);
			});
		});

		Run("purchase agreements: what a confirmed blanket order says of a product, the vendor's price says too", []
		{
			const FAgreementWorld World;
			const st_id Id = World.Confirmed({{.Product = World.Product, .Quantity = 5, .Price = 21}});
			World.With(Id, [&](const FRecordset& Agreement)
			{
				const FEnv Env = Agreement.Env();
				const FRecordset Added = FAgreementWorld::AddTo(Agreement, {.Product = World.Desk, .Quantity = 14, .Price = 10});
				CHECK_EQ(PricesIn(Env).Num(), 2);
				CHECK_EQ(PricesIn(Env)[1].Get("price").AsFloat(), 10.0);
				Base::Write(Added, Env.Vals({{"product_id", FValue::Ref(World.Product)}, {"uom_id", FValue::Ref(World.Dozens)}, {"price_unit", FValue(120.0)}}));
				const FRecordset Changed = PricesIn(Env)[1];
				CHECK_EQ(Changed.Related("product_id").Id(), World.Product);
				CHECK_EQ(Changed.Related("uom_id").Id(), World.Dozens);
				CHECK_EQ(Changed.Get("price").AsFloat(), 120.0);
				CHECK_ERROR("has no price", Env.Atomic([&]
				{ Base::Write(Added, Env.Vals({{"price_unit", FValue(0.0)}})); }));
				CHECK_ERROR("has no price", Env.Atomic([&]
				{ FAgreementWorld::AddTo(Agreement, {.Product = World.Desk, .Quantity = 1}); }));
				Base::Unlink(Added);
				CHECK_EQ(PricesIn(Env).Num(), 1);
				CHECK_ERROR("vendor and currency stay", Base::Write(Agreement, Env.Vals({{"vendor_id", FValue::Ref(World.Bolt)}})));
				CHECK_ERROR("type and company stay", Base::Write(Agreement, Env.Vals({{"requisition_type", "purchase_template"}})));
			});
		});

		Run("purchase agreements: a price by the dozen is a twelfth of it for each", []
		{
			const FAgreementWorld World;
			const st_id Id = World.Confirmed({{.Product = World.Product, .Quantity = 10, .Price = 120, .Unit = World.Dozens}});
			st_id Pieces = 0;
			World.With(Id, [&](const FRecordset& Agreement)
			{
				const FEnv Env = Agreement.Env();
				Pieces = Env["product.product"].Browse({World.Product}).Related("uom_id").Id();
				const FRecordset Order = Base::Create(Env["purchase.order"], Env.Vals({{"partner_id", FValue::Ref(World.Acme)}, {"company_id", FValue::Ref(World.Company)}}));
				Base::Create(Env["purchase.order.line"], Env.Vals({{"order_id", FValue::Ref(Order.Id())}, {"product_id", FValue::Ref(World.Product)}, {"product_qty", FValue(24.0)}, {"uom_id", FValue::Ref(Pieces)}}));
				Base::Write(Order, Env.Vals({{"requisition_id", FValue::Ref(Id)}}));
				CHECK_EQ(LinesOf(Order).Num(), 1); // what it asks for already is not put on twice
				CHECK_EQ(LinesOf(Order).Get("price_unit").AsFloat(), 10.0);
				CHECK_EQ(LinesOf(Order).Get("product_qty").AsFloat(), 24.0);
				Order.Call(Purchase::ConfirmOrder);
				CHECK_EQ(Agreement.Related("line_ids").Get("qty_ordered").AsFloat(), 2.0); // dozens
			});
		});

		Run("purchase agreements: two agreements about one product keep their prices and their counts apart", []
		{
			const FAgreementWorld World;
			const st_id Dear = World.Confirmed({{.Product = World.Product, .Quantity = 100, .Price = 50}});
			const st_id Cheap = World.Confirmed({{.Product = World.Product, .Quantity = 100, .Price = 40}});
			const st_id Made = World.Quoted(Dear);
			World.With(Dear, [&](const FRecordset& Agreement)
			{
				const FRecordset Order = OrderIn(Agreement.Env(), Made);
				CHECK_EQ(LinesOf(Order).Get("price_unit").AsFloat(), 50.0);
				Base::Write(LinesOf(Order), Agreement.Env().Vals({{"product_qty", FValue(10.0)}}));
				CHECK_EQ(LinesOf(Order).Get("price_unit").AsFloat(), 50.0);
				Order.Call(Purchase::ConfirmOrder);
				CHECK_EQ(Agreement.Related("line_ids").Get("qty_ordered").AsFloat(), 10.0);
				CHECK_EQ(Agreement.Env()["purchase.requisition"].Browse({Cheap}).Related("line_ids").Get("qty_ordered").AsFloat(), 0.0);
			});
			const st_id First = World.Quoted(Dear);
			const st_id Second = World.Quoted(Cheap);
			const FRemote Merged = On(World.AsBuyer, "purchase.order", "call/action_merge_requests", FJsonDoc{{"ids", {First, Second}}});
			CHECK_EQ(Merged.Status, 422);
			World.With(Dear, [&](const FRecordset& Agreement)
			{ CHECK_EQ(StateIn(OrderIn(Agreement.Env(), First)) + StateIn(OrderIn(Agreement.Env(), Second)), "draftdraft"); });
		});
	}

	void EndTests()
	{
		Run("purchase agreements: cancelling one cancels its drafts alone, and it can start again", []
		{
			const FAgreementWorld World;
			const st_id Id = World.Confirmed({{.Product = World.Product, .Quantity = 5, .Price = 21}});
			const st_id Draft = World.Quoted(Id);
			const st_id Sent = World.Quoted(Id);
			CHECK_EQ(Press(World.AsBuyer, "action_mark_sent", Sent).Status, 200);
			World.With(Id, [&](const FRecordset& Agreement)
			{
				CHECK_ERROR("still has the open request", Agreement.Call(Agreement::Close));
				CHECK_ERROR("neither a draft nor cancelled", Base::Unlink(Agreement));
				Agreement.Call(Agreement::Cancel);
				CHECK_EQ(StateIn(OrderIn(Agreement.Env(), Draft)), "cancel");
				CHECK_EQ(StateIn(OrderIn(Agreement.Env(), Sent)), "sent");
				CHECK(PricesIn(Agreement.Env()).IsEmpty());
				CHECK_ERROR("is not confirmed", Agreement.Call(Agreement::NewQuotation));
				CHECK_ERROR("lines stay as they are", Base::Write(Agreement.Related("line_ids"), Agreement.Env().Vals({{"price_unit", FValue(3.0)}})));
				Agreement.Call(Agreement::Reopen);
				CHECK_EQ(StateIn(Agreement), "draft");
				Base::Unlink(Agreement);
			});
		});

		Run("purchase agreements: one cannot end before it begins", []
		{
			const FAgreementWorld World;
			World.With(World.Agreed({}), [](const FRecordset& Agreement)
			{
				const FDateValue Day = FDateValue::Today();
				Base::Write(Agreement, Agreement.Env().Vals({{"date_start", FValue(Day)}, {"date_end", FValue(Day)}}));
				CHECK_ERROR("before it begins", Base::Write(Agreement, Agreement.Env().Vals({{"date_end", FValue(Day + (-1))}})));
			});
		});

		Run("purchase agreements: a request made before the agreement begins is for the day it does", []
		{
			const FAgreementWorld World;
			const FDateValue Begins = FDateValue::Today() + 30;
			const st_id Made = World.Quoted(World.Confirmed({{.Product = World.Product, .Quantity = 5, .Price = 21}}, {{"date_start", FValue(Begins)}}));
			AsSystem([&](const FEnv& Env)
			{ CHECK_EQ(OrderIn(Env, Made).Get("date_order").AsDatetime().Date().ToString(), Begins.ToString()); });
		});
	}

	void TemplateTests()
	{
		Run("purchase agreements: a template takes the vendor's price and gives its quantities along", []
		{
			const FAgreementWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 15, {{"min_qty", FValue(2.0)}});
			const st_id Id = World.Agreed({{.Product = World.Product, .Quantity = 2}, {.Product = World.Desk, .Quantity = 1}}, {{"requisition_type", "purchase_template"}});
			World.With(Id, [&](const FRecordset& Agreement)
			{
				CHECK(Has(AgreementName(Agreement), "PT0"));
				const FRecordset Lines = Agreement.Related("line_ids");
				CHECK_EQ(Lines[0].Get("price_unit").AsFloat(), 15.0);
				CHECK_EQ(Lines[1].Get("price_unit").AsFloat(), 0.0); // nobody has a price for it
				Base::Write(Lines[0], Agreement.Env().Vals({{"product_qty", FValue(1.0)}}));
				CHECK_EQ(Lines[0].Get("price_unit").AsFloat(), 0.0); // they sell two at least
				Base::Write(Lines[0], Agreement.Env().Vals({{"product_qty", FValue(2.0)}}));
				Agreement.Call(Agreement::Confirm);
				CHECK(PricesIn(Agreement.Env()).IsEmpty()); // a template sets no prices
			});
			const st_id Made = World.Quoted(Id);
			World.With(Id, [&](const FRecordset& Agreement)
			{
				const FRecordset Order = OrderIn(Agreement.Env(), Made);
				CHECK_EQ(LineOf(Order, World.Product).Get("product_qty").AsFloat(), 2.0);
				CHECK_EQ(LineOf(Order, World.Product).Get("price_unit").AsFloat(), 15.0);
				CHECK_EQ(LineOf(Order, World.Desk).Get("product_qty").AsFloat(), 1.0);
			});
		});

		Run("purchase agreements: a template for any vendor asks for one first", []
		{
			const FAgreementWorld World;
			const st_id Id = World.Confirmed({{.Product = World.Product, .Quantity = 3, .Price = 7}}, {{"requisition_type", "purchase_template"}, {"vendor_id", FValue()}});
			const FRemote Opened = World.Pressed(World.AsBuyer, "action_new_quotation", Id);
			CHECK_EQ(Opened.Status, 200);
			CHECK(Has(Opened.Body.at("result").at("defaults").at("default_requisition_id").dump(), std::to_string(Id)));
			World.With(Id, [&](const FRecordset& Agreement)
			{
				const FEnv Env = Agreement.Env();
				const FRecordset Order = Base::Create(Env["purchase.order"], Env.Vals({{"partner_id", FValue::Ref(World.Bolt)}, {"requisition_id", FValue::Ref(Id)}}));
				CHECK_EQ(LinesOf(Order).Get("product_qty").AsFloat(), 3.0);
				CHECK_EQ(LinesOf(Order).Get("price_unit").AsFloat(), 7.0);
			});
		});

		Run("purchase agreements: a draft that becomes a template takes a number of its own and loses its days", []
		{
			const FAgreementWorld World;
			World.With(World.Agreed({}, {{"date_end", FValue(FDateValue::Today())}}), [](const FRecordset& Agreement)
			{
				Base::Write(Agreement, Agreement.Env().Vals({{"requisition_type", "purchase_template"}}));
				CHECK(Has(AgreementName(Agreement), "PT0"));
				CHECK(Agreement.Get("date_end").IsNull());
			});
		});
	}

	void OrderTests()
	{
		Run("purchase agreements: an agreement chosen on a request fills in the rest and keeps what was typed", []
		{
			const FAgreementWorld World;
			const st_id Id = World.Confirmed({{.Product = World.Product, .Quantity = 5, .Price = 21}, {.Product = World.Desk, .Quantity = 5, .Price = 60}});
			const st_id Made = World.KeptRequest({{.Product = World.Product, .Quantity = 4, .Price = 19}});
			World.With(Id, [&](const FRecordset& Agreement)
			{
				const FEnv Env = Agreement.Env();
				const FRecordset Order = OrderIn(Env, Made);
				Base::Write(Order, Env.Vals({{"requisition_id", FValue::Ref(Id)}}));
				CHECK_EQ(LinesOf(Order).Num(), 2);
				CHECK_EQ(LineOf(Order, World.Product).Get("price_unit").AsFloat(), 19.0); // typed
				CHECK_EQ(LineOf(Order, World.Desk).Get("price_unit").AsFloat(), 60.0);
				CHECK_ERROR("goes by an agreement with Acme", Base::Write(Order, Env.Vals({{"partner_id", FValue::Ref(World.Bolt)}})));
			});
			const FJsonDoc Filled = Shown(World.AsBuyer, "purchase.order", FJsonDoc{{"requisition_id", Id}, {"company_id", World.Company}}, "requisition_id");
			CHECK_EQ(Filled.at("partner_id"), FJsonDoc(World.Acme));
		});

		Run("purchase agreements: a placed order keeps its agreement, and a draft agreement makes no request", []
		{
			const FAgreementWorld World;
			const st_id Id = World.Confirmed({{.Product = World.Product, .Quantity = 5, .Price = 21}});
			const st_id Draft = World.Agreed({{.Product = World.Product, .Quantity = 5, .Price = 22}});
			const st_id Placed = World.KeptRequest({{.Product = World.Product, .Quantity = 4, .Price = 19}});
			CHECK_EQ(Press(World.AsBuyer, "button_confirm", Placed).Status, 200);
			World.With(Id, [&](const FRecordset& Agreement)
			{
				const FEnv Env = Agreement.Env();
				CHECK_ERROR("no request any more", Env.Atomic([&]
				{ Base::Write(OrderIn(Env, Placed), Env.Vals({{"requisition_id", FValue::Ref(Id)}})); }));
				CHECK_ERROR("made of confirmed agreements only", Env.Atomic([&]
				{ Base::Create(Env["purchase.order"], Env.Vals({{"requisition_id", FValue::Ref(Draft)}})); }));
			});
		});

		Run("purchase agreements: what is needed is bought at the agreed price, on a request of that agreement", []
		{
			const FAgreementWorld World;
			const st_id Other = World.KeptRequest({}); // a draft for the same vendor that goes by none
			const st_id Id = World.Confirmed({{.Product = World.Product, .Quantity = 100, .Price = 21}});
			AsSystem([&](const FEnv& Env)
			{
				const auto Need = [&](double Quantity)
				{
					const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Shelf, 0, Quantity, 0, World.Product)});
					Base::Write(Move, Env.Vals({{"warehouse_id", FValue::Ref(World.Warehouse)}, {"origin", "N1"}, {"date", FValue(Now())}}));
					Move.Call(Stock::FulfilNeeds);
				};
				Need(5);
				Need(2);
				const FRecordset Made = Base::Search(Env["purchase.order"], FDomain{{.Field = "requisition_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Id)}});
				CHECK_EQ(Made.Num(), 1);
				CHECK_EQ(LinesOf(Made).Num(), 1);
				CHECK_EQ(LinesOf(Made).Get("product_qty").AsFloat(), 7.0);
				CHECK_EQ(LinesOf(Made).Get("price_unit").AsFloat(), 21.0);
				CHECK_EQ(Made.Get("partner_ref").AsStr(), Made.Related("requisition_id").Get("name").AsStr());
				CHECK(LinesOf(OrderIn(Env, Other)).IsEmpty());
			});
		});
	}

	void ScreenTests()
	{
		Run("purchase agreements: a second blanket order with a vendor is warned of, not refused", []
		{
			const FAgreementWorld World;
			const auto Said = [&](const FJsonDoc& Values)
			{ return On(World.AsBuyer, "purchase.requisition", "onchange", FJsonDoc{{"values", Values}, {"field", "vendor_id"}}).Body.dump(); };
			const FJsonDoc Blanket{{"vendor_id", World.Acme}, {"company_id", World.Company}, {"requisition_type", "blanket_order"}};
			CHECK(!Has(Said(Blanket), "blanket order with"));
			const st_id Id = World.Confirmed({{.Product = World.Product, .Quantity = 5, .Price = 21}});
			CHECK(Id != 0);
			CHECK(Has(Said(Blanket), "blanket order with Acme already"));
			CHECK(!Has(Said({{"vendor_id", World.Bolt}, {"company_id", World.Company}, {"requisition_type", "blanket_order"}}), "blanket order with"));
			CHECK(!Has(Said({{"vendor_id", World.Acme}, {"company_id", World.Company}, {"requisition_type", "purchase_template"}}), "blanket order with"));
		});

		Run("purchase agreements: only whoever buys sees and changes them, each company its own", []
		{
			const FAgreementWorld World;
			const st_id Id = World.Agreed({{.Product = World.Product, .Quantity = 5, .Price = 21}});
			for (const Server::FHeaders& Who : {World.AsOutsider, MustLogIn("sal", SalPw)})
			{
				CHECK_EQ(On(Who, "purchase.requisition", "read", FJsonDoc{{"ids", {Id}}, {"fields", {"name"}}}).Status, 404);
				CHECK_EQ(World.Pressed(Who, "action_confirm", Id).Status, 404);
			}
			CHECK_EQ(World.Pressed(World.AsBuyer, "action_confirm", Id).Status, 200);
			st_id Abroad = 0;
			AsSystem([&](FEnv& Env)
			{
				Abroad = Base::Create(Env["purchase.requisition"], Env.Vals({{"vendor_id", FValue::Ref(World.Acme)}, {"company_id", FValue::Ref(World.South)}})).Id();
				Env.Commit();
			});
			const FRemote Seen = On(World.AsBuyer, "purchase.requisition", "search_read", FJsonDoc{{"fields", {"name"}}});
			CHECK_EQ(Seen.Body.at("records").size(), 1U);
			CHECK(World.Pressed(World.AsBuyer, "action_confirm", Abroad).Status >= 403);
		});

		Run("purchase agreements: a buyer types a line into a new agreement, and a template's shows the vendor's price", []
		{
			const FAgreementWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 15);
			const auto Typed = [&](const char* Type)
			{
				return On(World.AsBuyer, "purchase.requisition.line", "onchange", FJsonDoc{{"values", {{"product_id", World.Product}, {"product_qty", 1}, {"uom_id", nullptr}, {"price_unit", 0}, {"technical_price_unit", 0}}}, {"field", "product_id"}, {"context", {{"agreement_vendor", World.Acme}, {"agreement_type", Type}, {"agreement_state", "draft"}, {"agreement_company", World.Company}}}});
			};
			const FRemote Blanket = Typed("blanket_order");
			CHECK_EQ(Blanket.Status, 200);
			CHECK(!Blanket.Body.at("value").at("uom_id").is_null());
			const FRemote Template = Typed("purchase_template");
			CHECK_EQ(Template.Status, 200);
			CHECK_EQ(Template.Body.at("value").at("price_unit"), FJsonDoc(15.0));
		});

		Run("purchase agreements: goods come in at the first warehouse of the agreement's company unless another place is said", []
		{
			const FAgreementWorld World;
			AsSystem([&](FEnv& Env)
			{
				const auto Dock = [](const FRecordset& Agreement)
				{ return Agreement.Related("picking_type_id").Id(); };
				const FValue Vendor = FValue::Ref(World.Acme);
				const FValue South = FValue::Ref(World.South);
				const FRecordset Here = Base::Create(Env["purchase.requisition"], Env.Vals({{"vendor_id", Vendor}}));
				CHECK_EQ(Dock(Here), World.Receipts);
				const FRecordset There = Base::Create(Env["purchase.requisition"], Env.Vals({{"vendor_id", Vendor}, {"company_id", South}}));
				CHECK_EQ(Dock(There), World.SouthDock);
				const FRecordset Nowhere = Base::Create(Env["purchase.requisition"], Env.Vals({{"vendor_id", Vendor}, {"picking_type_id", FValue()}}));
				CHECK_EQ(Dock(Nowhere), st_id{0});
				Base::Write(Here, Env.Vals({{"company_id", South}}));
				CHECK_EQ(Dock(Here), World.SouthDock);
			});
		});

		Run("purchase agreements: an agreement is printed for its vendor", []
		{
			const FKeptFiles Files;
			const FAgreementWorld World;
			const st_id Id = World.Confirmed({{.Product = World.Product, .Quantity = 5, .Price = 21}});
			st_id Document = 0;
			AsSystem([&](const FEnv& Env)
			{ Document = Env.Ref("purchase_requisition.document_purchase_requisition").Id(); });
			CHECK_EQ(On(World.AsBuyer, "purchase.requisition", "print", FJsonDoc{{"ids", {Id}}, {"document", Document}}).Status, 200);
		});
	}

	void AppsPurchaseAgreementTestsEach()
	{
		BlanketTests();
		EndTests();
		TemplateTests();
		OrderTests();
		ScreenTests();
	}
} // namespace

extern const FArea AppsPurchaseAgreementTests;
constinit const FArea AppsPurchaseAgreementTests("purchase agreements", {}, AppsPurchaseAgreementTestsEach);
