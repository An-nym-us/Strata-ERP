// Which points of a QR code are dark for a text, and drawing them (SquareCode.h).
#include "documents/SquareCode.h"
#include "Strata/Sdk.h"
#include "documents/Paper.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Documents
{

	namespace
	{

		using FBytes = std::vector<uint8_t>;

		constexpr size_t MostBytes = 600;
		constexpr uint32_t WhiteAround = 4;    // points of the code on each side, as the standard asks for
		constexpr double SmallestPoint = 0.65; // 0.23 mm: office printers run smaller ones together

		// For each size there is, from 21 points a side on, 4 more each time: how many blocks its bytes are cut into, and how many bytes
		// mend each.
		struct FSquareSize
		{
			uint32_t Blocks, Mending;
		};
		constexpr std::array<FSquareSize, 19> Sizes{{{1, 10}, {1, 16}, {1, 26}, {2, 18}, {2, 24}, {4, 16}, {4, 18}, {4, 22}, {5, 22}, {5, 26}, {5, 30}, {8, 22}, {9, 22}, {9, 24}, {10, 24}, {10, 28}, {11, 28}, {13, 26}, {14, 26}}};

		constexpr uint32_t MarksAcross(uint32_t Size) noexcept
		{
			return Size < 2 ? 0 : (Size / 7) + 2;
		}

		// Bytes a code of this size has in all: its points without those that are the same in each.
		constexpr uint32_t BytesOfSize(uint32_t Size) noexcept
		{
			const uint32_t Marks = MarksAcross(Size);
			const uint32_t Points = (((16 * Size) + 128) * Size) + 64;
			return (Points - (Marks > 0 ? (((25 * Marks) - 10) * Marks) - 55 : 0) - (Size >= 7 ? 36 : 0)) / 8;
		}
		constexpr uint32_t RoomOfSize(uint32_t Size)
		{
			const FSquareSize& Of = Sizes.at(Size - 1);
			return BytesOfSize(Size) - (Of.Blocks * Of.Mending);
		}

		// Multiplying in the numbers of eight bits the standard counts with.
		constexpr uint32_t Times(uint32_t Left, uint32_t Right) noexcept
		{
			uint32_t Out = 0;
			for (uint32_t Bit = 8; Bit > 0; --Bit)
			{
				Out = (Out << 1U) ^ ((Out >> 7U) * 0x11DU);
				Out ^= (Right >> (Bit - 1) & 1U) * Left;
			}
			return Out;
		}

		// The bytes that mend others (Reed and Solomon's way): what is left of them, divided by the product of (x - 2^n).
		FBytes MendingOf(const FBytes& Data, uint32_t Count)
		{
			FBytes Divisor(Count, 0);
			Divisor.back() = 1;
			uint32_t Root = 1;
			for (uint32_t Power = 0; Power < Count; ++Power)
			{
				for (size_t At = 0; At < Count; ++At)
				{
					const uint32_t Next = At + 1 < Count ? Divisor.at(At + 1) : 0U;
					Divisor.at(At) = NumberCutTo<uint8_t>(Times(Divisor.at(At), Root) ^ Next);
				}
				Root = Times(Root, 2);
			}
			FBytes Left(Count, 0);
			for (const uint8_t Byte : Data)
			{
				const uint32_t Factor = static_cast<uint32_t>(Byte) ^ Left.front();
				std::ranges::rotate(Left, Left.begin() + 1);
				Left.back() = 0;
				for (size_t At = 0; At < Count; ++At)
				{
					Left.at(At) = NumberCutTo<uint8_t>(Left.at(At) ^ Times(Divisor.at(At), Factor));
				}
			}
			return Left;
		}

		// The text's bytes behind the sign for "bytes" and how many there are, filled up to the size.
		FBytes PackedText(std::string_view Text, uint32_t Size)
		{
			const auto Length = NumberAs<uint32_t>(Text.size());
			FBytes Out;
			uint32_t Held = 4; // four bits: bytes follow
			const auto Put = [&](uint32_t Byte)
			{
				Out.push_back(NumberCutTo<uint8_t>(Held << 4U | Byte >> 4U));
				Held = Byte & 15U;
			};
			if (Size >= 10)
			{
				Put(Length >> 8U);
			}
			Put(Length & 255U);
			for (const char Letter : Text)
			{
				Put(NumberCutTo<uint8_t>(Letter));
			}
			Put(0); // the last four bits, and four that say it ends
			for (uint32_t Filler = 0xEC; Out.size() < RoomOfSize(Size); Filler ^= 0xEC ^ 0x11)
			{
				Out.push_back(NumberCutTo<uint8_t>(Filler));
			}
			return Out;
		}

		// Cut into blocks, each with what mends it, and one byte of each in turn. The last blocks are a byte longer where they do not come out even.
		FBytes InTurn(const FBytes& Data, uint32_t Size)
		{
			const FSquareSize& Of = Sizes.at(Size - 1);
			const size_t Short = Data.size() / Of.Blocks;
			const size_t Longer = Data.size() % Of.Blocks;
			std::vector<FBytes> Blocks;
			std::vector<FBytes> Mending;
			for (size_t Block = 0, At = 0; Block < Of.Blocks; ++Block)
			{
				const size_t Length = Short + (Block + Longer >= Of.Blocks ? 1 : 0);
				const auto Begin = Data.begin() + NumberAs<std::ptrdiff_t>(At);
				Blocks.emplace_back(Begin, Begin + NumberAs<std::ptrdiff_t>(Length));
				Mending.push_back(MendingOf(Blocks.back(), Of.Mending));
				At += Length;
			}
			FBytes Out;
			for (const std::vector<FBytes>& Lists : {Blocks, Mending})
			{
				for (size_t Place = 0; Place < Lists.back().size(); ++Place)
				{
					for (const FBytes& List : Lists)
					{
						if (Place < List.size())
						{
							Out.push_back(List.at(Place));
						}
					}
				}
			}
			return Out;
		}

		class FSquarePainting
		{
		public:
			explicit FSquarePainting(uint32_t InSize)
				: Size(InSize), Side((4 * InSize) + 17), Dark(static_cast<size_t>(Side) * Side, false), Fixed(static_cast<size_t>(Side) * Side, false)
			{
			}

			FSquareCode Paint(const FBytes& Bytes)
			{
				PaintMarks();
				PaintSize();
				PaintWay(0); // its points are taken, whichever way it is in the end
				PaintBytes(Bytes);
				uint32_t Best = 0;
				uint32_t Least = UINT32_MAX;
				for (uint32_t Way = 0; Way < 8; ++Way)
				{
					Turn(Way);
					PaintWay(Way);
					if (const uint32_t Trouble = TroubleOf(); Trouble < Least)
					{ // untested: whichever way it is turned a scanner reads it; the least troublesome is read sooner
						Best = Way;
						Least = Trouble;
					}
					Turn(Way); // back again
				}
				Turn(Best);
				PaintWay(Best);
				return {.Side = Side, .Dark = std::move(Dark)};
			}

		private:
			uint32_t Size, Side;
			std::vector<bool> Dark, Fixed;

			[[nodiscard]] size_t PlaceOf(uint32_t Column, uint32_t Row) const noexcept
			{
				return (static_cast<size_t>(Row) * Side) + Column;
			}
			void Fix(uint32_t Column, uint32_t Row, bool bDark)
			{
				Dark.at(PlaceOf(Column, Row)) = bDark;
				Fixed.at(PlaceOf(Column, Row)) = true;
			}

			// Squares within squares around a middle: which of them are light, counted from it.
			void PaintSquares(uint32_t Column, uint32_t Row, uint32_t Reach, uint32_t Light)
			{
				const auto Apart = [](uint32_t One, uint32_t Other) noexcept
				{ return std::max(One, Other) - std::min(One, Other); };
				for (uint32_t Down = Row - std::min(Row, Reach); Down <= std::min(Row + Reach, Side - 1); ++Down)
				{
					for (uint32_t Across = Column - std::min(Column, Reach); Across <= std::min(Column + Reach, Side - 1); ++Across)
					{
						const uint32_t Distance = std::max(Apart(Down, Row), Apart(Across, Column));
						Fix(Across, Down, Distance != Light && Distance != 4);
					}
				}
			}

			// What a scanner finds the code by: the dotted lines, the three large marks at the corners, the small ones between.
			void PaintMarks()
			{
				for (uint32_t At = 0; At < Side; ++At)
				{
					Fix(6, At, At % 2 == 0);
					Fix(At, 6, At % 2 == 0);
				}
				for (const auto& [Column, Row] : {std::pair(3U, 3U), std::pair(Side - 4, 3U), std::pair(3U, Side - 4)})
				{
					PaintSquares(Column, Row, 4, 2);
				}
				const uint32_t Marks = MarksAcross(Size);
				const uint32_t Between = Marks == 0 ? 0 : ((Size * 4) + (Marks * 2) + 1) / ((Marks * 2) - 2) * 2;
				const auto PlaceAt = [&](uint32_t Mark) noexcept
				{ return Mark == 0 ? 6 : Side - 7 - ((Marks - 1 - Mark) * Between); };
				for (uint32_t Down = 0; Down < Marks; ++Down)
				{
					for (uint32_t Across = 0; Across < Marks; ++Across)
					{
						const bool bCorner = (Down == 0 && Across == 0) || (Down == 0 && Across + 1 == Marks) || (Across == 0 && Down + 1 == Marks);
						if (!bCorner)
						{
							PaintSquares(PlaceAt(Across), PlaceAt(Down), 2, 1);
						}
					}
				}
			}

			// A number with what mends it: `Bits` more of them, what is left after dividing.
			static uint32_t Mended(uint32_t Number, uint32_t Bits, uint32_t Divisor) noexcept
			{
				uint32_t Left = Number;
				for (uint32_t Bit = 0; Bit < Bits; ++Bit)
				{
					Left = (Left << 1U) ^ ((Left >> (Bits - 1)) * Divisor);
				}
				return Number << Bits | Left;
			}

			// The larger ones say how large they are.
			void PaintSize()
			{
				const uint32_t Said = Size >= 7 ? Mended(Size, 12, 0x1F25) : 0;
				for (uint32_t Bit = 0; Bit < (Size >= 7 ? 18U : 0U); ++Bit)
				{
					const bool bDark = (Said >> Bit & 1U) != 0;
					Fix(Side - 11 + (Bit % 3), Bit / 3, bDark);
					Fix(Bit / 3, Side - 11 + (Bit % 3), bDark);
				}
			}

			// Which way its points are turned, twice.
			void PaintWay(uint32_t Way)
			{
				const uint32_t Said = Mended(Way, 10, 0x537) ^ 0x5412U; // level M is 0
				for (uint32_t Bit = 0; Bit < 15; ++Bit)
				{
					const bool bDark = (Said >> Bit & 1U) != 0;
					const uint32_t Along = Bit < 6 ? Bit : Bit + 1; // over the dotted line
					Bit < 8 ? Fix(8, Along, bDark) : Fix(Bit == 8 ? 7 : 14 - Bit, 8, bDark);
					Bit < 8 ? Fix(Side - 1 - Bit, 8, bDark) : Fix(8, Side - 15 + Bit, bDark);
				}
				Fix(8, Side - 8, true);
			}

			// The bytes, two columns at a time, up and down from the right.
			void PaintBytes(const FBytes& Bytes)
			{
				size_t Bit = 0;
				bool bUp = true;
				for (uint32_t Right = Side - 1; Right < Side; Right -= Right == 8 ? 3 : 2) // below 0 it is past the side; the dotted line is stepped over
				{
					for (uint32_t Step = 0; Step < Side; ++Step)
					{
						for (const uint32_t Column : {Right, Right - 1})
						{
							const uint32_t Row = bUp ? Side - 1 - Step : Step;
							if (!Fixed.at(PlaceOf(Column, Row)) && Bit < Bytes.size() * 8)
							{
								Dark.at(PlaceOf(Column, Row)) = (Bytes.at(Bit / 8) >> (7 - (Bit % 8)) & 1) != 0;
								++Bit;
							}
						}
					}
					bUp = !bUp;
				}
			}

			static bool IsTurned(uint32_t Way, uint32_t Column, uint32_t Row) noexcept
			{
				const uint32_t Product = Column * Row;
				switch (Way)
				{
					case 0:
						return (Column + Row) % 2 == 0;
					case 1:
						return Row % 2 == 0;
					case 2:
						return Column % 3 == 0;
					case 3:
						return (Column + Row) % 3 == 0;
					case 4:
						return ((Column / 3) + (Row / 2)) % 2 == 0;
					case 5:
						return (Product % 2) + (Product % 3) == 0;
					case 6:
						return ((Product % 2) + (Product % 3)) % 2 == 0;
					default:
						return (((Column + Row) % 2) + (Product % 3)) % 2 == 0;
				}
			}
			void Turn(uint32_t Way)
			{
				for (uint32_t Row = 0; Row < Side; ++Row)
				{
					for (uint32_t Column = 0; Column < Side; ++Column)
					{
						const size_t Place = PlaceOf(Column, Row);
						Dark.at(Place) = Dark.at(Place) != (!Fixed.at(Place) && IsTurned(Way, Column, Row));
					}
				}
			}

			// What makes a code hard to read, as the standard counts it.
			// untested: it only chooses among codes that all are read
			[[nodiscard]] uint32_t TroubleOf() const
			{
				uint32_t Out = 0;
				uint32_t DarkPoints = 0;
				for (uint32_t Row = 0; Row < Side; ++Row)
				{
					Out += TroubleAlong(Row, false) + TroubleAlong(Row, true);
					for (uint32_t Column = 0; Column < Side; ++Column)
					{
						const bool bDark = Dark.at(PlaceOf(Column, Row));
						DarkPoints += bDark ? 1 : 0;
						const bool bSquare = Row > 0 && Column > 0 && bDark == Dark.at(PlaceOf(Column - 1, Row)) && bDark == Dark.at(PlaceOf(Column, Row - 1)) && bDark == Dark.at(PlaceOf(Column - 1, Row - 1));
						Out += bSquare ? 3 : 0;
					}
				}
				const uint32_t Share = DarkPoints * 20 / (Side * Side); // in twentieths: 10 is half of them
				return Out + (10 * (std::max(Share, 10U) - std::min(Share, 10U)));
			}
			// Long lines of one colour, and what looks like the mark of a corner.
			// untested: as above
			[[nodiscard]] uint32_t TroubleAlong(uint32_t Line, bool bDown) const
			{
				uint32_t Out = 0;
				uint32_t Same = 0;
				uint32_t Last = 0; // the points before, a bit each
				for (uint32_t At = 0; At < Side; ++At)
				{
					const bool bDark = Dark.at(bDown ? PlaceOf(Line, At) : PlaceOf(At, Line));
					Same = At > 0 && bDark == ((Last & 1U) != 0) ? Same + 1 : 1;
					Out += Same == 5 ? 3U : (Same > 5 ? 1U : 0U);
					Last = ((Last << 1U) | (bDark ? 1U : 0U)) & 0x7FFU;
					Out += At >= 10 && (Last == 0x5D0 || Last == 0x05D) ? 40 : 0;
				}
				return Out;
			}
		};

		// How wide each point of a code is on a square so wide, with the white around it.
		double PointOf(const FSquareCode& Code, double Side) noexcept
		{
			return Side / (Code.Side + (2.0 * WhiteAround));
		}

	} // namespace

	std::optional<FSquareCode> SquareCodeOf(std::string_view Text)
	{
		if (Text.empty() || Text.size() > MostBytes)
		{
			return std::nullopt;
		}
		uint32_t Size = 1;
		while (RoomOfSize(Size) < Text.size() + (Size >= 10 ? 3 : 2)) // beside the text there are its length and half a byte at each end
		{
			++Size;
		}
		return FSquarePainting(Size).Paint(InTurn(PackedText(Text, Size), Size));
	}

	bool CanDrawSquareCode(std::string_view Text, double Side)
	{
		const std::optional<FSquareCode> Code = Side > 0 ? SquareCodeOf(Text) : std::nullopt; // untested (without "Side > 0"): only spares working it out
		return Code && PointOf(*Code, Side) >= SmallestPoint;                                 // untested (>= as >): to the point, either way
	}

	bool DrawSquareCode(IPaper& Paper, std::string_view Text, double FromLeft, double FromTop, double Side)
	{
		const std::optional<FSquareCode> Code = SquareCodeOf(Text);
		if (!Code || PointOf(*Code, Side) < SmallestPoint) // untested (< as <=): to the point, either way
		{
			return false;
		}
		const double Point = PointOf(*Code, Side), Left = FromLeft + (Point * WhiteAround), Top = FromTop + (Point * WhiteAround);
		Paper.FillBox(FromLeft, FromTop, Side, Side, {.Red = 1, .Green = 1, .Blue = 1});
		for (uint32_t Row = 0; Row < Code->Side; ++Row)
		{
			for (uint32_t Column = 0; Column < Code->Side;)
			{
				uint32_t End = Column;
				while (End < Code->Side && Code->IsDark(End, Row))
				{
					++End;
				}
				if (End > Column)
				{
					Paper.FillBox(Left + (Point * Column), Top + (Point * Row), Point * (End - Column), Point, {});
				}
				Column = End + 1;
			}
		}
		return true;
	}

} // namespace Strata::Documents
