// What a warehouse is made of, as Odoo makes it: its locations, its operation types with their numbering, and the two
// routes that say how goods come in and go out. They are made with the warehouse, and follow its steps, name and code.
#include "Stock.h"
#include "StockEngineParts.h"
#include "StockOperationType.h"
#include "StockRoutes.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "stock/StockMoves.h"

#include <array>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	// Which places and operations a warehouse's steps use: one-step receipts go straight to stock, two pass through
	// Input, three through Input and Quality Control; deliveries may be picked to Output and packed in a Packing Zone.
	struct FSteps
	{
		bool bInput = false, bQuality = false, bOutput = false, bPacking = false;

		explicit FSteps(const FRecordset& Warehouse)
		{
			const std::string_view Reception = Warehouse.Get("reception_steps").AsStr();
			const std::string_view Delivery = Warehouse.Get("delivery_steps").AsStr();
			bInput = Reception != "one_step";
			bQuality = Reception == "three_steps";
			bOutput = Delivery != "ship_only";
			bPacking = Delivery == "pick_pack_ship";
		}
	};

	// A place of the warehouse: the field that holds it, its name, and whether stock there belongs to the order it was
	// brought for (section 3.4 of the design).
	struct FPlace
	{
		const char* Field;
		const char* Name;
		bool bChainOnly;
	};
	constexpr std::array<FPlace, 5> Places{{
		{.Field = "lot_stock_id", .Name = "Stock", .bChainOnly = false},
		{.Field = "wh_input_stock_loc_id", .Name = "Input", .bChainOnly = false},
		{.Field = "wh_qc_stock_loc_id", .Name = "Quality Control", .bChainOnly = false},
		{.Field = "wh_output_stock_loc_id", .Name = "Output", .bChainOnly = true},
		{.Field = "wh_pack_stock_loc_id", .Name = "Packing Zone", .bChainOnly = true},
	}};

	// An operation of the warehouse: the field that holds it, its name, kind, the code its numbers start with, its step.
	struct FOperation
	{
		const char* Field;
		const char* Name;
		const char* Code;
		const char* SequenceCode;
		const char* Step;
	};
	constexpr std::array<FOperation, 7> Operations{{
		{.Field = "in_type_id", .Name = "Receipts", .Code = "incoming", .SequenceCode = "IN", .Step = "receive"},
		{.Field = "qc_type_id", .Name = "Quality Control", .Code = "internal", .SequenceCode = "QC", .Step = "inspect"},
		{.Field = "store_type_id", .Name = "Storage", .Code = "internal", .SequenceCode = "STOR", .Step = "put_away"},
		{.Field = "int_type_id", .Name = "Internal Transfers", .Code = "internal", .SequenceCode = "INT", .Step = "internal"},
		{.Field = "pick_type_id", .Name = "Pick", .Code = "internal", .SequenceCode = "PICK", .Step = "pick"},
		{.Field = "pack_type_id", .Name = "Pack", .Code = "internal", .SequenceCode = "PACK", .Step = "pack"},
		{.Field = "out_type_id", .Name = "Delivery Orders", .Code = "outgoing", .SequenceCode = "OUT", .Step = "ship"},
	}};

	std::string Text(std::string_view Value)
	{
		return std::string(Value);
	}

	// The warehouse's view location, its places under it, and the links to them on the warehouse.
	void MakeLocations(const FEnv& System, const FRecordset& Warehouse)
	{
		const FValue Company = FValue::Ref(Warehouse.Related("company_id").Id());
		const FRecordset View = Base::Create(System["stock.location"], System.Vals({{"name", Text(Warehouse.Get("code").AsStr())},
		                                                                            {"usage", "view"},
		                                                                            {"location_id", FValue::Ref(System.Ref("stock.stock_location_locations").Id())},
		                                                                            {"company_id", Company}}));
		FVals Links = System.Vals({{"view_location_id", FValue::Ref(View.Id())}}); // which gives its places their warehouse
		for (const FPlace& Place : Places)
		{
			const FRecordset Made = Base::Create(System["stock.location"], System.Vals({{"name", Place.Name},
			                                                                            {"usage", "internal"},
			                                                                            {"location_id", FValue::Ref(View.Id())},
			                                                                            {"company_id", Company},
			                                                                            {"chain_only", Place.bChainOnly}}));
			Links.Set(Place.Field, FValue::Ref(Made.Id()));
		}
		Base::Write(Warehouse, Links);
	}

	// The warehouse's operation types, each made with its numbering (FStockPickingType::MakeWhole).
	void MakeOperationTypes(const FEnv& System, const FRecordset& Warehouse)
	{
		const FValue Company = FValue::Ref(Warehouse.Related("company_id").Id());
		FVals Links = System.Vals({});
		int Sequence = 1;
		for (const FOperation& Operation : Operations)
		{
			const bool bMakesLots = std::string_view(Operation.Step) == "receive"; // the others find them made
			const FRecordset Made = Base::Create(System["stock.picking.type"], System.Vals({{"name", Operation.Name},
			                                                                                {"code", Operation.Code},
			                                                                                {"sequence_code", Operation.SequenceCode},
			                                                                                {"step", Operation.Step},
			                                                                                {"use_create_lots", bMakesLots},
			                                                                                {"sequence", Sequence},
			                                                                                {"warehouse_id", FValue::Ref(Warehouse.Id())},
			                                                                                {"company_id", Company}}));
			++Sequence;
			Links.Set(Operation.Field, FValue::Ref(Made.Id()));
		}
		Base::Write(Warehouse, Links);
	}

	// The two routes, empty: ApplySteps gives them their names and rules.
	void MakeRoutes(const FEnv& System, const FRecordset& Warehouse)
	{
		FVals Links = System.Vals({});
		int Sequence = 9;
		for (const char* Field : {"reception_route_id", "delivery_route_id"})
		{
			const FRecordset Made = Base::Create(System["stock.route"], System.Vals({{"name", Field},
			                                                                         {"sequence", Sequence},
			                                                                         {"warehouse_selectable", true},
			                                                                         {"product_selectable", false},
			                                                                         {"company_id", FValue::Ref(Warehouse.Related("company_id").Id())},
			                                                                         {"warehouse_ids", FValue::Ids({Warehouse.Id()})}}));
			++Sequence;
			Links.Set(Field, FValue::Ref(Made.Id()));
		}
		Base::Write(Warehouse, Links);
	}

	// What the steps leave in use is active, the rest archived, so that nothing made for the warehouse is ever lost. A
	// place the warehouse keeps its stock in, or is the view of, stays as it is, whatever step it was given for too.
	void SetActive(const FEnv& System, const FRecordset& Warehouse, const FSteps& Steps)
	{
		const FRecordset Own = Warehouse.Related("lot_stock_id") | Warehouse.Related("view_location_id");
		const auto Set = [&](const char* Field, bool bActive)
		{
			const FRecordset Record = Warehouse.Related(Field);
			const bool bOwnPlace = Record.Model() == "stock.location" && Own.Contains(Record.Id());
			if (!bOwnPlace && Record.Get("active").AsBool() != bActive) // a record read by its id is read archived or not
			{
				Base::Write(Record, System.Vals({{"active", bActive}}));
			}
		};
		Set("wh_input_stock_loc_id", Steps.bInput);
		Set("wh_qc_stock_loc_id", Steps.bQuality);
		Set("wh_output_stock_loc_id", Steps.bOutput);
		Set("wh_pack_stock_loc_id", Steps.bPacking);
		Set("qc_type_id", Steps.bQuality);
		Set("store_type_id", Steps.bInput);
		Set("pick_type_id", Steps.bOutput);
		Set("pack_type_id", Steps.bPacking);
	}

	FValue Place(const FRecordset& Warehouse, const char* Field)
	{
		return FValue::Ref(Warehouse.Related(Field).Id());
	}

	// Where each operation takes goods from and brings them to, by the steps; receipts and deliveries return each other.
	void SetOperationPlaces(const FEnv& System, const FRecordset& Warehouse, const FSteps& Steps)
	{
		const FValue Vendors = FValue::Ref(System.Ref("stock.stock_location_suppliers").Id());
		const FValue Customers = FValue::Ref(System.Ref("stock.stock_location_customers").Id());
		const FValue Stock = Place(Warehouse, "lot_stock_id");
		const FValue Input = Place(Warehouse, "wh_input_stock_loc_id");
		const FValue Quality = Place(Warehouse, "wh_qc_stock_loc_id");
		const FValue Output = Place(Warehouse, "wh_output_stock_loc_id");
		const FValue Packing = Place(Warehouse, "wh_pack_stock_loc_id");
		const auto Set = [&](const char* Field, const FValue& From, const FValue& To)
		{ Base::Write(Warehouse.Related(Field), System.Vals({{"default_location_src_id", From}, {"default_location_dest_id", To}})); };
		Set("in_type_id", Vendors, Steps.bInput ? Input : Stock);
		Set("qc_type_id", Input, Quality);
		Set("store_type_id", Steps.bQuality ? Quality : Input, Stock);
		Set("int_type_id", Stock, Stock);
		Set("pick_type_id", Stock, Steps.bPacking ? Packing : Output);
		Set("pack_type_id", Packing, Output);
		Set("out_type_id", Steps.bOutput ? Output : Stock, Customers);
		Base::Write(Warehouse.Related("in_type_id"), System.Vals({{"return_picking_type_id", Place(Warehouse, "out_type_id")}}));
		Base::Write(Warehouse.Related("out_type_id"), System.Vals({{"return_picking_type_id", Place(Warehouse, "in_type_id")}}));
	}
} // namespace

namespace
{
	// One rule of a route: from where to where, by which operation, and whether the goods are taken from stock or brought
	// for the demand that asked for them.
	struct FRuleStep
	{
		const char* From;
		const char* To;
		const char* Operation;
		const char* Action;
		const char* Procure;
	};

	// The rules of a route, as the steps have them.
	void MakeRules(const FEnv& System, const FRecordset& Warehouse, const char* RouteField, std::initializer_list<FRuleStep> Rules)
	{
		std::vector<Stock::FRuleToKeep> Kept;
		for (const FRuleStep& Rule : Rules)
		{
			const std::string_view To(Rule.To);
			Kept.push_back({.From = Warehouse.Related(Rule.From), .To = To.starts_with('@') ? System.Ref(To.substr(1)) : Warehouse.Related(To), .Operation = Warehouse.Related(Rule.Operation), .Action = Rule.Action, .Procure = Rule.Procure});
		}
		Stock::KeepRules(Warehouse.Related(RouteField), Kept);
	}

	// Names the route of what is received after the warehouse and its steps, and gives it its rules, as Odoo since 18: goods
	// are pushed on from Input to stock.
	void SetReceptionRoute(const FEnv& System, const FRecordset& Warehouse, const FSteps& Steps)
	{
		const char* In = ": Receive in 1 step";
		if (Steps.bQuality)
		{
			In = ": Receive in 3 steps";
		}
		else if (Steps.bInput)
		{
			In = ": Receive in 2 steps";
		}
		Base::Write(Warehouse.Related("reception_route_id"), System.Vals({{"name", Text(Warehouse.Get("name").AsStr()) + In}}));
		if (Steps.bQuality)
		{
			MakeRules(System, Warehouse, "reception_route_id", {{.From = "wh_input_stock_loc_id", .To = "wh_qc_stock_loc_id", .Operation = "qc_type_id", .Action = "push", .Procure = "make_to_order"}, {.From = "wh_qc_stock_loc_id", .To = "lot_stock_id", .Operation = "store_type_id", .Action = "push", .Procure = "make_to_order"}});
		}
		else if (Steps.bInput)
		{
			MakeRules(System, Warehouse, "reception_route_id", {{.From = "wh_input_stock_loc_id", .To = "lot_stock_id", .Operation = "store_type_id", .Action = "push", .Procure = "make_to_order"}});
		}
		else
		{
			MakeRules(System, Warehouse, "reception_route_id", {});
		}
	}

	// The same for what is delivered: pulled from stock by the first step alone, meant for the customer from the start, and
	// pushed on by each later one once the step before is done.
	void SetDeliveryRoute(const FEnv& System, const FRecordset& Warehouse, const FSteps& Steps)
	{
		const char* Out = ": Deliver in 1 step";
		if (Steps.bPacking)
		{
			Out = ": Deliver in 3 steps";
		}
		else if (Steps.bOutput)
		{
			Out = ": Deliver in 2 steps";
		}
		Base::Write(Warehouse.Related("delivery_route_id"), System.Vals({{"name", Text(Warehouse.Get("name").AsStr()) + Out}}));
		const FRuleStep Pick{.From = "lot_stock_id", .To = "@stock.stock_location_customers", .Operation = "pick_type_id", .Action = "pull", .Procure = "make_to_stock"};
		const FRuleStep Ship{.From = "wh_output_stock_loc_id", .To = "@stock.stock_location_customers", .Operation = "out_type_id", .Action = "push", .Procure = "make_to_order"};
		if (Steps.bPacking)
		{
			MakeRules(System, Warehouse, "delivery_route_id", {Pick, {.From = "wh_pack_stock_loc_id", .To = "wh_output_stock_loc_id", .Operation = "pack_type_id", .Action = "push", .Procure = "make_to_order"}, Ship});
		}
		else if (Steps.bOutput)
		{
			MakeRules(System, Warehouse, "delivery_route_id", {Pick, Ship});
		}
		else
		{
			MakeRules(System, Warehouse, "delivery_route_id", {{.From = "lot_stock_id", .To = "@stock.stock_location_customers", .Operation = "out_type_id", .Action = "pull", .Procure = "make_to_stock"}});
		}
	}

	// Which routes of a warehouse are brought in line with its steps.
	struct FRoutesToSet
	{
		bool bReception = true;
		bool bDelivery = true;
	};

	void SetRoutes(const FEnv& System, const FRecordset& Warehouse, const FSteps& Steps, const FRoutesToSet& Which = {})
	{
		if (Which.bReception)
		{
			SetReceptionRoute(System, Warehouse, Steps);
		}
		if (Which.bDelivery)
		{
			SetDeliveryRoute(System, Warehouse, Steps);
		}
	}

	// Brings everything made for the warehouse in line with its steps and its name; its internal transfers follow the places
	// there are (Stock::FollowPlaces). A route whose own steps did not change is left as it is, with the rules people gave it.
	void ApplySteps(const FEnv& System, const FRecordset& Warehouse, const FRoutesToSet& Which = {})
	{
		const FSteps Steps(Warehouse);
		SetActive(System, Warehouse, Steps);
		SetOperationPlaces(System, Warehouse, Steps);
		SetRoutes(System, Warehouse, Steps, Which);
	}

	// As Odoo's warehouse write of "active": its view place and the places under it, its operation types, its rules and
	// the routes of it alone follow it. The places refuse while they hold stock or unfinished work starts or ends at one
	// (FStockLocation::OnWrite), which is also Odoo's refusal while operations are ongoing. Restored, the steps archive
	// again what they do not use.
	void FollowActive(const FEnv& System, const FRecordset& Warehouse, bool bActive)
	{
		const FContextScope Archived = System.WithContext({{"active_test", false}});
		const FVals Active = System.Vals({{"active", bActive}});
		Base::Write(Warehouse.Related("view_location_id"), Active);
		const FDomain Its{{.Field = "warehouse_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Warehouse.Id())}};
		Base::Write(Base::Search(System["stock.picking.type"], Its), Active);
		Base::Write(Base::Search(System["stock.rule"], Its), Active);
		Base::Write(Base::Search(System["stock.route"], FDomain{{.Field = "warehouse_ids", .OperatorCode = ST_EQ, .Value = FValue::Ref(Warehouse.Id())}}).Filtered([](const FRecordset& Route)
		{ return Route.Related("warehouse_ids").Ids().size() == 1; }),
		            Active);
		if (bActive)
		{
			ApplySteps(System, Warehouse);
			Stock::FollowPlaces(Warehouse);
		}
	}

	// A new code renames the view location; the numbers start with it by Stock::RenewPrefixes.
	void ApplyCode(const FEnv& System, const FRecordset& Warehouse)
	{
		const std::string Code = Text(Warehouse.Get("code").AsStr());
		Base::Write(Warehouse.Related("view_location_id"), System.Vals({{"name", Code}}));
	}

	// Whether these values change the field of the warehouse: a form may send again what it has.
	bool GivesOther(const FRecordset& Warehouse, const FVals& Vals, const char* Field)
	{
		return Vals.Has(Field) && Vals.Get(Field).AsStr() != Warehouse.Get(Field).AsStr();
	}
} // namespace

// The records a warehouse is made of are made by the system: whoever made the warehouse was allowed to (the right to
// create one was asked by Super), and what follows from it is the app's, not the person's to choose or refuse.
namespace
{
	// A warehouse's own places, types and routes, those it is supplied from and its company.
	constexpr auto WarehouseLinks = std::to_array<std::pair<std::string_view, std::string_view>>({{"resupply_wh_ids", "stock.warehouse"}, {"view_location_id", "stock.location"}, {"lot_stock_id", "stock.location"}, {"wh_input_stock_loc_id", "stock.location"}, {"wh_qc_stock_loc_id", "stock.location"}, {"wh_output_stock_loc_id", "stock.location"}, {"wh_pack_stock_loc_id", "stock.location"}, {"in_type_id", "stock.picking.type"}, {"out_type_id", "stock.picking.type"}, {"pick_type_id", "stock.picking.type"}, {"pack_type_id", "stock.picking.type"}, {"int_type_id", "stock.picking.type"}, {"qc_type_id", "stock.picking.type"}, {"store_type_id", "stock.picking.type"}, {"reception_route_id", "stock.route"}, {"delivery_route_id", "stock.route"}, {"resupply_route_ids", "stock.route"}, {"company_id", "res.company"}});
} // namespace

FRecordset FStockWarehouse::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	StockEngine::TakeStartingLinks(*this, Vals, WarehouseLinks);
	const FRecordset Made = Super(Vals);
	const FEnv System = Env().Sudo();
	for (const FRecordset&& One : Made.Sudo())
	{
		MakeLocations(System, One);
		MakeOperationTypes(System, One);
		MakeRoutes(System, One);
		ApplySteps(System, One);
		Stock::FollowPlaces(One);
	}
	return Made;
}

// Steps changed archive the places no longer used, and a warehouse archived all of its own (FollowActive): a place that
// still holds or holds back stock refuses it, as Odoo, and one where an unfinished move or line starts or ends, unlike
// Odoo, whose transfers would go on taking goods to a place nobody sees (FStockLocation::OnWrite). The operation types
// are archived with them, as Odoo's _update_reception/delivery do.
bool FStockWarehouse::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	// One not seen is answered as one not there, before what follows the write reads it as the system.
	StockEngine::RequireSeen(*this);
	StockEngine::RequireGivenSeen(Env(), Vals, WarehouseLinks);
	const std::vector<st_id> ViewsBefore = Sudo().Mapped("view_location_id").Ids();
	const auto WithOther = [&](const char* Field)
	{ return Sudo().Filtered([&](const FRecordset& One)
	  { return GivesOther(One, Vals, Field); }); };
	const FRecordset Receiving = WithOther("reception_steps");
	const FRecordset Delivering = WithOther("delivery_steps");
	const FRecordset Stepping = Receiving | Delivering;
	const FRecordset Moving = Stepping.Filtered(Stock::ShowsInternalTransfers);
	const FRecordset Counting = Vals.Has("code") ? Stock::TypesCountingThemselves(*this) : Env()["stock.picking.type"];
	const std::vector<Stock::FFormerly> Before = Stock::BeforeWrite(Sudo());
	const bool bDone = Super(Vals);
	for (const Stock::FFormerly& One : Before) // before other steps give the routes the names of those
	{
		Stock::RenameRoutes(One);
	}
	Stock::RenewPrefixes(Counting);   // those made by hand too
	if (Vals.Has("view_location_id")) // the places under the view it had and the one it has
	{
		std::vector<st_id> Views = Sudo().Mapped("view_location_id").Ids();
		Views.insert(Views.end(), ViewsBefore.begin(), ViewsBefore.end());
		Stock::RefreshWarehouses(Env(), Views);
	}
	const FEnv System = Env().Sudo();
	for (const FRecordset&& One : Sudo())
	{
		if (Vals.Has("code"))
		{
			ApplyCode(System, One);
		}
		if (Stepping.Contains(One.Id()))
		{
			ApplySteps(System, One, {.bReception = Receiving.Contains(One.Id()), .bDelivery = Delivering.Contains(One.Id())});
			if (Moving.Contains(One.Id()) != Stock::ShowsInternalTransfers(One))
			{
				Stock::FollowPlaces(One);
			}
		}
		if (Vals.Has("active")) // after the steps, which would make what they use active again
		{
			FollowActive(System, One, Vals.Get("active").AsBool());
		}
	}
	return bDone;
}
bool FStockWarehouse::RefuseUnlinkWhileUsed_Implementation(FSuper Super)
{
	// One the user may not see or delete is answered so, before what is of it is sought.
	StockEngine::RequireSeen(*this);
	CheckAccess(EPerm::Unlink);
	const FEnv System = Env().Sudo();
	const FValue Ids = FValue::Ids(*this); // kept by the environment while the searches run
	const auto Any = [&](const char* Model, FDomain Domain)
	{ return !Base::Search(System[Model], Domain.WithArchived().Limit(1)).IsEmpty(); };
	const FDomain Of{{.Field = "warehouse_id", .OperatorCode = ST_IN, .Value = Ids}};
	const bool bUsed = Any("stock.location", Of) || Any("stock.picking.type", Of) || Any("stock.rule", Of) || Any("stock.route", FDomain{{.Field = "warehouse_ids", .OperatorCode = ST_IN, .Value = Ids}} || FDomain{{.Field = "supplied_wh_id", .OperatorCode = ST_IN, .Value = Ids}} || FDomain{{.Field = "supplier_wh_id", .OperatorCode = ST_IN, .Value = Ids}});
	if (bUsed)
	{
		throw FError(LOCTEXT("WarehouseInUse", "A warehouse is archived, not deleted, while places, operation types, rules or routes are of it: deleted, they would be left of no warehouse."));
	}
	return Super();
}

// ---- what routes and rules are given ----

namespace
{
	using FLinks = std::pair<std::string_view, std::string_view>;
	constexpr auto RouteLinks = std::to_array<FLinks>({{"warehouse_ids", "stock.warehouse"}, {"supplied_wh_id", "stock.warehouse"}, {"supplier_wh_id", "stock.warehouse"}, {"company_id", "res.company"}});
	constexpr auto RuleLinks = std::to_array<FLinks>({{"location_src_id", "stock.location"}, {"location_dest_id", "stock.location"}, {"route_id", "stock.route"}, {"picking_type_id", "stock.picking.type"}, {"warehouse_id", "stock.warehouse"}, {"propagate_warehouse_id", "stock.warehouse"}, {"company_id", "res.company"}});
} // namespace

// A rule from a place, or into one, that the user may not see would move stock out of their sight on the next order: what
// is given is asked first, and one not seen is answered as one not there (StockEngine::RequireGivenSeen).
FRecordset FStockRoute::AskLinksOnCreate_Implementation(FSuper Super, FVals Vals)
{
	StockEngine::TakeStartingLinks(*this, Vals, RouteLinks);
	return Super(Vals);
}
bool FStockRoute::AskLinksOnWrite_Implementation(FSuper Super, FVals Vals)
{
	StockEngine::RequireGivenSeen(Env(), Vals, RouteLinks);
	return Super(Vals);
}
bool FStockRoute::KeepRulesOfOthers_Implementation(FSuper Super)
{
	StockEngine::RequireSeen(*this);
	CheckAccess(EPerm::Unlink); // before anything is said of the rules that use it
	const FEnv System = Env().Sudo();
	const FEnv User = Env();
	const FContextScope Archived = System.WithContext({{"active_test", false}});
	const FContextScope Seeing = User.WithContext({{"active_test", false}});
	// access: asked of the user right below; the refusal says nothing of whose rules they are
	const FRecordset Rules = Base::Search(System["stock.rule"], FDomain{{.Field = "route_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Ids())}});
	if (!(Rules - User["stock.rule"].Browse(Rules.Ids()).Seen().Sudo()).IsEmpty())
	{
		throw FError(LOCTEXT("RouteInUse", "This route cannot be deleted, because rules still use it. Archive it instead."));
	}
	return Super();
}
FRecordset FStockRule::AskLinksOnCreate_Implementation(FSuper Super, FVals Vals)
{
	StockEngine::TakeStartingLinks(*this, Vals, RuleLinks);
	return Super(Vals);
}
bool FStockRule::AskLinksOnWrite_Implementation(FSuper Super, FVals Vals)
{
	StockEngine::RequireGivenSeen(Env(), Vals, RuleLinks);
	return Super(Vals);
}

void Stock::RenewDeliverySteps(const FRecordset& Warehouse)
{
	const FRecordset Pulled = Base::Search(Warehouse.Env()["stock.rule"], FDomain{{.Field = "route_id", .OperatorCode = ST_EQ, .Value = Warehouse.Get("delivery_route_id")}, {.Field = "action", .OperatorCode = ST_EQ, .Value = "pull"}}.WithArchived());
	if (Pulled.Ids().size() < 2)
	{
		return;
	}
	SetRoutes(Warehouse.Env(), Warehouse, FSteps(Warehouse), {.bReception = false});
	// The steps already made go on as they are: each says it ends where it does, or the forecast counted the goods at every step.
	constexpr uint32_t AtOnce = 1000;
	Warehouse.Env()["stock.move"].ForEachBatch(OpenMoves() && FDomain{{.Field = "warehouse_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Warehouse.Id())}, {.Field = "location_final_id", .OperatorCode = ST_NE, .Value = FValue()}}, AtOnce, [](const FRecordset& Moves)
	{
		for (const FRecordset&& Move : Moves)
		{
			if (!StockEngine::Unfinished(Move.Related("move_dest_ids")).IsEmpty())
			{
				Base::Write(Move, Move.Env().Vals({{"location_final_id", Move.Get("location_dest_id")}}));
			}
		}
	});
}

#undef LOCTEXT_NAMESPACE
