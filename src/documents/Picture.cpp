// Reading a picture for a document (Paper.h). A PNG is unpacked here: every kind but the interlaced one, which hardly anything
// writes. A JPEG is written again part by part (JpegPicture.cpp).
#include "documents/PictureParts.h"
#include "Strata/Sdk.h"
#include "basics/WorkMeasure.h"
#include "documents/Paper.h"

#include <miniz.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Documents
{

	namespace
	{

		constexpr std::string_view PngBeginning = "\x89PNG\r\n\x1a\n", JpegBeginning = "\xFF\xD8";
		constexpr uint32_t MostAcross = 4096; // points on a side
		// Points across in the file: a logo is at the most half as wide as the page, so these, and its rows (RowsOfLogo), are as many as the
		// best printers put there.
		constexpr uint32_t PrintedAcross = 2000;
		// Bytes a picture unpacks to, whatever its sides: a file of a few kilobytes can say 4096 by 4096 points of 8 bytes
		// each, some 130 MB unpacked on every print (O10).
		constexpr size_t MostUnpacked = size_t{32} << 20U;

		struct FPng
		{
			uint32_t Width = 0, Height = 0, Bits = 0, Kind = 0;
			std::string_view Palette{}, PaletteCover{};
			std::string Packed{};
			uint32_t MostRows = RowsOfLogo; // that are printed of it

			[[nodiscard]] bool HasCover() const noexcept
			{
				return Kind == 4 || Kind == 6 || !PaletteCover.empty();
			}
			// Values to a point, by the kind: grey, colours, a number in the palette, and grey or colours with a cover.
			[[nodiscard]] uint32_t Values() const noexcept
			{
				switch (Kind)
				{
					case 0:
					case 3:
						return 1;
					case 4:
						return 2;
					case 2:
						return 3;
					case 6:
						return 4;
					default:
						return 0;
				}
			}
			// A picture of more points than are printed is made smaller: of so many points across and down it becomes one (608).
			[[nodiscard]] uint32_t PointsForOne() const noexcept
			{
				return std::max((Width + PrintedAcross - 1) / PrintedAcross, (Height + MostRows - 1) / MostRows);
			}
			[[nodiscard]] uint32_t Across(uint32_t ForOne) const noexcept
			{
				return (Width + ForOne - 1) / ForOne;
			}
			[[nodiscard]] uint32_t Down(uint32_t ForOne) const noexcept
			{
				return (Height + ForOne - 1) / ForOne;
			}
			[[nodiscard]] size_t RowBytes() const noexcept
			{
				return ((static_cast<size_t>(Width) * Bits * Values()) + 7) / 8;
			}
			[[nodiscard]] bool IsSound() const noexcept
			{
				const bool bBits = Bits == 8 || (Bits == 16 && Kind != 3) || ((Bits == 1 || Bits == 2 || Bits == 4) && (Kind == 0 || Kind == 3));
				return Width > 0 && Height > 0 && Width <= MostAcross && Height <= MostAcross && Values() > 0 && bBits && (Kind != 3 || Palette.size() >= 3) &&
				       (RowBytes() + 1) * Height <= MostUnpacked;
			}
		};

		// The parts of the file: what it is, its colours, and what is packed.
		std::optional<FPng> ReadParts(std::string_view Bytes)
		{
			FPng Out;
			for (size_t At = 8; At + 12 <= Bytes.size();)
			{
				const size_t Size = NumberAt(Bytes, At, 4);
				if (Size > Bytes.size() - At - 12)
				{
					return std::nullopt;
				}
				const std::string_view Name = Bytes.substr(At + 4, 4);
				const std::string_view Held = Bytes.substr(At + 8, Size);
				if (Name == "IHDR" && Size == 13)
				{
					Out.Width = NumberAt(Held, 0, 4);
					Out.Height = NumberAt(Held, 4, 4);
					Out.Bits = NumberAt(Held, 8, 1);
					Out.Kind = NumberAt(Held, 9, 1);
					if (NumberAt(Held, 12, 1) != 0)
					{
						return std::nullopt; // interlaced
					}
				}
				else if (Name == "PLTE")
				{
					Out.Palette = Held;
				}
				else if (Name == "tRNS" && Out.Kind == 3)
				{
					Out.PaletteCover = Held;
				}
				else if (Name == "IDAT")
				{
					Out.Packed += Held;
				}
				At += Size + 12;
			}
			return Out.IsSound() ? std::optional(std::move(Out)) : std::nullopt;
		}

		// Of three neighbours the one nearest to left + above - corner, as the PNG standard has it.
		uint8_t Nearest(uint8_t Left, uint8_t Above, uint8_t Corner) noexcept
		{
			const auto Apart = [](uint32_t One, uint32_t Other) noexcept
			{ return One > Other ? One - Other : Other - One; };
			const uint32_t ByLeft = Apart(Above, Corner);
			const uint32_t ByAbove = Apart(Left, Corner);
			const uint32_t ByCorner = Apart(NumberCutTo<uint32_t>(Left) + Above, 2 * NumberCutTo<uint32_t>(Corner));
			if (ByLeft <= ByAbove && ByLeft <= ByCorner)
			{
				return Left;
			}
			return ByAbove <= ByCorner ? Above : Corner;
		}

		// What a byte was foretold to be from its neighbours, the way its row says (1 to 4).
		uint32_t Foretold(size_t Way, uint8_t Left, uint8_t Above, uint8_t Corner) noexcept
		{
			switch (Way)
			{
				case 1:
					return Left;
				case 2:
					return Above;
				case 3:
					return (static_cast<uint32_t>(Left) + Above) / 2;
				default:
					return Nearest(Left, Above, Corner);
			}
		}

		// Each row says how it was foretold from its neighbours, and holds the difference: puts the values back in place.
		bool Restore(std::string& Rows, size_t RowBytes, size_t PointBytes)
		{
			const auto At = [&](size_t Index)
			{ return NumberCutTo<uint8_t>(Rows.at(Index)); };
			for (size_t Start = 0; Start < Rows.size(); Start += RowBytes + 1)
			{
				const size_t Way = NumberCutTo<uint8_t>(Rows.at(Start));
				if (Way > 4)
				{
					return false;
				}
				const size_t Bytes = Way == 0 ? 0 : RowBytes; // a row of the first kind holds its values as they are
				for (size_t Byte = 1; Byte <= Bytes; ++Byte)
				{
					const size_t Here = Start + Byte;
					const bool bLeft = Byte > PointBytes;
					const bool bAbove = Start > 0;
					const uint8_t Left = bLeft ? At(Here - PointBytes) : uint8_t{0};
					const uint8_t Above = bAbove ? At(Here - RowBytes - 1) : uint8_t{0};
					const uint8_t Corner = bLeft && bAbove ? At(Here - RowBytes - 1 - PointBytes) : uint8_t{0};
					Rows.at(Here) = NumberCutTo<char>(At(Here) + Foretold(Way, Left, Above, Corner));
				}
			}
			return true;
		}

		// Points added up: their colours, each as much as it can be seen, how much that is, and how many they are.
		struct FSum
		{
			uint32_t Red = 0, Green = 0, Blue = 0, Cover = 0, Points = 0;

			void Add(const FSum& Other) noexcept
			{
				Red += Other.Red;
				Green += Other.Green;
				Blue += Other.Blue;
				Cover += Other.Cover;
				Points += Other.Points;
			}
		};

		// Makes a picture smaller: a square of its points becomes one, with their colours in the middle. There may be sixteen million
		// points, so what is the same for all of them is worked out once.
		class FSquares
		{
		public:
			FSquares(const FPng& Of, FPicture& To)
				: Png(Of), Out(To), ForOne(Of.PointsForOne()), Values(Of.Values()), ValueBytes(Of.Bits / 8), bCover(Of.HasCover())
			{
				for (uint32_t Value = 0; Values == 1 && Value <= MostValue(); ++Value)
				{
					Looks.push_back(Of.Kind == 3 ? InPalette(Value) : Grey(Value * 255 / MostValue()));
				}
			}

			FSquares(const FSquares&) = delete;
			FSquares& operator=(const FSquares&) = delete;
			FSquares(FSquares&&) = delete;
			FSquares& operator=(FSquares&&) = delete;
			~FSquares() = default;

			void ReadRow(std::string_view Row)
			{
				Line.resize(Png.Across(ForOne));
				size_t Column = 0;
				for (FSum& Sum : Line)
				{
					for (const size_t Until = std::min<size_t>(Column + ForOne, Png.Width); Column < Until; ++Column)
					{
						AddPoint(Row, Column, Sum);
					}
				}
			}

			// The points of the rows read since the last time.
			void WriteLine()
			{
				for (const FSum& Sum : Line)
				{
					const uint32_t Seen = std::max(Sum.Cover, 1U); // nothing of what cannot be seen
					Out.Colors += NumberCutTo<char>(Sum.Red / Seen);
					Out.Colors += NumberCutTo<char>(Sum.Green / Seen);
					Out.Colors += NumberCutTo<char>(Sum.Blue / Seen);
					if (bCover)
					{
						Out.Cover += NumberCutTo<char>(Sum.Cover / Sum.Points);
					}
				}
				Line.clear();
			}

		private:
			const FPng& Png;
			FPicture& Out;
			uint32_t ForOne, Values, ValueBytes;
			bool bCover;
			std::vector<FSum> Looks{}; // what each value stands for, where a point has one
			std::vector<FSum> Line{};

			// Of a value of sixteen bits its high byte is taken.
			[[nodiscard]] uint32_t MostValue() const noexcept
			{
				return (1U << std::min(Png.Bits, 8U)) - 1;
			}
			static constexpr uint32_t ByteAt(std::string_view Bytes, size_t Index)
			{
				return NumberCutTo<uint8_t>(Bytes.at(Index));
			}
			static constexpr FSum Grey(uint32_t Value) noexcept
			{
				return {.Red = Value * 255, .Green = Value * 255, .Blue = Value * 255, .Cover = 255, .Points = 1};
			}
			[[nodiscard]] FSum InPalette(size_t Number) const
			{
				const std::string_view Color = (Number * 3) + 3 <= Png.Palette.size() ? Png.Palette.substr(Number * 3, 3) : std::string_view("\0\0\0", 3);
				const uint32_t Cover = Number < Png.PaletteCover.size() ? ByteAt(Png.PaletteCover, Number) : 255;
				return {.Red = ByteAt(Color, 0) * Cover, .Green = ByteAt(Color, 1) * Cover, .Blue = ByteAt(Color, 2) * Cover, .Cover = Cover, .Points = 1};
			}

			void AddPoint(std::string_view Row, size_t Column, FSum& Sum) const
			{
				if (Values == 1)
				{
					const size_t Bit = Column * Png.Bits;
					const uint32_t Held = ByteAt(Row, Bit / 8);
					Sum.Add(Looks.at(ValueBytes > 0 ? Held : Held >> (8 - Png.Bits - (Bit % 8)) & MostValue()));
					return;
				}
				const size_t First = Column * Values * ValueBytes;
				const size_t Next = Values >= 3 ? ValueBytes : 0; // grey is all three
				const uint32_t Cover = bCover ? ByteAt(Row, First + (static_cast<size_t>(Values - 1) * ValueBytes)) : 255;
				Sum.Red += ByteAt(Row, First) * Cover;
				Sum.Green += ByteAt(Row, First + Next) * Cover;
				Sum.Blue += ByteAt(Row, First + (2 * Next)) * Cover;
				Sum.Cover += Cover;
				++Sum.Points;
			}
		};

		// A file a stranger may have made is taken apart here; every size is checked before it is used
		std::optional<FPicture> ReadPng(std::string_view Bytes, uint32_t MostRows)
		{
			Core::FWorkMeasure::FHeld Unpacking;
			Unpacking.Count(3 * Bytes.size()); // what is packed, put together from its parts: it is moved as it grows
			std::optional<FPng> Png = ReadParts(Bytes);
			if (!Png)
			{
				return std::nullopt;
			}
			Png->MostRows = MostRows;
			const size_t RowBytes = Png->RowBytes();
			Unpacking.Count((RowBytes + 1) * Png->Height); // the file may say much more than it is large
			std::string Rows((RowBytes + 1) * Png->Height, '\0');
			const size_t Unpacked = tinfl_decompress_mem_to_mem(Rows.data(), Rows.size(), Png->Packed.data(), Png->Packed.size(), TINFL_FLAG_PARSE_ZLIB_HEADER);
			if (Unpacked != Rows.size() || !Restore(Rows, RowBytes, std::max<size_t>(1, Png->Values() * Png->Bits / 8)))
			{
				return std::nullopt;
			}
			FPicture Out;
			const uint32_t ForOne = Png->PointsForOne();
			Out.Width = Png->Across(ForOne);
			Out.Height = Png->Down(ForOne);
			const size_t Points = static_cast<size_t>(Out.Width) * Out.Height;
			Core::FWorkMeasure::CountAnswer(Points * 4);
			Out.Colors.reserve(Points * 3);                  // untested: only spares moving it as it grows
			Out.Cover.reserve(Png->HasCover() ? Points : 0); // untested: as above
			FSquares Squares(*Png, Out);
			for (uint32_t Row = 1; Row <= Png->Height; ++Row)
			{
				Squares.ReadRow(std::string_view(Rows).substr((static_cast<size_t>(Row - 1) * (RowBytes + 1)) + 1, RowBytes));
				if (Row % ForOne == 0 || Row == Png->Height)
				{
					Squares.WriteLine();
				}
			}
			return Out;
		}

	} // namespace

	bool BeginsAsPicture(std::string_view Bytes) noexcept
	{
		return Bytes.starts_with(PngBeginning) || Bytes.starts_with(JpegBeginning);
	}

	std::optional<FPicture> ReadPicture(std::string_view Bytes, uint32_t MostRows)
	{
		if (Bytes.starts_with(PngBeginning))
		{
			return ReadPng(Bytes, MostRows);
		}
		return Bytes.starts_with(JpegBeginning) ? ReadJpeg(Bytes) : std::nullopt;
	}

} // namespace Strata::Documents
