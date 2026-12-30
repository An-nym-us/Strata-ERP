// The rules of a warehouse's routes, written from its steps (StockRoutes.cpp); the warehouse itself is made in
// StockWarehouse.cpp.
#pragma once

#include "Stock.h"

#include <vector>

namespace Stock
{
	// One rule of a route as the steps have it: from where to where, by which operation, and whether the goods are taken
	// from stock or brought for the demand that asked for them.
	struct FRuleToKeep
	{
		Strata::FRecordset From, To, Operation;
		const char* Action;
		const char* Procure;
		// Whose stock the search for the next rule goes on in, when the place the goods come from is of no warehouse.
		Strata::FRecordset NextWarehouse = {};
		Strata::FValue Partner = {};
		// The step ends at `To` itself. Otherwise it ends where its operation puts goods down, and push rules take them on from there.
		bool bEndsThere = false;
	};
	// Gives the route these rules, in this order, of the warehouse of each one's operation: one there is already for the
	// same places and operation stays, with the lead time somebody gave it, and the others go.
	void KeepRules(const Strata::FRecordset& Route, const std::vector<FRuleToKeep>& Rules);
	// Gives a warehouse's delivery route from before version 1.2, whose steps were all pulled at once, the rules of now. One that
	// has them, with what somebody changed of them, is left as it is.
	void RenewDeliverySteps(const Strata::FRecordset& Warehouse);
	// Brings what a warehouse has beside its two routes in line with its steps: the place for what it rejects, its rule of
	// the Make To Order route, and the routes that supply it from other warehouses, or them from it. As the system.
	void ApplyChainRoutes(const Strata::FRecordset& Warehouse);
} // namespace Stock
