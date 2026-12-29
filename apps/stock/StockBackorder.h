// What a validation asks first: a backorder for what is not ready, or none, and whether goods past their expiration date go.
// One button validates; what it cannot decide is asked in one window, for a transfer, for several and for a pick round
// (StockBackorder.cpp).
#pragma once

#include "StockMoves.h"

#include <functional>
#include <string>
#include <vector>

#define LOCTEXT_NAMESPACE "Stock"

namespace StockBackorder
{
	// Runs the step in a transaction of its own and gives its answer. Where the step meets a question that is open
	// (RequireDecided), all it did is taken back and the answer is the window that asks it. `Answered`: what the question was
	// about when somebody answered it; empty when nobody was asked yet.
	Strata::FVals AskWhenOpen(const Strata::FEnv& Env, const std::string& Answered, const std::function<Strata::FVals()>& Step);
	// Goes on only when nothing has to be decided before these transfers are validated, or just that was decided. They are kept
	// to this work by the caller, inside a step of AskWhenOpen. `Batch`: the round they are validated by; 0 for none.
	void RequireDecided(const Strata::FRecordset& Transfers, st_id Batch, const std::string& Answered);
	// The window that tells somebody what a validation did, where it is more than they asked for or less.
	Strata::FVals WindowTelling(const Strata::FEnv& Env, const std::string& Words);
	// Validates the transfers, or gives the window that asks what has to be decided first.
	Strata::FVals ValidateTransfers(const Strata::FRecordset& Transfers, const std::string& Answered = {});
} // namespace StockBackorder

// class StockBackorderConfirmation(models.TransientModel):
//     _name = 'stock.backorder.confirmation'
//
// The question, with what it is about as it was when it was asked, for people to read. The server makes it; whoever
// validates reads it and answers. The answer says which transfers and what to do with their rests: everything else is
// looked at anew.
struct FStockBackorderConfirmation : Strata::TModel<FStockBackorderConfirmation>
{
	STRATA_MODEL_CLASS(FStockBackorderConfirmation)
	static constexpr auto _name = "stock.backorder.confirmation";
	static constexpr auto _description = "Backorder Confirmation";
	static constexpr bool _transient = true;

	Strata::FMany2many PickIds = Many2many("pick_ids", "stock.picking").String("Transfers").Readonly();
	Strata::FMany2one BatchId = Many2one("batch_id", "stock.picking.batch").String("Batch").Groups("stock.group_stock_picking_batch").Readonly().OnDelete(Strata::Cascade);
	Strata::FBoolean ShowTransfers = Boolean("show_transfers").String("Several Transfers").Readonly();
	Strata::FBoolean IsAskedAgain = Boolean("is_asked_again").String("Asked Again").Readonly().Help("Something changed between the question and the answer.");
	Strata::FText AskedAbout = Text("asked_about").String("Asked About").Readonly().Help("What the question is about, in one text: an answer counts only as long as this is still so.");
	Strata::FText Told = Text("told").String("What Happened").Readonly().Help("What a validation did, once nothing is asked any more.");
	Strata::FOne2many ShortIds = One2many("short_ids", "stock.backorder.confirmation.goods", "short_of_id").String("Not All Ready").Readonly();
	Strata::FOne2many ExpiredIds = One2many("expired_ids", "stock.backorder.confirmation.goods", "expired_of_id").String("Expired Goods").Groups("stock.group_production_lot").Readonly();
	Strata::FOne2many LineIds = One2many("line_ids", "stock.backorder.confirmation.line", "wizard_id").String("Backorders");

	Strata::FRecordRule OwnRule = Rule("stock_backorder_confirmation_own_rule", LOCTEXT("RuleOwnBackorderQuestions", "Questions the user was asked while validating"), Strata::FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).Global();

	STRATA_METHOD("write", CheckOnWrite)
	bool CheckOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// Validates, with a backorder for each transfer that was not ticked off.
	STRATA_METHOD("process", Process)
	Strata::FVals Process_Implementation();
	// Validates, and cancels what is not ready.
	STRATA_METHOD("process_cancel_backorder", ProcessCancelBackorder)
	Strata::FVals ProcessCancelBackorder_Implementation();

private:
	Strata::FVals Answer(const std::vector<st_id>& WithoutBackorder);
};

// class StockBackorderConfirmationLine(models.TransientModel):
//     _name = 'stock.backorder.confirmation.line'
//
// One of several transfers of which less is ready than was asked for: the only thing that is filled in is whether it makes
// a backorder.
struct FStockBackorderConfirmationLine : Strata::TModel<FStockBackorderConfirmationLine>
{
	STRATA_MODEL_CLASS(FStockBackorderConfirmationLine)
	static constexpr auto _name = "stock.backorder.confirmation.line";
	static constexpr auto _description = "Backorder Confirmation Line";
	static constexpr auto _order = "id";
	static constexpr bool _transient = true;

	Strata::FMany2one WizardId = Many2one("wizard_id", "stock.backorder.confirmation").String("Question").Required().Index().OnDelete(Strata::Cascade);
	Strata::FMany2one PickingId = Many2one("picking_id", "stock.picking").String("Transfer").Required().OnDelete(Strata::Cascade);
	Strata::FBoolean ToBackorder = Boolean("to_backorder").String("To Backorder").Default(true).Help("What is not ready goes to a new transfer. Else it is cancelled.");

	Strata::FRecordRule OwnRule = Rule("stock_backorder_confirmation_line_own_rule", LOCTEXT("RuleOwnBackorderLines", "Transfers of the questions the user was asked while validating"), Strata::FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).Global();

	STRATA_METHOD("write", CheckOnWrite)
	bool CheckOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

// Goods the question is about, as they were when it was asked: those not all ready, or those past their expiration date.
struct FStockBackorderConfirmationGoods : Strata::TModel<FStockBackorderConfirmationGoods>
{
	STRATA_MODEL_CLASS(FStockBackorderConfirmationGoods)
	static constexpr auto _name = "stock.backorder.confirmation.goods";
	static constexpr auto _description = "Backorder Confirmation: goods";
	static constexpr auto _order = "id";
	static constexpr bool _transient = true;

	Strata::FMany2one ShortOfId = Many2one("short_of_id", "stock.backorder.confirmation").String("Not All Ready In").Index().OnDelete(Strata::Cascade);
	Strata::FMany2one ExpiredOfId = Many2one("expired_of_id", "stock.backorder.confirmation").String("Expired In").Groups("stock.group_production_lot").Index().OnDelete(Strata::Cascade);
	Strata::FMany2one PickingId = Many2one("picking_id", "stock.picking").String("Transfer").Required().OnDelete(Strata::Cascade);
	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product").Required().OnDelete(Strata::Cascade);
	Strata::FMany2one LotId = Many2one("lot_id", "stock.lot").String("Lot/Serial Number").Groups("stock.group_production_lot").OnDelete(Strata::Cascade);
	Strata::FDatetime ExpirationDate = Datetime("expiration_date").String("Expiration Date").Groups("stock.group_production_lot");
	Strata::FFloat QuantityAsked = Float("quantity_asked").String("Asked For").Digits(Stock::QuantityDigits);
	Strata::FFloat QuantityReady = Float("quantity_ready").String("Ready").Digits(Stock::QuantityDigits);
	Strata::FMany2one UomId = Many2one("uom_id", "uom.uom").String("Unit").Required().OnDelete(Strata::Cascade);

	Strata::FRecordRule OwnRule = Rule("stock_backorder_confirmation_goods_own_rule", LOCTEXT("RuleOwnBackorderGoods", "Goods of the questions the user was asked while validating"), Strata::FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).Global();
};

#undef LOCTEXT_NAMESPACE
