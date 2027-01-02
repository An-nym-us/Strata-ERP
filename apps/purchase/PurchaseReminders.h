// Reminding a vendor of what is about to arrive (PurchaseReminders.cpp): how many days before the day a contact is written
// to, in each company of its own, and the role that shows it for as long as the company switched it on.
#pragma once

#include <Strata/Base.h>
#include <Strata/Model.h>
#include <base/models/ir_setting.h>

#define LOCTEXT_NAMESPACE "Purchase"

namespace Purchase
{
	// Writes to the vendors of the orders that are due for it today. The hourly job runs it.
	inline constexpr Strata::TMethod<void()> RemindVendors{"_cron_remind_vendors"};
	inline constexpr Strata::TMethod<bool()> AcknowledgeOrder{"action_acknowledge"};
} // namespace Purchase

// class IrSetting(models.Model):
//     _inherit = 'ir.setting'
//
// Gives whoever buys the role that shows the reminders, for as long as their switch is on.
struct FPurchaseSetting : Strata::TExtend<FPurchaseSetting, Strata::FIrSetting>
{
	STRATA_MODEL_CLASS(FPurchaseSetting)
	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

// When a vendor is reminded in one company. Who has no row is not reminded.
struct FPurchaseVendorReminder : Strata::TModel<FPurchaseVendorReminder>
{
	STRATA_MODEL_CLASS(FPurchaseVendorReminder)
	static constexpr auto _name = "purchase.vendor.reminder";
	static constexpr auto _description = "Reminder of a vendor in a company";
	static constexpr auto _rec_name = "partner_id";
	static constexpr bool _by_code = true; // written through the contact's own fields alone, which ask for the rights

	Strata::FMany2one PartnerId = Many2one("partner_id", "res.partner").String("Vendor").Required().Index().OnDelete(Strata::Cascade);
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Required().OnDelete(Strata::Cascade);
	Strata::FBoolean Reminds = Boolean("reminds").String("Receipt Reminder").Default(false);
	Strata::FInteger DaysBefore = Integer("days_before").String("Days Before Receipt").Default(0);

	Strata::FConstraint OncePerCompany = Unique("vendor_company_uniq", {"partner_id", "company_id"}, "A vendor has one reminder in each company.");
	Strata::FConstraint DaysNotNegative = Check("days_before_not_negative", Strata::FDomain{{.Field = "days_before", .OperatorCode = ST_GE, .Value = 0}}, "A vendor is reminded before the goods are expected, not after.");
	Strata::FRecordRule CompanyRule = Rule("purchase_vendor_reminder_comp_rule", LOCTEXT("RuleVendorReminder", "Reminders of vendors in the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();
};

#undef LOCTEXT_NAMESPACE
