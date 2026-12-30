// Which bars a text has as a barcode, and drawing them (Barcode.h).
#include "documents/Barcode.h"
#include "Strata/Sdk.h"
#include "documents/Paper.h"

#include <BitMatrix.h>
#include <oned/ODCode128Writer.h>
#include <oned/ODEAN13Writer.h>
#include <oned/ODEAN8Writer.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace Strata::Documents
{

	namespace
	{

		constexpr size_t MostLetters = 80;
		constexpr double WhiteBeside = 10.0;                  // as many of the narrowest bar at each end: what Code 128 asks for, and more than EAN does
		constexpr double WidestBar = 1.0, NarrowestBar = 0.5; // 0.35 mm reads well at arm's length; under 0.18 mm office printers run bars together

		// The bars of the one line that was drawn, side by side.
		FBarcode BarsOf(const ZXing::BitMatrix& Drawn)
		{
			FBarcode Out{.Width = NumberAs<uint32_t>(Drawn.width())};
			for (int Place = 0; Place < Drawn.width(); ++Place)
			{
				if (!Drawn.get(Place, 0))
				{
					continue;
				}
				if (Place > 0 && Drawn.get(Place - 1, 0))
				{
					++Out.Bars.back().Width;
				}
				else
				{
					Out.Bars.push_back({.FromLeft = NumberAs<uint32_t>(Place), .Width = 1});
				}
			}
			return Out;
		}

		// The EAN of so many digits, or nothing where the last one does not check the others.
		template <class WriterType>
		std::optional<FBarcode> EanOf(const std::string& Digits)
		{
			try
			{
				return BarsOf(WriterType().setMargin(0).encode(Digits, 0, 1));
			}
			catch (const std::invalid_argument&)
			{
				return std::nullopt;
			}
		}

	} // namespace

	std::optional<FBarcode> BarcodeOf(std::string_view Text)
	{
		// The library takes four letters beyond these for control signs, and would give back another text.
		const bool bPlain = std::ranges::all_of(Text, [](char One) noexcept
		{ return One >= ' ' && One <= '~'; });
		if (Text.empty() || Text.size() > MostLetters || !bPlain)
		{
			return std::nullopt;
		}
		const std::string Letters(Text);
		const bool bDigits = std::ranges::all_of(Letters, [](char One) noexcept
		{ return One >= '0' && One <= '9'; });
		std::optional<FBarcode> Ean;
		if (bDigits && Letters.size() == 13)
		{
			Ean = EanOf<ZXing::OneD::EAN13Writer>(Letters);
		}
		else if (bDigits && Letters.size() == 8)
		{
			Ean = EanOf<ZXing::OneD::EAN8Writer>(Letters);
		}
		return Ean ? Ean : BarsOf(ZXing::OneD::Code128Writer().setMargin(0).encode(Letters, 0, 1));
	}

	double WidthOfBars(const FBarcode& Barcode) noexcept
	{
		return WidestBar * (Barcode.Width + (2 * WhiteBeside));
	}

	double BarWithin(const FBarcode& Barcode, double Room) noexcept
	{
		const double Wide = std::min(Room / (Barcode.Width + (2 * WhiteBeside)), WidestBar);
		return Wide < NarrowestBar ? 0 : Wide;
	}

	double DrawBarcode(IPaper& Paper, std::string_view Text, const FBarcodeRoom& Room, double FromTop, double Height)
	{
		const std::optional<FBarcode> Barcode = BarcodeOf(Text);
		if (!Barcode)
		{
			return 0;
		}
		const double One = BarWithin(*Barcode, Room.Width);
		if (!(One > 0))
		{
			return 0;
		}
		const double Width = One * (Barcode->Width + (2 * WhiteBeside));
		const double Begin = Room.FromLeft + ((Room.Width - Width) * Room.Place);
		Paper.FillBox(Begin, FromTop, Width, Height, {.Red = 1, .Green = 1, .Blue = 1});
		for (const FBar& Bar : Barcode->Bars)
		{
			Paper.FillBox(Begin + (One * (WhiteBeside + Bar.FromLeft)), FromTop, One * Bar.Width, Height, {});
		}
		return Width;
	}

} // namespace Strata::Documents
