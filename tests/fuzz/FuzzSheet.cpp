// Fuzz target: a file somebody chose to import. An input with a line of "====" is the inside of an
// Excel workbook (a sheet, its texts, its styles, the list of sheets), zipped here, since random bytes
// hardly ever make a zip file; any other is the file itself. What was read can be written and read again.
#include "Fuzz.h"
#include "exchange/Sheets.h"
#include "worlds/SheetFiles.h"

#include <miniz.h>

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	std::string Zipped(const std::vector<std::string_view>& Parts)
	{
		static constexpr std::array<const char*, 4> Names = {{"xl/worksheets/sheet1.xml", "xl/sharedStrings.xml", "xl/styles.xml", "xl/workbook.xml"}};
		mz_zip_archive Zip{};
		mz_zip_writer_init_heap(&Zip, 0, 0);
		for (size_t At = 0; At < Parts.size(); ++At)
		{
			mz_zip_writer_add_mem(&Zip, Names.at(At), Parts.at(At).data(), Parts.at(At).size(), MZ_BEST_SPEED);
		}
		if (Parts.size() < Names.size())
		{
			static constexpr std::string_view Book = R"(<workbook><sheets><sheet name="One" sheetId="1" r:id="a"/></sheets></workbook>)";
			mz_zip_writer_add_mem(&Zip, Names.back(), Book.data(), Book.size(), MZ_BEST_SPEED);
		}
		// Without it nothing in the workbook is found, and the sheet is never read.
		static constexpr std::string_view Links = "<Relationships><Relationship Id=\"a\" Type=\"t/worksheet\" Target=\"worksheets/sheet1.xml\"/><Relationship Id=\"b\" Type=\"t/sharedStrings\" Target=\"sharedStrings.xml\"/>"
												  "<Relationship Id=\"c\" Type=\"t/styles\" Target=\"styles.xml\"/></Relationships>";
		mz_zip_writer_add_mem(&Zip, "xl/_rels/workbook.xml.rels", Links.data(), Links.size(), MZ_BEST_SPEED);
		void* Bytes = nullptr;
		size_t Size = 0;
		mz_zip_writer_finalize_heap_archive(&Zip, &Bytes, &Size);
		std::string Out(static_cast<const char*>(Bytes), Size);
		mz_free(Bytes);
		mz_zip_writer_end(&Zip);
		return Out;
	}
} // namespace

STRATA_FUZZ_TARGET(Sheet)
{
	using namespace Strata::Core;
	const std::vector<std::string_view> Parts = Strata::Fuzz::Parts(Input, 4);
	const Sheets::FBook Book = Sheets::Read(Parts.size() > 1 ? Zipped(Parts) : std::string(Input));
	std::vector<Sheets::FRow> Rows;
	for (const std::vector<std::string>& Row : Book.Rows)
	{
		Sheets::FRow& Cells = Rows.emplace_back();
		for (const std::string& Text : Row)
		{
			Cells.push_back({.Text = Text});
		}
	}
	Sheets::Read(Sheets::ToXlsx("Again", Rows));
	Sheets::Read(Sheets::ToCsv(Rows));
}
