// The pictures a company offers for the home screen's background.
#pragma once

#include <base/models/res_company.h>

namespace Strata
{

	// A picture behind the home screen (not in Odoo). Those who may change the settings upload a small gallery for their
	// company; each person picks one of them, the moving fluid or nothing (res.users.settings), unless the company has
	// everyone see its own (res.config.settings: home_background_forced).
	struct FResCompanyBackground : TModel<FResCompanyBackground>
	{
		STRATA_MODEL_CLASS(FResCompanyBackground)
		static constexpr auto _name = "res.company.background";
		static constexpr auto _description = "Home Screen Picture";
		static constexpr auto _order = "sequence, id";

		FChar Name = Char("name").Required();
		FInteger Sequence = Integer("sequence").Default(10);
		TMany2one<FResCompany> CompanyId = Many2one("company_id", "res.company").String("Company").Required().Index().OnDelete(Cascade).DefaultFrom("_default_company");
		FMany2one Picture = Image("image").String("Picture").Required();

		FRecordRule CompanyRule = Rule("res_company_background_rule", FLocText("Base", "RuleBackgroundCompany", "Pictures of the companies the user works in"),
		                               FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = UserCompanies}})
		                              .Global();

		STRATA_METHOD("_default_company", DefaultCompany)
		FValue DefaultCompany_Implementation()
		{
			const FRecordset Company = Env().Company();
			return Company.IsEmpty() ? FValue() : FValue::Ref(Company.Id());
		}
	};

} // namespace Strata
