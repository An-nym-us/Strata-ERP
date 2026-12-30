// Reading how a company wants its documents (CompanyPaper.h) from its settings.
#include "documents/CompanyPaper.h"
#include "base/models/res_partner.h"
#include "basics/Values.h"
#include "basics/WorkMeasure.h"
#include "documents/Document.h"
#include "documents/Paper.h"

#include "Strata/BaseModels.h"
#include "basics/UnicodeLibrary.h"
#include "records/Environment.h"
#include <base/models/ir_attachment.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Documents
{

	namespace
	{

		constexpr int64_t MostLogoBytes = int64_t{4} * 1024 * 1024; // a larger one is a photograph, not a logo

		std::string TextIn(const FRecordset& Record, const char* Field)
		{
			const FValue Value = Record.Get(Field);
			const std::string_view Text = Value.IsNull() ? std::string_view() : Value.AsStr();
			Core::FWorkMeasure::CountAnswer(Text.size());
			return std::string(Text);
		}

	} // namespace

	std::vector<std::string> LinesIn(std::string_view Text)
	{
		std::vector<std::string> Out;
		while (!Text.empty())
		{
			const size_t End = std::min(Text.find('\n'), Text.size());
			Core::FWorkMeasure::CountAnswer((3 * sizeof(std::string)) + End); // a line of nothing takes a place in the list, too
			Out.emplace_back(Text.substr(0, End));
			Text.remove_prefix(std::min(End + 1, Text.size()));
		}
		return Out;
	}

	FRecordset CompanyOf(const FRecordset& Record)
	{
		const bool bHas = Core::CacheOf(Record.Raw().cache)->ModelClass->Find(Core::FindPermanentName("company_id")) != -1;
		const FRecordset Own = bHas ? Record.Sudo().Related("company_id") : Record.Env().Sudo().Company();
		return Own.IsEmpty() ? Record.Env().Sudo().Company() : Own;
	}

	FSender SenderOf(const FRecordset& Company)
	{
		const FRecordset Contact = Company.Related("partner_id");
		FSender Out;
		Out.Name = TextIn(Company, "name");
		Out.Tagline = TextIn(Company, "report_header");
		Out.Footer = TextIn(Company, "report_footer");
		Out.Lines = LinesIn(Base::AddressOf(Contact, 0));
		for (const char* Field : {"phone", "email", "vat"})
		{
			Out.Lines.push_back(TextIn(Company, Field));
		}
		std::erase(Out.Lines, std::string());
		const FRecordset Logo = Company.Related("logo");
		if (!Logo.IsEmpty() && Logo.Get("file_size").AsInt() <= MostLogoBytes)
		{
			Out.Logo = ReadPicture(Base::BytesOf(Logo, 0, MostLogoBytes));
		}
		return Out;
	}

	FLook LookOf(const FRecordset& Company)
	{
		FLook Out;
		Out.Name = TextIn(Company, "report_look");
		Out.Primary = FColor::Read(TextIn(Company, "primary_color")).value_or(Out.Primary);
		Out.Secondary = FColor::Read(TextIn(Company, "secondary_color")).value_or(Out.Secondary);
		Out.Letters = TextIn(Company, "font") == "serif" ? ELetters::Serif : ELetters::Sans;
		return Out;
	}

	std::pair<double, double> PaperOf(const FRecordset& Company)
	{
		static constexpr auto Known = FixedMap<std::string_view, std::pair<double, double>>({{"a4", {210, 297}}, {"letter", {215.9, 279.4}}, {"legal", {215.9, 355.6}}, {"a5", {148, 210}}});
		const std::string Format = TextIn(Company, "paper_format");
		const auto Found = Known.find(Format);
		if (Found != Known.end())
		{
			return Found->second;
		}
		if (Format == "custom")
		{
			return {Company.Get("paper_width").AsFloat(), Company.Get("paper_height").AsFloat()};
		}
		const FRecordset Country = Company.Related("country_id");
		int32_t Height = 297;
		int32_t Width = 210;
		UErrorCode Trouble = U_ZERO_ERROR;
		if (!Country.IsEmpty())
		{
			ulocdata_getPaperSize(("und_" + TextIn(Country, "code")).c_str(), &Height, &Width, &Trouble);
		}
		return Width == 216 ? Known.at("letter") : std::pair<double, double>(Width, Height);
	}

} // namespace Strata::Documents
