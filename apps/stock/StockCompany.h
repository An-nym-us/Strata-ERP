// What each company has of its own in Inventory from the start: a warehouse, the place its scrapped goods go to, the
// place a count's losses go to and its finds come from, and the numbering of its scraps.
#pragma once

#include "Stock.h"

#include <string>

#define LOCTEXT_NAMESPACE "Stock"

namespace Stock
{
	// Where a company's count losses go and its finds come from, and where what it scraps goes: its own place, else the
	// one Inventory comes with, which every company shares. Read as the system, given in the company's environment.
	Strata::FRecordset LossPlaceOf(const Strata::FRecordset& Company);
	Strata::FRecordset ScrapPlaceOf(const Strata::FRecordset& Company);
	// The next number of the company's scraps: SP/00001. Taken as the system: users of Inventory do not read sequences.
	std::string NextScrapNumber(const Strata::FRecordset& Company);
} // namespace Stock

// class ResCompany(models.Model):
//     _inherit = 'res.company'
//
// A company's first warehouse and its places for what is lost and scrapped: made with it, and for the companies there
// were before Inventory came.
struct FStockCompany : Strata::TExtend<FStockCompany, Strata::FResCompany>
{
	STRATA_MODEL_CLASS(FStockCompany)
	static constexpr auto _inherit = "res.company";

	Strata::FMany2one InventoryLossLocationId = Many2one("inventory_loss_location_id", "stock.location").String("Inventory Loss Location").Copy(false).OnDelete(Strata::Restrict).Help("Where what a count finds missing goes, and where what it finds too much comes from.");
	Strata::FMany2one ScrapLocationId = Many2one("scrap_location_id", "stock.location").String("Scrap Location").Copy(false).OnDelete(Strata::Restrict).Help("Where scrapped goods go, unless a scrap says otherwise.");

	STRATA_CONSTRAINS("_check_stock_places", CheckStockPlaces, "inventory_loss_location_id", "scrap_location_id")
	void CheckStockPlaces_Implementation();
	STRATA_METHOD("create", MakePlacesOnCreate)
	Strata::FRecordset MakePlacesOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// A company deleted takes its warehouses, places, operation types, routes, rules and numberings with it, as long as nothing
	// was ever moved there: with no company they would be everyone's.
	STRATA_METHOD("unlink", DeletePlacesOnUnlink)
	bool DeletePlacesOnUnlink_Implementation(Strata::FSuper Super);
	// Gives every company, archived ones too, the warehouse, the places and the numbering it lacks: run when Inventory is
	// installed or upgraded (data/stock_company_data.xml), which one server does while the others wait.
	STRATA_METHOD("_make_missing_stock_places", MakeMissingPlaces)
	void MakeMissingPlaces_Implementation();
};

#undef LOCTEXT_NAMESPACE
