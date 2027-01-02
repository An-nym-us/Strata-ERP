// The sale app's models. Other apps include this to use them and to add to them. What ties them to Inventory's moves and
// transfers is in SaleDelivery.h.
#pragma once
#include <contacts/Contacts.h>
#include <stock/StockMoves.h>

#include <atomic>

namespace Sale
{
	inline constexpr Strata::TField<double> DefaultCredit{"default_credit"}; // a setting
	inline constexpr Strata::TField<double> CreditLimit{"credit_limit"};
	inline constexpr Strata::TField<int64_t> PartnerId{"partner_id"};
	inline constexpr Strata::TField<double> Amount{"amount"};
	inline constexpr Strata::TField<std::string_view> State{"state"};
	inline constexpr Strata::TField<Strata::FRecordset> LineIds{"line_ids"}; // on sale.order
	inline constexpr Strata::TField<int64_t> OrderId{"order_id"};            // on sale.order.line
	inline constexpr Strata::TField<double> Price{"price"};                  // of one, in the line's unit
	inline constexpr Strata::TField<double> Subtotal{"price_subtotal"};      // of the line
	inline constexpr Strata::TField<double> QtyOrdered{"product_uom_qty"};   // in the line's unit
	inline constexpr Strata::TField<double> QtyDelivered{"qty_delivered"};   // in the line's unit
	inline constexpr Strata::TField<int64_t> CustomerLead{"customer_lead"};  // of the line, in days
	inline constexpr Strata::TField<std::string_view> DeliveryStatus{"delivery_status"};
	// What a line's stock figures are worked out from: the line, its order, and the lines before it, which take their part.
	// Written out where it is given: kept as a constexpr std::initializer_list its names were empty where Visual Studio 2022
	// built it for debugging (820).
	template <typename TDeclared>
	TDeclared& ReadsStockFigures(TDeclared& Field)
	{
		return Field.Depends({"product_id", "product_uom_id", "customer_lead", "order_id.warehouse_id", "order_id.commitment_date", "order_id.state", "order_id.line_ids.product_id", "order_id.line_ids.product_uom_id", "order_id.line_ids.product_uom_qty", "order_id.line_ids.customer_lead", "order_id.line_ids.route_ids", "route_ids"}).DependsContext({"company_id", "warehouse_id", "commitment_date"});
	}
	inline constexpr Strata::TMethod<bool()> Confirm{"confirm"};
	inline constexpr Strata::TMethod<bool()> Cancel{"action_cancel"};
	inline constexpr Strata::TMethod<bool()> SetToDraft{"action_draft"};
	inline constexpr Strata::TMethod<bool()> MarkSent{"action_quotation_sent"};
	inline constexpr Strata::TMethod<bool()> Lock{"action_lock"};
	inline constexpr Strata::TMethod<bool()> Unlock{"action_unlock"};
	inline constexpr Strata::TMethod<double()> Total{"total"};
	// Computed fields, and the methods that work them out (another app can override those).
	inline constexpr Strata::TField<double> TotalAmount{"total_amount"};             // on sale.order: the sum of its lines, stored
	inline constexpr Strata::TField<std::string_view> PartnerEmail{"partner_email"}; // on sale.order: the customer's email
	inline constexpr Strata::TField<Strata::FRecordset> OrderIds{"order_ids"};       // on res.partner
	inline constexpr Strata::TField<double> Revenue{"revenue"};                      // on res.partner: the sum of its orders the reader may see, added up when read
	inline constexpr Strata::TMethod<void()> ComputeTotal{"sale_compute_total"};

	// A service kept for as long as the database is open: counts how often contacts
	// were changed. Every thread shares it, so the count is atomic.
	struct FCounter
	{
		FCounter() = default;
		FCounter(const FCounter&) = delete;
		FCounter& operator=(const FCounter&) = delete;
		FCounter(FCounter&&) = delete;
		FCounter& operator=(FCounter&&) = delete;
		~FCounter() = default;

		std::atomic<int64_t> Changes{0};
	};
} // namespace Sale

// Texts people read are written with LOCTEXT: the English here is the source,
// and a language's i18n/<language>.po holds its words for each key (`strata gather` keeps it in line).
#define LOCTEXT_NAMESPACE "Sale"

// class ResConfigSettings(models.TransientModel):
//     _inherit = 'res.config.settings'
//
// What the app lets an administrator choose, each kept per company.
struct FSaleSettings : Strata::TExtend<FSaleSettings, Strata::FResConfigSettings>
{
	STRATA_MODEL_CLASS(FSaleSettings)
	Strata::FBoolean UseCreditLimit = Boolean("use_credit_limit").String("Sales Credit Limit").Help("A quotation says when its customer owes more than their credit limit with it. It can be confirmed all the same.").Default(false);
	Strata::FBoolean LockConfirmed = Boolean("group_auto_done_setting").String("Lock Confirmed Sales").Default(false).Help("An order is locked as soon as it is confirmed: nothing of it changes until a Sales administrator unlocks it.");
	Strata::FBoolean Discounts = Boolean("group_discount_per_so_line").String("Discounts").Default(false).Help("Order lines can have a discount, in percent, and an order one for all of its lines or an amount taken off.");
	Strata::FBoolean Pricelists = Boolean("group_product_pricelist").String("Pricelists").Default(false).Help("Prices by customer, country, quantity or period, also in another currency.");
	Strata::FFloat SecurityLead = Float("security_lead").String("Security Lead Time for Sales").Default(0.0).Help("Deliveries are planned so many days before the day the customer expects them.");
	Strata::FInteger ValidityDays = Integer("quotation_validity_days").String("Default Quotation Validity").Default(30).Help("How many days a new quotation can be accepted, and 0 for no end.");
	Strata::FFloat DefaultCredit = Float("default_credit").String("Default Credit Limit").Help("The limit of every customer who has none of their own. 0: any amount.").Default(0.0);
};

// class IrSetting(models.Model):
//     _inherit = 'ir.setting'
//
// Gives whoever sells the roles that show discounts and price lists, for as long as their switches are on.
struct FSaleSetting : Strata::TExtend<FSaleSetting, Strata::FIrSetting>
{
	STRATA_MODEL_CLASS(FSaleSetting)
	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

// class SaleOrderLine(models.Model):
//     _name = 'sale.order.line'
//
// Something sold: a product, with how much of it in which unit and the price of one, or words and a price alone.
struct FSaleOrderLine : Strata::TModel<FSaleOrderLine>
{
	STRATA_MODEL_CLASS(FSaleOrderLine)
	static constexpr auto _name = "sale.order.line";
	static constexpr auto _description = "Sales order line";

	Strata::FChar Name = Char("name").String("Description").Required();
	Strata::FMany2one OrderId = Many2one("order_id", "sale.order").Required().String("Order").OnDelete(Strata::Cascade); // lines go with their order
	Strata::TMany2one<FProductProduct> ProductId = Many2one("product_id", "product.product").String("Product").Domain("[('sale_ok', '=', True)]").Index().OnDelete(Strata::Restrict);
	Strata::FFloat ProductUomQty = Float("product_uom_qty").String("Quantity").Digits(Stock::QuantityDigits).Default(1.0).Required();
	Strata::FMany2one ProductUomId = Many2one("product_uom_id", "uom.uom").String("Unit").Domain("[('category_id', '=', product_uom_category_id)]").OnDelete(Strata::Restrict);
	Strata::FMany2one ProductUomCategoryId = Many2one("product_uom_category_id", "uom.category").String("Unit Category").Related("product_id.uom_id.category_id");
	Strata::FFloat Price = Float("price").String("Unit Price").Default(0.0);
	// What the product itself costs in the line's unit, when that was last filled in: another price was typed by somebody.
	Strata::FFloat PriceProposed = Float("price_proposed").String("Proposed Price");
	Strata::FFloat Discount = Float("discount").String("Discount (%)").Digits(2).Default(0.0).Help("How much of the price the customer does not pay.");
	Strata::FFloat PriceSubtotal = Float("price_subtotal").String("Subtotal").Compute("_compute_price_subtotal").Depends({"product_uom_qty", "price", "discount", "order_id.currency_id"}).Store();
	Strata::FMany2one CurrencyId = Many2one("currency_id", "res.currency").String("Currency").Related("order_id.currency_id");
	Strata::FInteger CustomerLead = Integer("customer_lead").String("Lead Time").Default(0).Required().Help("The days between the confirmation of the order and its delivery. The product says how many to begin with.");
	Strata::FMany2many RouteIds = Many2many("route_ids", "stock.route").String("Routes").Domain("[('sale_selectable', '=', True)]").Help("How the goods of this line are brought, before what the product and the warehouse say.");
	// The moves that bring this line's goods to the customer, and back from there (SaleDelivery.h). Not the steps before them.
	Strata::FOne2many MoveIds = One2many("move_ids", "stock.move", "sale_line_id").String("Stock Moves").Groups("stock.group_stock_user");
	// Of goods: written when moves of the line are done (Sale::CountDelivered), by nobody else.
	Strata::FFloat QtyDelivered = Float("qty_delivered").String("Delivered").Digits(Stock::QuantityDigits).Default(0.0).Copy(false).Help("What reached the customer, less what came back, in the line's unit. Of a service, what somebody typed.");
	Strata::FSelection QtyDeliveredMethod = Selection("qty_delivered_method", {{"manual", "Typed"}, {"stock_move", "Stock Moves"}}).String("How Delivered Is Known").Compute("_compute_qty_delivered_method").Depends({"product_id"});
	Strata::FBoolean ProductUpdatable = Boolean("product_updatable").String("Can Become Another Product").Compute("_compute_product_updatable").Depends({"product_id", "qty_delivered", "order_id.state"}).DependsOnModels({"stock.move"}); // since 19
	// Empty where there is nothing to say: words alone, a service, a warehouse the reader may not see.
	Strata::FFloat QtyOnHand = Sale::ReadsStockFigures(Float("qty_available_today").String("On Hand").Digits(Stock::QuantityDigits).Compute("_compute_stock_figures")).Help("What is in the order's warehouse now, in the line's unit.");
	Strata::FFloat QtyForecast = Sale::ReadsStockFigures(Float("virtual_available_at_date").String("Forecasted").Digits(Stock::QuantityDigits).Compute("_compute_stock_figures")).Help("What there will be in the order's warehouse when the goods are to leave, less what the lines before this one take, in the line's unit.");

	Strata::FConstraint LeadTimeNotNegative = Check("customer_lead_not_negative", Strata::FDomain{{.Field = "customer_lead", .OperatorCode = ST_GE, .Value = 0}}, "A customer cannot get the goods before the order.");

	// A line is seen with its order (Odoo's sale_order_line_comp_rule, _personal_rule and _see_all).
	// speed: each reads the order's row; Odoo keeps the company and salesperson on the line as well.
	Strata::FRecordRule CompanyRule = Rule("sale_order_line_comp_rule", LOCTEXT("RuleLineCompany", "Lines of orders of the companies the user works in"),
	                                       Strata::FDomain{{.Field = "order_id.company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}})
	                                      .Global();
	Strata::FRecordRule PersonalRule = Rule("sale_order_line_personal_rule", LOCTEXT("RuleLinePersonal", "Lines of orders where the user is the salesperson, or nobody is"),
	                                        Strata::FDomain{{.Field = "order_id.user_id", .OperatorCode = ST_EQ, .Value = Strata::UserId}} || Strata::FDomain{{.Field = "order_id.user_id", .OperatorCode = ST_EQ, .Value = Strata::FValue()}})
	                                       .OnFor({"sale.group_sale_salesman"});
	Strata::FRecordRule SeeAllRule = Rule("sale_order_line_see_all", LOCTEXT("RuleLineAll", "Every order line"), Strata::FDomain()).OnFor({"sale.group_sale_salesman_all_leads"});

	STRATA_METHOD("_compute_price_subtotal", ComputePriceSubtotal)
	void ComputePriceSubtotal_Implementation();
	// The product and its unit are ones the line may have: of the order's company or of every one, and of the same kind.
	STRATA_CONSTRAINS("_check_product", CheckProduct, "product_id", "product_uom_id", "order_id")
	void CheckProduct_Implementation();
	// A line told its product is told its words, unit and price too, while it is typed and when it is made without a form.
	STRATA_ONCHANGE("_onchange_product_id", OnchangeProduct, "product_id")
	void OnchangeProduct_Implementation();
	STRATA_ONCHANGE("_onchange_product_uom_id", OnchangeUnit, "product_uom_id")
	void OnchangeUnit_Implementation();
	// A price list may have another price from some quantity on.
	STRATA_ONCHANGE("_onchange_product_uom_qty", OnchangeQuantity, "product_uom_qty")
	void OnchangeQuantity_Implementation();
	// Says when more is asked for than the order's warehouse will have.
	STRATA_ONCHANGE("_onchange_enough_stock", OnchangeEnoughStock, "product_id", "product_uom_qty", "product_uom_id")
	Strata::FVals OnchangeEnoughStock_Implementation();
	STRATA_METHOD("_compute_qty_delivered_method", ComputeDeliveredMethod)
	void ComputeDeliveredMethod_Implementation();
	// Until something of a line is under way or was delivered, another product may be sold on it.
	STRATA_METHOD("_compute_product_updatable", ComputeProductUpdatable)
	void ComputeProductUpdatable_Implementation();
	STRATA_METHOD("_compute_stock_figures", ComputeStockFigures)
	void ComputeStockFigures_Implementation();

	STRATA_METHOD("create", FillOnCreate)
	Strata::FRecordset FillOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// A confirmed order's deliveries follow its lines: more is asked for or less, never less than was delivered, and what
	// is sold and in which unit stays once anything of it is under way.
	STRATA_METHOD("write", FollowOnWrite)
	bool FollowOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// A line whose goods are under way or were delivered is not deleted: its quantity is set to nothing instead.
	STRATA_METHOD("unlink", RefuseUnlink)
	bool RefuseUnlink_Implementation(Strata::FSuper Super);
};

// class ResPartner(models.Model):
//     _inherit = 'res.partner'
//
// Adds to the contact as the contacts app made it. Built on its class, so Name,
// Email, Kind and the rest are members here as well.
struct FSalePartner : Strata::TExtend<FSalePartner, FContactsPartner>
{
	STRATA_MODEL_CLASS(FSalePartner)
	// Their limit in every company that gave them none of its own (SaleCredit.h). 0: they have none.
	Strata::FFloat CreditLimit = Float("credit_limit").String("Credit Limit of Every Company").Default(0.0).Copy(false).Groups("sale.group_sale_manager").Help("What they may owe a company that gave them no limit of its own. 0: the default of the settings counts.");
	// What they may owe the company at work, kept in a row of its own (FSaleCustomerCredit). Code asks Sale::CreditLimitOf.
	Strata::FFloat CompanyCreditLimit = Float("company_credit_limit").String("Credit Limit").Compute("_compute_credit_limit").Depends({"kind", "parent_id", "credit_limit"}).DependsContext({"company_id"}).DependsOnModels({"res.partner", "sale.customer.credit", "ir.setting"}).Inverse("_inverse_credit_limit").Copy(false).Groups("sale.group_sale_manager").Help("How much they may owe before a quotation warns. 0: any amount.");
	Strata::FBoolean UsePartnerCreditLimit = Boolean("use_partner_credit_limit").String("Partner Limit").Compute("_compute_credit_limit").Depends({"kind", "parent_id", "credit_limit"}).DependsContext({"company_id"}).DependsOnModels({"res.partner", "sale.customer.credit", "ir.setting"}).Inverse("_inverse_use_credit_limit").Copy(false).Groups("sale.group_sale_manager").Help("They have a limit of their own. Without it the default of the settings counts.");
	Strata::FBoolean ShowCreditLimit = Boolean("show_credit_limit").Compute("_compute_credit_limit").Depends({"kind", "parent_id", "credit_limit"}).DependsContext({"company_id"}).DependsOnModels({"res.partner", "sale.customer.credit", "ir.setting"}).Groups("sale.group_sale_manager");
	Strata::FFloat CreditToInvoice = Float("credit_to_invoice").String("Confirmed, Not Invoiced").Compute("_compute_credit_to_invoice").Depends({"kind", "parent_id"}).DependsContext({"company_id"}).DependsOnModels({"res.partner", "sale.order"}).Groups("sale.group_sale_manager").Help("What they and everybody of their company confirmed and was not invoiced for.");
	// Declared again: one more choice, and it may no longer be left empty.
	Strata::FSelection KindOrReseller = Selection("kind").SelectionAdd({{"reseller", "Reseller"}}).Required();
	Strata::FOne2many OrderIds = One2many("order_ids", "sale.order", "partner_id").String("Sales Orders");
	// Theirs in the company at work: kept in a row of its own (FSaleCustomerPricelist). Code asks Sale::PricelistFor.
	Strata::FMany2one PropertyProductPricelist = Many2one("property_product_pricelist", "product.pricelist").String("Pricelist").Compute("_compute_product_pricelist").Depends({"kind", "parent_id", "country_id"}).DependsContext({"company_id"}).DependsOnModels({"res.partner", "sale.customer.pricelist", "product.pricelist", "ir.setting"}).Inverse("_inverse_product_pricelist").Copy(false).Groups("sale.group_sale_salesman").Help("What their orders are priced by. Empty: by the first for their country.");
	// Worked out from the orders' totals, which are themselves worked out from their lines.
	// Worked out when read: stored, every order would rewrite its customer and wait for the customer's other orders.
	Strata::FFloat Revenue = Float("revenue").SumOf("order_ids", "total_in_company").Groups("sale.group_sale_salesman");
	Strata::FInteger SaleOrderCount = Integer("sale_order_count").String("Sale Order Count").CountOf("order_ids").Groups("sale.group_sale_salesman");

	STRATA_METHOD("_compute_product_pricelist", ComputePricelist)
	void ComputePricelist_Implementation();
	STRATA_METHOD("_inverse_product_pricelist", InversePricelist)
	void InversePricelist_Implementation();

	STRATA_METHOD("_compute_credit_limit", ComputeCreditLimit)
	void ComputeCreditLimit_Implementation();
	STRATA_METHOD("_inverse_credit_limit", InverseCreditLimit)
	void InverseCreditLimit_Implementation();
	STRATA_METHOD("_inverse_use_credit_limit", InverseUseLimit)
	void InverseUseLimit_Implementation();
	STRATA_METHOD("_compute_credit_to_invoice", ComputeToInvoice)
	void ComputeToInvoice_Implementation();

	// The contact's button "New Order": answers with an order's form to open, begun for this customer.
	STRATA_METHOD("action_new_order", ActionNewOrder)
	Strata::FVals ActionNewOrder_Implementation()
	{
		EnsureOne();
		return Env().Vals({{"type", "ir.actions.act_window"}, {"res_model", "sale.order"}, {"view_mode", "form"}, {"default_partner_id", Strata::FValue::Ref(Id())}});
	}

	// Overrides the contacts app's greeting; Super() runs the version this one replaces.
	STRATA_METHOD("greeting", Greeting)
	std::string Greeting_Implementation(Strata::FSuper Super)
	{
		return Super() + (KindOrReseller == "reseller" ? " (reseller)" : "");
	}

	// Every write on a contact, from any app, passes through here.
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals)
	{
		Env().Emit("partner.changed", {Strata::FValue(static_cast<int64_t>(Num()))});
		return Super(Vals);
	}
};

// class SaleOrder(models.Model):
//     _name = 'sale.order'
struct FSaleOrder : Strata::TModel<FSaleOrder>
{
	STRATA_MODEL_CLASS(FSaleOrder)
	static constexpr auto _name = "sale.order";
	static constexpr auto _inherit = "mail.thread, mail.activity.mixin";
	static constexpr auto _description = "Sales order";

	Strata::FChar Name = Char("name").String("Order Reference").Required().TextIndex().Default("New").Copy(false);
	Strata::TMany2one<FSalePartner> PartnerId = Many2one("partner_id", "res.partner").String("Customer").Required().OnDelete(Strata::Restrict).CheckCompany().Tracking(); // a customer with orders cannot be deleted; one the order's company shares
	Strata::FDatetime DateOrder = Datetime("date_order").String("Order Date").Required().Copy(false).DefaultFrom("sale_default_date").Help("When the quotation was made.");
	Strata::FDate ValidityDate = Date("validity_date").String("Expiration").Copy(false).DefaultFrom("_default_validity_date").Help("Until when the customer can accept it.");
	Strata::FBoolean IsExpired = Boolean("is_expired").String("Expired").Compute("_compute_is_expired").Depends({"state", "validity_date"});
	Strata::FText Note = Text("note").String("Terms and conditions");
	Strata::FFloat Amount = Float("amount").String("Extra Amount").Default(0.0); // charged on top of the lines
	Strata::FSelection State = Selection("state", {{"draft", "Quotation"}, {"sent", "Quotation Sent"}, {"sale", "Sales Order"}, {"cancel", "Cancelled"}}).String("Status").Default("draft").Copy(false).Tracking();
	// Changed by its two buttons alone. What it protects: Sale::RefuseLocked.
	Strata::FBoolean Locked = Boolean("locked").String("Locked").Default(false).Readonly().Copy(false).Tracking().Help("Nothing of a locked order changes until a Sales administrator unlocks it.");
	Strata::TOne2many<FSaleOrderLine> LineIds = One2many("line_ids", "sale.order.line", "order_id").String("Order Lines");
	// Kept up to date whenever a line is added, removed, moved or repriced; stored, so it can be searched.
	Strata::FFloat TotalAmount = Float("total_amount").Compute("sale_compute_total").Depends({"line_ids.price_subtotal"}).Store().Tracking();
	// By the customer's list, until somebody chooses another one: then the lines are priced anew when the order is saved.
	Strata::FMany2one PricelistId = Many2one("pricelist_id", "product.pricelist").String("Pricelist").Compute("_compute_pricelist_id").Depends({"partner_id", "company_id"}).Store().Readonly(false).OnDelete(Strata::Restrict).CheckCompany().Tracking().Help("Choosing another one prices the products of the order anew when it is saved.");
	Strata::FMany2one CurrencyId = Many2one("currency_id", "res.currency").String("Currency").Compute("_compute_currency_id").Depends({"pricelist_id", "company_id"}).Store();
	Strata::FFloat CurrencyRate = Float("currency_rate").String("Currency Rate").Compute("_compute_currency_rate").Depends({"currency_id", "company_id", "date_order"}).Store().Help("How much of the order's currency one of the company's is worth on the day of the order.");
	// What orders in different currencies are added up by.
	Strata::FFloat TotalInCompany = Float("total_in_company").String("Total in Company Currency").Compute("_compute_total_in_company").Depends({"total_amount", "currency_rate", "company_id"}).Store();
	// What the customer pays: the lines and the extra amount. Printed on the quotation.
	Strata::FFloat AmountTotal = Float("amount_total").String("To Pay").Compute("sale_compute_to_pay").Depends({"total_amount", "amount"});
	// As Odoo's: said on the quotation, and nothing is refused for it (SaleCredit.h).
	Strata::FText PartnerCreditWarning = Text("partner_credit_warning").String("Credit Warning").Compute("_compute_partner_credit_warning").Depends({"partner_id", "company_id", "state", "amount_total", "currency_rate"}).DependsOnModels({"sale.order", "sale.customer.credit", "res.partner", "ir.setting"}) /* since 19 */;
	Strata::FDatetime DateConfirmed = Datetime("date_confirmed").String("Confirmed On").Readonly().Copy(false);
	Strata::FMany2one PartnerShippingId = Many2one("partner_shipping_id", "res.partner").String("Delivery Address").Compute("_compute_partner_shipping_id").Depends({"partner_id"}).Store().Readonly(false).OnDelete(Strata::Restrict).CheckCompany().Tracking().Help("Where the goods go. Empty: to the customer.");
	Strata::FMany2one WarehouseId = Many2one("warehouse_id", "stock.warehouse").String("Warehouse").OnDelete(Strata::Restrict).CheckCompany().Help("Where the goods are taken from.");
	Strata::FSelection PickingPolicy = Selection("picking_policy", {{"direct", "As soon as possible"}, {"one", "When all products are ready"}}).String("Shipping Policy").Default("direct").Required().Help("All at once: the delivery waits for its last product, and is planned for the longest lead time.");
	Strata::FDatetime CommitmentDate = Datetime("commitment_date").String("Delivery Date").Copy(false).Tracking().Help("The day promised to the customer. Empty: the day the products can be there.");
	Strata::FDatetime ExpectedDate = Datetime("expected_date").String("Expected Date").Compute("_compute_expected_date").Depends({"state", "date_confirmed", "picking_policy", "line_ids.customer_lead", "line_ids.product_id"}).Help("When the products can be there, by their lead times.");
	Strata::FDatetime EffectiveDate = Datetime("effective_date").String("Effective Date").Compute("_compute_effective_date").Depends({"picking_ids", "picking_ids.state", "picking_ids.date_done", "picking_ids.location_dest_id", "picking_ids.location_dest_id.usage"}).Help("When the first delivery was done.");
	Strata::FChar ClientOrderRef = Char("client_order_ref").String("Customer Reference").Copy(false).Help("The number the customer gave the order.");
	// Every transfer made for the order: the steps before a delivery, the delivery and what comes back.
	Strata::FOne2many PickingIds = One2many("picking_ids", "stock.picking", "sale_id").String("Transfers").Groups("stock.group_stock_user");
	Strata::FInteger DeliveryCount = Integer("delivery_count").String("Deliveries").CountOf("picking_ids").Groups("stock.group_stock_user");
	// Written when the state of one of the order's transfers or what was delivered changes (Sale::TellDeliveryStatus), by nobody else.
	Strata::FSelection DeliveryStatus = Selection("delivery_status", {{"pending", "Not Delivered"}, {"started", "Started"}, {"partial", "Partially Delivered"}, {"full", "Fully Delivered"}, {"cancelled", "Cancelled"}}).String("Delivery Status").Readonly().Copy(false).Help("Empty while there is nothing to deliver, and when all of it came back.");
	Strata::FChar PartnerEmail = Char("partner_email").Related("partner_id.email");
	// Who sells it, and for which company: what the record rules below choose by.
	Strata::FMany2one UserId = Many2one("user_id", "res.users").String("Salesperson").DefaultFrom("sale_default_user").Tracking().Assigns();
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Required().DefaultFrom("_default_company");

	// The ir.rule rows of sale.order, with Odoo's ids (sale.<key>). The sentence is what an
	// administrator reads when switching a rule on for a role or forbidding it to one.
	Strata::FRecordRule CompanyRule = Rule("sale_order_comp_rule", LOCTEXT("RuleCompany", "Orders of the companies the user works in"),
	                                       Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}})
	                                      .Global();
	Strata::FRecordRule PersonalRule = Rule("sale_order_personal_rule", LOCTEXT("RulePersonal", "Orders where the user is the salesperson, or nobody is"),
	                                        Strata::FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = Strata::UserId}} || Strata::FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = Strata::FValue()}})
	                                       .OnFor({"sale.group_sale_salesman"});
	Strata::FRecordRule SeeAllRule = Rule("sale_order_see_all", LOCTEXT("RuleAll", "Every order"), Strata::FDomain()).OnFor({"sale.group_sale_salesman_all_leads"});
	// Switched on for no role: an administrator forbids it to a role whose holders may not touch confirmed orders.
	Strata::FRecordRule ConfirmedRule = Rule("sale_order_confirmed", LOCTEXT("RuleConfirmed", "Confirmed orders"), Strata::FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "sale"}})
	                                        .Perms(Strata::EPerm::Write | Strata::EPerm::Unlink);

	// A new order is its maker's; one the system makes is nobody's.
	STRATA_METHOD("sale_default_user", DefaultUser)
	Strata::FValue DefaultUser_Implementation()
	{
		return Env().Uid() > 1 ? Strata::FValue::Ref(Env().Uid()) : Strata::FValue();
	}

	STRATA_METHOD("sale_default_date", DefaultDate)
	Strata::FValue DefaultDate_Implementation() noexcept(false)
	{
		return Strata::Now();
	}

	STRATA_METHOD("_default_validity_date", DefaultValidity)
	Strata::FValue DefaultValidity_Implementation();
	STRATA_METHOD("_compute_is_expired", ComputeIsExpired)
	void ComputeIsExpired_Implementation();

	// The products of its lines are ones the order's company may sell.
	STRATA_CONSTRAINS("_check_company_products", CheckCompanyProducts, "company_id")
	void CheckCompanyProducts_Implementation();

	STRATA_METHOD("sale_compute_total", ComputeTotal)
	void ComputeTotal_Implementation()
	{
		for (const FSaleOrder& Order : *this)
		{
			Order.TotalAmount = Order.LineIds.Sum(&FSaleOrderLine::PriceSubtotal);
		}
	}

	STRATA_METHOD("sale_compute_to_pay", ComputeToPay)
	void ComputeToPay_Implementation()
	{
		for (const FSaleOrder& Order : *this)
		{
			Order.AmountTotal = Order.Amount + Order.TotalAmount;
		}
	}

	STRATA_METHOD("_compute_pricelist_id", ComputePricelist)
	void ComputePricelist_Implementation();
	STRATA_METHOD("_compute_currency_id", ComputeCurrency)
	void ComputeCurrency_Implementation();
	STRATA_METHOD("_compute_currency_rate", ComputeCurrencyRate)
	void ComputeCurrencyRate_Implementation();
	STRATA_METHOD("_compute_total_in_company", ComputeTotalInCompany)
	void ComputeTotalInCompany_Implementation();

	STRATA_METHOD("_compute_partner_credit_warning", ComputeCreditWarning)
	void ComputeCreditWarning_Implementation();

	// A form begins with the first warehouse of the company at work. No default of the field: an order from before there were
	// warehouses would get one of another company with it.
	STRATA_METHOD("default_get", OnDefaults)
	Strata::FVals OnDefaults_Implementation(Strata::FSuper Super);
	// The customer's own delivery address, or else the customer, until somebody chooses another one.
	STRATA_METHOD("_compute_partner_shipping_id", ComputePartnerShippingId)
	void ComputePartnerShippingId_Implementation();
	STRATA_METHOD("_compute_expected_date", ComputeExpectedDate)
	void ComputeExpectedDate_Implementation();
	STRATA_METHOD("_compute_effective_date", ComputeEffectiveDate)
	void ComputeEffectiveDate_Implementation();
	// As Odoo: says when a day is promised before the products can be there, and refuses nothing.
	STRATA_ONCHANGE("_onchange_commitment_date", OnchangeCommitment, "commitment_date")
	Strata::FVals OnchangeCommitment_Implementation();
	STRATA_ONCHANGE("_onchange_company_id", OnchangeCompany, "company_id")
	void OnchangeCompany_Implementation();
	// As Odoo: a draft goes to the warehouse its salesperson works in.
	STRATA_ONCHANGE("_onchange_user_id", OnchangeSalesperson, "user_id")
	void OnchangeSalesperson_Implementation();

	// A new order is named by the sequence "sale.order", which data/sale_data.xml sets up:
	//     vals['name'] = self.env['ir.sequence'].next_by_code('sale.order')
	// One made without them gets its company's first warehouse.
	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// However an order becomes confirmed, its goods are asked of Inventory, once; however it stops being so, what is not
	// delivered is cancelled. The deliveries follow its address.
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("unlink", RefuseUnlink)
	bool RefuseUnlink_Implementation(Strata::FSuper Super);

	STRATA_METHOD("total", Total)
	double Total_Implementation()
	{
		return LineIds.Sum(&FSaleOrderLine::PriceSubtotal);
	}

	// Refused for an order that was cancelled: that one is set back to a draft first.
	STRATA_METHOD("confirm", Confirm)
	bool Confirm_Implementation();
	// Cancels what is not delivered yet, and says in the order's messages what was.
	STRATA_METHOD("action_cancel", ActionCancel)
	bool ActionCancel_Implementation();
	STRATA_METHOD("action_quotation_sent", ActionQuotationSent)
	bool ActionQuotationSent_Implementation();
	// The same once the quotation went to the customer by email, and back when that was taken back in time.
	STRATA_METHOD("_document_sent", DocumentSent)
	bool DocumentSent_Implementation(Strata::FSuper Super);
	STRATA_METHOD("_document_taken_back", DocumentTakenBack)
	void DocumentTakenBack_Implementation(Strata::FSuper Super);
	// For Sales administrators.
	// The catalogue of products opened from the order: their cards, and so many of one put on it (<stock/ProductCatalog.h>).
	STRATA_METHOD("catalog_cards", CatalogCards)
	std::string CatalogCards_Implementation(Strata::FValue Products);
	STRATA_METHOD("catalog_put", CatalogPut)
	std::string CatalogPut_Implementation(int64_t Product, double Quantity);
	STRATA_METHOD("action_lock", ActionLock)
	bool ActionLock_Implementation();
	STRATA_METHOD("action_unlock", ActionUnlock)
	bool ActionUnlock_Implementation();
	// A cancelled order, or a quotation that was sent, becomes a draft again, as Odoo's: what it delivered before counts when it is confirmed anew.
	STRATA_METHOD("action_draft", ActionDraft)
	bool ActionDraft_Implementation();
};

#undef LOCTEXT_NAMESPACE
