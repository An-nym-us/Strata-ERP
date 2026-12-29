// Fuzz target: a company's logo, read for a printed document. An input that starts with "rows" is the inside of a PNG
// (width, height, bits, kind, the length of its palette, the palette, the rows), packed here, since random bytes hardly
// ever make packed ones; any other is the file itself. A JPEG is also given to the library that writes the PDF.
#include "Fuzz.h"
#include "Strata/Sdk.h"

#include <documents/Paper.h>

#include <miniz.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace
{

	std::string Chunk(const std::string& Name, std::string_view Held)
	{
		const size_t Size = Held.size();
		return std::string{Strata::NumberCutTo<char>(Size >> 24U), Strata::NumberCutTo<char>(Size >> 16U), Strata::NumberCutTo<char>(Size >> 8U), Strata::NumberCutTo<char>(Size)} + Name + std::string(Held) + "sum.";
	}

	std::string Packed(std::string_view Inside)
	{
		const std::string Head = std::string(3, '\0') + Inside.at(0) + std::string(3, '\0') + Inside.at(1) + Inside.at(2) + Inside.at(3) + std::string(3, '\0');
		const std::string_view Palette = Inside.substr(5, Strata::NumberCutTo<unsigned char>(Inside.at(4)));
		const std::string_view Rows = Inside.substr(5 + Palette.size());
		constexpr uint32_t Flags = uint32_t{TDEFL_WRITE_ZLIB_HEADER} | 16U; // 16: how many earlier places it compares with
		size_t Size = 0;
		void* const Bytes = tdefl_compress_mem_to_heap(Rows.data(), Rows.size(), &Size, Strata::NumberAs<int>(Flags));
		const std::string Out = "\x89PNG\r\n\x1a\n" + Chunk("IHDR", Head) + Chunk("PLTE", Palette) + Chunk("tRNS", Palette.substr(0, Palette.size() / 3)) + Chunk("IDAT", std::string_view(static_cast<const char*>(Bytes), Size));
		mz_free(Bytes);
		return Out;
	}

} // namespace

STRATA_FUZZ_TARGET(Picture)
{
	using namespace Strata::Documents;
	const std::optional<FPicture> Read = ReadPicture(Input.starts_with("rows") && Input.size() > 9 ? Packed(Input.substr(4)) : std::string(Input));
	if (!Read)
	{
		return;
	}
	const size_t Points = Strata::NumberAs<size_t>(Read->Width) * Read->Height;
	if (Points == 0 || (Read->Jpeg.empty() && (Read->Colors.size() != Points * 3 || (!Read->Cover.empty() && Read->Cover.size() != Points))))
	{
		throw std::logic_error("a picture's points are not as many as its size says");
	}
	if (!Read->Jpeg.empty())
	{
		FPdfPaper Paper(100, 100, ELetters::Sans);
		Paper.AddPage();
		Paper.DrawPicture(*Read, 0, 0, 10, 10);
		Paper.Finish("");
	}
}
