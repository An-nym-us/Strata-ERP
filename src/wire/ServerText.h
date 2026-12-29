// Which character sets a text from another server is read in: UTF-8 and the ones mail really uses, and no other. The name
// of the set is a stranger's as much as the bytes are, so it never chooses among everything the system's library converts
// (475). ToUtf8 itself is declared in ServerConnection.h.
#pragma once

#include <string>
#include <string_view>

namespace Strata::Network
{

	// The most bytes of one text that are made UTF-8; what stands beyond them is left out.
	inline constexpr size_t MostTextBytes = size_t{4} << 20U;

	// Whether a character set, as a letter names it, is one Strata converts: the name itself, whatever the case of its
	// letters, and nothing that only looks like it. An empty name means UTF-8. ToUtf8 takes any other for windows-1252, which
	// most mail with a wrong name is written in.
	bool ReadsCharacterSet(std::string_view Name);

} // namespace Strata::Network
