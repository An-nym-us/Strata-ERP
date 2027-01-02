// Price lists: what a product is sold for by them, which one a customer has in each company, and what an order's lines
// cost by its list. Used only where Pricelists are switched on under Settings, or an order has a list already.
#pragma once

#include "Strata/Base.h"
#include "Strata/Model.h"

#include <stock/StockMoves.h>

namespace Sale
{
	// So much of a product, sold on a day by a company, by a price list or by none.
	struct FSoldGoods
	{
		Strata::FRecordset Product;
		Strata::FRecordset Unit; // of the product's kind
		Strata::FRecordset List;
		Strata::FRecordset Company;
		double Quantity = 1; // in `Unit`
		Strata::FDatetimeValue Day{};
	};
	// What one costs in the currency of the list (the company's without one): a price, and what is taken off it in percent.
	struct FPriceFound
	{
		double Price = 0;
		double Discount = 0;
	};
	FPriceFound PriceOf(const FSoldGoods& Sold);
	// Whether order lines of a company show discounts.
	bool ShowsDiscounts(const Strata::FRecordset& Company);

	// The list a customer buys by in a company: their own, or the first for their country, or the first for every country;
	// none where Pricelists are switched off.
	Strata::FRecordset PricelistFor(const Strata::FRecordset& Customer, const Strata::FRecordset& Company);

	// Gives a line that is being typed what its goods cost, and the discount of its list.
	void FillPrice(const Strata::FRecordset& Line);
	// The same for a line about to be made, whose values name its product and unit and no price.
	void FillPrice(const Strata::FEnv& Env, Strata::FVals& Vals);
	// Prices these lines anew by the lists of their orders, also those whose price somebody typed.
	void RepriceLines(const Strata::FRecordset& Lines);
	// The same for lines whose quantity, unit or product changed, but for a price that somebody typed. Only where there is a list.
	void FollowPrices(const Strata::FRecordset& Lines);

	// An amount of an order in its company's currency, by the rate of the order's day.
	double InCompanyCurrency(const Strata::FRecordset& Order, double Worth);

	// Whoever sells sees price lists for as long as they are switched on, and a company begins with one.
	void FollowPricelistSwitch(const Strata::FEnv& Where);
} // namespace Sale

#define LOCTEXT_NAMESPACE "Sale"

// class Pricelist(models.Model):
//     _name = 'product.pricelist'
struct FPricelist : Strata::TModel<FPricelist>
{
	STRATA_MODEL_CLASS(FPricelist)
	static constexpr auto _name = "product.pricelist";
	static constexpr auto _description = "Pricelist";
	static constexpr auto _order = "sequence, id";

	Strata::FChar Name = Char("name").String("Pricelist Name").Required();
	Strata::FBoolean Active = Boolean("active").String("Active").Default(true).Help("Untick it to keep the pricelist without using it.");
	Strata::FInteger Sequence = Integer("sequence").String("Sequence").Default(16);
	Strata::FMany2one CurrencyId = Many2one("currency_id", "res.currency").String("Currency").Required().DefaultFrom("_default_currency").OnDelete(Strata::Restrict).Help("Orders by this pricelist are in this currency.");
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").DefaultFrom("_default_company").OnDelete(Strata::Cascade).Help("Empty: every company sells by it.");
	// Odoo's country groups, without the groups.
	Strata::FMany2many CountryIds = Many2many("country_ids", "res.country").String("Countries").Help("Customers of these countries buy by it unless they have another pricelist. Empty: customers of any country no other pricelist is for.");
	Strata::FOne2many ItemIds = One2many("item_ids", "product.pricelist.item", "pricelist_id").String("Price Rules");

	Strata::FRecordRule CompanyRule = Rule("product_pricelist_comp_rule", LOCTEXT("RulePricelistCompany", "Pricelists of the companies the user works in, and those of every company"),
	                                       Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = Strata::FValue()}} || Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}})
	                                      .Global();

	STRATA_METHOD("_default_currency", DefaultCurrency)
	Strata::FValue DefaultCurrency_Implementation()
	{
		return Env().Company().Get("currency_id");
	}
	STRATA_METHOD("_default_company", DefaultCompany)
	Strata::FValue DefaultCompany_Implementation()
	{
		return Strata::FValue::Ref(Env().Company().Id());
	}
	// A list that others are worked out from serves their companies too.
	STRATA_CONSTRAINS("_check_company_of_bases", CheckBases, "company_id")
	void CheckBases_Implementation();
};

// class PricelistItem(models.Model):
//     _name = 'product.pricelist.item'
//
// One rule of a price list: for which products, from which quantity and when, and what one costs then. Of the rules that
// fit, the one for the product goes before one for its category, and that before one for all products; then the larger
// quantity goes first, then the nearer category, then the newer rule.
struct FPricelistItem : Strata::TModel<FPricelistItem>
{
	STRATA_MODEL_CLASS(FPricelistItem)
	static constexpr auto _name = "product.pricelist.item";
	static constexpr auto _description = "Pricelist rule";
	static constexpr auto _order = "applied_on, min_quantity desc, id desc";
	static constexpr auto _rec_name = "pricelist_id";

	Strata::FMany2one PricelistId = Many2one("pricelist_id", "product.pricelist").String("Pricelist").Required().Index().OnDelete(Strata::Cascade);
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Related("pricelist_id.company_id").Store();
	Strata::FMany2one CurrencyId = Many2one("currency_id", "res.currency").String("Currency").Related("pricelist_id.currency_id");
	Strata::FSelection AppliedOn = Selection("applied_on", {{"0_product_variant", "Product"}, {"2_product_category", "Product Category"}, {"3_global", "All Products"}}).String("Apply On").Required().DefaultFrom("_default_applied_on");
	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product").Index().OnDelete(Strata::Cascade);
	Strata::FMany2one CategId = Many2one("categ_id", "product.category").String("Product Category").OnDelete(Strata::Cascade).Help("Products of this category and of those below it.");
	Strata::FFloat MinQuantity = Float("min_quantity").String("Min. Quantity").Digits(Stock::QuantityDigits).Default(0.0).Help("From so many on, in the product's own unit.");
	Strata::FDatetime DateStart = Datetime("date_start").String("Start Date");
	Strata::FDatetime DateEnd = Datetime("date_end").String("End Date");
	Strata::FSelection ComputePrice = Selection("compute_price", {{"fixed", "Fixed Price"}, {"discount", "Discount"}, {"markup", "Surcharge"}}).String("Price Type").Required().Default("fixed").Help("A discount alone is shown to the customer beside the full price where Discounts are switched on.");
	Strata::FFloat FixedPrice = Float("fixed_price").String("Fixed Price").Default(0.0).Help("What one costs, in the product's own unit.");
	Strata::FFloat PriceDiscount = Float("price_discount").String("Discount (%)").Digits(2).Default(0.0);
	Strata::FFloat PriceMarkup = Float("price_markup").String("Surcharge (%)").Digits(2).Default(0.0);
	Strata::FSelection Base = Selection("base", {{"list_price", "Sales Price"}, {"pricelist", "Other Pricelist"}}).String("Based On").Required().Default("list_price");
	Strata::FMany2one BasePricelistId = Many2one("base_pricelist_id", "product.pricelist").String("Other Pricelist").OnDelete(Strata::Restrict);
	Strata::FFloat PriceRound = Float("price_round").String("Round To").Default(0.0).Help("The price is made a multiple of it, before the extra fee. For prices that end in 9.99, round to 10 and set the extra fee to -0.01.");
	Strata::FFloat PriceSurcharge = Float("price_surcharge").String("Extra Fee").Default(0.0).Help("Added to the price, or taken off it when it is less than nothing.");
	Strata::FFloat PriceMinMargin = Float("price_min_margin").String("Min. Margin").Default(0.0).Help("At least so much more than what it is based on. 0: no matter.");
	Strata::FFloat PriceMaxMargin = Float("price_max_margin").String("Max. Margin").Default(0.0).Help("At most so much more than what it is based on. 0: no matter.");
	Strata::FChar Price = Char("price").String("Price").Compute("_compute_price").Depends({"compute_price", "fixed_price", "price_discount", "price_markup", "base", "base_pricelist_id", "price_round", "price_surcharge", "currency_id"});

	Strata::FConstraint DiscountFits = Check("price_discount_fits", Strata::FDomain{{.Field = "price_discount", .OperatorCode = ST_GE, .Value = 0.0}, {.Field = "price_discount", .OperatorCode = ST_LE, .Value = 100.0}}, "A discount is between 0 and 100 percent.");
	Strata::FConstraint MarkupFits = Check("price_markup_fits", Strata::FDomain{{.Field = "price_markup", .OperatorCode = ST_GE, .Value = 0.0}}, "A surcharge is not less than nothing: choose a discount instead.");
	Strata::FConstraint FixedFits = Check("fixed_price_fits", Strata::FDomain{{.Field = "fixed_price", .OperatorCode = ST_GE, .Value = 0.0}}, "A price is not less than nothing.");
	Strata::FConstraint RoundFits = Check("price_round_fits", Strata::FDomain{{.Field = "price_round", .OperatorCode = ST_GE, .Value = 0.0}}, "A price is rounded to a multiple of something more than nothing.");
	Strata::FConstraint QuantityFits = Check("min_quantity_fits", Strata::FDomain{{.Field = "min_quantity", .OperatorCode = ST_GE, .Value = 0.0}}, "A quantity a price begins at is not less than nothing.");

	Strata::FRecordRule CompanyRule = Rule("product_pricelist_item_comp_rule", LOCTEXT("RulePriceRuleCompany", "Price rules of the companies the user works in, and those of every company"),
	                                       Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = Strata::FValue()}} || Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}})
	                                      .Global();

	// A rule begun on a product or a category is for that one.
	STRATA_METHOD("_default_applied_on", DefaultAppliedOn)
	Strata::FValue DefaultAppliedOn_Implementation();
	STRATA_METHOD("_compute_price", ComputePriceWords)
	void ComputePriceWords_Implementation();
	STRATA_CONSTRAINS("_check_rule", CheckRule, "applied_on", "product_id", "categ_id", "date_start", "date_end", "price_min_margin", "price_max_margin")
	void CheckRule_Implementation();
	// A list worked out from another is not worked out from itself, and only from one its own company has.
	STRATA_CONSTRAINS("_check_base", CheckBase, "base", "base_pricelist_id", "pricelist_id")
	void CheckBase_Implementation();
};

// The price list a customer was given in one company.
struct FSaleCustomerPricelist : Strata::TModel<FSaleCustomerPricelist>
{
	STRATA_MODEL_CLASS(FSaleCustomerPricelist)
	static constexpr auto _name = "sale.customer.pricelist";
	static constexpr auto _description = "Pricelist of a customer in a company";
	static constexpr auto _rec_name = "partner_id";
	static constexpr bool _by_code = true; // written through the contact's own field alone, which asks for the rights

	Strata::FMany2one PartnerId = Many2one("partner_id", "res.partner").String("Customer").Required().Index().OnDelete(Strata::Cascade);
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Required().OnDelete(Strata::Cascade);
	Strata::FMany2one PricelistId = Many2one("pricelist_id", "product.pricelist").String("Pricelist").Required().OnDelete(Strata::Cascade);

	Strata::FConstraint OncePerCompany = Unique("customer_company_uniq", {"partner_id", "company_id"}, "A customer has one pricelist in each company.");
	Strata::FRecordRule CompanyRule = Rule("sale_customer_pricelist_comp_rule", LOCTEXT("RuleCustomerPricelist", "Pricelists of customers in the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();
};

#undef LOCTEXT_NAMESPACE
