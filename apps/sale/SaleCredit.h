// Credit limits as Odoo's: how much a customer may owe a company before its quotations say so. Until there are invoices, what is
// owed is what was confirmed and not invoiced, which is every confirmed order.
#pragma once

#include "Sale.h"

namespace Sale
{
	// Whose terms count for a contact: the company they belong to, as in Odoo, or their own.
	Strata::FRecordset HolderOf(const Strata::FRecordset& Contact);
	// Whether a yes-or-no setting is on in a company.
	bool IsSwitchedOn(const Strata::FRecordset& Company, std::string_view Setting);
	// What a customer may owe a company: their own limit, or the one of whoever has none. 0: any amount.
	double CreditLimitOf(const Strata::FRecordset& Customer, const Strata::FRecordset& Company);
	// What a customer, with everybody of their company, confirmed and was not invoiced for, in the company's currency.
	double NotInvoiced(const Strata::FRecordset& Customer, const Strata::FRecordset& Company);
} // namespace Sale

#define LOCTEXT_NAMESPACE "Sale"

// The credit limit a customer was given in one company, or that they have none of their own there.
struct FSaleCustomerCredit : Strata::TModel<FSaleCustomerCredit>
{
	STRATA_MODEL_CLASS(FSaleCustomerCredit)
	static constexpr auto _name = "sale.customer.credit";
	static constexpr auto _description = "Credit limit of a customer in a company";
	static constexpr auto _rec_name = "partner_id";
	static constexpr bool _by_code = true; // written through the contact's own fields alone, which ask for the rights

	Strata::FMany2one PartnerId = Many2one("partner_id", "res.partner").String("Customer").Required().Index().OnDelete(Strata::Cascade);
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Required().OnDelete(Strata::Cascade);
	Strata::FBoolean HasLimit = Boolean("has_limit").String("Partner Limit").Default(true);
	Strata::FFloat CreditLimit = Float("credit_limit").String("Credit Limit").Default(0.0);

	Strata::FConstraint OncePerCompany = Unique("customer_company_uniq", {"partner_id", "company_id"}, "A customer has one credit limit in each company.");
	Strata::FRecordRule CompanyRule = Rule("sale_customer_credit_comp_rule", LOCTEXT("RuleCustomerCredit", "Credit limits of customers in the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();
};

#undef LOCTEXT_NAMESPACE
