// Tables as files (Sheets.h): which kind a file is, and CSV in whatever letters it was saved. Excel workbooks: see Workbook.h.
#include "Strata/Sdk.h"
#include "basics/Text.h"
#include "basics/WorkMeasure.h"
#include "exchange/CountedBytes.h"
#include "exchange/Sheets.h"
#include "exchange/Workbook.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#ifdef _WIN32
#	include "basics/WindowsNames.h"
#else
#	include <bit>
#	include <clocale>
#	include <cwchar>
#	include <cwctype>
#	include <iconv.h>
#	include <locale.h>
#endif

namespace Strata::Core::Sheets
{

	ISheetWriter::~ISheetWriter() = default;

	namespace
	{
		// Whether a spreadsheet would run a text as a formula, were it not for the ' before it.
		constexpr bool IsFormula(std::string_view Text) noexcept
		{
			Text.remove_prefix(std::min(Text.find_first_not_of('\''), Text.size()));
			return !Text.empty() && Strata::HasPart(std::string_view("=+-@\t\r"), Text.front());
		}

#ifdef _WIN32
		// A text of some code page as Windows' own calls take it, and back as UTF-8.
		std::wstring ToWindowsText(TListView<const char> Bytes, unsigned CodePage)
		{
			std::wstring Out(Bytes.size(), L'\0'); // never more characters than bytes
			Out.resize(Bytes.empty() ? 0 : static_cast<size_t>(std::max(0, MultiByteToWideChar(CodePage, 0, Bytes.data(), NumberAs<int>(Bytes.size()), Out.data(), NumberAs<int>(Out.size())))));
			return Out;
		}
		std::string FromWindowsText(const std::wstring& Text)
		{
			std::string Out(Text.size() * 3, '\0');
			Out.resize(Text.empty() ? 0 : static_cast<size_t>(std::max(0, WideCharToMultiByte(CP_UTF8, 0, Text.data(), NumberAs<int>(Text.size()), Out.data(), NumberAs<int>(Out.size()), nullptr, nullptr))));
			return Out;
		}
#endif

		// Text in UTF-16 or in Windows' western code page, as Excel saves CSV, made UTF-8. What that takes is counted in `Held`: a
		// character on its way is two bytes for one or two in the file, and has room for three.
		std::string AsUtf8(std::string_view Bytes, FWorkMeasure::FHeld& Held)
		{
			const bool bLittle = Bytes.starts_with(std::string_view("\xFF\xFE"));
			const bool bBig = Bytes.starts_with(std::string_view("\xFE\xFF"));
			const bool bIsUtf8 = IsUtf8(Bytes);
			Held.Count((bIsUtf8 ? 1 : 5) * Bytes.size());
			std::string Out;
			if (bIsUtf8)
			{
				Out = Bytes;
				return Out;
			}
#ifdef _WIN32
			if (!bLittle && !bBig)
			{
				Out = FromWindowsText(ToWindowsText(Bytes, 1252));
				return Out;
			}
			std::wstring Text;
			for (size_t At = 2; At + 1 < Bytes.size(); At += 2)
			{
				const unsigned First = NumberCutTo<unsigned char>(Bytes.at(At));
				const unsigned Second = NumberCutTo<unsigned char>(Bytes.at(At + 1));
				Text += NumberCutTo<wchar_t>(bLittle ? First | Second << 8U : Second | First << 8U);
			}
			Out = FromWindowsText(Text);
#else
			const iconv_t Converter = iconv_open("UTF-8", bLittle || bBig ? "UTF-16" : "WINDOWS-1252");
			if (Converter != std::bit_cast<iconv_t>(intptr_t{-1})) // bytes: what iconv_open() gives for none, a number as a pointer
			{
				std::string From(Bytes);
				Out.resize(From.size() * 3);
				char *In = From.data(), *To = Out.data();
				size_t InLeft = From.size(), ToLeft = Out.size();
				iconv(Converter, &In, &InLeft, &To, &ToLeft);
				iconv_close(Converter);
				Out.resize(Out.size() - ToLeft);
			}
#endif
			return Out;
		}

		// The characters that may stand between values, in the order a tie is settled: a comma last.
		constexpr std::array<char, 4> SeparatorChoices{{';', '\t', '|', ','}};

		// How often each of `SeparatorChoices` stands on each of the first ten lines, outside quotes.
		std::vector<std::array<size_t, 4>> SeparatorCountsIn(std::string_view Text)
		{
			std::vector<std::array<size_t, 4>> Rows;
			std::array<size_t, 4> Current{};
			bool bQuoted = false;
			bool bStarts = true;
			bool bHasText = false; // a quote counts where a value starts: see ParseCsv
			size_t Lines = 0;
			for (size_t At = 0; At < Text.size() && Lines < 10; ++At)
			{
				const char Character = Text.at(At);
				if (Character != '\r' && Character != '\n')
				{
					bHasText = true;
				}
				if (Text.substr(At).starts_with("\"\""))
				{
					++At; // two of them are one that belongs to the text, or a text with nothing in it
					continue;
				}
				bQuoted = Character == '"' ? !bQuoted && bStarts : bQuoted;
				bStarts = Strata::HasPart(std::string_view(",;\t|\n"), Character);
				if (bQuoted)
				{
					continue;
				}
				if (Character == '\n')
				{
					++Lines;
					if (bHasText)
					{
						Rows.push_back(Current);
					}
					Current = {};
					bHasText = false;
					continue;
				}
				const auto AtChoice = std::ranges::find(SeparatorChoices, Character);
				if (AtChoice != SeparatorChoices.end())
				{
					Current.at(NumberAs<size_t>(AtChoice - SeparatorChoices.begin())) += 1;
				}
			}
			if (bHasText)
			{
				Rows.push_back(Current);
			}
			return Rows;
		}

		// Whether this choice stands the same positive number of times on every one of the lines.
		bool SameOnEveryLine(const std::vector<std::array<size_t, 4>>& Rows, size_t Choice)
		{
			const size_t First = Rows.empty() ? 0 : Rows.front().at(Choice);
			return First > 0 && std::ranges::all_of(Rows, [&](const std::array<size_t, 4>& Row)
			{ return Row.at(Choice) == First; });
		}

		// The choice there are most of over all lines; as many as a comma: the other wins.
		size_t MostFrequentChoice(const std::vector<std::array<size_t, 4>>& Rows)
		{
			const auto TotalOf = [&](size_t Choice)
			{
				size_t Sum = 0;
				for (const std::array<size_t, 4>& Row : Rows)
				{
					Sum += Row.at(Choice);
				}
				return Sum;
			};
			size_t BestChoice = 3;
			size_t BestCount = TotalOf(3);
			for (size_t Choice = 0; Choice < 3; ++Choice)
			{
				const size_t Count = TotalOf(Choice);
				if (Count > BestCount || (BestChoice == 3 && Count > 0 && Count == BestCount))
				{
					BestCount = Count;
					BestChoice = Choice;
				}
			}
			return BestChoice;
		}

		// The character that stands between the values: the one that stands as often on each of the first
		// lines, outside quotes. A comma that stands as often as a semicolon belongs to numbers like 2,5;
		// only when no separator keeps one count on every line, the one there are most of.
		char SeparatorIn(std::string_view Text)
		{
			const std::vector<std::array<size_t, 4>> Rows = SeparatorCountsIn(Text);
			size_t BestChoice = SeparatorChoices.size(); // none yet
			for (size_t Choice = 0; Choice < 3; ++Choice)
			{
				if (SameOnEveryLine(Rows, Choice) && (BestChoice == SeparatorChoices.size() || Rows.front().at(Choice) > Rows.front().at(BestChoice)))
				{
					BestChoice = Choice;
				}
			}
			if (BestChoice < SeparatorChoices.size())
			{
				return SeparatorChoices.at(BestChoice);
			}
			return SameOnEveryLine(Rows, 3) ? ',' : SeparatorChoices.at(MostFrequentChoice(Rows));
		}

	} // namespace

	std::string NumberText(double Value)
	{
		std::array<char, 64> Digits{};
		char* const Last = std::to_address(Digits.end());
		const double Size = std::fabs(Value);
		const bool bPlain = Size >= 1e-6 && Size < 1e21; // as people write numbers; the others as 1e+30
		const std::to_chars_result End = bPlain ? std::to_chars(Digits.data(), Last, Value, std::chars_format::fixed) : std::to_chars(Digits.data(), Last, Value);
		return {Digits.data(), End.ptr};
	}

	bool SameWord(std::string_view One, std::string_view Other)
	{
#ifdef _WIN32
		const std::wstring First = ToWindowsText(One, CP_UTF8);
		const std::wstring Second = ToWindowsText(Other, CP_UTF8);
		return CompareStringOrdinal(First.data(), NumberAs<int>(First.size()), Second.data(), NumberAs<int>(Second.size()), TRUE) == CSTR_EQUAL;
#else
		static const locale_t FromWindowsText = newlocale(LC_CTYPE_MASK, "C.UTF-8", nullptr);
		const auto Small = [](std::string_view Text)
		{
			std::wstring Out;
			std::mbstate_t State{};
			const locale_t Before = uselocale(FromWindowsText);
			for (size_t At = 0; At < Text.size();)
			{
				wchar_t Character = 0;
				const std::string_view Rest = Text.substr(At);
				const size_t Took = std::mbrtowc(&Character, Rest.data(), Rest.size(), &State);
				if (Took == 0 || Took > Text.size())
				{
					break;
				}
				Out += static_cast<wchar_t>(std::towlower(static_cast<std::wint_t>(Character)));
				At += Took;
			}
			uselocale(Before);
			return Out;
		};
		return Small(One) == Small(Other);
#endif
	}

	size_t BytesOfRow(const FRow& Row) noexcept
	{
		size_t Sum = sizeof(FRow);
		for (const FCell& Cell : Row)
		{
			Sum += sizeof(FCell) + Cell.Text.size();
		}
		return Sum;
	}

	namespace
	{

		class FCsvWriter final : public ISheetWriter
		{
		public:
			FCsvWriter() = default;
			FCsvWriter(const FCsvWriter&) = delete;
			FCsvWriter& operator=(const FCsvWriter&) = delete;
			FCsvWriter(FCsvWriter&&) = delete;
			FCsvWriter& operator=(FCsvWriter&&) = delete;
			~FCsvWriter() override = default;
			void Add(FRow Row) override
			{
				std::string_view Before;
				for (const FCell& Cell : Row)
				{
					Out.Add(Before);
					Before = ",";
					AddCell(Cell);
				}
				Out.Add("\r\n");
			}
			std::string Finish() override
			{
				return Out.Take();
			}

		private:
			FCountedBytes Out{"\xEF\xBB\xBF"}; // Excel takes a file without it for its own code page

			void AddCell(const FCell& Cell)
			{
				// As Odoo does: a text starting with one of these would be run as a formula by whoever opens the file.
				// One that has a ' there already gets another, so that reading takes off the right one.
				const bool bFormula = Cell.Kind == FCell::EKind::Text && IsFormula(Cell.Text);
				std::string_view Text = Cell.Text;
				if (Cell.Kind == FCell::EKind::Logical)
				{
					Text = Cell.Text == "1" ? "TRUE" : "FALSE";
				}
				const std::string_view Mark = Text.find_first_of(",\"\r\n;") == std::string_view::npos ? "" : "\"";
				Out.Add(Mark);
				Out.Add(bFormula ? "'" : "");
				for (size_t Quote = Text.find('"'); Quote != std::string_view::npos; Quote = Text.find('"'))
				{ // each is written twice
					Out.Add(Text.substr(0, Quote + 1));
					Out.Add("\"");
					Text.remove_prefix(Quote + 1);
				}
				Out.Add(Text);
				Out.Add(Mark);
			}
		};

	} // namespace

	std::unique_ptr<ISheetWriter> WriteCsv()
	{
		return std::make_unique<FCsvWriter>();
	}

	void RefuseUnknownFile()
	{
		throw FError(NSLOCTEXT("Sheets", "NotExcel", "This is not an Excel workbook (.xlsx) and not a CSV file."));
	}

	FBook Read(std::string_view Bytes, const std::string& Sheet, char Separator)
	{
		if (Bytes.starts_with(std::string_view("\xD0\xCF\x11\xE0")))
		{
			throw FError(NSLOCTEXT("Sheets", "OldExcel", "This is a workbook of Excel 97-2003, or one with a password. Save it as .xlsx without a password and choose that."));
		}
		FBook Out;
		if (Bytes.starts_with(std::string_view("PK")))
		{
			Out = ReadWorkbook(Bytes, Sheet);
			return Out;
		}
		FWorkMeasure::FHeld Held; // the file's text, until it is rows
		std::string Text = AsUtf8(Bytes, Held);
		Text.erase(0, Text.starts_with(std::string_view("\xEF\xBB\xBF")) ? 3 : 0);
		if (Strata::HasPart(Text, '\0'))
		{
			RefuseUnknownFile();
		}
		Out.Separator = (Separator != 0) ? Separator : SeparatorIn(Text);
		const auto Ends = std::ranges::count_if(Text, [&](char Character) noexcept
		{ return Character == Out.Separator || Character == '\n'; });
		FWorkMeasure::CountAnswer(Text.size() + BytesOfCells(std::min(static_cast<size_t>(Ends) + 1, MostCells))); // before they are made
		Out.Rows = ParseCsv(Text, Out.Separator, true, MostCells);
		size_t Cells = 0;
		for (std::vector<std::string>& Row : Out.Rows)
		{
			Cells += Row.size() + 1;
			for (std::string& Cell : Row)
			{
				Cell.erase(0, Cell.starts_with('\'') && IsFormula(Cell) ? 1 : 0); // as WriteCsv put it there
			}
		}
		if (Out.Rows.size() > MostRows || Cells > MostCells) // untested (> as >=): one row or cell more or less
		{
			throw FError(NSLOCTEXT("Sheets", "TooBigCsv", "This file is too large to read in one go; split it into several files."));
		}
		return Out;
	}

} // namespace Strata::Core::Sheets
