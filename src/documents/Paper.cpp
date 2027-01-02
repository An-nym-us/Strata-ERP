// Drawing on pages (Paper.h): breaking text into lines, and the PDF file, which libHaru writes.
#include "documents/Paper.h"
#include "basics/HeldMemory.h"
#include "basics/MemoryOperators.h"

#include "basics/WorkMeasure.h"

#include "Strata/Sdk.h"

#include <hpdf.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <hpdf_consts.h>
#include <hpdf_doc.h>
#include <hpdf_font.h>
#include <hpdf_objects.h>
#include <hpdf_types.h>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace Strata::Documents
{

	IPaper::~IPaper() = default;

	// The fonts inside the program, written by the build from third_party/noto.
	extern const uint64_t NotoSans_Regular[], NotoSans_Bold[], NotoSerif_Regular[], NotoSerif_Bold[];
	extern const size_t NotoSans_RegularSize, NotoSans_BoldSize, NotoSerif_RegularSize, NotoSerif_BoldSize;

	std::optional<FColor> FColor::Read(std::string_view Text)
	{
		unsigned Value = 0;
		const std::string_view Digits = Text.substr(Text.starts_with('#') ? 1 : 0);
		const bool bRead = Text.size() == 7 && Digits.size() == 6 && ReadNumber(Digits, Value, 16).bWholeText;
		return bRead ? std::optional(FColor{.Red = static_cast<float>(Value >> 16U) / 255, .Green = static_cast<float>(Value >> 8U & 255U) / 255, .Blue = static_cast<float>(Value & 255U) / 255}) : std::nullopt;
	}

	FColor FColor::Lighter(float White) const noexcept
	{
		return {.Red = Red + ((1 - Red) * White), .Green = Green + ((1 - Green) * White), .Blue = Blue + ((1 - Blue) * White)};
	}

	bool FColor::IsDark() const noexcept
	{
		return (Red * 0.299F) + (Green * 0.587F) + (Blue * 0.114F) < 0.6F;
	}

	namespace
	{

		// How many bytes the first letter of a text takes in UTF-8.
		constexpr size_t FirstLetterSize(std::string_view Text) noexcept
		{
			size_t Size = 0;
			for (const char Byte : Text)
			{
				if (Size > 0 && (NumberCutTo<unsigned char>(Byte) & 0xC0U) != 0x80)
				{
					break;
				}
				++Size;
			}
			return Size;
		}

		// Breaks a text into lines, for as many as are asked for. Each letter is measured about once, however long a word is (495).
		class FLineBreaking
		{
		public:
			FLineBreaking(IPaper& InPaper, const FTextStyle& InStyle, double InMost, size_t InMostLines)
				: Paper(InPaper), Style(InStyle), Most(InMost), Gap(InPaper.WidthOf(" ", InStyle)), MostLines(InMostLines)
			{
			}
			FLineBreaking(const FLineBreaking&) = delete;
			FLineBreaking& operator=(const FLineBreaking&) = delete;
			FLineBreaking(FLineBreaking&&) = delete;
			FLineBreaking& operator=(FLineBreaking&&) = delete;
			~FLineBreaking() = default;

			std::vector<std::string> Break(std::string_view Text)
			{
				while (!Text.empty() && !IsFull())
				{
					const size_t End = std::min(Text.find_first_of("\r\n"), Text.size());
					const std::string_view Paragraph = Text.substr(0, End);
					Text.remove_prefix(End);
					Text.remove_prefix(SizeOfLineEnd(Text));
					AddParagraph(Paragraph);
				}
				return std::move(Out);
			}

		private:
			IPaper& Paper;
			const FTextStyle& Style;
			const double Most, Gap;
			const size_t MostLines;
			std::vector<std::string> Out{};
			std::string Line{}; // the one words are put on
			double Used = 0;

			[[nodiscard]] bool IsFull() const noexcept
			{
				return Out.size() >= MostLines;
			}

			// Counted before it is kept: letters may have no width, and a line of them no end.
			void PutOnLine(std::string_view Text)
			{
				Core::FWorkMeasure::CountAnswer(Text.size());
				Line += Text;
			}

			// A line of nothing takes a place in the list, too.
			void EndLine()
			{
				Core::FWorkMeasure::CountAnswer(3 * sizeof(std::string));
				Out.push_back(std::exchange(Line, {}));
				Used = 0;
			}

			// The words of a paragraph are put on a line for as long as they fit; blanks begin none.
			void AddParagraph(std::string_view Words)
			{
				while (!Words.empty() && !IsFull())
				{
					if (Line.empty())
					{ // untested: only spares looking at each of them
						Words.remove_prefix(std::min(Words.find_first_not_of(' '), Words.size()));
					}
					const size_t End = std::min(Words.find(' '), Words.size());
					AddWord(Words.substr(0, End));
					Words.remove_prefix(std::min(End + 1, Words.size()));
				}
				if (!IsFull())
				{
					EndLine();
				}
			}

			// A word wider than the line begins one of its own and goes on over the next ones.
			void AddWord(std::string_view Word)
			{
				IPaper::FBeginning Fits = Paper.BeginningOf(Word, Style, Most);
				if (!Line.empty() && (Fits.Size < Word.size() || Used + Gap + Fits.Width > Most))
				{
					EndLine();
				}
				while (Fits.Size < Word.size() && !IsFull())
				{
					PutOnLine(Word.substr(0, Fits.Size));
					EndLine();
					Word.remove_prefix(Fits.Size);
					Fits = Paper.BeginningOf(Word, Style, Most);
				}
				Used += (Line.empty() ? 0 : Gap) + Fits.Width;
				PutOnLine(Line.empty() ? "" : " ");
				PutOnLine(Word.substr(0, Fits.Size));
			}
		};

	} // namespace

	size_t SizeOfLineEnd(std::string_view Text) noexcept
	{
		return Text.starts_with("\r\n") ? 2 : std::min<size_t>(Text.size(), 1);
	}

	IPaper::FBeginning IPaper::BeginningOf(std::string_view Text, const FTextStyle& Style, double Most)
	{
		constexpr size_t FewLetters = 64; // measured at once first: most texts are short, and fit
		const double Whole = Text.size() <= FewLetters ? WidthOf(Text, Style) : 0;
		if (Text.size() <= FewLetters && Whole <= Most)
		{
			return {.Size = Text.size(), .Width = Whole};
		}
		constexpr double Hair = 0.001; // letters added up one by one may come out a hair wider than all at once
		FBeginning Out;
		while (Out.Size < Text.size())
		{
			const size_t Size = FirstLetterSize(Text.substr(Out.Size));
			const double Wide = WidthOf(Text.substr(Out.Size, Size), Style);
			if (Out.Size > 0 && Out.Width + Wide > Most + Hair)
			{
				break;
			}
			Out.Size += Size;
			Out.Width += Wide;
		}
		return Out;
	}

	std::vector<std::string> IPaper::LinesOf(std::string_view Text, const FTextStyle& Style, double Most, size_t MostLines)
	{
		return FLineBreaking(*this, Style, Most, MostLines).Break(Text);
	}

	namespace
	{
		// libHaru's memory is on the account of whoever prints. It is never refused any, as it does not outlive that everywhere: the
		// print is stopped before the next thing is drawn (FHeldMemory::Check).
		void* HPDF_STDCALL TakeForHaru(HPDF_UINT Bytes) noexcept
		{
			return Counted::TakeBlock(Bytes);
		}
		void HPDF_STDCALL GiveOfHaru(void* Block) noexcept
		{
			Counted::GiveBlock(Block);
		}
	} // namespace

	struct FPdfPaper::FHaru
	{
		FHaru() = default;
		FHaru(const FHaru&) = delete;
		FHaru& operator=(const FHaru&) = delete;
		FHaru(FHaru&&) = delete;
		FHaru& operator=(FHaru&&) = delete;
		~FHaru() = default;

		const std::unique_ptr<std::remove_pointer_t<HPDF_Doc>, decltype(&HPDF_Free)> Owned{HPDF_NewEx(nullptr, &TakeForHaru, &GiveOfHaru, 0, nullptr), &HPDF_Free};
		std::remove_pointer_t<HPDF_Doc>* const File = Owned.get();
		HPDF_Font SansPlain = nullptr, SansBold = nullptr, SerifPlain = nullptr, SerifBold = nullptr;
		ELetters Letters = ELetters::Sans;
		std::vector<HPDF_Page> Pages{};
		HPDF_Page Page = nullptr; // the one being drawn on
		std::map<const FPicture*, HPDF_Image> Pictures{};

		[[nodiscard]] HPDF_Font Font(const FTextStyle& Style) const noexcept
		{
			const bool bSans = Letters == ELetters::Sans;
			if (bSans)
			{
				return Style.bBold ? SansBold : SansPlain;
			}
			return Style.bBold ? SerifBold : SerifPlain;
		}

		[[nodiscard]] FError Trouble() const
		{
			FError Said("the PDF could not be made (libHaru " + std::to_string(HPDF_GetError(File)) + ")");
			return Said;
		}

		// Before more is put in the file: counts what libHaru will keep of it until the file is made, unpacked, and does not
		// go on after trouble, of which libHaru loses its state of the page (829).
		void Take(size_t Bytes) const
		{
			Core::FWorkMeasure::CountAnswer(Bytes);
			if (HPDF_GetError(File) != HPDF_OK)
			{
				throw Trouble();
			}
		}

		// libHaru counts from the bottom of the page.
		static constexpr float Real(double Value) noexcept
		{
			return static_cast<float>(Value);
		}
		[[nodiscard]] float Up(double FromTop) const noexcept
		{
			return HPDF_Page_GetHeight(Page) - Real(FromTop);
		}

		// review: libHaru believes what a font file says of itself. These are the program's own; one that somebody gives must
		// never come here before every number in it was looked at.
		HPDF_Font AddFont(const uint64_t* Numbers, size_t Size) const noexcept
		{
			const void* const Whole = Numbers; // any memory may be read as bytes
			const char* const Name = HPDF_LoadTTFontFromMemory(File, static_cast<const HPDF_BYTE*>(Whole), NumberCutTo<HPDF_UINT>(Size), HPDF_TRUE);
			return HPDF_GetFont(File, Name, "UTF-8");
		}

		// Loads the letters a document may use, each pair once: a page keeps what it drew with.
		void UseLetters(ELetters Wanted)
		{
			Letters = Wanted;
			const bool bSans = Wanted == ELetters::Sans;
			// untested: loading the same letters again gives the same fonts, only slower
			if ((bSans ? SansPlain : SerifPlain) != nullptr)
			{
				return;
			}
			Take(3 * (bSans ? NotoSans_RegularSize + NotoSans_BoldSize : NotoSerif_RegularSize + NotoSerif_BoldSize)); // as they are, and the tables made of them
			HPDF_Font& Regular = bSans ? SansPlain : SerifPlain;
			HPDF_Font& Heavy = bSans ? SansBold : SerifBold;
			Regular = bSans ? AddFont(&NotoSans_Regular[0], NotoSans_RegularSize) : AddFont(&NotoSerif_Regular[0], NotoSerif_RegularSize);
			Heavy = bSans ? AddFont(&NotoSans_Bold[0], NotoSans_BoldSize) : AddFont(&NotoSerif_Bold[0], NotoSerif_BoldSize);
		}
	};

	FPdfPaper::FPdfPaper(double InWidth, double InHeight, ELetters Letters)
		: Haru(std::make_unique<FHaru>())
	{
		Width = InWidth;
		Height = InHeight;
		HPDF_SetCompressionMode(Haru->File, HPDF_COMP_ALL);
		HPDF_UseUTFEncodings(Haru->File);
		Haru->UseLetters(Letters);
	}

	FPdfPaper::~FPdfPaper() = default;

	void FPdfPaper::AddPage()
	{
		// The whole file is held in memory until it is finished: past this many pages a print is refused, not made (O9).
		constexpr size_t MostPages = 2000;
		if (Haru->Pages.size() >= MostPages)
		{
			throw FError("a file of more than " + std::to_string(MostPages) + " pages is not made: print fewer records, or fewer lines, at once");
		}
		Haru->Take(size_t{16} * 1024); // an empty one
		Haru->Page = HPDF_AddPage(Haru->File);
		if (Haru->Page == nullptr)
		{ // untested: only without memory; what is drawn on no page crashes
			throw Haru->Trouble();
		}
		Haru->Pages.push_back(Haru->Page);
		HPDF_Page_SetWidth(Haru->Page, FHaru::Real(Width));
		HPDF_Page_SetHeight(Haru->Page, FHaru::Real(Height));
	}

	size_t FPdfPaper::Pages() const noexcept
	{
		return Haru->Pages.size();
	}

	void FPdfPaper::GoToPage(size_t Page)
	{
		Haru->Page = Haru->Pages.at(Page);
	}

	void FPdfPaper::SetLetters(ELetters Letters)
	{
		Haru->UseLetters(Letters);
	}

	double FPdfPaper::WidthOf(std::string_view Text, const FTextStyle& Style)
	{
		const HPDF_TextWidth Wide = HPDF_Font_TextWidth(Haru->Font(Style), Detail::BytesOf(Text).data(), NumberAs<HPDF_UINT>(Text.size()));
		return Wide.width * Style.Size / 1000;
	}

	void FPdfPaper::Write(std::string_view Text, double FromLeft, double FromTop, const FTextStyle& Style)
	{
		Core::FHeldMemory::Check();
		Haru->Take(128 + (5 * Text.size())); // each letter is written as four, which pack to one at the most when the file is made
		const std::string Ended(Text);
		HPDF_Page_BeginText(Haru->Page);
		HPDF_Page_SetFontAndSize(Haru->Page, Haru->Font(Style), FHaru::Real(Style.Size));
		HPDF_Page_SetRGBFill(Haru->Page, Style.Color.Red, Style.Color.Green, Style.Color.Blue);
		if (Style.bItalic)
		{ // there is no font of leaning letters: the upright ones are drawn leaning by 12 degrees
			HPDF_Page_SetTextMatrix(Haru->Page, 1, 0, 0.21875F, 1, FHaru::Real(FromLeft), Haru->Up(FromTop));
			HPDF_Page_ShowText(Haru->Page, Ended.c_str());
		}
		else
		{
			HPDF_Page_TextOut(Haru->Page, FHaru::Real(FromLeft), Haru->Up(FromTop), Ended.c_str());
		}
		HPDF_Page_EndText(Haru->Page);
	}

	void FPdfPaper::FillBox(double FromLeft, double FromTop, double BoxWidth, double BoxHeight, const FColor& Color)
	{
		Haru->Take(128);
		HPDF_Page_SetRGBFill(Haru->Page, Color.Red, Color.Green, Color.Blue);
		HPDF_Page_Rectangle(Haru->Page, FHaru::Real(FromLeft), Haru->Up(FromTop + BoxHeight), FHaru::Real(BoxWidth), FHaru::Real(BoxHeight));
		HPDF_Page_Fill(Haru->Page);
	}

	void FPdfPaper::DrawLine(double FromLeft, double FromTop, double EndFromLeft, double EndFromTop, double Thick, const FColor& Color)
	{
		Haru->Take(128);
		HPDF_Page_SetLineWidth(Haru->Page, FHaru::Real(Thick));
		HPDF_Page_SetRGBStroke(Haru->Page, Color.Red, Color.Green, Color.Blue);
		HPDF_Page_MoveTo(Haru->Page, FHaru::Real(FromLeft), Haru->Up(FromTop));
		HPDF_Page_LineTo(Haru->Page, FHaru::Real(EndFromLeft), Haru->Up(EndFromTop));
		HPDF_Page_Stroke(Haru->Page);
	}

	void FPdfPaper::DrawPicture(const FPicture& Picture, double FromLeft, double FromTop, double BoxWidth, double BoxHeight)
	{
		Core::FHeldMemory::Check();
		HPDF_Image& Image = Haru->Pictures[&Picture];
		if (Image == nullptr)
		{ // once in the file, however many pages show it: beside the pages, and again when they are packed
			Haru->Take(2 * (Picture.Colors.size() + Picture.Cover.size() + Picture.Jpeg.size()));
			const auto Raw = [&](const std::string& Points, HPDF_ColorSpace Space) noexcept
			{ return HPDF_LoadRawImageFromMem(Haru->File, Detail::BytesOf(Points).data(), Picture.Width, Picture.Height, Space, 8); };
			Image = Picture.Jpeg.empty() ? Raw(Picture.Colors, HPDF_CS_DEVICE_RGB)
			                             : HPDF_LoadJpegImageFromMem(Haru->File, Detail::BytesOf(Picture.Jpeg).data(), NumberAs<HPDF_UINT>(Picture.Jpeg.size()));
			if (!Picture.Cover.empty())
			{
				HPDF_Image_AddSMask(Image, Raw(Picture.Cover, HPDF_CS_DEVICE_GRAY));
			}
		}
		Haru->Take(128);
		HPDF_Page_DrawImage(Haru->Page, Image, FHaru::Real(FromLeft), Haru->Up(FromTop + BoxHeight), FHaru::Real(BoxWidth), FHaru::Real(BoxHeight));
	}

	std::string FPdfPaper::Finish(const std::string& Title)
	{
		Core::FHeldMemory::Check();                  // the file is made of all its pages at once
		HPDF_SetCurrentEncoder(Haru->File, "UTF-8"); // the title's letters, whatever the language
		HPDF_SetInfoAttr(Haru->File, HPDF_INFO_CREATOR, "Strata");
		HPDF_SetInfoAttr(Haru->File, HPDF_INFO_TITLE, Title.c_str());
		HPDF_SaveToStream(Haru->File);
		Haru->Take(size_t{2} * HPDF_GetStreamSize(Haru->File)); // as libHaru has it, and as it is given
		std::string Out(HPDF_GetStreamSize(Haru->File), '\0');
		auto Size = NumberAs<HPDF_UINT32>(Out.size());
		HPDF_ReadFromStream(Haru->File, Detail::RoomIn(Out).data(), &Size);
		Haru->Take(0);
		return Out;
	}

} // namespace Strata::Documents
