// A text as a QR code, the square one a telephone reads: its bytes as they are, with a quarter again to mend what is dirty or torn
// (level M), in the smallest square that holds them. Worked out here by the standard (ISO/IEC 18004).
#pragma once

#include "documents/Paper.h"

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace Strata::Documents
{

	struct FSquareCode
	{
		uint32_t Side = 0;        // in points of the code
		std::vector<bool> Dark{}; // row after row

		[[nodiscard]] bool IsDark(uint32_t Column, uint32_t Row) const
		{
			return Dark.at((static_cast<size_t>(Row) * Side) + Column);
		}
	};

	// Nothing for an empty text or one over 600 bytes: its points would be too small to print.
	std::optional<FSquareCode> SquareCodeOf(std::string_view Text);

	// Whether its points are large enough for a printer on a square so wide.
	bool CanDrawSquareCode(std::string_view Text, double Side);

	// Draws it black on white, with the white around it that it has to have, on a square so wide. Answers whether it did: not where its
	// points would be too small for a printer.
	bool DrawSquareCode(IPaper& Paper, std::string_view Text, double FromLeft, double FromTop, double Side);

} // namespace Strata::Documents
