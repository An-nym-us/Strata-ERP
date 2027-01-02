// Takes the notes out of a picture (PictureNotes.h). Each kind of file is a row of parts that say what they are and how long:
// the parts named here are kept, and any other is left out, so that a kind of note nobody has thought of stays behind too.
// The points themselves are copied and never unpacked.
#include "records/PictureNotes.h"
#include "basics/Text.h"
#include "basics/Values.h"

#include <miniz.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Strata::Core
{

	namespace
	{
		using std::string_view_literals::operator""sv;

		constexpr uint32_t AsItLies = 1; // the turn of a picture that is shown as its points are

		// A number as `Size` bytes, the largest first.
		std::string BytesOfNumber(size_t Number, size_t Size)
		{
			std::string Out;
			for (size_t Left = Size; Left > 0; --Left)
			{
				Out += NumberCutTo<char>(Number >> (8 * (Left - 1)));
			}
			return Out;
		}

		std::string Turned(std::string Bytes)
		{
			std::ranges::reverse(Bytes);
			return Bytes;
		}

		// How a photograph is to be turned or mirrored when it is shown, 1 to 8, as its Exif notes say it: a camera held upright
		// writes the points as they came and notes the rest here.
		uint32_t TurnIn(std::string_view Notes)
		{
			constexpr size_t EntrySize = 12;
			constexpr uint32_t TurnEntry = 0x0112;
			if (Notes.starts_with("Exif\0\0"sv))
			{
				Notes.remove_prefix(6);
			}
			const auto Read = [&](size_t At, size_t Size)
			{
				if (At + Size > Notes.size())
				{
					return uint32_t{0};
				}
				const std::string Bytes(Notes.substr(At, Size));
				return NumberAt(Notes.starts_with("II") ? Turned(Bytes) : Bytes, 0, Size);
			};
			const size_t First = static_cast<size_t>(Read(4, 4)) + 2;
			const size_t End = First + (Read(First - 2, 2) * EntrySize);
			for (size_t At = First; At < End && At + EntrySize <= Notes.size(); At += EntrySize)
			{
				if (Read(At, 2) == TurnEntry)
				{
					const uint32_t Turn = Read(At + 8, 2);
					return Turn >= 1 && Turn <= 8 ? Turn : AsItLies;
				}
			}
			return AsItLies;
		}

		// Exif notes that say nothing but how the picture is turned.
		std::string NotesOfTurn(uint32_t Turn)
		{
			return std::string("MM\0*\0\0\0\x08\0\x01\x01\x12\0\x03\0\0\0\x01"sv) + BytesOfNumber(Turn, 2) + std::string(6, '\0');
		}

		// Where the next mark of a JPEG begins, from a place on: 0xFF and a byte that says what follows. Among the points a 0xFF
		// of their own is followed by 0, and the pauses between them (0xD0 to 0xD7) are points as well.
		size_t NextMark(std::string_view In, size_t From)
		{
			for (size_t At = In.find('\xff', From); At != std::string_view::npos && At + 1 < In.size(); At = In.find('\xff', At + 1))
			{
				const uint32_t Kind = NumberAt(In, At + 1, 1);
				if (Kind != 0 && Kind != 0xFF && (Kind < 0xD0 || Kind > 0xD7))
				{
					return At;
				}
			}
			return In.size();
		}

		// What is kept of one part of a JPEG, its mark and its length included.
		std::string KeptOfPart(std::string_view Part, uint32_t& Turn)
		{
			const uint32_t Kind = NumberAt(Part, 1, 1);
			const std::string_view Held = Part.substr(4);
			const bool bDraws = (Kind >= 0xC0 && Kind <= 0xCF) || (Kind >= 0xDA && Kind <= 0xDF);
			if (bDraws || (Kind == 0xE2 && Held.starts_with("ICC_PROFILE\0"sv)))
			{
				return std::string(Part);
			}
			if (Kind == 0xE0 && Held.starts_with("JFIF\0"sv) && Held.size() >= 14)
			{ // without the smaller picture that may stand in it
				return std::string("\xff\xe0\0\x10"sv).append(Held.substr(0, 12)).append(2, '\0');
			}
			if (Kind == 0xEE && Held.starts_with("Adobe") && Held.size() >= 12)
			{ // which colors its numbers stand for
				return std::string("\xff\xee\0\x0e"sv).append(Held.substr(0, 12));
			}
			if (Kind == 0xE1 && Held.starts_with("Exif\0\0"sv) && Turn == AsItLies)
			{
				Turn = TurnIn(Held);
				if (Turn != AsItLies)
				{
					const std::string Notes = std::string("Exif\0\0"sv) + NotesOfTurn(Turn);
					return "\xff\xe1" + BytesOfNumber(Notes.size() + 2, 2) + Notes;
				}
			}
			return {};
		}

		std::string JpegWithoutNotes(std::string_view In)
		{
			std::string Out(In.substr(0, 2));
			uint32_t Turn = AsItLies;
			bool bPoints = false; // what stands before the next mark is points; anywhere else it belongs to nothing
			size_t At = 2;
			while (At < In.size())
			{
				const size_t Mark = NextMark(In, At);
				if (bPoints)
				{
					Out.append(In.substr(At, Mark - At));
				}
				if (In.substr(Mark, 2) == "\xff\xd9")
				{
					Out.append("\xff\xd9");
					break;
				}
				if (Mark + 4 > In.size())
				{
					break;
				}
				const size_t Size = 2 + static_cast<size_t>(NumberAt(In, Mark + 2, 2)); // it counts itself, not the two bytes before it
				const std::string_view Part = In.substr(Mark, Size);
				if (Part.size() < 4 || Part.size() != Size)
				{
					break;
				}
				Out.append(KeptOfPart(Part, Turn));
				bPoints = Part.at(1) == '\xda';
				At = Mark + Part.size();
			}
			return Out;
		}

		std::string PngWithoutNotes(std::string_view In)
		{
			static constexpr auto Kept = FixedSet<std::string_view>({"IHDR", "PLTE", "IDAT", "IEND", "tRNS", "cHRM", "gAMA", "iCCP", "sBIT", "sRGB", "bKGD", "pHYs", "cICP", "mDCV", "cLLI", "acTL", "fcTL", "fdAT"});
			constexpr size_t AroundPart = 12; // its length, its name and its sum
			size_t At = 8;
			std::string Out(In.substr(0, At));
			std::string_view Name;
			while (At + AroundPart <= In.size() && Name != "IEND")
			{
				const size_t Size = AroundPart + NumberAt(In, At, 4);
				const std::string_view Part = In.substr(At, Size);
				if (Part.size() != Size)
				{
					break;
				}
				Name = Part.substr(4, 4);
				const uint32_t Turn = Name == "eXIf" ? TurnIn(Part.substr(8, Size - AroundPart)) : AsItLies;
				if (Turn != AsItLies)
				{
					const std::string Notes = "eXIf" + NotesOfTurn(Turn);
					const std::string Sum = BytesOfNumber(mz_crc32(MZ_CRC32_INIT, Detail::BytesOf(Notes).data(), Notes.size()), 4);
					Out.append(BytesOfNumber(Notes.size() - 4, 4)).append(Notes).append(Sum);
				}
				else if (Kept.contains(Name))
				{
					Out.append(Part);
				}
				At += Size;
			}
			return Out;
		}

		// One part of a WebP: its name, its length with the smallest byte first, and a 0 behind it where the length is odd.
		std::string WebpPart(std::string_view Name, std::string_view Held)
		{
			return std::string(Name).append(Turned(BytesOfNumber(Held.size(), 4))).append(Held).append(Held.size() % 2, '\0');
		}

		// The parts of a WebP that are kept, or those of one of its frames (`bFrame`), which are parts again.
		std::string WebpParts(std::string_view In, bool bFrame, uint32_t& Turn)
		{
			static constexpr auto Kept = FixedSet<std::string_view>({"VP8 ", "VP8L", "ALPH", "ICCP", "ANIM"});
			constexpr size_t FrameHead = 16; // where a frame stands and how long
			std::string Out;
			for (size_t At = 0; At + 8 <= In.size();)
			{
				const std::string_view Name = In.substr(At, 4);
				const size_t Size = NumberAt(Turned(std::string(In.substr(At + 4, 4))), 0, 4);
				const std::string_view Held = In.substr(At + 8, Size);
				if (Held.size() != Size)
				{
					break;
				}
				if (Kept.contains(Name))
				{
					Out.append(WebpPart(Name, Held));
				}
				else if (Name == "VP8X" && !bFrame && !Held.empty())
				{ // says which other parts there are: no notes (the bits 8 and 4)
					std::string Said(Held);
					Said.front() = NumberCutTo<char>(NumberAt(Said, 0, 1) & 0xF3U);
					Out.append(WebpPart(Name, Said));
				}
				else if (Name == "ANMF" && !bFrame && Size >= FrameHead)
				{
					Out.append(WebpPart(Name, std::string(Held.substr(0, FrameHead)) + WebpParts(Held.substr(FrameHead), true, Turn)));
				}
				else if (Name == "EXIF" && !bFrame)
				{
					Turn = TurnIn(Held);
				}
				At += 8 + Size + (Size % 2);
			}
			return Out;
		}

		std::string WebpWithoutNotes(std::string_view In)
		{
			constexpr size_t Head = 12;      // "RIFF", the length of the rest, "WEBP"
			constexpr size_t SaidAt = 8;     // in the first part, behind its name and length
			constexpr uint32_t HasNotes = 8; // of what VP8X says
			uint32_t Turn = AsItLies;
			std::string Parts = WebpParts(In.substr(std::min(Head, In.size())), false, Turn);
			if (Turn != AsItLies && Parts.starts_with("VP8X")) // without that part a WebP has no notes that count
			{
				Parts.at(SaidAt) = NumberCutTo<char>(NumberAt(Parts, SaidAt, 1) | HasNotes);
				Parts.append(WebpPart("EXIF", NotesOfTurn(Turn)));
			}
			return "RIFF" + Turned(BytesOfNumber(Parts.size() + 4, 4)) + "WEBP" + Parts;
		}

		// How long a GIF's table of colors is, by the byte that says so: 0 where there is none.
		constexpr size_t ColorsBehind(uint32_t Said) noexcept
		{
			return (Said & 0x80U) != 0 ? size_t{6} << (Said & 7U) : 0;
		}

		// Where the blocks that begin at a place end: each says its length, and an empty one is the last. Nothing where the file
		// ends before.
		std::optional<size_t> EndOfBlocks(std::string_view In, size_t At)
		{
			while (At < In.size())
			{
				const size_t Size = NumberAt(In, At, 1);
				At += 1 + Size;
				if (Size == 0)
				{
					return At;
				}
			}
			return std::nullopt;
		}

		// What an extension of a GIF says of showing it, without anything behind that: how long each picture stands, or how often
		// all of them are gone through. Nothing of any other.
		std::string WhatShows(std::string_view Extension)
		{
			using namespace std::string_view_literals;
			constexpr size_t StandsSize = 7, RepeatSize = 18; // up to the empty block at the end
			const std::string_view Head = Extension.substr(1, 15);
			const bool bRepeats = Head == "\xff\x0bNETSCAPE2.0\x03\x01"sv || Head == "\xff\x0b"
			                                                                         "ANIMEXTS1.0\x03\x01"sv;
			const size_t Size = bRepeats ? RepeatSize : (Head.starts_with("\xf9\x04"sv) ? StandsSize : 0);
			return Size == 0 || Extension.size() <= Size ? std::string() : std::string(Extension.substr(0, Size)) + '\0';
		}

		std::string GifWithoutNotes(std::string_view In)
		{
			constexpr size_t Head = 13, PictureHead = 10; // the byte about the colors is the 11th of the one, the last of the other
			size_t At = In.size() < Head ? In.size() : Head + ColorsBehind(NumberAt(In, 10, 1));
			std::string Out(In.substr(0, At));
			while (At < In.size())
			{
				const char Kind = In.at(At);
				if (Kind == '\x2c' && At + PictureHead < In.size())
				{ // one whose end is missing is shown as far as it goes
					const size_t Points = At + PictureHead + ColorsBehind(NumberAt(In, At + PictureHead - 1, 1)) + 1;
					const size_t End = EndOfBlocks(In, Points).value_or(In.size());
					Out.append(In.substr(At, End - At));
					At = End;
				}
				else if (const std::optional<size_t> End = EndOfBlocks(In, At + 2); Kind == '\x21' && End)
				{
					const std::string_view Extension = In.substr(At, *End - At);
					Out.append(WhatShows(Extension));
					At = *End;
				}
				else
				{
					Out.append(Kind == '\x3b' ? 1 : 0, Kind); // its end, or nothing a GIF has
					break;
				}
			}
			return Out;
		}
	} // namespace

	std::string WithoutNotes(std::string_view Picture)
	{
		if (Picture.starts_with("\xff\xd8\xff"))
		{
			return JpegWithoutNotes(Picture);
		}
		if (Picture.starts_with("\x89PNG\r\n\x1a\n"))
		{
			return PngWithoutNotes(Picture);
		}
		if (Picture.starts_with("RIFF") && Picture.substr(std::min<size_t>(8, Picture.size()), 4) == "WEBP")
		{
			return WebpWithoutNotes(Picture);
		}
		if (Picture.starts_with("GIF87a") || Picture.starts_with("GIF89a"))
		{
			return GifWithoutNotes(Picture);
		}
		return std::string(Picture);
	}

} // namespace Strata::Core
