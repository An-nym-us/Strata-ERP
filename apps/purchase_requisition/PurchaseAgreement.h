// Purchase agreements: a blanket order, by which a vendor sells some products at an agreed price for as long as it holds, and
// a template, from which the same request is made again and again. What an order takes over from one is in AgreementOrder.cpp.
#pragma once

#include <purchase/Purchase.h>
#include <purchase/PurchasePrices.h>

#define LOCTEXT_NAMESPACE "PurchaseAgreement"

namespace Agreement
{
	// The buttons of an agreement, for other apps and tests to call (PurchaseAgreement.cpp).
	inline constexpr Strata::TMethod<bool()> Confirm{"action_confirm"};
	inline constexpr Strata::TMethod<bool()> Cancel{"action_cancel"};
	inline constexpr Strata::TMethod<bool()> Reopen{"action_draft"};
	inline constexpr Strata::TMethod<Strata::FVals()> Close{"action_done"};
	inline constexpr Strata::TMethod<Strata::FVals()> NewQuotation{"action_new_quotation"};

	// Whether the vendor sells at the agreement's prices now: a confirmed blanket order.
	bool SetsPrices(const Strata::FRecordset& Agreement);
	// Whether its lines take their price from the vendors' price list: a template nobody confirmed yet.
	bool FollowsPriceList(const Strata::FRecordset& Agreement);
	// Has the vendor charge the agreed price of these lines, for whoever orders of them.
	void AddPrices(const Strata::FRecordset& Lines);
	// Lines of a template take the price of the vendor there is now, but for those somebody typed one for.
	void FollowPriceList(const Strata::FRecordset& Lines);
	// Refuses a line of a confirmed blanket order without a price.
	void RequirePrice(const Strata::FRecordset& Lines);
} // namespace Agreement

// class PurchaseRequisitionLine(models.Model):
//     _name = 'purchase.requisition.line'
//
// So much of one product, at a price.
struct FAgreementLine : Strata::TModel<FAgreementLine>
{
	STRATA_MODEL_CLASS(FAgreementLine)
	static constexpr auto _name = "purchase.requisition.line";
	static constexpr auto _description = "Purchase Agreement Line";
	static constexpr auto _order = "requisition_id, sequence, id";
	static constexpr auto _rec_name = "product_id";

	Strata::FMany2one RequisitionId = Many2one("requisition_id", "purchase.requisition").String("Purchase Agreement").Required().Index().OnDelete(Strata::Cascade);
	Strata::FInteger Sequence = Integer("sequence").String("Sequence").Default(10);
	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product").Domain("[('purchase_ok', '=', True), ('type', '!=', 'combo')]").Required().Index().OnDelete(Strata::Restrict).CheckCompany();
	Strata::FFloat ProductQty = Float("product_qty").String("Quantity").Digits(Stock::QuantityDigits).Default(0.0);
	Strata::FMany2one UomId = Many2one("uom_id", "uom.uom").String("Unit").Domain("[('category_id', '=', uom_category_id)]").Required().OnDelete(Strata::Restrict);
	Strata::FMany2one UomCategoryId = Many2one("uom_category_id", "uom.category").String("Kind of Unit").Related("product_id.uom_id.category_id");
	Strata::FFloat PriceUnit = Float("price_unit").String("Unit Price").Digits(Purchase::PriceDigits).Default(0.0).Help("What one costs, in the agreement's currency.");
	// What the price list last said: whatever differs from it was typed by a person and stays.
	Strata::FFloat TechnicalPriceUnit = Float("technical_price_unit").String("Price Filled In").Digits(Purchase::PriceDigits).Default(0.0);
	Strata::FMonetary PriceSubtotal = Monetary("price_subtotal").String("Amount").CurrencyField("currency_id").Compute("_compute_subtotal").Depends({"product_qty", "price_unit", "currency_id"}).Store();
	Strata::FFloat QtyOrdered = Float("qty_ordered").String("Ordered").Digits(Stock::QuantityDigits).Compute("_compute_ordered").Depends({"product_id", "uom_id", "requisition_id"}).DependsOnModels({"purchase.order", "purchase.order.line", "purchase.requisition.line"}).Help("What the confirmed orders of this agreement ask for, in the line's unit.");
	Strata::FOne2many SupplierInfoIds = One2many("supplier_info_ids", "product.supplierinfo", "purchase_requisition_line_id").String("Vendor Prices");

	// Its agreement's, kept beside it.
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Related("requisition_id.company_id").Store().Index();
	Strata::FMany2one CurrencyId = Many2one("currency_id", "res.currency").String("Currency").Related("requisition_id.currency_id").Store();

	Strata::FConstraint QuantityNotNegative = Check("product_qty_not_negative", Strata::FDomain{{.Field = "product_qty", .OperatorCode = ST_GE, .Value = 0.0}}, "An agreement cannot be about less than nothing.");
	Strata::FConstraint PriceNotNegative = Check("price_unit_not_negative", Strata::FDomain{{.Field = "price_unit", .OperatorCode = ST_GE, .Value = 0.0}}, "An agreed price cannot be less than nothing.");
	Strata::FRecordRule LineCompanyRule = Rule("purchase_requisition_line_comp_rule", LOCTEXT("RuleLineCompany", "Lines of purchase agreements of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();

	STRATA_METHOD("_compute_subtotal", ComputeSubtotal)
	void ComputeSubtotal_Implementation();
	STRATA_METHOD("_compute_ordered", ComputeOrdered)
	void ComputeOrdered_Implementation();
	STRATA_CONSTRAINS("_check_product", CheckProduct, "product_id", "uom_id")
	void CheckProduct_Implementation();
	// A product chosen brings its unit and, on a template, the vendor's price.
	STRATA_ONCHANGE("_onchange_product_id", OnchangeProduct, "product_id")
	void OnchangeProduct_Implementation();
	STRATA_ONCHANGE("_onchange_quantity", OnchangeQuantity, "product_qty", "uom_id")
	void OnchangeQuantity_Implementation();

	// A line changes as its agreement allows, whose row is kept meanwhile, and the vendor's price with it.
	PURCHASE_KEPT_WRITES()
};

// class PurchaseRequisition(models.Model):
//     _name = 'purchase.requisition'
//
// An agreement. It starts as a draft; confirmed, orders are made of it; closed or cancelled, its prices hold no longer.
struct FAgreement : Strata::TModel<FAgreement>
{
	STRATA_MODEL_CLASS(FAgreement)
	static constexpr auto _name = "purchase.requisition";
	static constexpr auto _description = "Purchase Agreement";
	static constexpr auto _inherit = "mail.thread, mail.activity.mixin";
	static constexpr auto _order = "id desc";

	Strata::FChar Name = Char("name").String("Agreement").Required().Readonly().Default("New").TextIndex().Copy(false);
	Strata::FBoolean Active = Boolean("active").String("Active").Default(true);
	Strata::FChar Reference = Char("reference").String("Reference").Help("The vendor's own number of the agreement, or what it is about.");
	Strata::FSelection RequisitionType = Selection("requisition_type", {{"blanket_order", "Blanket Order"}, {"purchase_template", "Purchase Template"}}).String("Agreement Type").Default("blanket_order").Required().Help("Blanket Order: the vendor sells at these prices while the agreement is confirmed. Purchase Template: a request with these products and quantities is made whenever it is needed.");
	Strata::FMany2one VendorId = Many2one("vendor_id", "res.partner").String("Vendor").Index().OnDelete(Strata::Restrict).CheckCompany().Tracking();
	Strata::FMany2one UserId = Many2one("user_id", "res.users").String("Purchase Representative").DefaultFrom("_default_buyer").Index().Assigns();
	Strata::FDate DateStart = Date("date_start").String("Start Date").Tracking().Help("Requests made of the agreement before this day are for this day.");
	Strata::FDate DateEnd = Date("date_end").String("End Date").Tracking().Help("When the agreement is to end. It holds until somebody closes it.");
	Strata::FText Description = Text("description").String("Terms and Conditions");
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Required().Index().DefaultFrom("_default_company");
	Strata::FMany2one CurrencyId = Many2one("currency_id", "res.currency").String("Currency").Required().DefaultFrom("_default_currency").OnDelete(Strata::Restrict);
	Strata::FMany2one PickingTypeId = Many2one("picking_type_id", "stock.picking.type").String("Deliver To").Domain("[('code', '=', 'incoming'), ('company_id', '=', company_id)]").DefaultFrom("_default_receipt_type").OnDelete(Strata::SetNull).CheckCompany().Help("The receipts the goods come in by: those of the company's first warehouse, unless you choose others.");
	Strata::FSelection State = Selection("state", {{"draft", "Draft"}, {"confirmed", "Confirmed"}, {"done", "Closed"}, {"cancel", "Cancelled"}}).String("Status").Default("draft").Required().Readonly().Index().Copy(false).Tracking();
	Strata::TOne2many<FAgreementLine> LineIds = One2many("line_ids", "purchase.requisition.line", "requisition_id").String("Products to Purchase").Copy(true);
	Strata::FOne2many PurchaseIds = One2many("purchase_ids", "purchase.order", "requisition_id").String("Purchase Orders");
	Strata::FInteger OrderCount = Integer("order_count").String("Number of Orders").CountOf("purchase_ids");

	Strata::FRecordRule AgreementCompanyRule = Rule("purchase_requisition_comp_rule", LOCTEXT("RuleCompany", "Purchase agreements of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();

	STRATA_METHOD("_default_receipt_type", DefaultReceiptType)
	Strata::FValue DefaultReceiptType_Implementation();
	STRATA_METHOD("_default_currency", DefaultCurrency)
	Strata::FValue DefaultCurrency_Implementation()
	{
		return Env().Company().Get("currency_id");
	}
	STRATA_METHOD("_default_buyer", DefaultBuyer)
	Strata::FValue DefaultBuyer_Implementation()
	{
		return Env().Uid() > 1 ? Strata::FValue::Ref(Env().Uid()) : Strata::FValue();
	}
	STRATA_CONSTRAINS("_check_days", CheckDays, "date_start", "date_end")
	void CheckDays_Implementation();
	// Says when the vendor has another blanket order already.
	STRATA_ONCHANGE("_onchange_vendor_id", OnchangeVendor, "vendor_id")
	Strata::FVals OnchangeVendor_Implementation();
	// Another company has its own currency and its own receipts.
	STRATA_ONCHANGE("_onchange_company_id", OnchangeCompany, "company_id")
	void OnchangeCompany_Implementation();

	PURCHASE_KEPT_WRITES()

	// The buttons. Each asks whether the user may change the agreements and keeps them to itself.
	STRATA_METHOD("action_confirm", ActionConfirm)
	bool ActionConfirm_Implementation();
	STRATA_METHOD("action_draft", ActionDraft)
	bool ActionDraft_Implementation();
	STRATA_METHOD("action_cancel", ActionCancel)
	bool ActionCancel_Implementation();
	STRATA_METHOD("action_done", ActionClose)
	Strata::FVals ActionClose_Implementation();
	// Opens a new request of the agreement.
	STRATA_METHOD("action_new_quotation", ActionNewQuotation)
	Strata::FVals ActionNewQuotation_Implementation();
};

// class SupplierInfo(models.Model):
//     _inherit = 'product.supplierinfo'
//
// A price that holds because of an agreement, and goes with it.
struct FAgreementPrice : Strata::TModel<FAgreementPrice>
{
	STRATA_MODEL_CLASS(FAgreementPrice)
	static constexpr auto _inherit = "product.supplierinfo";

	Strata::FMany2one RequisitionLineId = Many2one("purchase_requisition_line_id", "purchase.requisition.line").String("Agreement Line").Readonly().Copy(false).Index().OnDelete(Strata::Cascade);
	Strata::FMany2one RequisitionId = Many2one("purchase_requisition_id", "purchase.requisition").String("Agreement").Related("purchase_requisition_line_id.requisition_id");

	STRATA_METHOD("_prices_for_order", PricesForOrder)
	Strata::FRecordset PricesForOrder_Implementation(Strata::FSuper Super, int64_t Order);
	STRATA_METHOD("_order_values", OrderValues)
	Strata::FVals OrderValues_Implementation(Strata::FSuper Super, Strata::FVals Values);
};

// class PurchaseOrder(models.Model):
//     _inherit = 'purchase.order'
//
// A request made of an agreement: it goes to that vendor, at those prices.
struct FAgreementOrder : Strata::TModel<FAgreementOrder>
{
	STRATA_MODEL_CLASS(FAgreementOrder)
	static constexpr auto _inherit = "purchase.order";

	Strata::FMany2one RequisitionId = Many2one("requisition_id", "purchase.requisition").String("Agreement").Domain("[('state', '=', 'confirmed'), ('company_id', '=', company_id), '|', ('vendor_id', '=', partner_id), ('vendor_id', '=', False)]").Copy(false).Index().OnDelete(Strata::SetNull).CheckCompany().Help("The request goes to the agreement's vendor at its prices. Its products are added to the request when you save it.");
	Strata::FSelection RequisitionType = Selection("requisition_type", {}).String("Agreement Type").Related("requisition_id.requisition_type");

	STRATA_ONCHANGE("_onchange_requisition_id", OnchangeRequisition, "requisition_id")
	void OnchangeRequisition_Implementation();
	STRATA_CONSTRAINS("_check_requisition_vendor", CheckRequisitionVendor, "requisition_id", "partner_id")
	void CheckRequisitionVendor_Implementation();
	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// A request made of a blanket order starts without quantities: one that still has none is not ordered by mistake.
	STRATA_METHOD("button_confirm", ButtonConfirm)
	bool ButtonConfirm_Implementation(Strata::FSuper Super);
	// Requests of different agreements stay apart.
	STRATA_METHOD("_merge_terms", MergeTerms)
	std::string MergeTerms_Implementation(Strata::FSuper Super);
	STRATA_METHOD("_orders_for_price", OrdersForPrice)
	Strata::FRecordset OrdersForPrice_Implementation(Strata::FSuper Super, int64_t Price);
};

#undef LOCTEXT_NAMESPACE
