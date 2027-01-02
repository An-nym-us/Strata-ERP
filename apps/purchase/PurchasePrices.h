// What vendors charge for a product: from which quantity, in which unit and currency, between which days, and how long they
// take to deliver. An order's lines and the orders made from a need take their price and day from here.
#pragma once

#include "Purchase.h"

#include <string_view>
#include <vector>

#define LOCTEXT_NAMESPACE "Purchase"

// class SupplierInfo(models.Model):
//     _name = 'product.supplierinfo'
struct FProductSupplierInfo : Strata::TModel<FProductSupplierInfo>
{
	STRATA_MODEL_CLASS(FProductSupplierInfo)
	static constexpr auto _name = "product.supplierinfo";
	static constexpr auto _description = "Supplier Pricelist";
	static constexpr auto _order = "product_id, sequence, min_qty desc, price, id";
	static constexpr auto _rec_name = "partner_id";

	Strata::FMany2one PartnerId = Many2one("partner_id", "res.partner").String("Vendor").Required().Index().OnDelete(Strata::Cascade).CheckCompany();
	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product").Domain("[('purchase_ok', '=', True), ('type', '!=', 'combo')]").Required().Index().OnDelete(Strata::Cascade).CheckCompany();
	Strata::FChar ProductName = Char("product_name").String("Vendor Product Name").Help("What the vendor calls the product: printed on the orders to them.");
	Strata::FChar ProductCode = Char("product_code").String("Vendor Product Code").Help("The vendor's number of the product: printed on the orders to them.");
	Strata::FInteger Sequence = Integer("sequence").String("Sequence").Default(1).Help("The vendor with the lowest is asked first.");
	Strata::FFloat MinQty = Float("min_qty").String("Quantity").Digits(Stock::QuantityDigits).Default(0.0).Required().Help("The least quantity to buy at this price, in the unit beside it.");
	Strata::FMany2one UomId = Many2one("uom_id", "uom.uom").String("Unit").Domain("[('category_id', '=', uom_category_id)]").Required().OnDelete(Strata::Restrict);
	Strata::FMany2one UomCategoryId = Many2one("uom_category_id", "uom.category").String("Kind of Unit").Related("product_id.uom_id.category_id");
	Strata::FFloat Price = Float("price").String("Unit Price").Digits(Purchase::PriceDigits).Default(0.0).Required().Help("What one of the unit costs.");
	Strata::FFloat Discount = Float("discount").String("Discount (%)").Digits(2).Default(0.0);
	Strata::FMany2one CurrencyId = Many2one("currency_id", "res.currency").String("Currency").Required().DefaultFrom("_default_currency").OnDelete(Strata::Restrict);
	Strata::FDate DateStart = Date("date_start").String("Start Date");
	Strata::FDate DateEnd = Date("date_end").String("End Date").Help("The last day of this price.");
	Strata::FInteger Delay = Integer("delay").String("Delivery Lead Time").Default(1).Required().Help("The days between the confirmed order and the goods.");
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Index().DefaultFrom("_default_company").Help("Empty: shared by every company.");

	Strata::FConstraint QuantityNotNegative = Check("min_qty_not_negative", Strata::FDomain{{.Field = "min_qty", .OperatorCode = ST_GE, .Value = 0.0}}, "The least quantity cannot be less than nothing.");
	Strata::FConstraint DelayNotNegative = Check("delay_not_negative", Strata::FDomain{{.Field = "delay", .OperatorCode = ST_GE, .Value = 0}}, "A vendor cannot deliver before the order.");

	Strata::FRecordRule PriceCompanyRule = Rule("product_supplierinfo_comp_rule", LOCTEXT("RulePriceCompany", "Vendor prices of every company, and of the companies the user works in"), Stock::InUserCompanies()).Global();

	STRATA_METHOD("_default_currency", DefaultCurrency)
	Strata::FValue DefaultCurrency_Implementation()
	{
		return Env().Company().Get("currency_id");
	}
	STRATA_CONSTRAINS("_check_unit", CheckUnit, "product_id", "uom_id")
	void CheckUnit_Implementation();
	STRATA_CONSTRAINS("_check_days", CheckDays, "date_start", "date_end")
	void CheckDays_Implementation();
	STRATA_ONCHANGE("_onchange_product_id", OnchangeProduct, "product_id")
	void OnchangeProduct_Implementation();
	// Where one is chosen the vendor's name alone would tell none of their prices from the others: "Acme (10 Dozen - $ 5.00)", as Odoo.
	STRATA_METHOD("display_name", NameWithPrice)
	std::string_view NameWithPrice_Implementation(Strata::FSuper Super);
	// A price made without a unit is one of the product's own.
	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("_prices_for_order", PricesForOrder)
	Strata::FRecordset PricesForOrder_Implementation(int64_t Order) noexcept(false);
	STRATA_METHOD("_order_values", OrderValues)
	Strata::FVals OrderValues_Implementation(Strata::FVals Values) noexcept(false);
};

// class ProductProduct(models.Model):
//     _inherit = 'product.product'
//
// Who sells a product, and at what.
struct FPurchaseProduct : Strata::TModel<FPurchaseProduct>
{
	STRATA_MODEL_CLASS(FPurchaseProduct)
	static constexpr auto _inherit = "product.product";

	Strata::FOne2many SellerIds = One2many("seller_ids", "product.supplierinfo", "product_id").String("Vendors").Groups("purchase.group_purchase_user");

	STRATA_METHOD("_vendor_price", VendorPrice)
	double VendorPrice_Implementation(Strata::FVals Asked);
};

namespace Purchase
{
	// What another app may say about prices and the orders made at them, as purchase_requisition does for its agreements. Each is
	// asked as the system or the user who asks for the price, and is not callable from outside.
	inline constexpr Strata::TMethod<Strata::FRecordset(int64_t)> PricesForOrder{"_prices_for_order"}; // of prices: those that hold for this order; 0: for none
	inline constexpr Strata::TMethod<Strata::FVals(Strata::FVals)> ValuesOfOrder{"_order_values"};     // of one price: what a request made at it starts with
	inline constexpr Strata::TMethod<Strata::FRecordset(int64_t)> OrdersForPrice{"_orders_for_price"}; // of requests: those that may take on what is bought at this price
	inline constexpr Strata::TMethod<std::string_view()> MergeTerms{"_merge_terms"};                   // of one request: only those that say the same are merged
	// Of a product, what one costs: `vendor` (nothing: whoever is asked first), `quantity`, `unit`, `company`, `currency` and
	// `day`; 0 where nobody has a price for it.
	inline constexpr Strata::TMethod<double(Strata::FVals)> VendorPrice{"_vendor_price"};

	// What is asked of the vendors' prices: who sells this product, to this company, on this day, in this quantity.
	struct FPriceAsked
	{
		Strata::FRecordset Product;
		Strata::FRecordset Unit;
		double Quantity = 0;
		Strata::FRecordset Vendor; // none: any
		Strata::FRecordset Company;
		Strata::FDateValue Day{};
		st_id Order = 0;      // the order it is for; 0: none yet
		bool bAnyDay = false; // also those that are over, or have not begun
	};
	// The prices that hold on the day, whatever the quantity, the one to take first first. A vendor's contact is sold to at
	// the prices of the company they belong to. Where none is asked for, a vendor who is archived is none to choose.
	Strata::FRecordset PricesOf(const FPriceAsked& Asked);
	// Of the first vendor who sells so little, or of the one asked for, the cheapest price whose least quantity is reached;
	// none when none is.
	Strata::FRecordset PriceReached(const FPriceAsked& Asked);
	// What one of `Unit` costs at this price, in the currency.
	double PriceInUnit(const Strata::FRecordset& Price, const Strata::FRecordset& Unit, const Strata::FRecordset& Currency, const FPriceAsked& Asked);
	// The lines of an order whose vendor is no longer the one they were filled in for take the new one's price, day and
	// description, but for what was typed by hand.
	void FollowVendor(const Strata::FRecordset& Lines);
	// New lines are expected on the day given to their order in the same step, but for those with a day typed by hand.
	void ExpectNewOn(const Strata::FRecordset& Lines, const Strata::FValue& Day);
	// How the product is described to the vendor: by their own number and name of it, where they have them.
	std::string DescriptionFor(const Strata::FRecordset& Product, const Strata::FRecordset& Price);
	// Whoever sells a product of a confirmed order for the first time joins the product's vendors, at the price of the order,
	// as long as they are few (Odoo's _add_supplier_to_product).
	void RememberVendor(const Strata::FRecordset& Order);
	// Refuses a unit that is of another kind than the product's own.
	void RequireSameKind(const Strata::FRecordset& Product, const Strata::FRecordset& Unit);
} // namespace Purchase

#undef LOCTEXT_NAMESPACE
