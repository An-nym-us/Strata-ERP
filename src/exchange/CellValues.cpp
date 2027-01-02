// Reading values out of the texts of cells (CellValues.h), as people and their programs write them in each country.
#include "Strata/Sdk.h"
#include "basics/OutsideJson.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "exchange/CellValues.h"
#include "exchange/Exchange.h"
#include "exchange/ImportParts.h"
#include "exchange/Sheets.h"
#include "models/Field.h"
#include "models/ModelClass.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <system_error>
#include <vector>

#define LOCTEXT_NAMESPACE "Exchange"

namespace Strata::Server::Exchange
{
	using namespace Strata::Core;

	namespace
	{
		using Sheets::SameWord;

		constexpr int64_t HourMicros = int64_t{3600} * 1000000;

		// Whether a cell says one of these words, in English or in the language of the work.
		// What a refusal says of a cell: its beginning, as a file may hold millions of letters in one, and hundreds of such cells.
		std::string Beginning(const std::string& Said)
		{
			constexpr size_t Most = 80;
			return Said.size() <= Most ? Said : std::string(CutAtLetter(Said, Most)) + "...";
		}

		bool IsOneOfTheseWords(const std::string& Said, std::initializer_list<const char*> Words, std::initializer_list<FLocText> Ours)
		{
			return std::ranges::any_of(Words, [&](const char* Word)
			{ return SameWord(Said, Word); }) ||
			       std::ranges::any_of(Ours, [&](const FLocText& Word)
			{ return SameWord(Said, Word.ToString()); });
		}

		bool YesOrNo(const std::string& Said)
		{
			if (IsOneOfTheseWords(Said, {"1", "true", "yes", "x"}, {LOCTEXT("Yes", "yes"), LOCTEXT("True", "true")}))
			{
				return true;
			}
			if (IsOneOfTheseWords(Said, {"0", "false", "no"}, {LOCTEXT("No", "no"), LOCTEXT("False", "false")}))
			{
				return false;
			}
			throw FError(FLocText::Format(LOCTEXT("NotYesNo", "'{0}' is neither yes nor no"), Beginning(Said)));
		}

		// The choice of a selection field a cell names: by what is kept, or by what is shown, in English or the language of the work.
		std::string ChoiceOf(const FModelClass* Model, const FField& Field, const std::string& Said)
		{
			for (const auto& [Choice, Shown] : Field.Selection)
			{
				if (Said == Choice || SameWord(Said, Shown) || SameWord(Said, DeclaredText(Model, "selection." + NameToText(Field.Name) + "." + Choice, Shown)))
				{
					return Choice;
				}
			}
			throw FError(FLocText::Format(LOCTEXT("NoChoice", "'{0}' is not one of the choices"), Beginning(Said)));
		}

		FJson JsonOf(const std::string& Said)
		{
			FJson Document = ReadOutsideJson(Said);
			if (Document.is_discarded())
			{
				throw FError(FLocText::Format(LOCTEXT("NotJson", "'{0}' is not JSON"), Beginning(Said)));
			}
			return Document;
		}

		// The numbers of a day written with / . or - between them, three at the most; `Rest` keeps what follows them.
		std::vector<int> NumbersOfDay(std::string_view& Rest)
		{
			std::vector<int> Parts;
			while (!Rest.empty() && Parts.size() < 3)
			{
				int Part = 0;
				const FNumberRead Read = ReadNumber(Rest, Part);
				if (Read.Error != std::errc() || Part < 0 || (Parts.size() < 2 && (Read.bWholeText || !Strata::HasPart(std::string_view("/.-"), Rest.at(Read.Length)))))
				{
					break;
				}
				Parts.push_back(Part);
				Rest.remove_prefix(Read.Length + (Parts.size() < 3 ? 1 : 0));
			}
			return Parts;
		}
	} // namespace

	// A number as people write it. What parts the thousands is left out: the other of "." and ",",
	// spaces, the Swiss '. It has to stand where thousands are parted, three digits before the next
	// or the end (two in between, as in India), so that 2,5 is never taken for 25.
	double FCellValues::Number(const std::string& Said, bool bPlain) const
	{
		constexpr size_t Longest = 1000; // the longest number there is has 309 digits, and a sign of three bytes between each three
		if (Said.size() > Longest)
		{ // parting the thousands takes longer by the square of the length (538)
			throw FError(FLocText::Format(LOCTEXT("NotNumber", "'{0}' is not a number"), Beginning(Said)));
		}
		std::string Digits = Said;
		const char Point = bPlain ? '.' : Decimal.at(0);
		for (const std::string_view Gap : {"\xC2\xA0", "\xE2\x80\xAF", "'", Point == '.' ? "," : "."}) // the first two: the no-break spaces Excel and Windows write
		{
			for (size_t At = Digits.find(Gap); At != std::string::npos; At = Digits.find(Gap, At))
			{
				Digits.replace(At, Gap.size(), 1, ' ');
			}
		}
		Digits.erase(0, Digits.starts_with('+') ? 1 : 0);
		const size_t Ends = std::min(Digits.find_first_of(std::string(1, Point) + "eE"), Digits.size()); // where the whole number ends
		bool bRight = Digits.find(' ', Ends) == std::string::npos;
		for (size_t At = Digits.find(' '); bRight && At < Ends; At = Digits.find(' ', At + 1))
		{
			const size_t First = Digits.starts_with('-') ? 1 : 0;
			const size_t Next = std::min(Digits.find(' ', At + 1), Ends) - At - 1; // digits up to the next gap
			bRight = (Next == 3 || (Next == 2 && At + Next + 1 < Ends)) && (Digits.find(' ') != At || (At > First && At - First <= 3 && Digits.at(First) != '0'));
		}
		std::erase(Digits, ' ');
		std::ranges::replace(Digits, Point, '.');
		double Value = 0;
		if (!bRight || !ReadNumber(Digits, Value).bWholeText || !std::isfinite(Value))
		{
			throw FError(FLocText::Format(LOCTEXT("NotNumber", "'{0}' is not a number"), Beginning(Said)));
		}
		return Value;
	}

	// A day as the file writes it, made "2026-12-31". What is already so is taken in every setting.
	std::string FCellValues::Day(const std::string& Said) const
	{
		FDateValue Out;
		if (FDateValue::Parse(Said, Out))
		{
			return Out.ToString();
		}
		std::string_view Rest = Said;
		const std::vector<int> Parts = NumbersOfDay(Rest);
		if (Parts.size() == 3 && Rest.empty())
		{
			const int First = Parts.at(0);
			const int Second = Parts.at(1);
			const int Third = Parts.at(2);
			const int Short = Dates == "iso" ? First : Third;
			const int Year = Dates == "iso" || Short >= 100 ? Short : Short + (Short < 69 ? 2000 : 1900); // two digits: from 1969 to 2068, as Python and so Odoo read them
			const int Month = Dates == "mdy" ? First : Second;
			int Number = Dates == "dmy" ? First : Second;
			if (Dates == "iso")
			{
				Number = Third;
			}
			if (Year >= 1000 && Year <= 9999 && Month <= 12 && Number <= 31 && std::chrono::year_month_day(std::chrono::year(Year), std::chrono::month(NumberAs<unsigned>(Month)), std::chrono::day(NumberAs<unsigned>(Number))).ok())
			{
				return FDateValue::Of(Year, Month, Number).ToString();
			}
		}
		throw FError(FLocText::Format(LOCTEXT("NotDate", "'{0}' is not a date"), Beginning(Said)));
	}

	// The same with a time after it, made UTC: "9:30", "9:30 PM", "09:30:00", on the person's clock, or
	// with how far it is from UTC behind it, "09:30:00Z", "09:30+02:00".
	std::string FCellValues::Moment(const std::string& Said) const
	{
		const size_t Space = Said.find_first_of(" T");
		std::string Time = Space == std::string::npos ? "00:00" : TrimmedCell(Said.substr(Space + 1));
		const auto Takes = [&](std::string_view End)
		{
			const bool bThere = Time.size() > End.size() && SameWord(std::string_view(Time).substr(Time.size() - End.size()), End); // untested (> as >=): nothing but PM is no time either way
			Time = bThere ? TrimmedCell(std::string_view(Time).substr(0, Time.size() - End.size())) : Time;
			return bThere;
		};
		const bool bLate = Takes("PM");
		const bool bHalf = Takes("AM") || bLate;
		const bool bUtc = Takes("Z");
		const size_t Sign = Time.find_first_of("+-");
		std::string Off = Sign == std::string::npos ? "+0000" : Time.substr(Sign); // "+02:00", "+0200" or "+02"
		std::erase(Off, ':');
		Off += Off.size() == 3 ? "00" : "";
		Time = (Time.find(':') == 1 ? "0" : "") + TrimmedCell(Time.substr(0, Sign));
		FDatetimeValue At;
		FDatetimeValue Shift;
		bool bRight = FDatetimeValue::Parse(Day(Said.substr(0, Space)) + " " + Time, At);
		bRight = bRight && Off.size() == 5 && FDatetimeValue::Parse("1970-01-01 " + Off.substr(1, 2) + ":" + Off.substr(3), Shift);
		const int64_t Hour = (((At.Micros / HourMicros) % 24) + 24) % 24;
		if (!bRight || (bHalf && (Hour < 1 || Hour > 12)))
		{
			throw FError(FLocText::Format(LOCTEXT("NotMoment", "'{0}' is not a date and time"), Beginning(Said)));
		}
		At.Micros += bHalf ? (int64_t{bLate ? 12 : 0} - (Hour == 12 ? 12 : 0)) * HourMicros : 0;
		At.Micros -= Off.starts_with('-') ? -Shift.Micros : Shift.Micros;
		if ((Clock != nullptr) && !bUtc && Sign == std::string::npos)
		{
			At.Micros = Clock->to_sys(std::chrono::local_time<std::chrono::microseconds>(std::chrono::microseconds(At.Micros)), std::chrono::choose::earliest).time_since_epoch().count();
		}
		return At.ToString();
	}

	int64_t FCellValues::Whole(const std::string& Said, bool bPlain) const
	{
		const double Value = Number(Said, bPlain);
		if (!(std::fabs(Value) <= 9007199254740992.0) || Value > std::floor(Value)) // past 2 to the 53rd a number in a sheet is no longer exact
		{
			throw FError(FLocText::Format(LOCTEXT("NotWhole", "'{0}' is not a whole number"), Beginning(Said)));
		}
		return static_cast<int64_t>(Value);
	}

	FJson FCellValues::ValueOf(const FModelClass* Model, const FField& Field, const std::string& Said, bool bNumber) const
	{
		switch (Field.Type)
		{
			case ST_F_BOOL:
				return YesOrNo(Said);
			case ST_F_INT:
				return Whole(Said, bNumber);
			case ST_F_FLOAT:
			case ST_F_MONETARY:
				return Number(Said, bNumber);
			case ST_F_DATE:
				return Day(Said.substr(0, Said.find_first_of(" T")));
			case ST_F_DATETIME:
				return Moment(Said);
			case ST_F_SELECTION:
				return ChoiceOf(Model, Field, Said);
			case ST_F_JSON:
				return JsonOf(Said);
			case ST_F_ONE2MANY: // by name only what is there already could be meant, and that belongs to another record
				throw FError(LOCTEXT("LinesByField", "Give the lines field by field: a column for each, like 'line_ids/name'"));
			default:
				return Said;
		}
	}

} // namespace Strata::Server::Exchange

#undef LOCTEXT_NAMESPACE
