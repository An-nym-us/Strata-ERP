// Arranging the paper of a company (CompanyPaper.h): who may, what it can say, and writing that into the company.
#include "Changes.h"
#include "Checks.h"
#include "CompanyPaper.h"
#include "Documents.h"
#include "FieldKinds.h"
#include "Layer.h"
#include "Windows.h"

#include <Strata/Base.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;

namespace
{
	// What a member of the content is called in the company.
	struct FPaperField
	{
		const char* Member;
		const char* Field;
	};
	constexpr std::array<FPaperField, 7> Texts{{{"look", "report_look"}, {"primary", "primary_color"}, {"secondary", "secondary_color"}, {"font", "font"}, {"format", "paper_format"}, {"tagline", "report_header"}, {"footer", "report_footer"}}};
	constexpr std::array<FPaperField, 2> Sides{{{"width", "paper_width"}, {"height", "paper_height"}}};

	constexpr double LeastSide = 50, MostSide = 1200; // millimetres, as the company itself has it
	constexpr size_t LongestTagline = 200, LongestFooter = 500;

	bool HasOwnSize(const Studio::FDocument& Paper)
	{
		return Studio::TextOf(Paper, "format") == "custom";
	}

	// The paper of a company as it is now.
	Studio::FDocument PaperOf(const FRecordset& Company)
	{
		Studio::FDocument Out = Studio::FDocument::object();
		for (const FPaperField& One : Texts)
		{
			const std::string Value = Studio::TextIn(Company, One.Field);
			Out[One.Member] = Value;
		}
		for (const FPaperField& One : Sides)
		{
			if (HasOwnSize(Out))
			{
				const double Value = RoundDigits(Company.Get(One.Field).AsFloat(), 1);
				Out[One.Member] = Value;
			}
		}
		return Out;
	}

	// The company, for somebody who may arrange its paper.
	// access: it has to be one of their own, which is asked by itself, as whoever manages users may read and change every company, and one
	// they may change, which is asked as them. Whatever is missing, they are told the same: others there are is nobody's to know
	FRecordset CompanyToArrange(const FEnv& Env, int64_t Company)
	{
		Studio::RequireSettings(Env);
		const std::vector<st_id> Own = Env.User().Related("company_ids").Ids();
		const FRecordset Found = Env["res.company"].Browse({Company});
		bool bMay = std::ranges::find(Own, Company) != Own.end();
		try
		{
			if (bMay)
			{
				Found.CheckAccess(EPerm::Write);
			}
		}
		catch (const FAccessError&)
		{
			bMay = false;
		}
		if (!bMay)
		{
			throw FMissingError(LOCTEXT("NoCompany", "This company is not there."));
		}
		return Found;
	}

	// ---- what a paper can say ----

	// Refuses what is no whole paper, or says anything else.
	void RequirePaper(const Studio::FDocument& Said)
	{
		const size_t Members = Texts.size() + (HasOwnSize(Said) ? Sides.size() : 0); // where all of them are there, one more is another one
		const bool bTexts = std::ranges::all_of(Texts, [&](const FPaperField& One)
		{
			const Studio::FDocument* Member = Studio::MemberOf(Said, One.Member);
			return Member != nullptr && Member->is_string();
		});
		const bool bSides = !HasOwnSize(Said) || std::ranges::all_of(Sides, [&](const FPaperField& One)
		{
			const Studio::FDocument* Member = Studio::MemberOf(Said, One.Member);
			return Member != nullptr && Member->is_number();
		});
		if (!bTexts || !bSides || Said.size() != Members)
		{
			Studio::RefuseUnreadable();
		}
	}

	// Whether a colour is written in the one way a form and the paper read: #1f4e79.
	bool IsColor(std::string_view Value)
	{
		return Value.size() == 7 && Value.front() == '#' && Value.substr(1).find_first_not_of("0123456789abcdefABCDEF") == std::string_view::npos;
	}

	// Whether a text stands on two lines at the most, and is no longer than this.
	bool FitsOnTwoLines(std::string_view Text, size_t Most)
	{
		const size_t End = std::min(Text.find('\n'), Text.size());
		const std::string_view First = Text.substr(0, End), Second = Text.substr(std::min(End + 1, Text.size()));
		return Studio::FirstCharacters(Text, Most).size() == Text.size() && Studio::IsOneLine(First, Most) && Studio::IsOneLine(Second, Most);
	}

	// Whether paper can be as long as this: there is one digit after the point and no more.
	bool IsSide(double Value)
	{
		return Value >= LeastSide && Value <= MostSide && std::abs(Value - RoundDigits(Value, 1)) < 1e-9;
	}

	// What of this paper the company does not have yet, as its fields.
	FVals Differing(const FRecordset& Company, const Studio::FDocument& Said)
	{
		const Studio::FDocument Now = PaperOf(Company);
		FVals Out = Company.Env().Vals({});
		for (const FPaperField& One : Texts)
		{
			const std::string Value = Studio::TextOf(Said, One.Member);
			if (Value != Studio::TextOf(Now, One.Member))
			{
				Out.Set(One.Field, Value.empty() ? FValue() : FValue(Value));
			}
		}
		for (const FPaperField& One : Sides)
		{
			const Studio::FDocument* Member = Studio::MemberOf(Said, One.Member);
			const Studio::FDocument* Was = Studio::MemberOf(Now, One.Member);
			if (Member != nullptr && (Was == nullptr || *Was != *Member))
			{
				Out.Set(One.Field, Member->get<double>());
			}
		}
		return Out;
	}

	// Refuses what cannot stand on paper. What the company has already is let be, as its own form takes more.
	void RequirePrintable(const FVals& Values)
	{
		for (const char* Color : {"primary_color", "secondary_color"})
		{
			if (Values.Has(Color) && !IsColor(Values.Get(Color).AsStr()))
			{
				throw FError(LOCTEXT("PaperColor", "A colour is written like #1f4e79."));
			}
		}
		for (const FPaperField& One : Sides)
		{
			if (Values.Has(One.Field) && !IsSide(Values.Get(One.Field).AsFloat()))
			{
				throw FError(LOCTEXT("PaperSide", "Paper is 50 to 1200 millimetres wide and high, with one digit after the point."));
			}
		}
		if (Values.Has("report_header") && !FitsOnTwoLines(Values.Get("report_header").AsStr(), LongestTagline))
		{
			throw FError(FLocText::Format(LOCTEXT("PaperTagline", "Under the name there is room for two lines with {0} characters in all."), LongestTagline));
		}
		if (Values.Has("report_footer") && !FitsOnTwoLines(Values.Get("report_footer").AsStr(), LongestFooter))
		{
			throw FError(FLocText::Format(LOCTEXT("PaperFooter", "At the foot there is room for two lines with {0} characters in all."), LongestFooter));
		}
	}
} // namespace

std::string_view FStudioCompanyPaper::ThingField_Implementation()
{
	return "company_id";
}

void FStudioCompanyPaper::RequireEditor_Implementation(int64_t Company)
{
	CompanyToArrange(Env(), Company);
}

void FStudioCompanyPaper::CheckContent_Implementation(int64_t Company, std::string_view Arrangement)
{
	const FRecordset Found = CompanyToArrange(Env(), Company);
	const Studio::FDocument Said = Studio::Parsed(Arrangement);
	RequirePaper(Said);
	const FVals Values = Differing(Found, Said);
	RequirePrintable(Values);
	// The company itself knows which looks, letters and sizes there are, and refuses any other.
	if (Values.Has("report_look") || Values.Has("font") || Values.Has("paper_format"))
	{
		Studio::OnlyTry(Env(), [&]
		{ Base::Write(Found, Values); });
	}
}

// access: written as the person who publishes, never as the system: what they may not change of the company is refused to them here too
// review: only what differs is written, and only what CheckContent knows: never the picture, the name or the address. Somebody who changes the
// form of the company between that look and this write is not waited for: the later of the two counts, for the same field alone
void FStudioCompanyPaper::PutInPlace_Implementation(int64_t Company, std::string_view Arrangement)
{
	const FRecordset Found = CompanyToArrange(Env(), Company);
	const FVals Values = Differing(Found, Studio::Parsed(Arrangement));
	if (Values.Num() > 0) // untested: to write nothing changes nothing
	{
		Base::Write(Found, Values);
	}
}

std::string FStudioCompanyPaper::StartingContent_Implementation(int64_t Company)
{
	return PaperOf(CompanyToArrange(Env(), Company)).dump();
}

void FStudioCompanyPaper::NoteChangesOutside(int64_t Company)
{
	Studio::RequireSettings(Env()); // first: nobody else makes them wait who arrange it
	FStudioVersion Versions = Cast<FStudioVersion>(*this);
	Versions.KeepToOneself(Company);
	const std::string Now = PaperOf(CompanyToArrange(Env(), Company)).dump();
	Versions.NoteOutside(Company, Now, LOCTEXT("ChangedOutside", "Changed in the company's settings").ToString());
}

std::string FStudioCompanyPaper::WorkOn_Implementation(FSuper Super, int64_t Company)
{
	NoteChangesOutside(Company);
	return Super(Company);
}

int64_t FStudioCompanyPaper::Publish_Implementation(FSuper Super, int64_t Company, std::string_view Reason, int64_t Based)
{
	NoteChangesOutside(Company);
	return Super(Company, Reason, Based);
}

#undef LOCTEXT_NAMESPACE
