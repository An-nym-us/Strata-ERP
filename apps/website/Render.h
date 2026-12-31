// A page of the website as HTML: the one renderer, for the page everybody sees and for the one its editor draws. It trusts
// nothing it is given: every text is escaped, and what it does not know it leaves out.
#pragma once

#include "Drawings.h"

#include <studio/Documents.h>

#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace Website
{
	// Bytes of HTML a page may have to be published: it and what all pages share, each as long as it may be, and as much again
	// written around their words.
	inline constexpr size_t LongestPage = 4 * Studio::LongestContent;
	// Bytes of it anybody is shown. More than that, as a page can have been published before there was a limit, and what apps show on
	// it grows: nobody may lose sight of one that works. A page of nothing but "&" is five times as long as it was written.
	// review: anybody may ask for a page, as often as they like, and each time so much may be written
	inline constexpr size_t LongestShown = 3 * LongestPage;
	// A page is longer than that. Thrown while it is drawn, before more of it is written: a small text can stand on it very often.
	struct FPageTooLong : Strata::FValidationError
	{
		FPageTooLong();
		[[nodiscard]] const char* what() const noexcept override;
	};

	struct FPageLanguage
	{
		std::string Code, Name, Address; // "fr", "Français", "/site/fr/about-us"
		bool bHere = false;              // whether it is the one of this page
		bool bWelcomes = false;          // whether who comes for the first time is led there when their browser speaks it (Script.cpp)
	};
	// A sign beside the menu that an app brings: a basket, and how much is in it.
	struct FHeadingSign
	{
		std::string Icon, Label, Address;
		std::string Counts; // the list the browser keeps whose number it shows (ScriptParts.h), or none
	};
	// The pieces of other apps on a page, drawn before the rest of it (DrawBrought in Brought.h).
	struct FBroughtDrawn
	{
		std::map<const Studio::FDocument*, std::string> Html{}; // by where they stand in the page and in what all pages share
		std::string Look{};                                     // tells their stylesheet from an older one, empty where there is none
		bool bAsks = false;                                     // whether one of them sends or fetches something later on
	};
	struct FPageFrame
	{
		std::string Title = {};
		std::string Door = {};                     // the address somebody came to, "/site/team", where there is no page but a private one could be; else empty
		std::string Language = {};                 // as Strata says it ("fr_BE"); empty is English
		std::string Path = {};                     // where the page stands, "" for the front page; behind its language where it is translated
		std::vector<FPageLanguage> Languages = {}; // it is to be had in, itself among them; none where there is one alone
		std::string Front = "/site";               // the address of the front page, in the language of this one
		std::string OwnAddress = {};               // the website's, "https://example.com"; empty when it is not known
		std::string Description = {};              // for search engines and shared links
		std::string Picture = {};                  // the name of the picture a shared link shows
		bool bUnlisted = false;                    // whether search engines are asked to leave it out
		bool bMissing = false;                     // whether it only says that there is no page
		size_t Longest = LongestShown;             // bytes it may have
		bool bForEditor = false;                   // whether sections, items and words are marked for the editor to find them
		bool bForPeople = false;                   // whether it is given to whoever may open it, and says nothing for search engines and shared links
		FPrivatePictures PrivatePictures = {};     // on it, which are not at the address of all others
		std::vector<FHeadingSign> Signs = {};      // of other apps, beside the menu
		const FBroughtDrawn* Brought = nullptr;
	};

	struct FDrawnPage
	{
		std::string Html{};
		bool bAsks = false; // whether something on it sends or fetches something later on, which the browser has to be told it may
	};
	// `Site`: what every page shares, its theme, header, menu and footer. Refuses one that gets longer than its frame says.
	FDrawnPage DrawPage(const Studio::FDocument& Content, const Studio::FDocument& Site, const FPageFrame& Frame);
} // namespace Website
