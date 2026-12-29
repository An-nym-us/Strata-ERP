// What a text of XML becomes in memory once it is read, so that it is counted before (FWorkMeasure).
#pragma once

#include <cstddef>
#include <string_view>

namespace Strata::Core
{

	// What pugixml takes to read this text, its own copy of it included and never less than it takes: 64 bytes for an element
	// and for a text between two, 40 for an attribute.
	// One text ends before a "<" unless that stands right behind the ">" of the tag before.
	// review: a text may end with ">" of its own. It is told from the tag's by being the second one since the last "<".
	constexpr size_t BytesOfReadXml(std::string_view Text) noexcept
	{
		constexpr size_t OfNode = 64;
		constexpr size_t OfAttribute = 40;
		constexpr size_t OfPages = size_t{64} * 1024; // it takes room by the page
		size_t Bytes = OfPages + (2 * Text.size());   // its copy is twice as long at the most, when the text was no UTF-8
		size_t Closed = 0;
		char Before = 0;
		for (const char Character : Text)
		{
			if (Before == '<' && Character != '/')
			{
				Bytes += OfNode;
			}
			if (Character == '<')
			{
				Bytes += Before != '>' || Closed > 1 ? OfNode : 0;
				Closed = 0;
			}
			Closed += Character == '>' ? 1 : 0;
			Bytes += Character == '=' ? OfAttribute : 0;
			Before = Character;
		}
		return Bytes;
	}

} // namespace Strata::Core
