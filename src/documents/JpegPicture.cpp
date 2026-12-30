// A JPEG for a document (Paper.h) is not copied into the PDF but written again, part by part (477): the PDF goes to the program
// that prints on another machine, and a company's logo is whatever file somebody gave. Only the parts that draw the picture are
// written, each once every number in it is one the standard allows; what else a file carries (where a photograph was taken, a
// smaller picture, anything behind the picture's end) stays behind.
#include "documents/PictureParts.h"
#include "Strata/Sdk.h"
#include "basics/WorkMeasure.h"
#include "documents/Paper.h"

#include <algorithm>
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

		constexpr uint64_t MostPoints = 100'000'000; // whoever prints it unpacks three bytes for each
		constexpr size_t MostScans = 100;            // a picture that sharpens as it loads has about ten, and each is drawn over all of it

		constexpr uint32_t MostBlocks = 10; // of all values of a scan together, as each unit of it holds them

		// The marks that begin a part; the first three a head, each for another way the points are packed.
		constexpr uint32_t BaselineMark = 0xFFC0, ExtendedMark = 0xFFC1, ProgressiveMark = 0xFFC2;
		constexpr uint32_t CodesMark = 0xFFC4, EndMark = 0xFFD9, ScanMark = 0xFFDA, MeasuresMark = 0xFFDB, PausesMark = 0xFFDD, FileMark = 0xFFE0, AdobeMark = 0xFFEE, WordsMark = 0xFFFE;

		// Tables that points are multiplied by: each says its number and whether its 64 values take two bytes.
		bool AreMeasures(std::string_view Held)
		{
			size_t At = 0;
			while (At < Held.size())
			{
				const uint32_t Said = NumberAt(Held, At, 1);
				if (Said >> 4U > 1 || (Said & 15U) > 3)
				{
					return false;
				}
				At += 1 + (Said >> 4U == 0 ? size_t{64} : size_t{128});
			}
			return At == Held.size() && At > 0;
		}

		// Tables of codes: how many there are of each length from 1 to 16 bits, and what they stand for. More codes than their
		// length has room for lead a careless reader out of its table.
		bool AreCodes(std::string_view Held)
		{
			size_t At = 0;
			while (At + 17 <= Held.size())
			{
				const uint32_t Said = NumberAt(Held, At, 1);
				uint32_t Room = 1;
				size_t Together = 0;
				for (size_t Length = 1; Length <= 16; ++Length)
				{
					const uint32_t Codes = NumberAt(Held, At + Length, 1);
					Room *= 2;
					if (Codes > Room)
					{
						return false;
					}
					Room -= Codes;
					Together += Codes;
				}
				if (Said >> 4U > 1 || (Said & 15U) > 3 || Together > 256)
				{
					return false;
				}
				At += 17 + Together;
			}
			return At == Held.size() && At > 0;
		}

		class FJpegAgain
		{
		public:
			explicit FJpegAgain(std::string_view InBytes)
				: Bytes(InBytes)
			{
			}
			FJpegAgain(const FJpegAgain&) = delete;
			FJpegAgain& operator=(const FJpegAgain&) = delete;
			FJpegAgain(FJpegAgain&&) = delete;
			FJpegAgain& operator=(FJpegAgain&&) = delete;
			~FJpegAgain() = default;

			// review: every byte that reaches the PDF is written here. What stands between the parts, the packed points, is passed on
			// as it is up to the next mark: it is not unpacked, for which a library would be needed
			std::optional<FPicture> Write()
			{
				size_t At = 2;
				while (At + 2 <= Bytes.size() && NumberAt(Bytes, At, 2) != EndMark) // a file cut off among its points shows those it has
				{
					if (NumberAt(Bytes, At, 2) == 0xFFFF)
					{ // any number of these may stand before a mark
						++At;
						continue;
					}
					const size_t Size = At + 4 <= Bytes.size() ? NumberAt(Bytes, At + 2, 2) : 0;
					const uint32_t Mark = NumberAt(Bytes, At, 2);
					if (Size < 2 || Size > Bytes.size() - At - 2 || !TakePart(Mark, Bytes.substr(At + 4, Size - 2)))
					{
						return std::nullopt;
					}
					At += 2 + Size;
					if (Mark == ScanMark)
					{
						At = TakePoints(At);
					}
				}
				if (Scans == 0)
				{
					return std::nullopt;
				}
				Out.Jpeg += "\xFF\xD9";
				return std::move(Out);
			}

		private:
			bool TakePart(uint32_t Mark, std::string_view Held)
			{
				switch (Mark)
				{
					case FileMark: // says how the colours are kept; the smaller picture behind it is left out
						return !Held.starts_with(std::string_view("JFIF\0", 5)) || Add(Mark, std::string_view("JFIF\0\1\1\0\0\1\0\1\0\0", 14));
					case AdobeMark: // so does this one
						return Held.size() < 12 || !Held.starts_with("Adobe") || Add(Mark, Held.substr(0, 12));
					case MeasuresMark:
						return AreMeasures(Held) && Add(Mark, Held);
					case CodesMark:
						return AreCodes(Held) && Add(Mark, Held);
					case PausesMark:
						return Held.size() == 2 && Add(Mark, Held);
					case BaselineMark:
					case ExtendedMark:
					case ProgressiveMark:
						Kind = Mark;
						return IsHead(Held) && Add(Mark, Held);
					case ScanMark:
						return IsScan(Held) && Add(Mark, Held);
					default: // what other programs keep, and words, are left out; anything else is no picture that is read here
						return Mark == WordsMark || (Mark > FileMark && Mark <= 0xFFEF);
				}
			}

			bool Add(uint32_t Mark, std::string_view Held)
			{
				const size_t Size = Held.size() + 2;
				Out.Jpeg += {NumberCutTo<char>(Mark >> 8U), NumberCutTo<char>(Mark), NumberCutTo<char>(Size >> 8U), NumberCutTo<char>(Size)};
				Out.Jpeg += Held;
				return true;
			}

			// How large it is, and which values a point has: each has a name, how often it is there, and the number of a table.
			bool IsHead(std::string_view Held)
			{
				const uint32_t Values = Held.size() >= 6 ? NumberAt(Held, 5, 1) : 0;
				if (!InHead.empty() || (Values != 1 && Values != 3 && Values != 4) || Held.size() != 6 + (size_t{3} * Values) || NumberAt(Held, 0, 1) != 8)
				{
					return false;
				}
				Out.Height = NumberAt(Held, 1, 2);
				Out.Width = NumberAt(Held, 3, 2);
				for (size_t At = 6; At < Held.size(); At += 3)
				{
					const uint32_t Across = NumberAt(Held, At + 1, 1) >> 4U;
					const uint32_t Down = NumberAt(Held, At + 1, 1) & 15U;
					if (Across < 1 || Across > 4 || Down < 1 || Down > 4 || NumberAt(Held, At + 2, 1) > 3 || std::ranges::find(InHead, Held.at(At), &FValue::Name) != InHead.end())
					{
						return false;
					}
					InHead.push_back({.Name = Held.at(At), .Blocks = Across * Down});
				}
				return Out.Width > 0 && Out.Height > 0 && static_cast<uint64_t>(Out.Width) * Out.Height <= MostPoints;
			}

			// Which of the values the points that follow are of, each once and in the order of the head, with which codes, and which of their 64 parts.
			bool IsScan(std::string_view Held)
			{
				const size_t Values = Held.empty() ? 0 : NumberAt(Held, 0, 1);
				if (Values < 1 || Values > InHead.size() || Held.size() != 4 + (2 * Values) || ++Scans > MostScans)
				{
					return false;
				}
				const uint32_t MostCodes = Kind == BaselineMark ? 1 : 3;
				auto Next = InHead.cbegin();
				uint32_t Together = 0;
				for (size_t At = 1; At < 1 + (2 * Values); At += 2)
				{
					const uint32_t Codes = NumberAt(Held, At + 1, 1);
					Next = std::ranges::find(Next, InHead.cend(), Held.at(At), &FValue::Name);
					if (Next == InHead.cend() || Codes >> 4U > MostCodes || (Codes & 15U) > MostCodes)
					{
						return false;
					}
					Together += Next->Blocks;
					++Next;
				}
				return (Values == 1 || Together <= MostBlocks) && AreParts(Values, Held.substr(1 + (2 * Values)));
			}

			// Which of the 64 parts a scan holds, and how far their numbers are shifted. Only a picture that sharpens as it loads has a choice:
			// the first part alone, of any values, or some of the others of one value, and each bit after those before it.
			[[nodiscard]] bool AreParts(size_t Values, std::string_view Held) const
			{
				const uint32_t First = NumberAt(Held, 0, 1);
				const uint32_t Last = NumberAt(Held, 1, 1);
				const uint32_t Before = NumberAt(Held, 2, 1) >> 4U;
				const uint32_t Now = NumberAt(Held, 2, 1) & 15U;
				if (Kind != ProgressiveMark)
				{
					return First == 0 && Last == 63 && Before == 0 && Now == 0;
				}
				const bool bParts = First == 0 ? Last == 0 : First <= Last && Last <= 63 && Values == 1;
				return bParts && Before <= 13 && Now <= 13 && (Before == 0 || Before == Now + 1);
			}

			// The packed points from here on, up to the next mark that is none of theirs. Gives where that is.
			size_t TakePoints(size_t From)
			{
				size_t To = From;
				while ((To = std::min(Bytes.find('\xFF', To), Bytes.size())) + 1 < Bytes.size())
				{
					const uint32_t After = NumberAt(Bytes, To + 1, 1);
					if (After != 0 && (After < 0xD0 || After > 0xD7))
					{
						break;
					}
					To += 2;
				}
				Out.Jpeg += Bytes.substr(From, To - From);
				return To;
			}

			const std::string_view Bytes;
			FPicture Out{.Width = 0, .Height = 0, .Colors = {}, .Cover = {}, .Jpeg = "\xFF\xD8"};
			// A value each point has: its name, and how many blocks of it are in a unit.
			struct FValue
			{
				char Name = 0;
				uint32_t Blocks = 0;
			};
			uint32_t Kind = 0;            // the mark of the head
			std::vector<FValue> InHead{}; // in its order
			size_t Scans = 0;
		};

	} // namespace

	std::optional<FPicture> ReadJpeg(std::string_view Bytes)
	{
		Core::FWorkMeasure::CountAnswer(2 * Bytes.size()); // it becomes no larger, but grows as it is written
		return FJpegAgain(Bytes).Write();
	}

} // namespace Strata::Documents
