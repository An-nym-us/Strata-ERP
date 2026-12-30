// An Excel workbook: a zip of XML files (ECMA-376). miniz opens the zip and pugixml the XML; what only the two files that
// write and read one share is here.
#pragma once

#include "exchange/Sheets.h"

#include <Strata/Sdk.h>

namespace Strata::Core::Sheets
{

	inline constexpr int64_t DayMicros = int64_t{86400} * 1000000;
	// The day Excel's 1900 system counts from; 1904 is four years and a day later. Excel counts a 1900-02-29 that never
	// was as serial 60, so serials 1 to 59 are a day later than this day count gives and serial 60 is read as 1900-02-28.
	inline constexpr int64_t Epoch = std::chrono::sys_days(std::chrono::year(1899) / 12 / 30).time_since_epoch().count();

	// Reads one sheet of a workbook, given as the bytes of its file: the one called `Wanted`, or the first when that is empty.
	FBook ReadWorkbook(std::string_view Bytes, const std::string& Wanted);
	// Refuses a file that is neither a workbook nor text.
	[[noreturn]] void RefuseUnknownFile();

} // namespace Strata::Core::Sheets
