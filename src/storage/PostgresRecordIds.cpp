// Takes ids from a table's sequence (PostgresRecordIds.h): more each time, up to a limit.

#include "storage/PostgresRecordIds.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "storage/PostgresQuery.h"

#include "basics/Text.h"

#include <algorithm>
#include <cstdint>
#include <libpq-fe.h>
#include <string>

namespace Strata::Core
{

	st_id FRecordIds::Next(const std::string& Table, uint32_t AtFirst)
	{
		FTakenIds& Taken = Tables[Table];
		if (Taken.Spare.empty())
		{
			Taken.Block = (Taken.Block != 0U) ? std::min<uint32_t>(Taken.Block * 2, 2048) : AtFirst;
			FParams Params;
			Params.Add(FVal::OfStr(std::string(Connection.QuotedName(Table).Text())));
			Params.Add(FVal::OfInt(Taken.Block));
			const FQueryResult Result = Connection.RunPrepared("SELECT nextval(pg_get_serial_sequence($1, 'id')) FROM generate_series(1, $2::int)", Params, "taking record ids");
			for (int Left = PQntuples(Result.get()); Left > 0; --Left)
			{
				Taken.Spare.push_back(WholeNumber(PQgetvalue(Result.get(), Left - 1, 0)).value_or(0));
			}
		}
		const st_id Id = Taken.Spare.back();
		Taken.Spare.pop_back();
		return Id;
	}

} // namespace Strata::Core
