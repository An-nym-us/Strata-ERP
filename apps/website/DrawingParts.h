// What the files with the website's drawings share (Drawings.cpp, DrawingsOfTrades.cpp): a drawing by its name, and the SVG around
// what is on it.
#pragma once

#include "Strata/Sdk.h"

#include <string>
#include <string_view>

namespace Website
{
	// A drawing of our own: `Pattern` gives it as SVG whose [colours] a theme fills in (Painted in Theme.h).
	struct FNamedDrawing
	{
		std::string_view Name;
		std::string (*Pattern)();
	};

	std::string Framed(int Width, int Height, const std::string& Body);

	// One for each kind of website somebody can begin with, and the landscape every new website has (DrawingsOfTrades.cpp).
	Strata::TListView<const FNamedDrawing> TradeDrawings() noexcept;
} // namespace Website
