// Finding what a person may see by its lot or package while lots or packages are switched off. Those fields are then kept
// from them (`Groups`), so a search, an order or a grouping of their own by one is refused: the conditions are asked as the
// system, and what they find is asked again with the person's own rights.
#pragma once

#include "StockEngineParts.h"

#include <initializer_list>
#include <string_view>
#include <vector>

namespace StockEngine
{
	// The records of `Of`'s model that the conditions find, whoever may see them, as a condition for a search in `Of`'s own
	// environment: that search leaves those the person may read. For nothing else: by itself it tells of hidden records.
	Strata::FDomain AmongFound(const Strata::FRecordset& Of, const Strata::FDomain& Which);
	// Totals of records found with the person's rights, by fields that may be kept from them, as ReadGroup gives them.
	std::vector<std::vector<Strata::FValue>> TotalsOfSeen(const Strata::FRecordset& Seen, std::initializer_list<std::string_view> By, std::initializer_list<std::string_view> Sums);
	// The totals of those records of the model the conditions find that the person may read; under the system, of all.
	std::vector<std::vector<Strata::FValue>> TotalsAmong(const Strata::FRecordset& Of, const Strata::FDomain& Which, std::initializer_list<std::string_view> By, std::initializer_list<std::string_view> Sums);
} // namespace StockEngine
