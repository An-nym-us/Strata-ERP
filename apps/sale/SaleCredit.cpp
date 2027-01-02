// Credit limits (SaleCredit.h): whose limit counts, what a customer owes, and what a quotation says of it.
#include "SaleCredit.h"

#include "Sale.h"
#include "SaleDelivery.h"
#include "SalePrices.h"
#include "Strata/Base.h"
#include "Strata/Model.h"

#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Sale"

namespace
{
	constexpr uint32_t OrdersAtOnce = 1000;

	FRecordset RowOf(const FRecordset& Holder, const FRecordset& Company)
	{
		return Base::Search(Holder.Env()["sale.customer.credit"], FDomain{{.Field = "partner_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Holder.Id())}, {.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Company.Id())}});
	}
	// A number or yes-or-no setting of a company. The one at work is asked as it is: another one's makes every value that goes
	// by the company be forgotten, those just typed or worked out among them.
	FValue SettingOf(const FRecordset& Company, std::string_view Setting)
	{
		const FEnv Env = Company.Env();
		if (Company.Id() == Env.Company().Id())
		{
			return Env.Setting(Setting);
		}
		const FContextScope OfCompany = Env.WithCompany(Company);
		return Env.Setting(Setting);
	}
	double DefaultLimit(const FRecordset& Company)
	{
		return SettingOf(Company, "default_credit").AsFloat();
	}
	// A contact and everybody below them whose terms are theirs.
	std::vector<st_id> FamilyOf(const FRecordset& Holder)
	{
		const FContextScope Archived = Holder.Env().WithContext({{"active_test", false}});
		return Base::Search(Holder, FDomain{{.Field = "id", .OperatorCode = ST_CHILD_OF, .Value = FValue::Ref(Holder.Id())}})
		    .Filtered([Id = Holder.Id()](const FRecordset& One)
		{ return Sale::HolderOf(One).Id() == Id; })
		    .Ids();
	}
	// Notes the limit of a contact in the company at work: `Given`, or none of their own.
	// access: the row is written as the system, once the user may change the contact and sees its limit
	void KeepLimit(const FRecordset& Contact, const FRecordset& Company, bool bOwn, double Given)
	{
		const FRecordset Holder = Sale::HolderOf(Contact.Sudo());
		if (Holder.Id() != Contact.Id())
		{
			if (!bOwn || !Detail::IsNothing(Given - Sale::CreditLimitOf(Contact, Company)))
			{
				throw FError(FLocText::Format(LOCTEXT("CreditOfHolder", "{0} has the credit limit of {1}: change it there."), std::string(Contact.Get("name").AsStr()), std::string(Holder.Get("name").AsStr())));
			}
			return;
		}
		const FRecordset Row = RowOf(Holder, Company);
		if (!bOwn && Detail::IsNothing(Holder.Get(Sale::CreditLimit)))
		{
			Base::Unlink(Row);
		}
		else if (Row.IsEmpty())
		{
			Base::Create(Row, Row.Env().Vals({{"partner_id", FValue::Ref(Holder.Id())}, {"company_id", FValue::Ref(Company.Id())}, {"has_limit", bOwn}, {"credit_limit", Given}}));
		}
		else
		{
			Base::Write(Row, Row.Env().Vals({{"has_limit", bOwn}, {"credit_limit", Given}}));
		}
	}
} // namespace

FRecordset Sale::HolderOf(const FRecordset& Contact)
{
	FRecordset Holder = Contact;
	std::set<st_id> Passed;
	while (Holder.Get("kind").AsStr() != "company" && !Holder.Related("parent_id").IsEmpty() && Passed.insert(Holder.Id()).second)
	{
		Holder = Holder.Related("parent_id");
	}
	return Holder;
}

bool Sale::IsSwitchedOn(const FRecordset& Company, std::string_view Setting)
{
	return !Company.IsEmpty() && SettingOf(Company, Setting).AsBool();
}

// access: as the system: a quotation tells whoever writes it that the limit is reached, and which it is, as Odoo's
double Sale::CreditLimitOf(const FRecordset& Customer, const FRecordset& Company)
{
	const FRecordset Holder = HolderOf(Customer.Sudo());
	const FRecordset Row = RowOf(Holder, Company);
	const double Shared = Holder.Get(CreditLimit);
	if (Row.IsEmpty() ? Shared > 0 : Row.Get("has_limit").AsBool())
	{
		return Row.IsEmpty() ? Shared : Row.Get("credit_limit").AsFloat();
	}
	return DefaultLimit(Company);
}

// access: as the system, over the orders of every salesperson: the sum alone is told, on a quotation above the limit and to Sales administrators
double Sale::NotInvoiced(const FRecordset& Customer, const FRecordset& Company)
{
	const FRecordset Holder = HolderOf(Customer.Sudo());
	const std::vector<st_id> Family = FamilyOf(Holder);
	const FRecordset Orders = Holder.Env()["sale.order"];
	const FDomain Confirmed{{.Field = "partner_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Family)}, {.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Company.Id())}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "sale"}};
	const std::vector<std::vector<FValue>> Lines = Orders.ReadGroup(Confirmed, {}, {"total_in_company:sum"});
	double Sum = Lines.empty() || Lines.at(0).at(0).IsNull() ? 0.0 : Lines.at(0).at(0).AsFloat();
	Orders.ForEachBatch(Confirmed && FDomain{{.Field = "amount", .OperatorCode = ST_NE, .Value = 0.0}}, OrdersAtOnce, [&Sum](const FRecordset& Some)
	{
		for (const FRecordset&& Order : Some)
		{
			Sum += InCompanyCurrency(Order, Order.Get(Amount));
		}
	});
	return RoundTo(Sum, 0.01);
}

void FSalePartner::ComputeCreditLimit_Implementation()
{
	const FRecordset Company = Env().Company();
	const bool bShown = Sale::IsSwitchedOn(Company, "use_credit_limit");
	for (const FSalePartner& Contact : *this)
	{
		Contact.CompanyCreditLimit = Sale::CreditLimitOf(Contact, Company);
		Contact.UsePartnerCreditLimit = !Detail::IsNothing(Contact.CompanyCreditLimit - DefaultLimit(Company));
		Contact.ShowCreditLimit = bShown;
	}
}

void FSalePartner::ComputeToInvoice_Implementation()
{
	const FRecordset Company = Env().Company();
	for (const FSalePartner& Contact : *this)
	{
		const bool bOwn = Contact.Id() > 0 && Sale::HolderOf(Contact.Sudo()).Id() == Contact.Id(); // told on their company alone, as in Odoo
		Contact.CreditToInvoice = bOwn ? Sale::NotInvoiced(Contact, Company) : 0.0;
	}
}

// The limit they would have anyway is the same as none of their own, as in Odoo.
void FSalePartner::InverseCreditLimit_Implementation()
{
	const FRecordset Company = Env().Company();
	for (const FSalePartner& Contact : *this)
	{
		const double Given = Contact.CompanyCreditLimit;
		KeepLimit(Contact, Company, !Detail::IsNothing(Given - DefaultLimit(Company)), Given);
	}
}

void FSalePartner::InverseUseLimit_Implementation()
{
	const FRecordset Company = Env().Company();
	for (const FSalePartner& Contact : *this)
	{
		if (!Contact.UsePartnerCreditLimit) // switched on, it waits for the limit
		{
			KeepLimit(Contact, Company, false, 0.0);
		}
	}
}

void FSaleOrder::ComputeCreditWarning_Implementation()
{
	for (const FSaleOrder& Order : *this)
	{
		const FRecordset Customer = Order.Related("partner_id");
		const FRecordset Company = Order.Related("company_id");
		std::string Warning;
		if (Sale::IsQuotation(Order) && !Customer.IsEmpty() && Sale::IsSwitchedOn(Company, "use_credit_limit"))
		{
			const double Limit = Sale::CreditLimitOf(Customer, Company);
			const double Before = Limit > 0 ? Sale::NotInvoiced(Customer, Company) : 0.0;
			const double Due = RoundTo(Before + Sale::InCompanyCurrency(Order, Order.AmountTotal), 0.01);
			if (Limit > 0 && Due > Limit)
			{
				const std::string Customers(Sale::HolderOf(Customer.Sudo()).Get("name").AsStr()); // access: the name of the company a customer belongs to
				const std::string Money(Company.Related("currency_id").Get("name").AsStr());
				Warning = FLocText::Format(LOCTEXT("CreditReached", "{0} has reached their credit limit of {1} {2}."), Customers, RoundTo(Limit, 0.01), Money) + "\n" +
				          (Before > 0 ? FLocText::Format(LOCTEXT("DueWithOrders", "Amount due, with confirmed orders and this document: {0} {1}"), Due, Money) : FLocText::Format(LOCTEXT("DueWithThis", "Amount due, with this document: {0} {1}"), Due, Money));
			}
		}
		Order.PartnerCreditWarning = Warning;
	}
}

#undef LOCTEXT_NAMESPACE
