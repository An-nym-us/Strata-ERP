// What a field can hold: a value brought to the type its field keeps, or refused with a reason.
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "models/Field.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>

namespace Strata::Core
{

	const char* TypeName(uint32_t Type) noexcept
	{
		switch (Type)
		{
			case ST_F_BOOL:
				return "boolean";
			case ST_F_INT:
				return "integer";
			case ST_F_FLOAT:
				return "float";
			case ST_F_CHAR:
				return "char";
			case ST_F_TEXT:
				return "text";
			case ST_F_SELECTION:
				return "selection";
			case ST_F_MANY2ONE:
				return "many2one";
			case ST_F_ONE2MANY:
				return "one2many";
			case ST_F_MANY2MANY:
				return "many2many";
			case ST_F_DATE:
				return "date";
			case ST_F_DATETIME:
				return "datetime";
			case ST_F_MONETARY:
				return "monetary";
			case ST_F_HTML:
				return "html";
			case ST_F_BINARY:
				return "binary";
			case ST_F_JSON:
				return "json";
			case ST_F_REFERENCE:
				return "reference";
			default:
				return "?";
		}
	}

	bool HasChoice(const FField& Field, std::string_view Choice)
	{
		return std::ranges::any_of(Field.Selection, [&](const auto& ValueAndLabel) noexcept
		{ return ValueAndLabel.first == Choice; });
	}

	char KindLetter(uint32_t Type) noexcept
	{
		switch (Type)
		{
			case ST_F_FLOAT:
			case ST_F_MONETARY:
				return 'f';
			case ST_F_CHAR:
			case ST_F_TEXT:
			case ST_F_SELECTION:
			case ST_F_HTML:
			case ST_F_BINARY:
			case ST_F_JSON:
			case ST_F_REFERENCE:
				return 's';
			default:
				return 'i';
		}
	}

	std::string FReferred::Text() const
	{
		return Model + "," + std::to_string(Id);
	}

	bool FReferred::Parse(std::string_view Text, FReferred& Out)
	{
		const size_t Comma = Text.find(',');
		if (Comma == std::string_view::npos || Comma == 0)
		{
			return false;
		}
		const std::string_view Number = Text.substr(Comma + 1);
		Out.Model = Text.substr(0, Comma);
		Out.Id = 0; // and stays so when the number is none, or too big
		return ReadNumber(Number, Out.Id).bWholeText && Out.Id > 0;
	}

	// The kinds of value ConvertToFieldType() tells apart. Each gives false, and why, for what does not fit.
	namespace
	{
		bool Refused(std::string& ErrorText, std::string Why) noexcept
		{
			ErrorText = std::move(Why);
			return false;
		}

		// What a field that holds a whole number says of a value that is none.
		const char* WholeWanted(uint32_t Type) noexcept
		{
			if (Type == ST_F_BOOL)
			{
				return "expects true or false";
			}
			return Type == ST_F_INT ? "expects a whole number" : "expects a record id";
		}

		bool ConvertWhole(uint32_t Type, const FVal& In, FVal& Out, std::string& ErrorText)
		{
			const bool bWithinWhole = In.FloatValue >= -0x1p63 && In.FloatValue < 0x1p63; // what is no number is not
			const bool bBeyondWhole = In.Type == ST_FLOAT && !bWithinWhole;
			// A link is given as a record's number, or as false for none (as Odoo writes it). Whatever else holds a number, a
			// true above all, is no record's: read as one it would link record 1, unasked (530).
			const bool bNoRecord = Type == ST_F_MANY2ONE && In.Type != ST_INT && In.Type != ST_REF && (In.Type != ST_BOOL || In.IntValue != 0);
			if (In.Type == ST_STR || bNoRecord || (Type == ST_F_INT && bBeyondWhole))
			{
				return Refused(ErrorText, WholeWanted(Type));
			}
			if (Type == ST_F_BOOL)
			{
				Out.Type = ST_BOOL;
				Out.IntValue = static_cast<int64_t>(In.Type == ST_FLOAT ? !Detail::IsNothing(In.FloatValue) : In.IntValue != 0);
			}
			else if (Type == ST_F_INT)
			{
				Out.Type = ST_INT;
				Out.IntValue = In.Type == ST_FLOAT ? static_cast<int64_t>(In.FloatValue) : In.IntValue;
			}
			else if (In.IntValue > 0)
			{
				Out.Type = ST_REF;
				Out.IntValue = In.IntValue;
			}
			return true;
		}

		bool ConvertNumber(const FField& Field, const FVal& In, FVal& Out, std::string& ErrorText)
		{
			if (In.Type != ST_FLOAT && In.Type != ST_INT && In.Type != ST_BOOL)
			{
				return Refused(ErrorText, "expects a number");
			}
			if (!std::isfinite(In.Num()))
			{ // a total over a column that held one would be none either (567)
				return Refused(ErrorText, "expects a finite number");
			}
			Out.Type = ST_FLOAT;
			Out.FloatValue = RoundDigits(In.Num(), Field.Digits);
			return true;
		}

		// The days a field can hold, as in Odoo: those written with a year of four digits. What is worked out to lie further away
		// ("in 9,999,999,999 days") is the first or the last of them; past them PostgreSQL has no day either, but "infinity" (936).
		constexpr int64_t FirstDay = FDateValue::Of(1, 1, 1).Days;
		constexpr int64_t LastDay = FDateValue::Of(9999, 12, 31).Days;

		int64_t WithinDays(int64_t Micros) noexcept
		{
			return std::clamp(Micros, FirstDay * Detail::MicrosPerDay, ((LastDay + 1) * Detail::MicrosPerDay) - 1);
		}

		bool ConvertDate(const FVal& In, FVal& Out, std::string& ErrorText)
		{
			FDateValue Date;
			if (In.Type == ST_DATE)
			{
				Date.Days = In.IntValue;
			}
			else if (In.Type == ST_DATETIME)
			{
				Date = FDatetimeValue{WithinDays(In.IntValue)}.Date();
			}
			else if (In.Type != ST_STR || !FDateValue::Parse(In.StringValue, Date) || Date.Days < FirstDay)
			{
				return Refused(ErrorText, "expects a date, like 2026-12-31");
			}
			Out.Type = ST_DATE;
			Out.IntValue = std::clamp(Date.Days, FirstDay, LastDay);
			return true;
		}

		bool ConvertMoment(const FVal& In, FVal& Out, std::string& ErrorText)
		{
			FDatetimeValue Moment;
			if (In.Type == ST_DATETIME)
			{
				Moment.Micros = In.IntValue;
			}
			else if (In.Type == ST_DATE)
			{
				Moment.Micros = std::clamp(In.IntValue, FirstDay, LastDay) * Detail::MicrosPerDay;
			}
			else if (In.Type != ST_STR || !FDatetimeValue::Parse(In.StringValue, Moment) || Moment.Micros < FirstDay * Detail::MicrosPerDay)
			{
				return Refused(ErrorText, "expects a date and time, like 2026-12-31 23:59:59");
			}
			Out.Type = ST_DATETIME;
			Out.IntValue = WithinDays(Moment.Micros);
			return true;
		}

		bool ConvertReference(const FField& Field, const FVal& In, FVal& Out, std::string& ErrorText)
		{
			FReferred To;
			if (!FReferred::Parse(In.StringValue, To))
			{
				return Refused(ErrorText, "expects a model and a record id, like \"res.partner,5\"");
			}
			if (!HasChoice(Field, To.Model))
			{
				return Refused(ErrorText, "does not link to '" + To.Model + "'");
			}
			Out.Type = ST_STR;
			Out.StringValue = To.Text();
			return true;
		}

		bool ConvertText(const FField& Field, const FVal& In, FVal& Out, std::string& ErrorText)
		{
			if (In.Type != ST_STR)
			{
				return Refused(ErrorText, "expects text");
			}
			if (Strata::HasPart(In.StringValue, '\0'))
			{ // PostgreSQL would keep it only up to there, with no word of it: said here for a default that is declared too
				return Refused(ErrorText, "takes UTF-8 text without zero bytes");
			}
			Out = In;
			if ((Field.Size != 0U) && Out.StringValue.size() > Field.Size)
			{ // cut to its size, counted in characters, never inside one
				size_t At = 0;
				for (uint32_t Count = 0; At < Out.StringValue.size() && Count < Field.Size; ++Count)
				{
					for (++At; At < Out.StringValue.size() && (static_cast<unsigned char>(Out.StringValue.at(At)) & 0xC0U) == 0x80; ++At)
					{
					}
				}
				Out.StringValue.resize(At);
			}
			return true;
		}
	} // namespace

	bool ConvertToFieldType(const FField& Field, const FVal& In, FVal& Out, std::string& ErrorText)
	{
		Out = FVal{};
		if (IsMany(Field.Type))
		{
			return Refused(ErrorText, "expects a list of record ids");
		}
		if (In.IsNull())
		{
			return true;
		}
		if (In.Type == ST_ENVREF)
		{ // read as a plain number it would be a record id: user 1, company 3
			return Refused(ErrorText, "was given a stand-in for the user (UserId, UserPartner, UserCompany, UserCompanies), which only a record rule can hold");
		}
		switch (Field.Type)
		{
			case ST_F_BOOL:
			case ST_F_INT:
			case ST_F_MANY2ONE:
				return ConvertWhole(Field.Type, In, Out, ErrorText);
			case ST_F_FLOAT:
			case ST_F_MONETARY:
				return ConvertNumber(Field, In, Out, ErrorText);
			case ST_F_DATE:
				return ConvertDate(In, Out, ErrorText);
			case ST_F_DATETIME:
				return ConvertMoment(In, Out, ErrorText);
			case ST_F_REFERENCE:
				return ConvertReference(Field, In, Out, ErrorText);
			case ST_F_BINARY:
				if (!In.IsText())
				{
					return Refused(ErrorText, "expects bytes");
				}
				Out = In;
				Out.Type = ST_BYTES;
				return true;
			case ST_F_JSON:
				if (!NormalizeJson(In.StringValue, Out.StringValue))
				{
					return Refused(ErrorText, "expects JSON");
				}
				Out.Type = ST_STR;
				return true;
			case ST_F_SELECTION:
				if (In.Type != ST_STR)
				{
					return Refused(ErrorText, "expects one of its choices");
				}
				Out = In;
				return HasChoice(Field, In.StringValue) || Refused(ErrorText, "does not have the choice '" + In.StringValue + "'");
			default:
				return ConvertText(Field, In, Out, ErrorText);
		}
	}

} // namespace Strata::Core
