// The sale app's models. Other apps include this to use them and to add to them.
#pragma once
#include <contacts/Contacts.h>

#include <atomic>

namespace Sale
{
	inline Strata::TField<double> DefaultCredit{"default_credit"}; // a setting
	inline Strata::TField<double> CreditLimit{"credit_limit"};
	inline Strata::TField<int64_t> PartnerId{"partner_id"};
	inline Strata::TField<double> Amount{"amount"};
	inline Strata::TField<std::string_view> State{"state"};
	inline Strata::TField<Strata::FRecordset> LineIds{"line_ids"}; // on sale.order
	inline Strata::TField<int64_t> OrderId{"order_id"};            // on sale.order.line
	inline Strata::TField<double> Price{"price"};
	inline Strata::TMethod<bool()> Confirm{"confirm"};
	inline Strata::TMethod<double()> Total{"total"};
	// Computed fields, and the methods that work them out (another app can override those).
	inline Strata::TField<double> TotalAmount{"total_amount"};             // on sale.order: the sum of its lines, stored
	inline Strata::TField<std::string_view> PartnerEmail{"partner_email"}; // on sale.order: the customer's email
	inline Strata::TField<Strata::FRecordset> OrderIds{"order_ids"};       // on res.partner
	inline Strata::TField<double> Revenue{"revenue"};                      // on res.partner: the sum of its orders the reader may see, added up when read
	inline Strata::TMethod<void()> ComputeTotal{"sale_compute_total"};

	// A service kept for as long as the database is open: counts how often contacts
	// were changed. Every thread shares it, so the count is atomic.
	struct FCounter
	{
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
	Strata::FFloat DefaultCredit = Float("default_credit").String("Default credit limit").Help("The credit limit a new customer starts with. It can be changed on each customer.").Default(100.0);
};

// class SaleOrderLine(models.Model):
//     _name = 'sale.order.line'
struct FSaleOrderLine : Strata::TModel<FSaleOrderLine>
{
	static constexpr auto _name = "sale.order.line";
	static constexpr auto _description = "Sales order line";

	Strata::FChar Name = Char("name").Required();
	Strata::FMany2one OrderId = Many2one("order_id", "sale.order").Required().String("Order").OnDelete(Strata::Cascade); // lines go with their order
	Strata::FFloat Price = Float("price").Default(0.0);

	// A line is seen with its order (Odoo's sale_order_line_comp_rule, _personal_rule and _see_all).
	// speed: each reads the order's row; Odoo keeps the company and salesperson on the line as well.
	Strata::FRecordRule CompanyRule = Rule("sale_order_line_comp_rule", LOCTEXT("RuleLineCompany", "Lines of orders of the companies the user works in"),
	                                       Strata::FDomain{{"order_id.company_id", ST_IN, Strata::UserCompanies}})
	                                      .Global();
	Strata::FRecordRule PersonalRule = Rule("sale_order_line_personal_rule", LOCTEXT("RuleLinePersonal", "Lines of orders where the user is the salesperson, or nobody is"),
	                                        Strata::FDomain{{"order_id.user_id", ST_EQ, Strata::UserId}} || Strata::FDomain{{"order_id.user_id", ST_EQ, Strata::FValue()}})
	                                       .OnFor({"sale.group_sale_salesman"});
	Strata::FRecordRule SeeAllRule = Rule("sale_order_line_see_all", LOCTEXT("RuleLineAll", "Every order line"), Strata::FDomain()).OnFor({"sale.group_sale_salesman_all_leads"});
};

// class ResPartner(models.Model):
//     _inherit = 'res.partner'
//
// Adds to the contact as the contacts app made it. Built on its class, so Name,
// Email, Kind and the rest are members here as well.
struct FSalePartner : Strata::TExtend<FSalePartner, FContactsPartner>
{
	Strata::FFloat CreditLimit = Float("credit_limit").String("Credit limit").DefaultFrom("sale_default_credit");
	// Declared again: one more choice, and it may no longer be left empty.
	Strata::FSelection Kind = Selection("kind").SelectionAdd({{"reseller", "Reseller"}}).Required();
	Strata::FOne2many OrderIds = One2many("order_ids", "sale.order", "partner_id");
	// Worked out from the orders' totals, which are themselves worked out from their lines.
	// Worked out when read: stored, every order would rewrite its customer and wait for the customer's other orders.
	Strata::FFloat Revenue = Float("revenue").SumOf("order_ids", "total_amount").Groups("sale.group_sale_salesman");
	Strata::FInteger SaleOrderCount = Integer("sale_order_count").String("Sale Order Count").CountOf("order_ids").Groups("sale.group_sale_salesman");

	STRATA_METHOD("sale_default_credit", StartingCredit)
	Strata::FValue StartingCredit_Implementation()
	{
		return Env().Setting("default_credit");
	}

	// Overrides the contacts app's greeting; Super() runs the version this one replaces.
	STRATA_METHOD("greeting", Greeting)
	std::string Greeting_Implementation(Strata::FSuper Super)
	{
		return Super() + " [credit " + std::to_string(static_cast<int>(CreditLimit)) + "]";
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
	static constexpr auto _name = "sale.order";
	static constexpr auto _inherit = "mail.thread, mail.activity.mixin";
	static constexpr auto _description = "Sales order";

	Strata::FChar Name = Char("name").String("Order Reference").Required().TextIndex().Default("New").Copy(false);
	Strata::TMany2one<FSalePartner> PartnerId = Many2one("partner_id", "res.partner").String("Customer").Required().OnDelete(Strata::Restrict).CheckCompany().Tracking(); // a customer with orders cannot be deleted; one the order's company shares
	Strata::FDatetime DateOrder = Datetime("date_order").String("Order Date").Required().Copy(false).DefaultFrom("sale_default_date").Help("When the quotation was made.");
	Strata::FDate ValidityDate = Date("validity_date").String("Expiration").Copy(false).Help("Until when the customer can accept it.");
	Strata::FText Note = Text("note").String("Terms and conditions");
	Strata::FFloat Amount = Float("amount").String("Extra Amount").Default(0.0); // charged on top of the lines
	Strata::FSelection State = Selection("state", {{"draft", "Draft"}, {"sale", "Confirmed"}}).Default("draft").Tracking();
	Strata::TOne2many<FSaleOrderLine> LineIds = One2many("line_ids", "sale.order.line", "order_id");
	// Kept up to date whenever a line is added, removed, moved or repriced; stored, so it can be searched.
	Strata::FFloat TotalAmount = Float("total_amount").Compute("sale_compute_total").Depends({"line_ids.price"}).Store().Tracking();
	// What the customer pays: the lines and the extra amount. Printed on the quotation.
	Strata::FFloat AmountTotal = Float("amount_total").String("To Pay").Compute("sale_compute_to_pay").Depends({"total_amount", "amount"});
	Strata::FChar PartnerEmail = Char("partner_email").Related("partner_id.email");
	// Who sells it, and for which company: what the record rules below choose by.
	Strata::FMany2one UserId = Many2one("user_id", "res.users").String("Salesperson").DefaultFrom("sale_default_user").Tracking().Assigns();
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Required().DefaultFrom("_default_company");

	// The ir.rule rows of sale.order, with Odoo's ids (sale.<key>). The sentence is what an
	// administrator reads when switching a rule on for a role or forbidding it to one.
	Strata::FRecordRule CompanyRule = Rule("sale_order_comp_rule", LOCTEXT("RuleCompany", "Orders of the companies the user works in"),
	                                       Strata::FDomain{{"company_id", ST_IN, Strata::UserCompanies}})
	                                      .Global();
	Strata::FRecordRule PersonalRule = Rule("sale_order_personal_rule", LOCTEXT("RulePersonal", "Orders where the user is the salesperson, or nobody is"),
	                                        Strata::FDomain{{"user_id", ST_EQ, Strata::UserId}} || Strata::FDomain{{"user_id", ST_EQ, Strata::FValue()}})
	                                       .OnFor({"sale.group_sale_salesman"});
	Strata::FRecordRule SeeAllRule = Rule("sale_order_see_all", LOCTEXT("RuleAll", "Every order"), Strata::FDomain()).OnFor({"sale.group_sale_salesman_all_leads"});
	// Switched on for no role: an administrator forbids it to a role whose holders may not touch confirmed orders.
	Strata::FRecordRule ConfirmedRule = Rule("sale_order_confirmed", LOCTEXT("RuleConfirmed", "Confirmed orders"), Strata::FDomain{{"state", ST_EQ, "sale"}})
	                                        .Perms(Strata::EPerm::Write | Strata::EPerm::Unlink);

	// A new order is its maker's; one the system makes is nobody's.
	STRATA_METHOD("sale_default_user", DefaultUser)
	Strata::FValue DefaultUser_Implementation()
	{
		return Env().Uid() > 1 ? Strata::FValue::Ref(Env().Uid()) : Strata::FValue();
	}

	STRATA_METHOD("sale_default_date", DefaultDate)
	Strata::FValue DefaultDate_Implementation()
	{
		return Strata::Now();
	}

	STRATA_METHOD("sale_compute_total", ComputeTotal)
	void ComputeTotal_Implementation()
	{
		for (FSaleOrder& Order : *this)
		{
			Order.TotalAmount = Order.LineIds.Sum(&FSaleOrderLine::Price);
		}
	}

	STRATA_METHOD("sale_compute_to_pay", ComputeToPay)
	void ComputeToPay_Implementation()
	{
		for (FSaleOrder& Order : *this)
		{
			Order.AmountTotal = Order.Amount + Order.TotalAmount;
		}
	}

	// A new order is named by the sequence "sale.order", which data/sale_data.xml sets up:
	//     vals['name'] = self.env['ir.sequence'].next_by_code('sale.order')
	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals)
	{
		if (!Vals.Has("name") || Vals.Get("name").AsStr() == "New")
		{
			const std::string Next = Strata::FIrSequence::Next(Env(), "sale.order");
			if (!Next.empty())
			{
				Vals.Set("name", Next);
			}
		}
		return Super(Vals);
	}

	STRATA_METHOD("total", Total)
	double Total_Implementation()
	{
		return LineIds.Sum(&FSaleOrderLine::Price);
	}

	STRATA_METHOD("confirm", Confirm)
	bool Confirm_Implementation()
	{
		for (FSaleOrder& Order : *this)
		{
			// What the order is worth: its lines, and the amount entered on the order itself.
			if (Order.Amount + Order.TotalAmount > Order.PartnerId->CreditLimit)
			{
				throw Strata::FError(Strata::FLocText::Format(LOCTEXT("OverLimit", "order {0} is over the customer's credit limit"), std::string(Order.Name)));
			}
		}
		return Write({{"state", "sale"}});
	}
};

#undef LOCTEXT_NAMESPACE
