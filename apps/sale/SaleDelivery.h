// Sales and Inventory together: which moves and transfers are an order's, and the steps that keep them as the order says.
// The rules of Inventory alone decide where goods come from and by which steps; here is only what is asked of them.
#pragma once

#include "Sale.h"

#include <stock/StockMoves.h>

#include <map>
#include <string>

namespace Sale
{
	// While it lives, what is written into orders and lines is followed by nothing: a form is being filled in, which keeps
	// nothing, or old orders are completed. Nothing is asked of Inventory and nobody is waited for. Only C++ sets it; no
	// request can.
	class FPlainWriting
	{
	public:
		FPlainWriting() noexcept;
		~FPlainWriting();
		FPlainWriting(const FPlainWriting&) = delete;
		FPlainWriting& operator=(const FPlainWriting&) = delete;
		FPlainWriting(FPlainWriting&&) = delete;
		FPlainWriting& operator=(FPlainWriting&&) = delete;
		static bool IsOn() noexcept;
	};
	// Keeps the orders, and before them their open transfers, to this work: of two who confirm an order, or change it while
	// it is delivered, the second waits and then reads what the first left. In this order, as the transfer of a delivery
	// being validated is kept before the order it is written to.
	void KeepWithDeliveries(const Strata::FRecordset& Orders);
	// Asks Inventory for what the lines of confirmed orders ask for beyond what was delivered and is under way. Doing it
	// again asks for nothing more. As the system: a salesperson need not have a role in Inventory.
	void AskForMore(const Strata::FRecordset& Lines);
	// Takes back from the open deliveries what the lines no longer ask for, and from the steps before them. `bConfirming`: of
	// what was delivered before the order was cancelled and set back to a draft, the customer brings back what is too much.
	void AskForLess(const Strata::FRecordset& Lines, bool bConfirming = false);
	// Cancels what is open of these orders' transfers, also what somebody added to one by hand, and leaves a note of what was
	// delivered. What takes goods back to their place in the warehouse stays.
	void CancelDeliveries(const Strata::FRecordset& Orders);
	// Sends what is still to be delivered to the orders' addresses.
	void FollowAddress(const Strata::FRecordset& Orders);
	// What reached the customer for a line, less what came back, in the line's unit; `bWithOpen`: with what is still to go.
	double QuantityMoved(const Strata::FRecordset& Line, bool bWithOpen);
	// The least that counts of a line's quantity: half a step of its product's unit, in the line's unit.
	double LeastOf(const Strata::FRecordset& Line);
	// Whether the line is of goods, which are delivered, and not of a service or of words alone.
	bool IsOfGoods(const Strata::FRecordset& Line);
	// Whether the order is still one the customer may accept: a quotation, sent or not.
	bool IsQuotation(const Strata::FRecordset& Order);
	// Refuses when one of the orders is locked, whoever asks.
	void RefuseLocked(const Strata::FRecordset& Orders);
	// Whether goods of these lines are under way or were delivered.
	bool HaveMoves(const Strata::FRecordset& Lines);
	// Whether an order has a transfer that is open or done, whatever is in it.
	bool HaveTransfers(const Strata::FRecordset& Order);
	// Goods added by hand to an order's delivery or to a return of one, before it was done or by a correction after, come onto the order, as Odoo has it: they
	// count on its line of the same product, or on a new one that asks for none and costs nothing. What came back unsold is less than none.
	void SellWhatWasAdded(const Strata::FRecordset& Moves);
	// Writes on the lines of these moves how much of them was delivered, worked out from every move of theirs that is done. Of
	// two who finish parts of one order at once, the second waits for the first and counts both.
	void CountDelivered(const Strata::FRecordset& Moves);
	// Writes on these orders how far their deliveries are, as Odoo has it. Nothing, without a transfer that is not cancelled,
	// and once none is open and the customer has nothing. Full, once none is open: a rest that was given up is not waited for.
	// Partial, while something was delivered and a transfer is open; started, when only a step before the delivery is done;
	// else pending. Of two who finish transfers of one order at once, the second waits for the first.
	void TellDeliveryStatus(const Strata::FRecordset& Orders);
	// The first warehouse of a company; none, when it has none.
	Strata::FRecordset FirstWarehouseOf(const Strata::FRecordset& Company);
	// The warehouse an order of this salesperson (none: 0) starts with there: the one they work in, else the company's first.
	Strata::FRecordset WarehouseFor(const Strata::FRecordset& Company, st_id Salesperson);
	// Where a line's goods leave: the order's usual warehouse, unless the line's own routes bring goods to customers from
	// others alone; then the first of those. As Odoo: a rule of the usual one, or of none, goes before.
	Strata::FRecordset WarehouseByRoutes(const Strata::FRecordset& Line, const Strata::FRecordset& Usual);
	// Gives a warehouse to the orders of its company that have none, so that they say where their goods will come from.
	void GiveToOrdersWithout(const Strata::FRecordset& Warehouse);
	// The orders made before there were deliveries get what a new one begins with, its company's first warehouse. Told to nobody and noted in no chatter.
	void CompleteOldOrders(const Strata::FEnv& Env);
	// The day a line's goods can go out: so many days after its order was confirmed as the line says.
	Strata::FDatetimeValue DayExpected(const Strata::FRecordset& Line);
	// The day they are to go out: the one promised for the order, else the one they can.
	Strata::FDatetimeValue DayOfDelivery(const Strata::FRecordset& Line);
	// The open deliveries of these lines are planned for the day the lines now say.
	void FollowLeadTime(const Strata::FRecordset& Lines);
	// "2 Dozens of Eggs", in the words of the line's product and unit.
	std::string InWords(const Strata::FRecordset& Line, double Quantity);
} // namespace Sale

// class StockMove(models.Model):
//     _inherit = 'stock.move'
//
// By name, not by Inventory's class: that one's methods live in Inventory's own library.
// The order line a move delivers. A backorder, a return and an exchange are copies of the move, and are the line's too.
struct FSaleMove : Strata::TModel<FSaleMove>
{
	STRATA_MODEL_CLASS(FSaleMove)
	static constexpr auto _inherit = "stock.move";

	Strata::FMany2one SaleLineId = Many2one("sale_line_id", "sale.order.line").String("Sales Order Line").Index().Readonly();

	// Of goods sent in exchange. Left on what a copy splits off, as the line is.
	Strata::FBoolean ReplacesDelivered = Boolean("replaces_delivered").String("Replaces Delivered Goods").Readonly().Default(false).Help("What it brings replaces goods whose return changed nothing of the order: they still count as delivered, so these do not.");

	// A correction makes moves of its own, no copies: they are of the line of the move they correct, or of
	// the one that goods an earlier correction added came to.
	STRATA_METHOD("write", TakeLineOfCorrected)
	bool TakeLineOfCorrected_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// Moves of two order lines stay two.
	STRATA_METHOD("_alike_key", AlikeKey)
	std::string AlikeKey_Implementation(Strata::FSuper Super);
	// The next step of the way to the customer is of the same line.
	STRATA_METHOD("_next_step_values", CarryLineOn)
	Strata::FVals CarryLineOn_Implementation(Strata::FSuper Super, Strata::FVals Values);
	// What nothing more is sent of, though the order asks for it, is told to the salesperson.
	STRATA_METHOD("_action_done", TellWhatIsNotSent)
	void TellWhatIsNotSent_Implementation(Strata::FSuper Super, bool bCancelRest);
	STRATA_METHOD("_stock_after_done", TellOrder)
	void TellOrder_Implementation(Strata::FSuper Super);
};

// class ReturnPicking(models.TransientModel):
//     _inherit = 'stock.return.picking'
struct FSaleReturn : Strata::TModel<FSaleReturn>
{
	STRATA_MODEL_CLASS(FSaleReturn)
	static constexpr auto _inherit = "stock.return.picking";

	// What is sent again for goods whose return left the order as it is leaves it so too.
	STRATA_METHOD("action_create_exchanges", MarkExchange)
	bool MarkExchange_Implementation(Strata::FSuper Super);
};

// class StockWarehouse(models.Model):
//     _inherit = 'stock.warehouse'
struct FSaleWarehouse : Strata::TModel<FSaleWarehouse>
{
	STRATA_MODEL_CLASS(FSaleWarehouse)
	static constexpr auto _inherit = "stock.warehouse";

	// Orders made while their company had no warehouse take from its first one.
	STRATA_METHOD("create", ServeWaitingOrders)
	Strata::FRecordset ServeWaitingOrders_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

// class StockRoute(models.Model):
//     _inherit = 'stock.route'
struct FSaleRoute : Strata::TModel<FSaleRoute>
{
	STRATA_MODEL_CLASS(FSaleRoute)
	static constexpr auto _inherit = "stock.route";

	Strata::FBoolean SaleSelectable = Boolean("sale_selectable").String("Selectable on Sales Order Line");
};

// class StockPicking(models.Model):
//     _inherit = 'stock.picking'
//
// The order a transfer was made for.
struct FSalePicking : Strata::TModel<FSalePicking>
{
	STRATA_MODEL_CLASS(FSalePicking)
	static constexpr auto _inherit = "stock.picking";

	Strata::FMany2one SaleId = Many2one("sale_id", "sale.order").String("Sales Order").Compute("_compute_sale_id").Depends({"origin_model", "origin_id"}).Store().Index().Groups("sale.group_sale_salesman");

	STRATA_METHOD("_compute_sale_id", ComputeSaleId)
	void ComputeSaleId_Implementation();
	// As in Odoo: an order's transfer is nobody's until somebody takes it, not the salesperson's who confirmed.
	STRATA_METHOD("create", LeaveToWhoeverTakesIt)
	Strata::FRecordset LeaveToWhoeverTakesIt_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", TellOrderOnWrite)
	bool TellOrderOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// The transfer's button to its order.
	STRATA_METHOD("action_view_sale", ActionViewSale)
	Strata::FVals ActionViewSale_Implementation();
};
