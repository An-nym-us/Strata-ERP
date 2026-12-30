// Where the values of settings are kept, for the whole database, a company or a user.
#pragma once

#include <base/models/res_users.h>

namespace Strata
{

	// Where the values of settings are (Strata's own; Odoo spreads them over ir.config_parameter,
	// ir.default, the company and the roles): a row with the value everyone starts with, made when
	// the app is installed, and one for each company or user with a value of their own. Rows are
	// written by Strata only; an administrator reads them.
	struct FIrSetting : TModel<FIrSetting>
	{
		STRATA_MODEL_CLASS(FIrSetting)
		static constexpr auto _name = "ir.setting";
		static constexpr auto _description = "Setting";
		static constexpr auto _order = "key, id";
		static constexpr auto _rec_name = "key";

		FChar Key = Char("key").String("Setting").Required().Index();
		FChar App = Char("app").Required().Index();
		FSelection Level = Selection("level", {{"database", "Database"}, {"company", "Company"}, {"user", "User"}}).String("Kept per").Required();
		// Whose value the row holds: "default", "company,3" or "user,5".
		FChar Scope = Char("scope").Required();
		TMany2one<FResCompany> CompanyId = Many2one("company_id", "res.company").String("Company").OnDelete(Cascade);
		TMany2one<FResUsers> UserId = Many2one("user_id", "res.users").String("User").OnDelete(Cascade);
		// As readable text: true, 100, 2026-12-11, a record's id. A secret one is kept apart and never sent.
		Strata::FText Value = Text("value");
		Strata::FText SecretValue = Text("secret_value").Copy(false).Secret();
		FBoolean IsSecret = Boolean("is_secret").String("Secret").Default(false);

		FConstraint KeyUnique = Unique("key_scope_uniq", {"key", "scope"}, "Someone else just changed this setting. Try again.");
		FRecordRule CompanyRule = Rule("ir_setting_company_rule", FLocText("Base", "RuleSettingCompany", "Settings of every company, and of the companies the user works in"),
		                               FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue()}} || FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = UserCompanies}})
		                              .Global();
	};

} // namespace Strata
