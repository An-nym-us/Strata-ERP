// The stylesheets of the website: the one every page has, /site/assets/site.css, and that of a theme.
#pragma once

#include "Theme.h"

#include <string>
#include <string_view>

namespace Website
{
	// The places of the grid, the pieces, and how they stand on a phone.
	std::string_view Stylesheet() noexcept;

	// The colours, letters, corners and room of a theme, as names the other one uses.
	std::string ThemeStylesheet(const FTheme& Theme);

	// Eight letters that change with a text: behind the address of a file, so that a browser may keep it for good.
	std::string VersionOf(std::string_view Text);
} // namespace Website
