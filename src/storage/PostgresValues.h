// Reads the values out of what PostgreSQL answered, in text or in binary form, by the type of each column.
#pragma once

#include "storage/PostgresQuery.h"

namespace Strata::Core
{

	// PostgreSQL's ids for the column types this store reads back, and all of them (for the DatabaseAnswers fuzz target).
	inline constexpr Oid OidBool = 16, OidBytea = 17, OidInt8 = 20, OidXid = 28, OidInt2 = 21, OidInt4 = 23, OidFloat4 = 700, OidFloat8 = 701, OidDate = 1082,
						 OidTimestamp = 1114, OidTimestampTz = 1184, OidNumeric = 1700, OidJsonb = 3802;
	inline constexpr Oid ReadTypes[] = {OidBool, OidBytea, OidInt8, OidInt2, OidInt4, OidFloat4, OidFloat8, OidDate, OidTimestamp, OidTimestampTz, OidNumeric, OidJsonb, OidXid};

	FVal ValueAt(const PGresult* Result, int Row, int Column);

	// An id of a binary answer.
	inline st_id IdAt(const FQueryResult& Result, int Row, int Column = 0)
	{
		return ValueAt(Result.get(), Row, Column).IntValue; // 0 where there is none
	}

	// An answer of two columns of ids.
	FIdPairs ReadPairs(const FQueryResult& Result);

} // namespace Strata::Core
