// The number of a transfer, which no other transfer of its company has (StockTransferNumber.cpp).
#pragma once

#include "Strata/Model.h"

#include <set>
#include <string>
#include <utility>
#include <vector>

namespace StockEngine
{
	// The next number of the numbering that no transfer of the company has.
	std::string NextFreeNumber(const Strata::FRecordset& Numbering, st_id Company);
	// Gives each of these transfers still to be made, none with a number yet, the next free one of its operation type, and looks for all of
	// them at once. While it lives, a transfer made with one of them does not look for it again.
	class FNumbersTogether
	{
	public:
		FNumbersTogether(const Strata::FEnv& System, const std::vector<Strata::FVals>& Rows);
		~FNumbersTogether();
		FNumbersTogether(const FNumbersTogether&) = delete;
		FNumbersTogether& operator=(const FNumbersTogether&) = delete;
		FNumbersTogether(FNumbersTogether&&) = delete;
		FNumbersTogether& operator=(FNumbersTogether&&) = delete;
		// Whether the number in these values is one of them, for the same company.
		static bool HasGiven(const Strata::FVals& Vals);

	private:
		std::set<std::pair<st_id, std::string>> Given{}; // by company
		const FNumbersTogether* Before;                  // the one this one is in, if any
	};
	// Has a numbering that counts up go on after the highest number under its prefix that a transfer of the company has, when
	// it would give that one or a lower one. The numbers given out stay as they are.
	void GoOnAfterGivenOut(const Strata::FRecordset& Numbering, st_id Company);
	// Has the database keep the name given here once in the company: sets "unique_number" beside "name".
	void KeepNumber(Strata::FVals& Vals);
	// Those of the transfers that these values give another number, or their number in another company.
	Strata::FRecordset WhoseNumberChanges(const Strata::FRecordset& Transfers, const Strata::FVals& Vals);
	// Refuses a number that another transfer of the company has, one of an older version too, which the database does not refuse.
	void RequireNumbersFree(const Strata::FRecordset& Transfers);
} // namespace StockEngine
