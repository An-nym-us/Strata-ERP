// The signs of the places a website can have links to (Places in Pieces.h): Instagram, Mastodon and so on.
#pragma once

#include <string>
#include <string_view>

namespace Website
{
	// The sign of a place as SVG to stand in a page, a globe for every other. It says nothing to who cannot see it.
	std::string DrawSocialSign(std::string_view Place);
} // namespace Website
