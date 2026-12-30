// The receipts of purchase orders: made when an order is confirmed, changed along with it, and what they brought.
//
// Rows are kept in one order: the purchase orders, then what Inventory keeps (StockEngine.cpp in apps/stock). Whoever
// changes an order has its row before they ask Inventory for anything; whoever does or cancels moves takes the rows of the
// moves' orders first.
#include "PurchaseNeeds.h"
#include "purchase/Purchase.h"
#include "purchase/PurchaseStock.h"
#include "stock/StockMoves.h"

#include "Strata/Base.h"
#include "Strata/Model.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <stock/StockTasks.h>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Purchase"

namespace
{
	double InUnit(double Quantity, const FRecordset& From, const FRecordset& To)
	{
		return Cast<FUnitOfMeasure>(From).ComputeQuantity(Quantity, To, false);
	}
	bool Touches(const FRecordset& Move, std::string_view Place, std::string_view Usage)
	{
		return Move.Related(Place).Get("usage").AsStr() == Usage;
	}
	// The moves by which the vendor still is to bring what a line asks for.
	FRecordset OpenReceipts(const FRecordset& Lines)
	{
		return Lines.Sudo().Mapped("move_ids").Filtered([](const FRecordset& Move)
		{ return Purchase::IsOpen(Move) && Touches(Move, "location_id", "supplier"); });
	}
	// Whether a move is of its line's product. As Odoo: a receipt somebody copied and gave another product brings nothing of
	// this one, and may be measured in what cannot be compared.
	bool IsOfItsLine(const FRecordset& Move)
	{
		return Move.Related("product_id").Id() == Move.Related("purchase_line_id").Related("product_id").Id();
	}
	// Those of them that bring what the line does not count as received yet.
	FRecordset CountingReceipts(const FRecordset& Line)
	{
		return OpenReceipts(Line).Filtered([](const FRecordset& Move)
		{ return IsOfItsLine(Move) && !Move.Get("replaces_counted").AsBool(); });
	}

	// Whether a move brings its vendor goods of a line that orders less than nothing. A return made of a receipt does not:
	// somebody asked for it by hand.
	bool IsSentForLine(const FRecordset& Move)
	{
		return Touches(Move, "location_dest_id", "supplier") && Move.Get("origin_returned_move_id").IsNull() && Move.Related("corrected_move_id").IsEmpty() && IsOfItsLine(Move);
	}
	FRecordset OpenSendings(const FRecordset& Lines)
	{
		return Lines.Sudo().Mapped("move_ids").Filtered([](const FRecordset& Move)
		{ return Purchase::IsOpen(Move) && IsSentForLine(Move); });
	}

	// How much of a line's product a done move counts for, in the unit given: what came from the vendor, less what went
	// back to them unless the return said that it changes nothing of the order, nor does what was sent in its place. A
	// correction counts as what it corrects.
	double Counted(const FRecordset& Move, const FRecordset& Unit)
	{
		const FRecordset Corrected = Move.Related("corrected_move_id");
		const FRecordset Root = Corrected.IsEmpty() ? Move : Corrected;
		const bool bGoesBack = !Root.Related("origin_returned_move_id").IsEmpty();
		if (bGoesBack ? !Root.Get("to_refund").AsBool() : Root.Get("replaces_counted").AsBool())
		{
			return 0;
		}
		const double Quantity = InUnit(Move.Get("quantity").AsFloat(), Move.Related("uom_id"), Unit);
		if (Touches(Move, "location_dest_id", "supplier"))
		{
			return -Quantity;
		}
		return Touches(Move, "location_id", "supplier") ? Quantity : 0;
	}
	double ReceivedIn(const FRecordset& Line, const FRecordset& Unit)
	{
		double Received = 0;
		for (const FRecordset&& Move : Purchase::DoneMovesOf(Line))
		{
			Received += IsOfItsLine(Move) ? Counted(Move, Unit) : 0;
		}
		return RoundTo(Received, Purchase::QuantityStep);
	}

	// How far the receipts of an order are; nothing while it has none.
	FValue ReceiptStatusOf(const FRecordset& Order)
	{
		bool bOpen = false;
		bool bCame = false;
		for (const FRecordset&& Move : Order.Mapped("order_line.move_ids"))
		{
			const bool bCounts = Touches(Move, "location_id", "supplier") || IsSentForLine(Move);
			bOpen = bOpen || (bCounts && Purchase::IsOpen(Move));
			bCame = bCame || (bCounts && Move.Get("state").AsStr() == "done");
		}
		if (bOpen)
		{
			return bCame ? "partial" : "pending";
		}
		return bCame ? FValue("full") : FValue();
	}
	// A receipt more is expected of a line's order. Nothing else of it changes, so its other moves are not looked at.
	void NoteExpected(const FRecordset& Move)
	{
		const FRecordset Order = Move.Related("purchase_line_id").Related("order_id");
		if (Order.IsEmpty() || !Purchase::IsOpen(Move) || (!Touches(Move, "location_id", "supplier") && !IsSentForLine(Move)))
		{
			return;
		}
		Order.LockForChange();
		const std::string_view Status = Order.Get("receipt_status").AsStr();
		if (Status != "pending" && Status != "partial")
		{
			const FValue Now = Status == "full" ? "partial" : "pending";
			Base::Write(Order, Order.Env().Vals({{"receipt_status", Now}}));
		}
	}

	// How much of their goods the lines still wait for by moves that are about to be done, in the products' own units: what
	// the moves ask for, and what had come by then.
	using FAwaited = std::map<st_id, double>;
	double CameFor(const FRecordset& Line)
	{
		double Came = 0;
		for (const FRecordset&& Move : Purchase::DoneMovesOf(Line))
		{
			Came += IsOfItsLine(Move) && Touches(Move, "location_id", "supplier") ? InUnit(Move.Get("quantity").AsFloat(), Move.Related("uom_id"), Line.Related("product_id").Related("uom_id")) : 0;
		}
		return Came;
	}
	FAwaited AwaitedBy(const FRecordset& Moves)
	{
		FAwaited Awaited;
		for (const FRecordset&& Line : Moves.Mapped("purchase_line_id"))
		{
			Awaited[Line.Id()] = CameFor(Line);
		}
		for (const FRecordset&& Move : Moves)
		{
			const FRecordset Line = Move.Related("purchase_line_id");
			if (!Line.IsEmpty() && IsOfItsLine(Move) && Purchase::IsOpen(Move) && Touches(Move, "location_id", "supplier"))
			{
				Awaited[Line.Id()] += Move.Get("product_qty").AsFloat();
			}
		}
		return Awaited;
	}
	// Tells the buyers what of it did not come after all, as nothing more is expected of it (Odoo's
	// _log_less_quantities_than_expected).
	void TellWhatIsMissing(const FRecordset& Lines, const FAwaited& Awaited)
	{
		std::map<st_id, std::string> MissingOf;
		for (const FRecordset&& Line : Lines)
		{
			const double Missing = RoundTo(Awaited.at(Line.Id()) - CameFor(Line), Purchase::QuantityStep);
			if (Missing > Purchase::QuantityStep / 2)
			{
				std::string& Text = MissingOf[Line.Related("order_id").Id()];
				const FRecordset Product = Line.Related("product_id");
				Text += (Text.empty() ? "" : "\n") + std::format("{} {} {}", Missing, Product.Related("uom_id").Get("name").AsStr(), Product.Get("name").AsStr());
			}
		}
		for (const auto& [Id, Text] : MissingOf)
		{
			const FRecordset Order = Lines.Env()["purchase.order"].Browse({Id});
			Purchase::TellBuyer(Order, LOCTEXT("GoodsMissing", "Received short: the rest is not expected any more").ToString(), Text);
		}
	}

	void AskFor(const FRecordset& Move, double Quantity)
	{
		const auto [Unit, Amount] = Purchase::SaidIn(Move.Related("uom_id"), Move.Related("product_id").Related("uom_id"), Quantity);
		Base::Write(Move, Move.Env().Vals({{"uom_id", FValue::Ref(Unit.Id())}, {"product_uom_qty", FValue(Amount)}}));
	}
	// Where a receipt brings a line's goods, and where they are kept in the end when that is further on: said on it, as in
	// Odoo, so that the forecast of the stock knows they are coming before the next step is there.
	struct FReceiptEnds
	{
		FValue Arrives{}, Kept{};
	};
	FReceiptEnds EndsOf(const FRecordset& Line, const FRecordset& Type)
	{
		const FRecordset Stock = Type.Related("warehouse_id").Related("lot_stock_id");
		const FRecordset Usual = Type.Related("default_location_dest_id");
		if (Stock.IsEmpty() || Usual.IsEmpty())
		{
			return {.Arrives = Type.Get("default_location_dest_id")};
		}
		const FRecordset Named = Line.Related("location_final_id");
		const bool bNamed = !Named.IsEmpty() && Stock::IsWithin(Named, Stock); // it is of another warehouse once the order goes there
		if (Stock::IsWithin(Usual, Stock))
		{
			return {.Arrives = FValue::Ref(bNamed ? Named.Id() : Usual.Id())};
		}
		return {.Arrives = FValue::Ref(Usual.Id()), .Kept = FValue::Ref(bNamed ? Named.Id() : Stock.Id())};
	}
	// The order's number and the one its vendor gave it, as whoever receives the goods looks for either.
	std::string NameWithTheirs(const FRecordset& Order)
	{
		const std::string Theirs(Order.Get("partner_ref").AsStr());
		return std::string(Order.Get("name").AsStr()) + (Theirs.empty() ? "" : " - " + Theirs);
	}
	// A move, a draft still, by which the vendor is to bring `Quantity` of the line's product, in the product's own unit. The
	// vendors' place, which is where it comes from, or goes back to, is said by MakeReceipts, once for all of them.
	FVals ReceiptOf(const FRecordset& Line, double Quantity)
	{
		const FRecordset Order = Line.Related("order_id");
		const FRecordset Type = Order.Related("picking_type_id");
		const FEnv System = Line.Env();
		const auto [Unit, Amount] = Purchase::SaidIn(Line.Related("uom_id"), Line.Related("product_id").Related("uom_id"), Quantity);
		const FReceiptEnds Ends = EndsOf(Line, Type);
		const bool bMoreSteps = Type.Related("warehouse_id").Get("reception_steps").AsStr() != "one_step"; // they are cancelled with it
		return System.Vals({{"product_id", Line.Get("product_id")},
		                    {"description_picking", Line.Get("name")},
		                    {"uom_id", FValue::Ref(Unit.Id())},
		                    {"product_uom_qty", FValue(Amount)},
		                    {"location_dest_id", Ends.Arrives},
		                    {"location_final_id", Ends.Kept},
		                    {"picking_type_id", FValue::Ref(Type.Id())},
		                    {"warehouse_id", Type.Get("warehouse_id")},
		                    {"company_id", Order.Get("company_id")},
		                    {"partner_id", Order.Get("partner_id")},
		                    {"date", Line.Get("date_planned")},
		                    {"date_deadline", Line.Get(Line.Get("date_promised").IsNull() ? "date_planned" : "date_promised")},
		                    {"origin", System.Hold(std::string_view(NameWithTheirs(Order)))},
		                    {"origin_model", Purchase::OrderModel},
		                    {"origin_id", FValue(Order.Id())},
		                    {"propagate_cancel", bMoreSteps},
		                    {"purchase_line_id", FValue::Ref(Line.Id())}});
	}
	// A move, a draft still, by which the vendor is sent `Quantity` of a line that orders less than nothing: by the operation
	// the order's receipts go back with, as Odoo turns a negative need around.
	FVals SendingOf(const FRecordset& Line, double Quantity)
	{
		const FRecordset Received = Line.Related("order_id").Related("picking_type_id");
		const FRecordset Warehouse = Received.Related("warehouse_id");
		const FRecordset Back = Received.Related("return_picking_type_id");
		const FRecordset Type = Back.IsEmpty() ? Warehouse.Related("out_type_id") : Back;
		FVals Values = ReceiptOf(Line, Quantity);
		Values.Set("location_id", FValue::Ref(Warehouse.Related("lot_stock_id").Id()));
		Values.Set("location_final_id", FValue());
		Values.Set("picking_type_id", FValue::Ref(Type.Id()));
		Values.Set("to_refund", FValue(true));
		return Values;
	}

	// How much the moves ask for together, in the product's own unit.
	double AskedBy(const FRecordset& Moves)
	{
		double Asked = 0;
		for (const FRecordset&& Move : Moves)
		{
			Asked += Move.Get("product_qty").AsFloat();
		}
		return Asked;
	}
	// Has open moves of a line bring `Wanted` together, in the product's own unit: the last of them asks for the rest or
	// gives up what is too much. Gives the move to be made (as `Make` says), if there is no open one to ask.
	void Expect(const FRecordset& Line, double Wanted, const FRecordset& Moves, FVals (&Make)(const FRecordset&, double), std::vector<FVals>& ToMake)
	{
		const FRecordset Open = Moves.Sorted([](const FRecordset& Move)
		{ return -Move.Id(); });
		double Lacking = Wanted - AskedBy(Open);
		if (Lacking > Purchase::QuantityStep / 2 && Open.IsEmpty())
		{
			ToMake.push_back(Make(Line, Lacking));
			return;
		}
		if (Lacking > Purchase::QuantityStep / 2)
		{
			AskFor(Open[0], Open[0].Get("product_qty").AsFloat() + Lacking);
			Open[0].Call(Stock::ReserveMoves); // more of it is to come: whoever validates receives all of it
			return;
		}
		for (const FRecordset&& Move : Open)
		{
			const double Asked = Move.Get("product_qty").AsFloat();
			const double Less = std::min(Asked, -Lacking);
			if (Less < Purchase::QuantityStep / 2)
			{
				break;
			}
			Lacking += Less;
			if (Asked - Less < Purchase::QuantityStep / 2)
			{
				Move.Call(Stock::CancelMoves);
				continue;
			}
			AskFor(Move, Asked - Less);
		}
	}
	// Marks the moves sent in exchange that bring what still counts: so much for each order line, in the product's own unit.
	// A move that brings both is split.
	void MarkReplacements(const FRecordset& Moves, std::map<st_id, double> Counting)
	{
		for (const FRecordset&& Move : Moves)
		{
			double& Left = Counting[Move.Get("purchase_line_id").AsInt()];
			const double Asked = Move.Get("product_qty").AsFloat();
			const double Replaces = std::min(Left, Asked);
			const bool bReplaces = Replaces > Purchase::QuantityStep / 2;
			Left -= Replaces;
			if (bReplaces && Asked - Replaces > Purchase::QuantityStep / 2)
			{
				const FRecordset Rest = Base::Copy(Move, Move.Env().Vals({{"replaces_counted", false}}));
				AskFor(Rest, Asked - Replaces);
				AskFor(Move, Replaces);
				Rest.Call(Stock::ConfirmMoves);
				Rest.Call(Stock::ReserveMoves);
			}
			Base::Write(Move, Move.Env().Vals({{"replaces_counted", bReplaces}}));
		}
	}
	// The transfers of the moves are planned for the first of what they bring.
	void PlanTransfers(const FRecordset& Moves)
	{
		for (const FRecordset&& Transfer : Moves.Mapped("picking_id"))
		{
			const FRecordset Open = Transfer.Related("move_ids").Filtered(Purchase::IsOpen).Sorted("date");
			if (!Open.IsEmpty() && Open[0].Get("date").AsDatetime() != Transfer.Get("scheduled_date").AsDatetime())
			{
				Base::Write(Transfer, Transfer.Env().Vals({{"scheduled_date", Open[0].Get("date")}}));
			}
		}
	}
	// Makes the moves in one step, so that they come in one receipt, and has Inventory plan them.
	void MakeReceipts(const FEnv& System, std::vector<FVals>& ToMake)
	{
		if (ToMake.empty())
		{
			return;
		}
		const FValue Vendors = FValue::Ref(System.Ref("stock.stock_location_suppliers").Id());
		for (FVals& Values : ToMake)
		{
			Values.Set(Values.Get("to_refund").AsBool() ? "location_dest_id" : "location_id", Vendors);
		}
		const FRecordset Moves = System["stock.move"].CreateMany(ToMake);
		Moves.Call(Stock::ConfirmMoves);
		PlanTransfers(Moves);
	}
	// The order lines the moves are of.
	FRecordset LinesOf(const FRecordset& Moves)
	{
		// access: only counted for; whoever may not see the moves is refused by the step itself
		return Moves.Sudo().Mapped("purchase_line_id");
	}
	// Keeps the orders of the moves, and the lines, to this work, before anything of Inventory's.
	void KeepOrdersOf(const FRecordset& Moves)
	{
		const FRecordset Lines = LinesOf(Moves);
		(Lines.Mapped("order_id") | Moves.Sudo().Mapped("picking_id.purchase_id")).LockForChange();
		Lines.LockForChange(); // read as whoever had the order left them
	}
	// Goods somebody added by hand to an order's receipt, or to a return of one, and that came or went back are the order's too, as Odoo's _action_synch_order: of a
	// line of the same product, or of a new one that asked for none.
	void OrderWhatWasAdded(const FRecordset& Moves)
	{
		for (const FRecordset&& Move : Moves.Sudo())
		{
			const FRecordset Transfer = Move.Related("picking_id").IsEmpty() ? Move.Related("correction_id").Related("picking_id") : Move.Related("picking_id");
			const FRecordset Order = Transfer.Related("purchase_id");
			if (Order.IsEmpty() || !Move.Related("purchase_line_id").IsEmpty() || Move.Get("state").AsStr() != "done" || !(Touches(Move, "location_id", "supplier") || Touches(Move, "location_dest_id", "supplier")))
			{
				continue;
			}
			const FRecordset Same = Order.Related("order_line").Filtered([&](const FRecordset& Line)
			{ return Line.Get("product_id").AsInt() == Move.Get("product_id").AsInt(); });
			const FEnv System = Move.Env();
			const FRecordset Line = Same.IsEmpty() ? Purchase::AddNeededLine(Order, System.Vals({{"order_id", FValue::Ref(Order.Id())}, {"product_id", Move.Get("product_id")}, {"uom_id", Move.Get("uom_id")}, {"product_qty", 0.0}})) : Same[0];
			Base::Write(Move, System.Vals({{"purchase_line_id", FValue::Ref(Line.Id())}}));
		}
	}
} // namespace

FRecordset Purchase::DoneMovesOf(const FRecordset& Lines)
{
	return Lines.Mapped("move_ids").Filtered([](const FRecordset& Move)
	{ return Move.Get("state").AsStr() == "done"; });
}

void Purchase::TellBuyer(const FRecordset& Order, const std::string& Summary, const std::string& Text)
{
	Stock::TellAbout(Order, Order.Related("user_id"), Summary, Text);
}

bool Purchase::IsOpen(const FRecordset& Move)
{
	const std::string_view State = Move.Get("state").AsStr();
	return State != "done" && State != "cancel";
}

std::pair<FRecordset, double> Purchase::SaidIn(const FRecordset& Unit, const FRecordset& Own, double Quantity)
{
	const double Said = RoundTo(InUnit(Quantity, Own, Unit), Purchase::QuantityStep);
	return std::abs(InUnit(Said, Unit, Own) - Quantity) < Purchase::QuantityStep / 2 ? std::pair(Unit, Said) : std::pair(Own, Quantity);
}

void Purchase::ExpectGoods(const FRecordset& Lines, bool bPlacing)
{
	std::vector<FVals> ToMake;
	const FRecordset Read = Lines.Sudo();
	for (const FRecordset&& Line : Read.Filtered(&Purchase::IsOfGoods))
	{
		const FRecordset Own = Line.Related("product_id").Related("uom_id");
		const double Ordered = Line.Get("product_qty").AsFloat();
		const double Wanted = InUnit(Ordered, Line.Related("uom_id"), Own) - ReceivedIn(Line, Own);
		Expect(Line, std::max(Wanted, 0.0), CountingReceipts(Line), ReceiptOf, ToMake);
		Expect(Line, bPlacing || Ordered < 0 ? std::max(-Wanted, 0.0) : 0.0, OpenSendings(Line), SendingOf, ToMake);
	}
	MakeReceipts(Read.Env(), ToMake);
	SupplyWaiting(Read);
}

void Purchase::FollowQuantity(const FRecordset& Line, double Before)
{
	const FRecordset Read = Line.Sudo();
	const double Now = Read.Get("product_qty").AsFloat();
	if (!Purchase::IsOfGoods(Read) || std::abs(Now - Before) < Purchase::QuantityStep / 2)
	{
		return;
	}
	if (Now > Before)
	{
		ExpectGoods(Line);
		return;
	}
	const FRecordset Own = Read.Related("product_id").Related("uom_id");
	const double Received = ReceivedIn(Read, Own);
	const double Left = InUnit(Now, Read.Related("uom_id"), Own) - Received;
	if (Now < 0 && Received > Purchase::QuantityStep / 2)
	{
		throw FError(FLocText::Format(LOCTEXT("LessThanReceived", "{0} was received already: it cannot be ordered back. Return the goods first."), std::string(Read.Related("product_id").Get("name").AsStr())));
	}
	// What somebody gave up in the warehouse does not come back because less is ordered.
	const FRecordset Coming = CountingReceipts(Read);
	std::vector<FVals> ToMake;
	Expect(Read, std::max(std::min(Left, AskedBy(Coming)), 0.0), Coming, ReceiptOf, ToMake);
	Expect(Read, Now < 0 ? std::max(-Left, 0.0) : 0.0, OpenSendings(Read), SendingOf, ToMake);
	MakeReceipts(Read.Env(), ToMake);
}

void Purchase::FollowDays(const FRecordset& Lines)
{
	for (const FRecordset&& Line : Lines.Sudo())
	{
		const FRecordset Open = OpenReceipts(Line) | OpenSendings(Line);
		Base::Write(Open, Line.Env().Vals({{"date", Line.Get("date_planned")}})); // as Odoo: the deadline stays the day that was promised
		PlanTransfers(Open);
	}
}

void Purchase::FollowPromise(const FRecordset& Line)
{
	const FRecordset Read = Line.Sudo(); // access: the receipts of a line the user changed
	Base::Write(OpenReceipts(Read), Read.Env().Vals({{"date_deadline", Read.Get("date_promised")}}));
}

void Purchase::CancelReceipts(const FRecordset& Orders)
{
	const FRecordset Lines = Orders.Sudo().Mapped("order_line");
	const FRecordset Open = OpenReceipts(Lines) | OpenSendings(Lines);
	LetWaitingGo(Lines); // first: whoever waits for the goods is not cancelled with them
	Open.Call(Stock::CancelMoves);
	for (const FRecordset&& Receipt : DoneMovesOf(Lines).Mapped("picking_id"))
	{
		Stock::PostNote(Receipt, FLocText::Format(LOCTEXT("OrderCancelled", "Purchase order {0}, which this belongs to, was cancelled."), std::string(Receipt.Related("purchase_id").Get("name").AsStr())));
	}
}

// ---- how often a vendor is on time ----

namespace
{
	constexpr double DaysJudged = 365;
	constexpr uint32_t LinesAtOnce = 1000;

	struct FPunctuality
	{
		double Ordered = 0, OnTime = 0; // in each product's own unit
	};
	// Counts one line: all it orders, and what of it came on the promised day or before.
	// access: the moves are read as the system, of a line the user sees: the sum alone is told
	void Judge(FPunctuality& Vendor, const FRecordset& Line)
	{
		const FRecordset Own = Line.Related("product_id").Related("uom_id");
		const FDateValue Promised = Line.Get("date_promised").AsDatetime().Date();
		Vendor.Ordered += InUnit(Line.Get("product_qty").AsFloat(), Line.Related("uom_id"), Own);
		for (const FRecordset&& Move : Purchase::DoneMovesOf(Line.Sudo()))
		{
			if (Move.Get("date").AsDatetime().Date() <= Promised)
			{
				Vendor.OnTime += std::max(Counted(Move, Own), 0.0);
			}
		}
	}
} // namespace

// speed: a year of lines of the vendor is read whenever their contact is opened
void FPurchasePartner::ComputeOnTimeRate_Implementation()
{
	const FDomain Placed = FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "purchase"}} || FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "locked"}};
	for (const FPurchasePartner& Contact : *this)
	{
		FPunctuality Theirs;
		const FDomain Lines = Placed && FDomain{{.Field = "partner_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Contact.Id())}, {.Field = "order_id.date_order", .OperatorCode = ST_GT, .Value = Now().AddDays(-DaysJudged)}, {.Field = "qty_received", .OperatorCode = ST_NE, .Value = 0.0}, {.Field = "date_promised", .OperatorCode = ST_NE, .Value = FValue()}, {.Field = "product_id.type", .OperatorCode = ST_NE, .Value = "service"}};
		Env()["purchase.order.line"].ForEachBatch(Lines, LinesAtOnce, [&](const FRecordset& Some)
		{
			for (const FRecordset&& Line : Some)
			{
				Judge(Theirs, Line);
			}
		});
		Contact.OnTimeRate = Theirs.Ordered > 0 ? Theirs.OnTime / Theirs.Ordered * 100 : -1.0;
	}
}

// ---- what came, on the lines and on the order ----

void Purchase::CountReceived(const FRecordset& Lines)
{
	const FRecordset Read = Lines.Sudo();
	const FRecordset Orders = Read.Mapped("order_id");
	Orders.LockForChange();
	std::map<st_id, double> Received;
	for (const FRecordset&& Line : Read.Filtered(&Purchase::IsOfGoods)) // of a service somebody types it
	{
		Received[Line.Id()] = ReceivedIn(Line, Line.Related("uom_id"));
	}
	Stock::WriteEach(Read, "qty_received", Received);
	std::map<st_id, std::string> Statuses;
	for (const FRecordset&& Order : Orders)
	{
		Statuses[Order.Id()] = ReceiptStatusOf(Order).AsStr();
	}
	Stock::WriteEach(Orders, "receipt_status", Statuses);
}

FVals FPurchaseOrder::ActionViewPicking_Implementation()
{
	EnsureOne();
	const FRecordset Transfers = Related("picking_ids").Seen();
	FVals Answer = Env().Vals({{"type", "ir.actions.act_window"}, {"id", FValue(Env().Ref("purchase.action_purchase_receipts").Id())}, {"res_ids", FValue::Ids(Transfers)}});
	if (Transfers.Num() == 1)
	{
		Answer.Set("view_mode", "form");
		Answer.Set("res_id", FValue(Transfers.Id()));
	}
	return Answer;
}

// ---- Inventory's side ----

FRecordset FPurchaseMove::LinkOnCreate_Implementation(FSuper Super, FVals Vals)
{
	const FValue Returned = Vals.Get("origin_returned_move_id");
	if (!Vals.Has("purchase_line_id") && !Returned.IsNull())
	{
		// access: a number of the line only, of the move whose goods go back
		Vals.Set("purchase_line_id", Env().Sudo()["stock.move"].Browse({Returned.AsInt()}).Get("purchase_line_id"));
	}
	const FRecordset Made = Super(Vals);
	NoteExpected(Made.Sudo()); // access: the order is told that goods are expected, and nothing of it is shown
	return Made;
}

bool FPurchaseMove::LinkOnWrite_Implementation(FSuper Super, FVals Vals)
{
	const bool bDone = Super(Vals);
	if (!Vals.Get("corrected_move_id").IsNull()) // written by the correction alone, as the system
	{
		const FValue Line = Env().Sudo()["stock.move"].Browse({Vals.Get("corrected_move_id").AsInt()}).Get("purchase_line_id");
		Base::Write(*this, Env().Vals({{"purchase_line_id", Line}}));
		Purchase::CountReceived(LinesOf(*this));
	}
	return bDone;
}

bool FPurchaseMove::CountOnUnlink_Implementation(FSuper Super)
{
	CheckAccess(EPerm::Unlink); // before anything is read as the system: a hidden move is answered as one that is not there
	const FRecordset Lines = LinesOf(*this);
	const bool bDone = Super();
	Purchase::CountReceived(Lines);
	return bDone;
}

std::string FPurchaseMove::AlikeKey_Implementation(FSuper Super)
{
	const std::string Key(Super());
	return std::format("{},{},{},{}", Key, Get("purchase_line_id").AsInt(), Get("created_purchase_line_id").AsInt(), Get("replaces_counted").AsBool());
}

void FPurchaseMove::ActionDone_Implementation(FSuper Super, bool bCancelRest)
{
	Env().Atomic([&]
	{
		KeepOrdersOf(*this);
		const FAwaited Awaited = AwaitedBy(Sudo());
		const FRecordset Expecting = LinesOf(*this);
		Super(bCancelRest);
		OrderWhatWasAdded(*this);
		Purchase::CountReceived(LinesOf(*this));
		if (bCancelRest)
		{
			TellWhatIsMissing(Expecting, Awaited);
		}
	});
}

void FPurchaseMove::ActionCancel_Implementation(FSuper Super)
{
	Env().Atomic([&]
	{
		KeepOrdersOf(*this);
		Super();
		Purchase::CountReceived(LinesOf(*this));
	});
}

bool FPurchaseReturn::MarkExchange_Implementation(FSuper Super)
{
	bool bDone = false;
	Env().Atomic([&]
	{
		// access: read and marked as the system, once the step itself found that the user may make this exchange
		bDone = Super();
		std::map<st_id, double> Counting;
		for (const FRecordset&& Goods : Sudo().Mapped("line_ids"))
		{
			const FRecordset Move = Goods.Related("move_id");
			const double Quantity = InUnit(Goods.Get("quantity").AsFloat(), Goods.Related("uom_id"), Move.Related("product_id").Related("uom_id"));
			Counting[Move.Get("purchase_line_id").AsInt()] += Goods.Get("to_refund").AsBool() ? 0.0 : Quantity;
		}
		MarkReplacements(Sudo().Mapped("exchange_picking_id.move_ids").Filtered([](const FRecordset& Move)
		{ return !Move.Related("purchase_line_id").IsEmpty(); }),
		                 Counting);
	});
	return bDone;
}

void FPurchasePicking::ComputePurchaseId_Implementation()
{
	for (const FPurchasePicking& Transfer : *this)
	{
		const bool bOfOrder = Transfer.Get("origin_model").AsStr() == Purchase::OrderModel && !Transfer.Get("origin_id").IsNull();
		const FRecordset Orders = Env()["purchase.order"];
		Transfer.PurchaseId = bOfOrder ? Orders.Browse({Transfer.Get("origin_id").AsInt()}).Exists() : Orders.Browse({});
	}
}

FVals FPurchasePicking::ActionViewPurchase_Implementation()
{
	EnsureOne();
	return Env().Vals({{"type", "ir.actions.act_window"}, {"res_model", "purchase.order"}, {"view_mode", "form"}, {"res_id", Get("purchase_id")}});
}

FRecordset FPurchasePicking::LeaveUnassigned_Implementation(FSuper Super, FVals Vals)
{
	if (!Vals.Has("user_id") && Vals.Get("origin_model").AsStr() == Purchase::OrderModel)
	{
		Vals.Set("user_id", FValue());
	}
	return Super(Vals);
}

bool FPurchasePicking::ButtonValidate_Implementation(FSuper Super)
{
	bool bDone = false;
	Env().Atomic([&]
	{
		KeepOrdersOf(Sudo().Mapped("move_ids"));
		bDone = Super();
	});
	return bDone;
}

#undef LOCTEXT_NAMESPACE
