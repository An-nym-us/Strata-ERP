// What an order asks of Inventory: the needs its confirmed lines raise, the open deliveries that follow a changed quantity
// or address, their cancel, and how much of each line reached the customer.
//
// access: everything here reads and changes Inventory's records as the system. What reaches it are orders the user may
// write, asked before by the order's and the line's own hooks (SaleOrder.cpp, SaleLines.cpp): a salesperson without a role
// in Inventory delivers what they sold, and is given nothing of Inventory's but the figures on the order.
#include "SaleDelivery.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "sale/Sale.h"
#include "stock/StockMoves.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <stock/StockSteps.h>
#include <stock/StockTasks.h>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Sale"

namespace
{
	constexpr double QuantityStep = 0.0001; // what Stock::QuantityDigits keep

	std::string TextOf(const FRecordset& One, std::string_view Field)
	{
		return std::string(One.Get(Field).AsStr());
	}
	bool IsOpen(const FRecordset& Move)
	{
		const std::string State = TextOf(Move, "state");
		return State != "done" && State != "cancel";
	}
	bool StartsAtCustomer(const FRecordset& Move)
	{
		return Move.Related("location_id").Get("usage").AsStr() == "customer";
	}
	bool EndsAtCustomer(const FRecordset& Move)
	{
		return Move.Related("location_dest_id").Get("usage").AsStr() == "customer";
	}
	bool GoesToCustomer(const FRecordset& Move)
	{
		return EndsAtCustomer(Move) && !StartsAtCustomer(Move);
	}
	// Whether a move is a step on the way to the customer, the last one or one before it: in a warehouse with several steps
	// the next one is made when this one is done, so that of goods under way one open move alone says how much.
	bool IsMeantForCustomer(const FRecordset& Move)
	{
		const FRecordset Final = Move.Related("location_final_id"); // none where it ends with this move, as on its way back to the shelf
		return GoesToCustomer(Move) || (!StartsAtCustomer(Move) && !Final.IsEmpty() && Final.Get("usage").AsStr() == "customer");
	}
	// Whether a move is one its order counts, as Odoo has it: what goes out to the customer, and what comes back when the
	// return's maker said that the order follows. A return sent out again is a return too. What is sent in exchange for goods
	// whose return the order did not follow is not counted either. A correction makes moves that do not say it for
	// themselves: each counts as the move it corrects does.
	bool CountsForOrder(const FRecordset& Move)
	{
		const FRecordset Corrected = Move.Related("corrected_move_id");
		if (!Corrected.IsEmpty())
		{
			return CountsForOrder(Corrected);
		}
		if (!Move.Get("origin_returned_move_id").IsNull())
		{
			return Move.Get("to_refund").AsBool();
		}
		return !Move.Get("replaces_delivered").AsBool();
	}
	FRecordset UnitOf(const FRecordset& Line)
	{
		const FRecordset Unit = Line.Related("product_uom_id");
		return Unit.IsEmpty() ? Line.Related("product_id").Related("uom_id") : Unit;
	}
	double Convert(double Quantity, const FRecordset& From, const FRecordset& To)
	{
		return Cast<FUnitOfMeasure>(From).ComputeQuantity(Quantity, To, false);
	}

	// The open moves that bring a line's goods to its customer, the last one made first.
	std::vector<FRecordset> OpenDeliveriesOf(const FRecordset& Line)
	{
		std::vector<FRecordset> Open;
		for (const FRecordset&& Move : Line.Sudo().Related("move_ids"))
		{
			if (IsOpen(Move) && IsMeantForCustomer(Move) && CountsForOrder(Move))
			{
				Open.push_back(Move);
			}
		}
		// The first to be asked for less is what nobody has picked yet, and of those the newest.
		const auto IsUnderWay = [](const FRecordset& Move)
		{ return !Move.Related("move_orig_ids").IsEmpty(); };
		std::ranges::stable_sort(Open, [&](const FRecordset& One, const FRecordset& Other)
		{ return IsUnderWay(One) != IsUnderWay(Other) ? IsUnderWay(Other) : One.Id() > Other.Id(); });
		return Open;
	}

	// The open moves by which the customer of a line that asks for less than nothing brings goods, the last one made first.
	// A return made of a delivery is none of them: somebody asked for it by hand.
	FRecordset OpenTakeBacksOf(const FRecordset& Line)
	{
		return Line.Sudo().Related("move_ids").Filtered([](const FRecordset& Move)
		{ return IsOpen(Move) && StartsAtCustomer(Move) && !EndsAtCustomer(Move) && Move.Get("origin_returned_move_id").IsNull() && Move.Related("corrected_move_id").IsEmpty(); })
		    .Sorted([](const FRecordset& Move)
		{ return -Move.Id(); });
	}
	// Whether a move only takes goods that were picked for a customer back to their place in the warehouse.
	bool IsPutBack(const FRecordset& Move)
	{
		return !Move.Get("origin_returned_move_id").IsNull() && !IsMeantForCustomer(Move) && !StartsAtCustomer(Move);
	}
	// Writes how much an open move asks for, in its own unit. One that held goods holds them again, as many as it now asks for.
	void WriteDemand(const FRecordset& Move, double Quantity)
	{
		const bool bHeld = Move.Get("quantity").AsFloat() > 0;
		Base::Write(Move, Move.Env().Vals({{"product_uom_qty", FValue(RoundTo(Quantity, QuantityStep))}}));
		if (bHeld)
		{
			Move.Call(Stock::ReserveMoves);
		}
	}
	// Has an open move ask for less: goods picked for it already that it no longer takes are proposed back to stock at once.
	void LowerDemand(const FRecordset& Move, double Quantity)
	{
		WriteDemand(Move, Quantity);
		Move.Call(Stock::GiveBackSurplus);
	}
	bool AreTheSame(const FRecordset& Some, const FRecordset& Others)
	{
		return Some.Num() == Others.Num() && std::ranges::all_of(Some.Ids(), [&](st_id Id)
		{ return Others.Contains(Id); });
	}
	// A delivery, or the pick it begins with, that nobody has begun asks for so much more itself. Not one with steps before
	// it: the rules make a pick for the difference.
	bool RaiseOpenDelivery(const FRecordset& Line, double More)
	{
		const std::vector<FRecordset> Open = OpenDeliveriesOf(Line);
		const auto Found = std::ranges::find_if(Open, [&](const FRecordset& Move)
		{ return TextOf(Move, "procure_method") == "make_to_stock" && Move.Related("move_orig_ids").IsEmpty() && !Move.Get("picked").AsBool() && AreTheSame(Move.Related("route_ids"), Line.Related("route_ids")); });
		if (Found == Open.end())
		{
			return false;
		}
		WriteDemand(*Found, Found->Get("product_uom_qty").AsFloat() + Convert(More, UnitOf(Line), Found->Related("uom_id")));
		return true;
	}
	// An order without a warehouse delivers from its company's first one: it had nothing to deliver before, or was made when
	// there was none.
	void GiveWarehouse(const FRecordset& Order)
	{
		if (!Order.Get("warehouse_id").IsNull())
		{
			return;
		}
		const FRecordset Company = Order.Related("company_id");
		const FRecordset Warehouse = Sale::FirstWarehouseOf(Company);
		if (Warehouse.IsEmpty())
		{
			throw FError(FLocText::Format(LOCTEXT("NoWarehouse", "Order {0} has goods to deliver, and {1} has no warehouse yet: make one in Inventory first."), TextOf(Order, "name"), TextOf(Company, "name")));
		}
		Base::Write(Order, Order.Env().Vals({{"warehouse_id", FValue::Ref(Warehouse.Id())}}));
	}
	// When a line's goods leave: as many days before the customer expects them as the order's company keeps in hand.
	FDatetimeValue DayPlanned(const FRecordset& Line)
	{
		const FContextScope OfCompany = Line.Env().WithCompany(Line.Related("order_id").Related("company_id"));
		return Sale::DayOfDelivery(Line).AddDays(-Line.Env().Setting("security_lead").AsFloat());
	}
	// The place that stands for every customer. Looked up in the database: once for all lines.
	FValue AtCustomers(const FEnv& System)
	{
		return FValue::Ref(System.Ref("stock.stock_location_customers").Id());
	}
	// What a line asks for, needed at its customer: the rules of the warehouse, the product and its category say from where
	// it comes and by which steps.
	// speed: the rules are searched for each line with a route of its own
	FVals NeedOf(const FRecordset& Line, double Quantity, const FValue& Customers)
	{
		const FEnv System = Line.Env();
		const FRecordset Order = Line.Related("order_id");
		const FValue Address = Order.Get("partner_shipping_id");
		const FRecordset Own = Line.Related("product_id").Related("uom_id"); // as Odoo: the warehouse counts in the product's unit
		return System.Vals({{"product_id", Line.Get("product_id")}, {"uom_id", FValue::Ref(Own.Id())}, {"product_uom_qty", FValue(RoundTo(Convert(Quantity, UnitOf(Line), Own), QuantityStep))}, {"location_id", Customers}, {"location_dest_id", Customers}, {"date", FValue(DayPlanned(Line))}, {"date_deadline", FValue(Sale::DayOfDelivery(Line))}, {"partner_id", Address.IsNull() ? Order.Get("partner_id") : Address}, {"warehouse_id", FValue::Ref(Sale::WarehouseByRoutes(Line, Order.Related("warehouse_id")).Id())}, {"route_ids", FValue::Ids(Line.Related("route_ids"))}, {"company_id", Order.Get("company_id")}, {"origin", Order.Get("name")}, {"origin_model", "sale.order"}, {"origin_id", FValue(Order.Id())}, {"sale_line_id", FValue::Ref(Line.Id())}});
	}

	// The customer brings `Quantity` of a line's goods, as Odoo turns a negative need around: by the operation its warehouse
	// takes deliveries back with, to where that one receives. Of an open one that nobody has begun, so much more.
	void TakeBack(const FRecordset& Line, double Quantity)
	{
		const FRecordset Open = OpenTakeBacksOf(Line).Filtered([](const FRecordset& Move)
		{ return !Move.Get("picked").AsBool(); });
		if (!Open.IsEmpty())
		{
			WriteDemand(Open[0], Open[0].Get("product_uom_qty").AsFloat() + Convert(Quantity, UnitOf(Line), Open[0].Related("uom_id")));
			Open[0].Call(Stock::ReserveMoves); // more of it is to come: whoever validates receives all of it
			return;
		}
		GiveWarehouse(Line.Related("order_id"));
		const FRecordset Warehouse = Sale::WarehouseByRoutes(Line, Line.Related("order_id").Related("warehouse_id"));
		const FRecordset Back = Warehouse.Related("out_type_id").Related("return_picking_type_id");
		const FRecordset Type = Back.IsEmpty() ? Warehouse.Related("in_type_id") : Back;
		const FRecordset Stock = Warehouse.Related("lot_stock_id");
		const FRecordset Usual = Type.Related("default_location_dest_id");
		const FRecordset To = Type.Get("code").AsStr() == "incoming" && !Usual.IsEmpty() ? Usual : Stock;
		FVals Values = NeedOf(Line, Quantity, AtCustomers(Line.Env()));
		Values.Set("location_dest_id", FValue::Ref(To.Id()));
		Values.Set("location_final_id", FValue::Ref(To.Get("warehouse_id").AsInt() == Warehouse.Id() ? Stock.Id() : To.Id()));
		Values.Set("picking_type_id", FValue::Ref(Type.Id()));
		Values.Set("to_refund", FValue(true));
		Values.Set("route_ids", FValue::Ids(Line.Related("route_ids").Browse({})));
		Base::Create(Line.Env()["stock.move"], Values).Call(Stock::ConfirmMoves);
	}
	// So much less is brought by the customer, as far as it is open. Gives how much that was.
	double TakeBackLess(const FRecordset& Line, double Less)
	{
		double Left = Less;
		for (const FRecordset&& Move : OpenTakeBacksOf(Line))
		{
			const double Asked = Convert(Move.Get("product_uom_qty").AsFloat(), Move.Related("uom_id"), UnitOf(Line));
			const double Taken = std::min(Left, Asked);
			if (Taken <= Sale::LeastOf(Line))
			{
				continue;
			}
			Left -= Taken;
			if (Asked - Taken <= Sale::LeastOf(Line))
			{
				Move.Call(Stock::CancelMoves);
			}
			else
			{
				WriteDemand(Move, Convert(Asked - Taken, UnitOf(Line), Move.Related("uom_id")));
			}
		}
		return Less - Left;
	}

	// The open steps before a move bring so much less, in the product's unit: those of the same order alone. What is done
	// already stays where it was brought, and Inventory proposes it back to stock (LowerDemand).
	void LowerStepsBefore(const FRecordset& Move, double Less)
	{
		for (const FRecordset&& Before : Move.Related("move_orig_ids"))
		{
			const bool bOwn = TextOf(Before, "origin_model") == TextOf(Move, "origin_model") && Before.Get("origin_id").AsInt() == Move.Get("origin_id").AsInt();
			const double Asked = Before.Get("product_qty").AsFloat();
			const double Taken = bOwn && IsOpen(Before) ? std::min(Asked, Less) : 0.0;
			if (Taken < QuantityStep)
			{
				continue;
			}
			LowerStepsBefore(Before, Taken);
			if (Asked - Taken < QuantityStep)
			{
				Before.Call(Stock::CancelMoves);
			}
			else
			{
				LowerDemand(Before, Convert(Asked - Taken, Before.Related("product_id").Related("uom_id"), Before.Related("uom_id")));
			}
			Less -= Taken;
		}
	}
	// What transfers are to be told, and whom: whoever answers for the product, as in Odoo.
	class FTransferNews
	{
	public:
		void Add(const FRecordset& Move, const FRecordset& Line, double Quantity)
		{
			const FRecordset Transfer = Move.Related("picking_id");
			if (!Transfer.IsEmpty())
			{
				std::string& Text = Texts[{Transfer.Id(), Line.Related("product_id").Related("responsible_id").Id()}];
				Text += (Text.empty() ? "" : "\n") + Sale::InWords(Line, Quantity);
			}
		}
		// Those cancelled along with it are told nothing: there is nothing left to do about them.
		void Tell(const FEnv& System, const std::string& Summary) const
		{
			for (const auto& [Whom, Text] : Texts)
			{
				const FRecordset Transfer = System["stock.picking"].Browse({Whom.first});
				if (TextOf(Transfer, "state") != "cancel")
				{
					Stock::TellAbout(Transfer, System["res.users"].Browse(Whom.second == 0 ? std::vector<st_id>{} : std::vector<st_id>{Whom.second}), Summary, Text);
				}
			}
		}

	private:
		std::map<std::pair<st_id, st_id>, std::string> Texts;
	};
} // namespace

namespace
{
	thread_local int PlainWritings = 0;
} // namespace

Sale::FPlainWriting::FPlainWriting() noexcept
{
	++PlainWritings;
}

Sale::FPlainWriting::~FPlainWriting()
{
	--PlainWritings;
}

bool Sale::FPlainWriting::IsOn() noexcept
{
	return PlainWritings > 0;
}

double Sale::LeastOf(const FRecordset& Line)
{
	const FRecordset Unit = Line.Sudo().Related("product_id").Related("uom_id");
	return Unit.IsEmpty() ? QuantityStep / 2 : std::max(Convert(Unit.Get("rounding").AsFloat() / 2, Unit, UnitOf(Line.Sudo())), QuantityStep / 2);
}

bool Sale::IsOfGoods(const FRecordset& Line)
{
	const FRecordset Product = Line.Sudo().Related("product_id");
	return !Product.IsEmpty() && Product.Get("type").AsStr() == "consu";
}

double Sale::QuantityMoved(const FRecordset& Line, bool bWithOpen)
{
	const FRecordset Own = Line.Sudo();
	double Moved = 0;
	for (const FRecordset&& Move : Own.Related("move_ids"))
	{
		const std::string MoveState = TextOf(Move, "state");
		if (MoveState == "cancel" || (MoveState != "done" && !bWithOpen) || !CountsForOrder(Move))
		{
			continue;
		}
		const double Quantity = Convert(Move.Get(MoveState == "done" ? "quantity" : "product_uom_qty").AsFloat(), Move.Related("uom_id"), UnitOf(Own));
		if (MoveState == "done" ? GoesToCustomer(Move) : IsMeantForCustomer(Move))
		{
			Moved += Quantity;
		}
		else if (StartsAtCustomer(Move) && !EndsAtCustomer(Move))
		{
			Moved -= Quantity;
		}
	}
	return RoundTo(Moved, QuantityStep);
}

bool Sale::HaveMoves(const FRecordset& Lines)
{
	return !Base::Search(Lines.Env().Sudo()["stock.move"], FDomain{{.Field = "sale_line_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Lines)}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}}.Limit(1)).IsEmpty();
}

bool Sale::HaveTransfers(const FRecordset& Order)
{
	return !Base::Search(Order.Env().Sudo()["stock.picking"], FDomain{{.Field = "sale_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Order.Id())}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}}.Limit(1)).IsEmpty();
}

FRecordset Sale::FirstWarehouseOf(const FRecordset& Company)
{
	return Base::Search(Company.Env()["stock.warehouse"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Company.Id())}}.Limit(1));
}

FRecordset Sale::WarehouseByRoutes(const FRecordset& Line, const FRecordset& Usual)
{
	const FRecordset Routes = Line.Related("route_ids");
	if (Routes.IsEmpty() || Usual.IsEmpty())
	{
		return Usual;
	}
	// access: how goods are brought is the company's configuration, read as the system; a warehouse of another company is none
	const FEnv System = Line.Env().Sudo();
	const FRecordset Rules = Base::Search(System["stock.rule"], FDomain{{.Field = "route_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Routes)}, {.Field = "location_dest_id", .OperatorCode = ST_EQ, .Value = AtCustomers(System)}, {.Field = "action", .OperatorCode = ST_NE, .Value = "push"}}.OrderBy("sequence, id")).Sorted([](const FRecordset& Rule)
	{ return std::make_pair(Rule.Related("route_id").Get("sequence").AsInt(), Rule.Related("route_id").Id()); });
	st_id Other = Usual.Id();
	for (const FRecordset&& Rule : Rules)
	{
		const FRecordset From = Rule.Related("location_src_id").Related("warehouse_id");
		if (From.IsEmpty() || From.Id() == Usual.Id())
		{
			return Usual;
		}
		if (Other == Usual.Id() && From.Get("company_id").AsInt() == Usual.Sudo().Get("company_id").AsInt())
		{
			Other = From.Id();
		}
	}
	return Usual.Browse({Other});
}

FRecordset Sale::WarehouseFor(const FRecordset& Company, st_id Salesperson)
{
	if (Salesperson == 0)
	{
		return FirstWarehouseOf(Company);
	}
	// access: as the system, as who works where is Inventory's to read; what is found is given on only where the user may see it
	const FRecordset Row = Base::Search(Company.Env().Sudo()["stock.user.warehouse"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Salesperson)}, {.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Company.Id())}}.Limit(1));
	const FRecordset Own = Company.Env()["stock.warehouse"].Browse(Row.Related("warehouse_id").Ids()).Seen();
	return !Own.IsEmpty() && Own.Get("active").AsBool() && Own.Related("company_id").Id() == Company.Id() ? Own : FirstWarehouseOf(Company);
}

std::string Sale::InWords(const FRecordset& Line, double Quantity)
{
	return FLocText::Format(LOCTEXT("QuantityOfProduct", "{0} {1} of {2}"), Quantity, TextOf(UnitOf(Line.Sudo()), "name"), TextOf(Line.Sudo().Related("product_id"), "name"));
}

void Sale::KeepWithDeliveries(const FRecordset& Orders)
{
	const FRecordset System = Orders.Sudo();
	Base::Search(System.Env()["stock.picking"], (FDomain{{.Field = "sale_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Orders)}, {.Field = "state", .OperatorCode = ST_NE, .Value = "done"}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}}).OrderBy("id")).LockForChange();
	System.LockForChange();
}

void Sale::AskForMore(const FRecordset& Lines)
{
	std::vector<FVals> Needs;
	const FValue Customers = AtCustomers(Lines.Env().Sudo());
	for (const FRecordset&& Line : Lines.Sudo())
	{
		double Missing = IsOfGoods(Line) ? Line.Get(Sale::QtyOrdered) - QuantityMoved(Line, true) : 0.0;
		Missing -= Missing > LeastOf(Line) ? TakeBackLess(Line, Missing) : 0.0; // what is no longer taken back needs no delivery
		if (Missing > LeastOf(Line) && !RaiseOpenDelivery(Line, Missing))
		{
			GiveWarehouse(Line.Related("order_id"));
			Needs.push_back(NeedOf(Line, Missing, Customers));
		}
	}
	if (!Needs.empty())
	{
		std::ranges::stable_sort(Needs, [](const FVals& One, const FVals& Other) // a transfer is planned for the first of them
		{ return One.Get("date").AsDatetime().Micros < Other.Get("date").AsDatetime().Micros; });
		Lines.Env().Sudo()["stock.move"].CreateMany(Needs).Call(Stock::FulfilNeeds);
	}
}

void Sale::AskForLess(const FRecordset& Lines, bool bConfirming)
{
	for (const FRecordset&& Line : Lines.Sudo())
	{
		double Less = QuantityMoved(Line, true) - Line.Get(Sale::QtyOrdered);
		FTransferNews News;
		for (const FRecordset& Move : OpenDeliveriesOf(Line))
		{
			if (Less <= LeastOf(Line))
			{
				break;
			}
			const FRecordset Unit = Move.Related("uom_id");
			const double Asked = Convert(Move.Get("product_uom_qty").AsFloat(), Unit, UnitOf(Line));
			if (Asked - Less <= LeastOf(Line))
			{
				News.Add(Move, Line, Asked);
				Move.Call(Stock::CancelMoves); // and the steps before it, as far as they are for it alone
				Less -= Asked;
				continue;
			}
			LowerStepsBefore(Move, Convert(Less, UnitOf(Line), Line.Related("product_id").Related("uom_id")));
			LowerDemand(Move, Convert(Asked - Less, UnitOf(Line), Unit));
			News.Add(Move, Line, Less);
			Less = 0;
		}
		if (Less > LeastOf(Line) && (bConfirming || Line.Get(Sale::QtyOrdered) < 0) && IsOfGoods(Line))
		{
			TakeBack(Line, Less);
		}
		News.Tell(Line.Env(), FLocText::Format(LOCTEXT("AsksForLess", "{0} asks for less now"), TextOf(Line.Related("order_id"), "name")));
	}
}

void Sale::CancelDeliveries(const FRecordset& Orders)
{
	for (const FRecordset&& Order : Orders)
	{
		std::string Delivered;
		FTransferNews News;
		const FRecordset Open = Order.Sudo().Related("picking_ids").Mapped("move_ids").Filtered([](const FRecordset& Move)
		{ return IsOpen(Move) && !IsPutBack(Move); });
		for (const FRecordset&& Line : Order.Sudo().Related("line_ids"))
		{
			if (const double Moved = QuantityMoved(Line, false); std::abs(Moved) > LeastOf(Line))
			{
				Delivered += (Delivered.empty() ? "" : ", ") + InWords(Line, Moved);
			}
			for (const FRecordset&& Move : Line.Related("move_ids"))
			{
				if (TextOf(Move, "state") == "done" && IsMeantForCustomer(Move) && CountsForOrder(Move))
				{
					News.Add(Move, Line, Convert(Move.Get("quantity").AsFloat(), Move.Related("uom_id"), UnitOf(Line)));
				}
			}
		}
		Open.Call(Stock::CancelMoves);
		News.Tell(Order.Env().Sudo(), FLocText::Format(LOCTEXT("OrderCancelled", "{0} was cancelled after this was done"), TextOf(Order, "name")));
		if (!Delivered.empty())
		{
			Stock::PostNote(Order, FLocText::Format(LOCTEXT("CancelledAfter", "Delivered before the order was cancelled: {0}."), Delivered));
		}
	}
}

void Sale::FollowAddress(const FRecordset& Orders)
{
	for (const FRecordset&& Order : Orders.Sudo())
	{
		const FVals To = Order.Env().Vals({{"partner_id", Order.Get(Order.Get("partner_shipping_id").IsNull() ? "partner_id" : "partner_shipping_id")}});
		const FRecordset Going = Order.Related("picking_ids").Mapped("move_ids").Filtered([](const FRecordset& Move)
		{ return IsOpen(Move); });
		Base::Write(Going, To);
		Base::Write(Going.Mapped("picking_id"), To);
	}
}

FDatetimeValue Sale::DayOfDelivery(const FRecordset& Line)
{
	const FValue Promised = Line.Related("order_id").Get("commitment_date");
	return Promised.IsNull() ? DayExpected(Line) : Promised.AsDatetime();
}

FDatetimeValue Sale::DayExpected(const FRecordset& Line)
{
	const FValue Confirmed = Line.Related("order_id").Get("date_confirmed");
	return (Confirmed.IsNull() ? Now() : Confirmed.AsDatetime()).AddDays(static_cast<double>(Line.Get(CustomerLead)));
}

void Sale::FollowLeadTime(const FRecordset& Lines)
{
	for (const FRecordset&& Line : Lines.Sudo())
	{
		const FValue Day(DayOfDelivery(Line));
		for (const FRecordset& Move : OpenDeliveriesOf(Line))
		{
			// As Odoo: the day it is promised for, not the one the warehouse planned. Inventory has the steps before it follow.
			Base::Write(Move, Move.Env().Vals({{"date_deadline", Day}}));
		}
	}
}

void Sale::SellWhatWasAdded(const FRecordset& Moves)
{
	for (const FRecordset&& Move : Moves.Sudo())
	{
		const FRecordset Transfer = Move.Related("picking_id").IsEmpty() ? Move.Related("correction_id").Related("picking_id") : Move.Related("picking_id");
		const FRecordset Order = Transfer.Related("sale_id");
		if (Order.IsEmpty() || !Move.Related("sale_line_id").IsEmpty() || TextOf(Move, "state") != "done" || (!GoesToCustomer(Move) && (!StartsAtCustomer(Move) || EndsAtCustomer(Move))))
		{
			continue;
		}
		const FEnv System = Move.Env();
		const FRecordset Same = Order.Related("line_ids").Filtered([&](const FRecordset& One)
		{ return One.Get("product_id").AsInt() == Move.Get("product_id").AsInt(); });
		const FRecordset Line = !Same.IsEmpty() ? Same[0] : Base::Create(System["sale.order.line"], System.Vals({{"order_id", FValue::Ref(Order.Id())}, {"product_id", Move.Get("product_id")}, {"product_uom_id", Move.Get("uom_id")}, {"product_uom_qty", 0.0}, {"price", 0.0}}));
		Base::Write(Move, System.Vals({{"sale_line_id", FValue::Ref(Line.Id())}}));
	}
}

namespace
{
	// How far the deliveries of each of these orders are, read from the database: another may just have finished one.
	std::map<st_id, std::string> DeliveryStatusesOf(const FRecordset& Orders)
	{
		const FEnv System = Orders.Env();
		const std::vector<st_id> Ids = Orders.Ids();
		const FDomain Theirs = {{.Field = "sale_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Ids)}};
		std::set<st_id> WithTransfers;
		std::set<st_id> Begun;
		std::set<st_id> Open;
		std::set<st_id> Delivered;
		for (const std::vector<FValue>& Row : System["stock.picking"].ReadGroup(Theirs, {"sale_id", "state"}, {"__count"}))
		{
			(Row.at(1).AsStr() == "done" ? Begun : WithTransfers).insert(Row.front().AsInt());
		}
		for (const FRecordset&& Transfer : Base::Search(System["stock.picking"], Theirs && FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "done"}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}}))
		{
			if (!Transfer.Related("move_ids").Filtered([](const FRecordset& Move)
			{ return IsOpen(Move) && !IsPutBack(Move); })
			         .IsEmpty())
			{
				Open.insert(Transfer.Get("sale_id").AsInt());
			}
		}
		const FDomain Goods = {{.Field = "order_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Ids)}, {.Field = "product_id.type", .OperatorCode = ST_EQ, .Value = "consu"}};
		for (const std::vector<FValue>& Row : System["sale.order.line"].ReadGroup(Goods && (FDomain{{.Field = Sale::QtyDelivered.Text, .OperatorCode = ST_GT, .Value = 0.0}} || FDomain{{.Field = Sale::QtyDelivered.Text, .OperatorCode = ST_LT, .Value = 0.0}}), {"order_id"}, {"__count"}))
		{
			Delivered.insert(Row.front().AsInt());
		}
		std::map<st_id, std::string> Found; // "" for none
		for (const st_id Id : Ids)
		{
			const bool bOpen = Open.contains(Id);
			if (Delivered.contains(Id))
			{
				Found[Id] = bOpen ? "partial" : "full";
			}
			else if (bOpen)
			{
				Found[Id] = Begun.contains(Id) ? "started" : "pending";
			}
			else
			{
				Found[Id] = !Begun.contains(Id) && WithTransfers.contains(Id) ? "cancelled" : "";
			}
		}
		return Found;
	}
} // namespace

void Sale::TellDeliveryStatus(const FRecordset& Orders)
{
	const FRecordset All = Orders.Sudo();
	if (All.IsEmpty())
	{
		return; // most moves are for no order
	}
	All.LockForChange();
	std::map<st_id, std::string> Changed;
	for (const auto& [Id, Status] : DeliveryStatusesOf(All))
	{
		if (All.Browse({Id}).Get(DeliveryStatus) != Status)
		{
			Changed[Id] = Status;
		}
	}
	Stock::WriteEach(All, DeliveryStatus.Text, Changed);
}

void Sale::CountDelivered(const FRecordset& Moves)
{
	const FRecordset Lines = Moves.Sudo().Mapped("sale_line_id");
	const FRecordset Orders = Lines.Mapped("order_id");
	Orders.LockForChange();
	std::map<st_id, double> Moved;
	for (const FRecordset&& Line : Lines)
	{
		Moved[Line.Id()] = QuantityMoved(Line, false);
	}
	Stock::WriteEach(Lines, Sale::QtyDelivered.Text, Moved);
	TellDeliveryStatus(Orders);
}

std::string FSaleMove::AlikeKey_Implementation(FSuper Super)
{
	const std::string Key(Super());
	return std::format("{},{},{}", Key, Get("sale_line_id").AsInt(), Get("replaces_delivered").AsBool());
}

FVals FSaleMove::CarryLineOn_Implementation(FSuper Super, FVals Values)
{
	FVals Next = Super(Values);
	for (const std::string_view Field : {"sale_line_id", "replaces_delivered"})
	{
		Next.Set(Field, Get(Field));
	}
	return Next;
}

void FSaleMove::TellWhatIsNotSent_Implementation(FSuper Super, bool bCancelRest)
{
	const FRecordset Lines = Sudo().Mapped("sale_line_id"); // access: only counted for
	std::map<st_id, double> Expected;
	if (bCancelRest)
	{
		for (const FRecordset&& Line : Lines)
		{
			Expected[Line.Id()] = Sale::QuantityMoved(Line, true);
		}
	}
	Super(bCancelRest);
	std::map<st_id, std::string> Missing; // by order
	for (const auto& [Id, Before] : Expected)
	{
		const FRecordset Line = Lines.Browse({Id});
		if (const double Less = Before - Sale::QuantityMoved(Line, true); Less > Sale::LeastOf(Line))
		{
			std::string& Text = Missing[Line.Related("order_id").Id()];
			Text += (Text.empty() ? "" : "\n") + Sale::InWords(Line, Less);
		}
	}
	for (const auto& [Id, Text] : Missing)
	{
		const FRecordset Order = Env().Sudo()["sale.order"].Browse({Id});
		Stock::TellAbout(Order, Order.Related("user_id"), LOCTEXT("SentShort", "Less was sent than ordered: the rest is not sent any more").ToString(), Text);
	}
}

void FSaleMove::TellOrder_Implementation(FSuper Super)
{
	Super();
	Sale::SellWhatWasAdded(*this);
	Sale::CountDelivered(*this);
}

namespace
{
	// The order line of goods an earlier correction added to the same transfer: no move of the transfer's own is theirs.
	FValue LineOfAddedBefore(const FRecordset& Move, st_id Correction)
	{
		const FEnv System = Move.Env().Sudo();
		const FValue Transfer = System["stock.correction"].Browse({Correction}).Get("picking_id");
		const FRecordset Added = Base::Search(System["stock.move"], FDomain{{.Field = "correction_id.picking_id", .OperatorCode = ST_EQ, .Value = Transfer}, {.Field = "corrected_move_id", .OperatorCode = ST_EQ, .Value = FValue()}, {.Field = "product_id", .OperatorCode = ST_EQ, .Value = Move.Sudo().Get("product_id")}, {.Field = "sale_line_id", .OperatorCode = ST_NE, .Value = FValue()}}.Limit(1));
		return Added.IsEmpty() ? FValue() : Added.Get("sale_line_id");
	}
} // namespace

bool FSaleMove::TakeLineOfCorrected_Implementation(FSuper Super, FVals Vals)
{
	if (!Vals.Has("correction_id") || Vals.Get("correction_id").IsNull())
	{
		return Super(Vals);
	}
	const FValue Corrected = Vals.Get("corrected_move_id");
	Vals.Set("sale_line_id", Corrected.IsNull() ? LineOfAddedBefore(*this, Vals.Get("correction_id").AsInt()) : Env().Sudo()["stock.move"].Browse({Corrected.AsInt()}).Get("sale_line_id"));
	const bool bDone = Super(Vals);
	Sale::CountDelivered(*this);
	return bDone;
}

void FSalePicking::ComputeSaleId_Implementation()
{
	for (const FSalePicking& Transfer : *this)
	{
		const bool bOfOrder = Transfer.Get("origin_model").AsStr() == "sale.order";
		Transfer.SaleId = Env()["sale.order"].Browse({bOfOrder ? Transfer.Get("origin_id").AsInt() : 0}).Exists();
	}
}

namespace
{
	// Takes so much, in the product's own unit, out of an open move into one of its own beside it, with the same moves before.
	// The order counts what that one brings.
	void PutApart(const FRecordset& Move, double Quantity)
	{
		const FRecordset Own = Move.Related("product_id").Related("uom_id");
		const auto InMoveUnit = [&](double Amount)
		{ return RoundTo(Convert(Amount, Own, Move.Related("uom_id")), QuantityStep); };
		const double Rest = Move.Get("product_qty").AsFloat() - Quantity;
		const FRecordset Part = Base::Copy(Move, Move.Env().Vals({{"product_uom_qty", FValue(InMoveUnit(Quantity))}, {"replaces_delivered", false}, {"procure_method", Move.Get("procure_method")}, {"price_unit", Move.Get("price_unit")}, {"date_deadline", Move.Get("date_deadline")}}));
		Base::Write(Part, Move.Env().Vals({{"move_orig_ids", FValue::Ids(Move.Related("move_orig_ids"))}, {"state", "confirmed"}}));
		WriteDemand(Move, InMoveUnit(Rest));
		Part.Call(Stock::ReserveMoves);
	}
	// Marks of the moves sent in exchange those that bring what still counts as delivered: so much for each order line, in
	// the product's own unit. A move that brings both is parted.
	void MarkReplacements(const FRecordset& Moves, std::map<st_id, double> Counting)
	{
		for (const FRecordset&& Move : Moves)
		{
			double& Left = Counting[Move.Get("sale_line_id").AsInt()];
			const double Asked = Move.Get("product_qty").AsFloat();
			const double Replaces = std::min(Left, Asked);
			const bool bReplaces = Replaces > QuantityStep / 2;
			Left -= Replaces;
			if (bReplaces && Asked - Replaces > QuantityStep / 2)
			{
				PutApart(Move, Asked - Replaces);
			}
			Base::Write(Move, Move.Env().Vals({{"replaces_delivered", bReplaces}})); // what it is a copy of may have been marked
		}
	}
} // namespace

bool FSaleReturn::MarkExchange_Implementation(FSuper Super)
{
	bool bDone = false;
	Env().Atomic([&]
	{
		// access: read and marked as the system, once the step itself found that the user may make this exchange
		const FRecordset Lines = Sudo().Mapped("line_ids.move_id.sale_line_id");
		const FRecordset Before = Lines.Mapped("move_ids");
		bDone = Super();
		std::map<st_id, double> Counting;
		for (const FRecordset&& Goods : Sudo().Mapped("line_ids"))
		{
			const FRecordset Move = Goods.Related("move_id");
			Counting[Move.Get("sale_line_id").AsInt()] += Goods.Get("to_refund").AsBool() ? 0.0 : Convert(Goods.Get("quantity").AsFloat(), Goods.Related("uom_id"), Move.Related("product_id").Related("uom_id"));
		}
		const FRecordset Now = Base::Search(Lines.Env()["stock.move"], FDomain{{.Field = "sale_line_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Lines)}, {.Field = "origin_returned_move_id", .OperatorCode = ST_EQ, .Value = FValue()}}.OrderBy("id"));
		MarkReplacements(Now - Before, std::move(Counting));
	});
	return bDone;
}

FRecordset FSalePicking::LeaveToWhoeverTakesIt_Implementation(FSuper Super, FVals Vals)
{
	if (Vals.Has("origin_model") && Vals.Get("origin_model").AsStr() == "sale.order")
	{
		if (!Vals.Has("user_id"))
		{
			Vals.Set("user_id", FValue());
		}
		if (!Vals.Has("move_type"))
		{
			// access: how the order is to be shipped, for a transfer that says already whose it is
			const FRecordset Order = Env().Sudo()["sale.order"].Browse({Vals.Get("origin_id").AsInt()}).Exists();
			Vals.Set("move_type", Order.IsEmpty() ? FValue("direct") : Order.Get("picking_policy"));
		}
	}
	return Super(Vals);
}

bool FSalePicking::TellOrderOnWrite_Implementation(FSuper Super, FVals Vals)
{
	const bool bDone = Super(Vals);
	if (Vals.Has("state"))
	{
		Sale::TellDeliveryStatus(Sudo().Mapped("sale_id"));
	}
	return bDone;
}

FVals FSalePicking::ActionViewSale_Implementation()
{
	EnsureOne();
	return Env().Vals({{"type", "ir.actions.act_window"}, {"res_model", "sale.order"}, {"view_mode", "form"}, {"res_id", Get("sale_id")}});
}

#undef LOCTEXT_NAMESPACE
