// What the files that read a picture share (Picture.cpp, JpegPicture.cpp).
#pragma once

#include "documents/Paper.h"

#include <Strata/Sdk.h>

namespace Strata::Documents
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

	// A JPEG written again; nothing for one that is not sound.
	std::optional<FPicture> ReadJpeg(std::string_view Bytes);

} // namespace Strata::Documents
