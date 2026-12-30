// The pictures a page can show: drawings of our own, drawn here in the colours of the website (a picture that is a file of its
// own sees none of the page's colours), and those people added (Picture.h).
#pragma once

#include "Theme.h"

#include <string>
#include <string_view>
#include <vector>

namespace Website
{
	std::vector<std::string_view> DrawingNames();
	bool IsDrawing(std::string_view Name);

	// The drawing as SVG, empty where there is none of that name.
	std::string DrawArt(std::string_view Name, const FTheme& Theme);

	inline constexpr std::string_view StoredPicture = "file:"; // and the key of a picture somebody added
	inline constexpr size_t PictureKeyLength = 32;

	constexpr bool IsPictureKey(std::string_view Text) noexcept
	{
		return Text.size() == PictureKeyLength && Text.find_first_not_of("0123456789abcdef") == std::string_view::npos; // untested: the digits NewKey() writes (Picture.cpp)
	}
	// The key in the name of a picture somebody added, empty for any other name.
	std::string_view StoredPictureKey(std::string_view Name);

	// Whether a text names a picture: a drawing, or one somebody added.
	bool IsPicture(std::string_view Name);

	// Where a browser finds the picture, a drawing in the colours of this theme; empty for what is none.
	std::string PictureAddress(std::string_view Name, const FTheme& Theme);
} // namespace Website
