// Ids taken from a table's sequence ahead of use, several at a time, so that a new record does not cost a journey of its own.
// They are taken for one transaction: kept longer, a record made tomorrow could get a lower one than those others made
// today, and "the newest first" is the order of the ids.
#pragma once

#include "storage/PostgresConnection.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace Strata::Core
{

	class FRecordIds
	{
	public:
		explicit FRecordIds(FPostgresConnection& InConnection)
			: Connection(InConnection)
		{
		}
		FRecordIds(const FRecordIds&) = delete;
		FRecordIds& operator=(const FRecordIds&) = delete;
		FRecordIds(FRecordIds&&) = delete;
		FRecordIds& operator=(FRecordIds&&) = delete;
		~FRecordIds() = default;

		// `AtFirst`: how many are taken the first time.
		st_id Next(const std::string& Table, uint32_t AtFirst = 8);
		// Ids of this table were taken and are not used yet.
		[[nodiscard]] bool HasSpare(const std::string& Table) const
		{
			const auto Found = Tables.find(Table);
			return Found != Tables.end() && !Found->second.Spare.empty(); // untested (without "!Found->second.Spare.empty()"): more ids are then taken ahead, the next ones
		}
		// The transaction they were taken for ends.
		void Forget() noexcept
		{
			Tables.clear();
		}

	private:
		struct FTakenIds
		{
			std::vector<st_id> Spare{}; // the lowest last
			uint32_t Block = 0;         // how many were taken the last time
		};

		FPostgresConnection& Connection; // asked without sending the rows held back first
		std::unordered_map<std::string, FTakenIds> Tables{};
	};

} // namespace Strata::Core
