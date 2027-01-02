// What ties purchase orders to Inventory: the moves and transfers a confirmed order makes, the way back from them to the
// order, and who besides Inventory's own people may see them. What the steps do is in PurchaseReceipts.cpp.
#pragma once

#include "Purchase.h"

#include "Strata/Base.h"

#include <string>
#include <string_view>
#include <utility>

#define LOCTEXT_NAMESPACE "Purchase"

namespace Purchase
{
	// The document the moves of an order name as the one they came from (stock.move.origin_model).
	inline constexpr std::string_view OrderModel = "purchase.order";

	// Has the vendor's receipts bring what the lines of placed orders ask for and did not get yet: open receipts ask for more
	// or less, and moves are made where there are none. For orders just confirmed, and lines added to one.
	// access: made as the system, for orders the user may change, which the caller asked
	// `bPlacing`: what was received before the order was cancelled and set back to a request goes back to the vendor where the
	// order asks for less now.
	void ExpectGoods(const Strata::FRecordset& Lines, bool bPlacing = false);
	// The same once a line of a placed order asks for another quantity than `Before`. Less than was received closes what is
	// open and sends nothing back by itself, as in Odoo.
	void FollowQuantity(const Strata::FRecordset& Line, double Before);
	// The open receipts of the lines are expected on the lines' days.
	void FollowDays(const Strata::FRecordset& Lines);
	// The day the vendor promised is the deadline of the line's open receipts.
	void FollowPromise(const Strata::FRecordset& Line);
	// What the vendor has not delivered yet is not expected any more.
	void CancelReceipts(const Strata::FRecordset& Orders);
	// Writes on the lines what they received, and on their orders how far the receipts are. Called by whatever does, cancels
	// or deletes a move of theirs: both are kept, for the lists to filter by, and worked out from the moves alone.
	// access: written as the system by the step that changed the moves, which asked the user for them
	void CountReceived(const Strata::FRecordset& Lines);
	// Gives an order's buyer something to look at; an order without a buyer who may open it says so itself.
	void TellBuyer(const Strata::FRecordset& Order, const std::string& Summary, const std::string& Text);
	// A quantity of a product's own unit in `Unit`, when that says it exactly (two dozens), else in the product's (13 units).
	std::pair<Strata::FRecordset, double> SaidIn(const Strata::FRecordset& Unit, const Strata::FRecordset& Own, double Quantity);
	// The moves of the lines that were done: what came for them, and what went back.
	Strata::FRecordset DoneMovesOf(const Strata::FRecordset& Lines);
	// Whether a move is neither done nor cancelled.
	bool IsOpen(const Strata::FRecordset& Move);

	// The operation type of a company's receipts, which are those of its first warehouse; none when it has no warehouse.
	inline Strata::FValue ReceiptTypeOf(const Strata::FRecordset& Company)
	{
		// access: the operation type alone, which the user may read; which warehouse is the first is nothing they choose
		const Strata::FRecordset Warehouse = Strata::Base::Search(Company.Env().Sudo()["stock.warehouse"], Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = Strata::FValue::Ref(Company.Id())}}.Limit(1));
		return Warehouse.IsEmpty() ? Strata::FValue() : Warehouse.Get("in_type_id");
	}

	// Orders, or agreements, given to another company with no word about where they are delivered, which is not that company's: they go to its
	// first warehouse, as in the form. The others keep the place they have.
	inline Strata::FRecordset LeavingDock(const Strata::FRecordset& Orders, const Strata::FVals& Vals)
	{
		const Strata::FValue Company = Vals.Get("company_id");
		if (Company.IsNull() || Vals.Has("picking_type_id"))
		{
			return Orders.Browse({});
		}
		return Orders.Filtered([&](const Strata::FRecordset& Order)
		{ return Order.Sudo().Related("picking_type_id").Related("company_id").Id() != Company.AsInt(); }); // access: whose it is alone
	}
} // namespace Purchase

// class StockMove(models.Model):
//     _inherit = 'stock.move'
//
// By name, here and below, not by Inventory's class: that one's methods live in Inventory's own library.
// The order line whose goods a move brings, or takes back to the vendor. Copies of a move, which are what is left of it, its
// returns and its exchanges, are of the same line.
struct FPurchaseMove : Strata::TModel<FPurchaseMove>
{
	STRATA_MODEL_CLASS(FPurchaseMove)
	static constexpr auto _inherit = "stock.move";

	Strata::FMany2one PurchaseLineId = Many2one("purchase_line_id", "purchase.order.line").String("Purchase Order Line").Index().Readonly().OnDelete(Strata::SetNull);
	// Of a receipt sent in exchange. Left on what a copy splits off, as the line is.
	Strata::FBoolean ReplacesCounted = Boolean("replaces_counted").String("Replaces Counted Goods").Readonly().Default(false).Help("What it brings replaces goods whose return changed nothing of the order: they still count as received, so these do not.");

	Strata::FRecordRule BuyerRule = Rule("purchase_stock_move_rule", LOCTEXT("RuleBuyerMoves", "Moves of the receipts of purchase orders"), Strata::FDomain{{.Field = "picking_id.purchase_id", .OperatorCode = ST_NE, .Value = Strata::FValue()}}).OnFor({"purchase.group_purchase_user"});
	Strata::FRecordRule ClerkRule = Rule("purchase_stock_move_clerk_rule", LOCTEXT("RuleClerkMoves", "Every move, for whoever works in Inventory"), Strata::FDomain()).OnFor({"stock.group_stock_user"});

	STRATA_METHOD("create", LinkOnCreate)
	Strata::FRecordset LinkOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", LinkOnWrite)
	bool LinkOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("unlink", CountOnUnlink)
	bool CountOnUnlink_Implementation(Strata::FSuper Super);
	// Moves of two order lines, or bought by two, stay two.
	STRATA_METHOD("_alike_key", AlikeKey)
	std::string AlikeKey_Implementation(Strata::FSuper Super);
	// Doing and cancelling a move changes what its order received: the order is kept first, as whoever changes the order
	// keeps it, so that the two never wait for each other in a circle.
	STRATA_METHOD("_action_done", ActionDone)
	void ActionDone_Implementation(Strata::FSuper Super, bool bCancelRest);
	STRATA_METHOD("_action_cancel", ActionCancel)
	void ActionCancel_Implementation(Strata::FSuper Super);
};

// class StockMoveLine(models.Model):
//     _inherit = 'stock.move.line'
struct FPurchaseMoveLine : Strata::TModel<FPurchaseMoveLine>
{
	STRATA_MODEL_CLASS(FPurchaseMoveLine)
	static constexpr auto _inherit = "stock.move.line";

	Strata::FRecordRule BuyerRule = Rule("purchase_stock_move_line_rule", LOCTEXT("RuleBuyerMoveLines", "Move lines of the receipts of purchase orders"), Strata::FDomain{{.Field = "picking_id.purchase_id", .OperatorCode = ST_NE, .Value = Strata::FValue()}}).OnFor({"purchase.group_purchase_user"});
	Strata::FRecordRule ClerkRule = Rule("purchase_stock_move_line_clerk_rule", LOCTEXT("RuleClerkMoveLines", "Every move line, for whoever works in Inventory"), Strata::FDomain()).OnFor({"stock.group_stock_user"});
};

// class ReturnPicking(models.TransientModel):
//     _inherit = 'stock.return.picking'
struct FPurchaseReturn : Strata::TModel<FPurchaseReturn>
{
	STRATA_MODEL_CLASS(FPurchaseReturn)
	static constexpr auto _inherit = "stock.return.picking";

	// What the vendor sends again for goods whose return left the order as it is leaves it so too.
	STRATA_METHOD("action_create_exchanges", MarkExchange)
	bool MarkExchange_Implementation(Strata::FSuper Super);
};

// class StockPicking(models.Model):
//     _inherit = 'stock.picking'
//
// The order a transfer brings the goods of: its receipts, the steps after them, and what goes back to the vendor.
struct FPurchasePicking : Strata::TModel<FPurchasePicking>
{
	STRATA_MODEL_CLASS(FPurchasePicking)
	static constexpr auto _inherit = "stock.picking";

	Strata::FMany2one PurchaseId = Many2one("purchase_id", "purchase.order").String("Purchase Order").Compute("_compute_purchase_id").Depends({"origin_model", "origin_id"}).Store().Index().OnDelete(Strata::SetNull).Groups("purchase.group_purchase_user");

	Strata::FRecordRule BuyerRule = Rule("purchase_stock_picking_rule", LOCTEXT("RuleBuyerPickings", "Receipts of purchase orders"), Strata::FDomain{{.Field = "purchase_id", .OperatorCode = ST_NE, .Value = Strata::FValue()}}).OnFor({"purchase.group_purchase_user"});
	Strata::FRecordRule ClerkRule = Rule("purchase_stock_picking_clerk_rule", LOCTEXT("RuleClerkPickings", "Every transfer, for whoever works in Inventory"), Strata::FDomain()).OnFor({"stock.group_stock_user"});

	STRATA_METHOD("_compute_purchase_id", ComputePurchaseId)
	void ComputePurchaseId_Implementation();
	// The transfer's button to its order.
	STRATA_METHOD("action_view_purchase", ActionViewPurchase)
	Strata::FVals ActionViewPurchase_Implementation();
	// Nobody in the warehouse has taken on the receipt of an order yet: it is not the buyer's.
	STRATA_METHOD("create", LeaveUnassigned)
	Strata::FRecordset LeaveUnassigned_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("button_validate", ButtonValidate)
	bool ButtonValidate_Implementation(Strata::FSuper Super);
};

#undef LOCTEXT_NAMESPACE
