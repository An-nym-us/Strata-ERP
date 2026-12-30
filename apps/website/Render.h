// A page of the website as HTML: the one renderer, for the page everybody sees and for the one its editor draws. It trusts
// nothing it is given: every text is escaped, and what it does not know it leaves out.
#pragma once

#include <studio/Documents.h>

#include <string>
#include <vector>

namespace Website
{
	struct FPageLanguage
	{
		std::string Code, Name, Address; // "fr", "Français", "/site/fr/about-us"
		bool bHere = false;              // whether it is the one of this page
	};
	struct FPageFrame
	{
		std::string Title = {};
		std::string Language = {};                 // as Strata says it ("fr_BE"); empty is English
		std::string Path = {};                     // where the page stands, "" for the front page; behind its language where it is translated
		std::vector<FPageLanguage> Languages = {}; // it is to be had in, itself among them; none where there is one alone
		std::string Front = "/site";               // the address of the front page, in the language of this one
		std::string OwnAddress = {};               // the website's, "https://example.com"; empty when it is not known
		std::string Description = {};              // for search engines and shared links
		std::string Picture = {};                  // the name of the picture a shared link shows
		bool bUnlisted = false;                    // whether search engines are asked to leave it out
		bool bMissing = false;                     // whether it only says that there is no page
		bool bForEditor = false;                   // whether sections, items and words are marked for the editor to find them
	};

	// `Site`: what every page shares, its theme, header, menu and footer.
	std::string DrawPage(const Studio::FDocument& Content, const Studio::FDocument& Site, const FPageFrame& Frame);
} // namespace Website
