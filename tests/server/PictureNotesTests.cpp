// Pictures without the notes inside them (src/records/PictureNotes.h): what of each kind of file is kept, byte by byte.
#include "Harness.h"
#include "Strata/Sdk.h"
#include "records/PictureNotes.h"

#include <cstddef>
#include <string>
#include <string_view>

using namespace Strata;
using std::string_view_literals::operator""sv;

namespace
{
	std::string Number(size_t Value, size_t Size)
	{
		std::string Out;
		for (size_t Left = Size; Left > 0; --Left)
		{
			Out += NumberCutTo<char>(Value >> (8 * (Left - 1)));
		}
		return Out;
	}

	// Exif notes as a camera writes them: how the picture is turned stands behind `Entries` others.
	std::string CameraNotes(char Turn, size_t Entries = 1)
	{
		std::string Out("MM\0*\0\0\0\x08"sv);
		Out += Number(Entries + 1, 2);
		for (size_t Entry = 0; Entry < Entries; ++Entry)
		{
			Out += "\x01\x0f\0\x02\0\0\0\x04"
				   "Cam\0"sv;
		}
		Out += "\x01\x12\0\x03\0\0\0\x01\0"sv;
		Out += Turn;
		return Out + std::string("\0\0\0\0\0\0the place"sv);
	}
	// The same notes with nothing in them but the turn.
	std::string TurnAlone(char Turn)
	{
		return std::string("MM\0*\0\0\0\x08\0\x01\x01\x12\0\x03\0\0\0\x01\0"sv) + Turn + std::string(6, '\0');
	}

	std::string JpegPart(std::string_view Kind, std::string_view Held)
	{
		return std::string("\xff").append(Kind).append(Number(Held.size() + 2, 2)).append(Held);
	}
	std::string PngPart(std::string_view Name, std::string_view Held)
	{
		return Number(Held.size(), 4).append(Name).append(Held).append("sum.");
	}
	std::string WebpPart(std::string_view Name, std::string_view Held)
	{
		const std::string Size = Number(Held.size(), 4);
		return std::string(Name).append(Size.rbegin(), Size.rend()).append(Held).append(Held.size() % 2, '\0');
	}
	std::string Webp(const std::string& Parts)
	{
		return WebpPart("RIFF", "WEBP" + Parts);
	}

	void JpegTests()
	{
		Run("picture notes: a photograph keeps what draws it, its colors and its turn, and nothing it says of its place and its maker", []
		{
			const std::string Begin = "\xff\xd8";
			const std::string Exif("Exif\0\0"sv);
			const std::string Colors = JpegPart("\xe2", "ICC_PROFILE\0\1\1c"sv);
			const std::string Draws = JpegPart("\xdb", "measures") + JpegPart("\xc0", "head") + JpegPart("\xc4", "codes") + JpegPart("\xda", "scan") + std::string("ab\xff\0c\xff\xd0"
			                                                                                                                                                       "d"sv);
			const std::string Again = JpegPart("\xda", "scan") + "ef";
			const std::string End = "\xff\xd9";
			const std::string Whole = Begin + JpegPart("\xe0", "JFIF\0\1\2\0\0\1\0\1\1\1abc"sv) + JpegPart("\xe1", Exif + CameraNotes(6)) + JpegPart("\xe1", "http://ns.adobe.com/xap/1.0/ words") + Colors + JpegPart("\xe2", "MPF another") + JpegPart("\xee", "Adobe\0d\0\0\0\0\1more"sv) + JpegPart("\xfe", "home") + "stray" + Draws + JpegPart("\xfe", "between") + Again + End + "a film";
			const std::string Kept = Begin + JpegPart("\xe0", "JFIF\0\1\2\0\0\1\0\1\0\0"sv) + JpegPart("\xe1", Exif + TurnAlone(6)) + Colors + JpegPart("\xee", "Adobe\0d\0\0\0\0\1"sv) + Draws + Again + End;
			CHECK(Core::WithoutNotes(Whole) == Kept);
			CHECK(Core::WithoutNotes(Kept) == Kept);
			// Cut off among its points it is shown as far as it goes; cut off in a part, without that part.
			CHECK(Core::WithoutNotes(Begin + Draws) == Begin + Draws);
			CHECK(Core::WithoutNotes(Begin + Draws + "\xff\xfe\1\1home") == Begin + Draws);
			CHECK(Core::WithoutNotes(Begin + Draws + "\xff\xdb") == Begin + Draws);
			CHECK(Core::WithoutNotes(Begin + JpegPart("\xe0", "JFIF\0short"sv) + JpegPart("\xee", "Adobe") + End) == Begin + End);
		});
		Run("picture notes: how a photograph is turned is read whichever byte comes first, and only 2 to 8 say anything", []
		{
			const auto Photograph = [](const std::string& Notes)
			{ return "\xff\xd8" + JpegPart("\xe1", std::string("Exif\0\0"sv) + Notes) + "\xff\xd9"; };
			const auto Turned = [&](const std::string& Notes)
			{ return Core::WithoutNotes(Photograph(Notes)); };
			const std::string Plain = "\xff\xd8\xff\xd9";
			CHECK(Turned(CameraNotes(2, 0)) == Photograph(TurnAlone(2)));
			CHECK(Turned(CameraNotes(8, 40)) == Photograph(TurnAlone(8)));
			CHECK(Turned(CameraNotes(1)) == Plain);
			CHECK(Turned(CameraNotes(0)) == Plain);
			CHECK(Turned(CameraNotes(9)) == Plain);
			CHECK(Turned(std::string("II*\0\x08\0\0\0\1\0\x12\1\3\0\1\0\0\0\3\0\0\0"sv)) == Photograph(TurnAlone(3)));
			CHECK(Turned(std::string("II*\0\x08\0\0\0\1\0\x12\1\3\0\1\0\0\0\3\0\0"sv)) == Plain); // the entry is cut off
			CHECK(Turned(std::string("MM\0*\xff\xff\xff\xff\0\1"sv)) == Plain);
			CHECK(Turned("") == Plain);
		});
	}

	void OtherTests()
	{
		Run("picture notes: a PNG keeps the parts that show it, and its turn with a sum of its own", []
		{
			const std::string Begin("\x89PNG\r\n\x1a\n"sv);
			const std::string Head = PngPart("IHDR", "head") + PngPart("pHYs", "size");
			const std::string Points = PngPart("IDAT", "one") + PngPart("fdAT", "") + PngPart("IDAT", "two");
			const std::string End = PngPart("IEND", "");
			const std::string Notes = PngPart("tEXt", "Author Ann") + PngPart("iTXt", "words") + PngPart("zTXt", "words") + PngPart("tIME", "now") + PngPart("prVt", "own");
			CHECK(Core::WithoutNotes(Begin + Head + Notes + Points + PngPart("eXIf", CameraNotes(1)) + End + "behind") == Begin + Head + Points + End);
			const std::string Turned = Core::WithoutNotes(Begin + Head + PngPart("eXIf", CameraNotes(3)) + Points + End);
			CHECK(Turned == Begin + Head + Number(26, 4) + "eXIf" + TurnAlone(3) + "\x84\x5f\x64\xce" + Points + End);
			CHECK(Core::WithoutNotes(Begin + Head + Points + Number(9, 4) + "IDATshort") == Begin + Head + Points);
		});
		Run("picture notes: a WebP keeps its points, frames and turn, and says that it has no other notes", []
		{
			const std::string Colors = WebpPart("ICCP", "abc") + WebpPart("ANIM", "again.");
			const std::string Points = WebpPart("ALPH", "a") + WebpPart("VP8 ", "points") + WebpPart("VP8L", "more");
			const std::string Frame(16, 'f');
			const std::string Notes = WebpPart("XMP ", "words") + WebpPart("NOTE", "x");
			const auto Said = [](char Bits)
			{ return WebpPart("VP8X", std::string(1, Bits) + "123456789"); };
			CHECK(Core::WithoutNotes(Webp(Said('\x3e') + Colors + Points + WebpPart("ANMF", Frame + WebpPart("NOTE", "x") + Points) + WebpPart("EXIF", CameraNotes(1)) + Notes) + "behind") == Webp(Said('\x32') + Colors + Points + WebpPart("ANMF", Frame + Points)));
			CHECK(Core::WithoutNotes(Webp(Said('\x04') + Points + Notes + WebpPart("EXIF", std::string("Exif\0\0"sv) + CameraNotes(5)))) == Webp(Said('\x08') + Points + WebpPart("EXIF", TurnAlone(5))));
			CHECK(Core::WithoutNotes(Webp(Points + WebpPart("EXIF", CameraNotes(5)))) == Webp(Points)); // nobody reads notes nothing speaks of
			CHECK(Core::WithoutNotes(Webp(Points) + "VP8 \x09") == Webp(Points));
			CHECK(Core::WithoutNotes("RIFF") == "RIFF" && Core::WithoutNotes("RIFF1234WAVEfmt ") == "RIFF1234WAVEfmt ");
		});
		Run("picture notes: a GIF keeps its pictures, how long each stands and how often they are gone through", []
		{
			const std::string Head("GIF89a\1\0\1\0\x80\0\0ABCabc"sv);
			const std::string Repeats("!\xff\x0bNETSCAPE2.0\3\1\0\0\0"sv);
			const std::string Stands("!\xf9\4\0\5\0\0\0"sv);
			const std::string Picture(",\0\0\0\0\1\0\1\0\0\2\2D\1\0"sv);
			const std::string Colored(",\0\0\0\0\1\0\1\0\x81"
			                          "ABCabcDEFdef\2\2D\1\0"sv);
			const std::string Notes("!\xff\x0bXMP DataXMP\4<x/>\0!\xfe\4home\0!\xfe\2hi\2ho\0!\1\1x\0"sv);
			CHECK(Core::WithoutNotes(Head + Repeats + Notes + Stands + Picture + Notes + Colored + ";behind") == Head + Repeats + Stands + Picture + Colored + ";");
			CHECK(Core::WithoutNotes(Head + Picture + std::string(",\0\0\0\0\1\0\1\0\0\2\x09half"sv)) == Head + Picture + std::string(",\0\0\0\0\1\0\1\0\0\2\x09half"sv));
			CHECK(Core::WithoutNotes(Head + Picture + "!\xfe\x09half") == Head + Picture);
			CHECK(Core::WithoutNotes(Head + Picture + "what is this") == Head + Picture);
			CHECK(Core::WithoutNotes("GIF87a") == "GIF87a");
			// what stands behind the part that shows it goes, and what is too short to say anything goes whole
			CHECK(Core::WithoutNotes(Head + "!\xff\x0bNETSCAPE2.0\3\1" + std::string("\7\0\5\2\1\0\0\0\0"sv) + Picture) == Head + "!\xff\x0bNETSCAPE2.0\3\1" + std::string("\7\0\0"sv) + Picture);
			CHECK(Core::WithoutNotes(Head + std::string("!\xf9\4\0\5\0\0\4home\0"sv) + Picture) == Head + Stands + Picture);
			CHECK(Core::WithoutNotes(Head + std::string("!\xf9\5\0\5\0\0x\0"sv) + std::string("!\xf9\0"sv) + Picture) == Head + Picture);
			CHECK(Core::WithoutNotes(Head + std::string("!\xff\x0b"
			                                            "ANIMEXTS1.0\3\1\0\0\0"sv) +
			                         std::string("!\xff\x0bNETSCAPE2.0\0"sv) + Picture) == Head + std::string("!\xff\x0b"
			                                                                                                  "ANIMEXTS1.0\3\1\0\0\0"sv) +
			                                                                                   Picture);
		});
		Run("picture notes: a file that is no picture comes back as it is", []
		{
			for (const std::string_view Same : {""sv, "%PDF-1.7 Author Ann"sv, "\xff\xd8"sv, "\x89PNG"sv})
			{
				CHECK(Core::WithoutNotes(Same) == Same);
			}
		});
	}

	void ServerPictureNotesTestsEach()
	{
		JpegTests();
		OtherTests();
	}
} // namespace

extern const FArea ServerPictureNotesTests;
constinit const FArea ServerPictureNotesTests("picture notes", {}, ServerPictureNotesTestsEach);
