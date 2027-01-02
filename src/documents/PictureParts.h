// What the files that read a picture share (Picture.cpp, JpegPicture.cpp).
#pragma once

#include "documents/Paper.h"
#include "records/PictureNotes.h"

#include <Strata/Sdk.h>

namespace Strata::Documents
{

	using Core::NumberAt;

	// A JPEG written again; nothing for one that is not sound.
	std::optional<FPicture> ReadJpeg(std::string_view Bytes);

} // namespace Strata::Documents
