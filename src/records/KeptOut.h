// What a form being filled in holds that a rule of its table refuses: a contact whose name is not typed yet, a code that is
// taken. The table is given what its rules allow; the values as they were typed are kept here, and every read of the draft
// finds them instead of what the table has.
#pragma once

#include "storage/Store.h"

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	class FKeptOut
	{
	public:
		// These values of a record are not in its table. `bWhole`: the record has no row there at all.
		// `Savepoint`: the number of the last one that was set by then.
		void Keep(uint32_t Model, st_id Id, const FRow& Values, bool bWhole, uint32_t Savepoint);
		// The record is given these values. Those of columns kept here already take their place here too.
		void Change(uint32_t Model, st_id Id, const FRow& Values, uint32_t Savepoint);
		// The work went back to the savepoint with this number: what was kept after it was set never was.
		void ForgetSince(uint32_t Savepoint);
		// Puts what is kept in the place of what was read of some records: a row for each id, a value for each column, no
		// values where the table has no such record.
		void LayOver(uint32_t Model, const std::vector<st_id>& Ids, const std::vector<std::string>& Columns, std::vector<std::vector<FVal>>& Rows) const;

	private:
		struct FKept
		{
			FRow Values;
			bool bWhole;
			uint32_t Savepoint;
		};
		std::map<std::pair<uint32_t, st_id>, std::vector<FKept>> Records{}; // by the model's place in the registry; the newest last
	};

} // namespace Strata::Core
