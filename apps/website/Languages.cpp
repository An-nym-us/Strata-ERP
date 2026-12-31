// The website in several languages (Languages.h): finding the words of a document, and putting others in their place.
#include "Languages.h"
#include "Content.h"
#include "FormRules.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"
#include "website/Pieces.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using Studio::FDocument;

namespace Website
{

	namespace
	{
		constexpr std::string_view LinkKey = "to";

		// Whether what stands under this key is read by visitors. What pieces hold is known from their table.
		bool HoldsWords(std::string_view Key)
		{
			return Key == "t" || Key == "copyright" || Key == "yes" || Key == "no" || IsWordsMember(Key);
		}

		// Goes through a document and calls `OnWords` for every text people read and `OnLink` for every link. What it is asked
		// was checked when it was written, so it is nested a few levels deep and no more.
		template <class FDocumentType, class FOnWords, class FOnLink>
		void ForEachText(FDocumentType& Document, const FOnWords& OnWords, const FOnLink& OnLink)
		{
			if (Document.is_array())
			{
				for (auto& One : Document)
				{
					ForEachText(One, OnWords, OnLink);
				}
				return;
			}
			if (!Document.is_object())
			{
				return;
			}
			for (auto& [Key, Value] : Document.items())
			{
				if (Value.is_string() && (HoldsWords(Key) || Key == LinkKey))
				{
					Key == LinkKey ? OnLink(Value) : OnWords(Value);
				}
				else if (Key == "cells")
				{
					for (auto& Cell : Value)
					{
						OnWords(Cell);
					}
				}
				else if (Key != "texts" && Key != "own_words" && Key != "theme") // the "heading" and "text" of a theme are letters to write with
				{
					ForEachText(Value, OnWords, OnLink);
				}
			}
		}
	} // namespace

	bool LeadsToPage(std::string_view Link) noexcept
	{
		constexpr std::string_view Site = "/site";
		constexpr std::string_view Assets = "/site/assets/";
		if (!Link.starts_with(Site) || Link.starts_with(Assets))
		{
			return false;
		}
		Link.remove_prefix(Site.size());
		return Link.empty() || Strata::HasPart(std::string_view("/?#"), Link.front());
	}

	std::string PathBehind(const FDocument& Site, std::string_view Link)
	{
		constexpr std::string_view Front = "/site";
		std::string_view Path = Link.substr(0, Link.find_first_of("?#")).substr(Front.size());
		Path.remove_prefix(Path.starts_with('/') ? 1U : 0U);
		Path.remove_suffix(Path.ends_with('/') ? 1U : 0U);
		return PlaceOf(Site, Path).Path;
	}

	void ChangeLinks(FDocument& Document, const std::function<std::string(std::string_view)>& Change)
	{
		ForEachText(
			Document, [](const FDocument&) {}, [&](FDocument& Link)
		{ Link = Change(TextIn(Link)); });
	}

	std::string LinkInLanguage(std::string_view Link, std::string_view Language)
	{
		constexpr std::string_view Site = "/site";
		return Language.empty() || !LeadsToPage(Link) ? std::string(Link) : std::string(Site).append("/").append(Language).append(Link.substr(Site.size()));
	}

	std::set<std::string, std::less<>> LinksOf(const FDocument& Document)
	{
		std::set<std::string, std::less<>> Out;
		ForEachText(
			Document, [](const FDocument&) {}, [&](const FDocument& Link)
		{ Out.emplace(TextIn(Link)); });
		Out.erase(std::string()); // leads nowhere
		return Out;
	}

	std::vector<FLanguage> LanguagesOf(const FDocument& Site)
	{
		std::vector<FLanguage> Out;
		for (const FDocument& One : MemberOf(Site, "languages"))
		{
			Out.push_back({.Code = std::string(TextIn(MemberOf(One, "code"))), .Name = std::string(TextIn(MemberOf(One, "name")))});
		}
		return Out;
	}

	std::string WebLanguage(std::string Code)
	{
		std::ranges::replace(Code, '_', '-');
		return Code;
	}

	bool IsFromTheRight(std::string_view Language)
	{
		static constexpr auto FromTheRight = std::to_array<std::string_view>({"ar", "fa", "he", "ur"});
		return IsAmong(FromTheRight, Language.substr(0, Language.find('-')));
	}

	// U+061C is none: it only turns.
	bool IsLetterFromTheRight(std::string_view Letter)
	{
		static constexpr std::array<Studio::FLetterRange, 6> Ranges{{
			{"\xD6\x90", "\xD8\x9B"},                 // U+0590 to U+061B
			{"\xD8\x9D", "\xE0\xA3\xBF"},             // U+061D to U+08FF
			{"\xEF\xAC\x9D", "\xEF\xB7\xBF"},         // U+FB1D to U+FDFF: the same letters as they are drawn
			{"\xEF\xB9\xB0", "\xEF\xBB\xBC"},         // U+FE70 to U+FEFC
			{"\xF0\x90\xA0\x80", "\xF0\x90\xBF\xBF"}, // U+10800 to U+10FFF
			{"\xF0\x9E\xA0\x80", "\xF0\x9E\xBF\xBF"}  // U+1E800 to U+1EFFF
		}};
		return Studio::IsWithin(Letter, Ranges);
	}

	bool IsAllFromTheLeft(std::string_view Text)
	{
		const auto IsLetterFromTheLeft = [](std::string_view Letter)
		{
			static constexpr std::array<Studio::FLetterRange, 5> Ranges{{
				{"A", "Z"},
				{"a", "z"},
				{"\xC3\x80", "\xD6\x8F"},         // U+00C0 to U+058F: Latin with marks, Greek, Cyrillic, Armenian
				{"\xE0\xA4\x80", "\xE1\xBF\xBF"}, // U+0900 to U+1FFF: from the letters of India to old Greek
				{"\xE3\x81\x80", "\xED\x9F\xBF"}  // U+3040 to U+D7FF: Japanese, Chinese, Korean
			}};
			return Studio::IsWithin(Letter, Ranges);
		};
		return Studio::HasLetter(Text, IsLetterFromTheLeft) && !Studio::HasLetter(Text, IsLetterFromTheRight);
	}

	FPlace PlaceOf(const FDocument& Site, std::string_view Path)
	{
		const std::string_view First = Path.substr(0, Path.find('/'));
		const std::vector<FLanguage> Languages = LanguagesOf(Site);
		for (size_t Nth = 1; Nth < Languages.size(); ++Nth)
		{
			if (Languages.at(Nth).Code == First)
			{
				return {.Language = std::string(First), .Path = std::string(Path.substr(std::min(First.size() + 1, Path.size())))};
			}
		}
		return {.Language = std::string(), .Path = std::string(Path)};
	}

	std::string LanguageRead(const FDocument& Site, const std::string& Language, const std::string& Otherwise)
	{
		if (!Language.empty())
		{
			return Language;
		}
		const std::vector<FLanguage> Languages = LanguagesOf(Site);
		return Languages.empty() ? Otherwise : Languages.front().Code;
	}

	std::string PathOf(const FPlace& Place)
	{
		return Place.Language + (Place.Language.empty() || Place.Path.empty() ? "" : "/") + Place.Path;
	}

	std::string AddressOf(const FPlace& Place)
	{
		const std::string Path = PathOf(Place);
		return Path.empty() ? std::string("/site") : "/site/" + Path;
	}

	std::string_view TranslatedText(const FDocument& Document, std::string_view Language, std::string_view Words)
	{
		const std::string_view Found = TextIn(MemberOf(MemberOf(MemberOf(Document, "texts"), Language), Words));
		return Found.empty() ? Words : Found;
	}

	FDocument InLanguage(const FDocument& Document, std::string_view Language)
	{
		FDocument Out = Document;
		if (Language.empty())
		{
			return Out;
		}
		ForEachText(
			Out, [&](FDocument& Words)
		{ Words = std::string(TranslatedText(Document, Language, TextIn(Words))); }, [&](FDocument& Link)
		{ Link = LinkInLanguage(TextIn(Link), Language); });
		TranslateRules(Document, Out);
		return Out;
	}

	size_t LengthIn(const FDocument& Document, std::string_view Language)
	{
		size_t Out = 0;
		ForEachText(
			Document, [&](const FDocument& Words)
		{ Out += TranslatedText(Document, Language, TextIn(Words)).size(); }, [](const FDocument&) {});
		return Out;
	}

	std::vector<std::string> WordsOf(const FDocument& Document)
	{
		std::vector<std::string> Out;
		std::set<std::string, std::less<>> Seen;
		ForEachText(
			Document, [&](const FDocument& Words)
		{
			const std::string_view Said = TextIn(Words);
			if (Said.find_first_not_of(" \n") != std::string_view::npos && Seen.emplace(Said).second)
			{
				Out.emplace_back(Said);
			}
		}, [](const FDocument&) {});
		return Out;
	}

	std::set<std::string, std::less<>> TranslatedInto(const FDocument& Document)
	{
		const std::vector<std::string> Words = WordsOf(Document);
		const std::set<std::string_view> There(Words.begin(), Words.end());
		std::set<std::string, std::less<>> Out;
		for (const auto& [Language, Texts] : MemberOf(Document, "texts").items())
		{
			for (const auto& [From, To] : Texts.items())
			{
				if (There.contains(From) && !TextIn(To).empty() && TextIn(To) != From)
				{
					Out.insert(Language);
				}
			}
		}
		return Out;
	}
} // namespace Website
