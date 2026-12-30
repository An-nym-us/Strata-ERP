// Strata: tables as files. Reads the first sheet, or a named one, of an Excel workbook (.xlsx) or a
// CSV file into rows of text, and writes rows as either. Knows nothing of models or records.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core::Sheets
{
	// One cell to write. Text is always given; the kind says what Excel is to make of it.
	struct FCell
	{
		enum class EKind : uint8_t
		{
			Text,
			Number,  // "12.5"
			Logical, // "1" or "0"
			Date,    // "2026-12-31"
			Moment   // "2026-12-31 23:59:59"
		};
		std::string Text{};
		EKind Kind = EKind::Text;
	};
	using FRow = std::vector<FCell>;

	// What Excel can hold on one sheet; and what is read at most, so that no file takes the server's memory.
	inline constexpr size_t MostRows = 1048576, MostColumns = 16384, MostCells = 5000000;
	// What is written at most: ten values for every row a sheet can hold.
	inline constexpr size_t MostWritten = 10 * MostRows;

	// A number as text, with no more digits than it takes to read the same number back.
	std::string NumberText(double Value);

	// Whether two texts are the same word, small and capital letters aside.
	bool SameWord(std::string_view One, std::string_view Other);

	// What a row takes while it is held.
	size_t BytesOfRow(const FRow& Row) noexcept;

	// A file that is written row after row: none has to be held once it was given. What the writer keeps is counted
	// (FWorkMeasure) before it is taken.
	class ISheetWriter
	{
	public:
		ISheetWriter() = default;
		virtual ~ISheetWriter();
		ISheetWriter(const ISheetWriter&) = delete;
		ISheetWriter& operator=(const ISheetWriter&) = delete;
		ISheetWriter(ISheetWriter&&) = delete;
		ISheetWriter& operator=(ISheetWriter&&) = delete;
		virtual void Add(FRow Row) = 0;
		// The whole file, counted for whoever gets it. Nothing is added after it.
		virtual std::string Finish() = 0;
	};
	// An Excel workbook of one sheet, for so many rows: more than a sheet holds are refused before one is made. With
	// `bHeader` the first row is bold and stays in sight.
	std::unique_ptr<ISheetWriter> WriteXlsx(const std::string& Title, size_t Rows, bool bHeader = true);
	// A CSV file: UTF-8, commas. A text that a spreadsheet would run as a formula gets a ' before it, which Read takes off
	// again.
	std::unique_ptr<ISheetWriter> WriteCsv();

	// What so many cells take beside their texts, as read and in the answer they go into.
	constexpr size_t BytesOfCells(size_t Cells)
	{
		return Cells * ((2 * sizeof(std::string)) + (2 * sizeof(void*)));
	}

	struct FBook
	{
		std::vector<std::string> Names{};             // its sheets; none for a CSV file
		std::string Name{};                           // the sheet that was read
		char Separator = 0;                           // the character between the values of a CSV file
		std::vector<std::vector<std::string>> Rows{}; // numbers as "12.5", dates as "2026-12-31", with the time after it if there is one
		std::vector<std::vector<bool>> Numbers{};     // which of them the workbook holds as numbers: those are read the same in every language
	};
	// Reads a file, whatever its name says. `Sheet`: which of a workbook's; empty: the first.
	// `Separator` 0: found out from the text. Throws FError for a file that cannot be read.
	// What it makes is counted as the answer's (FWorkMeasure) as it goes; one file at a time is for whoever calls to see to.
	FBook Read(std::string_view Bytes, const std::string& Sheet = std::string(), char Separator = 0);
} // namespace Strata::Core::Sheets
