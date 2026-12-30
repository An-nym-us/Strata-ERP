// What a new website and its first page hold, and what is said where there is no page: arrangements as an editor would write them.
#pragma once

#include "OwnWords.h"

#include <studio/Documents.h>

#include <string_view>

namespace Website
{
	// The page "Home" as the app brings it: a page for any trade, with places to say what one does, who one is and how to be reached.
	std::string_view FirstPage() noexcept;

	// What every page of it shares: its look, header, menu and footer.
	std::string_view FirstSite() noexcept;

	// The page shown where there is none, in the language of these words. `bHasFront`: with a button to the front page, which is there.
	Studio::FDocument NoPage(const FOwnWords& Own, bool bHasFront);
} // namespace Website
