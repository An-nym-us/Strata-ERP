// The stylesheets of the website: the one every page has, /site/assets/site.css, and that of a theme.
#pragma once

#include "Theme.h"

#include <string>
#include <string_view>
#include <vector>

namespace Website
{
	// The places of the grid, the pieces, and how they stand on a phone.
	std::string_view Stylesheet() noexcept;

	// The colours, letters, corners and room of a theme, as names the other one uses, and what its colours run into.
	std::string ThemeStylesheet(const FTheme& Theme);

	// The colours of a theme that a section can run into, or have a shape in, but on which its words could not be read: each with
	// the ground (Backgrounds in Content.h) it is not for. A shade of the ground stands in their place.
	struct FUnreadable
	{
		std::string_view Ground, Tint;
	};
	std::vector<FUnreadable> UnreadableTints(const FTheme& Theme);

	// Eight letters that change with a text: behind the address of a file, so that a browser may keep it for good.
	std::string VersionOf(std::string_view Text);
	// The same for what is written for a theme, whatever its colours: the address says those already.
	std::string VersionOfThemes();
} // namespace Website
