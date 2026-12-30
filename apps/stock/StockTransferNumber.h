// The number of a transfer, which no other transfer of its company has (StockTransferNumber.cpp).
#pragma once

#include "Strata/Model.h"

#include <string>

namespace StockEngine
{
	// The next number of the numbering that no transfer of the company has.
	std::string NextFreeNumber(const Strata::FRecordset& Numbering, st_id Company);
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
