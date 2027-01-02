// The Inventory app as a library Strata mounts: its models, complete category and location names, and keeping the
// feature roles in step with their settings.
#include "Stock.h"
#include "StockApproval.h"
#include "StockAtDate.h"
#include "StockBackorder.h"
#include "StockBatch.h"
#include "StockCompany.h"
#include "StockCorrect.h"
#include "StockCount.h"
#include "StockEngineParts.h"
#include "StockForecast.h"
#include "StockLabels.h"
#include "StockLoose.h"
#include "StockLots.h"
#include "StockMoves.h"
#include "StockPackages.h"
#include "StockPerCompany.h"
#include "StockProductScreen.h"
#include "StockPutInPack.h"
#include "StockPutaway.h"
#include "StockRelocate.h"
#include "StockReplenish.h"
#include "StockReturn.h"
#include "StockRoles.h"
#include "StockScrap.h"
#include "StockScreens.h"
#include "StockSteps.h"
#include "StockSuggest.h"
#include "StockWave.h"
#include "Strata/Base.h"
#include "Strata/Model.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	// How a tree's records are called by their whole way down, as Odoo writes it.
	struct FWayDown
	{
		const char* Model;
		const char* Parent;
		const char* Between;
		bool bAnewAtViews; // begins at the nearest one of type View
	};
	constexpr FWayDown WholeCategoryNames{.Model = "product.category", .Parent = "parent_id", .Between = " / ", .bAnewAtViews = false};
	// "WH/Stock/Shelf 1": what is above the warehouse says nothing to who reads it.
	constexpr FWayDown WholePlaceNames{.Model = "stock.location", .Parent = "location_id", .Between = "/", .bAnewAtViews = true};

	std::string CompleteNameOf(const FRecordset& Record, const FWayDown& Way)
	{
		std::vector<std::string> Names;
		for (FRecordset At = Record; !At.IsEmpty(); At = At.Related(Way.Parent))
		{
			Names.emplace_back(At.Get("name").AsStr());
			if (Way.bAnewAtViews && At.Get("usage").AsStr() == "view")
			{
				break;
			}
		}
		std::ranges::reverse(Names);
		std::string Out;
		for (const std::string& Name : Names)
		{
			if (!Out.empty())
			{
				Out += Way.Between;
			}
			Out += Name;
		}
		return Out;
	}

	// Gives these records the complete names they do not have yet, as the system.
	void KeepCompleteNames(const FRecordset& Records, const FWayDown& Way)
	{
		for (const FRecordset&& Record : Records)
		{
			const std::string Complete = CompleteNameOf(Record, Way);
			// untested (never so): writing the complete name it already has changes nothing a reader can see.
			if (std::string(Record.Get("complete_name").AsStr()) == Complete)
			{
				// untested: leaving out the write of a complete name that already matches changes nothing a reader can see.
				continue;
			}
			Base::Write(Record, Record.Env().Vals({{"complete_name", FValue(std::string_view(Complete))}}));
		}
	}

	// Gives these records and those below them their complete names, after a name or a parent changed: every one below, as
	// the system, whoever may see it and archived or not, else one restored or read by another company says an old name. The
	// right to the records themselves was asked by whoever wrote them; the name only follows from it.
	// review: the complete name is kept by this hook instead of a stored compute, which cannot depend on itself through its parent.
	void RefreshCompleteNames(const FEnv& Where, const FWayDown& Way, const std::vector<st_id>& Ids)
	{
		const FEnv System = Where.Sudo();
		const FContextScope Archived = System.WithContext({{"active_test", false}});
		// Whoever renames one above has it until they save, and finds only what is below it by then: who comes second waits, and
		// sees what the first one made or how they called it (882).
		FRecordset Higher = System[Way.Model].Browse(Ids).Mapped(Way.Parent);
		for (FRecordset Next = Higher.Mapped(Way.Parent) - Higher; !Next.IsEmpty(); Next = Next.Mapped(Way.Parent) - Higher)
		{
			Higher = Higher | Next;
		}
		if (!Higher.IsEmpty())
		{
			Higher.LockForChange();
		}
		KeepCompleteNames(Base::Search(System[Way.Model], FDomain{{.Field = "id", .OperatorCode = ST_CHILD_OF, .Value = FValue::Ids(Ids)}}), Way);
	}

	// review: the server's menu filter checks the roles a user holds rather than the yes-or-no settings that stand for
	// a role, so a switch is kept as an implied base of Inventory's user role. Confirm this is the right place for it;
	// a menu check that read switches would let these hooks go.
	// The units and storage location menus ask for their roles. Inventory users hold each only while its setting is on,
	// so the server's own menu filter hides the menus when it is off and shows them for every Inventory user when it is on.
	void KeepFeatureRolesInStep(const FEnv& Where)
	{
		Stock::KeepRoleInStep(Where, "group_uom", "stock.group_uom");
		Stock::KeepRoleInStep(Where, "group_stock_multi_locations", "stock.group_stock_multi_locations");
		if (Stock::KeepRoleInStep(Where, "group_stock_production_lot", "stock.group_production_lot") == false)
		{
			StockEngine::RequireNoNumberedProducts(Where);
		}
		if (Stock::KeepRoleInStep(Where, "group_tracking_lot", "stock.group_tracking_lot"))
		{
			StockEngine::RequireNothingCounted(Where);
			StockEngine::FollowOpenBatches(Where);
		}
		Stock::KeepRoleInStep(Where, "group_lot_on_delivery_slip", "stock.group_lot_on_delivery_slip");
		if (Stock::KeepRoleInStep(Where, "group_stock_tracking_owner", "stock.group_tracking_owner") == false)
		{
			StockEngine::RequireNoGoodsOfOthers(Where);
		}
		if (Stock::KeepRoleInStep(Where, "group_stock_picking_batch", "stock.group_stock_picking_batch") == false)
		{
			StockEngine::CallOffOpenBatches(Where);
		}
		Stock::KeepRoleInStep(Where, "group_warning_stock", "stock.group_warning_stock");
		StockEngine::OfferRemovalStrategies(Where);
	}
} // namespace

namespace
{
	// Set while the warehouses are refreshed: the places written then are not refreshed again, each on its own.
	thread_local bool GRefreshingWarehouses = false;
	struct FRefreshingWarehouses
	{
		FRefreshingWarehouses() noexcept
		{
			GRefreshingWarehouses = true;
		}
		~FRefreshingWarehouses()
		{
			GRefreshingWarehouses = false;
		}
		FRefreshingWarehouses(const FRefreshingWarehouses&) = delete;
		FRefreshingWarehouses& operator=(const FRefreshingWarehouses&) = delete;
		FRefreshingWarehouses(FRefreshingWarehouses&&) = delete;
		FRefreshingWarehouses& operator=(FRefreshingWarehouses&&) = delete;
	};
} // namespace

namespace
{
	// The warehouse of each view a warehouse has, archived ones too.
	std::map<st_id, st_id> WarehousesByView(const FEnv& System)
	{
		std::map<st_id, st_id> ByView;
		for (const FRecordset&& Warehouse : Base::Search(System["stock.warehouse"], FDomain{{.Field = "view_location_id", .OperatorCode = ST_NE, .Value = FValue()}}))
		{
			ByView[Warehouse.Related("view_location_id").Id()] = Warehouse.Id();
		}
		return ByView;
	}
	// The warehouse of the place above this one: as it was just given to it, else as it has it. 0 at the root.
	st_id WarehouseAbove(const FRecordset& Place, const std::map<st_id, st_id>& Given)
	{
		const st_id Parent = StockEngine::IdIn(Place, "location_id");
		if (const auto Above = Given.find(Parent); Above != Given.end())
		{
			return Above->second;
		}
		return Parent != 0 ? StockEngine::IdIn(Place.Related("location_id"), "warehouse_id") : 0;
	}
} // namespace

std::vector<st_id> Stock::RefreshWarehouses(const FEnv& Where, const std::vector<st_id>& Places)
{
	std::vector<st_id> Changed;
	if (GRefreshingWarehouses)
	{
		return Changed; // untested (always so): the places under these are refreshed by the call already under way
	}
	const FRefreshingWarehouses Refreshing;
	const FEnv System = Where.Sudo();
	const FContextScope Archived = System.WithContext({{"active_test", false}}); // archived places and warehouses count
	const std::map<st_id, st_id> WarehouseOfView = WarehousesByView(System);
	// The places above these are kept first, and read as they are then: one moved at the same time, or given another
	// warehouse by a move above it, is waited for (two who move a place and make one under it at once).
	// review: a place moved while another moves a place above it waits, holding its own row, for the parent that the
	// other's refresh writes after its own: PostgreSQL refuses one, which is run again
	System["stock.location"].Browse(Places).Exists().Mapped("location_id").LockForChange();
	std::vector<FRecordset> Left;
	std::map<st_id, bool> InTree;
	for (const FRecordset&& Place : Base::Search(System["stock.location"], FDomain{{.Field = "id", .OperatorCode = ST_CHILD_OF, .Value = FValue::Ids(Places)}}))
	{
		Left.push_back(Place);
		InTree[Place.Id()] = true;
	}
	// Each place is of the warehouse whose view it is, else of its parent's: the parents in the tree first.
	std::map<st_id, st_id> Given;
	while (!Left.empty())
	{
		std::vector<FRecordset> Later;
		for (const FRecordset& Place : Left)
		{
			const st_id Parent = StockEngine::IdIn(Place, "location_id"); // none at the root
			if (InTree.contains(Parent) && !Given.contains(Parent))
			{
				Later.push_back(Place);
				continue;
			}
			const auto View = WarehouseOfView.find(Place.Id());
			const st_id Found = View != WarehouseOfView.end() ? View->second : WarehouseAbove(Place, Given);
			Given[Place.Id()] = Found;
			// untested (always so): writing the warehouse a place already has changes nothing a reader can see
			if (StockEngine::IdIn(Place, "warehouse_id") != Found)
			{
				Base::Write(Place, System.Vals({{"warehouse_id", (Found != 0) ? FValue::Ref(Found) : FValue()}}));
				Changed.push_back(Place.Id());
			}
		}
		Left = std::move(Later);
	}
	return Changed;
}

namespace
{
	// The place above a place and its company, asked of the user: one not seen is answered as one not there.
	constexpr auto PlaceLinks = std::to_array<std::pair<std::string_view, std::string_view>>({{"location_id", "stock.location"}, {"company_id", "res.company"}});
	// The routes a product or category is given, and a product's company: one the user may not see is answered as one
	// that is not there.
	constexpr auto RoutesGiven = std::to_array<std::pair<std::string_view, std::string_view>>({{"route_ids", "stock.route"}});
	constexpr uint32_t PlacesAtOnce = 500;
	constexpr auto ProductLinks = std::to_array<std::pair<std::string_view, std::string_view>>({{"route_ids", "stock.route"}, {"company_id", "res.company"}});
} // namespace

FRecordset FStockLocation::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	// The place above is one the user sees: one they may not is answered as one that is not there.
	StockEngine::TakeStartingLinks(*this, Vals, PlaceLinks);
	FRecordset Made;
	Env().Atomic([&]
	{
		Made = Super(Vals);
		// The rules were asked before the warehouse was known: asked again, of what the places are now, first.
		Stock::RefreshWarehouses(Env(), Made.Ids());
		StockEngine::RequireSeen(Env()["stock.location"].Browse(Made.Ids()));
		RefreshCompleteNames(Env(), WholePlaceNames, Made.Ids());
	});
	return Made;
}

namespace
{
	// The names of the places the user may read, joined: those they may not are not counted.
	std::string PlaceNames(const FEnv& UserEnv, const FRecordset& Places)
	{
		std::string Names;
		for (const FRecordset&& Place : UserEnv["stock.location"].Browse(Places.Ids()).Seen())
		{
			Names += (Names.empty() ? "" : ", ") + std::string(Base::DisplayName(Place));
		}
		return Names;
	}

	// Refused while an unfinished move or line starts or ends at one of the places: archived, it would still take goods
	// from it or bring them there, where nobody sees them (research steps-putaway-and-make-to-order.md, case 4). Odoo lets
	// it be. Counts and names only what the user may read (a transfer, or a move or line of none); when nothing of it is,
	// the refusal has no number.
	void RequireNoOpenWork(const FEnv& UserEnv, const FRecordset& Places)
	{
		const FEnv System = UserEnv.Sudo();
		const FValue Ids = FValue::Ids(Places); // kept by the environment: a list of ids from Ids() would be gone by the search
		const FDomain Open = FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "done"}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}} && (FDomain{{.Field = "location_id", .OperatorCode = ST_IN, .Value = Ids}} || FDomain{{.Field = "location_dest_id", .OperatorCode = ST_IN, .Value = Ids}});
		const FRecordset Moves = Base::Search(System["stock.move"], Open);
		const FRecordset Lines = Base::Search(System["stock.move.line"], Open);
		if (Moves.IsEmpty() && Lines.IsEmpty())
		{
			return;
		}
		const FRecordset Used = (Moves.Mapped("location_id") | Moves.Mapped("location_dest_id") | Lines.Mapped("location_id") | Lines.Mapped("location_dest_id")).Filtered([&](const FRecordset& Place)
		{ return Places.Contains(Place.Id()); });
		const auto WithoutTransfer = [](const FRecordset& One)
		{ return One.Get("picking_id").IsNull(); };
		const FRecordset SeenMoves = UserEnv["stock.move"].Browse(Moves.Filtered(WithoutTransfer).Ids()).Seen();
		const FRecordset SeenLines = UserEnv["stock.move.line"].Browse(Lines.Filtered([&](const FRecordset& Line)
		{ return WithoutTransfer(Line) && !Moves.Contains(StockEngine::IdIn(Line, "move_id")); })
		                                                                   .Ids())
		                                 .Seen();
		const FRecordset SeenTransfers = UserEnv["stock.picking"].Browse((Moves.Mapped("picking_id") | Lines.Mapped("picking_id")).Ids()).Seen();
		const size_t Readable = SeenTransfers.Ids().size() + SeenMoves.Ids().size() + SeenLines.Ids().size();
		if (Readable == 0)
		{
			throw FError(FLocText::Format(LOCTEXT("PlacesInUseUnseen", "You can't archive locations {0}: unfinished work still takes goods from them or brings goods to them."), PlaceNames(UserEnv, Used)));
		}
		std::string Names;
		for (const FRecordset&& Transfer : SeenTransfers)
		{
			Names += (Names.empty() ? "" : ", ") + std::string(Base::DisplayName(Transfer));
		}
		throw FError(FLocText::Format(LOCTEXT("PlacesInUse", "You can't archive locations {0}: unfinished transfers still take goods from them or bring goods to them, {1} of them you may read.{2}"), PlaceNames(UserEnv, Used), std::to_string(Readable),
		                              Names.empty() ? std::string() : FLocText::Format(LOCTEXT("PlacesInUseBy", " Those you may read: {0}."), Names)));
	}

	// Odoo's refusal: a warehouse's own stock place and view are archived with the warehouse (FollowActive), not alone.
	void RequireNoWarehouseUses(const FEnv& UserEnv, const FRecordset& Places)
	{
		const FValue Ids = FValue::Ids(Places); // kept by the environment: a list of ids from Ids() would be gone by the search
		const FRecordset Using = Base::Search(UserEnv.Sudo()["stock.warehouse"], FDomain{{.Field = "active", .OperatorCode = ST_EQ, .Value = true}} && (FDomain{{.Field = "lot_stock_id", .OperatorCode = ST_IN, .Value = Ids}} || FDomain{{.Field = "view_location_id", .OperatorCode = ST_IN, .Value = Ids}}).Limit(1));
		if (!Using.IsEmpty())
		{
			const std::vector<st_id> Own{StockEngine::IdIn(Using, "lot_stock_id"), StockEngine::IdIn(Using, "view_location_id")};
			const FRecordset Used = Places.Filtered([&](const FRecordset& Place)
			{ return std::ranges::find(Own, Place.Id()) != Own.end(); });
			throw FError(FLocText::Format(LOCTEXT("PlaceOfWarehouse", "You cannot archive location {0} because it is used by warehouse {1}"), PlaceNames(UserEnv, Used), StockEngine::NameForUser(UserEnv, Using)));
		}
	}

	// As Odoo's location write: places archived take those under them along, and are refused while one of them (of
	// those that keep stock as their own) holds or holds back stock, or, unlike Odoo, while unfinished work starts or
	// ends at one (RequireNoOpenWork); restored, they bring them back. Every place under is the user's to change, or
	// none is: asked first, so that what is said of them is of places they see. Gives the places under them, archived
	// ones too, as the user, to be written as the user.
	FRecordset PlacesUnderToo(const FRecordset& Places, bool bActive)
	{
		const FEnv System = Places.Env().Sudo();
		const FContextScope Archived = System.WithContext({{"active_test", false}});
		const FContextScope Seeing = Places.Env().WithContext({{"active_test", false}});
		// The places given, and then all under them, are the user's to see and change before anything is reckoned: one
		// not seen is answered in the same words as one not there, whatever it holds.
		StockEngine::RequireSeen(Places);
		Places.CheckAccess(EPerm::Write);
		const FRecordset All = Places.Browse(Base::Search(System["stock.location"], FDomain{{.Field = "id", .OperatorCode = ST_CHILD_OF, .Value = FValue::Ids(Places.Ids())}}).Ids());
		StockEngine::RequireSeen(All);
		All.CheckAccess(EPerm::Write);
		if (!bActive)
		{
			// The user's words even when a warehouse archives them as the system (Sudo(false)).
			const FEnv UserEnv = Places.Env().Sudo(false);
			RequireNoWarehouseUses(UserEnv, Places);
			const FRecordset Internal = All.Sudo().Filtered([](const FRecordset& Place)
			{ return std::string(Place.Get("usage").AsStr()) == "internal"; });
			const FDomain Holding = FDomain{{.Field = "quantity", .OperatorCode = ST_NE, .Value = 0.0}} || FDomain{{.Field = "reserved_quantity", .OperatorCode = ST_NE, .Value = 0.0}};
			const FRecordset Stocked = Base::Search(System["stock.quant"], FDomain{{.Field = "location_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Internal.Ids())}} && Holding);
			if (!Stocked.IsEmpty())
			{
				throw FError(FLocText::Format(LOCTEXT("PlacesHoldStock", "You can't disable locations {0} because they still contain products."), PlaceNames(UserEnv, Stocked.Mapped("location_id"))));
			}
			RequireNoOpenWork(UserEnv, All.Sudo());
		}
		return All - Places;
	}
} // namespace

namespace
{
	// Whether a move, a line or stock names one of the places, of whatever company.
	bool IsAnyPlaceUsed(const FRecordset& Places)
	{
		const FEnv System = Places.Env().Sudo();
		const FValue Ids = FValue::Ids(Places); // kept by the environment while the searches run
		const FDomain At = FDomain{{.Field = "location_id", .OperatorCode = ST_IN, .Value = Ids}} || FDomain{{.Field = "location_dest_id", .OperatorCode = ST_IN, .Value = Ids}};
		return !Places.IsEmpty() && (!Base::Search(System["stock.move"], FDomain(At).Limit(1)).IsEmpty() || !Base::Search(System["stock.move.line"], FDomain(At).Limit(1)).IsEmpty() || !Base::Search(System["stock.quant"], FDomain{{.Field = "location_id", .OperatorCode = ST_IN, .Value = Ids}}.Limit(1)).IsEmpty());
	}

	// The places a write gives another company, and those it gives another usage, as the system.
	struct FPlacesChanged
	{
		FRecordset Company, Usage;
	};
	// One not seen, or not the user's to change, is answered so, before anything is said of what uses it.
	FPlacesChanged PlacesChangedBy(const FRecordset& Places, const FVals& Vals)
	{
		const bool bCompany = Vals.Has("company_id");
		const bool bUsage = Vals.Has("usage");
		if (bCompany || bUsage)
		{
			StockEngine::RequireSeen(Places);
			Places.CheckAccess(EPerm::Write);
		}
		const st_id Company = bCompany ? Vals.Get("company_id").AsInt() : 0;
		const std::string Usage(bUsage ? Vals.Get("usage").AsStr() : std::string_view());
		return {.Company = Places.Sudo().Filtered([&](const FRecordset& Place)
		{ return bCompany && StockEngine::IdIn(Place, "company_id") != Company; }),
		        .Usage = Places.Sudo().Filtered([&](const FRecordset& Place)
		{ return bUsage && Place.Get("usage").AsStr() != Usage; })};
	}
	// Odoo's location write: a place's company is not changed once stock was moved from or to it, or is kept there; it is
	// archived and another made. Odoo refuses it whatever was moved; this cut lets a place nothing used change. Nor is its
	// usage, of which Odoo asks only the stock there: what is held or counted at a place, and what its done moves meant,
	// is read from the usage it has now. A company's own place for losses, scrap or transit keeps its usage at all times.
	// review: asked before the write and once more after it; a move or a validation at the place that is not committed yet
	// at that moment is not seen, as nothing here makes it wait
	void RefuseUsedPlaceChange(const FPlacesChanged& Changed)
	{
		if (IsAnyPlaceUsed(Changed.Company))
		{
			throw FError(LOCTEXT("PlaceCompanyChanged", "Changing the company of this record is forbidden at this point, you should rather archive it and create a new one."));
		}
		if (IsAnyPlaceUsed(Changed.Usage))
		{
			throw FError(LOCTEXT("PlaceUsageChanged", "The type of a location that holds stock, or that stock was moved or is planned to move from or to, cannot be changed: archive it and create a new one."));
		}
		const FValue Ids = FValue::Ids(Changed.Usage); // kept by the environment while the search runs
		const FDomain Own = FDomain{{.Field = "inventory_loss_location_id", .OperatorCode = ST_IN, .Value = Ids}} || FDomain{{.Field = "scrap_location_id", .OperatorCode = ST_IN, .Value = Ids}} || FDomain{{.Field = "internal_transit_location_id", .OperatorCode = ST_IN, .Value = Ids}};
		if (!Changed.Usage.IsEmpty() && !Base::Search(Changed.Usage.Env()["res.company"], FDomain(Own).WithArchived().Limit(1)).IsEmpty())
		{
			throw FError(LOCTEXT("OwnPlaceUsageChanged", "The type of this location cannot be changed: a company's losses, scrapped goods or goods between warehouses go there. Choose another location for them first."));
		}
	}
} // namespace

bool FStockLocation::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	StockEngine::RequireGivenSeen(Env(), Vals, PlaceLinks);
	const FPlacesChanged Changed = PlacesChangedBy(*this, Vals);
	RefuseUsedPlaceChange(Changed);
	const FRecordset Under = Vals.Has("active") ? PlacesUnderToo(*this, Vals.Get("active").AsBool()) : Env()["stock.location"];
	bool bDone = false;
	Env().Atomic([&] // a refusal after the write takes it back
	{
		bDone = Super(Vals);
		RefuseUsedPlaceChange(Changed); // what came to use them meanwhile
		if (!Under.IsEmpty())
		{
			Base::Write(Under, Env().Vals({{"active", Vals.Get("active")}})); // as the user, who may change each (PlacesUnderToo)
		}
		// untested (always so): refreshing on any other write finds every warehouse already right and changes nothing.
		if (Vals.Has("location_id") || Vals.Has("warehouse_id"))
		{
			// The places moved, and those under them, are asked of the user again as they are now, first.
			StockEngine::RequireSeen(Env()["stock.location"].Browse(Stock::RefreshWarehouses(Env(), Ids())));
		}
		// untested (always so): refreshing on any other write finds every complete name already right and changes nothing.
		if (Vals.Has("name") || Vals.Has("location_id") || Vals.Has("usage"))
		{
			RefreshCompleteNames(Env(), WholePlaceNames, Ids());
		}
	});
	return bDone;
}

void FStockLocation::NameAnew_Implementation()
{
	const FEnv System = Env().Sudo(); // access: a name that follows from those of the places, at an upgrade
	const FContextScope Archived = System.WithContext({{"active_test", false}});
	System["stock.location"].ForEachBatch(FDomain(), PlacesAtOnce, [](const FRecordset& Some)
	{ KeepCompleteNames(Some, WholePlaceNames); });
}

// The database would delete the places under it too, whoever's they are, and leave warehouses and operation types without
// the places they work with: the user is not told of any of it, so both are refused, in words that name none.
bool FStockLocation::RefuseUnlinkWhileUsed_Implementation(FSuper Super)
{
	StockEngine::RequireSeen(*this);
	CheckAccess(EPerm::Unlink);
	const FEnv System = Env().Sudo();
	const FValue Named = FValue::Ids(*this); // kept by the environment while the searches run
	if (!Base::Search(System["stock.location"], FDomain{{.Field = "location_id", .OperatorCode = ST_IN, .Value = Named}, {.Field = "id", .OperatorCode = ST_NOT_IN, .Value = Named}}.WithArchived().Limit(1)).IsEmpty())
	{
		throw FError(LOCTEXT("PlacesUnderDeleted", "This location has other locations in it, which would be deleted with it. Archived ones count too. Move them elsewhere or delete them first."));
	}
	const auto IsNamedBy = [&](std::string_view Model, std::initializer_list<std::string_view> Links)
	{
		return std::ranges::any_of(Links, [&](std::string_view Link)
		{ return !Base::Search(System[Model], FDomain{{.Field = Link, .OperatorCode = ST_IN, .Value = Named}}.WithArchived().Limit(1)).IsEmpty(); });
	};
	if (IsNamedBy("stock.warehouse", {"view_location_id", "lot_stock_id", "wh_input_stock_loc_id", "wh_qc_stock_loc_id", "wh_output_stock_loc_id", "wh_pack_stock_loc_id", "wh_reject_stock_loc_id"}) || IsNamedBy("stock.picking.type", {"default_location_src_id", "default_location_dest_id", "reject_location_id"}))
	{
		throw FError(LOCTEXT("PlaceNamedDeleted", "This location cannot be deleted: a warehouse or an operation type works with it. Archive it instead, or choose another location there first."));
	}
	return Super();
}

FRecordset FProductCategory::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	StockEngine::TakeStartingLinks(*this, Vals, RoutesGiven);
	const FRecordset Made = Super(Vals);
	RefreshCompleteNames(Env(), WholeCategoryNames, Made.Ids());
	return Made;
}

bool FProductCategory::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	StockEngine::RequireGivenSeen(Env(), Vals, RoutesGiven);
	const bool bDone = Super(Vals);
	// untested (always so): refreshing on any other write finds every complete name already right and changes nothing.
	if (Vals.Has("name") || Vals.Has("parent_id"))
	{
		RefreshCompleteNames(Env(), WholeCategoryNames, Ids());
	}
	return bDone;
}

namespace
{
	// Odoo's _update_uom: a product's unit changes only while every move and line of it counts in its unit; they are then
	// written in the new one with their numbers as they are, as the quants' are (Odoo's one-to-one relabelling), so what
	// is held stays as it is. Every company's, as the system, as Odoo's: the product's unit is one for all of them.
	void RelabelUnit(const FRecordset& Product, const FRecordset& CurrentUnit, st_id ChosenId)
	{
		const FDomain OfProduct{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Product.Id())}};
		const FRecordset Moves = Base::Search(Product.Env().Sudo()["stock.move"], OfProduct);
		const FRecordset Lines = Base::Search(Product.Env().Sudo()["stock.move.line"], OfProduct);
		// The moves and lines it relabels are those of every company that moved a shared product: a product that was moved is
		// relabelled only by a manager of the inventory who may read every one of them, so that no company's moves change
		// under another's hand.
		// review: Odoo lets anyone who may write the product do it; the refusal tells a user who sees none of its moves that
		// there are some
		const FEnv& UserEnv = Product.Env();
		const auto SeesAll = [&](const FRecordset& Records)
		{ return UserEnv[Records.Model()].Browse(Records.Ids()).Seen().Ids().size() == Records.Ids().size(); };
		const bool bMayRelabel = UserEnv.IsSudo() || (UserEnv.HasGroup("stock.group_stock_manager") && SeesAll(Moves) && SeesAll(Lines));
		if (!bMayRelabel && !(Moves.IsEmpty() && Lines.IsEmpty()))
		{
			throw FAccessError(LOCTEXT("UnitChangedByManager", "The unit of measure of a product that was moved is changed only by a manager of the inventory of every company that moved it."));
		}
		const FRecordset Other = (Moves.Mapped("uom_id") | Lines.Mapped("uom_id")) - CurrentUnit.Sudo();
		if (!Other.IsEmpty())
		{
			throw FError(FLocText::Format(LOCTEXT("UnitOfMovedProduct", "As other units of measure (ex : {0}) than {1} have already been used for this product, the change of unit of measure can not be done.If you want to change it, please archive the product and create a new one."), StockEngine::NameForUser(Product.Env(), Other.Browse({Other.Ids().front()})), StockEngine::NameForUser(Product.Env(), CurrentUnit)));
		}
		const StockEngine::FRelabellingUnits Relabelling;
		Base::Write(Moves, Product.Env().Vals({{"uom_id", FValue::Ref(ChosenId)}}));
		Base::Write(Lines, Product.Env().Vals({{"uom_id", FValue::Ref(ChosenId)}}));
	}
} // namespace

// Odoo lets a product other than one already used change to another category; this cut refuses it for every product
// that exists. Within its category, as in Odoo, its moves and lines go along (RelabelUnit), once the user's right to
// change the products was asked (Super), in the same step.
FRecordset FProductProduct::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	StockEngine::TakeStartingLinks(*this, Vals, ProductLinks);
	return Super(Vals);
}

namespace
{
	// Each product to which the values give another unit, with the unit it has; one of another category is refused.
	std::vector<std::pair<FRecordset, FRecordset>> UnitsChanging(const FRecordset& Products, const FVals& Vals)
	{
		std::vector<std::pair<FRecordset, FRecordset>> Changing;
		if (!Vals.Has("uom_id"))
		{
			return Changing;
		}
		const FRecordset ChosenUnit = Products.Env()["uom.uom"].Browse({Vals.Get("uom_id").AsInt()});
		const FRecordset ChosenCategory = ChosenUnit.Related("category_id");
		for (const FRecordset&& Product : Products)
		{
			const FRecordset CurrentUnit = Product.Related("uom_id");
			const FRecordset CurrentCategory = CurrentUnit.Related("category_id");
			if (CurrentCategory.Id() != ChosenCategory.Id())
			{
				throw FError(FLocText::Format(LOCTEXT("UnitCategoryChanged", "Cannot change the unit of measure from {0} ({1}) to {2} ({3}): a product's unit may only change to a unit of the same category."), std::string(CurrentUnit.Get("name").AsStr()), std::string(CurrentCategory.Get("name").AsStr()), std::string(ChosenUnit.Get("name").AsStr()), std::string(ChosenCategory.Get("name").AsStr())));
			}
			if (CurrentUnit.Id() != ChosenUnit.Id())
			{
				Changing.emplace_back(Product, CurrentUnit);
			}
		}
		return Changing;
	}
	// The products, as the system, that the values make one company's and that were not that company's before.
	FRecordset ProductsTaken(const FRecordset& Products, const FVals& Vals)
	{
		const st_id Company = Vals.Has("company_id") ? Vals.Get("company_id").AsInt() : 0;
		return Products.Sudo().Exists().Filtered([&](const FRecordset& Product)
		{ return Company && StockEngine::IdIn(Product, "company_id") != Company; });
	}
	// Odoo's product write: a product becomes one company's only while no other company has moved it, has stock of it or
	// lots of it; they could not read their own transfers any more. A branch of the company may have it (RequireOneCompany).
	// Asked as the system, of what the user may not see too, in words that name nobody.
	// review: the products were written, so two who change one wait for each other, but a move of another company that is
	// not committed yet is not seen
	void RefuseTakenFromOthers(const FRecordset& Taken, const FVals& Vals)
	{
		if (Taken.IsEmpty())
		{
			return;
		}
		const FEnv System = Taken.Env();
		const FValue Products = FValue::Ids(Taken);
		const FValue Own = FValue::Ids(Base::Search(System["res.company"], FDomain{{.Field = "id", .OperatorCode = ST_CHILD_OF, .Value = Vals.Get("company_id")}}.WithArchived()));
		const FDomain Theirs{{.Field = "product_id", .OperatorCode = ST_IN, .Value = Products}, {.Field = "company_id", .OperatorCode = ST_NE, .Value = FValue()}, {.Field = "company_id", .OperatorCode = ST_NOT_IN, .Value = Own}};
		const auto IsAny = [&](std::string_view Model, const FDomain& Which)
		{ return !Base::Search(System[Model], FDomain(Which).WithArchived().Limit(1)).IsEmpty(); };
		const FDomain InStock = Theirs && (FDomain{{.Field = "quantity", .OperatorCode = ST_NE, .Value = 0.0}} || FDomain{{.Field = "reserved_quantity", .OperatorCode = ST_NE, .Value = 0.0}});
		if (IsAny("stock.move", Theirs) || IsAny("stock.move.line", Theirs) || IsAny("stock.lot", Theirs) || IsAny("stock.quant", InStock))
		{
			throw FError(LOCTEXT("ProductOfOthers", "This product cannot be made one company's own: it was moved, or is in stock, outside that company. Leave it to every company, or make another product."));
		}
	}
} // namespace

bool FProductProduct::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	StockEngine::RequireGivenSeen(Env(), Vals, ProductLinks);
	const std::vector<std::pair<FRecordset, FRecordset>> Changing = UnitsChanging(*this, Vals);
	const FRecordset Taken = ProductsTaken(*this, Vals);
	bool bDone = false;
	Env().Atomic([&]
	{
		bDone = Super(Vals); // which asks the user's right to change the products
		RefuseTakenFromOthers(Taken, Vals);
		for (const auto& [Product, CurrentUnit] : Changing)
		{
			RelabelUnit(Product, CurrentUnit, Vals.Get("uom_id").AsInt());
		}
	});
	return bDone;
}

// A product is called what it is called, costs what was said of it alone, and may be ordered, until another app says otherwise.
std::string FProductProduct::NameOnPapers_Implementation(std::string_view Called)
{
	EnsureOne();
	return std::string(Called.empty() ? Get("name").AsStr() : Called);
}

FRecordset FProductProduct::PricedAs_Implementation() noexcept(false)
{
	const FRecordset& Mine = *this;
	return Mine;
}

void FProductProduct::CheckMayBeOrdered_Implementation()
{
	EnsureOne();
}

#undef LOCTEXT_NAMESPACE

FRecordset FStockSetting::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	const FRecordset Made = Super(Vals);
	KeepFeatureRolesInStep(Env());
	StockApproval::ForgetUnneeded(Env());
	return Made;
}

bool FStockSetting::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	const bool bDone = Super(Vals);
	KeepFeatureRolesInStep(Env());
	StockApproval::ForgetUnneeded(Env());
	return bDone;
}

STRATA_APP()
{
	App.Register<FStockSettings, FUnitCategory, FUnitOfMeasure, FStockLocation, FStockWarehouse, FStockPickingType, FStockRoute, FStockRule, FProductCategory, FProductProduct, FStockSetting, FStockLot, FStockPackageType, FStockPackage, FStockQuant, FStockMoveLine, FStockMove, FStockPicking>();
	App.Register<FStockCompany, FStockScrapReason, FStockScrap, FScrapTransfer, FStockReturnPicking, FStockReturnPickingLine, FStockCorrection, FStockCorrectionLine, FStockMoveCorrected>();
	App.Register<FStockBackorderConfirmation, FStockBackorderConfirmationLine, FStockBackorderConfirmationGoods>();
	App.Register<FStockCountSettings, FStockCountProduct, FStockCountPlace, FStockCountQuant, FStockCount, FStockCountLine>();
	App.Register<FStockPickingBatch, FStockPickingBatchLine, FStockPickingBatchLineSlot, FStockPickingInBatch, FStockMoveInBatch, FStockMoveLineInBatch, FStockPickingTypeOfBatches>();
	App.Register<FStockContactPlaces, FStockUserWarehouse, FStockContact, FStockUser, FStockUserSettings, FStockScreenSettings, FStockPartner, FStockProductFigures, FStockOverviewCard, FStockQuantScreen, FStockMoveLineScreen, FStockMoveScreen, FStockPickingScreen>();
	App.Register<FStockApprovalSettings, FStockApprovalType, FStockApprovalPicking, FStockApprovalMove, FStockApprovalBatch, FStockApprovalCount>();
	App.Register<FPackageSettings, FPackagePicking, FPackageMoveLine, FPackingTransfer, FPackingLine, FStockPutInPack, FStockPutInPackLine, FStockAddToWave, FWaveLine>();
	App.Register<FLotSettings, FProductRemoval, FRemovalCategory, FRemovalLocation, FLotProduct, FDatedLot, FDatedQuant, FLotMove, FLotTransfer, FLotLine, FConsignmentPartner, FStockAtDate, FStockAtDateLine>();
	App.Register<FStepsMove, FStepsMoveLine, FStepsPicking, FStepsWarehouse, FStepsCompany, FStockStorageCategory, FStockStorageCapacity, FStockPutawayRule, FPutawayLocation>();
	App.Register<FProductTag, FProductScreen, FCategoryScreen, FRouteScreen, FProductNoteOnMove>();
	App.Register<FStockQuantRelocate, FStockChangeQuantity, FRelocateQuant, FQuantityOfProduct, FStockForecast, FStockForecastLine, FForecastOfProduct>();
	App.Register<FReplenishSettings, FReplenishedProduct, FReplenishRule, FReplenishProduct, FReplenishSnooze, FReplenishSuggestion, FReplenishMove>();
	App.Register<FLabelWindow, FLabelLine, FLabelledProduct, FLabelledTransfer>();
}
