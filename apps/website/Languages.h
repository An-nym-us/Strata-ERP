// The website in several languages. A page is arranged once; for every other language its content keeps the words that differ,
// by what they are in the first one: {"texts": {"fr": {"Good morning": "Bonjour"}}}. What has no translation is shown as it
// was written. A translated page stands behind the language in the address: "/site/fr/about-us".
#pragma once

#include <studio/Documents.h>

#include <cstddef>
#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace Website
{
	inline constexpr size_t MostLanguages = 20, MostTexts = 5000;

	// A language of the website: how addresses and browsers call it ("fr", "pt_BR"), and what it calls itself.
	struct FLanguage
	{
		std::string Code{}, Name{};
	};
	// The languages of the website, the one its pages are written in first; none where there is that one alone.
	std::vector<FLanguage> LanguagesOf(const Studio::FDocument& Site);

	// "pt_BR" as browsers and search engines write it, "pt-BR".
	std::string WebLanguage(std::string Code);
	// Whether a language, written as browsers do, is one that is read from the right: Arabic, Persian, Hebrew, Urdu.
	bool IsFromTheRight(std::string_view Language);
	// Whether a letter is one of Hebrew, Arabic and the others that are written from the right.
	bool IsLetterFromTheRight(std::string_view Letter);
	// Whether a text is in letters that are written from the left, and in none of the others.
	bool IsAllFromTheLeft(std::string_view Text);

	// An address behind "/site/", taken apart: "fr/about-us" is the page "about-us" in "fr". No language is the first one.
	struct FPlace
	{
		std::string Language, Path;
	};
	FPlace PlaceOf(const Studio::FDocument& Site, std::string_view Path);
	// The language that is read behind an address of this language: for none the one the pages are written in, and `Otherwise`
	// where the website does not say which that is.
	std::string LanguageRead(const Studio::FDocument& Site, const std::string& Language, const std::string& Otherwise);
	// As it stands behind "/site/", and the whole address: "/site/fr/about-us".
	std::string PathOf(const FPlace& Place);
	std::string AddressOf(const FPlace& Place);

	// Whether a link leads to a page of the website: "/site/about" and "/site", but neither "/site/assets/..." nor "/sites".
	bool LeadsToPage(std::string_view Link) noexcept;
	// Every link of a page, or of what all pages share.
	std::set<std::string, std::less<>> LinksOf(const Studio::FDocument& Document);
	// Which page a link leads to that leads to one (LeadsToPage), by its address behind "/site/" in the first language.
	std::string PathBehind(const Studio::FDocument& Site, std::string_view Link);
	// The same page in this language, any other link as it is.
	std::string LinkInLanguage(std::string_view Link, std::string_view Language);
	// Puts what this function makes of a link in the place of each.
	void ChangeLinks(Studio::FDocument& Document, const std::function<std::string(std::string_view)>& Change);

	// What these words are in a language, by the texts of a document; the words themselves where nobody translated them.
	std::string_view TranslatedText(const Studio::FDocument& Document, std::string_view Language, std::string_view Words);
	// A page, or what all pages share, with its words in this language and its links to pages in it as well.
	Studio::FDocument InLanguage(const Studio::FDocument& Document, std::string_view Language);

	// How many bytes the words of a document take in this language, without putting them there.
	size_t LengthIn(const Studio::FDocument& Document, std::string_view Language);

	// Every text of a page, or of what all pages share, that can be translated, each once, in the order it is written.
	std::vector<std::string> WordsOf(const Studio::FDocument& Document);

	// The languages at least one of those texts reads differently in. A translation stays when the text it was made for is
	// written anew or taken away, and then it is none of this page.
	std::set<std::string, std::less<>> TranslatedInto(const Studio::FDocument& Document);
} // namespace Website
