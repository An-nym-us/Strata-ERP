// What a warehouse has beside its receipt and delivery routes: the quarantine its inspections reject into, its rule of the
// Make To Order route, and a route for each warehouse that supplies it, through the company's transit place.
#include "StockRoutes.h"
#include "StockEngineParts.h"
#include "StockSteps.h"
#include "Strata/Base.h"
#include "Strata/Model.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Stock"

namespace Stock
{
	namespace
	{
		std::string TextOf(const FRecordset& Record, const std::string_view& Field)
		{
			return std::string(Record.Get(Field).AsStr());
		}
		bool IsActive(const FRecordset& Record)
		{
			return Record.Get("active").AsBool();
		}
		FRecordset EvenArchived(const FEnv& System, std::string_view Model, FDomain Domain)
		{
			return Base::Search(System[Model], Domain.WithArchived());
		}
	} // namespace

	void KeepRules(const FRecordset& Route, const std::vector<FRuleToKeep>& Rules)
	{
		const auto IsSame = [](const FRecordset& One, const FRuleToKeep& Rule)
		{ return StockEngine::IdIn(One, "location_src_id") == Rule.From.Id() && StockEngine::IdIn(One, "location_dest_id") == Rule.To.Id() && StockEngine::IdIn(One, "picking_type_id") == Rule.Operation.Id(); };
		const FEnv System = Route.Env();
		FRecordset Before = EvenArchived(System, "stock.rule", FDomain{{.Field = "route_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Route.Id())}});
		int Sequence = 0;
		for (const FRuleToKeep& Rule : Rules)
		{
			++Sequence;
			const FRecordset Warehouse = Rule.Operation.Related("warehouse_id");
			const bool bPushes = std::string_view(Rule.Action) != "pull";
			const FVals Values = System.Vals({{"name", TextOf(Warehouse, "code") + ": " + TextOf(Rule.From, "name") + " → " + TextOf(Rule.To, "name")},
			                                  {"action", Rule.Action},
			                                  {"procure_method", Rule.Procure},
			                                  {"location_src_id", FValue::Ref(Rule.From.Id())},
			                                  {"location_dest_id", FValue::Ref(Rule.To.Id())},
			                                  {"picking_type_id", FValue::Ref(Rule.Operation.Id())},
			                                  {"route_id", FValue::Ref(Route.Id())},
			                                  {"warehouse_id", FValue::Ref(Warehouse.Id())},
			                                  {"propagate_warehouse_id", StockEngine::LinkOrNone(Rule.NextWarehouse.Id())},
			                                  {"partner_address_id", Rule.Partner},
			                                  {"company_id", FValue::Ref(Warehouse.Related("company_id").Id())},
			                                  {"location_dest_from_rule", bPushes || Rule.bEndsThere},
			                                  {"active", true},
			                                  {"sequence", Sequence}});
			FRecordset Same = Before.Filtered([&](const FRecordset& One)
			{ return IsSame(One, Rule); });
			if (Same.IsEmpty())
			{ // the same way by another operation, as when the pick step goes: what somebody set on it, its lead time, stays
				Same = Before.Filtered([&](const FRecordset& One)
				{ return StockEngine::IdIn(One, "location_src_id") == Rule.From.Id() && StockEngine::IdIn(One, "location_dest_id") == Rule.To.Id() && std::ranges::none_of(Rules, [&](const FRuleToKeep& Other)
				  { return IsSame(One, Other); }); });
			}
			if (Same.IsEmpty())
			{
				Base::Create(System["stock.rule"], Values);
				continue;
			}
			Base::Write(Same[0], Values);
			Before = Before - Same[0];
		}
		Base::Unlink(Before);
	}

	FRecordset TransitPlaceOf(const FRecordset& Company)
	{
		const FRecordset Own = Company.Sudo();
		FRecordset Place = Own.Related("internal_transit_location_id");
		if (!Place.IsEmpty())
		{
			return Place;
		}
		// Goods there are on their way to the order that asked for them: nobody else's to take.
		const FEnv System = Own.Env();
		Place = Base::Create(System["stock.location"], System.Vals({{"name", TextOf(Own, "name") + ": Between warehouses"}, {"usage", "transit"}, {"chain_only", true}, {"company_id", FValue::Ref(Own.Id())}, {"location_id", FValue::Ref(System.Ref("stock.stock_location_locations").Id())}}));
		Base::Write(Own, System.Vals({{"internal_transit_location_id", FValue::Ref(Place.Id())}}));
		return Place;
	}

	namespace
	{
		// Where a warehouse that inspects what it receives puts what it rejects, made the first time it does, and in use while
		// it does. Nobody else takes from there: rejected goods are no stock.
		void SetQuarantine(const FRecordset& Warehouse)
		{
			const FEnv System = Warehouse.Env();
			const bool bInspects = TextOf(Warehouse, "reception_steps") == "three_steps";
			FRecordset Place = Warehouse.Related("wh_reject_stock_loc_id");
			if (Place.IsEmpty() && bInspects)
			{
				Place = Base::Create(System["stock.location"], System.Vals({{"name", "Quarantine"}, {"usage", "internal"}, {"chain_only", true}, {"company_id", Warehouse.Get("company_id")}, {"location_id", Warehouse.Get("view_location_id")}}));
				Base::Write(Warehouse, System.Vals({{"wh_reject_stock_loc_id", FValue::Ref(Place.Id())}}));
				Base::Write(Warehouse.Related("qc_type_id"), System.Vals({{"reject_location_id", FValue::Ref(Place.Id())}}));
			}
			if (!Place.IsEmpty() && IsActive(Warehouse) && IsActive(Place) != bInspects)
			{
				Base::Write(Place, System.Vals({{"active", bInspects}}));
			}
		}

		// The one operation a demand for goods from a warehouse's stock begins with, meant for `Out` (a customer, or the way to
		// another warehouse): the delivery itself, or the pick, after which the warehouse's push rules make each next step when
		// the one before is done, as Odoo since 18. A delivery that is the only step ends at `Out`: its operation alone would send
		// what is meant for another warehouse to the customers.
		FRuleToKeep FirstStepOut(const FRecordset& Warehouse, const FRecordset& Out, const FValue& Partner)
		{
			const bool bPicks = TextOf(Warehouse, "delivery_steps") != "ship_only";
			return {.From = Warehouse.Related("lot_stock_id"), .To = Out, .Operation = Warehouse.Related(bPicks ? "pick_type_id" : "out_type_id"), .Action = "pull", .Procure = "make_to_stock", .NextWarehouse = {}, .Partner = Partner, .bEndsThere = !bPicks};
		}
		// The receipt that brings goods on their way from `Supplier` to a warehouse, meant for its stock: its push rules take them
		// on from where it receives.
		FRuleToKeep ReceiptFrom(const FRecordset& Warehouse, const FRecordset& OnTheWay, const FRecordset& Supplier)
		{
			return {.From = OnTheWay, .To = Warehouse.Related("lot_stock_id"), .Operation = Warehouse.Related("in_type_id"), .Action = "pull", .Procure = "make_to_order", .NextWarehouse = Supplier};
		}

		// The route that supplies one warehouse from another, for the products and categories that name it. In use while the
		// one names the other and both are in use.
		void SetResupplyRoute(const FRecordset& Supplied, const FRecordset& Supplier)
		{
			const FEnv System = Supplied.Env();
			const bool bNamed = Supplied.Related("resupply_wh_ids").Contains(Supplier.Id());
			const bool bInUse = bNamed && IsActive(Supplied) && IsActive(Supplier);
			FRecordset Route = EvenArchived(System, "stock.route", FDomain{{.Field = "supplied_wh_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Supplied.Id())}, {.Field = "supplier_wh_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Supplier.Id())}});
			if (Route.IsEmpty() && !bInUse)
			{
				return;
			}
			if (Route.IsEmpty())
			{
				Route = Base::Create(System["stock.route"], System.Vals({{"name", "/"}, {"sequence", 20}, {"product_selectable", true}, {"product_categ_selectable", true}, {"company_id", Supplied.Get("company_id")}, {"supplied_wh_id", FValue::Ref(Supplied.Id())}, {"supplier_wh_id", FValue::Ref(Supplier.Id())}}));
			}
			Base::Write(Route[0], System.Vals({{"name", TextOf(Supplied, "name") + ": supplied from " + TextOf(Supplier, "name")}, {"active", bInUse}}));
			if (!bInUse)
			{
				return; // its rules wait as they are until it is used again
			}
			const FRecordset OnTheWay = TransitPlaceOf(Supplied.Related("company_id"));
			KeepRules(Route[0], {FirstStepOut(Supplier, OnTheWay, Supplied.Get("partner_id")), ReceiptFrom(Supplied, OnTheWay, Supplier)});
		}

		// Of the route every company's products may name to be ordered for each demand: how this warehouse's first step out
		// asks for what it takes, instead of taking what is in stock.
		void SetMakeToOrderRule(const FRecordset& Warehouse)
		{
			const FEnv System = Warehouse.Env();
			const FRecordset Route = System.Ref("stock.route_warehouse0_mto", false);
			if (Route.IsEmpty() || !IsActive(Warehouse)) // not loaded yet: _apply_chain_routes comes after it
			{
				return;
			}
			const FRuleToKeep First = FirstStepOut(Warehouse, System.Ref("stock.stock_location_customers"), {});
			const FDomain Its{{.Field = "route_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Route.Id())}, {.Field = "warehouse_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Warehouse.Id())}};
			const FRecordset Rule = EvenArchived(System, "stock.rule", Its);
			const FVals Values = System.Vals({{"name", TextOf(Warehouse, "code") + ": " + TextOf(First.From, "name") + " → " + TextOf(First.To, "name") + " (MTO)"},
			                                  {"action", "pull"},
			                                  {"procure_method", "make_to_order"},
			                                  {"location_src_id", FValue::Ref(First.From.Id())},
			                                  {"location_dest_id", FValue::Ref(First.To.Id())},
			                                  {"location_dest_from_rule", false},
			                                  {"picking_type_id", FValue::Ref(First.Operation.Id())},
			                                  {"route_id", FValue::Ref(Route.Id())},
			                                  {"warehouse_id", FValue::Ref(Warehouse.Id())},
			                                  {"company_id", Warehouse.Get("company_id")}});
			if (Rule.IsEmpty())
			{
				Base::Create(System["stock.rule"], Values);
				return;
			}
			Base::Write(Rule[0], Values);
		}
	} // namespace

	void ApplyChainRoutes(const FRecordset& Warehouse)
	{
		SetQuarantine(Warehouse);
		SetMakeToOrderRule(Warehouse);
		const FEnv System = Warehouse.Env();
		const FValue Own = FValue::Ref(Warehouse.Id());
		const FRecordset Suppliers = Warehouse.Related("resupply_wh_ids") | EvenArchived(System, "stock.route", FDomain{{.Field = "supplied_wh_id", .OperatorCode = ST_EQ, .Value = Own}}).Mapped("supplier_wh_id");
		for (const FRecordset&& Supplier : Suppliers)
		{
			SetResupplyRoute(Warehouse, Supplier);
		}
		const FRecordset SuppliedFrom = EvenArchived(System, "stock.route", FDomain{{.Field = "supplier_wh_id", .OperatorCode = ST_EQ, .Value = Own}}).Mapped("supplied_wh_id");
		for (const FRecordset&& Supplied : SuppliedFrom)
		{
			SetResupplyRoute(Supplied, Warehouse);
		}
	}
} // namespace Stock

void FStepsWarehouse::CheckResupply_Implementation()
{
	for (const FRecordset& Warehouse : *this)
	{
		const FRecordset Read = Warehouse.Sudo();
		for (const FRecordset&& Supplier : Read.Related("resupply_wh_ids"))
		{
			if (Supplier.Id() == Read.Id() || Supplier.Related("company_id").Id() != Read.Related("company_id").Id())
			{
				throw FError(LOCTEXT("ResupplyFrom", "A warehouse is supplied from other warehouses of its own company."));
			}
		}
	}
}

FRecordset FStepsWarehouse::MakeChainsOnCreate_Implementation(FSuper Super, FVals Vals)
{
	const FRecordset Made = Super(Vals);
	for (const FRecordset&& One : Made.Sudo())
	{
		Stock::ApplyChainRoutes(One);
	}
	return Made;
}

// The route of a warehouse it is no longer supplied from, and those of an archived one, are archived with their rules.
bool FStepsWarehouse::FollowChainsOnWrite_Implementation(FSuper Super, FVals Vals)
{
	const bool bDone = Super(Vals); // asks what is given and what is written (FStockWarehouse::OnWrite)
	for (const std::string_view Field : {"resupply_wh_ids", "reception_steps", "delivery_steps", "name", "code", "active", "partner_id"})
	{
		if (Vals.Has(Field))
		{
			for (const FRecordset&& One : Sudo())
			{
				Stock::ApplyChainRoutes(One);
			}
			break;
		}
	}
	return bDone;
}

void FStepsWarehouse::ApplyChainRoutes_Implementation()
{
	// Those the caller sees: every one for the system, which installs and upgrades.
	for (const FRecordset&& Warehouse : Base::Search(Env()["stock.warehouse"], FDomain()))
	{
		Stock::RenewDeliverySteps(Warehouse);
		Stock::ApplyChainRoutes(Warehouse);
	}
}

#undef LOCTEXT_NAMESPACE
