// The small signs a card or a list can carry. Our own, each one line drawn on a field of 24 by 24, in the colour of the words.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace Website
{
	std::vector<std::string_view> IconNames();
	bool IsIcon(std::string_view Name);

	// The sign as SVG to stand in a page, empty where there is none of that name. It says nothing to who cannot see it.
	std::string DrawIcon(std::string_view Name);
	// One line on that field as SVG: drawn along, or filled. `Classes`: those the stylesheet knows it by.
	std::string DrawSignLine(std::string_view Line, bool bFilled = false, std::string_view Classes = "icon");
} // namespace Website
