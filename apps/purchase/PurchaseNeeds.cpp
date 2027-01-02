// What somebody needs and a rule says to buy: put on the draft order for the product's vendor, and handed to who waits for
// it once the order's receipt brings it.
//
// The rule is one of Inventory's, from the vendors to the warehouse's stock, so Inventory's own search for a rule finds it
// (StockRules.cpp in apps/stock). A need it answers would become a receipt nobody ordered; here it becomes a line of an
// order before that, or, when the need was raised inside a chain, right after.
#include "PurchaseNeeds.h"
#include "purchase/Purchase.h"
#include "purchase/PurchaseStock.h"
#include "stock/StockMoves.h"
#include "stock/StockReplenish.h"

#include "PurchasePrices.h"

#include "Strata/Base.h"
#include "Strata/Model.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <format>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <stock/Stock.h>
#include <stock/StockTasks.h>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Purchase"

namespace
{
	constexpr int64_t MicrosPerDay = 86400000000;

	// Whether a move is a need to be bought: its rule buys, and no order brings it yet.
	bool IsToBuy(const FRecordset& Move)
	{
		const FRecordset Rule = Move.Related("rule_id");
		return !Rule.IsEmpty() && Rule.Get("action").AsStr() == "buy" && Move.Related("purchase_line_id").IsEmpty();
	}

	// Until when the vendor is to be asked, for the goods to be here when they are needed.
	FDatetimeValue DeadlineOf(const Purchase::FNeed& Need, const FRecordset& Price)
	{
		return Need.By.AddDays(-Price.Get("delay").AsFloat());
	}
	// When goods needed then are asked for of a vendor, and the days on which orders they join are expected: how a vendor's
	// needs are put together (Odoo's group_rfq). In days of UTC, as Odoo has it; a week begins on Sunday.
	struct FArrival
	{
		FDatetimeValue Day{};
		FDatetimeValue From{}, Before{}; // the same: any day
	};
	FArrival ArrivalFor(const FRecordset& Vendor, const FDatetimeValue& By)
	{
		const std::string Together(Vendor.Get("group_rfq").AsStr());
		if (Together != "day" && Together != "week")
		{
			return {.Day = By, .From = {}, .Before = {}};
		}
		const FDatetimeValue Midnight{By.Micros - (By.Micros % MicrosPerDay)};
		const std::string Asked(Vendor.Get("group_on").AsStr());
		if (Together == "day")
		{
			return {.Day = By, .From = Midnight, .Before = Midnight.AddDays(1)};
		}
		const int Weekday = NumberAs<int>(std::chrono::weekday(std::chrono::sys_days(FDays(NumberAs<int>(By.Micros / MicrosPerDay)))).c_encoding());
		if (Asked.empty() || Asked == "default")
		{
			return {.Day = By, .From = Midnight.AddDays(-Weekday), .Before = Midnight.AddDays(7.0 - Weekday)};
		}
		int Wanted = 0;
		ReadNumber(Asked, Wanted); // Monday 1 to Sunday 7
		const int Later = (Wanted - Weekday + 7) % 7;
		return {.Day = By.AddDays(Later), .From = Midnight.AddDays(Later), .Before = Midnight.AddDays(Later + 1.0)};
	}
	// What asks for these moves' goods: a sales order, a transfer made by hand: nobody.
	std::set<std::pair<std::string, int64_t>> SourcesOf(const FRecordset& Moves)
	{
		std::set<std::pair<std::string, int64_t>> Sources;
		for (const FRecordset&& Move : Moves)
		{
			if (!Move.Get("origin_id").IsNull())
			{
				Sources.emplace(std::string(Move.Get("origin_model").AsStr()), Move.Get("origin_id").AsInt());
			}
		}
		return Sources;
	}
	// The first of the draft orders that this need may join. Where the vendor's needs are put together "On Order", what a
	// sale waits for goes with that sale alone, and the rest goes together.
	FRecordset JoinedBy(const FRecordset& Drafts, const Purchase::FNeed& Need, const FRecordset& Vendor)
	{
		const std::string Together(Vendor.Get("group_rfq").AsStr());
		if (Drafts.IsEmpty() || (!Together.empty() && Together != "default"))
		{
			return Drafts.IsEmpty() ? Drafts : Drafts[0];
		}
		const auto Wanted = SourcesOf(Need.Waiting);
		for (const FRecordset&& Order : Drafts)
		{
			const auto Theirs = SourcesOf(Base::Search(Order.Env()["stock.move"], FDomain{{.Field = "created_purchase_line_id.order_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Order.Id())}}));
			if (Wanted.empty() ? Theirs.empty() : std::ranges::any_of(Wanted, [&](const auto& Source)
			{ return Theirs.contains(Source); }))
			{
				return Order[0];
			}
		}
		return Drafts.Browse({});
	}
	// The draft order for a vendor that takes on what is needed there, kept to this work; a new one when there is none.
	// speed: where a vendor's needs go together "On Order", the moves of each draft are read until one fits
	FRecordset DraftOrderFor(const Purchase::FNeed& Need, const FRecordset& Price)
	{
		const FEnv System = Need.Product.Env();
		const FRecordset Vendor = Price.Related("partner_id");
		const FValue Buyer = Vendor.Get("buyer_id");
		System.LockKey("purchase.order draft " + std::to_string(Vendor.Id()) + " " + std::to_string(Need.ReceiptType.Id()));
		FDomain Fits{{.Field = "partner_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Vendor.Id())}, {.Field = "picking_type_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Need.ReceiptType.Id())}, {.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Need.Company.Id())}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "draft"}, {.Field = "user_id", .OperatorCode = ST_EQ, .Value = Buyer}, // as Odoo: what somebody else is preparing stays theirs alone
		             {.Field = "currency_id", .OperatorCode = ST_EQ, .Value = Price.Get("currency_id")}};
		const FArrival Arrival = ArrivalFor(Vendor, Need.By);
		if (Arrival.From.Micros != Arrival.Before.Micros)
		{
			Fits = Fits && FDomain{{.Field = "date_planned", .OperatorCode = ST_GE, .Value = FValue(Arrival.From)}, {.Field = "date_planned", .OperatorCode = ST_LT, .Value = FValue(Arrival.Before)}};
		}
		const FRecordset Found = JoinedBy(Base::Search(System["purchase.order"], Fits.OrderBy("id")).Call(Purchase::OrdersForPrice, Price.Id()), Need, Vendor);
		Found.LockForChange();
		if (!Found.IsEmpty() && Found.Get("state").AsStr() == "draft") // still, now that nobody else changes it
		{
			return Found[0];
		}
		return Base::Create(System["purchase.order"], Price.Call(Purchase::ValuesOfOrder, System.Vals({{"partner_id", FValue::Ref(Vendor.Id())},
		                                                                                               {"company_id", FValue::Ref(Need.Company.Id())},
		                                                                                               {"currency_id", Price.Get("currency_id")},
		                                                                                               {"picking_type_id", FValue::Ref(Need.ReceiptType.Id())},
		                                                                                               {"user_id", Buyer},
		                                                                                               {"date_order", FValue(DeadlineOf(Need, Price))}})));
	}
	// Names what asks for the goods among the sources of the order.
	void NameSource(const FRecordset& Order, const std::string& Document)
	{
		const std::string Named(Order.Get("origin").AsStr());
		if (Document.empty() || (", " + Named + ", ").find(", " + Document + ", ") != std::string::npos)
		{
			return;
		}
		Base::Write(Order, Order.Env().Vals({{"origin", Order.Env().Hold(std::string_view(Named.empty() ? Document : Named + ", " + Document))}}));
	}
	// The line of the order that asks for the need too: one there is, whose unit says the quantity exactly, or a new one in
	// the vendor's unit, or in the product's own where that does not say it.
	FRecordset LineFor(const FRecordset& Order, const Purchase::FNeed& Need, const FRecordset& Price)
	{
		const FRecordset Own = Need.Product.Related("uom_id");
		for (const FRecordset&& Line : Order.Related("order_line"))
		{
			const auto [Unit, More] = Purchase::SaidIn(Line.Related("uom_id"), Own, Need.Quantity);
			if (Line.Related("product_id").Id() == Need.Product.Id() && Unit.Id() == Line.Related("uom_id").Id() && Line.Related("location_final_id").Ids() == Need.Place.Ids())
			{
				Purchase::AddToLine(Line, More);
				if (Need.By < Line.Get("date_planned").AsDatetime())
				{
					Base::Write(Line, Line.Env().Vals({{"date_planned", FValue(Need.By)}, {"technical_date_planned", FValue(Need.By)}}));
				}
				return Line;
			}
		}
		const auto [Unit, Quantity] = Purchase::SaidIn(Price.Related("uom_id"), Own, Need.Quantity);
		return Purchase::AddNeededLine(Order, Order.Env().Vals({{"order_id", FValue::Ref(Order.Id())}, {"product_id", FValue::Ref(Need.Product.Id())}, {"uom_id", FValue::Ref(Unit.Id())}, {"product_qty", FValue(Quantity)}, {"location_final_id", Need.Place.IsEmpty() ? FValue() : FValue::Ref(Need.Place.Id())}, {"date_planned", FValue(Need.By)}, {"technical_date_planned", FValue(Need.By)}}));
	}

	// The vendor's price at which a person said to buy, or the replenishment rule that asks for a move's goods; or none.
	// access: a person's word comes along in the context, and may only name one of the product's prices the company may use
	FRecordset PriceSaidFor(const FRecordset& Move)
	{
		const FEnv Env = Move.Env();
		if (const FValue Said = Env.Context("replenish_price"); !Said.IsNull())
		{
			const FRecordset Price = Env["product.supplierinfo"].Browse({Said.AsInt()}).Exists();
			const bool bFits = !Price.IsEmpty() && Move.Related("product_id").Call(Stock::PricedAs).Contains(Price.Get("product_id").AsInt()) && (Price.Get("company_id").IsNull() || Price.Get("company_id").AsInt() == Move.Get("company_id").AsInt());
			return bFits ? Price[0] : Price.Browse({});
		}
		const FRecordset None = Env["stock.warehouse.orderpoint"];
		return Purchase::PriceNamedBy(Move.Get("origin_model").AsStr() == "stock.warehouse.orderpoint" ? None.Browse({Move.Get("origin_id").AsInt()}).Exists() : None);
	}
	// The place in the warehouse's stock that a move's goods are for in the end; none when any will do.
	FRecordset PlaceFor(const FRecordset& Move)
	{
		const FRecordset Place = Move.Related(Move.Get("location_final_id").IsNull() ? "location_dest_id" : "location_final_id");
		const FRecordset Stock = Move.Related("picking_type_id").Related("warehouse_id").Related("lot_stock_id");
		const bool bOneOfIt = !Place.IsEmpty() && !Stock.IsEmpty() && Place.Id() != Stock.Id() && Stock::IsWithin(Place, Stock);
		return bOneOfIt ? Place : Place.Browse(std::vector<st_id>{});
	}
	Purchase::FNeed NeedOf(const FRecordset& Move)
	{
		return {.Product = Move.Related("product_id"),
		        .Quantity = Move.Get("product_qty").AsFloat(),
		        .By = Move.Get("date").AsDatetime(),
		        .ReceiptType = Move.Related("picking_type_id"),
		        .Company = Move.Related("company_id"),
		        .Document = std::string(Move.Get("origin").AsStr()),
		        .Waiting = Move.Related("move_dest_ids").Filtered(Purchase::IsOpen),
		        .Price = PriceSaidFor(Move),
		        .Place = PlaceFor(Move)};
	}
	// Buys what the drafts ask for. They were only ever the question: no goods move by them.
	void BuyDrafts(const FRecordset& Drafts)
	{
		for (const FRecordset&& Draft : Drafts)
		{
			Purchase::BuyFor(NeedOf(Draft));
		}
		Base::Unlink(Drafts);
	}
	// The moves before these ones, step by step back to where their chains begin.
	FRecordset AllBefore(const FRecordset& Moves)
	{
		FRecordset All = Moves.Browse(std::vector<st_id>{});
		for (FRecordset Step = Moves.Mapped("move_orig_ids"); !Step.IsEmpty(); Step = Step.Mapped("move_orig_ids") - All)
		{
			All = All | Step;
		}
		return All;
	}
	// A receipt a chain made of a rule that buys, in place of which an order is made: it is taken back, with the transfer
	// made for it alone.
	void BuyInsteadOf(const FRecordset& Receipt)
	{
		const Purchase::FNeed Need = NeedOf(Receipt);
		for (const FRecordset&& Next : Need.Waiting)
		{
			Base::Write(Next, Next.Env().Vals({{"move_orig_ids", FValue::Ids(Next.Related("move_orig_ids") - Receipt)}}));
		}
		Purchase::BuyFor(Need);
		const FRecordset Transfer = Receipt.Related("picking_id");
		Receipt.Call(Stock::CancelMoves);
		Base::Unlink(Receipt);
		if (Transfer.Related("move_ids").IsEmpty())
		{
			Base::Unlink(Transfer);
		}
	}

	// Nobody sells what these moves were to wait for: they take it from stock as any other does, and whoever answers for the
	// product is told, as Odoo's _notify_responsible.
	void TakeFromStock(const FRecordset& Waiting, const FRecordset& Product)
	{
		Base::Write(Waiting, Waiting.Env().Vals({{"procure_method", "make_to_stock"}}));
		Waiting.Filtered([](const FRecordset& Move)
		{ const FRecordset Type = Move.Related("picking_type_id"); return Type.IsEmpty() || Type.Get("reservation_method").AsStr() == "at_confirm"; })
			.Call(Stock::ReserveMoves);
		Waiting.Call(Stock::ReplenishAfter); // they take from stock what nothing brings after all
		const FRecordset Transfers = Waiting.Mapped("picking_id");
		const std::string Summary = FLocText::Format(LOCTEXT("NobodySellsIt", "Nobody is known to sell {0}"), std::string(Product.Get("name").AsStr()));
		const std::string Note = LOCTEXT("TakenFromStock", "It was to be bought for this delivery and is taken from stock instead. Add a vendor on the Purchase page of the product.").ToString();
		for (const FRecordset&& Transfer : Transfers)
		{
			Stock::TellAbout(Transfer, Product.Related("responsible_id"), Summary, Note);
		}
		if (Transfers.IsEmpty())
		{
			Stock::TellAbout(Product, Product.Related("responsible_id"), Summary, Note);
		}
	}

	// The last of the moves that carry a receipt's goods on to where they are kept.
	FRecordset EndOf(const FRecordset& Receipt, const FRecordset& Waiting)
	{
		FRecordset Last = Receipt;
		for (FRecordset Next = Receipt.Related("move_dest_ids") - Waiting; !Next.IsEmpty(); Next = Next.Related("move_dest_ids") - Waiting)
		{
			Last = Next[0];
		}
		return Last;
	}

	// Whether what the move brings gets to where the other takes from: there right away, or by the steps the warehouse makes once
	// it is received.
	bool BringsFor(const FRecordset& Move, const FRecordset& Waiting)
	{
		const FRecordset End = Move.Related("location_dest_id");
		const FRecordset Start = Waiting.Related("location_id");
		const FValue House = End.Get("warehouse_id");
		return End.Id() == Start.Id() || (!House.IsNull() && House.AsInt() == Start.Get("warehouse_id").AsInt());
	}
	FRecordset BuyRulesOf(const FRecordset& Warehouse, const FRecordset& Route)
	{
		return Base::Search(Route.Env()["stock.rule"], FDomain{{.Field = "route_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Route.Id())}, {.Field = "warehouse_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Warehouse.Id())}, {.Field = "action", .OperatorCode = ST_EQ, .Value = "buy"}}.WithArchived());
	}
	// Where a warehouse kept its stock and by which operation it received before it is written.
	struct FReceivedBefore
	{
		FRecordset Warehouse;
		st_id Stock = 0, Operation = 0;
	};
	// The rules by which it buys bring to its new place, and by its new operation, what they brought to the former one.
	void MoveBuyRules(const FReceivedBefore& Before)
	{
		const FRecordset& Warehouse = Before.Warehouse;
		const FRecordset Route = Warehouse.Env().Ref("purchase.route_warehouse0_buy", false);
		if (Route.IsEmpty())
		{
			return;
		}
		const auto Follow = [&](const char* Field, st_id Former, st_id Now)
		{
			if (Former != 0 && Now != 0 && Former != Now)
			{
				const FRecordset There = BuyRulesOf(Warehouse, Route).Filtered([&](const FRecordset& Rule)
				{ return Rule.Related(Field).Id() == Former; });
				Base::Write(There, Warehouse.Env().Vals({{Field, FValue::Ref(Now)}}));
			}
		};
		Follow("location_dest_id", Before.Stock, Warehouse.Related("lot_stock_id").Id());
		Follow("picking_type_id", Before.Operation, Warehouse.Related("in_type_id").Id());
	}
	// That a warehouse buys by a rule while it is to buy, and is among those the route is for. What somebody set on the rule stays.
	void KeepBuyRule(const FRecordset& Warehouse)
	{
		const FEnv System = Warehouse.Env();
		const FRecordset Route = System.Ref("purchase.route_warehouse0_buy", false);
		const bool bBeingMade = Warehouse.Get("lot_stock_id").IsNull() || Warehouse.Get("in_type_id").IsNull(); // told again once it has them
		if (Route.IsEmpty() || bBeingMade)                                                                      // no route yet: _apply_buy_rules comes after it
		{
			return;
		}
		const bool bBuys = Warehouse.Get("buy_to_resupply").AsBool() && Warehouse.Get("active").AsBool();
		const FRecordset Rules = BuyRulesOf(Warehouse, Route);
		const bool bBought = !Rules.Filtered([](const FRecordset& Rule)
		{ return Rule.Get("active").AsBool(); })
		                          .IsEmpty();
		if (!Rules.IsEmpty() && bBought != bBuys)
		{
			Base::Write(Rules, System.Vals({{"active", bBuys}}));
		}
		else if (Rules.IsEmpty() && bBuys)
		{
			Base::Create(Rules, System.Vals({{"name", System.Hold(std::string_view(FLocText::Format(LOCTEXT("BuyRule", "{0}: Buy"), std::string(Warehouse.Get("code").AsStr()))))},
			                                 {"action", "buy"},
			                                 {"procure_method", "make_to_stock"},
			                                 {"location_src_id", FValue::Ref(System.Ref("stock.stock_location_suppliers").Id())},
			                                 {"location_dest_id", Warehouse.Get("lot_stock_id")},
			                                 {"location_dest_from_rule", false}, // where the warehouse receives; its push rules take them on
			                                 {"picking_type_id", Warehouse.Get("in_type_id")},
			                                 {"route_id", FValue::Ref(Route.Id())},
			                                 {"warehouse_id", FValue::Ref(Warehouse.Id())},
			                                 {"company_id", Warehouse.Get("company_id")},
			                                 {"active", true}}));
		}
		const st_id Own = Warehouse.Id();
		Base::Write(Route, System.Vals({{"warehouse_ids", FValue::Ids(&Own, 1, bBuys ? ST_IDS_ADD : ST_IDS_REMOVE)}}));
	}
} // namespace

FRecordset Purchase::PriceFor(const FRecordset& Product, double Quantity, const FRecordset& Company)
{
	FPriceAsked Asked{.Product = Product, .Unit = Product.Related("uom_id"), .Quantity = Quantity, .Vendor = Product.Env()["res.partner"].Browse({}), .Company = Company, .Day = Now().Date()};
	const FRecordset Reached = PriceReached(Asked);
	if (!Reached.IsEmpty())
	{
		return Reached[0];
	}
	// As Odoo: a vendor whose least quantity is not reached is asked all the same, and one whose price is over as well. Their
	// line then has no price until the buyer gives it one.
	FRecordset All = PricesOf(Asked);
	if (All.IsEmpty())
	{
		Asked.bAnyDay = true;
		All = PricesOf(Asked);
	}
	return All.IsEmpty() ? All : All[0];
}

FRecordset Purchase::PricedWith(const FRecordset& Named)
{
	const FRecordset Product = Named.Related("product_id");
	return Product.IsEmpty() ? Product : Product.Call(Stock::PricedAs);
}

// review: the order's row is kept here after Inventory's, by whoever confirms a delivery that is made to order, against the
// order of the rows everywhere else (PurchaseReceipts.cpp). Two in a circle are told apart by the database and one runs again.
FRecordset Purchase::PriceNamedBy(const FRecordset& Named)
{
	const FRecordset Said = Named.Related("supplier_id");
	return Said.IsEmpty() ? Said : Said.Filtered([Priced = PricedWith(Named)](const FRecordset& Price)
	{ return Priced.Contains(Price.Get("product_id").AsInt()) && Price.Related("partner_id").Get("active").AsBool(); });
}

void Purchase::BuyFor(const FNeed& Asked)
{
	FNeed Need = Asked;
	const FRecordset Price = Need.Price.IsEmpty() ? PriceFor(Need.Product, Need.Quantity, Need.Company) : Need.Price;
	if (Price.IsEmpty() && !Need.Waiting.IsEmpty())
	{
		TakeFromStock(Need.Waiting, Need.Product);
		return;
	}
	if (Price.IsEmpty())
	{
		throw FError(FLocText::Format(LOCTEXT("NobodySells", "Nobody is known to sell {0}, so it cannot be bought. Add a vendor on the Purchase page of the product."), std::string(Need.Product.Get("name").AsStr())));
	}
	Need.By = ArrivalFor(Price.Related("partner_id"), Need.By).Day; // as Odoo: a vendor who comes on one day of the week comes then
	const FRecordset Order = DraftOrderFor(Need, Price);
	NameSource(Order, Need.Document);
	const FRecordset Line = LineFor(Order, Need, Price);
	if (DeadlineOf(Need, Price) < Order.Get("date_order").AsDatetime()) // the order waits for nobody longer than this need can
	{
		Base::Write(Order, Order.Env().Vals({{"date_order", FValue(DeadlineOf(Need, Price))}}));
	}
	Base::Write(Need.Waiting, Line.Env().Vals({{"created_purchase_line_id", FValue::Ref(Line.Id())}}));
}

void Purchase::SupplyWaiting(const FRecordset& Lines)
{
	for (const FRecordset&& Line : Lines)
	{
		const FRecordset Waiting = Line.Related("move_dest_ids").Filtered([](const FRecordset& Move)
		{ return Purchase::IsOpen(Move) && Move.Get("state").AsStr() != "assigned"; }); // one that found the goods in stock needs none
		for (const FRecordset&& Receipt : Line.Related("move_ids").Filtered(Purchase::IsOpen))
		{
			const FRecordset Last = EndOf(Receipt, Line.Related("move_dest_ids"));
			for (const FRecordset&& Next : Waiting)
			{
				const FRecordset Before = Next.Related("move_orig_ids");
				if (BringsFor(Last, Next) && !Before.Contains(Last.Id()))
				{
					Base::Write(Next, Next.Env().Vals({{"move_orig_ids", FValue::Ids(Before | Last)}}));
				}
			}
		}
	}
}

void Purchase::LetWaitingGo(const FRecordset& Lines)
{
	for (const FRecordset&& Next : Lines.Mapped("move_dest_ids").Filtered(Purchase::IsOpen))
	{
		const FRecordset Came = Next.Related("move_orig_ids").Filtered([](const FRecordset& Before)
		{ return Before.Get("state").AsStr() == "done"; });
		Base::Write(Next, Next.Env().Vals({{"created_purchase_line_id", FValue()}, {"procure_method", "make_to_stock"}, {"move_orig_ids", FValue::Ids(Came)}}));
	}
}

void FNeedMove::ActionConfirm_Implementation(FSuper Super)
{
	Env().Atomic([&]
	{
		// access: read and changed as the system; whether the user may confirm these moves is asked by the step itself, and
		// before a need is bought by the rules' answer to it (RequirePlacesSeen)
		const FRecordset ToBuy = Sudo().Filtered([](const FRecordset& Move)
		{ return Move.Get("state").AsStr() == "draft" && IsToBuy(Move); });
		if (!ToBuy.IsEmpty())
		{
			CheckAccess(EPerm::Write);
			const FRecordset Rest = FRecordset::Filtered([&](const FRecordset& Move)
			{ return !ToBuy.Contains(Move.Id()); });
			BuyDrafts(ToBuy);
			Rest.Call(Stock::ConfirmMoves);
			return;
		}
		Super();
		for (const FRecordset&& Before : AllBefore(Sudo()).Filtered([](const FRecordset& Move)
		{ return Purchase::IsOpen(Move) && IsToBuy(Move); }))
		{
			BuyInsteadOf(Before);
		}
	});
}

void Purchase::NeedLess(const FRecordset& Line, double Quantity, const std::string& Document)
{
	const FRecordset Order = Line.Related("order_id");
	Order.LockForChange();
	const FRecordset Product = Line.Related("product_id");
	const FRecordset Own = Product.Related("uom_id");
	const std::string Text = std::format("{}: {} {} {}", Document, RoundTo(Quantity, Purchase::QuantityStep), Own.Get("name").AsStr(), Product.Get("name").AsStr());
	if (Order.Get("state").AsStr() != "draft")
	{
		TellBuyer(Order, LOCTEXT("NeededNoMore", "What this order was made for is not needed any more").ToString(), Text);
		return;
	}
	const double InLineUnit = Cast<FUnitOfMeasure>(Own).ComputeQuantity(Quantity, Line.Related("uom_id"), false);
	AddToLine(Line, -std::min(InLineUnit, std::max(Line.Get("product_qty").AsFloat(), 0.0)));
	TellBuyer(Order, LOCTEXT("AskedForLess", "Less is needed, and was taken off this request").ToString(), Text);
}

FVals FNeedMove::KeepOrderOfRest_Implementation(FSuper Super, FVals Values)
{
	FVals Kept = Super(Values);
	Kept.Set("created_purchase_line_id", Get("created_purchase_line_id"));
	return Kept;
}

bool FNeedMove::BuyLessOnWrite_Implementation(FSuper Super, FVals Vals)
{
	// One that a step parts or finishes says its state with its quantity: as much is needed as before.
	const bool bAsksAnew = (Vals.Has("product_uom_qty") || Vals.Has("uom_id")) && !Vals.Has("state");
	std::vector<std::pair<st_id, double>> Before;
	if (bAsksAnew)
	{
		for (const FRecordset&& Move : Sudo().Filtered([](const FRecordset& One)
		{ return !One.Get("created_purchase_line_id").IsNull() && Purchase::IsOpen(One); })) // access: what is bought for the move the user changes
		{
			Before.emplace_back(Move.Id(), Move.Get("product_qty").AsFloat());
		}
	}
	const bool bDone = Super(Vals);
	for (const auto& [Id, Asked] : Before)
	{
		const FRecordset Move = Sudo().Browse({Id});
		const double Less = Asked - Move.Get("product_qty").AsFloat();
		if (Less > Purchase::QuantityStep / 2 && Purchase::IsOpen(Move))
		{
			Purchase::NeedLess(Move.Related("created_purchase_line_id"), Less, std::string(Move.Get("origin").AsStr()));
		}
	}
	return bDone;
}

void FNeedMove::BuyLessAfterCancel_Implementation(FSuper Super)
{
	Super();
	const FRecordset Bought = Sudo().Filtered([](const FRecordset& Move)
	{ return !Move.Get("created_purchase_line_id").IsNull() && Move.Get("state").AsStr() == "cancel"; }); // access: what was bought for the moves the user cancelled
	for (const FRecordset&& Move : Bought)
	{
		const FRecordset Line = Move.Related("created_purchase_line_id");
		Base::Write(Move, Move.Env().Vals({{"created_purchase_line_id", FValue()}})); // told once
		Purchase::NeedLess(Line, Move.Get("product_qty").AsFloat(), std::string(Move.Get("origin").AsStr()));
	}
}

FRecordset FPurchaseWarehouse::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	const FRecordset Made = Super(Vals);
	Cast<FPurchaseWarehouse>(Made.Sudo()).ApplyBuyRules();
	return Made;
}

bool FPurchaseWarehouse::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	std::vector<FReceivedBefore> Before;
	for (const FRecordset&& One : Seen().Sudo()) // access: only those the user sees; what may be written is asked by Super
	{
		Before.push_back({.Warehouse = One, .Stock = One.Related("lot_stock_id").Id(), .Operation = One.Related("in_type_id").Id()});
	}
	const bool bDone = Super(Vals);
	for (const FReceivedBefore& One : Before)
	{
		MoveBuyRules(One);
	}
	for (const std::string_view Field : {"buy_to_resupply", "active", "lot_stock_id", "in_type_id"})
	{
		if (Vals.Has(Field))
		{
			Cast<FPurchaseWarehouse>(Sudo()).ApplyBuyRules();
			break;
		}
	}
	return bDone;
}

void FPurchaseWarehouse::ApplyBuyRules_Implementation()
{
	const FRecordset& Mine = *this;
	const FRecordset Warehouses = IsEmpty() ? Base::Search(Mine, FDomain()) : Mine;
	Warehouses.CheckAccess(EPerm::Write);
	if (IsEmpty() && !Stock::VersionBefore(Env(), "purchase").empty() && !Stock::IsMadeAgain(Env(), "purchase.route_warehouse0_buy"))
	{
		return; // an upgrade: the warehouses have theirs since the first version, and what people changed of them is theirs to say
	}
	for (const FRecordset&& Warehouse : Warehouses.Sudo())
	{
		KeepBuyRule(Warehouse);
	}
}

#undef LOCTEXT_NAMESPACE
