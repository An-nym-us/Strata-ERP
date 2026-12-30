// A text another program or server wrote, made plain before it is shown, kept or logged (463).
#pragma once

#include <cstddef>
#include <cstdint>
#include <exception>
#include <string>
#include <string_view>

namespace Strata::Core
{

	// Who is going to read a text.
	enum class EReader : uint8_t
	{
		Page, // people, on a page, in a record or in a notice: no folder of this computer either
		Log   // whoever runs the server, who needs to know which file it was
	};

	// The most bytes of such a text that are kept, unless said.
	inline constexpr size_t MostOutsideText = 2000;

	// The text on one line, as UTF-8, without control characters or signs that turn the direction of writing, and never
	// longer than `Most` bytes. What follows a word for a secret ("password=", "token:"), the login in an address, and for a
	// page every absolute path are left out, with a mark in their place. It hides rather too much than too little: a web
	// path at the beginning of a word ("/api/models") is hidden as well.
	std::string PlainText(std::string_view Text, EReader Reader, size_t Most = MostOutsideText);
	// What an exception says, for the log.
	inline std::string ForLog(const std::exception& Why)
	{
		return PlainText(Why.what(), EReader::Log);
	}

} // namespace Strata::Core
