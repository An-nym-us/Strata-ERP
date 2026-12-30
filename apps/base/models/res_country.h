// Countries and their states or provinces.
#pragma once

#include <Strata/Model.h>

namespace Strata
{

	struct FResCountryState;

	// class Country(models.Model):
	//     _name = 'res.country'
	// One record per country there is, by its two letters (ISO 3166). Which there are and what they are called is ICU's to
	// know (apps/base/models/res_country.cpp).
	struct FResCountry : TModel<FResCountry>
	{
		STRATA_MODEL_CLASS(FResCountry)
		static constexpr auto _name = "res.country";
		static constexpr auto _description = "Country";
		static constexpr auto _order = "name";

		FChar Name = Char("name").String("Country Name").Required();
		FChar Code = Char("code").String("Country Code").Size(2).Required().Help("The ISO country code in two letters.");
		FSelection ZipPlace = Selection("zip_place", {{"before", "ZIP, then city"}, {"after", "City, state, then ZIP"}}).String("Address Layout").Default("before").Required().Help("How the line with the city is written in this country.");
		TOne2many<FResCountryState> StateIds = One2many("state_ids", "res.country.state", "country_id").String("States");

		FConstraint UniqueCode = Unique("code_uniq", {"code"}, "The code of the country must be unique!");
	};

	// class CountryState(models.Model):
	//     _name = 'res.country.state'
	struct FResCountryState : TModel<FResCountryState>
	{
		STRATA_MODEL_CLASS(FResCountryState)
		static constexpr auto _name = "res.country.state";
		static constexpr auto _description = "Country state";
		static constexpr auto _order = "code, name";

		TMany2one<FResCountry> CountryId = Many2one("country_id", "res.country").String("Country").Required().OnDelete(Cascade);
		FChar Name = Char("name").String("State Name").Required();
		FChar Code = Char("code").String("State Code").Required().Help("The state code.");

		FConstraint UniqueCode = Unique("name_code_uniq", {"country_id", "code"}, "The code of the state must be unique by country!");
	};

} // namespace Strata
