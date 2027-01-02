// What Inventory's screens ask of its models beside the engine: the figures of a product and of an operation type, what a
// transfer, a move or a line starts with, how much of a transfer is ready, and the buttons that ask about the rest.
#pragma once

#include "StockMoves.h"

#include <map>
#include <string>

namespace Stock
{
	// What there is of a product and what is on its way, in its own unit.
	struct FFigures
	{
		double OnHand = 0, Reserved = 0, Incoming = 0, Outgoing = 0;
		double Kept = 0; // of what is on hand and not held back: what lies where nothing takes from it for a new demand (chain_only), as in Quarantine
	};
	// The figures of these products as the reader may see them, at the place or in the warehouse the context names
	// (`location`, `warehouse_id`, as Odoo's), else in every warehouse. Four grouped queries, however many products. For
	// showing: nothing is kept to this work, so nothing is decided from them.
	std::map<st_id, FFigures> FiguresOf(const Strata::FRecordset& Products);
	// The places those figures count, for a link to a place: those at or under the one the context names, those of the
	// warehouse it names, else those of any warehouse.
	Strata::FDomain InPlacesCounted(const Strata::FEnv& Env, const std::string& Link);
	// The open moves whose goods are meant for the places counted: by their final place where they have one, as in Odoo, so that
	// the pick of a delivery in several steps goes out already, and by where they end otherwise.
	Strata::FDomain MeantForPlacesCounted(const Strata::FEnv& Env);
	// The first day at whose end a product's open moves leave less than `Least` at the place or in the warehouse the context
	// names, from what is on hand there now; nothing when that is not so up to the day `Until`.
	inline constexpr Strata::TMethod<Strata::FValue(double, Strata::FValue)> DayBelow{"_day_below"};
} // namespace Stock

// class ResConfigSettings(models.TransientModel):
//     _inherit = 'res.config.settings'
struct FStockScreenSettings : Strata::TExtend<FStockScreenSettings, FStockSettings>
{
	STRATA_MODEL_CLASS(FStockScreenSettings)
	Strata::FBoolean GroupWarningStock = Boolean("group_warning_stock").String("Contact Warnings").Help("Say something to whoever makes a transfer for a contact, or keep the contact from being chosen: the words are on the contact's form.").Default(false).ForDatabase().ImpliedGroup("stock.group_warning_stock");
};

// class ResPartner(models.Model):
//     _inherit = 'res.partner'
//
// What is said to whoever makes a transfer for this contact.
struct FStockPartner : Strata::TExtend<FStockPartner, Strata::FResPartner>
{
	STRATA_MODEL_CLASS(FStockPartner)
	Strata::FSelection PickingWarn = Selection("picking_warn", {{"no-message", "No Message"}, {"warning", "Warning"}, {"block", "Blocking Message"}}).String("Transfer Warning").Default("no-message").Groups("stock.group_stock_user").Help("A warning is shown when the contact is chosen on a transfer. A blocking message also takes the contact off the form again.");
	Strata::FText PickingWarnMsg = Text("picking_warn_msg").String("Message for Transfers").Groups("stock.group_stock_user");
};

// class ProductProduct(models.Model):
//     _inherit = 'product.product'
//
// How much there is of a product, as its reader may see it (Stock::FiguresOf), or how much there will be on the day the
// context names (`to_date`): of the companies they work in, and for
// Inventory users alone.
struct FStockProductFigures : Strata::TExtend<FStockProductFigures, FProductProduct>
{
	STRATA_MODEL_CLASS(FStockProductFigures)
	Strata::FFloat QtyAvailable = Float("qty_available").String("On Hand").Digits(Stock::QuantityDigits).Compute("_compute_quantities").DependsContext({"company_id", "location", "warehouse_id", "to_date"}).DependsOnModels({"stock.quant", "stock.move"}).Groups("stock.group_stock_user").Help("What is in the warehouses now.");
	Strata::FFloat FreeQty = Float("free_qty").String("Available").Digits(Stock::QuantityDigits).Compute("_compute_quantities").DependsContext({"company_id", "location", "warehouse_id", "to_date"}).DependsOnModels({"stock.quant", "stock.move"}).Groups("stock.group_stock_user").Help("On hand and not held back for a move, but for what lies in a place kept for goods already meant for something, as Quarantine and Output.");
	Strata::FFloat IncomingQty = Float("incoming_qty").String("Incoming").Digits(Stock::QuantityDigits).Compute("_compute_quantities").DependsContext({"company_id", "location", "warehouse_id", "to_date"}).DependsOnModels({"stock.quant", "stock.move"}).Groups("stock.group_stock_user").Help("What open moves will bring into the warehouses.");
	Strata::FFloat OutgoingQty = Float("outgoing_qty").String("Outgoing").Digits(Stock::QuantityDigits).Compute("_compute_quantities").DependsContext({"company_id", "location", "warehouse_id", "to_date"}).DependsOnModels({"stock.quant", "stock.move"}).Groups("stock.group_stock_user").Help("What open moves will take out of the warehouses.");
	Strata::FFloat VirtualAvailable = Float("virtual_available").String("Forecasted").Digits(Stock::QuantityDigits).Compute("_compute_quantities").DependsContext({"company_id", "location", "warehouse_id", "to_date"}).DependsOnModels({"stock.quant", "stock.move"}).Groups("stock.group_stock_user").Help("On hand, with what comes in and without what goes out.");

	STRATA_METHOD("_compute_quantities", ComputeQuantities)
	void ComputeQuantities_Implementation();
	STRATA_METHOD("_day_below", DayBelow)
	Strata::FValue DayBelow_Implementation(double Least, Strata::FValue Until);
};

// class StockPickingType(models.Model):
//     _inherit = 'stock.picking.type'
//
// What the overview's cards show: the transfers of the type its reader may see.
struct FStockOverviewCard : Strata::TExtend<FStockOverviewCard, FStockPickingType>
{
	STRATA_MODEL_CLASS(FStockOverviewCard)
	Strata::FInteger CountDraft = Integer("count_picking_draft").String("Drafts").Compute("_compute_picking_count");
	Strata::FInteger CountOpen = Integer("count_picking").String("To Do").Compute("_compute_picking_count").Help("Confirmed and not done yet.");
	Strata::FInteger CountReady = Integer("count_picking_ready").String("Ready").Compute("_compute_picking_count");
	Strata::FInteger CountWaiting = Integer("count_picking_waiting").String("Waiting").Compute("_compute_picking_count");
	Strata::FInteger CountLate = Integer("count_picking_late").String("Late").Compute("_compute_picking_count").Help("Not done although the planned time has passed.");
	Strata::FInteger CountDone = Integer("count_picking_done").String("Done in 7 Days").Compute("_compute_picking_count");
	Strata::FInteger CountToApprove = Integer("count_picking_to_approve").String("To Approve").Compute("_compute_picking_count").Help("Waiting for an Inventory administrator to validate them.");
	Strata::FFloat ReadyShare = Float("ready_share").String("Share Ready").Digits(0).Compute("_compute_picking_count").Help("How many of a hundred open transfers are ready, for the ring on the card.");

	STRATA_METHOD("_compute_picking_count", ComputePickingCount)
	void ComputePickingCount_Implementation();

private:
	[[nodiscard]] std::map<st_id, int64_t> CountTransfers(const Strata::FDomain& Which) const;
};

// class StockQuant(models.Model):
//     _inherit = 'stock.quant'
struct FStockQuantScreen : Strata::TExtend<FStockQuantScreen, FStockQuant>
{
	STRATA_MODEL_CLASS(FStockQuantScreen)
	// Kept with the quant, as Odoo's: totals by category are the database's to add up.
	// speed: a product that changes its category has its quants written again
	Strata::FMany2one ProductCategId = Many2one("product_categ_id", "product.category").String("Product Category").Related("product_id.categ_id").Store().Readonly();
};

// class StockMoveLine(models.Model):
//     _inherit = 'stock.move.line'
struct FStockMoveLineScreen : Strata::TExtend<FStockMoveLineScreen, FStockMoveLine>
{
	STRATA_MODEL_CLASS(FStockMoveLineScreen)
	Strata::FSelection PastDate = Selection("past_date", {{"removal", "To Remove"}, {"expired", "Expired"}}).String("Past Its Date").Groups("stock.group_production_lot").Compute("_compute_past_date").Depends({"state", "lot_id", "lot_id.removal_date", "lot_id.expiration_date"}).Help("The lot of a line still open is past its removal date, or past its expiration date.");

	STRATA_METHOD("_compute_past_date", ComputePastDate)
	void ComputePastDate_Implementation();
	// A line typed on a transfer names a product and a quantity: its unit, places and company are its move's, else its transfer's.
	STRATA_METHOD("create", FillOnCreate)
	Strata::FRecordset FillOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

// class StockMove(models.Model):
//     _inherit = 'stock.move'
struct FStockMoveScreen : Strata::TExtend<FStockMoveScreen, FStockMove>
{
	STRATA_MODEL_CLASS(FStockMoveScreen)
	// A move typed on a transfer names a product and a demand: the rest is the transfer's, its unit the product's.
	STRATA_METHOD("create", FillOnCreate)
	Strata::FRecordset FillOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

// class StockPicking(models.Model):
//     _inherit = 'stock.picking'
struct FStockPickingScreen : Strata::TExtend<FStockPickingScreen, FStockPicking>
{
	STRATA_MODEL_CLASS(FStockPickingScreen)
	Strata::FSelection Availability = Selection("availability", {{"none", "Nothing Ready"}, {"partial", "Partly Ready"}, {"full", "All Ready"}})
	                                      .String("Availability")
	                                      .Compute("_compute_availability")
	                                      .Depends({"state", "move_ids.state", "move_ids.product_uom_qty", "move_ids.uom_id", "move_ids.uom_id.factor", "move_ids.uom_id.category_id", "move_ids.uom_id.rounding", "move_ids.product_id.uom_id", "move_ids.product_id.uom_id.factor", "move_ids.product_id.uom_id.category_id", "move_ids.product_id.uom_id.rounding", "move_ids.move_line_ids.quantity", "move_ids.move_line_ids.quantity_product_uom", "move_ids.move_line_ids.picked"})
	                                      .Help("How much of what is asked for would go if the transfer were validated now: the lines picked, or every line when none is.");
	Strata::FSelection CreateBackorder = Selection("create_backorder", {{"ask", "Ask"}, {"always", "Always"}, {"never", "Never"}}).String("Backorders").Related("picking_type_id.create_backorder").Readonly().Help("What becomes of the rest when a part is done: the operation type says.");

	Strata::FBoolean HasExpiredLots = Boolean("has_expired_lots").String("Expired Goods").Groups("stock.group_production_lot").Compute("_compute_has_expired_lots").Depends({"state", "move_ids.state", "move_ids.move_line_ids.quantity", "move_ids.move_line_ids.picked", "move_ids.move_line_ids.location_dest_id", "move_ids.move_line_ids.lot_id", "move_ids.move_line_ids.lot_id.expiration_date", "move_ids.move_line_ids.past_date"}).Help("Goods past their expiration date would go if the transfer were validated now. Not said of what goes back to a vendor or is written off.");

	STRATA_METHOD("_compute_has_expired_lots", ComputeHasExpiredLots)
	void ComputeHasExpiredLots_Implementation();
	STRATA_METHOD("_compute_availability", ComputeAvailability)
	void ComputeAvailability_Implementation();
	// The operation type an action asks for by its kind (`default_picking_type_code` in its context): that of the warehouse
	// the user works in (Stock::WarehouseOfUser). None without one.
	STRATA_METHOD("_default_picking_type", DefaultPickingType)
	Strata::FValue DefaultPickingType_Implementation();
	STRATA_ONCHANGE("_onchange_picking_type", OnchangePickingType, "picking_type_id")
	Strata::FVals OnchangePickingType_Implementation();
	STRATA_ONCHANGE("_onchange_partner_places", OnchangePartnerPlaces, "partner_id")
	void OnchangePartnerPlaces_Implementation();
	STRATA_ONCHANGE("_onchange_partner_warning", OnchangePartnerWarning, "partner_id")
	Strata::FVals OnchangePartnerWarning_Implementation();

	// A transfer made with an operation type and no places goes from and to the type's.
	STRATA_METHOD("create", FillOnCreate)
	Strata::FRecordset FillOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// As Odoo: the moves follow what is planned on the transfer, their day while they are open and their places while they are drafts.
	STRATA_METHOD("write", TellMovesOnWrite)
	bool TellMovesOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);

	// Validates when all that was asked for goes, or the operation type says what becomes of the rest, and nothing that
	// goes is past its expiration date. Else nothing is done and the answer is the window that asks (StockBackorder.h).
	STRATA_METHOD("action_validate", ActionValidate)
	Strata::FVals ActionValidate_Implementation();

private:
	void GoByContact();
};
