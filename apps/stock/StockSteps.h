// What the steps of a chain add to Inventory's records, and what other apps call to raise a need, to do part of a move
// and to be told of a cancel. The chain itself is in StockRules.cpp and StockChain.cpp, the steps' rules in StockSteps.cpp.
#pragma once

#include "StockMoves.h"

#define LOCTEXT_NAMESPACE "Stock"

namespace Stock
{
	// A need is a draft move into the place that needs the goods (location_dest_id), of so much, by then, with its document,
	// contact and routes; it starts at the same place for the time being. The rule that answers it gives it its source,
	// operation and date, then it is confirmed. For reordering, scraps to be replaced, sales and manufacturing.
	inline constexpr Strata::TMethod<void()> FulfilNeeds{"_action_fulfil"};
	// Does the picked lines of the moves now, and leaves the moves open with the rest and what is held for it.
	inline constexpr Strata::TMethod<void()> DoPartOfMove{"_action_do_part"};
	// For moves that ask for less than before: what was brought for them already to where goods wait for their order, and
	// none of them takes any more, is proposed back to stock at once.
	inline constexpr Strata::TMethod<void()> GiveBackSurplus{"_action_give_back_surplus"};
	// The place where a company's goods are while they go from one of its warehouses to another, made when there is none.
	Strata::FRecordset TransitPlaceOf(const Strata::FRecordset& Company);
} // namespace Stock

// class StockMove(models.Model):
//     _inherit = 'stock.move'
//
// A move as one step of a chain.
struct FStepsMove : Strata::TExtend<FStepsMove, FStockMove>
{
	STRATA_MODEL_CLASS(FStepsMove)
	Strata::FBoolean FollowsOrigin = Boolean("follows_origin").String("Takes On What Is Brought").Readonly().Help("Made by a push rule: it asks for what the moves before it bring, more or less than was planned.");
	Strata::FDatetime DelayAlertDate = Datetime("delay_alert_date").String("Delay Alert Date").Compute("_compute_delay_alert_date").Depends({"state", "date", "move_orig_ids", "move_orig_ids.state", "move_orig_ids.date"}).Help("When the moves before this one are planned later than it: the latest of them.");

	STRATA_METHOD("_compute_delay_alert_date", ComputeDelayAlertDate)
	void ComputeDelayAlertDate_Implementation();
	STRATA_METHOD("_action_fulfil", ActionFulfil)
	void ActionFulfil_Implementation();
	STRATA_METHOD("_action_do_part", ActionDoPart)
	void ActionDoPart_Implementation();
	STRATA_METHOD("_action_give_back_surplus", ActionGiveBackSurplus)
	void ActionGiveBackSurplus_Implementation();
	// Told once of all the moves a cancel reached, with those of their chains: other apps add to it.
	STRATA_METHOD("_stock_after_cancel", AfterCancel)
	void AfterCancel_Implementation() noexcept(false)
	{
	}
	STRATA_METHOD("_stock_after_done", AfterDone)
	void AfterDone_Implementation(Strata::FSuper Super);
	// What a part of this move, split off or left for a backorder, is made with: other apps add what a copy leaves out.
	STRATA_METHOD("_part_values", PartValues)
	Strata::FVals PartValues_Implementation(Strata::FVals Values) noexcept(false)
	{
		return Values;
	}
	// What the move that takes this one's goods on is made with (a push rule's step): other apps add what it carries on.
	STRATA_METHOD("_next_step_values", NextStepValues)
	Strata::FVals NextStepValues_Implementation(Strata::FVals Values) noexcept(false)
	{
		return Values;
	}
};

// class StockMoveLine(models.Model):
//     _inherit = 'stock.move.line'
//
// What an inspection says of the goods of a line.
struct FStepsMoveLine : Strata::TExtend<FStepsMoveLine, FStockMoveLine>
{
	STRATA_MODEL_CLASS(FStepsMoveLine)
	Strata::FSelection InspectionResult = Selection("inspection_result", {{"accepted", "Accepted"}, {"rejected", "Rejected"}}).String("Inspection").Copy(false).Help("Accepted goods go on to stock. Rejected ones go to quarantine, and a return to the vendor is proposed.");
};

// class StockPicking(models.Model):
//     _inherit = 'stock.picking'
struct FStepsPicking : Strata::TExtend<FStepsPicking, FStockPicking>
{
	STRATA_MODEL_CLASS(FStepsPicking)
	Strata::FSelection Step = Selection("step", {{"receive", "Receive"}, {"inspect", "Inspect"}, {"put_away", "Put away"}, {"pick", "Pick"}, {"pack", "Pack"}, {"ship", "Ship"}, {"transfer", "Between warehouses"}, {"internal", "Internal"}}).String("Step").Related("picking_type_id.step").Readonly();
	Strata::FDatetime DelayAlertDate = Datetime("delay_alert_date").String("Delay Alert Date").Compute("_compute_delay_alert_date").Depends({"move_ids", "move_ids.delay_alert_date"}).Search("_search_delay_alert_date").Help("When what comes before this transfer is planned later than it.");

	STRATA_METHOD("_compute_delay_alert_date", ComputeDelayAlertDate)
	void ComputeDelayAlertDate_Implementation();
	STRATA_METHOD("_search_delay_alert_date", SearchDelayAlertDate)
	Strata::FValue SearchDelayAlertDate_Implementation(int64_t Comparison, Strata::FValue Wanted);
	Strata::FBoolean ShowNextPickings = Boolean("show_next_pickings").String("Has a Next Transfer").Compute("_compute_show_next_pickings").Depends({"state", "move_ids", "move_ids.move_dest_ids"});
	STRATA_METHOD("_compute_show_next_pickings", ComputeShowNextPickings)
	void ComputeShowNextPickings_Implementation();
	// Opens the transfer that takes on what this one brought, or the list of them.
	STRATA_METHOD("action_next_transfer", ActionNextTransfer)
	Strata::FVals ActionNextTransfer_Implementation();
	// Every line of an inspection not yet decided on is accepted.
	STRATA_METHOD("action_accept_all", ActionAcceptAll)
	bool ActionAcceptAll_Implementation();
};

// class StockWarehouse(models.Model):
//     _inherit = 'stock.warehouse'
//
// Where a warehouse that inspects what it receives puts what it rejects, and the routes between warehouses.
struct FStepsWarehouse : Strata::TExtend<FStepsWarehouse, FStockWarehouse>
{
	STRATA_MODEL_CLASS(FStepsWarehouse)
	Strata::FMany2one WhRejectStockLocId = Many2one("wh_reject_stock_loc_id", "stock.location").String("Quarantine Location").Readonly().Copy(false);

	STRATA_CONSTRAINS("_check_resupply", CheckResupply, "resupply_wh_ids", "company_id")
	void CheckResupply_Implementation();
	// What a warehouse has beside its two routes follows its steps, its name and what supplies it (StockRoutes.cpp).
	STRATA_METHOD("create", MakeChainsOnCreate)
	Strata::FRecordset MakeChainsOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", FollowChainsOnWrite)
	bool FollowChainsOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// The same for these warehouses, or for every one there is when none is named: run when Inventory is installed or upgraded
	// (data/stock_route_data.xml). A delivery route from before version 1.2, whose steps were all made at once, gets the rules of now.
	STRATA_METHOD("_apply_chain_routes", ApplyChainRoutes)
	void ApplyChainRoutes_Implementation();
};

// class ResCompany(models.Model):
//     _inherit = 'res.company'
struct FStepsCompany : Strata::TExtend<FStepsCompany, Strata::FResCompany>
{
	STRATA_MODEL_CLASS(FStepsCompany)
	Strata::FMany2one InternalTransitLocationId = Many2one("internal_transit_location_id", "stock.location").String("Internal Transit Location").Copy(false).Readonly().OnDelete(Strata::Restrict).Help("Where goods are while they go from one of the company's warehouses to another.");
};

#undef LOCTEXT_NAMESPACE
