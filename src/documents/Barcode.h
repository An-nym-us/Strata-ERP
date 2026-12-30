// A text as a barcode that a scanner reads: EAN for the number of a product as shops know it, Code 128 for everything else. Which bars
// it has is worked out by ZXing-C++ (third_party/zxing); here it is chosen which of the two, and drawn.
#pragma once

#include "documents/Paper.h"

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace Strata::Documents
{

	// Measured in the narrowest bar there is, which is 1 wide.
	struct FBar
	{
		uint32_t FromLeft = 0, Width = 0;
	};
	struct FBarcode
	{
		uint32_t Width = 0; // from its first bar to its last, without the white that has to be beside them
		std::vector<FBar> Bars{};
	};

	// A text of 8 or 13 digits whose last one checks the others is an EAN; any other is a Code 128. Nothing for a text no scanner could
	// give back: an empty one, one over 80 letters, or one with a letter that is not on a plain American keyboard.
	std::optional<FBarcode> BarcodeOf(std::string_view Text);

	// How wide it is at its widest, in points, with the white beside it.
	double WidthOfBars(const FBarcode& Barcode) noexcept;

	// How wide its narrowest bar is, in points, where there is so much room for all of it and the white beside it; 0 where a printer
	// would blur it.
	double BarWithin(const FBarcode& Barcode, double Room) noexcept;

	// Where a barcode may stand: from `FromLeft` on, so wide; and in it at the left end (0), in the middle (0.5) or at the right end (1).
	struct FBarcodeRoom
	{
		double FromLeft = 0, Width = 0, Place = 0;
	};
	// Draws it black on white, as wide as the room lets it. Answers how wide it is with its white, 0 where there is not room enough and
	// nothing is drawn.
	double DrawBarcode(IPaper& Paper, std::string_view Text, const FBarcodeRoom& Room, double FromTop, double Height);

} // namespace Strata::Documents
