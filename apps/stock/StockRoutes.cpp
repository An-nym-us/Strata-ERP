// What a warehouse has beside its receipt and delivery routes: the quarantine its inspections reject into, its rule of the
// Make To Order route, and a route for each warehouse that supplies it, through the company's transit place.
#include "StockRoutes.h"
#include "StockEngineParts.h"
#include "StockMoves.h"
#include "StockSteps.h"
#include "Strata/Base.h"
#include "Strata/Model.h"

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

		constexpr const char* SuppliedFrom = ": supplied from "; // between the names of the two warehouses, in the name of the route
	} // namespace

	namespace
	{
		// How it goes the way counts too: goods pulled along it are another rule of somebody's than goods pushed on.
		bool IsSameWay(const FRecordset& One, const FRuleToKeep& Rule)
		{
			return TextOf(One, "action") == Rule.Action && StockEngine::IdIn(One, "location_src_id") == Rule.From.Id() && StockEngine::IdIn(One, "location_dest_id") == Rule.To.Id();
		}
		bool IsSame(const FRecordset& One, const FRuleToKeep& Rule)
		{
			return IsSameWay(One, Rule) && StockEngine::IdIn(One, "picking_type_id") == Rule.Operation.Id();
		}
		// Whether it goes the same way by the pick or the delivery, one of which the steps have it begin with; by an operation of
		// somebody's own it is theirs.
		bool BeginsAsSteps(const FRecordset& One, const FRuleToKeep& Rule)
		{
			const FRecordset Warehouse = Rule.Operation.Related("warehouse_id");
			const st_id Type = StockEngine::IdIn(One, "picking_type_id");
			return IsSameWay(One, Rule) && (Type == StockEngine::IdIn(Warehouse, "pick_type_id") || Type == StockEngine::IdIn(Warehouse, "out_type_id"));
		}
		// Whether what goes by it ends at its destination: goods pushed on do.
		bool EndsThere(const FRuleToKeep& Rule) noexcept
		{
			return Rule.bEndsThere || std::string_view(Rule.Action) != "pull";
		}

		// Of a route's rules those that are used for this one: all in use for the same places and operation, or else one of them that
		// is archived, or else those in use that began by the other operation, as when the pick step goes.
		FRecordset UsedFor(const FRuleToKeep& Rule, const FRecordset& There)
		{
			const FRecordset Same = There.Filtered([&](const FRecordset& One)
			{ return IsSame(One, Rule); });
			const FRecordset InUse = Same.Filtered(IsActive);
			if (!Same.IsEmpty())
			{
				return InUse.IsEmpty() ? Same[0] : InUse;
			}
			return There.Filtered([&](const FRecordset& One)
			{ return IsActive(One) && BeginsAsSteps(One, Rule); });
		}

		// Of a rule that is there already the steps say its operation and that it is in use, and nothing else.
		void UseRule(const FRecordset& One, const FRuleToKeep& Rule)
		{
			FVals Values = One.Env().Vals({});
			if (!IsSame(One, Rule))
			{
				Values.Set("picking_type_id", FValue::Ref(Rule.Operation.Id()));
				Values.Set("location_dest_from_rule", EndsThere(Rule));
			}
			if (!IsActive(One))
			{
				Values.Set("active", true);
			}
			if (Values.Num() != 0)
			{
				Base::Write(One, Values);
			}
		}

		// Uses and makes the rules, and answers those of the route in use that are none of them.
		FRecordset UseRules(const FRecordset& Route, const std::vector<FRuleToKeep>& Rules)
		{
			const FEnv System = Route.Env();
			FRecordset Before = EvenArchived(System, "stock.rule", FDomain{{.Field = "route_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Route.Id())}});
			int Sequence = 0;
			for (const FRuleToKeep& Rule : Rules)
			{
				++Sequence;
				if (const FRecordset There = UsedFor(Rule, Before); !There.IsEmpty())
				{
					for (const FRecordset&& One : There)
					{
						UseRule(One, Rule);
					}
					Before = Before - There;
					continue;
				}
				const FRecordset Warehouse = Rule.Operation.Related("warehouse_id");
				Base::Create(System["stock.rule"], System.Vals({{"name", TextOf(Warehouse, "code") + ": " + TextOf(Rule.From, "name") + " → " + TextOf(Rule.To, "name")},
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
				                                                {"location_dest_from_rule", EndsThere(Rule)},
				                                                {"active", true},
				                                                {"sequence", Sequence}}));
			}
			return Before.Filtered(IsActive);
		}
	} // namespace

	void KeepRules(const FRecordset& Route, const std::vector<FRuleToKeep>& Rules)
	{
		Base::Write(UseRules(Route, Rules), Route.Env().Vals({{"active", false}}));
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

		// The route that supplies one warehouse from another, for the products and categories that name it. It is switched on when
		// the one names the other and both are in use, off when not (`bSwitches`), and stays as somebody switched it meanwhile.
		// Its rules follow the steps by which the supplier delivers (`bDelivers`); those somebody added to it stay.
		void SetResupplyRoute(const FRecordset& Supplied, const FRecordset& Supplier, bool bSwitches, bool bDelivers)
		{
			if (!bSwitches && !bDelivers)
			{
				return;
			}
			const FEnv System = Supplied.Env();
			const bool bNamed = Supplied.Related("resupply_wh_ids").Contains(Supplier.Id());
			const bool bInUse = bNamed && IsActive(Supplied) && IsActive(Supplier);
			FRecordset Route = EvenArchived(System, "stock.route", FDomain{{.Field = "supplied_wh_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Supplied.Id())}, {.Field = "supplier_wh_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Supplier.Id())}});
			if (Route.IsEmpty() && !(bInUse && bSwitches))
			{
				return;
			}
			if (Route.IsEmpty())
			{
				Route = Base::Create(System["stock.route"], System.Vals({{"name", TextOf(Supplied, "name") + SuppliedFrom + TextOf(Supplier, "name")}, {"sequence", 20}, {"product_selectable", true}, {"product_categ_selectable", true}, {"company_id", Supplied.Get("company_id")}, {"supplied_wh_id", FValue::Ref(Supplied.Id())}, {"supplier_wh_id", FValue::Ref(Supplier.Id())}}));
			}
			else if (bSwitches && IsActive(Route[0]) != bInUse)
			{
				Base::Write(Route[0], System.Vals({{"active", bInUse}}));
			}
			if (!bInUse)
			{
				return; // its rules wait as they are until it is used again
			}
			const FRecordset OnTheWay = TransitPlaceOf(Supplied.Related("company_id"));
			UseRules(Route[0], {FirstStepOut(Supplier, OnTheWay, Supplied.Get("partner_id")), ReceiptFrom(Supplied, OnTheWay, Supplier)});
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
			const FRecordset Rules = EvenArchived(System, "stock.rule", Its);
			if (!Rules.IsEmpty())
			{ // the steps decide by which operation it begins; all else is said once, as Odoo, and stays as somebody changed it
				const FRecordset ByOurs = Rules.Filtered([&](const FRecordset& One)
				{ return BeginsAsSteps(One, First); });
				Base::Write(ByOurs, System.Vals({{"picking_type_id", FValue::Ref(First.Operation.Id())}}));
				return;
			}
			Base::Create(System["stock.rule"], System.Vals({{"name", TextOf(Warehouse, "code") + ": " + TextOf(First.From, "name") + " → " + TextOf(First.To, "name") + " (MTO)"},
			                                                {"action", "pull"},
			                                                {"procure_method", "make_to_order"},
			                                                {"location_src_id", FValue::Ref(First.From.Id())},
			                                                {"location_dest_id", FValue::Ref(First.To.Id())},
			                                                {"location_dest_from_rule", false},
			                                                {"picking_type_id", FValue::Ref(First.Operation.Id())},
			                                                {"route_id", FValue::Ref(Route.Id())},
			                                                {"warehouse_id", FValue::Ref(Warehouse.Id())},
			                                                {"company_id", Warehouse.Get("company_id")}}));
		}

		FRecordset RoutesBetween(const FEnv& System, std::string_view Side, const FRecordset& Warehouse)
		{
			return EvenArchived(System, "stock.route", FDomain{{.Field = Side, .OperatorCode = ST_EQ, .Value = FValue::Ref(Warehouse.Id())}});
		}
		void Rename(const FRecordset& Record, const std::string& Name)
		{
			Base::Write(Record, Record.Env().Vals({{"name", Name}}));
		}
		// The name with `Former` at its beginning put anew; one that begins otherwise is somebody's own and stays.
		void RenameBeginning(const FRecordset& Records, const std::string& Former, const std::string& Now)
		{
			for (const FRecordset&& One : Records)
			{
				if (const std::string Name = TextOf(One, "name"); Name.starts_with(Former))
				{
					Rename(One, Now + Name.substr(Former.size()));
				}
			}
		}
		void RenameRoutesOf(const FFormerly& Before, const std::string& Name)
		{
			const FRecordset& Warehouse = Before.Warehouse;
			RenameBeginning(Warehouse.Related("reception_route_id") | Warehouse.Related("delivery_route_id") | RoutesBetween(Warehouse.Env(), "supplied_wh_id", Warehouse), Before.Name + ":", Name + ":");
			const std::string Former = SuppliedFrom + Before.Name;
			for (const FRecordset&& Route : RoutesBetween(Warehouse.Env(), "supplier_wh_id", Warehouse))
			{
				if (const std::string Was = TextOf(Route, "name"); Was.ends_with(Former))
				{
					Rename(Route, Was.substr(0, Was.size() - Before.Name.size()) + Name);
				}
			}
		}
	} // namespace

	void FollowPartner(const FFormerly& Before)
	{
		const FEnv System = Before.Warehouse.Env();
		const FRecordset Routes = RoutesBetween(System, "supplied_wh_id", Before.Warehouse);
		Base::Write(EvenArchived(System, "stock.rule", FDomain{{.Field = "route_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Routes)}, {.Field = "location_dest_id.usage", .OperatorCode = ST_EQ, .Value = "transit"}, {.Field = "partner_address_id", .OperatorCode = ST_EQ, .Value = StockEngine::LinkOrNone(Before.Partner)}}), System.Vals({{"partner_address_id", Before.Warehouse.Get("partner_id")}}));
	}

	FChainChange ChangedSince(const FFormerly& Before)
	{
		const FRecordset& Warehouse = Before.Warehouse;
		const FRecordset Now = Warehouse.Related("resupply_wh_ids");
		if (IsActive(Warehouse) != Before.bActive)
		{ // those it is supplied from and those it supplies
			return {.Switched = Before.Suppliers | Now | RoutesBetween(Warehouse.Env(), "supplier_wh_id", Warehouse).Mapped("supplied_wh_id")};
		}
		return {.Switched = (Before.Suppliers - Now) | (Now - Before.Suppliers), .bReceives = TextOf(Warehouse, "reception_steps") != Before.ReceptionSteps, .bDelivers = TextOf(Warehouse, "delivery_steps") != Before.DeliverySteps};
	}

	std::vector<FFormerly> BeforeWrite(const FRecordset& Warehouses)
	{
		std::vector<FFormerly> Out;
		for (const FRecordset&& One : Warehouses)
		{
			Out.push_back({.Warehouse = One, .Name = TextOf(One, "name"), .Code = TextOf(One, "code"), .ReceptionSteps = TextOf(One, "reception_steps"), .DeliverySteps = TextOf(One, "delivery_steps"), .Partner = StockEngine::IdIn(One, "partner_id"), .Suppliers = One.Related("resupply_wh_ids"), .bActive = IsActive(One)});
		}
		return Out;
	}

	void RenameRoutes(const FFormerly& Before)
	{
		const FRecordset& Warehouse = Before.Warehouse;
		if (const std::string Name = TextOf(Warehouse, "name"); Name != Before.Name)
		{
			RenameRoutesOf(Before, Name);
		}
		if (const std::string Code = TextOf(Warehouse, "code"); Code != Before.Code)
		{ // on every route: those that buy and those made to order too
			RenameBeginning(EvenArchived(Warehouse.Env(), "stock.rule", FDomain{{.Field = "warehouse_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Warehouse.Id())}}), Before.Code + ":", Code + ":");
		}
	}

	void ApplyChainRoutes(const FRecordset& Warehouse, const FChainChange& Change)
	{
		if (Change.bReceives)
		{
			SetQuarantine(Warehouse);
		}
		if (Change.bDelivers)
		{
			SetMakeToOrderRule(Warehouse);
		}
		const FEnv System = Warehouse.Env();
		const FRecordset Suppliers = Warehouse.Related("resupply_wh_ids") | RoutesBetween(System, "supplied_wh_id", Warehouse).Mapped("supplier_wh_id");
		for (const FRecordset&& Supplier : Suppliers)
		{
			SetResupplyRoute(Warehouse, Supplier, Change.Switched.Contains(Supplier.Id()), false);
		}
		for (const FRecordset&& Supplied : RoutesBetween(System, "supplier_wh_id", Warehouse).Mapped("supplied_wh_id"))
		{
			SetResupplyRoute(Supplied, Warehouse, Change.Switched.Contains(Supplied.Id()), Change.bDelivers);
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
		Stock::ApplyChainRoutes(One, {.Switched = One.Related("resupply_wh_ids")});
	}
	return Made;
}

// The route of a warehouse it is no longer supplied from, and those of an archived one, are archived with their rules.
bool FStepsWarehouse::FollowChainsOnWrite_Implementation(FSuper Super, FVals Vals)
{
	StockEngine::RequireSeen(*this); // one not seen is answered as one not there, before it is read as the system
	const std::vector<Stock::FFormerly> Before = Stock::BeforeWrite(Sudo());
	const bool bDone = Super(Vals); // asks what is given and what is written (FStockWarehouse::OnWrite)
	for (const Stock::FFormerly& One : Before)
	{
		if (Vals.Has("partner_id"))
		{
			Stock::FollowPartner(One);
		}
		Stock::ApplyChainRoutes(One.Warehouse, Stock::ChangedSince(One));
	}
	return bDone;
}

void FStepsWarehouse::ApplyChainRoutes_Implementation()
{
	const std::string Before = Stock::VersionBefore(Env(), "stock");
	const bool bHaveThem = !Before.empty() && Before != "1.0" && Before != "1.1"; // then what people changed or deleted of them is theirs to say
	const bool bRouteAgain = Stock::IsMadeAgain(Env(), "stock.route_warehouse0_mto");
	// Those the caller sees: every one for the system, which installs and upgrades.
	for (const FRecordset&& Warehouse : Base::Search(Env()["stock.warehouse"], FDomain()))
	{
		if (bHaveThem)
		{
			if (bRouteAgain)
			{ // its rules went with it
				Stock::SetMakeToOrderRule(Warehouse);
			}
			continue;
		}
		Stock::RenewDeliverySteps(Warehouse);
		Stock::ApplyChainRoutes(Warehouse, {.Switched = Warehouse.Related("resupply_wh_ids")});
	}
}

#undef LOCTEXT_NAMESPACE
