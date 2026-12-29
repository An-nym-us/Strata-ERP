// The website in several languages (Languages.h): finding the words of a document, and putting others in their place.
#include "Languages.h"
#include "Content.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"
#include "website/Pieces.h"

#include <algorithm>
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
				else if (Key != "texts" && Key != "theme") // the "heading" and "text" of a theme are letters to write with
				{
					ForEachText(Value, OnWords, OnLink);
				}
			}
		}

		// "/site/about" and "/site", but neither "/site/assets/..." nor "/sites".
		constexpr bool LeadsToPage(std::string_view Link) noexcept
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
	} // namespace

	std::vector<FLanguage> LanguagesOf(const FDocument& Site)
	{
		std::vector<FLanguage> Out;
		for (const FDocument& One : MemberOf(Site, "languages"))
		{
			Out.push_back({.Code = std::string(TextIn(MemberOf(One, "code"))), .Name = std::string(TextIn(MemberOf(One, "name")))});
		}
		return Out;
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
		{
			constexpr std::string_view Site = "/site";
			if (const std::string To(TextIn(Link)); LeadsToPage(To))
			{
				Link = std::string(Site).append("/").append(Language).append(To.substr(Site.size()));
			}
		});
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
} // namespace Website
