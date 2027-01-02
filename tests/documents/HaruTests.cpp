// What is Strata's own in libHaru (third_party/libharu/README.txt): it says when memory is gone and does not end the program,
// and its numbers of 32 bits do not begin again at nothing.
#include "basics/MemoryByName.h"
#include "Harness.h"
#include "Strata/Sdk.h"

#include <hpdf.h>
#include <hpdf_fontdef.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <hpdf_consts.h>
#include <hpdf_doc.h>
#include <hpdf_error.h>
#include <hpdf_font.h>
#include <hpdf_mmgr.h>
#include <hpdf_objects.h>
#include <hpdf_streams.h>
#include <hpdf_types.h>
#include <memory>
#include <new>
#include <string>
#include <type_traits>
#include <utility>

namespace Strata::Documents
{

	extern const uint64_t NotoSans_Regular[]; // as in Paper.cpp
	extern const size_t NotoSans_RegularSize;

} // namespace Strata::Documents

namespace
{

	size_t GGiven = 0, GMostGiven = SIZE_MAX; // how often libHaru got memory, and from when on there is none
	size_t GHeld = 0;                         // how many pieces it has now

	void* HPDF_STDCALL GiveMemory(HPDF_UINT Size) noexcept
	{
		void* const Memory = GGiven++ < GMostGiven ? NewBytesOrNone(Size, std::nothrow) : nullptr;
		GHeld += Memory != nullptr ? 1 : 0;
		return Memory;
	}
	void HPDF_STDCALL TakeMemory(void* Memory) noexcept
	{
		GHeld -= Memory != nullptr ? 1 : 0;
		DeleteBytes(Memory);
	}

	using FHaruFile = std::unique_ptr<std::remove_pointer_t<HPDF_Doc>, decltype(&HPDF_Free)>;

	FHaruFile NewFile() noexcept
	{
		return {HPDF_NewEx(nullptr, GiveMemory, TakeMemory, 0, nullptr), &HPDF_Free};
	}

	HPDF_Font AddLetters(HPDF_Doc File)
	{
		HPDF_UseUTFEncodings(File);
		const void* const Bytes = &Strata::Documents::NotoSans_Regular[0];
		return HPDF_GetFont(File, HPDF_LoadTTFontFromMemory(File, static_cast<const HPDF_BYTE*>(Bytes), Strata::NumberAs<HPDF_UINT>(Strata::Documents::NotoSans_RegularSize), HPDF_TRUE), "UTF-8");
	}

	// A page with a picture and its cover, saved; answers what went wrong.
	HPDF_STATUS MakeFile() noexcept
	{
		const FHaruFile File = NewFile();
		if (!File)
		{
			return HPDF_FAILED_TO_ALLOC_MEM;
		}
		HPDF_SetCompressionMode(File.get(), HPDF_COMP_ALL);
		constexpr std::array<HPDF_BYTE, 12> Points{};
		const HPDF_Page Page = HPDF_AddPage(File.get());
		const HPDF_Image Image = HPDF_LoadRawImageFromMem(File.get(), Points.data(), 2, 2, HPDF_CS_DEVICE_RGB, 8);
		HPDF_Image_AddSMask(Image, HPDF_LoadRawImageFromMem(File.get(), Points.data(), 2, 2, HPDF_CS_DEVICE_GRAY, 8));
		if (HPDF_GetError(File.get()) == HPDF_OK)
		{
			HPDF_Page_DrawImage(Page, Image, 1, 1, 10, 10);
			HPDF_SetInfoAttr(File.get(), HPDF_INFO_TITLE, "a title");
		}
		HPDF_SaveToStream(File.get());
		return HPDF_GetError(File.get());
	}

	void DocumentsHaruTestsEach()
	{
		Run("haru: memory that is gone at any moment is said, ends nothing, and what was had is given back (959)", []
		{
			GGiven = 0;
			const size_t Before = GHeld;
			CHECK_EQ(MakeFile(), HPDF_STATUS(HPDF_OK));
			const size_t All = std::exchange(GGiven, size_t{0});
			CHECK(All > 50);
			for (GMostGiven = 0; GMostGiven < All; ++GMostGiven)
			{
				GGiven = 0;
				CHECK(MakeFile() != HPDF_OK);
				CHECK_EQ(GHeld, Before);
			}
			GMostGiven = SIZE_MAX;
		});

		Run("haru: a line that no memory is left for is refused, and nothing of it is written", []
		{
			const FHaruFile File = NewFile();
			const HPDF_Font Letters = AddLetters(File.get());
			const HPDF_Page Page = HPDF_AddPage(File.get());
			HPDF_Page_BeginText(Page);
			HPDF_Page_SetFontAndSize(Page, Letters, 10);
			CHECK_EQ(HPDF_Page_ShowText(Page, "a line"), HPDF_STATUS(HPDF_OK));
			GMostGiven = GGiven;
			CHECK(HPDF_Page_ShowText(Page, "a line") != HPDF_OK);
			HPDF_ResetError(File.get());
			CHECK(HPDF_Page_ShowTextNextLine(Page, "a line") != HPDF_OK);
			CHECK_EQ(HPDF_GetError(File.get()), HPDF_STATUS(HPDF_FAILED_TO_ALLOC_MEM));
			GMostGiven = SIZE_MAX;
		});

		Run("haru: a page that could not take its letters for want of memory can still be asked for them", []
		{
			const FHaruFile File = NewFile();
			const HPDF_Font Letters = AddLetters(File.get());
			size_t Refused = 0;
			for (bool bTaken = false; !bTaken; ++Refused)
			{
				const HPDF_Page Page = HPDF_AddPage(File.get());
				GMostGiven = GGiven + Refused;
				bTaken = HPDF_Page_SetFontAndSize(Page, Letters, 10) == HPDF_OK;
				GMostGiven = SIZE_MAX;
				HPDF_ResetError(File.get());
				CHECK_EQ(HPDF_Page_SetFontAndSize(Page, Letters, 10), HPDF_STATUS(HPDF_OK));
			}
			CHECK(Refused > 3);
		});

		Run("haru: a text wider than its number can say is wide, not narrow", []
		{
			const FHaruFile File = NewFile();
			const std::string Wide(5'000'000, 'W');
			const HPDF_TextWidth Said = HPDF_Font_TextWidth(AddLetters(File.get()), Strata::Detail::BytesOf(Wide).data(), Strata::NumberAs<HPDF_UINT>(Wide.size()));
			CHECK_EQ(Said.width, 0xFFFFFFFFU);
		});

		Run("haru: a file whose places cannot be said any more is not written on", []
		{
			const FHaruFile File = NewFile();
			auto* const Memory = HPDF_MMgr_New(&File->error, 0, GiveMemory, TakeMemory);
			auto* const Stream = HPDF_MemStream_New(Memory, 16);
			Stream->size = 0x7FFFFFFE;
			CHECK_EQ(HPDF_Stream_WriteStr(Stream, "a"), HPDF_STATUS(HPDF_OK));
			CHECK(HPDF_Stream_WriteStr(Stream, "b") != HPDF_OK);
			Stream->size = 0x80000000;
			CHECK(HPDF_Stream_WriteStr(Stream, "c") != HPDF_OK);
			HPDF_Stream_Free(Stream);
			HPDF_MMgr_Free(Memory);
		});

		Run("haru: a letter one past the font's table has no shape", []
		{
			HPDF_UINT16 End = 'b';
			HPDF_UINT16 Start = 'a';
			HPDF_UINT16 Range = 2;
			std::array<HPDF_UINT16, 2> Shapes{{7, 8}};
			HPDF_INT16 Delta = 0;
			HPDF_TTFontDefAttr_Rec Held{};
			Held.cmap.format = 4;
			Held.cmap.seg_count_x2 = 2;
			Held.cmap.end_count = &End;
			Held.cmap.start_count = &Start;
			Held.cmap.id_delta = &Delta;
			Held.cmap.id_range_offset = &Range;
			Held.cmap.glyph_id_array = Shapes.data();
			Held.cmap.glyph_id_array_count = 1;
			HPDF_FontDef_Rec Font{};
			Font.attr = &Held;
			CHECK_EQ(HPDF_TTFontDef_GetGlyphid(&Font, 'a'), HPDF_UINT16(7));
			CHECK_EQ(HPDF_TTFontDef_GetGlyphid(&Font, 'b'), HPDF_UINT16(0));
		});
	}
} // namespace

extern const FArea DocumentsHaruTests;
constinit const FArea DocumentsHaruTests("haru", {}, DocumentsHaruTestsEach);
