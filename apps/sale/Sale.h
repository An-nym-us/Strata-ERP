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
	inline constexpr Strata::TMethod<bool()> Confirm{"confirm"};
	inline constexpr Strata::TMethod<bool()> Cancel{"action_cancel"};
	inline constexpr Strata::TMethod<bool()> SetToDraft{"action_draft"};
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
	Strata::FFloat DefaultCredit = Float("default_credit").String("Default Credit Limit").Help("The limit of every customer who has none of their own. 0: any amount.").Default(0.0);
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
	Strata::FFloat PriceSubtotal = Float("price_subtotal").String("Subtotal").Compute("_compute_price_subtotal").Depends({"product_uom_qty", "price", "order_id.company_id"}).Store();
	Strata::FInteger CustomerLead = Integer("customer_lead").String("Lead Time").Default(0).Required().Help("The days between the confirmation of the order and its delivery. The product says how many to begin with.");
	// The moves that bring this line's goods to the customer, and back from there (SaleDelivery.h). Not the steps before them.
	Strata::FOne2many MoveIds = One2many("move_ids", "stock.move", "sale_line_id").String("Stock Moves").Groups("stock.group_stock_user");
	// Written when moves of the line are done (Sale::CountDelivered), by nobody else.
	Strata::FFloat QtyDelivered = Float("qty_delivered").String("Delivered").Digits(Stock::QuantityDigits).Default(0.0).Readonly().Copy(false).Help("What reached the customer, less what came back, in the line's unit.");
	// Empty where there is nothing to say: words alone, a service, a warehouse the reader may not see.
	Strata::FFloat QtyOnHand = Float("qty_available_today").String("On Hand").Digits(Stock::QuantityDigits).Compute("_compute_stock_figures").Depends({"product_id", "product_uom_id", "order_id.warehouse_id"}).DependsContext({"company_id", "warehouse_id"}).Help("What is in the order's warehouse now, in the line's unit.");
	Strata::FFloat QtyForecast = Float("virtual_available_at_date").String("Forecasted").Digits(Stock::QuantityDigits).Compute("_compute_stock_figures").Depends({"product_id", "product_uom_id", "order_id.warehouse_id"}).DependsContext({"company_id", "warehouse_id"}).Help("On hand in the order's warehouse, with what comes in and without what goes out, in the line's unit.");

	Strata::FConstraint QuantityNotNegative = Check("product_uom_qty_not_negative", Strata::FDomain{{.Field = "product_uom_qty", .OperatorCode = ST_GE, .Value = 0.0}}, "An order line cannot ask for less than nothing.");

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
	// Says when more is asked for than the order's warehouse will have.
	STRATA_ONCHANGE("_onchange_enough_stock", OnchangeEnoughStock, "product_id", "product_uom_qty", "product_uom_id")
	Strata::FVals OnchangeEnoughStock_Implementation();
	STRATA_METHOD("_compute_stock_figures", ComputeStockFigures)
	void ComputeStockFigures_Implementation();

	STRATA_METHOD("create", FillOnCreate)
	Strata::FRecordset FillOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// A confirmed order's deliveries follow its lines: more is asked for or less, never less than was delivered, and what
	// is sold and in which unit stays.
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
	Strata::FOne2many OrderIds = One2many("order_ids", "sale.order", "partner_id");
	// Worked out from the orders' totals, which are themselves worked out from their lines.
	// Worked out when read: stored, every order would rewrite its customer and wait for the customer's other orders.
	Strata::FFloat Revenue = Float("revenue").SumOf("order_ids", "total_amount").Groups("sale.group_sale_salesman");
	Strata::FInteger SaleOrderCount = Integer("sale_order_count").String("Sale Order Count").CountOf("order_ids").Groups("sale.group_sale_salesman");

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
	Strata::FDate ValidityDate = Date("validity_date").String("Expiration").Copy(false).Help("Until when the customer can accept it.");
	Strata::FText Note = Text("note").String("Terms and conditions");
	Strata::FFloat Amount = Float("amount").String("Extra Amount").Default(0.0); // charged on top of the lines
	Strata::FSelection State = Selection("state", {{"draft", "Draft"}, {"sale", "Confirmed"}, {"cancel", "Cancelled"}}).String("Status").Default("draft").Copy(false).Tracking();
	Strata::TOne2many<FSaleOrderLine> LineIds = One2many("line_ids", "sale.order.line", "order_id");
	// Kept up to date whenever a line is added, removed, moved or repriced; stored, so it can be searched.
	Strata::FFloat TotalAmount = Float("total_amount").Compute("sale_compute_total").Depends({"line_ids.price_subtotal"}).Store().Tracking();
	// What the customer pays: the lines and the extra amount. Printed on the quotation.
	Strata::FFloat AmountTotal = Float("amount_total").String("To Pay").Compute("sale_compute_to_pay").Depends({"total_amount", "amount"});
	// As Odoo's: said on the quotation, and nothing is refused for it (SaleCredit.h).
	Strata::FText PartnerCreditWarning = Text("partner_credit_warning").String("Credit Warning").Compute("_compute_partner_credit_warning").Depends({"partner_id", "company_id", "state", "amount_total"}).DependsOnModels({"sale.order", "sale.customer.credit", "res.partner", "ir.setting"});
	Strata::FDatetime DateConfirmed = Datetime("date_confirmed").String("Confirmed On").Readonly().Copy(false);
	Strata::FMany2one PartnerShippingId = Many2one("partner_shipping_id", "res.partner").String("Delivery Address").Compute("_compute_partner_shipping_id").Depends({"partner_id"}).Store().Readonly(false).OnDelete(Strata::Restrict).CheckCompany().Tracking().Help("Where the goods go. Empty: to the customer.");
	Strata::FMany2one WarehouseId = Many2one("warehouse_id", "stock.warehouse").String("Warehouse").OnDelete(Strata::Restrict).CheckCompany().Help("Where the goods are taken from.");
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

	STRATA_METHOD("_compute_partner_credit_warning", ComputeCreditWarning)
	void ComputeCreditWarning_Implementation();

	// A form begins with the first warehouse of the company at work. No default of the field: an order from before there were
	// warehouses would get one of another company with it.
	STRATA_METHOD("default_get", OnDefaults)
	Strata::FVals OnDefaults_Implementation(Strata::FSuper Super);
	// The customer's own delivery address, or else the customer, until somebody chooses another one.
	STRATA_METHOD("_compute_partner_shipping_id", ComputePartnerShippingId)
	void ComputePartnerShippingId_Implementation();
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
	// A cancelled order becomes a draft again, as Odoo's: what it delivered before counts when it is confirmed anew.
	STRATA_METHOD("action_draft", ActionDraft)
	bool ActionDraft_Implementation();
};

#undef LOCTEXT_NAMESPACE
