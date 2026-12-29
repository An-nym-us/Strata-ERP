// Fuzz target: a value as PostgreSQL answers it, in text or in binary form, of each type of column Strata reads back
// (ValueAt, PostgresValues.cpp; 314). The answer is made here, no server is asked: whatever bytes it holds, a value
// comes out or the reading is refused, and nothing is read beyond them.

#include "Fuzz.h"
#include "Strata/Sdk.h"
#include "storage/PostgresQuery.h"

#include "storage/PostgresValues.h"

#include <array>
#include <cstdint>
#include <iterator>
#include <libpq-fe.h>
#include <string>

STRATA_FUZZ_TARGET(DatabaseAnswers)
{
	using namespace Strata::Core;
	if (Input.empty())
	{
		return;
	}
	const auto Choice = Strata::NumberCutTo<uint8_t>(Input.at(0));
	std::string Bytes(Input.substr(1));
	std::array<char, 6> Name{{"value"}};
	PGresAttDesc Column{};
	Column.name = Name.data();
	Column.typid = Strata::Detail::ListOf(ReadTypes.data(), std::size(ReadTypes)).at((Choice >> 1U) % std::size(ReadTypes));
	Column.format = Choice % 2; // 1: binary
	Column.typlen = -1;
	Column.atttypmod = -1;
	const FQueryResult Answer(PQmakeEmptyPGresult(nullptr, PGRES_TUPLES_OK));
	if (!Answer || (PQsetResultAttrs(Answer.get(), 1, &Column) == 0) || (PQsetvalue(Answer.get(), 0, 0, Bytes.data(), Strata::NumberAs<int>(Bytes.size())) == 0))
	{
		Strata::Fuzz::Found("libpq could not make an answer");
	}
	static_cast<void>(ValueAt(Answer.get(), 0, 0)); // refused: a value Strata never writes
}
