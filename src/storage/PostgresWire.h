// PostgreSQL's binary form of the column types Strata's tables have: what COPY ... (FORMAT binary)
// takes in, what a query answers in when asked for it, and a list of ids as a statement's parameter.
// Every number is big-endian; the forms are those of PostgreSQL's own *_send and *_recv functions.
// libpq carries all of it; nothing here speaks to the server.
#pragma once

#include "basics/Crypto.h"
#include "storage/PostgresSql.h"
#include "storage/Store.h"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <memory>
#include <optional>
#include <ranges>
#include <string_view>
#include <utility>

namespace Strata::Core::Wire
{
	// The column types Odoo itself uses, so a table reads the same from either side.
	inline FWrittenSql SqlType(uint32_t Ftype, int Digits = -1) noexcept
	{
		switch (Ftype)
		{
			case ST_F_BOOL:
				return {"boolean"};
			case ST_F_INT:
			case ST_F_MANY2ONE:
				return {"bigint"};
			case ST_F_FLOAT:
				return Digits >= 0 ? FWrittenSql("numeric") : FWrittenSql("double precision");
			case ST_F_MONETARY:
				return {"numeric"};
			case ST_F_DATE:
				return {"date"};
			case ST_F_DATETIME:
				return {"timestamp"};
			case ST_F_BINARY:
				return {"bytea"};
			case ST_F_JSON:
				return {"jsonb"};
			default:
				return {"text"};
		}
	}

	// PostgreSQL counts from 2000-01-01, Strata from 1970-01-01.
	inline constexpr int64_t EpochDays = 10957, EpochMicros = EpochDays * 86400000000;

	// A moment as PostgreSQL keeps it, as Strata does, and back. Its infinities are Strata's furthest moments, which a moment
	// too far away becomes (FDatetimeValue::AddSeconds); what lies past them is one of them, never a number that overflows (419).
	constexpr int64_t MomentFromWire(int64_t Micros)
	{
		if (Micros == INT64_MIN)
		{
			return INT64_MIN;
		}
		return Micros > INT64_MAX - EpochMicros ? INT64_MAX : Micros + EpochMicros;
	}
	constexpr int64_t MomentToWire(int64_t Micros)
	{
		if (Micros == INT64_MAX)
		{
			return INT64_MAX;
		}
		return Micros < INT64_MIN + EpochMicros ? INT64_MIN : Micros - EpochMicros;
	}

	// The furthest days Strata keeps, those of its furthest moments, so that every day is also a moment: PostgreSQL's
	// infinities of a date, and what lies past them is one of them, as for a moment (419).
	inline constexpr int64_t MostDays = INT64_MAX / 86400000000, LeastDays = INT64_MIN / 86400000000;
	constexpr int64_t DayFromWire(int32_t Days)
	{
		if (Days >= MostDays - EpochDays)
		{
			return MostDays;
		}
		return Days <= LeastDays - EpochDays ? LeastDays : Days + EpochDays;
	}
	constexpr int32_t DayToWire(int64_t Days)
	{
		if (Days >= MostDays)
		{
			return INT32_MAX;
		}
		return Days <= LeastDays ? INT32_MIN : NumberAs<int32_t>(Days - EpochDays);
	}
	// PostgreSQL's infinities written out, as the furthest values Strata keeps (419); none for any other text.
	constexpr std::optional<int64_t> InfinityFromText(std::string_view Text, int64_t Most, int64_t Least)
	{
		if (Text == "infinity")
		{
			return Most;
		}
		return Text == "-infinity" ? std::optional<int64_t>(Least) : std::nullopt;
	}

	// A day and a moment in the text form PostgreSQL reads: the furthest are its infinities, as in DayToWire and MomentToWire (419).
	inline std::string DayAsText(int64_t Days)
	{
		if (Days >= MostDays)
		{
			return "infinity";
		}
		return Days <= LeastDays ? "-infinity" : FDateValue{Days}.ToString();
	}
	inline std::string MomentAsText(int64_t Micros)
	{
		if (Micros == INT64_MAX)
		{
			return "infinity";
		}
		return Micros == INT64_MIN ? "-infinity" : FDatetimeValue{Micros}.ToString();
	}

	// A value in the text form PostgreSQL reads; not for null.
	inline std::string AsText(const FVal& Value)
	{
		switch (Value.Type)
		{
			case ST_BOOL:
				return (Value.IntValue != 0) ? "t" : "f";
			case ST_INT:
			case ST_REF:
				return std::to_string(Value.IntValue);
			case ST_FLOAT:
			{ // the shortest text that names this very number: 0.1 is kept as 0.1 in a numeric column
				std::array<char, 40> Buffer{};
				return {Buffer.data(), std::to_chars(Buffer.data(), std::to_address(Buffer.end()), Value.FloatValue).ptr};
			}
			case ST_DATE:
				return DayAsText(Value.IntValue);
			case ST_DATETIME:
				return MomentAsText(Value.IntValue);
			case ST_BYTES:
			{ // bytea reads its bytes as hexadecimal after "\x"
				return "\\x" + Crypto::Hex(Value.StringValue);
			}
			default:
				return Value.StringValue;
		}
	}

	enum class EForm : uint8_t
	{
		Other, // a type this file does not know: the value travels as text
		Bool,
		Int8,
		Float8,
		Numeric,
		Text,
		Date,
		Timestamp,
		Bytes,
		Json
	};

	// The form of a column, by its type as PostgreSQL's format_type writes it.
	constexpr EForm FormOf(std::string_view Type) noexcept
	{
		using FNamedForm = std::pair<std::string_view, EForm>;
		constexpr auto Forms = std::to_array<FNamedForm>({{"bigint", EForm::Int8},
		                                                  {"text", EForm::Text},
		                                                  {"boolean", EForm::Bool},
		                                                  {"numeric", EForm::Numeric},
		                                                  {"double precision", EForm::Float8},
		                                                  {"timestamp without time zone", EForm::Timestamp},
		                                                  {"date", EForm::Date},
		                                                  {"bytea", EForm::Bytes},
		                                                  {"jsonb", EForm::Json}});
		const auto Found = std::ranges::find(Forms, Type, &FNamedForm::first);
		return Found == Forms.end() ? EForm::Other : Found->second;
	}

	template <class FNumber>
	void Put(std::string& Out, FNumber Number)
	{
		auto Bits = NumberCutTo<uint64_t>(Number);
		std::array<char, sizeof(FNumber)> Bytes{};
		for (char& Byte : std::views::reverse(Bytes))
		{
			Byte = NumberCutTo<char>(Bits);
			Bits >>= 8U;
		}
		Out.append(Bytes.data(), Bytes.size());
	}

	template <class FNumber>
	FNumber Take(std::string_view From)
	{
		uint64_t Bits = 0;
		for (const char Byte : From.substr(0, sizeof(FNumber)))
		{
			Bits = (Bits << 8U) | NumberCutTo<unsigned char>(Byte);
		}
		return NumberCutTo<FNumber>(Bits);
	}

	// A numeric is written in groups of four decimal digits: how many groups, the place of the first
	// one, the sign, the digits after the point, then the groups.
	inline constexpr uint16_t NumericNegative = 0x4000;

	inline void PutNumeric(std::string& Out, double Value)
	{
		std::array<char, 400> Text{}; // the longest double without an exponent has 309 digits before the point
		const auto Written = std::to_chars(Text.data(), std::to_address(Text.end()), std::fabs(Value), std::chars_format::fixed);
		const std::string_view All(Text.data(), Written.ptr);
		const size_t Point = std::min(All.find('.'), All.size());
		std::string Whole(All.substr(0, Point));
		std::string Part(Point < All.size() ? All.substr(Point + 1) : std::string_view());
		const size_t Scale = Part.size();
		Whole.insert(0, (4 - (Whole.size() % 4)) % 4, '0');
		Part.append((4 - (Part.size() % 4)) % 4, '0');
		const std::string Digits = Whole + Part;
		std::vector<int16_t> Groups;
		for (size_t At = 0; At < Digits.size(); At += 4)
		{
			int16_t Group = 0;
			ReadNumber(std::string_view(Digits).substr(At, 4), Group);
			Groups.push_back(Group);
		}
		int Weight = NumberAs<int>(Whole.size() / 4) - 1;
		size_t First = 0;
		size_t Last = Groups.size();
		for (; First < Last && Groups.at(First) == 0; ++First, --Weight)
		{
		}
		for (; Last > First && Groups.at(Last - 1) == 0; --Last)
		{
		}
		const bool bZero = First == Last;
		Put(Out, NumberAs<int32_t>(8 + (2 * (Last - First))));
		Put(Out, NumberAs<int16_t>(Last - First));
		Put(Out, NumberAs<int16_t>(bZero ? 0 : Weight));
		Put(Out, Value < 0 && !bZero ? NumericNegative : uint16_t{0});
		Put(Out, NumberAs<int16_t>(Scale));
		for (size_t At = First; At < Last; ++At)
		{
			Put(Out, Groups.at(At));
		}
	}

	// What PostgreSQL never sends, groups that are not there or are no four decimal
	// digits, is refused: the answer is not read beyond its end, whoever sent it.
	inline double TakeNumeric(std::string_view From)
	{
		const int Count = From.size() >= 8 ? Take<int16_t>(From) : -1;
		const int Weight = From.size() >= 8 ? Take<int16_t>(From.substr(2)) : 0;
		if (Count < 0 || From.size() != 8 + (2 * NumberAs<size_t>(Count)))
		{
			throw FError("PostgreSQL answered a number Strata cannot read");
		}
		const auto Sign = Take<uint16_t>(From.substr(4));
		if (Sign > NumericNegative)
		{
			return std::nan(""); // or endless: nothing Strata stores
		}
		// As text in between, so that the number read is the one its decimal digits name.
		std::string Text = Sign == NumericNegative ? "-0" : "0";
		for (int At = 0; At < Count; ++At)
		{
			const auto Digits = Take<int16_t>(From.substr(8 + (2 * NumberAs<size_t>(At))));
			if (Digits < 0 || Digits > 9999)
			{
				throw FError("PostgreSQL answered a number Strata cannot read");
			}
			const std::string Group = std::to_string(Digits);
			Text.append(4 - Group.size(), '0').append(Group);
		}
		Text += "e" + std::to_string(4 * (Weight + 1 - Count));
		double Value = 0;
		if (ReadNumber(Text, Value).Error == std::errc::result_out_of_range)
		{ // what that leaves in the value is another thing with every library: 0, or no end (610)
			if (Weight > 0)
			{
				throw FError("the database holds a number here that is larger than Strata can read");
			}
			return 0; // so near to it
		}
		return Value;
	}

	// Adds a text, bytes or jsonb, as PutValue does.
	inline bool PutText(std::string& Out, EForm Form, const FVal& Value)
	{
		// A length that does not fit in four bytes would wrap, and what follows it would be read as other values
		// and rows: such a value goes the other way, where PostgreSQL refuses it (a value has 1 GB at the most).
		if (Value.Type != static_cast<uint32_t>(Form == EForm::Bytes ? ST_BYTES : ST_STR) || Value.StringValue.size() >= size_t{INT32_MAX})
		{
			return false; // untested (without the size): only for a value of 2 GB, beyond what a request may carry
		}
		Put(Out, NumberAs<int32_t>(Value.StringValue.size() + (Form == EForm::Json ? size_t{1} : size_t{0})));
		if (Form == EForm::Json)
		{
			Out += '\1'; // the version of jsonb's form
		}
		Out += Value.StringValue;
		return true;
	}

	// Adds one value, its length first. False: this value has no such form here, and nothing can be sent this way.
	inline bool PutValue(std::string& Out, EForm Form, const FVal& Value)
	{
		if (Value.IsNull())
		{
			Put(Out, int32_t{-1});
			return true;
		}
		const bool bWhole = Value.Type == ST_INT || Value.Type == ST_REF;
		if (Form == EForm::Other)
		{
			return false;
		}
		if (Form == EForm::Bool)
		{
			Put(Out, int32_t{1});
			Out += Value.IntValue != 0 ? '\1' : '\0';
			return Value.Type == ST_BOOL;
		}
		if (Form == EForm::Int8)
		{
			Put(Out, int32_t{8});
			Put(Out, Value.IntValue);
			return bWhole;
		}
		if (Form == EForm::Float8)
		{
			Put(Out, int32_t{8});
			Put(Out, std::bit_cast<uint64_t>(Value.FloatValue));
			return Value.Type == ST_FLOAT;
		}
		if (Form == EForm::Numeric)
		{
			if (Value.Type != ST_FLOAT || !std::isfinite(Value.FloatValue))
			{
				return false;
			}
			PutNumeric(Out, Value.FloatValue);
			return true;
		}
		if (Form == EForm::Date)
		{
			Put(Out, int32_t{4});
			Put(Out, DayToWire(Value.IntValue));
			return Value.Type == ST_DATE;
		}
		if (Form == EForm::Timestamp)
		{
			Put(Out, int32_t{8});
			Put(Out, MomentToWire(Value.IntValue));
			return Value.Type == ST_DATETIME;
		}
		return PutText(Out, Form, Value);
	}

	// A bigint[] as a parameter.
	inline std::string Ids(const std::vector<st_id>& List)
	{
		std::string Out;
		Out.reserve(20 + (12 * List.size()));
		Put(Out, List.empty() ? int32_t{0} : int32_t{1}); // dimensions
		Put(Out, int32_t{0});                             // no nulls in it
		Put(Out, int32_t{20});                            // of bigint
		if (!List.empty())
		{
			Put(Out, NumberAs<int32_t>(List.size()));
			Put(Out, int32_t{1}); // counted from 1
		}
		for (const st_id Id : List)
		{
			Put(Out, int32_t{8});
			Put(Out, Id);
		}
		return Out;
	}
} // namespace Strata::Core::Wire
