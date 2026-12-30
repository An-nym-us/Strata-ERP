// What printed documents are drawn on and with (src/documents): where words break, each look of a document as the list of
// what is drawn, the PDF file itself, and the pictures that go into it.
#include "Strata/Sdk.h"
#include "Harness.h"
#include "basics/HeldMemory.h"
#include "basics/MemoryLimits.h"
#include "documents/Paper.h"
#include "worlds/Pictures.h"
#include "worlds/SmallMemory.h"

#include <basics/WorkMeasure.h>
#include <documents/Barcode.h>
#include <documents/Document.h>
#include <documents/Labels.h>

#include <miniz.h>
#include <pugixml.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <initializer_list>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata::Documents;
using Strata::NumberAs;
using Strata::NumberCutTo;
using Strata::Core::FWorkMeasure;

namespace
{

	// Paper that writes down what is asked of it, a line each. Every letter is half as wide as it is high.
	struct FNotedPaper final : IPaper
	{
		FNotedPaper(const FNotedPaper&) = delete;
		FNotedPaper& operator=(const FNotedPaper&) = delete;
		FNotedPaper(FNotedPaper&&) = delete;
		FNotedPaper& operator=(FNotedPaper&&) = delete;
		~FNotedPaper() override = default;
		std::string Notes{};
		size_t Count = 0, Here = 0, Measured = 0; // how many bytes it was asked the width of
		std::string Longest{};                    // of the texts written on it

		FNotedPaper(double InWidth, double InHeight) noexcept
		{
			Width = InWidth;
			Height = InHeight;
		}
		void SetLetters(ELetters /*Letters*/) noexcept override
		{
		}
		void AddPage() noexcept override
		{
			Here = Count++;
		}
		[[nodiscard]] size_t Pages() const noexcept override
		{
			return Count;
		}
		void GoToPage(size_t Page) noexcept override
		{
			Here = Page;
		}
		double WidthOf(std::string_view Text, const FTextStyle& Style) override
		{
			Measured += Text.size();
			return Style.Size / 2 * static_cast<double>(std::ranges::count_if(Text, [](char One) noexcept
			{ return (NumberCutTo<unsigned char>(One) & 0xC0U) != 0x80U; }));
		}
		void Write(std::string_view Text, double X, double Y, const FTextStyle& Style) override
		{
			Longest = Text.size() > Longest.size() ? std::string(Text) : Longest;
			Note("write", {X, Y, Style.Size}, Style.Color, (Style.bBold ? "bold \"" : "\"") + std::string(Text) + "\"");
		}
		void FillBox(double X, double Y, double BoxWidth, double BoxHeight, const FColor& Color) override
		{
			Note("fill", {X, Y, BoxWidth, BoxHeight}, Color, "");
		}
		void DrawLine(double X, double Y, double ToX, double ToY, double Thick, const FColor& Color) override
		{
			Note("line", {X, Y, ToX, ToY, Thick}, Color, "");
		}
		void DrawPicture(const FPicture& /*Picture*/, double X, double Y, double BoxWidth, double BoxHeight) override
		{
			Note("picture", {X, Y, BoxWidth, BoxHeight}, {}, "");
		}

	private:
		void Note(const char* What, std::initializer_list<double> Numbers, const FColor& Color, const std::string& Words)
		{
			Notes += "page " + std::to_string(Here + 1) + " " + What;
			for (const double Number : Numbers)
			{
				Notes += std::format(" {:.1f}", Number);
			}
			Notes += std::format(" #{:02x}{:02x}{:02x} {}\n", std::lround(Color.Red * 255), std::lround(Color.Green * 255), std::lround(Color.Blue * 255), Words);
		}
	};

	FDocument Quotation(size_t Rows)
	{
		FDocument Out;
		Out.Title = "Quotation S1";
		Out.Addressee = {"Bob Builder", "8 Long Street", "Paris"};
		FPart const Facts{.Kind = FPart::EKind::Facts, .Heading = {}, .Text = {}, .Facts = {{.Label = "Date", .Value = "1 May"}, {.Label = "Until", .Value = "2 May"}, {.Label = "By", .Value = "Ada"}, {.Label = "Way", .Value = "a ship that goes around the cape and comes back"}, {.Label = "Fifth", .Value = "below"}}, .Columns = {}, .Rows = {}};
		FPart Table{.Kind = FPart::EKind::Table, .Heading = {}, .Text = {}, .Facts = {}, .Columns = {{.Label = "What", .bRight = false}, {.Label = "Price", .bRight = true}}, .Rows = {}};
		for (size_t Row = 0; Row < Rows; ++Row)
		{
			Table.Rows.push_back({"Row " + std::to_string(Row), std::to_string(Row * 1000) + ".00"});
		}
		Out.Parts = {Facts, Table, {.Kind = FPart::EKind::Totals, .Heading = {}, .Text = {}, .Facts = {{.Label = "Extra", .Value = "5.00"}, {.Label = "Total", .Value = "105.00"}}, .Columns = {}, .Rows = {}}, {.Kind = FPart::EKind::Words, .Heading = "Terms", .Text = "Half now,\nhalf later.", .Facts = {}, .Columns = {}, .Rows = {}}, {.Kind = FPart::EKind::Words, .Heading = "", .Text = "Thank you.", .Facts = {}, .Columns = {}, .Rows = {}}};
		return Out;
	}

	FSender Sender()
	{
		return {.Name = "Northwind", .Tagline = "Boats since 1904", .Lines = {"12 Harbour Road", "Portland, OR 97201"}, .Footer = "Bank of Portland\nAccount 12\nnever seen", .Logo = std::nullopt};
	}

	std::string Drawn(const FDocument& Document, const FSender& From, const FLook& Look, double Width = 400, double Height = 420)
	{
		FNotedPaper Paper(Width, Height);
		Draw(Paper, Document, From, Look, "Page {0} / {1}");
		return Paper.Notes;
	}

	size_t CountOf(const std::string& Text, const std::string& Part) noexcept
	{
		size_t Out = 0;
		for (size_t At = Text.find(Part); At != std::string::npos; At = Text.find(Part, At + Part.size()))
		{
			++Out;
		}
		return Out;
	}

	// ---- files of pictures, written by hand ----

	std::string Chunk(const std::string& Name, const std::string& Held)
	{
		return Number(NumberAs<uint32_t>(Held.size()), 4) + Name + Held + "sum.";
	}

	struct FPngParts
	{
		uint32_t Width = 1, Height = 1, Bits = 8, Kind = 0;
		std::string Rows, Palette, Cover; // the rows with the byte in front of each that says how it was foretold
		char Interlaced = 0;
	};

	std::string Png(const FPngParts& Of)
	{
		constexpr uint32_t Flags = uint32_t{TDEFL_WRITE_ZLIB_HEADER} | 128U; // 128: how many earlier places it compares with
		size_t Size = 0;
		void* const Packed = tdefl_compress_mem_to_heap(Of.Rows.data(), Of.Rows.size(), &Size, NumberAs<int>(Flags));
		const std::string Held(static_cast<const char*>(Packed), Size);
		mz_free(Packed);
		return "\x89PNG\r\n\x1a\n" + Chunk("IHDR", Number(Of.Width, 4) + Number(Of.Height, 4) + Number(Of.Bits, 1) + Number(Of.Kind, 1) + std::string(2, '\0') + Of.Interlaced) +
		       (Of.Palette.empty() ? "" : Chunk("PLTE", Of.Palette)) + (Of.Cover.empty() ? "" : Chunk("tRNS", Of.Cover)) + Chunk("IDAT", Held.substr(0, 5)) + Chunk("IDAT", Held.substr(5)) + Chunk("IEND", "");
	}

	// Bytes as numbers between spaces; "broken" for what could not be read.
	std::string Numbers(const std::string& Bytes)
	{
		std::string Out;
		for (const char One : Bytes)
		{
			Out += (Out.empty() ? "" : " ") + std::to_string(NumberCutTo<uint32_t>(NumberCutTo<unsigned char>(One)));
		}
		return Out;
	}
	std::string ColorsOf(const FPngParts& Of)
	{
		const std::optional<FPicture> Read = ReadPicture(Png(Of));
		return Read ? Numbers(Read->Colors) + (Read->Cover.empty() ? "" : " | " + Numbers(Read->Cover)) : "broken";
	}
	std::string Bytes(std::initializer_list<int> Values)
	{
		std::string Out;
		for (const int Value : Values)
		{
			Out += NumberCutTo<char>(Value);
		}
		return Out;
	}

	std::string Jpeg(uint32_t Mark, uint32_t Height, uint32_t Width, uint32_t Values, uint32_t Bits = 8)
	{
		return FMadeJpeg{.Mark = Mark, .Height = Height, .Width = Width, .Values = Values, .Bits = Bits}.File();
	}

	// How large a JPEG is once it was read, or "none".
	std::string SizeOf(const std::string& File)
	{
		const std::optional<FPicture> Read = ReadPicture(File);
		CHECK(!Read || (!Read->Jpeg.empty() && Read->Colors.empty()));
		return Read ? std::to_string(Read->Width) + "x" + std::to_string(Read->Height) : "none";
	}
	// What is written of a JPEG for the PDF.
	std::string Again(const std::string& File)
	{
		const std::optional<FPicture> Read = ReadPicture(File);
		return Read ? Read->Jpeg : "none";
	}
	// Changes one part of a sound JPEG and says how large the rest makes it.
	std::string SizeWith(const std::function<void(FMadeJpeg&)>& Change)
	{
		FMadeJpeg Made;
		Change(Made);
		return SizeOf(Made.File());
	}

	void JpegTests()
	{
		Run("pictures: the size of a JPEG is read from its head", []
		{
			CHECK_EQ(SizeOf(Jpeg(0xFFC0, 300, 20, 3)), std::string("20x300"));
			CHECK_EQ(SizeOf(Jpeg(0xFFC1, 300, 20, 1)), std::string("20x300"));
			CHECK_EQ(SizeOf(Jpeg(0xFFC2, 300, 20, 4)), std::string("20x300"));
			for (const std::string& Bad : {Jpeg(0xFFC3, 300, 20, 3), Jpeg(0xFFC0, 0, 20, 3), Jpeg(0xFFC0, 300, 0, 3), Jpeg(0xFFC0, 300, 20, 2), Jpeg(0xFFC0, 300, 20, 3, 12), Jpeg(0x00C0, 300, 20, 3), std::string("\xFF\xD8\xFF\xE0\0\1", 6) + std::string(20, '\xFF')})
			{
				CHECK_EQ(SizeOf(Bad), std::string("none"));
			}
			CHECK_EQ(SizeOf(Jpeg(0xFFC0, 10000, 10000, 1)), std::string("10000x10000")); // the most whoever prints it is to unpack
			CHECK_EQ(SizeOf(Jpeg(0xFFC0, 10000, 10001, 1)), std::string("none"));
		});
		Run("pictures: of a JPEG only what draws it is written, and nothing a file carries besides (477)", []
		{
			const std::string Whole = FMadeJpeg().File();
			CHECK_EQ(Again(Whole), Whole);
			FMadeJpeg Laden;
			Laden.Before = JpegPart(0xFFE0, std::string("JFIF\0\1\2\1\0\x48\0\x48\1\1abc", 17)) + JpegPart(0xFFE1, "Exif where it was taken") + JpegPart(0xFFFE, "words") + JpegPart(0xFFEF, "");
			Laden.After = "\xFF\xD9 and a whole other file";
			CHECK_EQ(Again(Laden.File()), Whole);
			const std::string Adobe = std::string("Adobe\0\x64\0\0\0\0\2", 12);
			FMadeJpeg Colored;
			Colored.Before = JpegPart(0xFFEE, Adobe + "more");
			FMadeJpeg Kept = Colored;
			Kept.Before = JpegPart(0xFFEE, Adobe);
			CHECK_EQ(Again(Colored.File()), Kept.File()); // how its colours are kept, and no more of it
			Colored.Before = JpegPart(0xFFEE, Adobe.substr(0, 11)) + JpegPart(0xFFE0, "JFXX and a smaller picture");
			Kept.Before.clear();
			CHECK_EQ(Again(Colored.File()), Kept.File());
			// Among the points: a byte of 255 is written with a zero behind it, pauses are kept, and the next mark ends them.
			FMadeJpeg Marked;
			Marked.Points = std::string("a\xFF\0b\xFF\xD0"
			                            "c\xFF\xD7",
			                            9);
			CHECK_EQ(Again(Marked.File()), Marked.File());
			Marked.Points += JpegPart(0xFFDD, std::string("\0\4", 2)) + JpegPart(0xFFDA, Marked.ScanOfAll()) + "d"; // a second scan
			CHECK_EQ(Again(Marked.File()), Marked.File());
			FMadeJpeg Filled;
			Filled.After = "\xFF\xFF\xD9"; // any number of these may stand before a mark
			CHECK_EQ(Again(Filled.File()), Whole);
			FMadeJpeg Cut;
			for (const char* End : {"", "\xFF"})
			{ // cut off among its points: it shows those it has
				Cut.After = End;
				CHECK_EQ(Again(Cut.File()), Whole);
			}
			const size_t Head = Whole.size() - 3; // the points and the end
			for (size_t Size = 0; Size < Head; ++Size)
			{
				CHECK_EQ(Again(Whole.substr(0, Size)), std::string("none"));
			}
		});
		Run("pictures: a JPEG with a number the standard has not is none", []
		{
			using FMade = FMadeJpeg;
			const std::string None = "none";
			const std::string Sound = "8x8";
			// Parts that are no picture's, or not one that is read here.
			for (const uint32_t Mark : {0x7F01U, 0xFF01U, 0xFFC8U, 0xFFCCU, 0xFFDCU, 0xFFF0U})
			{
				CHECK_EQ(SizeWith([Mark](FMade& Of)
				{ Of.Before = JpegPart(Mark, ""); }),
				         None);
			}
			const auto WithMeasures = [](const std::string& Held)
			{ return SizeWith([&](FMade& Of)
			  { Of.Measures = Held; }); };
			CHECK_EQ(WithMeasures("\x13" + std::string(128, '\1') + "\3" + std::string(64, '\1')), Sound);
			for (const std::string& Bad : {std::string(), std::string(64, '\1'), '\0' + std::string(65, '\1'), "\4" + std::string(64, '\1'), R"( )" + std::string(192, '\1'), "\x10" + std::string(64, '\1')})
			{
				CHECK_EQ(WithMeasures(Bad), None);
			}
			const auto WithCodes = [](const std::string& Held)
			{ return SizeWith([&](FMade& Of)
			  { Of.Codes = Held; }); };
			const auto Counted = [](char Kind, const std::string& Counts, size_t Symbols)
			{ return Kind + Counts + std::string(16 - Counts.size(), '\0') + std::string(Symbols, '\0'); };
			CHECK_EQ(WithCodes(Counted('\x13', "\2", 2)), Sound);
			CHECK_EQ(WithCodes(Counted('\3', std::string("\0\0\0\0\0\0\0\xFF\1", 9), 256)), Sound);
			for (const std::string& Bad : {std::string(), Counted('\0', "\1", 0), Counted('\0', "\1", 2), Counted('\0', "\3", 3), Counted('\0', "\1\3", 4), Counted('\4', "\1", 1), Counted('\x20', "\1", 1), Counted('\0', std::string("\0\0\0\0\0\0\0\xFF\2", 9), 257)})
			{
				CHECK_EQ(WithCodes(Bad), None);
			}
			CHECK_EQ(SizeWith([](FMade& Of)
			{ Of.Before = JpegPart(0xFFDD, "abc"); }),
			         None);
			CHECK_EQ(SizeWith([](FMade& Of)
			{ Of.Before = JpegPart(Of.Mark, Of.Head()); }),
			         None); // two heads
			// A value's name twice, as if it were there more often than a program has room for, or by a table that is not there.
			const std::string Head = std::string("\x08\0\x08\0\x08\1\1", 7);
			for (const auto& [Often, Table, Said] : std::vector<std::tuple<char, char, std::string>>{{'\x44', '\3', Sound}, {'\x01', '\0', None}, {'\x10', '\0', None}, {'\x51', '\0', None}, {'\x15', '\0', None}, {'\x11', '\4', None}})
			{
				const std::string File = "\xFF\xD8" + JpegPart(0xFFC0, Head + Often + Table) + JpegPart(0xFFDA, std::string("\1\1\0\0\x3F\0", 6)) + "a";
				CHECK_EQ(SizeOf(File), Said);
			}
			CHECK_EQ(SizeOf("\xFF\xD8" + JpegPart(0xFFC0, std::string("\x08\0\x08\0\x08\3\1\x11\0\1\x11\0\3\x11\0", 15)) + JpegPart(0xFFDA, std::string("\1\1\0\0\x3F\0", 6)) + "a"), None);
		});
		Run("pictures: a JPEG's points are of values it has, a hundred times at the most", []
		{
			const auto WithScan = [](const std::string& Held)
			{ return SizeWith([&](FMadeJpeg& Of)
			  { Of.Scan = Held; }); };
			CHECK_EQ(WithScan(std::string("\1\3\x11\0\x3F\0", 6)), std::string("8x8"));
			CHECK_EQ(WithScan(std::string("\2\1\0\3\0\0\x3F\0", 8)), std::string("8x8"));
			for (const std::string& Bad : {std::string("\0\0\x3F\0", 4), std::string("\1\4\0\0\x3F\0", 6), std::string("\1\1\x40\0\x3F\0", 6), std::string("\1\1\4\0\x3F\0", 6), std::string("\1\1\0\6\5\0", 6), std::string("\1\1\0\0\x40\0", 6), std::string("\1\1\0\0\x3F\xE0", 6), std::string("\1\1\0\0\x3F\x0E", 6), std::string("\1\1\0\0\x3F", 5), std::string("\4\1\0\2\0\3\0\1\0\0\x3F\0", 12)})
			{
				CHECK_EQ(WithScan(Bad), std::string("none"));
			}
			CHECK_EQ(SizeWith([](FMadeJpeg& Of)
			{ Of.Before = JpegPart(0xFFDA, std::string("\1\1\0\0\x3F\0", 6)); }),
			         std::string("none")); // points before the head
			// A value twice or not in the order of the head, and codes a plain picture has no table for.
			for (const std::string& Bad : {std::string("\2\3\0\1\0\0\x3F\0", 8), std::string("\2\1\0\1\0\0\x3F\0", 8), std::string("\3\1\0\2\0\1\0\0\x3F\0", 10), std::string("\1\1\x20\0\x3F\0", 6), std::string("\1\1\2\0\x3F\0", 6), std::string("\1\1\0\1\x3F\0", 6), std::string("\1\1\0\0\x3E\0", 6), std::string("\1\1\0\0\x3F\x10", 6), std::string("\1\1\0\0\x3F\1", 6)})
			{
				CHECK_EQ(WithScan(Bad), std::string("none"));
			}
			for (const int Scans : {100, 101})
			{
				CHECK_EQ(SizeWith([Scans](FMadeJpeg& Of)
				{
					for (int Scan = 1; Scan < Scans; ++Scan)
					{
						Of.Points += JpegPart(0xFFDA, Of.ScanOfAll()) + "a";
					}
				}),
				         std::string(Scans == 100 ? "8x8" : "none"));
			}
		});
		Run("pictures: a scan of a JPEG holds what the standard allows its kind, and ten blocks together at the most (903)", []
		{
			const auto Read = [](uint32_t Mark, const std::string& Held)
			{ return SizeWith([&](FMadeJpeg& Of)
			  { Of.Mark = Mark; Of.Scan = Held; }) == "8x8"; };
			// Four tables of codes where the picture is not a plain one; all 64 parts of a value unless it sharpens as it loads.
			CHECK(Read(0xFFC1, std::string("\1\1\x33\0\x3F\0", 6)));
			for (const std::string& Bad : {std::string("\1\1\x40\0\x3F\0", 6), std::string("\1\1\4\0\x3F\0", 6), std::string("\1\1\0\1\5\0", 6), std::string("\1\1\0\0\0\0", 6), std::string("\1\1\0\0\x3F\1", 6)})
			{
				CHECK(!Read(0xFFC1, Bad));
			}
			// The first part of several values or the others of one; each bit after those before it.
			for (const std::string& Sound : {std::string("\2\1\0\3\0\0\0\0", 8), std::string("\1\3\x33\5\5\xDC", 6), std::string("\1\3\0\1\x3F\x0D", 6), std::string("\1\3\0\0\0\x10", 6)})
			{
				CHECK(Read(0xFFC2, Sound));
			}
			for (const std::string& Bad : {std::string("\2\1\0\3\0\1\5\0", 8), std::string("\1\1\0\0\5\0", 6), std::string("\1\1\0\6\5\0", 6), std::string("\1\1\0\1\x40\0", 6), std::string("\1\1\0\1\5\x0E", 6), std::string("\1\1\0\1\5\xED", 6), std::string("\1\1\0\1\5\xDD", 6), std::string("\1\1\0\1\5\x31", 6)})
			{
				CHECK(!Read(0xFFC2, Bad));
			}
			// How many blocks there are counts only where values are mixed.
			const auto Often = [](const std::string& Each, const std::string& Held = "")
			{ return SizeWith([&](FMadeJpeg& Of)
			  { Of.Often = Each + '\x11'; Of.Scan = Held; }) == "8x8"; };
			CHECK(Often("\x42\x11\x11") && !Often("\x42\x12\x11") && !Often("\x42\x11\x21") && !Often("\x44\x44\x44"));
			CHECK(Often("\x44\x44\x44", std::string("\1\2\0\0\x3F\0", 6)));
		});
	}

	void PictureTests()
	{
		Run("pictures: each way a PNG foretells a row", []
		{
			const std::string Said = ColorsOf({.Width = 2, .Height = 4, .Bits = 8, .Kind = 2, .Rows = Bytes({0, 10, 20, 30, 40, 50, 60, 1, 1, 2, 3, 4, 5, 6, 2, 10, 10, 10, 10, 10, 10, 3, 1, 1, 1, 1, 1, 1}), .Palette = {}, .Cover = {}});
			CHECK_EQ(Said, std::string("10 20 30 40 50 60 1 2 3 5 7 9 11 12 13 15 17 19 6 7 7 11 13 14"));
			// The fourth way takes whichever of the left, the one above and the one above the left is nearest.
			CHECK_EQ(ColorsOf({2, 2, 8, 0, Bytes({0, 6, 11, 4, 100, 0}), {}, {}}), std::string("6 6 6 11 11 11 106 106 106 106 106 106"));
			CHECK_EQ(ColorsOf({2, 2, 8, 0, Bytes({0, 6, 11, 4, 0, 0}), {}, {}}), std::string("6 6 6 11 11 11 6 6 6 11 11 11"));
			CHECK_EQ(ColorsOf({2, 2, 8, 0, Bytes({0, 7, 13, 4, 250, 0}), {}, {}}), std::string("7 7 7 13 13 13 1 1 1 7 7 7"));
			CHECK_EQ(ColorsOf({2, 2, 8, 0, Bytes({0, 7, 13, 4, 253, 0}), {}, {}}), std::string("7 7 7 13 13 13 4 4 4 13 13 13"));  // as near above as at the corner
			CHECK_EQ(ColorsOf({2, 2, 8, 0, Bytes({0, 10, 13, 4, 250, 0}), {}, {}}), std::string("10 10 10 13 13 13 4 4 4 4 4 4")); // as near left as at the corner
			CHECK_EQ(ColorsOf({1, 1, 8, 0, Bytes({5, 1}), {}, {}}), std::string("broken"));
		});
		Run("pictures: each kind of PNG there is", []
		{
			CHECK_EQ(ColorsOf({9, 1, 1, 0, Bytes({0, 0xA0, 0x80}), {}, {}}), std::string("255 255 255 0 0 0 255 255 255 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 255 255 255"));
			CHECK_EQ(ColorsOf({3, 1, 2, 0, Bytes({0, 0x1C}), {}, {}}), std::string("0 0 0 85 85 85 255 255 255"));
			CHECK_EQ(ColorsOf({2, 1, 4, 0, Bytes({0, 0x1F}), {}, {}}), std::string("17 17 17 255 255 255"));
			CHECK_EQ(ColorsOf({2, 1, 16, 0, Bytes({0, 1, 2, 3, 4}), {}, {}}), std::string("1 1 1 3 3 3"));
			CHECK_EQ(ColorsOf({2, 1, 16, 2, Bytes({0, 1, 0, 2, 0, 3, 0, 4, 0, 5, 0, 6, 0}), {}, {}}), std::string("1 2 3 4 5 6"));
			CHECK_EQ(ColorsOf({2, 1, 8, 4, Bytes({0, 7, 100, 8, 200}), {}, {}}), std::string("7 7 7 8 8 8 | 100 200"));
			CHECK_EQ(ColorsOf({2, 1, 8, 6, Bytes({1, 7, 8, 9, 100, 1, 1, 1, 1}), {}, {}}), std::string("7 8 9 8 9 10 | 100 101"));
			CHECK_EQ(ColorsOf({2, 1, 16, 6, Bytes({1, 7, 0, 8, 0, 9, 0, 100, 0, 1, 0, 1, 0, 1, 0, 1, 0}), {}, {}}), std::string("7 8 9 8 9 10 | 100 101"));
			const std::string Palette = Bytes({1, 2, 3, 4, 5, 6});
			CHECK_EQ(ColorsOf({4, 1, 2, 3, Bytes({0, 0x1B}), Palette, {}}), std::string("1 2 3 4 5 6 0 0 0 0 0 0"));       // a number the palette has not is black
			CHECK_EQ(ColorsOf({2, 1, 8, 3, Bytes({0, 1, 0}), Palette, Bytes({50})}), std::string("4 5 6 1 2 3 | 255 50")); // and one its cover has not is there in full
			CHECK_EQ(ColorsOf({1, 1, 8, 2, Bytes({0, 1, 2, 3}), {}, Bytes({0, 1})}), std::string("1 2 3"));                // one colour to see through, in a kind that is not read so
		});
		Run("pictures: what is broken, too large or something else is none", []
		{
			const FPngParts Sound{.Width = 2, .Height = 1, .Bits = 8, .Kind = 0, .Rows = Bytes({0, 1, 2}), .Palette = {}, .Cover = {}};
			const auto With = [&](auto&& Change)
			{
				FPngParts Out = Sound;
				Change(Out);
				return ColorsOf(Out);
			};
			CHECK_EQ(ColorsOf(Sound), std::string("1 1 1 2 2 2"));
			CHECK_EQ(With([](FPngParts& Of)
			{ Of.Interlaced = 1; }),
			         std::string("broken"));
			CHECK_EQ(With([](FPngParts& Of)
			{ Of.Rows += '\1'; }),
			         std::string("broken"));
			CHECK_EQ(With([](FPngParts& Of)
			{ Of.Rows.pop_back(); }),
			         std::string("broken"));
			CHECK_EQ(With([](FPngParts& Of)
			{ Of.Width = 0; Of.Rows = std::string(1, '\0'); }),
			         std::string("broken"));
			CHECK_EQ(With([](FPngParts& Of)
			{ Of.Height = 0; Of.Rows.clear(); }),
			         std::string("broken"));
			CHECK_EQ(With([](FPngParts& Of)
			{ Of.Bits = 3; }),
			         std::string("broken"));
			CHECK_EQ(With([](FPngParts& Of)
			{ Of.Bits = 0; Of.Rows = std::string(1, '\0'); }),
			         std::string("broken"));
			CHECK_EQ(With([](FPngParts& Of)
			{ Of.Bits = 4; Of.Kind = 2; Of.Rows += '\0'; }),
			         std::string("broken"));
			CHECK_EQ(With([](FPngParts& Of)
			{ Of.Bits = 16; Of.Kind = 3; Of.Palette = "abc"; Of.Rows += "\1\1"; }),
			         std::string("broken"));
			CHECK_EQ(With([](FPngParts& Of)
			{ Of.Kind = 3; Of.Palette = "ab"; }),
			         std::string("broken"));
			CHECK_EQ(With([](FPngParts& Of)
			{ Of.Kind = 3; Of.Palette = "abc"; Of.Rows = Bytes({0, 0, 0}); }),
			         std::string("97 98 99 97 98 99")); // a palette of one colour
			for (const uint32_t Kind : {1U, 5U, 7U})
			{ // no such kind: rows that would be whole if it had no values
				CHECK_EQ(With([Kind](FPngParts& Of)
				{ Of.Kind = Kind; Of.Rows = std::string(1, '\0'); }),
				         std::string("broken"));
			}
			std::string Longer = Png(Sound); // a head of 14 bytes, which the standard has at 13
			Longer.insert(8 + 8 + 13, 1, '\0');
			Longer.at(8 + 3) = '\x0E';
			CHECK(!ReadPicture(Longer));
			const auto Long = [](uint32_t Width, uint32_t Height)
			{ return ReadPicture(Png({.Width = Width, .Height = Height, .Bits = 1, .Kind = 0, .Rows = std::string((size_t{1} + ((NumberAs<size_t>(Width) + 7) / 8)) * Height, '\0'), .Palette = {}, .Cover = {}})); };
			CHECK(Long(4096, 1) && Long(1, 4096) && !Long(4097, 1) && !Long(1, 4097));
			// However few bytes the file has, what it unpacks to is limited: 32 MB, a row of 4096 points of 8 bytes (and the
			// byte before it) 1,023 times.
			const auto Deep = [](uint32_t Height)
			{ return ReadPicture(Png({.Width = 4096, .Height = Height, .Bits = 16, .Kind = 6, .Rows = std::string(size_t{1 + (4096 * 8)} * Height, '\0'), .Palette = {}, .Cover = {}})); };
			CHECK(Deep(1023) && !Deep(1024));
			const std::string Whole = Png(Sound);
			for (size_t Size = 0; Size < Whole.size() - 12; ++Size)
			{
				CHECK(!ReadPicture(std::string_view(Whole).substr(0, Size)));
			}
			std::string Lying = Whole;
			Lying.at(8 + 25) = '\x7F'; // a part that says it is longer than the file
			CHECK(!ReadPicture(Lying));
			CHECK(!ReadPicture("GIF89a") && !ReadPicture(""));
		});
		Run("pictures: a small PNG that says it has very many points is made smaller, whatever its kind (608)", []
		{
			const auto Of = [](uint32_t Width, uint32_t Height, const std::string& Cover)
			{
				const std::optional<FPicture> Read = ReadPicture(Png({.Width = Width, .Height = Height, .Bits = 1, .Kind = 3, .Rows = std::string((size_t{1} + ((NumberAs<size_t>(Width) + 7) / 8)) * Height, '\0'), .Palette = "abc", .Cover = Cover}));
				CHECK(Read && Read->Colors.size() == size_t{3} * Read->Width * Read->Height && Read->Cover.size() == (Cover.empty() ? 0 : size_t{1} * Read->Width * Read->Height));
				return Read ? std::to_string(Read->Width) + "x" + std::to_string(Read->Height) : "none";
			};
			// As many as a printer puts on a logo's place: 2000 across and 400 down, or that part of them which is whole.
			CHECK_EQ(Of(2000, 400, ""), std::string("2000x400"));
			CHECK_EQ(Of(2001, 400, "d"), std::string("1001x200"));
			CHECK_EQ(Of(2000, 401, ""), std::string("1000x201"));
			CHECK_EQ(Of(4096, 4096, "d"), std::string("373x373"));
			CHECK_EQ(Of(1, 4096, ""), std::string("1x373"));
		});
		Run("pictures: many points become one of the colour they have together", []
		{
			// Two across and down for one: black and white in turn are grey, and what cannot be seen colours nothing.
			std::string Turns;
			std::string Seen;
			for (int Row = 0; Row < 402; ++Row)
			{
				Turns += Bytes({0, Row % 2 != 0 ? 0xA0 : 0x50}); // three points: the last one stands alone
				Seen += Bytes({0, 200, 100, 0, 255, 7, 7, 7, 0, 80, 60, 40, Row % 2 != 0 ? 100 : 200});
			}
			const std::optional<FPicture> Grey = ReadPicture(Png({.Width = 3, .Height = 402, .Bits = 1, .Kind = 0, .Rows = Turns, .Palette = {}, .Cover = {}}));
			CHECK(Grey && Grey->Width == 2 && Grey->Height == 201 && Grey->Cover.empty());
			CHECK_EQ(Numbers(Grey->Colors.substr(0, 6)), std::string("127 127 127 127 127 127"));
			const std::optional<FPicture> Colored = ReadPicture(Png({.Width = 3, .Height = 402, .Bits = 8, .Kind = 6, .Rows = Seen, .Palette = {}, .Cover = {}}));
			CHECK_EQ(Numbers(Colored->Colors.substr(size_t{3} * 400)), std::string("200 100 0 80 60 40"));
			CHECK_EQ(Numbers(Colored->Cover.substr(0, 4)), std::string("127 150 127 150"));
			const std::optional<FPicture> Hidden = ReadPicture(Png({.Width = 1, .Height = 401, .Bits = 8, .Kind = 6, .Rows = std::string(size_t{5} * 401, '\0'), .Palette = {}, .Cover = {}}));
			CHECK(Hidden && Numbers(Hidden->Colors.substr(0, 3) + Hidden->Cover.substr(0, 1)) == "0 0 0 0");
		});
		Run("pictures: what one unpacks to is counted before it is, and only what is kept of it afterwards", []
		{
			const std::string File = Png({.Width = 4096, .Height = 1000, .Bits = 8, .Kind = 6, .Rows = std::string(size_t{1 + (4096 * 4)} * 1000, '\0'), .Palette = {}, .Cover = {}});
			const FWorkMeasure Measure;
			CHECK(ReadPicture(File));
			CHECK_EQ(FWorkMeasure::Answer(), size_t{1366} * 334 * 4);
			FWorkMeasure::AnswerIs(0);
			CHECK(ReadPicture(FMadeJpeg().File()));
			CHECK(FWorkMeasure::Answer() >= FMadeJpeg().File().size());
			FWorkMeasure::AnswerIs(0);
			Strata::Core::GMemoryLimit = size_t{16} << 20U; // its rows are a little more
			CHECK_ERROR("more than 16 MB of memory", (void)ReadPicture(File));
			CHECK_EQ(FWorkMeasure::Answer(), size_t{0});
			const std::string Packed = Png({.Width = 1, .Height = 1, .Bits = 8, .Kind = 2, .Rows = std::string(4, '\0'), .Palette = {}, .Cover = {}}) + Chunk("IDAT", std::string(1000000, 'x'));
			CHECK(ReadPicture(Packed)); // what comes after its points is not looked at
			FWorkMeasure::AnswerIs(0);
			Strata::Core::GMemoryLimit = size_t{2} << 20U;
			CHECK_ERROR("more than 2 MB of memory", static_cast<void>(ReadPicture(Packed))); // but is put together with them first
			CHECK_EQ(FWorkMeasure::Answer(), size_t{0});
			Strata::Core::GMemoryLimit = 0;
		});
	}

	void LookTests()
	{
		Run("snapshot: printed documents are drawn as they were last looked at", []
		{
			std::string All;
			const auto Add = [&](const std::string& Name, const std::string& Notes)
			{
				std::istringstream Lines(Notes);
				for (std::string Line; std::getline(Lines, Line);)
				{
					All.append(Name).append(": ").append(Line).append("\n");
				}
			};
			FLook Pale;
			Pale.Primary = {.Red = 0.9F, .Green = 0.9F, .Blue = 0.6F};
			for (const char* Name : {"light", "boxed", "bold", "striped"})
			{
				FLook Look;
				Look.Name = Pale.Name = Name;
				Add(Name, Drawn(Quotation(9), Sender(), Look));
				Add(std::string("pale ") + Name, Drawn(Quotation(1), Sender(), Pale));
			}
			FSender WithLogo = Sender();
			WithLogo.Logo = FPicture{.Width = 200, .Height = 100, .Colors = "", .Cover = "", .Jpeg = ""};
			Add("logo", Drawn({.Title = "", .Addressee = {}, .Parts = {}}, WithLogo, {}));
			WithLogo.Logo = FPicture{.Width = 1000, .Height = 100, .Colors = "", .Cover = "", .Jpeg = ""};
			Add("wide logo", Drawn({.Title = "", .Addressee = {}, .Parts = {}}, WithLogo, {}));
			// Facts of one line to twelve: those over a third of the room on a page stand below as texts.
			FPart Facts{.Kind = FPart::EKind::Facts, .Heading = {}, .Text = {}, .Facts = {}, .Columns = {}, .Rows = {}};
			std::string Value = "line 1";
			for (int Lines = 1; Lines <= 12; ++Lines, Value += "\nline " + std::to_string(Lines))
			{
				Facts.Facts.push_back({.Label = "Fact " + std::to_string(Lines), .Value = Value});
			}
			Add("facts", Drawn({.Title = "Facts", .Addressee = {}, .Parts = {Facts}}, Sender(), {}));
			// On a label a line of a table that does not fit under the headings goes on over the next labels.
			std::string Words;
			for (int Word = 0; Word < 40; ++Word)
			{
				Words += "word" + std::to_string(Word) + " ";
			}
			FPart Table{.Kind = FPart::EKind::Table, .Heading = {}, .Text = {}, .Facts = {}, .Columns = {{.Label = "What", .bRight = false}, {.Label = "Price", .bRight = true}}, .Rows = {{"short", "1.00"}, {Words, "2.00"}, {Words, "3.00"}}};
			Add("label", Drawn({.Title = "Label", .Addressee = {}, .Parts = {Table}}, Sender(), {}, 200, 160));
			// One that starts a label of its own stays under the headings there, though it does not fit.
			const FPart Lone{.Kind = FPart::EKind::Table, .Heading = {}, .Text = {}, .Facts = {}, .Columns = {{.Label = "What", .bRight = false}, {.Label = "Price", .bRight = true}}, .Rows = {{Words, "2.00"}}};
			const std::string LoneNotes = Drawn({.Title = "Label", .Addressee = {}, .Parts = {Lone}}, Sender(), {}, 200, 120);
			const auto PageOf = [&](const std::string& Part)
			{
				const size_t At = LoneNotes.rfind("page ", LoneNotes.find(Part));
				return LoneNotes.substr(At, LoneNotes.find(' ', At + 5) - At);
			};
			CHECK_EQ(PageOf("word0"), PageOf("\"What\""));
			CHECK(PageOf("\"What\"") != "page 1"); // it starts a label of its own
			CompareSnapshot("looks", All);
		});
		Run("print: a long document goes on over the pages, under the same headings", []
		{
			const std::string Long = Drawn(Quotation(60), Sender(), {});
			const size_t Pages = CountOf(Long, "\"Northwind\"");
			CHECK(Pages > 3);
			size_t WithRows = 0;
			for (size_t Page = 1; Page <= Pages; ++Page)
			{
				const std::string Start = "page " + std::to_string(Page) + " write";
				size_t Heads = 0;
				size_t Rows = 0;
				std::istringstream Lines(Long);
				for (std::string Line; std::getline(Lines, Line);)
				{
					Heads += Line.starts_with(Start) && Line.ends_with("\"What\"");
					Rows += Line.starts_with(Start) && Strata::HasPart(Line, "\"Row ");
				}
				CHECK_EQ(Heads, size_t{Rows > 0 ? 1U : 0U});
				WithRows += Rows > 0;
			}
			CHECK(WithRows > 2);
			CHECK(Long.find("\"Page " + std::to_string(Pages) + " / " + std::to_string(Pages) + "\"") != std::string::npos);
			for (int Row = 0; Row < 60; ++Row)
			{
				CHECK_EQ(CountOf(Long, "\"Row " + std::to_string(Row) + "\""), size_t{1});
			}
			// One line of a table that is longer than a page, and a text that is.
			std::string Words;
			for (int Word = 0; Word < 900; ++Word)
			{
				Words += "w" + std::to_string(Word) + (Word % 3 != 0 ? " " : "\n");
			}
			FDocument Wordy;
			Wordy.Parts = {{.Kind = FPart::EKind::Table, .Heading = {}, .Text = {}, .Facts = {}, .Columns = {{.Label = "What", .bRight = false}, {.Label = "Price", .bRight = true}}, .Rows = {{Words, "1.00"}}}, {.Kind = FPart::EKind::Words, .Heading = "", .Text = Words, .Facts = {}, .Columns = {}, .Rows = {}}};
			const std::string Notes = Drawn(Wordy, Sender(), {});
			CHECK_EQ(CountOf(Notes, "\"1.00\""), size_t{1});
			for (const char* Word : {"w0", "w299", "w300", "w449", "w600", "w898"})
			{
				CHECK(CountOf(Notes, Word) >= 2);
			}
			// What a fact says at length stands as a text of its own, and goes on over the pages too.
			FDocument Telling;
			Telling.Parts = {{.Kind = FPart::EKind::Facts, .Heading = {}, .Text = {}, .Facts = {{.Label = "Short", .Value = "x"}, {.Label = "Long", .Value = Words}, {.Label = "Last", .Value = "y"}}, .Columns = {}, .Rows = {}}};
			const std::string Told = Drawn(Telling, Sender(), {});
			CHECK(Told.find("\"Last\"") < Told.find("\"Long\"") && CountOf(Told, "\"Long\"") == 1 && Strata::HasPart(Told, "w898"));
			// Totals higher than a page.
			FDocument Summed;
			Summed.Parts = {{.Kind = FPart::EKind::Totals, .Heading = {}, .Text = {}, .Facts = {}, .Columns = {}, .Rows = {}}};
			for (int Line = 0; Line < 60; ++Line)
			{
				Summed.Parts.at(0).Facts.push_back({.Label = "Tax " + std::to_string(Line), .Value = "1.00"});
			}
			const std::string Sums = Drawn(Summed, Sender(), {});
			CHECK_EQ(CountOf(Sums, "\"Tax "), size_t{60});
			// The lowest thing above the foot stays above it.
			for (const std::string& Text : {Long, Notes, Told, Sums})
			{
				std::istringstream Lines(Text);
				for (std::string Page, Nth, What, Line; Lines >> Page >> Nth >> What && std::getline(Lines, Line);)
				{
					double X = 0;
					double Y = 0;
					std::istringstream(Line) >> X >> Y;
					CHECK(Y < 420 - 32 - 8 || Strata::HasPart(Line, "Page ") || Strata::HasPart(Line, "Bank") || Strata::HasPart(Line, "Account") || What == "line");
				}
			}
		});
		Run("print: a heading stands on the page of the first line under it", []
		{
			const auto PageOf = [](const std::string& Notes, const std::string& Text)
			{
				const size_t Line = Notes.rfind('\n', Notes.find("\"" + Text + "\"")) + 1;
				return std::stoi(Notes.substr(Line + 5));
			};
			for (size_t Rows = 0; Rows < 40; ++Rows)
			{
				const std::string Notes = Drawn(Quotation(Rows), Sender(), {});
				CHECK_EQ(PageOf(Notes, "Terms"), PageOf(Notes, "Half now,"));
			}
		});
		Run("print: odd documents come to an end", []
		{
			FDocument Odd = Quotation(5);
			Odd.Parts.push_back({.Kind = FPart::EKind::Table, .Heading = {}, .Text = {}, .Facts = {}, .Columns = {{.Label = "Only", .bRight = true}, {.Label = "Numbers", .bRight = true}}, .Rows = {{"1", "2"}}});
			Odd.Parts.push_back({.Kind = FPart::EKind::Table, .Heading = {}, .Text = {}, .Facts = {}, .Columns = {{.Label = "Without rows", .bRight = false}}, .Rows = {}});
			Odd.Parts.push_back({.Kind = FPart::EKind::Table, .Heading = {}, .Text = {}, .Facts = {}, .Columns = {}, .Rows = {{}}});
			Odd.Parts.push_back({.Kind = FPart::EKind::Facts, .Heading = {}, .Text = {}, .Facts = {}, .Columns = {}, .Rows = {}});
			Odd.Parts.push_back({.Kind = FPart::EKind::Totals, .Heading = {}, .Text = {}, .Facts = {}, .Columns = {}, .Rows = {}});
			FSender Chatty = Sender();
			for (int Line = 0; Line < 30; ++Line)
			{ // an address higher than the paper
				Chatty.Lines.push_back("line " + std::to_string(Line));
			}
			for (const char* Name : {"light", "boxed", "bold", "striped"})
			{
				FLook Look;
				Look.Name = Name;
				const std::string Small = Drawn(Odd, Chatty, Look, 142, 142);
				std::istringstream Lines(Small);
				for (std::string Page, Nth, What, Line; Lines >> Page >> Nth >> What && std::getline(Lines, Line);)
				{
					double X = 0;
					double Y = 0;
					std::istringstream(Line) >> X >> Y;
					CHECK_EQ(X >= 0 && X < 142 && Y >= 0 && Y < 142 ? "" : What + Line, std::string());
				}
				CHECK_EQ(CountOf(Small, "Numbers"), size_t{1});
				CHECK_EQ(CountOf(Small, "Without rows"), size_t{0});
				CHECK_EQ(CountOf(Small, "\"Row 4\""), size_t{1});
			}
			FDocument Empty = Quotation(5);
			const std::string Before = Drawn(Empty, Sender(), {});
			Empty.Parts.push_back({.Kind = FPart::EKind::Table, .Heading = {}, .Text = {}, .Facts = {}, .Columns = {}, .Rows = {{}}});
			Empty.Parts.push_back({.Kind = FPart::EKind::Table, .Heading = {}, .Text = {}, .Facts = {}, .Columns = {{.Label = "Without rows", .bRight = false}}, .Rows = {}});
			CHECK_EQ(Drawn(Empty, Sender(), {}), Before); // a table with no columns or no rows draws nothing
		});
		Run("print: whatever a document says at length, a page holds no more of it than there is paper", []
		{
			const std::string Word(5000, 'x');
			const std::string Lines(5000, '\n');
			const std::string Both = "word\n" + Lines + Word;
			FSender Long = Sender();
			Long.Name = "Northwind " + Word;
			Long.Tagline = "Boats" + Lines + Word;
			Long.Lines = {Word, Lines};
			Long.Footer = Word + Lines;
			FDocument Document = Quotation(100);
			Document.Title = "Title " + Word;
			Document.Addressee = {"Somebody", Both, "far below"};
			for (FPart& Part : Document.Parts)
			{
				Part.Heading = Part.Heading.empty() ? "" : "Terms " + Word;
				for (FFact& Fact : Part.Facts)
				{
					Fact.Label += Word;
					Fact.Value += Part.Kind == FPart::EKind::Totals ? Word : "";
				}
				for (FColumn& Column : Part.Columns)
				{
					Column.Label += Word;
				}
			}
			const FPicture Logo{.Width = 200, .Height = 100, .Colors = "", .Cover = "", .Jpeg = ""};
			for (const std::optional<FPicture>& Shown : {std::optional<FPicture>(), std::optional<FPicture>(Logo)})
			{
				for (const char* Name : {"light", "boxed", "bold", "striped"})
				{
					FLook Look;
					Look.Name = Name;
					Long.Logo = Shown;
					FNotedPaper Paper(400, 420);
					Draw(Paper, Document, Long, Look, "Page {0} of " + Word);
					CHECK(Paper.Longest.size() <= 100); // letters of 8 points are 4 wide here
					CHECK_EQ(CountOf(Paper.Notes, "far below"), size_t{0});
					std::istringstream Notes(Paper.Notes);
					std::map<std::string, size_t> OnPage;
					for (std::string Page, Nth, What, Rest; Notes >> Page >> Nth >> What && std::getline(Notes, Rest);)
					{
						double X = 0;
						double Y = 0;
						std::istringstream(Rest) >> X >> Y;
						CHECK_EQ(X >= 0 && Y < 440 ? "" : What + Rest, std::string());
						++OnPage[Nth];
					}
					for (const auto& [Page, Count] : OnPage)
					{
						CHECK(Count < 150);
					}
				}
			}
			// The company stands in the head's own place, above the line under it.
			FNotedPaper Paper(400, 420);
			Long.Logo = std::nullopt;
			Draw(Paper, {.Title = "", .Addressee = {}, .Parts = {}}, Long, {}, "");
			std::istringstream Notes(Paper.Notes);
			double Below = 0;
			double Rule = 0;
			for (std::string Page, Nth, What, Rest; Notes >> Page >> Nth >> What && std::getline(Notes, Rest);)
			{
				double X = 0;
				double Y = 0;
				std::istringstream(Rest) >> X >> Y;
				Rule = What == "line" && IsSame(Rule, 0) ? Y : Rule;
				Below = What == "write" && Strata::HasPart(Rest, "#1f4f78") ? std::max(Below, Y) : Below;
			}
			CHECK(Below > 0 && Below < Rule + 17);
		});
		Run("print: a company's words are broken once, however many pages say them", []
		{
			const auto MeasuredFor = [](size_t Rows, int Words)
			{
				FSender Wordy = Sender();
				for (int Word = 0; Word < Words; ++Word)
				{
					Wordy.Name += " word";
					Wordy.Tagline += " word";
					Wordy.Footer += " word";
					Wordy.Lines.at(0) += " word";
				}
				FNotedPaper Paper(400, 420);
				Draw(Paper, Quotation(Rows), Wordy, {}, "Page {0} / {1}");
				return Paper.Measured / Paper.Pages();
			};
			CHECK(MeasuredFor(0, 2000) < 5000);
			CHECK(MeasuredFor(1000, 2000) < MeasuredFor(1000, 0) + 1000); // on each page
		});
		Run("print: numbers stand as wide as they need, the words take the rest", []
		{
			const auto PlaceOf = [](const std::string& Notes, const std::string& Text)
			{
				const size_t Line = Notes.rfind('\n', Notes.find("\"" + Text + "\"")) + 1;
				std::istringstream In(Notes.substr(Line));
				std::string Page;
				std::string Nth;
				std::string What;
				double X = 0;
				In >> Page >> Nth >> What >> X;
				return X;
			};
			FDocument Wide;
			Wide.Parts = {{.Kind = FPart::EKind::Table, .Heading = {}, .Text = {}, .Facts = {}, .Columns = {{.Label = "A", .bRight = false}, {.Label = "B", .bRight = false}, {.Label = "C", .bRight = true}}, .Rows = {{"a", "b", "9"}}}};
			const std::string Even = Drawn(Wide, Sender(), {});
			CHECK_EQ(std::lround(PlaceOf(Even, "a")), 39L);
			CHECK_EQ(std::lround(PlaceOf(Even, "b")), 198L); // the two share what the number leaves
			CHECK_EQ(std::lround(PlaceOf(Even, "9")), 356L);
			Wide.Parts.at(0).Columns.at(0).bRight = Wide.Parts.at(0).Columns.at(1).bRight = true;
			CHECK_EQ(std::lround(PlaceOf(Drawn(Wide, Sender(), {}), "9")), 356L); // numbers alone are spread out
			CHECK_EQ(std::lround(PlaceOf(Drawn(Wide, Sender(), {}), "a")), 132L);
			Wide.Parts.at(0).Columns.at(0).bRight = false;
			Wide.Parts.at(0).Rows.at(0) = {"a", std::string(200, '1'), "9"}; // a number wider than the page leaves the words a third
			CHECK_EQ(std::lround(PlaceOf(Drawn(Wide, Sender(), {}), "a")), 39L);
			CHECK(CountOf(Drawn(Wide, Sender(), {}), "\"111") > 3);
		});
	}

	void LineTests()
	{
		Run("print: a text is broken between words, at its own line ends, and inside a word that is too wide", []
		{
			FNotedPaper Paper(100, 100);
			const FTextStyle Ten{.Size = 10, .bBold = false, .Color = {}}; // five points a letter
			const auto Lines = [&](const char* Text, double Most)
			{ return Paper.LinesOf(Text, Ten, Most); };
			using FLines = std::vector<std::string>;
			CHECK_EQ(Lines("", 50), FLines{});
			CHECK_EQ(Lines("one two three", 35), (FLines{"one two", "three"}));
			CHECK_EQ(Lines("one two three", 34.9), (FLines{"one", "two", "three"}));
			CHECK_EQ(Lines("one\r\n\ntwo\n", 50), (FLines{"one", "", "two"}));
			CHECK_EQ(Lines("abcdefgh ij", 15), (FLines{"abc", "def", "gh", "ij"}));
			CHECK_EQ(Lines("x abcdef", 15), (FLines{"x", "abc", "def"}));
			CHECK_EQ(Lines("abcd ef", 20), (FLines{"abcd", "ef"}));
			CHECK_EQ(Lines("éèê", 10), (FLines{"éè", "ê"}));
			CHECK_EQ(Lines("ab", 1), (FLines{"a", "b"})); // narrower than a letter: one on each line
			CHECK_EQ(Lines("a  b", 50), (FLines{"a  b"}));
			CHECK_EQ(Lines("abcdef g", 15), (FLines{"abc", "def", "g"}));
			CHECK_EQ(Lines("abcdefg h", 20), (FLines{"abcd", "efg", "h"}));
			CHECK_EQ(Lines("abcdef g", 20), (FLines{"abcd", "ef g"})); // the next word goes on beside the end of a long one
		});
		Run("print: a word however long is measured once, not again for each line (495)", []
		{
			FNotedPaper Paper(100, 100);
			const std::string Word(100000, 'x');
			CHECK_EQ(Paper.LinesOf(Word, {10, false, {}}, 50).size(), Word.size() / 10);
			CHECK(Paper.Measured <= 3 * Word.size());
			Paper.Measured = 0;
			CHECK_EQ(Paper.LinesOf(Word, {10, false, {}}, 0).size(), Word.size()); // a column narrower than a letter
			CHECK(Paper.Measured <= 3 * Word.size());
			// Letters added up come to the width of them all, in the PDF's own letters too.
			FPdfPaper Pdf(300, 200, ELetters::Sans);
			const FTextStyle Odd{.Size = 9.7, .bBold = false, .Color = {}};
			const std::string Ten = "Wiélm.,fj";
			CHECK_EQ(Pdf.LinesOf(Ten + "WWWW", Odd, Pdf.WidthOf(Ten, Odd)).at(0), Ten);
		});
		Run("print: of a long text no more is measured and broken than is asked for", []
		{
			FNotedPaper Paper(100, 100);
			const FTextStyle Ten{.Size = 10, .bBold = false, .Color = {}};
			using FLines = std::vector<std::string>;
			const std::string Word(100000, 'x');
			const std::string Blanks(100000, ' ');
			CHECK_EQ(Paper.LinesOf("one\ntwo\nthree", Ten, 50, 2), (FLines{"one", "two"}));
			CHECK_EQ(Paper.LinesOf("one two three", Ten, 15, 2), (FLines{"one", "two"}));
			CHECK_EQ(Paper.LinesOf("one", Ten, 50, 0), FLines{});
			Paper.Measured = 0;
			CHECK_EQ(Paper.LinesOf("one " + Word, Ten, 15, 3), (FLines{"one", "xxx", "xxx"}));
			CHECK(Paper.Measured < 100);
			CHECK_EQ(Paper.LinesOf(Blanks + "a" + Blanks + "b", Ten, 50), (FLines{"a" + std::string(9, ' '), "b"}));
			const IPaper::FBeginning Fits = Paper.BeginningOf(Word, Ten, 21);
			const IPaper::FBeginning Whole = Paper.BeginningOf(Word.substr(0, 64), Ten, 320);
			CHECK(Fits.Size == 4 && IsSame(Fits.Width, 20) && Whole.Size == 64 && IsSame(Whole.Width, 320));
			CHECK(Paper.BeginningOf("éa", Ten, 1).Size == 2 && Paper.BeginningOf("", Ten, 1).Size == 0); // one letter at the least
		});
		Run("print: lines are counted before they are kept, however little stands on them", []
		{
			FNotedPaper Paper(100, 100);
			const FWorkMeasure Measure;
			Strata::Core::GMemoryLimit = size_t{1} << 20U;
			CHECK_ERROR("more than 1 MB of memory", (void)Paper.LinesOf(std::string(20000, '\n'), {10, false, {}}, 50));
			FWorkMeasure::AnswerIs(0);
			CHECK_EQ(Paper.LinesOf(std::string(2000, '\n'), {10, false, {}}, 50).size(), size_t{2000}); // forty pages of them pass
			CHECK_ERROR("more than 1 MB of memory", (void)Paper.LinesOf(std::string(1000000, 'x'), {10, false, {}}, 1000));
			Strata::Core::GMemoryLimit = 0;
		});
		Run("print: a colour is read, made lighter, and known to be dark", []
		{
			const std::optional<FColor> Read = FColor::Read("#ff8000");
			CHECK(Read && IsSame(Read->Red, 1) && std::lround(Read->Green * 255) == 128 && IsSame(Read->Blue, 0));
			for (const char* Bad : {"", "ff8000", "#ff800", "#ff80000", "#ff80zz", "xff8000", "#-f8000"})
			{
				CHECK(!FColor::Read(Bad));
			}
			const FColor Half = FColor{.Red = 1, .Green = 0.5F, .Blue = 0}.Lighter(0.5F);
			CHECK(IsSame(Half.Red, 1) && IsSame(Half.Green, 0.75F) && IsSame(Half.Blue, 0.5F));
			CHECK(!(FColor{1, 0.5127769F, 0}.IsDark())); // exactly as light as the line between
			CHECK(FColor{}.IsDark() && (FColor{1, 0, 0}.IsDark()) && (FColor{0, 0, 1}.IsDark()) && !(FColor{1, 1, 1}.IsDark()) && !(FColor{0, 1, 0.2F}.IsDark()) && !(FColor{0.9F, 0.7F, 0}.IsDark()));
		});
	}

	// What is packed in a PDF, page after page.
	std::string Unpacked(const std::string& File)
	{
		std::string Out;
		for (size_t At = File.find("\nstream\r\n"); At != std::string::npos; At = File.find("\nstream\r\n", At + 1))
		{
			const size_t End = File.find("endstream", At);
			size_t Size = 0;
			const std::string_view Packed = std::string_view(File).substr(At + 9, End - At - 9);
			void* const Bytes = tinfl_decompress_mem_to_heap(Packed.data(), Packed.size(), &Size, TINFL_FLAG_PARSE_ZLIB_HEADER);
			Out += (Bytes != nullptr) ? std::string(static_cast<const char*>(Bytes), Size) + "\n" : std::string();
			mz_free(Bytes);
		}
		return Out;
	}

	void FileTests()
	{
		Run("print: what is written on a page is on the account of the print, which is stopped when it is too much", []
		{
			if (!IsMemoryCounted())
			{
				return;
			}
			const FSmallMemory Small(Megabyte);
			const Strata::Core::FHeldMemory Work;
			FPdfPaper Paper(300, 200, ELetters::Sans);
			Paper.AddPage();
			const std::string Line(1000, 'x');
			const auto WriteMuch = [&]
			{
				for (int Index = 0; Index < 50000; ++Index)
				{
					Paper.Write(Line, 0, 0, {.Size = 10, .bBold = false, .Color = {}});
				}
			};
			CHECK_ERROR(Strata::Core::TooMuchHeld, WriteMuch());
			const FPicture Seen{.Width = 1, .Height = 1, .Colors = "abc", .Cover = "d", .Jpeg = {}};
			CHECK_ERROR(Strata::Core::TooMuchHeld, Paper.DrawPicture(Seen, 10, 20, 30, 40));
			CHECK_ERROR(Strata::Core::TooMuchHeld, Paper.Finish("Much"));
			CHECK(Strata::Core::FHeldMemory::OfWork() < 25 * static_cast<int64_t>(Megabyte));
		});
		Run("print: the PDF holds its pages, what is drawn, and each picture once", []
		{
			FPdfPaper Paper(300, 200.5, ELetters::Sans);
			const FTextStyle Plain{.Size = 10, .bBold = false, .Color = {.Red = 1, .Green = 0, .Blue = 0}};
			const FTextStyle Bold{.Size = 10, .bBold = true, .Color = {}};
			CHECK(Paper.Pages() == 0);
			const FPicture Seen{.Width = 1, .Height = 1, .Colors = "abc", .Cover = "d", .Jpeg = {}};
			for (int Page = 0; Page < 3; ++Page)
			{
				Paper.AddPage();
				Paper.DrawPicture(Seen, 10, 20, 30, 40);
			}
			CHECK(Paper.Pages() == 3);
			FPdfPaper Long(300, 200, ELetters::Sans); // a file of very many pages is refused before it is made
			for (int Page = 0; Page < 2000; ++Page)
			{
				Long.AddPage();
			}
			CHECK_ERROR("a file of more than 2000 pages is not made", Long.AddPage());
			FPdfPaper Tiny(1, 1, ELetters::Sans); // smaller than libHaru makes a page: refused, not crashed on
			Tiny.AddPage();
			CHECK_ERROR("the PDF could not be made (libHaru", Tiny.AddPage());
			Paper.DrawPicture(MustBeThere(ReadPicture(Jpeg(0xFFC0, 3, 2, 3))), 0, 0, 1, 1);
			Paper.GoToPage(0);
			Paper.Write("é", 50, 60, Plain);
			Paper.FillBox(1, 2, 3, 4, {.Red = 0, .Green = 1, .Blue = 0});
			Paper.DrawLine(5, 6, 7, 8, 9, {.Red = 0, .Green = 0, .Blue = 1});
			CHECK(IsSame(Paper.WidthOf("", Plain), 0) && Paper.WidthOf("é", Plain) > 4);
			CHECK_EQ(std::lround(Paper.WidthOf("ii", {20, false, {}}) / Paper.WidthOf("i", Plain)), 4L);
			CHECK(Paper.WidthOf("word", Bold) > Paper.WidthOf("word", Plain));
			CHECK(!IsSame(FPdfPaper(1, 1, ELetters::Serif).WidthOf("word", Plain), Paper.WidthOf("word", Plain)));
			CHECK(!IsSame(FPdfPaper(1, 1, ELetters::Serif).WidthOf("word", Bold), Paper.WidthOf("word", Bold)));
			Paper.SetLetters(ELetters::Serif);
			CHECK_EQ(Paper.WidthOf("word", Plain), FPdfPaper(1, 1, ELetters::Serif).WidthOf("word", Plain));
			CHECK_EQ(Paper.WidthOf("word", Bold), FPdfPaper(1, 1, ELetters::Serif).WidthOf("word", Bold));
			const std::string File = Paper.Finish("Été");
			CHECK(File.starts_with("%PDF-") && Strata::HasPart(File, "%%EOF"));
			CHECK(Strata::HasPart(File, "/Count 3") && CountOf(File, "/MediaBox [ 0 0 300 200.5 ]") == 3);
			CHECK_EQ(CountOf(File, "/Subtype /Image"), size_t{3}); // the picture, its cover, the JPEG
			CHECK(CountOf(File, "/DCTDecode") == 1 && CountOf(File, "/SMask") == 1);
			CHECK(Strata::HasPart(File, "/Creator <FEFF005300740072006100740061>") && Strata::HasPart(File, "/Title <FEFF00C9007400E9>"));
			const std::string Inside = Unpacked(File);
			CHECK_EQ(CountOf(Inside, "30 0 0 40 10 140.5 cm"), size_t{3});
			const size_t SecondPage = Inside.find("30 0 0 40 10 140.5 cm", Inside.find("30 0 0 40 10 140.5 cm") + 1);
			CHECK(Inside.find("50 140.5 Td") < SecondPage); // on the first page, which was gone back to
			for (const char* Said : {"1 0 0 rg", "50 140.5 Td", "0 1 0 rg", "1 194.5 3 4 re", "\nf\n", "9 w", "0 0 1 RG", "5 194.5 m", "7 192.5 l", "\nS\n", "10 Tf"})
			{
				CHECK_EQ(std::string(!Strata::HasPart(Inside, Said) ? Said : ""), std::string());
			}
		});
		Run("print: a picture libHaru cannot read makes no PDF", []
		{
			FPdfPaper Paper(300, 200, ELetters::Sans);
			Paper.AddPage();
			const FPicture Broken{.Width = 1, .Height = 1, .Colors = "", .Cover = "", .Jpeg = std::string("\xFF\xD8 not a JPEG at all")};
			CHECK_ERROR("the PDF could not be made (libHaru", Paper.DrawPicture(Broken, 10, 20, 30, 40));
			CHECK_ERROR("the PDF could not be made (libHaru", Paper.Write("more", 10, 20, {}));
			CHECK_ERROR("the PDF could not be made (libHaru", (void)Paper.Finish("broken"));
		});
		Run("print: all that is drawn is counted as the file keeps it, before it is drawn", []
		{
			const FWorkMeasure Measure;
			FPdfPaper Paper(300, 200, ELetters::Sans);
			CHECK(FWorkMeasure::Answer() > 2000000 && FWorkMeasure::Answer() < 4000000); // its letters
			const auto Counted = [&](const std::function<void()>& Draw)
			{
				const size_t Before = FWorkMeasure::Answer();
				Draw();
				return FWorkMeasure::Answer() - Before;
			};
			const auto IsAbout = [](size_t Said, size_t Taken)
			{ return Said >= Taken && Said <= 2 * Taken; };
			CHECK(IsAbout(Counted([&]
			{ Paper.AddPage(); }),
			              16000));
			CHECK(IsAbout(Counted([&]
			{ Paper.Write(std::string(1000, 'a'), 0, 20, {}); }),
			              4000)); // four letters for each
			CHECK(IsAbout(Counted([&]
			{ Paper.FillBox(1.25, 2.25, 3.25, 4.25, {0.12F, 0.31F, 0.47F}); }),
			              64));
			CHECK(IsAbout(Counted([&]
			{ Paper.DrawLine(1.25, 2.25, 3.25, 4.25, 0.6, {0.12F, 0.31F, 0.47F}); }),
			              64));
			const FPicture Grey{.Width = 100, .Height = 100, .Colors = std::string(30000, 'a'), .Cover = std::string(10000, 'b'), .Jpeg = {}};
			CHECK(IsAbout(Counted([&]
			{ Paper.DrawPicture(Grey, 0, 0, 10, 10); }),
			              80000));
			CHECK(Counted([&]
			{ Paper.DrawPicture(Grey, 0, 0, 10, 10); }) < 300); // it is in the file once
			size_t Size = 0;
			const size_t ForAll = Counted([&]
			{ Size = Paper.Finish("counted").size(); });
			CHECK(IsAbout(ForAll, 2 * Size));
			FPdfPaper Small(300, 200, ELetters::Sans);
			Strata::Core::GMemoryLimit = FWorkMeasure::Answer() + (size_t{1} << 20U);
			Small.AddPage();
			CHECK_ERROR("of memory", Small.Write(std::string(300000, 'a'), 0, 20, {}));
			CHECK_ERROR("of memory", Small.DrawPicture({1000, 200, std::string(600000, 'a'), {}, {}}, 0, 0, 10, 10));
			Strata::Core::GMemoryLimit = 0;
		});
	}

	// ---- barcodes and labels ----

	// The bars as a printer lays them: 1 is black, and each is as wide as the narrowest.
	std::string Modules(std::string_view Text)
	{
		const std::optional<FBarcode> Barcode = BarcodeOf(Text);
		std::string Out(Barcode ? Barcode->Width : 0, '0');
		for (const FBar& Bar : Barcode ? Barcode->Bars : std::vector<FBar>())
		{
			Out.replace(Bar.FromLeft, Bar.Width, Bar.Width, '1');
		}
		return Out;
	}

	FPart CodePart(const std::string& Text, const std::string& Heading = {})
	{
		return {.Kind = FPart::EKind::Barcode, .Heading = Heading, .Text = Text, .Facts = {}, .Columns = {}, .Rows = {}};
	}

	// The black boxes among the notes: the bars.
	size_t BarsIn(const std::string& Notes)
	{
		size_t Out = 0;
		std::istringstream Lines(Notes);
		for (std::string Line; std::getline(Lines, Line);)
		{
			Out += Strata::HasPart(Line, " fill ") && Strata::HasPart(Line, "#000000") ? 1U : 0U;
		}
		return Out;
	}

	void BarcodeTests()
	{
		Run("barcodes: each text has the bars the standard gives it", []
		{
			// Worked out by hand from the three codes of the digits and the order the first digit asks for.
			CHECK_EQ(Modules("5901234123457"), std::string("10100010110100111011001100100110111101001110101010110011011011001000010101110010011101000100101"));
			CHECK_EQ(Modules("96385074").size(), size_t{67}); // an EAN-8
			// Code 128: the start of set B, two letters, the sign that checks them (104 + 33 + 2 * 34 = 205, which leaves 102 when divided by 103) and the stop.
			CHECK_EQ(Modules("AB"), std::string("11010010000") + "10100011000" + "10001011000" + "11110101110" + "1100011101011");
			CHECK_EQ(Modules("1234").size(), size_t{57}); // two digits to a sign
			CHECK_EQ(Modules("WH/OUT/00001").size(), size_t{13 + (11 * 13)});
		});
		Run("barcodes: a number whose last digit does not check it, or of another length, is no EAN", []
		{
			for (const char* Number : {"5901234123458", "96385075", "123456789012", "12345678901234", "963850741"})
			{
				const size_t Width = Modules(Number).size();
				CHECK(Width % 11 == 2 && Width != 95 && Width != 67); // signs of 11 and the stop of 13
			}
			CHECK(Modules("5901234123457") != Modules("590123412345A") && Modules("9638507A").size() % 11 == 2);
		});
		Run("barcodes: what no scanner could give back is none", []
		{
			for (const std::string& Text : {std::string(), std::string(81, 'x'), std::string("\xC3\xA9"), std::string("\xC3\xB1"), std::string("a\nb"), std::string("a\tb"), std::string("\x7F"), std::string("\x1F"), std::string(1, '\0')})
			{
				CHECK(!BarcodeOf(Text));
			}
			CHECK(BarcodeOf(std::string(80, 'x')) && BarcodeOf(" ") && BarcodeOf("~"));
		});
		Run("barcodes: a bar is as wide as the room lets it, and never so narrow that printers blur it", []
		{
			const FBarcode Barcode = MustBeThere(BarcodeOf("5901234123457")); // 95 and 20 of white
			CHECK(IsSame(BarWithin(Barcode, 1000), 1) && IsSame(BarWithin(Barcode, 115), 1) && IsSame(BarWithin(Barcode, 92), 0.8));
			CHECK(IsSame(BarWithin(Barcode, 57.5), 0.5) && IsSame(BarWithin(Barcode, 57.4), 0));
			CHECK(IsSame(WidthOfBars(Barcode), 115));
			FNotedPaper Paper(400, 400);
			Paper.AddPage();
			CHECK(IsSame(DrawBarcode(Paper, "5901234123457", {.FromLeft = 100, .Width = 215, .Place = 0}, 20, 30), 115));
			CHECK(Paper.Notes.starts_with("page 1 fill 100.0 20.0 115.0 30.0 #ffffff \npage 1 fill 110.0 20.0 1.0 30.0 #000000 \npage 1 fill 112.0 20.0 1.0 30.0"));
			CHECK_EQ(BarsIn(Paper.Notes), size_t{30});
			for (const auto& [Place, First] : {std::pair(0.5, "fill 150.0 "), std::pair(1.0, "fill 200.0 ")})
			{
				Paper.Notes.clear();
				DrawBarcode(Paper, "5901234123457", {.FromLeft = 100, .Width = 215, .Place = Place}, 20, 30);
				CHECK(Strata::HasPart(Paper.Notes, First));
			}
			Paper.Notes.clear();
			CHECK(IsSame(DrawBarcode(Paper, "5901234123457", {.FromLeft = 100, .Width = 57, .Place = 0}, 20, 30), 0) && IsSame(DrawBarcode(Paper, "\xC3\xA9", {.FromLeft = 0, .Width = 400, .Place = 0}, 0, 9), 0) && Paper.Notes.empty());
		});
	}

	void BarcodeLookTests()
	{
		Run("print: a barcode stands beside the title, or below it where it is too long for that", []
		{
			const std::string Beside = Drawn({.Title = "Slip", .Barcode = "5901234123457", .Addressee = {}, .Parts = {}}, Sender(), {});
			CHECK(BarsIn(Beside) == 30 && Strata::HasPart(Beside, "fill 253.0 ") && !Strata::HasPart(Beside, "\"5901234123457\""));
			const std::string Long(50, 'x'); // 605 bars wide with their white: too narrow a one each beside the title
			const std::string Below = Drawn({.Title = "Slip", .Barcode = Long, .Addressee = {}, .Parts = {}}, Sender(), {});
			CHECK(BarsIn(Below) > 30 && Below.find("\"Slip\"") < Below.find("fill 32.0 ") && Below.find("fill 32.0 ") < Below.find("\"" + Long));
			// What is no barcode is not drawn: the title says it.
			CHECK_EQ(Drawn({.Title = "Slip", .Barcode = "\xC3\xA9", .Addressee = {}, .Parts = {}}, Sender(), {}), Drawn({.Title = "Slip", .Addressee = {}, .Parts = {}}, Sender(), {}));
		});
		Run("print: a barcode of its own has its heading above and its text below, and the text alone where there is no room for bars", []
		{
			const std::string Notes = Drawn({.Title = "T", .Addressee = {}, .Parts = {CodePart("LOT-7", "Lot")}}, Sender(), {});
			CHECK(BarsIn(Notes) > 0 && Notes.find("\"Lot\"") < Notes.find("fill 32.0 ") && Notes.find("fill 32.0 ") < Notes.find("\"LOT-7\""));
			const std::string Words = Drawn({.Title = "T", .Addressee = {}, .Parts = {CodePart(std::string(80, 'y'))}}, Sender(), {});
			CHECK(BarsIn(Words) == 0 && Strata::HasPart(Words, "yyyy"));
			// Never cut by the end of a page: the bars and their text go to the next one together.
			FDocument Many{.Title = "T", .Addressee = {}, .Parts = {}};
			for (int Nth = 0; Nth < 9; ++Nth)
			{
				Many.Parts.push_back(CodePart("LOT-" + std::to_string(Nth)));
			}
			const std::string Pages = Drawn(Many, Sender(), {});
			for (int Nth = 0; Nth < 9; ++Nth)
			{
				const size_t Text = Pages.find("\"LOT-" + std::to_string(Nth) + "\"");
				const size_t Line = Pages.rfind('\n', Text) + 1;
				CHECK(Pages.substr(Pages.rfind(" fill ", Text) - 6, 6) == Pages.substr(Line, 6));
			}
			CHECK(Strata::HasPart(Pages, "page 2 fill"));
		});
		Run("print: a column of barcodes has room for them, each above its text", []
		{
			const FPart Table{.Kind = FPart::EKind::Table, .Heading = {}, .Text = {}, .Facts = {}, .Columns = {{.Label = "What", .bRight = false}, {.Label = "Code", .bRight = false, .bBarcode = true}}, .Rows = {{"lamp", "5901234123457"}, {"desk", ""}, {"chair", "\xC3\xA9t"}}};
			const std::string Notes = Drawn({.Title = "T", .Addressee = {}, .Parts = {Table}}, Sender(), {});
			CHECK_EQ(BarsIn(Notes), size_t{30});
			CHECK(Notes.find("#ffffff") < Notes.find("\"5901234123457\"") && Strata::HasPart(Notes, "\"\xC3\xA9t\""));
			FPart Plain = Table;
			Plain.Columns.at(1).bBarcode = false;
			CHECK_EQ(BarsIn(Drawn({.Title = "T", .Addressee = {}, .Parts = {Plain}}, Sender(), {})), size_t{0});
			// On paper too narrow for the bars the text stands alone.
			const std::string Narrow = Drawn({.Title = "T", .Addressee = {}, .Parts = {Table}}, Sender(), {}, 100, 420);
			CHECK(BarsIn(Narrow) == 0 && Strata::HasPart(Narrow, "\"590"));
		});
		Run("print: a crowded table breaks no word that fits, and leaves its bars wide enough for a scanner", []
		{
			const auto Cells = [](const std::string& Where)
			{
				return FPart{.Kind = FPart::EKind::Table, .Heading = {}, .Text = {}, .Facts = {}, .Columns = {{.Label = "Product", .bRight = false}, {.Label = "From", .bRight = false}, {.Label = "To", .bRight = false}, {.Label = "Quantity", .bRight = true}, {.Label = "Unit", .bRight = false}, {.Label = "Barcode", .bRight = false, .bBarcode = true}}, .Rows = {{"Desk lamp with a rather long name, brass, and more words than one line has room for", Where, "WH001/Stock", "5.00", "Units", "5901234123457"}}};
			};
			const std::string Notes = Drawn({.Title = "T", .Addressee = {}, .Parts = {Cells("Partners/Vendors")}}, Sender(), {}, 595, 842);
			for (const char* Whole : {"\"Partners/Vendors\"", "\"WH001/Stock\"", "\"Units\"", "\"5901234123457\""})
			{
				CHECK(Strata::HasPart(Notes, Whole));
			}
			CHECK_EQ(BarsIn(Notes), size_t{30});
			// One word wider than a third of the page gets no more than that, and is broken.
			const std::string Endless(200, 'x');
			const std::string Broken = Drawn({.Title = "T", .Addressee = {}, .Parts = {Cells(Endless)}}, Sender(), {}, 595, 842);
			CHECK(!Strata::HasPart(Broken, Endless) && BarsIn(Broken) == 30 && Strata::HasPart(Broken, "\"WH001/Stock\"") && Strata::HasPart(Broken, "\"Units\""));
		});
	}

	std::optional<FLabelSheet> SheetSaid(const std::string& Attributes)
	{
		pugi::xml_document Document;
		CHECK(Document.load_string(("<document " + Attributes + "/>").c_str()).status == pugi::status_ok);
		return LabelSheetOf(Document.document_element());
	}

	void LabelTests()
	{
		Run("labels: a layout says how many stand on a page, and how large the paper is", []
		{
			CHECK(!SheetSaid("string=\"T\"") && !SheetSaid("paper=\"57x32\""));
			const FLabelSheet Sheet = MustBeThere(SheetSaid("labels=\"4x12\""));
			CHECK(Sheet.Across == 4 && Sheet.Down == 12 && !Sheet.Paper);
			const FLabelSheet Roll = MustBeThere(SheetSaid(R"(labels="1x1" paper="57x32")"));
			CHECK(Roll.Paper && IsSame(Roll.Paper->first, 57) && IsSame(Roll.Paper->second, 32));
			CHECK(SheetSaid("labels=\"10x40\"") && SheetSaid("labels=\"1x1\" paper=\"10x1200\""));
			for (const char* Wrong : {"", "4", "x4", "4x", "0x4", "4x0", "11x1", "1x41", "4x4x", "4 x4", "-1x4", "4x99999999999"})
			{
				CHECK_ERROR("is not how many labels stand", (void)SheetSaid(std::string("labels=\"") + Wrong + "\""));
			}
			for (const char* Wrong : {"", "9x32", "57x9", "1201x32", "57x1201", "57"})
			{
				CHECK_ERROR("is no width and height", (void)SheetSaid(std::string("labels=\"1x1\" paper=\"") + Wrong + "\""));
			}
		});
		Run("labels: each record stands on as many as it asks for, side by side, and a full page is followed by another", []
		{
			const auto Label = [](const char* Title, uint32_t Copies)
			{
				return FDocument{.Title = Title, .Addressee = {}, .Parts = {}, .Copies = Copies};
			};
			FNotedPaper Paper(400, 420);
			DrawLabels(Paper, {Label("one", 3), Label("none", 0), Label("two", 2)}, {.Across = 2, .Down = 2});
			CHECK(Paper.Count == 2 && CountOf(Paper.Notes, "\"one\"") == 3 && !Strata::HasPart(Paper.Notes, "none"));
			CHECK(CountOf(Paper.Notes, "page 1 write") == 4 && CountOf(Paper.Notes, "page 2 write") == 1);
			// A letter is half as wide as high: "one" of 11 is 16.5 wide, in the middle of 191.5 that begin at 8.5.
			CHECK(Paper.Notes.starts_with("page 1 write 96.0 54.2 11.0") && Strata::HasPart(Paper.Notes, "page 1 write 287.5 54.2") && Strata::HasPart(Paper.Notes, "page 1 write 96.0 224.6"));
			FNotedPaper Full(400, 420);
			DrawLabels(Full, {Label("one", 4)}, {.Across = 2, .Down = 2});
			CHECK_EQ(Full.Count, size_t{1});
			// A roll has no margins.
			FNotedPaper Roll(160, 90);
			DrawLabels(Roll, {Label("one", 2)}, {.Across = 1, .Down = 1, .Paper = std::pair(57.0, 32.0)});
			CHECK(Roll.Count == 2 && Roll.Notes.starts_with("page 1 write 74.2 11.1"));
		});
		Run("labels: what a label has no room for is left out, and nothing runs into the next one", []
		{
			FDocument Label{.Title = std::string(200, 'w'), .Addressee = {}, .Parts = {CodePart("5901234123457"), {.Kind = FPart::EKind::Words, .Heading = {}, .Text = "12.50", .Facts = {}, .Columns = {}, .Rows = {}, .bLarge = true}, {.Kind = FPart::EKind::Facts, .Heading = {}, .Text = {}, .Facts = {{.Label = "Lot", .Value = "7"}}, .Columns = {}, .Rows = {}}}, .Copies = 1};
			for (const double Height : {25.0, 40.0, 60.0, 90.0, 180.0, 700.0})
			{
				FNotedPaper Paper(160, Height);
				DrawLabels(Paper, {Label}, {.Across = 1, .Down = 1, .Paper = std::pair(57.0, 32.0)});
				std::istringstream Lines(Paper.Notes);
				for (std::string Page, Nth, What, Rest; Lines >> Page >> Nth >> What && std::getline(Lines, Rest);)
				{
					double X = 0;
					double Y = 0;
					double Wide = 0;
					double Deep = 0;
					std::istringstream(Rest) >> X >> Y >> Wide >> Deep;
					CHECK(X >= 5 && (What == "write" ? Y : Y + Deep) <= Height - 2);
				}
				CHECK(Paper.Count == 1 && (Height < 90 || (BarsIn(Paper.Notes) == 30 && Strata::HasPart(Paper.Notes, "bold \"12.50\""))));
				CHECK(Height < 180 || Strata::HasPart(Paper.Notes, "\"Lot: 7\""));
			}
			Label.Parts = {{.Kind = FPart::EKind::Table, .Heading = {}, .Text = {}, .Facts = {}, .Columns = {{.Label = "What", .bRight = false}}, .Rows = {{"x"}}}};
			FNotedPaper Paper(160, 90);
			CHECK_ERROR("a label has no room for a table", DrawLabels(Paper, {Label}, {}));
		});
	}

	void DocumentsPaperTestsEach()
	{
		LineTests();
		LookTests();
		PictureTests();
		JpegTests();
		FileTests();
		BarcodeTests();
		BarcodeLookTests();
		LabelTests();
	}
} // namespace

extern const FArea DocumentsPaperTests;
constinit const FArea DocumentsPaperTests("paper", {}, DocumentsPaperTestsEach);
