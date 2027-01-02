// A picture without the notes inside it: where and when a photograph was taken, by whom, with what, words somebody wrote into
// it and smaller pictures of what it was before it was cut. For pictures that go out to people who are not logged in.
#pragma once

#include <Strata/Sdk.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace Strata::Core
{

	// A number of `Size` bytes, the largest first.
	inline uint32_t NumberAt(std::string_view Bytes, size_t At, size_t Size)
	{
		uint32_t Out = 0;
		for (size_t Index = 0; Index < Size; ++Index)
		{
			Out = Out << 8U | NumberCutTo<uint8_t>(Bytes.at(At + Index));
		}
		return Out;
	}

	// A JPEG, PNG, WebP or GIF with only the parts that draw it, its colors, its movement and how it is turned; what stands
	// behind its end goes too. A broken one ends where it breaks. Any other file comes back as it is.
	std::string WithoutNotes(std::string_view Picture);

} // namespace Strata::Core
