// The stored pictures printed layouts name, read once for a whole file of documents and kept until it is written.
#pragma once

#include "Strata/Sdk.h"
#include "documents/Paper.h"

#include <map>
#include <memory>

namespace Strata::Documents
{

	class FPictureShelf
	{
	public:
		// The picture in a file of ir.attachment, as whoever prints may see it: only where they may see the field of the record it is on.
		// None where they may not, where there is no such file, and where it is no picture that can be printed.
		std::shared_ptr<const FPicture> PictureOf(const FRecordset& File);

	private:
		std::map<st_id, std::shared_ptr<const FPicture>> Read{}; // none: one that cannot be printed
	};

} // namespace Strata::Documents
