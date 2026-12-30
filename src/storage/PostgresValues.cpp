// The values of PostgreSQL's answers (PostgresValues.h): what each type of column looks like in either form.

#include "storage/PostgresValues.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "storage/PostgresQuery.h"
#include "storage/PostgresWire.h"
#include "storage/Store.h"

#include "basics/Text.h"

#include <bit>
#include <cstdint>
#include <cstdlib>
#include <libpq-fe.h>
#include <optional>
#include <postgres_ext.h>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		// What PostgreSQL may write out and Strata cannot read (a year of five digits, a day before Christ) is no day at all.
		const char* const Unreadable = "PostgreSQL answered with a date or a moment that Strata cannot read";

		// A moment in text form, as microseconds.
		int64_t MomentFromText(std::string_view Text)
		{
			if (const std::optional<int64_t> Furthest = Wire::InfinityFromText(Text, INT64_MAX, INT64_MIN))
			{
				return *Furthest;
			}
			if (const size_t Zone = Text.find('+', 10); Zone != std::string_view::npos)
			{
				Text = Text.substr(0, Zone); // the session runs in UTC: the offset is +00
			}
			FDatetimeValue Moment;
			if (!FDatetimeValue::Parse(Text, Moment))
			{
				throw FError(Unreadable);
			}
			return Moment.Micros;
		}

		// Bytes in text form: "\x", then two hexadecimal digits for each.
		std::string BytesFromText(std::string_view Text)
		{
			const auto Nibble = [](char Character) noexcept
			{
				const auto Letter = NumberCutTo<uint32_t>(Character);
				return Character <= '9' ? Letter - '0' : (Letter | 32U) - 'a' + 10;
			};
			std::string Bytes;
			for (size_t At = 2; At + 1 < Text.size(); At += 2)
			{
				Bytes += NumberCutTo<char>(Nibble(Text.at(At)) << 4U | Nibble(Text.at(At + 1)));
			}
			return Bytes;
		}

		// A value of an answer in text form; not for null.
		FVal FromText(const PGresult* Result, int Row, int Column)
		{
			FVal Value;
			const std::string_view Text(PQgetvalue(Result, Row, Column), NumberAs<size_t>(PQgetlength(Result, Row, Column)));
			switch (PQftype(Result, Column))
			{
				case OidBool:
					Value.Type = ST_BOOL;
					Value.IntValue = static_cast<int64_t>(Text == "t");
					break;
				case OidInt8:
				case OidInt2:
				case OidInt4:
					Value.Type = ST_INT;
					Value.IntValue = WholeNumber(Text).value_or(0);
					break;
				case OidFloat4:
				case OidFloat8:
				case OidNumeric:
					Value.Type = ST_FLOAT;
					Value.FloatValue = DecimalNumber(Text);
					break;
				case OidDate:
				{
					FDateValue Date;
					const std::optional<int64_t> Furthest = Wire::InfinityFromText(Text, Wire::MostDays, Wire::LeastDays);
					if (!Furthest && !FDateValue::Parse(Text, Date))
					{
						throw FError(Unreadable);
					}
					Value.Type = ST_DATE;
					Value.IntValue = Furthest.value_or(Date.Days);
					break;
				}
				case OidTimestamp:
				case OidTimestampTz:
					Value.Type = ST_DATETIME;
					Value.IntValue = MomentFromText(Text);
					break;
				case OidBytea:
					Value.Type = ST_BYTES;
					Value.StringValue = BytesFromText(Text);
					break;
				default:
					Value.Type = ST_STR;
					Value.StringValue = Text;
					break;
			}
			return Value;
		}

		// Whether a value of this type may have so many bytes: most types have a set size.
		bool IsLengthOf(Oid Type, size_t Length) noexcept
		{
			switch (Type)
			{
				case OidBool:
					return Length == 1;
				case OidInt8:
				case OidFloat8:
				case OidTimestamp:
				case OidTimestampTz:
					return Length == 8;
				case OidInt4:
				case OidXid:
				case OidFloat4:
				case OidDate:
					return Length == 4;
				case OidInt2:
					return Length == 2;
				case OidJsonb:
					return Length >= 1;
				default:
					return true;
			}
		}

		// A value of a type of a set size must have that size, and a version byte comes before a jsonb: what does not is
		// refused before it is read, whoever sent it.
		void RefuseWrongLength(Oid Type, size_t Length)
		{
			if (!IsLengthOf(Type, Length))
			{
				throw FError("PostgreSQL answered a value of " + std::to_string(Length) + " bytes where its type has another size");
			}
		}

		// The same for an answer in binary form; not for null.
		FVal FromBinary(const PGresult* Result, int Row, int Column)
		{
			FVal Value;
			const std::string_view Bytes(PQgetvalue(Result, Row, Column), NumberAs<size_t>(PQgetlength(Result, Row, Column)));
			RefuseWrongLength(PQftype(Result, Column), Bytes.size());
			switch (PQftype(Result, Column))
			{
				case OidBool:
					Value.Type = ST_BOOL;
					Value.IntValue = static_cast<int64_t>(Bytes.front() != 0);
					break;
				case OidXid: // RowStampColumn: four bytes without a sign
					Value = FVal::OfInt(Wire::Take<uint32_t>(Bytes));
					break; // untested: the next case reads the same four bytes, as the same number
				case OidInt8:
					Value = FVal::OfInt(Wire::Take<int64_t>(Bytes));
					break;
				case OidInt4:
					Value = FVal::OfInt(Wire::Take<int32_t>(Bytes));
					break;
				case OidInt2:
					Value = FVal::OfInt(Wire::Take<int16_t>(Bytes));
					break;
				case OidFloat8:
					Value.Type = ST_FLOAT;
					Value.FloatValue = std::bit_cast<double>(Wire::Take<uint64_t>(Bytes));
					break;
				case OidFloat4:
					Value.Type = ST_FLOAT;
					Value.FloatValue = NumberCutTo<double>(std::bit_cast<float>(Wire::Take<uint32_t>(Bytes))); // untested: no column of Strata's is of this kind; a table from elsewhere may have one
					break;
				case OidNumeric:
					Value.Type = ST_FLOAT;
					Value.FloatValue = Wire::TakeNumeric(Bytes);
					break;
				case OidDate:
					Value.Type = ST_DATE;
					Value.IntValue = Wire::DayFromWire(Wire::Take<int32_t>(Bytes));
					break;
				case OidTimestamp:
				case OidTimestampTz:
					Value.Type = ST_DATETIME;
					Value.IntValue = Wire::MomentFromWire(Wire::Take<int64_t>(Bytes));
					break;
				case OidBytea:
					Value.Type = ST_BYTES;
					Value.StringValue = Bytes;
					break;
				case OidJsonb: // a version before the text
					Value.Type = ST_STR;
					Value.StringValue = Bytes.substr(1);
					break;
				default:
					Value.Type = ST_STR;
					Value.StringValue = Bytes;
					break;
			}
			return Value;
		}

	} // namespace

	FVal ValueAt(const PGresult* Result, int Row, int Column)
	{
		if (PQgetisnull(Result, Row, Column) != 0)
		{
			return FVal{};
		}
		return PQfformat(Result, Column) == 1 ? FromBinary(Result, Row, Column) : FromText(Result, Row, Column);
	}

	void TakeIds(const PGresult* Piece, std::vector<st_id>& Out)
	{
		for (const int Row : RowNumbers(Piece))
		{
			Out.push_back(IdAt(Piece, Row));
		}
	}

	void TakePairs(const PGresult* Piece, FIdPairs& Out)
	{
		for (const int Row : RowNumbers(Piece))
		{
			Out.emplace_back(IdAt(Piece, Row, 0), IdAt(Piece, Row, 1));
		}
	}

} // namespace Strata::Core
