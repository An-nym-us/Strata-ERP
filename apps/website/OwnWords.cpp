// Which of its small words the website says in a language (OwnWords.h).
#include "OwnWords.h"
#include "Content.h"
#include "Strata/sdk/SdkChecks.h"
#include "studio/Documents.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>

using Studio::FDocument;

namespace
{
	const Website::FOwnLanguage* FindLanguage(std::string_view Code)
	{
		const Strata::TListView<const Website::FOwnLanguage> All = Website::OwnLanguages();
		const auto Found = std::ranges::find(All, Code, &Website::FOwnLanguage::Code);
		return Found == All.end() ? nullptr : &*Found;
	}

	// The row of a language: its own, else that of the language it is a kind of, else English.
	const Website::FOwnLanguage* RowFor(std::string_view Language)
	{
		for (const std::string_view Code : {Language, Language.substr(0, Language.find('_'))})
		{
			if (const Website::FOwnLanguage* const Own = FindLanguage(Code); Own != nullptr)
			{
				return Own;
			}
		}
		return &Website::OwnLanguages().at(0);
	}
} // namespace

Website::FOwnWords::FOwnWords(const FDocument& Site, std::string_view Language)
	: Said(&MemberOf(MemberOf(Site, "own_words"), Language)), Known(RowFor(Language))
{
}

std::string Website::FOwnWords::TextOf(EOwnWord Word) const
{
	const auto Nth = static_cast<size_t>(Word);
	const std::string_view Own = TextIn(MemberOf(*Said, OwnLanguages().at(0).Words.at(Nth)));
	return std::string(Own.empty() ? Known->Words.at(Nth) : Own);
}

FDocument Website::OwnWordsKnown()
{
	FDocument Out = FDocument::object();
	for (const FOwnLanguage& One : OwnLanguages())
	{
		Out[One.Code] = One.Words;
	}
	return Out;
}
