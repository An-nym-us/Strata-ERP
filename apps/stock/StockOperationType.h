// What a warehouse and the settings ask of its operation types (StockOperationType.cpp).
#pragma once

#include "Stock.h"

namespace Stock
{
	// Whether the warehouse has more than one place to move goods between: Storage Locations are on, or its receipts or
	// deliveries take more than one step. Only then are its internal transfers shown.
	bool ShowsInternalTransfers(const Strata::FRecordset& Warehouse);
	// Shows or archives the internal transfers of a warehouse as ShowsInternalTransfers says. As the system, and only when what
	// it says has changed: whoever archived them or switched them on by hand is not told otherwise by an upgrade or a new name.
	void FollowPlaces(const Strata::FRecordset& Warehouse);
	// The same for every warehouse the setting decides it for, when the setting has changed.
	void FollowStorageLocations(const Strata::FEnv& System);
	// The operation types of the warehouses that count with the numbering made for them, read as the system; and gives
	// those the prefix their code and their warehouse's say now: one that shares its numbering gets another one for it.
	Strata::FRecordset TypesCountingThemselves(const Strata::FRecordset& Warehouses);
	void RenewPrefixes(const Strata::FRecordset& Types);
} // namespace Stock
