// The values of PostgreSQL's answers (PostgresValues.h): what each type of column looks like in either form.

#include "storage/PostgresValues.h"

#include <cstdlib>

namespace Strata::Core
{

	namespace
	{

		// A moment in text form, as microseconds.
		int64_t MomentFromText(std::string_view Text)
		{
			if (const size_t Zone = Text.find('+', 10); Zone != std::string_view::npos)
			{
				Text = Text.substr(0, Zone); // the session runs in UTC: the offset is +00
			}
			FDatetimeValue Moment;
			FDatetimeValue::Parse(Text, Moment);
			return Moment.Micros;
		}

		// Bytes in text form: "\x", then two hexadecimal digits for each.
		std::string BytesFromText(std::string_view Text)
		{
			const auto Nibble = [](char Character)
			{
				return Character <= '9' ? Character - '0' : (Character | 32) - 'a' + 10;
			};
			std::string Bytes;
			for (size_t At = 2; At + 1 < Text.size(); At += 2)
			{
				Bytes += static_cast<char>(Nibble(Text[At]) << 4 | Nibble(Text[At + 1]));
			}
			return Bytes;
		}

		// A value of an answer in text form; not for null.
		FVal FromText(const PGresult* Result, int Row, int Column)
		{
			FVal Value;
			const char* Text = PQgetvalue(Result, Row, Column);
			const size_t Length = static_cast<size_t>(PQgetlength(Result, Row, Column));
			switch (PQftype(Result, Column))
			{
				case OidBool:
					Value.Type = ST_BOOL;
					Value.IntValue = Text[0] == 't';
					break;
				case OidInt8:
				case OidInt2:
				case OidInt4:
					Value.Type = ST_INT;
					Value.IntValue = std::strtoll(Text, nullptr, 10);
					break;
				case OidFloat4:
				case OidFloat8:
				case OidNumeric:
					Value.Type = ST_FLOAT;
					Value.FloatValue = std::strtod(Text, nullptr);
					break;
				case OidDate:
				{
					FDateValue Date;
					FDateValue::Parse(Text, Date);
					Value.Type = ST_DATE;
					Value.IntValue = Date.Days;
					break;
				}
				case OidTimestamp:
				case OidTimestampTz:
					Value.Type = ST_DATETIME;
					Value.IntValue = MomentFromText(Text);
					break;
				case OidBytea:
					Value.Type = ST_BYTES;
					Value.StringValue = BytesFromText({Text, Length});
					break;
				default:
					Value.Type = ST_STR;
					Value.StringValue.assign(Text, Length);
					break;
			}
			return Value;
		}

		// A value of a type of a set size must have that size, and a version byte comes before a jsonb: what does not is
		// refused before it is read, whoever sent it.
		void RefuseWrongLength(Oid Type, size_t Length)
		{
			const bool bRight = Type == OidBool                                                                          ? Length == 1
			                    : Type == OidInt8 || Type == OidFloat8 || Type == OidTimestamp || Type == OidTimestampTz ? Length == 8
			                    : Type == OidInt4 || Type == OidXid || Type == OidFloat4 || Type == OidDate              ? Length == 4
			                    : Type == OidInt2                                                                        ? Length == 2
			                    : Type == OidJsonb                                                                       ? Length >= 1
			                                                                                                             : true;
			if (!bRight)
			{
				throw FError("PostgreSQL answered a value of " + std::to_string(Length) + " bytes where its type has another size");
			}
		}

		// The same for an answer in binary form; not for null.
		FVal FromBinary(const PGresult* Result, int Row, int Column)
		{
			FVal Value;
			const char* Bytes = PQgetvalue(Result, Row, Column);
			const size_t Length = static_cast<size_t>(PQgetlength(Result, Row, Column));
			RefuseWrongLength(PQftype(Result, Column), Length);
			switch (PQftype(Result, Column))
			{
				case OidBool:
					Value.Type = ST_BOOL;
					Value.IntValue = Bytes[0] != 0;
					break;
				case OidXid: // RowStampColumn: four bytes without a sign
					Value.Type = ST_INT;
					Value.IntValue = Wire::Take<uint32_t>(Bytes);
					break; // untested: the next case reads the same bytes with a sign, which differs only past two thousand million transactions
				case OidInt8:
				case OidInt4:
				case OidInt2:
					Value.Type = ST_INT;
					Value.IntValue = Length == 8 ? Wire::Take<int64_t>(Bytes) : Length == 4 ? Wire::Take<int32_t>(Bytes)
					                                                                        : Wire::Take<int16_t>(Bytes);
					break;
				case OidFloat8:
					Value.Type = ST_FLOAT;
					Value.FloatValue = std::bit_cast<double>(Wire::Take<uint64_t>(Bytes));
					break;
				case OidFloat4:
					Value.Type = ST_FLOAT;
					Value.FloatValue = static_cast<double>(std::bit_cast<float>(Wire::Take<uint32_t>(Bytes))); // untested: no column of Strata's is of this kind; a table from elsewhere may have one
					break;
				case OidNumeric:
					Value.Type = ST_FLOAT;
					Value.FloatValue = Wire::TakeNumeric(Bytes, Length);
					break;
				case OidDate:
					Value.Type = ST_DATE;
					Value.IntValue = Wire::Take<int32_t>(Bytes) + Wire::EpochDays;
					break;
				case OidTimestamp:
				case OidTimestampTz:
					Value.Type = ST_DATETIME;
					Value.IntValue = Wire::Take<int64_t>(Bytes) + Wire::EpochMicros;
					break;
				case OidBytea:
					Value.Type = ST_BYTES;
					Value.StringValue.assign(Bytes, Length);
					break;
				case OidJsonb: // a version before the text
					Value.Type = ST_STR;
					Value.StringValue.assign(Bytes + 1, Length - 1);
					break;
				default:
					Value.Type = ST_STR;
					Value.StringValue.assign(Bytes, Length);
					break;
			}
			return Value;
		}

	} // namespace

	FVal ValueAt(const PGresult* Result, int Row, int Column)
	{
		if (PQgetisnull(Result, Row, Column))
		{
			return FVal{};
		}
		return PQfformat(Result, Column) == 1 ? FromBinary(Result, Row, Column) : FromText(Result, Row, Column);
	}

	FIdPairs ReadPairs(const FQueryResult& Result)
	{
		FIdPairs Out;
		for (int Row = 0, RowCount = PQntuples(Result.get()); Row < RowCount; ++Row)
		{
			Out.emplace_back(IdAt(Result, Row, 0), IdAt(Result, Row, 1));
		}
		return Out;
	}

} // namespace Strata::Core
