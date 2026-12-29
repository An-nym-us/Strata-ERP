// The website in several languages. A page is arranged once; for every other language its content keeps the words that differ,
// by what they are in the first one: {"texts": {"fr": {"Good morning": "Bonjour"}}}. What has no translation is shown as it
// was written. A translated page stands behind the language in the address: "/site/fr/about-us".
#pragma once

#include <studio/Documents.h>

#include <string>
#include <string_view>
#include <vector>

namespace Website
{
	inline constexpr size_t MostLanguages = 20, MostTexts = 5000;

	// A language of the website: how addresses and browsers call it ("fr", "pt_BR"), and what it calls itself.
	struct FLanguage
	{
		std::string Code, Name;
	};
	// The languages of the website, the one its pages are written in first; none where there is that one alone.
	std::vector<FLanguage> LanguagesOf(const Studio::FDocument& Site);

	// An address behind "/site/", taken apart: "fr/about-us" is the page "about-us" in "fr". No language is the first one.
	struct FPlace
	{
		std::string Language, Path;
	};
	FPlace PlaceOf(const Studio::FDocument& Site, std::string_view Path);
	// As it stands behind "/site/", and the whole address: "/site/fr/about-us".
	std::string PathOf(const FPlace& Place);
	std::string AddressOf(const FPlace& Place);

	// What these words are in a language, by the texts of a document; the words themselves where nobody translated them.
	std::string_view TranslatedText(const Studio::FDocument& Document, std::string_view Language, std::string_view Words);
	// A page, or what all pages share, with its words in this language and its links to pages in it as well.
	Studio::FDocument InLanguage(const Studio::FDocument& Document, std::string_view Language);

	// How many bytes the words of a document take in this language, without putting them there.
	size_t LengthIn(const Studio::FDocument& Document, std::string_view Language);

	// Every text of a page, or of what all pages share, that can be translated, each once, in the order it is written.
	std::vector<std::string> WordsOf(const Studio::FDocument& Document);
} // namespace Website
