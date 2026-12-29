// Whole tables as files at once, as tests want them; the program writes them row after row (exchange/Sheets.h).
#pragma once

#include <exchange/Sheets.h>

namespace Strata::Core::Sheets
{

	inline std::string FileOf(ISheetWriter& Writer, const std::vector<FRow>& Rows)
	{
		for (const FRow& Row : Rows)
		{
			Writer.Add(Row);
		}
		return Writer.Finish();
	}
	inline std::string ToXlsx(const std::string& Title, const std::vector<FRow>& Rows, bool bHeader = true)
	{
		return FileOf(*WriteXlsx(Title, Rows.size(), bHeader), Rows);
	}
	inline std::string ToCsv(const std::vector<FRow>& Rows)
	{
		return FileOf(*WriteCsv(), Rows);
	}

} // namespace Strata::Core::Sheets
