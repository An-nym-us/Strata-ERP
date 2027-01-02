// Corrections: what a done transfer should have said. The transfer itself is never changed (the owner, 2026-12-19): moves
// both ways, linked to it and with a reason, put the stock right.
#pragma once

#include "StockMoves.h"

#define LOCTEXT_NAMESPACE "Stock"

namespace Stock
{
	// Makes the moves of a filled in correction and closes it. When its goods were counted since the transfer was done, nothing is
	// done and the answer is the window that asks which of the two below is right.
	inline constexpr Strata::TMethod<Strata::FVals()> ValidateCorrection{"action_validate"};
	// The two answers when its goods were counted since the transfer was done: the count saw it already, so stock stays as
	// it was counted; or it did not, and stock is put right too.
	inline constexpr Strata::TMethod<bool()> ValidateAsCounted{"action_validate_as_counted"};
	inline constexpr Strata::TMethod<bool()> ValidateWithStock{"action_validate_with_stock"};
} // namespace Stock

// Strata's own; Odoo lets the lines of a done transfer be written.
//
// A correction of one done transfer by an Inventory administrator: for each lot, package and place it moved, how much it
// should have been, and lines for what it should have moved besides.
struct FStockCorrection : Strata::TModel<FStockCorrection>
{
	STRATA_MODEL_CLASS(FStockCorrection)
	static constexpr auto _name = "stock.correction";
	static constexpr auto _description = "Correction of a Transfer";
	static constexpr auto _inherit = "mail.thread, mail.activity.mixin";
	static constexpr auto _order = "id desc";

	Strata::FChar Name = Char("name").String("Reference").Default("New").Required().Readonly().Index().Copy(false);
	Strata::FMany2one PickingId = Many2one("picking_id", "stock.picking").String("Transfer").Required().Index().OnDelete(Strata::Restrict);
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Related("picking_id.company_id").Store().Readonly().Index();
	Strata::FText Reason = Text("reason").String("Reason").Required().Tracking();
	Strata::FSelection State = Selection("state", {{"draft", "Draft"}, {"done", "Done"}}).String("Status").Default("draft").Index().Readonly().Copy(false).Tracking();
	Strata::FMany2one UserId = Many2one("user_id", "res.users").String("Corrected By").Readonly().Copy(false);
	Strata::FDatetime DateDone = Datetime("date_done").String("Date").Readonly().Copy(false);
	Strata::FOne2many LineIds = One2many("line_ids", "stock.correction.line", "correction_id").String("Goods");
	Strata::FOne2many MoveIds = One2many("move_ids", "stock.move", "correction_id").String("Moves Made").Readonly();
	// Whether a posted count put stock right before the correction does, which would take the same goods twice. Empty: none
	// did, and nothing is asked.
	Strata::FText CountNotice = Text("count_notice").String("Counted Since").Compute("_compute_count_notice").Depends({"state", "picking_id", "picking_id.date_done", "line_ids", "line_ids.move_id", "line_ids.product_id", "line_ids.lot_id", "line_ids.package_id", "line_ids.result_package_id", "line_ids.owner_id", "line_ids.location_id", "line_ids.location_dest_id", "line_ids.quantity", "line_ids.quantity_done"});

	Strata::FRecordRule CorrectionCompanyRule = Rule("stock_correction_company_rule", LOCTEXT("RuleCorrectionCompany", "Corrections of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();

	// Made from a done transfer, it starts with a line for everything the transfer moved, corrected before or not.
	STRATA_METHOD("create", FillOnCreate)
	Strata::FRecordset FillOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", CheckOnWrite)
	bool CheckOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("unlink", RefuseUnlink)
	bool RefuseUnlink_Implementation(Strata::FSuper Super);

	STRATA_METHOD("action_validate", ActionValidate)
	Strata::FVals ActionValidate_Implementation();
	STRATA_METHOD("action_validate_as_counted", ActionValidateAsCounted)
	bool ActionValidateAsCounted_Implementation();
	STRATA_METHOD("action_validate_with_stock", ActionValidateWithStock)
	bool ActionValidateWithStock_Implementation();

	STRATA_METHOD("_compute_count_notice", ComputeCountNotice)
	void ComputeCountNotice_Implementation();
};

// Goods of a corrected transfer: from where to where, in which lot and package, how much it said and should have said.
struct FStockCorrectionLine : Strata::TModel<FStockCorrectionLine>
{
	STRATA_MODEL_CLASS(FStockCorrectionLine)
	static constexpr auto _name = "stock.correction.line";
	static constexpr auto _description = "Correction Line";
	static constexpr auto _rec_name = "product_id";
	static constexpr auto _order = "id";

	Strata::FMany2one CorrectionId = Many2one("correction_id", "stock.correction").String("Correction").Required().Index().OnDelete(Strata::Cascade);
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Related("correction_id.company_id").Store().Readonly().Index();
	Strata::FMany2one MoveId = Many2one("move_id", "stock.move").String("Corrected Move").Readonly().OnDelete(Strata::Restrict).Help("The move whose goods these are; none for goods the transfer did not name.");
	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product").Required().OnDelete(Strata::Restrict);
	Strata::FMany2one UomId = Many2one("uom_id", "uom.uom").String("Unit").Related("product_id.uom_id").Readonly();
	Strata::FBoolean HasLots = Boolean("has_lots").String("Has Lots or Serial Numbers").Related("product_id.has_lots").Groups("stock.group_production_lot").Readonly();
	Strata::FMany2one LotId = Many2one("lot_id", "stock.lot").String("Lot/Serial").Groups("stock.group_production_lot").Domain("[('product_id', '=', product_id)]").OnDelete(Strata::Restrict);
	Strata::FMany2one PackageId = Many2one("package_id", "stock.package").String("From Package").Groups("stock.group_tracking_lot").OnDelete(Strata::Restrict);
	Strata::FMany2one ResultPackageId = Many2one("result_package_id", "stock.package").String("To Package").Groups("stock.group_tracking_lot").OnDelete(Strata::Restrict);
	Strata::FMany2one OwnerId = Many2one("owner_id", "res.partner").String("Owner").OnDelete(Strata::Restrict);
	Strata::FMany2one LocationId = Many2one("location_id", "stock.location").String("From").Required().OnDelete(Strata::Restrict);
	Strata::FMany2one LocationDestId = Many2one("location_dest_id", "stock.location").String("To").Required().OnDelete(Strata::Restrict);
	Strata::FFloat QuantityDone = Float("quantity_done").String("Was Done").Digits(Stock::QuantityDigits).Default(0.0).Readonly().Help("What the transfer moved, with the corrections made before this one.");
	Strata::FFloat Quantity = Float("quantity").String("Should Have Been").Digits(Stock::QuantityDigits).Default(0.0).Required();

	Strata::FConstraint QuantityNotNegative = Check("quantity_not_negative", Strata::FDomain{{.Field = "quantity", .OperatorCode = ST_GE, .Value = 0.0}}, "A transfer cannot have moved less than nothing.");

	Strata::FRecordRule LineCompanyRule = Rule("stock_correction_line_company_rule", LOCTEXT("RuleCorrectionLineCompany", "Lines of corrections of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();

	// A line added by hand names a product: its places are the transfer's.
	STRATA_METHOD("create", FillOnCreate)
	Strata::FRecordset FillOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", CheckOnWrite)
	bool CheckOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("unlink", RefuseUnlink)
	bool RefuseUnlink_Implementation(Strata::FSuper Super);
};

// class StockMove(models.Model):
//     _inherit = 'stock.move'
//
// The correction that made a move and the done move it corrects: written by the correction alone.
struct FStockMoveCorrected : Strata::TExtend<FStockMoveCorrected, FStockMove>
{
	STRATA_MODEL_CLASS(FStockMoveCorrected)
	Strata::FMany2one CorrectionId = Many2one("correction_id", "stock.correction").String("Correction").Index().Readonly().Copy(false).OnDelete(Strata::Restrict);
	Strata::FMany2one CorrectedMoveId = Many2one("corrected_move_id", "stock.move").String("Corrected Move").Index().Readonly().Copy(false).OnDelete(Strata::Restrict).Help("The done move this one corrects.");

	STRATA_METHOD("create", GuardCorrectionOnCreate)
	Strata::FRecordset GuardCorrectionOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", GuardCorrectionOnWrite)
	bool GuardCorrectionOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

#undef LOCTEXT_NAMESPACE
