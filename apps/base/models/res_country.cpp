// The countries and their states as a new database gets them, with their names in a language (res_country.h).
#include "Strata/Sdk.h"
#include "base/BaseParts.h"
#include "basics/UnicodeLibrary.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace Strata
{

	using namespace Core;

	namespace
	{

		// Countries that write the ZIP after the city. ICU does not say; an administrator can change it on each country.
		constexpr std::string_view ZipAfterCity = "US CA AU NZ GB IE IN ZA PK BD LK JP KR TW TH PH ID MY SG HK BR CO PE";

		// The states a new database knows: "US-AL Alabama". Others are added on the country when an address needs them.
		constexpr std::string_view States = R"(US-AL Alabama
US-AK Alaska
US-AZ Arizona
US-AR Arkansas
US-CA California
US-CO Colorado
US-CT Connecticut
US-DE Delaware
US-DC District of Columbia
US-FL Florida
US-GA Georgia
US-HI Hawaii
US-ID Idaho
US-IL Illinois
US-IN Indiana
US-IA Iowa
US-KS Kansas
US-KY Kentucky
US-LA Louisiana
US-ME Maine
US-MD Maryland
US-MA Massachusetts
US-MI Michigan
US-MN Minnesota
US-MS Mississippi
US-MO Missouri
US-MT Montana
US-NE Nebraska
US-NV Nevada
US-NH New Hampshire
US-NJ New Jersey
US-NM New Mexico
US-NY New York
US-NC North Carolina
US-ND North Dakota
US-OH Ohio
US-OK Oklahoma
US-OR Oregon
US-PA Pennsylvania
US-RI Rhode Island
US-SC South Carolina
US-SD South Dakota
US-TN Tennessee
US-TX Texas
US-UT Utah
US-VT Vermont
US-VA Virginia
US-WA Washington
US-WV West Virginia
US-WI Wisconsin
US-WY Wyoming
CA-AB Alberta
CA-BC British Columbia
CA-MB Manitoba
CA-NB New Brunswick
CA-NL Newfoundland and Labrador
CA-NS Nova Scotia
CA-NT Northwest Territories
CA-NU Nunavut
CA-ON Ontario
CA-PE Prince Edward Island
CA-QC Quebec
CA-SK Saskatchewan
CA-YT Yukon
)";

		// A code as a part of an external id: "US-AL" is us_al.
		std::string NameOfCode(std::string_view Code)
		{
			std::string Out = Ascii::Lower(Code);
			std::ranges::replace(Out, '-', '_');
			return Out;
		}

		// Makes the records, each with its external id ("base.us", "base.state_us_al"), in two goes in all.
		FRecordset MakeNamed(const Strata::FEnv& Env, const std::string& Model, const std::vector<FVals>& Values, const std::vector<std::string>& Names)
		{
			FRecordset Made = Env[Model].CreateMany(Values);
			std::vector<FVals> Ids;
			Ids.reserve(Made.Num());
			for (uint32_t Index = 0; Index < Made.Num(); ++Index)
			{
				Ids.push_back(Env.Vals({{"module", "base"}, {"name", Names.at(Index)}, {"model", Model}, {"res_id", Made[Index].Id()}, {"noupdate", true}}));
			}
			Env["ir.model.data"].CreateMany(Ids);
			return Made;
		}

	} // namespace

	std::string Core::CountryIn(const std::string& Lang, std::string_view Code)
	{
		std::array<UChar, 256> Room{};
		std::array<char, 1024> Out{};
		int32_t Bytes = 0;
		UErrorCode Trouble = U_ZERO_ERROR;
		const int32_t Length = uloc_getDisplayCountry(("und_" + std::string(Code)).c_str(), Lang.c_str(), Room.data(), NumberAs<int32_t>(Room.size()), &Trouble);
		u_strToUTF8(Out.data(), NumberAs<int32_t>(Out.size()), &Bytes, Room.data(), Length, &Trouble);
		if (Code == "EH" && Length == 2)
		{
			return "Western Sahara"; // the one country Windows' own ICU has no name for, in any language
		}
		return (U_FAILURE(Trouble) != 0) ? std::string(Code) : std::string(Out.data(), NumberAs<size_t>(Bytes));
	}

	void Core::MakeCountries(const Strata::FEnv& Env)
	{
		std::vector<FVals> Values;
		std::vector<std::string> Names;
		for (const char* const* Code = uloc_getISOCountries(); (Code != nullptr) && ((*Code) != nullptr); Code = std::next(Code))
		{
			const std::string Name = CountryIn("en", *Code);
			if (Name == *Code)
			{ // newer ICUs list DG, EA and IC, parts of other countries, without a name: Odoo has none of them either
				continue;
			}
			const bool bAfter = Strata::HasPart(ZipAfterCity, *Code);
			Values.push_back(Env.Vals({{"code", *Code}, {"name", Name}, {"zip_place", bAfter ? "after" : "before"}}));
			Names.push_back(NameOfCode(*Code));
		}
		MakeNamed(Env, "res.country", Values, Names);
		Values.clear();
		Names.clear();
		for (std::string_view Rest = States; !Rest.empty();)
		{
			const std::string_view Line = Rest.substr(0, Rest.find('\n'));
			Values.push_back(Env.Vals({{"country_id", FValue::Ref(Env.Ref("base." + NameOfCode(Line.substr(0, 2))).Id())}, {"code", Line.substr(3, 2)}, {"name", Line.substr(6)}}));
			Names.push_back("state_" + NameOfCode(Line.substr(0, 5)));
			Rest.remove_prefix(Line.size() + 1);
		}
		MakeNamed(Env, "res.country.state", Values, Names);
	}

} // namespace Strata
