// Waves: a pick round over chosen lines, whichever transfers they are of. A wave is a batch (StockBatch.h). A transfer of
// which only a part goes is parted first: what goes becomes a transfer of its own, and what else it moves stays behind.
#pragma once

#include "StockMoves.h"

#define LOCTEXT_NAMESPACE "Stock"

namespace Stock
{
	inline constexpr Strata::TMethod<Strata::FVals()> OpenWave{"action_open_wave"}; // of some lines
	inline constexpr Strata::TMethod<Strata::FVals()> AddToWave{"action_add"};      // of the window it opens
} // namespace Stock

// class StockAddToWave(models.TransientModel):
//     _name = 'stock.add.to.wave'
//
// Asks which wave the chosen lines go on.
struct FStockAddToWave : Strata::TModel<FStockAddToWave>
{
	STRATA_MODEL_CLASS(FStockAddToWave)
	static constexpr auto _name = "stock.add.to.wave";
	static constexpr auto _description = "Goods for a Wave";
	static constexpr auto _order = "id desc";
	static constexpr bool _transient = true;

	Strata::FMany2many LineIds = Many2many("line_ids", "stock.move.line").String("Goods").Required();
	Strata::FOne2many ChosenIds = One2many("chosen_ids", "stock.move.line").String("What Goes").Compute("_compute_chosen").Depends({"line_ids"}); // the same, as a form lists it
	Strata::FMany2one PickingTypeId = Many2one("picking_type_id", "stock.picking.type").String("Operation Type").Compute("_compute_chosen").Depends({"line_ids"});
	Strata::FMany2one WaveId = Many2one("wave_id", "stock.picking.batch").String("Wave").Groups("stock.group_stock_picking_batch").OnDelete(Strata::Cascade).Help("Empty: a new wave is made.");
	Strata::FMany2one UserId = Many2one("user_id", "res.users").String("Responsible").OnDelete(Strata::Cascade).Help("Who walks the new wave.");

	Strata::FRecordRule OwnRule = Rule("stock_add_to_wave_own_rule", LOCTEXT("RuleOwnWave", "Goods the user is choosing a wave for"), Strata::FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).Global();

	STRATA_METHOD("_compute_chosen", ComputeChosen)
	void ComputeChosen_Implementation();
	// What it is given is asked of the user, before it is kept.
	STRATA_METHOD("create", CheckOnCreate)
	Strata::FRecordset CheckOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", CheckOnWrite)
	bool CheckOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// Puts the lines on the wave, and opens it.
	STRATA_METHOD("action_add", ActionAdd)
	Strata::FVals ActionAdd_Implementation();
};

// class StockMoveLine(models.Model):
//     _inherit = 'stock.move.line'
struct FWaveLine : Strata::TExtend<FWaveLine, FStockMoveLine>
{
	STRATA_MODEL_CLASS(FWaveLine)
	STRATA_METHOD("action_open_wave", ActionOpenWave)
	Strata::FVals ActionOpenWave_Implementation();
};

#undef LOCTEXT_NAMESPACE
