// The shapes that stand behind the words of a section and behind a picture. Our own, each in one colour, which the page
// gives it: that of the words around it.
#pragma once

#include <string>
#include <string_view>

namespace Website
{
	// The shape as SVG to stand in a page, with the classes that place it; empty where there is none of that name. It says
	// nothing to who cannot see it.
	std::string DrawFigure(std::string_view Name, std::string_view Place = {});
} // namespace Website
