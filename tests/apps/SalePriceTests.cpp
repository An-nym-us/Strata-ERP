// Price lists of sales (SalePrices.h): which rule prices a product, whose list an order has, its currency, the lines that
// follow it, and who may do what. The scenarios are those of Odoo's own tests of price lists.
#include "SaleStockWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "worlds/LoginWorld.h"

#include <sale/Sale.h>

#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>

using namespace SaleStockWorld;

namespace
{
	void Switch(const FEnv& Env, const char* Setting, bool bOn = true)
	{
		Env["res.config.settings"].Call(TMethod<bool(FVals)>{"set_values"}, Env.Vals({{Setting, bOn}}));
	}
	FRecordset Only(const FRecordset& Found)
	{
		CHECK_EQ(Found.Num(), 1U);
		return Found;
	}
	FRecordset MakeList(const FEnv& Env, const char* Name, FVals Vals)
	{
		Vals.Set("name", FValue(std::string_view(Name)));
		return Base::Create(Env["product.pricelist"], Vals);
	}
	FRecordset AddRule(const FRecordset& List, FVals Vals)
	{
		Vals.Set("pricelist_id", FValue::Ref(List.Id()));
		return Base::Create(List.Env()["product.pricelist.item"], Vals);
	}
	// What a new line of an order by this list says: the price of one of its unit, and what is taken off.
	struct FLinePrice
	{
		double Price = 0;
		double Discount = 0;
	};
	FLinePrice PriceIn(const FSaleWorld& World, const FRecordset& List, double Quantity, st_id Unit = 0, FDatetimeValue Day = Now())
	{
		const FEnv Env = List.Env();
		const FRecordset Order = Base::Create(Env["sale.order"], Env.Vals({{"partner_id", FValue::Ref(World.Partner)}, {"pricelist_id", FValue::Ref(List.Id())}, {"date_order", FValue(Day)}}));
		const FRecordset Line = World.AddLine(Order, Quantity, 0, Unit);
		return {.Price = Line.Get(Sale::Price), .Discount = Line.Get("discount").AsFloat()};
	}
	double Costs(const FSaleWorld& World, const FRecordset& List, double Quantity, st_id Unit = 0, FDatetimeValue Day = Now())
	{
		return PriceIn(World, List, Quantity, Unit, Day).Price;
	}
	FRecordset EuroAt(const FEnv& Env, const FSaleWorld& World, double Rate)
	{
		const FRecordset Euro = Env.Ref("base.EUR");
		Base::Write(Euro, Env.Vals({{"active", true}}));
		Base::Create(Env["res.currency.rate"], Env.Vals({{"currency_id", FValue::Ref(Euro.Id())}, {"company_id", FValue::Ref(World.Company)}, {"name", FValue(FDateValue::Of(2020, 1, 1))}, {"rate", Rate}}));
		return Euro;
	}

	void RuleTests()
	{
		// Odoo's test_pricelist_minimal_qty and test_20_pricelist_uom
		Run("sale prices: a rule holds from its quantity on, counted in the product's own unit, and the larger quantity goes first", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset List = MakeList(Env, "Steps", Env.Vals());
				CHECK_EQ(Costs(World, List, 1), 2.5); // no rule: what the product says
				AddRule(List, Env.Vals({{"min_quantity", 4.0}, {"fixed_price", 2.0}}));
				AddRule(List, Env.Vals({{"min_quantity", 24.0}, {"fixed_price", 1.5}}));
				CHECK_EQ(Costs(World, List, 3), 2.5);
				CHECK_EQ(Costs(World, List, 4), 2.0);
				CHECK_EQ(Costs(World, List, 23), 2.0);
				CHECK_EQ(Costs(World, List, 24), 1.5);
				CHECK_EQ(Costs(World, List, 0.3, World.Dozens), 30.0); // 3.6 of them
				CHECK_EQ(Costs(World, List, 1, World.Dozens), 24.0);
				CHECK_EQ(Costs(World, List, 2, World.Dozens), 18.0);
			});
		});

		Run("sale prices: the product's rule goes before its category's, the nearest category's before the others, and that before one for all", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Above = Base::Create(Env["product.category"], Env.Vals({{"name", "Lights"}}));
				const FRecordset Own = Base::Create(Env["product.category"], Env.Vals({{"name", "Lamps"}, {"parent_id", FValue::Ref(Above.Id())}}));
				const FRecordset Other = Base::Create(Env["product.category"], Env.Vals({{"name", "Desks"}}));
				Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"categ_id", FValue::Ref(Own.Id())}}));
				const FRecordset List = MakeList(Env, "Kinds", Env.Vals());
				const auto ForCategory = [&](const FRecordset& Category, double Price)
				{ return AddRule(List, Env.Vals({{"applied_on", "2_product_category"}, {"categ_id", FValue::Ref(Category.Id())}, {"fixed_price", Price}})); };
				ForCategory(Other, 9.0);
				CHECK_EQ(Costs(World, List, 1), 2.5);
				AddRule(List, Env.Vals({{"fixed_price", 8.0}}));
				CHECK_EQ(Costs(World, List, 1), 8.0);
				ForCategory(Own, 6.0);
				CHECK_EQ(Costs(World, List, 1), 6.0);
				ForCategory(Above, 7.0); // newer, but further away
				CHECK_EQ(Costs(World, List, 1), 6.0);
				AddRule(List, Env.Vals({{"applied_on", "0_product_variant"}, {"product_id", FValue::Ref(World.Product)}, {"fixed_price", 5.0}}));
				CHECK_EQ(Costs(World, List, 1), 5.0);
				AddRule(List, Env.Vals({{"applied_on", "0_product_variant"}, {"product_id", FValue::Ref(World.Product)}, {"fixed_price", 4.0}})); // the newer of two alike
				CHECK_EQ(Costs(World, List, 1), 4.0);
			});
		});

		// Odoo's test_pricelist_dates
		Run("sale prices: a rule holds from the moment it starts until the one it ends, both included", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset List = MakeList(Env, "June", Env.Vals());
				const FDatetimeValue First = FDatetimeValue::Of(2026, 6, 1, 0, 0, 0);
				const FDatetimeValue Last = FDatetimeValue::Of(2026, 6, 30, 12, 0, 0);
				AddRule(List, Env.Vals({{"fixed_price", 1.0}, {"date_start", FValue(First)}, {"date_end", FValue(Last)}}));
				CHECK_EQ(Costs(World, List, 1, 0, First.AddSeconds(-1)), 2.5);
				CHECK_EQ(Costs(World, List, 1, 0, First), 1.0);
				CHECK_EQ(Costs(World, List, 1, 0, Last), 1.0);
				CHECK_EQ(Costs(World, List, 1, 0, Last.AddSeconds(1)), 2.5);
			});
		});

		// Odoo's test_10_discount, test_negative_discounts and the formula's order: percent, rounding, fee, margins
		Run("sale prices: a formula takes its percent, rounds, adds its fee and keeps its margins, in this order", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"list_price", 100.0}}));
				const FRecordset List = MakeList(Env, "Formula", Env.Vals());
				const FRecordset Rule = AddRule(List, Env.Vals({{"compute_price", "discount"}, {"price_discount", 7.0}}));
				const auto With = [&](std::initializer_list<std::pair<std::string_view, FValue>> Values, st_id Unit = 0)
				{
					Base::Write(Rule, Env.Vals(Values));
					return Costs(World, List, 1, Unit);
				};
				CHECK_EQ(With({}), 93.0);
				CHECK_EQ(With({{"price_round", 10.0}}), 90.0);
				CHECK_EQ(With({{"price_surcharge", -0.01}}), 89.99);
				CHECK_EQ(With({}, World.Dozens), 1119.88); // 1116 to the nearest ten, less twelve times the fee
				CHECK_EQ(With({{"price_min_margin", 5.0}}), 105.0);
				CHECK_EQ(With({{"price_min_margin", 0.0}, {"price_max_margin", 2.0}, {"compute_price", "markup"}, {"price_markup", 20.0}}), 102.0);
				CHECK_EQ(With({{"price_max_margin", 0.0}, {"price_round", 0.0}, {"price_surcharge", 0.0}}), 120.0);
				CHECK(Has(std::string(Rule.Get("price").AsStr()), "20"));
			});
		});

		// Odoo's test_pricelist_based_on_another and test_show_discount
		Run("sale prices: discounts of lists worked out from one another are shown as one, where discounts are switched on", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"list_price", 100.0}}));
				const FRecordset First = MakeList(Env, "First", Env.Vals());
				const FRecordset Second = MakeList(Env, "Second", Env.Vals());
				const FRecordset Below = AddRule(First, Env.Vals({{"compute_price", "discount"}, {"price_discount", 10.0}}));
				AddRule(Second, Env.Vals({{"compute_price", "discount"}, {"price_discount", 10.0}, {"base", "pricelist"}, {"base_pricelist_id", FValue::Ref(First.Id())}}));
				const auto Is = [&](const FRecordset& List, double Price, double Discount)
				{
					const FLinePrice Found = PriceIn(World, List, 1);
					CHECK_EQ(Found.Price, Price);
					CHECK_EQ(Found.Discount, Discount);
				};
				Is(Second, 81, 0);
				Switch(Env, "group_discount_per_so_line");
				Is(First, 100, 10);
				Is(Second, 100, 19);
				Base::Write(Below, Env.Vals({{"price_surcharge", 5.0}})); // no plain discount any more
				Is(First, 95, 0);
				Is(Second, 95, 10);
				Base::Write(Below, Env.Vals({{"compute_price", "markup"}, {"price_markup", 10.0}, {"price_surcharge", 0.0}}));
				Is(First, 110, 0);
			});
		});

		// Odoo's test_prevent_pricelist_recursion and test_pricelists_multi_comp_checks
		Run("sale prices: a rule says what it is for, ends after it starts, and its list is not worked out from itself or from another company's", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset One = MakeList(Env, "One", Env.Vals());
				const FRecordset Two = MakeList(Env, "Two", Env.Vals());
				const FRecordset Three = MakeList(Env, "Three", Env.Vals());
				const auto From = [&](const FRecordset& List, const FRecordset& Base)
				{ return AddRule(List, Env.Vals({{"compute_price", "discount"}, {"price_discount", 5.0}, {"base", "pricelist"}, {"base_pricelist_id", FValue::Ref(Base.Id())}})); };
				From(Two, One);
				From(Three, Two);
				CHECK_ERROR("worked out from itself", Env.Atomic([&]
				{ From(One, Three); }));
				CHECK_ERROR("worked out from itself", Env.Atomic([&]
				{ From(One, One); }));
				const auto Refused = [&](const char* Words, std::initializer_list<std::pair<std::string_view, FValue>> Values)
				{ CHECK_ERROR(Words, Env.Atomic([&]
				  { AddRule(One, Env.Vals(Values)); })); };
				Refused("which product or product category", {{"applied_on", "0_product_variant"}});
				Refused("which product or product category", {{"applied_on", "2_product_category"}});
				Refused("which other pricelist", {{"compute_price", "discount"}, {"base", "pricelist"}});
				Refused("ends after it starts", {{"date_start", FValue(FDatetimeValue::Of(2026, 6, 1, 0, 0, 0))}, {"date_end", FValue(FDatetimeValue::Of(2026, 6, 1, 0, 0, 0))}});
				Refused("not more than its greatest", {{"price_min_margin", 3.0}, {"price_max_margin", 2.0}});
				Refused("between 0 and 100", {{"price_discount", 100.5}});
				const FRecordset Southern = MakeList(Env, "Southern", Env.Vals({{"company_id", FValue::Ref(World.South)}}));
				const FRecordset Northern = MakeList(Env, "Northern", Env.Vals({{"company_id", FValue::Ref(World.Company)}}));
				CHECK_ERROR("another company's", Env.Atomic([&]
				{ From(Northern, Southern); }));
			});
		});
	}

	void CustomerTests()
	{
		// Odoo's test_40_specific_property_product_pricelist and test_sync_parent_pricelist
		Run("sale prices: a customer has their own list, else their country's, else the first; people of a company have the company's", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Firm = Base::Create(Env["res.partner"], Env.Vals({{"name", "Firm"}, {"kind", "company"}}));
				const FRecordset Person = Base::Create(Env["res.partner"], Env.Vals({{"name", "Person"}, {"parent_id", FValue::Ref(Firm.Id())}}));
				const auto ListOf = [&](const FRecordset& Customer)
				{
					const FRecordset List = Base::Create(Env["sale.order"], Env.Vals({{"partner_id", FValue::Ref(Customer.Id())}})).Related("pricelist_id"); return List.IsEmpty() ? std::string() : std::string(List.Get("name").AsStr()); };
				CHECK_EQ(ListOf(Firm), ""); // switched off
				Switch(Env, "group_product_pricelist");
				CHECK_EQ(ListOf(Firm), "Default");      // made with the switch
				Switch(Env, "group_product_pricelist"); // and once
				Only(Base::Search(Env["product.pricelist"], FDomain()));
				const st_id Belgium = Env.Ref("base.be").Id();
				const FRecordset Belgian = MakeList(Env, "Belgian", Env.Vals({{"country_ids", FValue::Ids(&Belgium, 1)}, {"sequence", 1}}));
				const FRecordset Special = MakeList(Env, "Special", Env.Vals({{"sequence", 90}}));
				CHECK_EQ(ListOf(Firm), "Default");
				Base::Write(Firm, Env.Vals({{"country_id", FValue::Ref(Belgium)}}));
				CHECK_EQ(ListOf(Firm), "Belgian");
				CHECK_EQ(ListOf(Person), "Belgian");
				Env.Commit();
				for (const st_id Contact : {Firm.Id(), Person.Id()}) // the contact says it too, read by whoever sells
				{
					CHECK_EQ(On(World.AsSam, "res.partner", "read", {{"ids", {Contact}}, {"fields", {"property_product_pricelist"}}}).Body.at("records").at(0).at("property_product_pricelist").at("name"), "Belgian");
				}
				Base::Write(Firm, Env.Vals({{"property_product_pricelist", FValue::Ref(Special.Id())}}));
				CHECK_EQ(ListOf(Firm), "Special");
				CHECK_EQ(ListOf(Person), "Special");
				Base::Write(Firm, Env.Vals({{"country_id", FValue()}}));
				CHECK_EQ(ListOf(Firm), "Special");
				CHECK_ERROR("change it there", Env.Atomic([&]
				{ Base::Write(Person, Env.Vals({{"property_product_pricelist", FValue::Ref(Belgian.Id())}})); }));
				Base::Write(Special, Env.Vals({{"active", false}}));
				CHECK_EQ(ListOf(Firm), "Default");
				Base::Write(Special, Env.Vals({{"active", true}}));
				Base::Write(Firm, Env.Vals({{"property_product_pricelist", FValue()}}));
				CHECK_EQ(ListOf(Firm), "Default");
				CHECK(Base::Search(Env["sale.customer.pricelist"], FDomain()).IsEmpty());
			});
		});
	}

	void OrderTests()
	{
		// Odoo's test_update_prices, test_manual_price_prevents_recompute and test_pricelist_price_recompute_on_quantity_change
		Run("sale prices: an order has its customer's list; its lines follow the quantity, but for a typed price, until another list is chosen", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				Switch(Env, "group_product_pricelist");
				const FRecordset List = MakeList(Env, "Steps", Env.Vals({{"sequence", 1}}));
				AddRule(List, Env.Vals({{"min_quantity", 10.0}, {"fixed_price", 2.0}}));
				const FRecordset Order = World.MakeOrder(Env);
				CHECK_EQ(Order.Related("pricelist_id").Id(), List.Id());
				const FRecordset Line = World.AddLine(Order, 10);
				CHECK_EQ(Line.Get(Sale::Price), 2.0);
				Base::Write(Line, Env.Vals({{"product_uom_qty", 9.0}}));
				CHECK_EQ(Line.Get(Sale::Price), 2.5);
				Base::Write(Line, Env.Vals({{"product_uom_qty", 1.0}, {"product_uom_id", FValue::Ref(World.Dozens)}}));
				CHECK_EQ(Line.Get(Sale::Price), 24.0);
				Base::Write(Line, Env.Vals({{"price", 7.0}}));
				Base::Write(Line, Env.Vals({{"product_uom_qty", 0.5}}));
				CHECK_EQ(Line.Get(Sale::Price), 7.0); // typed
				const FRecordset Words = Base::Create(Env["sale.order.line"], Env.Vals({{"order_id", FValue::Ref(Order.Id())}, {"name", "Setting up"}, {"price", 5.0}}));
				const FRecordset Half = MakeList(Env, "Half", Env.Vals());
				AddRule(Half, Env.Vals({{"compute_price", "discount"}, {"price_discount", 50.0}}));
				Base::Write(Order, Env.Vals({{"pricelist_id", FValue::Ref(Half.Id())}}));
				CHECK_EQ(Line.Get(Sale::Price), 15.0);
				CHECK_EQ(Words.Get(Sale::Price), 5.0);
				CHECK_ERROR("", Env.Atomic([&]
				{ Base::Unlink(Half); }));
				Base::Write(Order, Env.Vals({{"pricelist_id", FValue()}}));
				CHECK_EQ(Line.Get(Sale::Price), 30.0);
				Sale::Confirm(Order);
				CHECK_ERROR("its pricelist stays", Env.Atomic([&]
				{ Base::Write(Order, Env.Vals({{"pricelist_id", FValue::Ref(Half.Id())}})); }));
			});
		});

		Run("sale prices: a price typed on a form after its list was chosen stays when both are saved together", []
		{
			const FSaleWorld World;
			st_id Order = 0;
			st_id Line = 0;
			st_id Half = 0;
			AsSystem([&](FEnv& Env)
			{
				Switch(Env, "group_product_pricelist");
				const FRecordset List = MakeList(Env, "Half", Env.Vals());
				AddRule(List, Env.Vals({{"compute_price", "discount"}, {"price_discount", 50.0}}));
				const FRecordset Made = World.MakeOrder(Env);
				Line = World.AddLine(Made, 4).Id();
				Order = Made.Id();
				Half = List.Id();
				Env.Commit();
			});
			CHECK_EQ(On(World.AsSam, "sale.order", "write", {{"ids", {Order}}, {"values", {{"pricelist_id", Half}, {"line_ids", {{1, Line, {{"price", 9.0}}}}}}}}).Status, 200);
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Env["sale.order.line"].Browse({Line}).Get(Sale::Price), 9.0); });
			CHECK_EQ(On(World.AsSam, "sale.order", "write", {{"ids", {Order}}, {"values", {{"pricelist_id", nullptr}}}}).Status, 200);
			CHECK_EQ(On(World.AsSam, "sale.order", "write", {{"ids", {Order}}, {"values", {{"pricelist_id", Half}}}}).Status, 200);
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Env["sale.order.line"].Browse({Line}).Get(Sale::Price), 1.25); });
			// typed in the form of an order whose list is chosen and not saved yet
			const FRemote Typed = On(World.AsSam, "sale.order.line", "onchange", {{"values", {{"product_id", World.Product}, {"product_uom_qty", 4}}}, {"field", "product_id"}, {"context", {{"pricelist_id", Half}}}});
			CHECK_EQ(Typed.Status, 200);
			CHECK_EQ(Typed.Body.at("value").at("price").get<double>(), 1.25);
			const FRemote Emptied = On(World.AsSam, "sale.order.line", "onchange", {{"values", {{"order_id", Order}, {"product_id", World.Product}, {"product_uom_qty", 4}}}, {"field", "product_id"}, {"context", {{"pricelist_id", false}}}});
			CHECK_EQ(Emptied.Status, 200);
			CHECK_EQ(Emptied.Body.at("value").at("price").get<double>(), 2.5);
		});

		// Odoo's test_pricelist_with_another_currency and test_multi_currency_discount
		Run("sale prices: an order by a list in another currency is in that currency, and adds up in the company's", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				Switch(Env, "group_product_pricelist");
				Switch(Env, "use_credit_limit");
				const FRecordset Euro = EuroAt(Env, World, 2.0); // two of them for one of the company's
				const FRecordset List = MakeList(Env, "Abroad", Env.Vals({{"currency_id", FValue::Ref(Euro.Id())}}));
				const FRecordset Order = Base::Create(Env["sale.order"], Env.Vals({{"partner_id", FValue::Ref(Base::Create(Env["res.partner"], Env.Vals({{"name", "Newcomer"}})).Id())}}));
				const FRecordset Line = World.AddLine(Order, 10);
				CHECK_EQ(Order.Related("currency_id").Id(), Env["res.company"].Browse({World.Company}).Related("currency_id").Id());
				CHECK_EQ(Order.Get(Sale::TotalAmount), 25.0);
				Base::Write(Order, Env.Vals({{"pricelist_id", FValue::Ref(List.Id())}}));
				CHECK_EQ(Order.Related("currency_id").Id(), Euro.Id());
				CHECK_EQ(Line.Get(Sale::Price), 5.0);
				CHECK_EQ(Order.Get(Sale::TotalAmount), 50.0);
				CHECK_EQ(Order.Get("total_in_company").AsFloat(), 25.0);
				CHECK_EQ(Order.Related("partner_id").Get(Sale::Revenue), 25.0);
				Base::Write(Order.Related("partner_id"), Env.Vals({{"credit_limit", 24.0}}));
				CHECK(Has(std::string(Order.Get("partner_credit_warning").AsStr()), "this document: 25 "));
				AddRule(List, Env.Vals({{"fixed_price", 3.0}}));
				Base::Write(Line, Env.Vals({{"product_uom_qty", 11.0}}));
				CHECK_EQ(Line.Get(Sale::Price), 3.0); // of the list's own currency
				CHECK_EQ(Order.Get("total_in_company").AsFloat(), 16.5);
			});
		});
	}

	void RightsTests()
	{
		// What the lines are told of their order is one piece of text: a name that is not in the view would lose all of it.
		Run("sale prices: the order's form has every field its lines are told of, with price lists switched off as well", []
		{
			const FSaleWorld World;
			for (const bool bOn : {false, true})
			{
				AsSystem([&](FEnv& Env)
				{
					Switch(Env, "group_product_pricelist", bOn);
					Env.Commit();
				});
				const FRemote Answer = On(World.AsSam, "sale.order", "get_views", FJsonDoc{{"views", FJsonDoc::array({FJsonDoc::array({false, "form"})})}});
				const std::string Form = Answer.Body.at("views").at("form").at("arch").dump();
				for (const char* Field : {"warehouse_id", "commitment_date", "pricelist_id"})
				{
					CHECK(Form.find(std::string("name=\\\"") + Field) != std::string::npos);
				}
				CHECK_EQ(Has(Form, "currency_id"), bOn);
			}
		});

		Run("sale prices: whoever sells reads price lists and gives them to customers; only a Sales administrator changes them", []
		{
			const FSaleWorld World;
			st_id List = 0;
			st_id Hidden = 0;
			AsSystem([&](FEnv& Env)
			{
				Switch(Env, "group_product_pricelist");
				List = MakeList(Env, "Special", Env.Vals()).Id();
				Hidden = MakeList(Env, "Southern", Env.Vals({{"company_id", FValue::Ref(World.South)}})).Id();
				Env.Commit();
			});
			const auto Asks = [&](const char* Model, const char* What, const FJsonDoc& Body)
			{ return On(World.AsSam, Model, What, Body).Status; };
			CHECK_EQ(Asks("product.pricelist", "search", {{"fields", {"name"}}}), 200);
			CHECK_EQ(Asks("product.pricelist", "write", {{"ids", {List}}, {"values", {{"name", "Mine"}}}}), 403);
			CHECK_EQ(Asks("product.pricelist", "create", {{"values", {{"name", "Mine"}}}}), 403);
			CHECK_EQ(Asks("product.pricelist.item", "create", {{"values", {{"pricelist_id", List}, {"fixed_price", 0.01}}}}), 403);
			CHECK_EQ(Asks("sale.customer.pricelist", "create", {{"values", {{"partner_id", World.Partner}, {"company_id", World.Company}, {"pricelist_id", List}}}}) == 200, false);
			CHECK_EQ(Asks("res.partner", "write", {{"ids", {World.Partner}}, {"values", {{"property_product_pricelist", List}}}}), 200);
			CHECK_EQ(Asks("res.partner", "write", {{"ids", {World.Partner}}, {"values", {{"property_product_pricelist", Hidden}}}}) == 200, false);
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(World.MakeOrder(Env).Related("pricelist_id").Id(), List); });
			FSaleWorld::Keep(World.Sam, [&](FEnv& Env)
			{
				const FRecordset Order = World.MakeOrder(Env);
				CHECK_EQ(Order.Related("pricelist_id").Id(), List);
				CHECK_ERROR("", Env.Atomic([&]
				{ Base::Write(Order, Env.Vals({{"pricelist_id", FValue::Ref(Hidden)}})); }));
			});
		});
	}

	void SalePriceTestsEach()
	{
		RuleTests();
		CustomerTests();
		OrderTests();
		RightsTests();
	}
} // namespace

extern const FArea AppsSalePriceTests;
constinit const FArea AppsSalePriceTests("sale prices", {}, SalePriceTestsEach);
