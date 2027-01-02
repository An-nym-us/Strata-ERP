// The rules of a warehouse's routes, written from its steps (StockRoutes.cpp); the warehouse itself is made in
// StockWarehouse.cpp.
#pragma once

#include "Stock.h"

#include <string>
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
	// Has the route work by these rules, each of the warehouse of its operation, as Odoo when the steps change: one there is for the
	// same way is used, with all that somebody set on it, one that is missing is made, and the others, people's own too, are archived.
	void KeepRules(const Strata::FRecordset& Route, const std::vector<FRuleToKeep>& Rules);
	// Gives a warehouse's delivery route from before version 1.2, whose steps were all pulled at once, the rules of now. One that
	// has them, with what somebody changed of them, is left as it is.
	void RenewDeliverySteps(const Strata::FRecordset& Warehouse);
	// Brings what a warehouse has beside its two routes in line with its steps: the place for what it rejects, its rule of
	// the Make To Order route, and the routes that supply it from other warehouses, or them from it. As the system. Only what
	// the change is about is touched; the rest stays as somebody set it.
	struct FChainChange
	{
		Strata::FRecordset Switched; // the other warehouses whose routes to or from it are switched on or off
		bool bReceives = true;       // it receives in other steps, or is new
		bool bDelivers = true;       // it delivers in other steps, or is new
	};
	void ApplyChainRoutes(const Strata::FRecordset& Warehouse, const FChainChange& Change);
	// A warehouse as it was before it is written: its routes and rules follow it by that.
	struct FFormerly
	{
		Strata::FRecordset Warehouse;
		std::string Name, Code, ReceptionSteps, DeliverySteps;
		st_id Partner = 0;
		Strata::FRecordset Suppliers;
		bool bActive = false;
	};
	std::vector<FFormerly> BeforeWrite(const Strata::FRecordset& Warehouses);
	// Puts the new name and the new code of the warehouse where its former ones stand in the names of its routes and rules, and
	// changes nothing else of them, as Odoo.
	void RenameRoutes(const FFormerly& Before);
	// The first step on the way to a warehouse from another is for its own address: a rule that names the former one follows.
	void FollowPartner(const FFormerly& Before);
	// What changed since: the other warehouses it is supplied from now and was not, or no longer is, and its steps. All of it once
	// it is archived or in use again.
	FChainChange ChangedSince(const FFormerly& Before);
} // namespace Stock
