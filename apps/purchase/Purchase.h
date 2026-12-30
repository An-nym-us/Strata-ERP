// The purchase app's orders: what is bought from a vendor, line by line, and the states an order goes through. Other apps
// include this. What a vendor charges is in PurchasePrices.h.
#pragma once

#include <contacts/Contacts.h>
#include <stock/StockSteps.h>

#include <string>
#include <string_view>

#define LOCTEXT_NAMESPACE "Purchase"

namespace Purchase
{
	// The buttons of an order, for other apps and tests to call (PurchaseOrder.cpp).
	inline constexpr Strata::TMethod<bool()> ConfirmOrder{"button_confirm"};
	inline constexpr Strata::TMethod<bool()> CancelOrder{"button_cancel"};
	inline constexpr Strata::TMethod<bool()> ReopenOrder{"button_draft"};
	inline constexpr Strata::TMethod<bool()> LockOrder{"button_lock"};
	inline constexpr Strata::TMethod<bool()> UnlockOrder{"button_unlock"};

	// Prices of one unit are kept finer than money is paid in: a screw may cost 0.0125.
	inline constexpr int PriceDigits = 4;
	inline constexpr double QuantityStep = 0.0001; // quantities nearer to each other than half of it are the same
	// Whether the vendor may still be told something else: a request for quotation, sent or not.
	bool IsRequest(const Strata::FRecordset& Order);
	// Whether the order was placed with the vendor, locked since or not.
	bool IsPlaced(const Strata::FRecordset& Order);
} // namespace Purchase

// class ResConfigSettings(models.TransientModel):
//     _inherit = 'res.config.settings'
//
// What Purchase lets an administrator choose, each kept per company.
struct FPurchaseSettings : Strata::TExtend<FPurchaseSettings, Strata::FResConfigSettings>
{
	STRATA_MODEL_CLASS(FPurchaseSettings)
	Strata::FSelection PoLock = Selection("po_lock", {{"edit", "Can still be changed"}, {"lock", "Are locked"}}).String("Confirmed Orders").Default("edit").Help("Whether a purchase order is locked as soon as it is confirmed. A locked order is changed only once a Purchase administrator unlocked it.");
};

// class PurchaseOrderLine(models.Model):
//     _name = 'purchase.order.line'
//
// So much of one product, at a price, by a day. Its description, unit, price and day are filled in from the product and
// what the vendor charges for it, wherever they are not given.
struct FPurchaseOrderLine : Strata::TModel<FPurchaseOrderLine>
{
	STRATA_MODEL_CLASS(FPurchaseOrderLine)
	static constexpr auto _name = "purchase.order.line";
	static constexpr auto _description = "Purchase Order Line";
	static constexpr auto _order = "order_id, sequence, id";

	Strata::FMany2one OrderId = Many2one("order_id", "purchase.order").String("Order").Required().Index().OnDelete(Strata::Cascade);
	Strata::FInteger Sequence = Integer("sequence").String("Sequence").Default(10);
	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product").Domain("[('purchase_ok', '=', True), ('type', '!=', 'combo')]").Required().Index().OnDelete(Strata::Restrict).CheckCompany();
	Strata::FText Name = Text("name").String("Description").Required();
	Strata::FFloat ProductQty = Float("product_qty").String("Quantity").Digits(Stock::QuantityDigits).Default(1.0).Required();
	Strata::FMany2one UomId = Many2one("uom_id", "uom.uom").String("Unit").Domain("[('category_id', '=', uom_category_id)]").Required().OnDelete(Strata::Restrict);
	Strata::FMany2one UomCategoryId = Many2one("uom_category_id", "uom.category").String("Kind of Unit").Related("product_id.uom_id.category_id");
	Strata::FFloat PriceUnit = Float("price_unit").String("Unit Price").Digits(Purchase::PriceDigits).Default(0.0).Required().Help("What one costs, in the order's currency.");
	Strata::FFloat Discount = Float("discount").String("Discount (%)").Digits(2).Default(0.0);
	Strata::FMany2one PricedForId = Many2one("priced_for_id", "res.partner").String("Priced for").OnDelete(Strata::SetNull).Help("The vendor whose price and description the line took. When the order goes to another one, it takes theirs.");
	// What was last filled in, as Odoo keeps it for the price: whatever differs from it was typed by a person and stays.
	Strata::FFloat TechnicalPriceUnit = Float("technical_price_unit").String("Price Filled In").Digits(Purchase::PriceDigits).Default(0.0);
	Strata::FText TechnicalName = Text("technical_name").String("Description Filled In");
	Strata::FDatetime TechnicalDatePlanned = Datetime("technical_date_planned").String("Arrival Filled In").DefaultFrom("_default_arrival").Copy(false);
	Strata::FMonetary PriceSubtotal = Monetary("price_subtotal").String("Subtotal").CurrencyField("currency_id").Compute("_compute_subtotal").Depends({"product_qty", "price_unit", "discount", "currency_id"}).Store();
	Strata::FDatetime DatePlanned = Datetime("date_planned").String("Expected Arrival").Required().DefaultFrom("_default_arrival").Copy(false).Help("When the vendor is to have delivered it.");

	Strata::FOne2many MoveIds = One2many("move_ids", "stock.move", "purchase_line_id").String("Stock Moves");
	Strata::FOne2many MoveDestIds = One2many("move_dest_ids", "stock.move", "created_purchase_line_id").String("Downstream Moves"); // those that wait for what the line brings
	Strata::FFloat QtyReceived = Float("qty_received").String("Received").Digits(Stock::QuantityDigits).Default(0.0).Readonly().Copy(false).Help("What the vendor delivered, less what went back to them, in the line's unit.");

	// Its order's, kept beside it: what the lists of lines filter by and the record rule reads.
	Strata::FSelection State = Selection("state", {}).String("Status").Related("order_id.state").Store();
	Strata::FMany2one PartnerId = Many2one("partner_id", "res.partner").String("Vendor").Related("order_id.partner_id").Store().Index();
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Related("order_id.company_id").Store().Index();
	Strata::FMany2one CurrencyId = Many2one("currency_id", "res.currency").String("Currency").Related("order_id.currency_id").Store();

	Strata::FConstraint QuantityNotNegative = Check("product_qty_not_negative", Strata::FDomain{{.Field = "product_qty", .OperatorCode = ST_GE, .Value = 0.0}}, "You cannot order less than nothing.");

	Strata::FRecordRule LineCompanyRule = Rule("purchase_order_line_comp_rule", LOCTEXT("RuleLineCompany", "Lines of purchase orders of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();

	STRATA_METHOD("_default_arrival", DefaultArrival)
	Strata::FValue DefaultArrival_Implementation();
	STRATA_METHOD("_compute_subtotal", ComputeSubtotal)
	void ComputeSubtotal_Implementation();
	STRATA_CONSTRAINS("_check_unit", CheckUnit, "product_id", "uom_id")
	void CheckUnit_Implementation();
	STRATA_CONSTRAINS("_check_product", CheckProduct, "product_id")
	void CheckProduct_Implementation();
	// A product chosen brings its unit, its description and, from the vendor's prices, the least quantity they sell it in, its
	// price and its day.
	STRATA_ONCHANGE("_onchange_product_id", OnchangeProduct, "product_id")
	void OnchangeProduct_Implementation();
	// Another quantity or unit may have another price. One typed by hand stays.
	STRATA_ONCHANGE("_onchange_quantity", OnchangeQuantity, "product_qty", "uom_id")
	void OnchangeQuantity_Implementation();

	// A line is made, changed and deleted as its order allows, whose row is kept meanwhile: one confirmed or locked at the
	// same moment is read as it is then.
	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("unlink", OnUnlink)
	bool OnUnlink_Implementation(Strata::FSuper Super);
};

// class PurchaseOrder(models.Model):
//     _name = 'purchase.order'
//
// An order to one vendor. It starts as a request for quotation; confirmed, it is an order whose vendor, currency and place
// of delivery stay; locked, nothing of it changes until an administrator unlocks it.
struct FPurchaseOrder : Strata::TModel<FPurchaseOrder>
{
	STRATA_MODEL_CLASS(FPurchaseOrder)
	static constexpr auto _name = "purchase.order";
	static constexpr auto _description = "Purchase Order";
	static constexpr auto _inherit = "mail.thread, mail.activity.mixin";
	static constexpr auto _order = "priority desc, id desc";

	Strata::FChar Name = Char("name").String("Order Reference").Required().Readonly().Default("New").TextIndex().Copy(false);
	Strata::FSelection Priority = Selection("priority", {{"0", "Normal"}, {"1", "Urgent"}}).String("Priority").Default("0");
	Strata::FChar Origin = Char("origin").String("Source Document").Copy(false).Help("What asked for this order.");
	Strata::FMany2one PartnerId = Many2one("partner_id", "res.partner").String("Vendor").Required().Index().OnDelete(Strata::Restrict).CheckCompany().Tracking();
	Strata::FChar PartnerRef = Char("partner_ref").String("Vendor Reference").Copy(false).Help("The number the vendor gave the order.");
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Required().Index().DefaultFrom("_default_company");
	Strata::FMany2one CurrencyId = Many2one("currency_id", "res.currency").String("Currency").Required().DefaultFrom("_default_currency").OnDelete(Strata::Restrict);
	Strata::FMany2one UserId = Many2one("user_id", "res.users").String("Buyer").DefaultFrom("_default_buyer").Index().Tracking().Assigns();
	Strata::FDatetime DateOrder = Datetime("date_order").String("Order Deadline").Required().DefaultFrom("_default_now").Copy(false).Help("Until when the request is to become an order.");
	Strata::FDatetime DateApprove = Datetime("date_approve").String("Confirmation Date").Readonly().Copy(false);
	Strata::FDatetime DatePlanned = Datetime("date_planned").String("Expected Arrival").Compute("_compute_date_planned").Depends({"order_line.date_planned"}).Store().Readonly(false).Copy(false).Index().Help("The first day one of its lines is expected. Another day given here is every line's.");
	Strata::FSelection State = Selection("state", {{"draft", "RFQ"}, {"sent", "RFQ Sent"}, {"purchase", "Purchase Order"}, {"locked", "Locked"}, {"cancel", "Cancelled"}}).String("Status").Default("draft").Required().Readonly().Index().Copy(false).Tracking();
	Strata::FMany2one PickingTypeId = Many2one("picking_type_id", "stock.picking.type").String("Deliver To").Domain("[('code', '=', 'incoming'), ('company_id', '=', company_id)]").Required().DefaultFrom("_default_receipt_type").OnDelete(Strata::Restrict).CheckCompany().Help("The receipts the goods come in by, and with them the warehouse.");
	Strata::TOne2many<FPurchaseOrderLine> OrderLine = One2many("order_line", "purchase.order.line", "order_id").String("Order Lines").Copy(true);
	Strata::FMonetary AmountUntaxed = Monetary("amount_untaxed").String("Total").CurrencyField("currency_id").Compute("_compute_amount").Depends({"order_line.price_subtotal"}).Store().Tracking();

	Strata::FSelection ReceiptStatus = Selection("receipt_status", {{"pending", "Not Received"}, {"partial", "Partially Received"}, {"full", "Fully Received"}}).String("Receipt Status").Readonly().Copy(false).Index().Help("Not Received: nothing came yet. Partially Received: some came and more is expected. Fully Received: nothing more is expected.");
	Strata::FOne2many PickingIds = One2many("picking_ids", "stock.picking", "purchase_id").String("Receptions");
	Strata::FInteger IncomingPickingCount = Integer("incoming_picking_count").String("Incoming Shipment count").CountOf("picking_ids");

	Strata::FRecordRule OrderCompanyRule = Rule("purchase_order_comp_rule", LOCTEXT("RuleCompany", "Purchase orders of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();

	STRATA_METHOD("_default_currency", DefaultCurrency)
	Strata::FValue DefaultCurrency_Implementation()
	{
		return Env().Company().Get("currency_id");
	}
	// An order is its maker's; one the system makes is nobody's.
	STRATA_METHOD("_default_buyer", DefaultBuyer)
	Strata::FValue DefaultBuyer_Implementation()
	{
		return Env().Uid() > 1 ? Strata::FValue::Ref(Env().Uid()) : Strata::FValue();
	}
	STRATA_METHOD("_default_receipt_type", DefaultReceiptType)
	Strata::FValue DefaultReceiptType_Implementation();
	STRATA_METHOD("_compute_date_planned", ComputeDatePlanned)
	void ComputeDatePlanned_Implementation();
	STRATA_METHOD("_compute_amount", ComputeAmount)
	void ComputeAmount_Implementation();
	// The order's receipts, or the only one (PurchaseReceipts.cpp).
	STRATA_METHOD("action_view_picking", ActionViewPicking)
	Strata::FVals ActionViewPicking_Implementation();
	STRATA_CONSTRAINS("_check_receipt_type", CheckReceiptType, "picking_type_id")
	void CheckReceiptType_Implementation();
	// Another company has its own currency and its own receipts.
	STRATA_ONCHANGE("_onchange_company_id", OnchangeCompany, "company_id")
	void OnchangeCompany_Implementation();

	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("unlink", OnUnlink)
	bool OnUnlink_Implementation(Strata::FSuper Super);

	// The buttons. Each asks whether the user may change the orders, keeps them to itself and reads them as they are then:
	// two who press at once do it once.
	STRATA_METHOD("action_mark_sent", ActionMarkSent)
	bool ActionMarkSent_Implementation();
	STRATA_METHOD("button_confirm", ButtonConfirm)
	bool ButtonConfirm_Implementation();
	STRATA_METHOD("button_cancel", ButtonCancel)
	bool ButtonCancel_Implementation();
	STRATA_METHOD("button_draft", ButtonDraft)
	bool ButtonDraft_Implementation();
	STRATA_METHOD("button_lock", ButtonLock)
	bool ButtonLock_Implementation();
	STRATA_METHOD("button_unlock", ButtonUnlock)
	bool ButtonUnlock_Implementation();
};

// class ResPartner(models.Model):
//     _inherit = 'res.partner'
//
// What was ordered from a contact, counted as the user may see it.
struct FPurchasePartner : Strata::TExtend<FPurchasePartner, FContactsPartner>
{
	STRATA_MODEL_CLASS(FPurchasePartner)
	Strata::FOne2many PurchaseOrderIds = One2many("purchase_order_ids", "purchase.order", "partner_id").String("Purchase Orders").Groups("purchase.group_purchase_user");
	Strata::FMany2one BuyerId = Many2one("buyer_id", "res.users").String("Buyer").OnDelete(Strata::SetNull).Groups("purchase.group_purchase_user").Help("Whose the requests are that are made by themselves for this vendor. Empty: nobody's.");
	Strata::FInteger PurchaseOrderCount = Integer("purchase_order_count").String("Purchase Order Count").CountOf("purchase_order_ids").Groups("purchase.group_purchase_user");
};

#undef LOCTEXT_NAMESPACE
