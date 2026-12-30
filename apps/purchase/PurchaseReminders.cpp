// Reminders of vendors (PurchaseReminders.h): what a contact is set to in the company at work, what an order takes from it,
// and the job that writes to them, as Odoo's _send_reminder_mail.
#include "PurchaseReminders.h"

#include "Purchase.h"
#include "Strata/Base.h"
#include "Strata/Model.h"

#include <cstdint>
#include <map>
#include <string_view>
#include <utility>
#include <vector>

#include <mail/MailOut.h>
#include <stock/StockRoles.h>

using namespace Strata;

namespace
{
	constexpr uint32_t OrdersAtOnce = 1000;

	void KeepRoleInStep(const FEnv& Where)
	{
		Stock::KeepRoleInStep(Where, "group_send_reminder", "purchase.group_send_reminder", "purchase.group_purchase_user");
	}

	// The reminders of these vendors in every company, by vendor and company.
	// access: as the system: whoever makes an order has it filled in, and the fields that show it ask for their roles
	std::map<std::pair<st_id, st_id>, FRecordset> RemindersOf(const FRecordset& Vendors)
	{
		std::map<std::pair<st_id, st_id>, FRecordset> Out;
		for (const FRecordset&& Row : Base::Search(Vendors.Env().Sudo()["purchase.vendor.reminder"], FDomain{{.Field = "partner_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Vendors)}}))
		{
			Out.emplace(std::pair(Row.Related("partner_id").Id(), Row.Related("company_id").Id()), Row);
		}
		return Out;
	}

	// Writes one of the two values of these contacts for the company at work.
	// access: the rows are written as the system, once the user may change the contacts and sees the values
	void KeepReminders(const FRecordset& Contacts, std::string_view Shown, std::string_view Kept)
	{
		const std::map<std::pair<st_id, st_id>, FRecordset> Rows = RemindersOf(Contacts);
		const st_id Company = Contacts.Env().Company().Id();
		const FRecordset None = Contacts.Env().Sudo()["purchase.vendor.reminder"];
		for (const FRecordset&& Contact : Contacts)
		{
			const FValue Given = Contact.Get(Shown);
			if (const auto Row = Rows.find({Contact.Id(), Company}); Row != Rows.end())
			{
				Base::Write(Row->second, None.Env().Vals({{Kept, Given}}));
			}
			else
			{
				Base::Create(None, None.Env().Vals({{"partner_id", FValue::Ref(Contact.Id())}, {"company_id", FValue::Ref(Company)}, {Kept, Given}}));
			}
		}
	}

	// Whether the vendor of an order is written to today: placed, not acknowledged, with goods, as many days ahead as the
	// order says, and not reminded today already.
	bool IsDue(const FRecordset& Order, const FDateValue& Today)
	{
		const FValue Expected = Order.Get("date_planned");
		if (Expected.IsNull() || !Purchase::IsPlaced(Order) || Order.Get("acknowledged").AsBool() || !Order.Get("receipt_reminder_email").AsBool())
		{
			return false;
		}
		const FValue Last = Order.Get("reminded_on");
		return Expected.AsDatetime().Date() - Today == Order.Get("reminder_date_before_receipt").AsInt() && (Last.IsNull() || Last.AsDate() != Today) && !Order.Related("order_line").Filtered(Purchase::IsOfGoods).IsEmpty();
	}

	bool IsSwitchedOn(const FRecordset& Company)
	{
		const FEnv Env = Company.Env();
		const FContextScope OfCompany = Env.WithCompany(Company);
		return Env.Setting("group_send_reminder").AsBool();
	}

	std::vector<st_id> DueToday(const FRecordset& Orders, const FDateValue& Today)
	{
		std::map<st_id, bool> SwitchedOn;
		for (const FRecordset&& Company : Base::Search(Orders.Env()["res.company"], FDomain()))
		{
			SwitchedOn.emplace(Company.Id(), IsSwitchedOn(Company));
		}
		std::vector<st_id> Out;
		const FDomain Waiting = FDomain{{.Field = "receipt_reminder_email", .OperatorCode = ST_EQ, .Value = true}, {.Field = "acknowledged", .OperatorCode = ST_EQ, .Value = false}, {.Field = "date_planned", .OperatorCode = ST_GE, .Value = Now().AddDays(-1)}};
		Orders.ForEachBatch(Waiting, OrdersAtOnce, [&](const FRecordset& Some)
		{
			for (const FRecordset&& Order : Some)
			{
				if (SwitchedOn[Order.Related("company_id").Id()] && IsDue(Order, Today))
				{
					Out.push_back(Order.Id());
				}
			}
		});
		return Out;
	}
} // namespace

FRecordset FPurchaseSetting::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	const FRecordset Made = Super(Vals);
	KeepRoleInStep(Env());
	return Made;
}

bool FPurchaseSetting::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	const bool bDone = Super(Vals);
	KeepRoleInStep(Env());
	return bDone;
}

void FPurchasePartner::ComputeReminder_Implementation()
{
	const std::map<std::pair<st_id, st_id>, FRecordset> Rows = RemindersOf(*this);
	const st_id Company = Env().Company().Id();
	for (const FPurchasePartner& Contact : *this)
	{
		const auto Row = Rows.find({Contact.Id(), Company});
		Contact.ReceiptReminderEmail = Row != Rows.end() && Row->second.Get("reminds").AsBool();
		Contact.ReminderDateBeforeReceipt = Row == Rows.end() ? 0 : Row->second.Get("days_before").AsInt();
	}
}

void FPurchasePartner::InverseReminds_Implementation()
{
	KeepReminders(*this, "receipt_reminder_email", "reminds");
}

void FPurchasePartner::InverseDaysBefore_Implementation()
{
	KeepReminders(*this, "reminder_date_before_receipt", "days_before");
}

void FPurchaseOrder::ComputeReminder_Implementation()
{
	const std::map<std::pair<st_id, st_id>, FRecordset> Rows = RemindersOf(Mapped("partner_id"));
	for (const FPurchaseOrder& Order : *this)
	{
		const auto Row = Rows.find({Order.Related("partner_id").Id(), Order.Related("company_id").Id()});
		Order.ReceiptReminderEmail = Row != Rows.end() && Row->second.Get("reminds").AsBool();
		Order.ReminderDateBeforeReceipt = Row == Rows.end() ? 0 : Row->second.Get("days_before").AsInt();
	}
}

// Every hour: what could not go out, because no mail server was set up or its vendor got many letters just then, is tried again
// until the day is over.
void FPurchaseOrder::CronRemindVendors_Implementation()
{
	const FRecordset Orders = Sudo();
	const FDateValue Today = FDateValue::Today();
	const st_id Text = Env().Ref("purchase.email_reminder").Id();
	for (const st_id Id : DueToday(Orders, Today))
	{
		const FRecordset Order = Orders.Browse({Id});
		Order.LockForChange();
		if (!Order.Exists().IsEmpty() && IsDue(Order, Today)) // somebody may have acknowledged it meanwhile
		{
			const FRecordset Vendor = Order.Related("partner_id");
			if (Order.Call(Mail::SendAutomatic, Text, Vendor.Id(), Vendor.Get("email").AsStr(), ""))
			{
				const FContextScope Quiet = Env().WithContext({{"tracking_disable", true}});
				Base::Write(Order, Env().Vals({{"reminded_on", FValue(Today)}}));
			}
		}
		Env().Commit(); // this order is let go of before the next
	}
}
