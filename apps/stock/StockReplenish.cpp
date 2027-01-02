// The least and the most a warehouse should have of a product: what is forecasted, what is missing, and asking for it.
#include "StockReplenish.h"
#include "StockEngineParts.h"
#include "StockMoves.h"
#include "StockScreens.h"
#include "StockSteps.h"
#include "StockTasks.h"
#include "base/models/ir_sequence.h"

#include "Strata/Base.h"
#include "Strata/Model.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	// What a rule and the Replenish window link to, asked of whoever fills them in (StockEngine::RequireGivenSeen).
	using FLinks = std::pair<std::string_view, std::string_view>;
	constexpr auto RuleLinks = std::to_array<FLinks>({{"product_id", "product.product"}, {"warehouse_id", "stock.warehouse"}, {"location_id", "stock.location"}, {"route_id", "stock.route"}, {"replenishment_uom_id", "uom.uom"}});
	constexpr auto WindowLinks = std::to_array<FLinks>({{"product_id", "product.product"}, {"warehouse_id", "stock.warehouse"}, {"route_id", "stock.route"}, {"uom_id", "uom.uom"}});

	FValue FirstWarehouse(const FEnv& Env)
	{
		// access: which warehouse is the first of the company the user works for, and nothing else of it
		const FRecordset First = Base::Search(Env.Sudo()["stock.warehouse"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Env.Company().Id())}}.Limit(1));
		return First.IsEmpty() ? FValue() : FValue::Ref(First.Id());
	}
	// The warehouse a place is part of.
	FRecordset HouseOf(const FRecordset& Place)
	{
		return Place.Related("warehouse_id");
	}
	// Has somebody look at a rule that cannot be followed, once for as long as that is not ticked off: whoever is responsible
	// for the product, or else whoever made the rule, if they may change it.
	void TellWhyNot(const FRecordset& Rule, const std::string& Why)
	{
		if (!Rule.Related("activity_ids").Filtered([&Why](const FRecordset& Planned)
		{ return Planned.Get("note").AsStr() == Why; })
		         .IsEmpty())
		{
			return;
		}
		const std::string Summary = LOCTEXT("NotReplenished", "This cannot be replenished").ToString();
		if (!Stock::GiveTask(Rule, Rule.Related("product_id").Related("responsible_id"), Summary, Why))
		{
			Stock::GiveTask(Rule, Rule.Related("create_uid"), Summary, Why);
		}
	}
	// What is ordered where so much is missing: whole ones of the unit the rule names, else of the one it is sold in.
	// As Odoo: always up, also past the most there should be.
	double RoundedUp(const FRecordset& Rule, double Missing)
	{
		const FRecordset Own = Rule.Related("product_id").Related("uom_id");
		const double Exact = Cast<FUnitOfMeasure>(Own).ComputeQuantity(std::max(Missing, 0.0), Own, true);
		if (Exact <= 0)
		{
			return 0;
		}
		const FRecordset Named = Rule.Related("replenishment_uom_id");
		const FRecordset Whole = Named.IsEmpty() ? Rule.Call(Stock::SoldInUnit, Exact) : Named;
		if (Whole.IsEmpty() || Whole.Id() == Own.Id())
		{
			return Exact;
		}
		const double Count = std::ceil(Cast<FUnitOfMeasure>(Own).ComputeQuantity(Exact, Whole, false) - 1e-6);
		return Cast<FUnitOfMeasure>(Whole).ComputeQuantity(Count, Own, true);
	}
	// Whether a move is neither done nor cancelled.
	bool IsStillOpen(const FRecordset& Move)
	{
		const std::string_view State = Move.Get("state").AsStr();
		return State != "done" && State != "cancel";
	}
	// A need of a product at a place of a warehouse's stock by then: how much of it, and for whom, is the caller's to say.
	FVals NeedAt(const FRecordset& Place, const FRecordset& Product, const FDatetimeValue& By)
	{
		const FRecordset Warehouse = HouseOf(Place);
		const FValue Here = FValue::Ref(Place.Id());
		return Warehouse.Env().Vals({{"product_id", FValue::Ref(Product.Id())}, {"location_id", Here}, {"location_dest_id", Here}, {"warehouse_id", FValue::Ref(Warehouse.Id())}, {"company_id", Warehouse.Get("company_id")}, {"date", FValue(By)}});
	}
	// Whether a Replenish window names a product and a warehouse, both ones that its user may see: what is said about them
	// is worked out as the system.
	bool IsAboutSeen(const FRecordset& Question)
	{
		const FRecordset Read = Question.Sudo();
		const FRecordset Product = Read.Related("product_id");
		const FRecordset Warehouse = Read.Related("warehouse_id");
		if (Product.IsEmpty() || Warehouse.IsEmpty())
		{
			return false;
		}
		Question.Env()["product.product"].Browse({Product.Id()}).CheckAccess(EPerm::Read);
		Question.Env()["stock.warehouse"].Browse({Warehouse.Id()}).CheckAccess(EPerm::Read);
		return true;
	}
	// How many a person typed to be ordered by a rule left to people; 0 for none.
	double TypedFor(const FReplenishRule& Rule)
	{
		return Rule.Get("trigger").AsStr() == "manual" ? Rule.QtyToOrderManual.Get() : 0.0;
	}
	// How many a rule itself would order, with so many forecasted.
	double SuggestedBy(const FReplenishRule& Rule, double Forecast)
	{
		return Forecast < Rule.ProductMinQty ? RoundedUp(Rule.Sudo(), Rule.ProductMaxQty - Forecast) : 0.0;
	}
	// Asks for what the rules' products lack: only where there is less than the least, or, `bToMost`, wherever there is less
	// than the most, as a person's "Order" does.
	void Ask(const FRecordset& Rules, bool bToMost)
	{
		Rules.Env().Atomic([&]
		{
			Rules.LockForChange(); // two who press at once order once: the second counts what the first asked for
			for (const FReplenishRule& Rule : Cast<FReplenishRule>(Rules))
			{
				const FRecordset Unit = Rule.Related("product_id").Related("uom_id");
				const double Typed = TypedFor(Rule);
				const double Missing = bToMost && Typed <= 0 ? RoundedUp(Rule, Rule.ProductMaxQty - Rule.QtyForecast) : Rule.QtyToOrder.Get();
				if (Missing <= 0)
				{
					continue;
				}
				FVals Need = NeedAt(Rule.Related("location_id"), Rule.Related("product_id"), Now().AddDays(Rule.Call(Stock::DaysToArrive, Missing)));
				Need.Set("uom_id", FValue::Ref(Unit.Id()));
				Need.Set("product_uom_qty", FValue(Missing));
				Need.Set("origin", Rule.Get("name"));
				Need.Set("route_ids", FValue::Ids(Rule.Related("route_id")));
				Need.Set("origin_model", "stock.warehouse.orderpoint");
				Need.Set("origin_id", FValue(Rule.Id()));
				Base::Create(Rules.Env()["stock.move"], Need).Call(Stock::FulfilNeeds);
				if (Typed > 0)
				{
					Rule.QtyToOrderManual = 0.0; // asked for once
				}
			}
		});
	}
	// Follows a rule now; what keeps it from being followed is told, and stands in the way of nothing else.
	void Follow(const FRecordset& Rule)
	{
		try
		{
			Ask(Rule, false);
		}
		catch (const FFault&)
		{
			throw;
		}
		catch (const FError& Problem)
		{
			TellWhyNot(Rule, Problem.what());
		}
	}
	// Whether one of the moves is to take the rule's product out of its place.
	bool IsTakenFrom(const FRecordset& Rule, const FRecordset& Moves)
	{
		const FRecordset Stock = Rule.Related("location_id");
		return !Moves.Filtered([&](const FRecordset& Move)
		{ return Move.Get("product_id").AsInt() == Rule.Get("product_id").AsInt() && IsStillOpen(Move) && Stock::IsWithin(Move.Related("location_id"), Stock) && !Stock::IsWithin(Move.Related("location_dest_id"), Stock); })
		            .IsEmpty();
	}
	// speed: one product at a time, each look adds up its quants, open moves and what is asked for
	double ForecastOf(const FRecordset& Product, const FRecordset& Place, const FValue& Until = FValue())
	{
		const FEnv System = Product.Env();
		const FContextScope There = System.WithContext({{"location", FValue::Ref(Place.Id())}, {"to_date", Until}});
		const FRecordset Here = System["product.product"].Browse({Product.Id()});
		return Here.Get("virtual_available").AsFloat() + Product.Call(Stock::AskedForAt, Place);
	}
	// The same, of the days replenishment looks ahead: until goods asked for now, which take so many, could be there, and as many
	// days more as the company says.
	double ForecastAhead(const FRecordset& Product, const FRecordset& Place, double DaysToCome)
	{
		const FRecordset Warehouse = HouseOf(Place);
		const FContextScope OfCompany = Warehouse.Env().WithCompany(Warehouse.Related("company_id"));
		const double Horizon = std::max(Warehouse.Env().Setting("horizon_days").AsFloat(), 0.0);
		return ForecastOf(Product, Place, FValue(Now().AddDays(DaysToCome + Horizon)));
	}
	// Of these products, those a place would run short of within the days replenishment looks ahead.
	std::set<st_id> ShortOf(const FRecordset& Place, const std::vector<st_id>& Products)
	{
		const FEnv System = Place.Env();
		const FContextScope There = System.WithContext({{"location", FValue::Ref(Place.Id())}});
		std::set<st_id> Short;
		for (const FRecordset&& Product : System["product.product"].Browse(Products))
		{
			// speed: only what runs short at all is looked at more closely
			if (Product.Get("outgoing_qty").AsFloat() > Product.Get("qty_available").AsFloat() && ForecastAhead(Product, Place, Product.Call(Stock::DaysToWarehouse, HouseOf(Place))) < -StockEngine::QuantityStep / 2)
			{
				Short.insert(Product.Id());
			}
		}
		return Short;
	}
	// The rules that the forecast alone made for a place and nobody changed since go once nothing is short any more.
	void RemoveNeedless(const FRecordset& Place)
	{
		const FDomain Untouched{{.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Place.Id())}, {.Field = "by_forecast", .OperatorCode = ST_EQ, .Value = true}, {.Field = "trigger", .OperatorCode = ST_EQ, .Value = "manual"}, {.Field = "product_max_qty", .OperatorCode = ST_EQ, .Value = 0.0}};
		const FRecordset Made = Base::Search(Place.Env()["stock.warehouse.orderpoint"], Untouched);
		const std::set<st_id> Short = ShortOf(Place, Made.Mapped("product_id").Ids());
		Base::Unlink(Made.Filtered([&Short](const FRecordset& Rule)
		{ return !Short.contains(Rule.Get("product_id").AsInt()); }));
	}
	// A manual rule for every product a place would run short of, where nobody made one, archived ones included.
	void AddMissing(const FRecordset& Place)
	{
		const FEnv System = Place.Env();
		const FDomain Leaving{{.Field = "location_id", .OperatorCode = ST_CHILD_OF, .Value = FValue::Ref(Place.Id())}, {.Field = "product_id.is_storable", .OperatorCode = ST_EQ, .Value = true}, {.Field = "product_id.active", .OperatorCode = ST_EQ, .Value = true}};
		std::vector<st_id> Asked; // speed: only what somebody asks for can run short; one number for each such product
		for (const std::vector<FValue>& Row : System["stock.move"].ReadGroup(Stock::OpenMoves() && Leaving, {"product_id"}, {"__count"}))
		{
			Asked.push_back(Row.at(0).AsInt());
		}
		constexpr size_t AtOnce = 1000;
		for (size_t From = 0; From < Asked.size(); From += AtOnce)
		{
			const std::vector<st_id> Part(std::next(Asked.begin(), NumberAs<ptrdiff_t>(From)), std::next(Asked.begin(), NumberAs<ptrdiff_t>(std::min(From + AtOnce, Asked.size()))));
			std::set<st_id> Short = ShortOf(Place, Part);
			const FContextScope Archived = System.WithContext({{"active_test", false}});
			const FDomain Known{{.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Place.Id())}, {.Field = "product_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Part)}};
			for (const FRecordset&& Rule : Base::Search(System["stock.warehouse.orderpoint"], Known))
			{
				Short.erase(Rule.Get("product_id").AsInt());
			}
			for (const st_id Product : Short)
			{
				Base::Create(System["stock.warehouse.orderpoint"], System.Vals({{"product_id", FValue::Ref(Product)}, {"warehouse_id", Place.Get("warehouse_id")}, {"location_id", FValue::Ref(Place.Id())}, {"trigger", "manual"}, {"by_forecast", true}}));
			}
		}
	}
	// Whose stock is looked at by itself: a warehouse's as a whole, and the places in it that say so.
	FRecordset PlacesLookedAt(const FRecordset& Warehouse)
	{
		const FRecordset Stock = Warehouse.Related("lot_stock_id");
		return Stock | Base::Search(Stock, FDomain{{.Field = "id", .OperatorCode = ST_CHILD_OF, .Value = FValue::Ref(Stock.Id())}, {.Field = "replenish_location", .OperatorCode = ST_EQ, .Value = true}, {.Field = "usage", .OperatorCode = ST_EQ, .Value = "internal"}});
	}
} // namespace

FValue FReplenishRule::DefaultWarehouse_Implementation()
{
	return FirstWarehouse(Env());
}

FValue FReplenishProduct::DefaultWarehouse_Implementation()
{
	return FirstWarehouse(Env());
}

void FReplenishProduct::OnchangeGoods_Implementation()
{
	for (const FReplenishProduct& Question : *this)
	{
		if (!IsAboutSeen(Question))
		{
			continue;
		}
		const FRecordset Product = Question.Sudo().Related("product_id");
		const double Forecast = ForecastOf(Product, Question.Sudo().Related("warehouse_id").Related("lot_stock_id"));
		Question.Forecasted = Forecast;
		Question.Quantity = Forecast < 0 ? -Forecast : 1.0;
		Question.Set("uom_id", Product.Get("uom_id"));
	}
}

void FReplenishProduct::OnchangeArrival_Implementation()
{
	for (const FReplenishProduct& Question : *this)
	{
		if (IsAboutSeen(Question))
		{
			Question.Set("date_planned", FValue(Now().AddDays(Question.Sudo().Call(Stock::DaysUntilThere))));
		}
	}
}

FVals FReplenishProduct::LaunchReplenishment_Implementation()
{
	EnsureOne();
	Env()["stock.warehouse.orderpoint"].CheckAccess(EPerm::Write); // whoever may have a rule followed may order without one
	const FRecordset Asked = Sudo();                               // access: needs in a warehouse the user sees, answered as the system; what is bought is a draft
	if (!IsAboutSeen(*this) || Asked.Get("quantity").AsFloat() <= 0.0)
	{
		throw FError(LOCTEXT("ReplenishNothing", "Say how many are to be ordered."));
	}
	const FRecordset Product = Asked.Related("product_id");
	const FRecordset Unit = Asked.Related("uom_id").IsEmpty() ? Product.Related("uom_id") : Asked.Related("uom_id");
	FVals Need = NeedAt(Asked.Related("warehouse_id").Related("lot_stock_id"), Product, Asked.Get("date_planned").IsNull() ? Now() : Asked.Get("date_planned").AsDatetime());
	Need.Set("uom_id", FValue::Ref(Unit.Id()));
	Need.Set("product_uom_qty", Asked.Get("quantity"));
	Need.Set("origin", LOCTEXT("ManualReplenishment", "Manual Replenishment").ToString());
	Need.Set("route_ids", FValue::Ids(Asked.Related("route_id")));
	const FRecordset Move = Base::Create(Asked.Env()["stock.move"], Need);
	const FValue Since = Move.Get("write_date");
	Move.Call(Stock::FulfilNeeds);
	return Call(Stock::OpenMade, Since);
}

FVals FReplenishProduct::OpenMade_Implementation(FValue Since)
{
	// As Odoo: what was written last about the product is what was made.
	// access: what was made for the user's own words, opened only for who may read it
	const FDomain Made = FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = Get("product_id")}, {.Field = "write_date", .OperatorCode = ST_GE, .Value = Since}}.OrderBy("write_date desc, id desc").Limit(1);
	const FRecordset Transfer = Base::Search(Env().Sudo()["stock.move"], Made).Related("picking_id");
	return Transfer.IsEmpty() ? Env().Vals({{"type", "ir.actions.act_window_close"}}) : Stock::OpenIfSeen(Env(), "stock.picking", Transfer.Id());
}

void FReplenishRule::ComputeQuantities_Implementation()
{
	for (const FReplenishRule& Rule : *this)
	{
		// access: the figures of one product at one place, for whoever may read the rule about them
		const FRecordset Read = Rule.Sudo();
		const FRecordset Product = Read.Related("product_id");
		const FRecordset Place = Read.Related("location_id");
		if (Product.IsEmpty() || HouseOf(Place).IsEmpty())
		{
			Rule.QtyForecast = 0.0;
			Rule.QtyToOrder = 0.0;
			continue;
		}
		const double Forecast = ForecastAhead(Product, Place, Read.Call(Stock::DaysToArrive, 1.0));
		const double Typed = TypedFor(Rule);
		Rule.QtyForecast = Forecast;
		Rule.QtyToOrder = Typed > 0 ? Typed : SuggestedBy(Rule, Forecast);
	}
}

// As Odoo: today when less than the least is there already, else as long before the first day that leaves less as the goods
// take to come. Draft orders do not move it: they are not placed yet.
void FReplenishRule::ComputeDeadline_Implementation()
{
	for (const FReplenishRule& Rule : *this)
	{
		// access: the figures of one product at one place, for whoever may read the rule about them
		const FRecordset Read = Rule.Sudo();
		const FRecordset Place = Read.Related("location_id");
		const FRecordset Warehouse = HouseOf(Place);
		if (Read.Related("product_id").IsEmpty() || Warehouse.IsEmpty())
		{
			Rule.Set("deadline_date", FValue());
			continue;
		}
		const FEnv System = Read.Env();
		const FContextScope There = System.WithContext({{"location", FValue::Ref(Place.Id())}});
		const FContextScope OfCompany = System.WithCompany(Warehouse.Related("company_id"));
		const FRecordset Product = System["product.product"].Browse({Read.Get("product_id").AsInt()});
		if (Product.Get("qty_available").AsFloat() < Rule.ProductMinQty - (StockEngine::QuantityStep / 2))
		{
			Rule.Set("deadline_date", FValue(Today()));
			continue;
		}
		const FDateValue Horizon = Now().AddDays(std::max(System.Setting("horizon_days").AsFloat(), 0.0)).Date();
		const FValue Short = Product.Call(Stock::DayBelow, Rule.ProductMinQty.Get(), FValue(Horizon));
		const FDateValue Deadline = Short.IsNull() ? Horizon : Short.AsDate() - NumberCutTo<int64_t>(std::ceil(Read.Call(Stock::DaysToArrive, 1.0)));
		Rule.Set("deadline_date", Deadline < Horizon ? FValue(Deadline) : FValue());
	}
}

void FReplenishRule::InverseToOrder_Implementation()
{
	for (const FReplenishRule& Rule : *this)
	{
		const double Given = Rule.QtyToOrder;
		const bool bOwn = Rule.Get("trigger").AsStr() == "manual" && std::abs(Given - SuggestedBy(Rule, Rule.QtyForecast)) > StockEngine::QuantityStep / 2;
		Rule.QtyToOrderManual = bOwn ? Given : 0.0; // what the rule itself would order goes on following the forecast
	}
}

void FReplenishRule::ComputeLocation_Implementation()
{
	for (const FReplenishRule& Rule : *this)
	{
		Rule.Set("location_id", Rule.Sudo().Related("warehouse_id").Get("lot_stock_id")); // access: which place is a warehouse's stock, and nothing else of it
	}
}

void FReplenishRule::CheckPlace_Implementation()
{
	for (const FRecordset& Rule : *this)
	{
		const FRecordset Place = Rule.Sudo().Related("location_id");
		const FRecordset Stock = Rule.Sudo().Related("warehouse_id").Related("lot_stock_id");
		if (Place.IsEmpty() || Stock.IsEmpty() || Place.Get("usage").AsStr() != "internal" || !Stock::IsWithin(Place, Stock))
		{
			throw FValidationError(LOCTEXT("PlaceElsewhere", "A replenishment rule is for a place in its warehouse's stock where goods are kept."));
		}
	}
}

void FReplenishRule::CheckLimits_Implementation()
{
	for (const FReplenishRule& Rule : *this)
	{
		if (Rule.ProductMaxQty < Rule.ProductMinQty)
		{
			throw FValidationError(LOCTEXT("MostBelowLeast", "The most to have in stock cannot be less than the least."));
		}
	}
}

void FReplenishRule::CheckProduct_Implementation()
{
	for (const FRecordset& Rule : *this)
	{
		const FRecordset Product = Rule.Sudo().Related("product_id");
		if (Product.Get("type").AsStr() != "consu" || !Product.Get("is_storable").AsBool())
		{
			throw FValidationError(FLocText::Format(LOCTEXT("NotKept", "{0} is not tracked in stock, so nobody knows when it runs low."), std::string(Product.Get("name").AsStr())));
		}
	}
}

void FReplenishRule::CheckMultiple_Implementation()
{
	for (const FRecordset& Rule : *this)
	{
		const FRecordset Read = Rule.Sudo();
		const FRecordset Multiple = Read.Related("replenishment_uom_id");
		if (!Multiple.IsEmpty() && Multiple.Get("category_id").AsInt() != Read.Related("product_id").Related("uom_id").Get("category_id").AsInt())
		{
			throw FValidationError(LOCTEXT("MultipleOfOtherKind", "The multiple is a unit that does not convert to the product's."));
		}
	}
}

void FReplenishRule::CheckSnooze_Implementation()
{
	for (const FReplenishRule& Rule : *this)
	{
		if (!Rule.Get("snoozed_until").IsNull() && Rule.Get("trigger").AsStr() == "auto")
		{
			throw FValidationError(LOCTEXT("SnoozedAuto", "Only a manual rule can be snoozed: an automatic one is looked at every day without anybody."));
		}
	}
}

FVals FReplenishRule::OpenRules_Implementation()
{
	CheckAccess(EPerm::Write); // whoever may have rules followed is shown what is short
	for (const FRecordset&& Seen : Base::Search(Env()["stock.warehouse"], FDomain()))
	{
		const FRecordset Warehouse = Seen.Sudo();                                                         // access: the figures and rules of a warehouse the user sees
		Warehouse.Env().LockKey("stock.warehouse.orderpoint forecast " + std::to_string(Warehouse.Id())); // two who look at once make each rule once
		for (const FRecordset&& Place : PlacesLookedAt(Warehouse))
		{
			RemoveNeedless(Place);
			AddMissing(Place);
		}
	}
	return Env().Vals({{"type", "ir.actions.act_window"}, {"id", FValue(Env().Ref("stock.action_orderpoints").Id())}});
}

FVals FReplenishRule::OpenSnooze_Implementation()
{
	CheckAccess(EPerm::Write);
	const FRecordset Question = Base::Create(Env()["stock.orderpoint.snooze"], Env().Vals({{"orderpoint_ids", FValue::Ids(*this)}, {"snoozed_until", FValue(FDateValue::Today() + 1)}}));
	return Env().Vals({{"type", "ir.actions.act_window"}, {"name", Env().Hold(LOCTEXT("SnoozeTitle", "Snooze").ToString())}, {"res_model", "stock.orderpoint.snooze"}, {"res_id", FValue(Question.Id())}, {"view_mode", "form"}, {"target", "new"}});
}

FDateValue Stock::MonthsAfter(const FDateValue& Day, int Months)
{
	const std::chrono::year_month_day From{std::chrono::sys_days(FDays((Day - FDateValue::Of(1970, 1, 1))))};
	const int Counted = (static_cast<int>(From.year()) * 12) + NumberAs<int>(static_cast<unsigned>(From.month())) - 1 + Months; // since the year 0
	const std::chrono::year_month_day Last = std::chrono::year(Counted / 12) / std::chrono::month(NumberAs<unsigned>((Counted % 12) + 1)) / std::chrono::last;
	return FDateValue::Of(static_cast<int>(Last.year()), NumberAs<int>(static_cast<unsigned>(Last.month())), NumberAs<int>(static_cast<unsigned>(std::min(From.day(), Last.day()))));
}

void FReplenishSnooze::OnchangeDate_Implementation()
{
	const FDateValue Today = FDateValue::Today();
	for (const FReplenishSnooze& Question : *this)
	{
		const std::string For(Question.Get("predefined_date").AsStr());
		if (For != "custom")
		{
			Question.Set("snoozed_until", FValue(For == "month" ? Stock::MonthsAfter(Today, 1) : Today + (For == "week" ? 7 : 1)));
		}
	}
}

bool FReplenishSnooze::ActionSnooze_Implementation()
{
	EnsureOne();
	const FRecordset Rules = Env()["stock.warehouse.orderpoint"].Browse(Related("orderpoint_ids").Ids());
	const FValue Until = Get("snoozed_until");
	if (Until.IsNull())
	{
		throw FError(LOCTEXT("SnoozeNoDay", "Say until which day."));
	}
	Base::Write(Rules, Env().Vals({{"snoozed_until", Until}}));
	return true;
}

FRecordset FReplenishRule::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	StockEngine::TakeStartingLinks(*this, Vals, RuleLinks);
	Vals.Set("name", FIrSequence::Next(Env(), "stock.orderpoint"));
	if (Vals.Has("location_id") && !Vals.Has("warehouse_id") && !Vals.Get("location_id").IsNull())
	{
		Vals.Set("warehouse_id", Env()["stock.location"].Browse({Vals.Get("location_id").AsInt()}).Get("warehouse_id"));
	}
	return Super(Vals);
}

bool FReplenishRule::AskLinksOnWrite_Implementation(FSuper Super, FVals Vals)
{
	StockEngine::RequireGivenSeen(Env(), Vals, RuleLinks);
	return Super(Vals);
}

FRecordset FReplenishProduct::AskLinksOnCreate_Implementation(FSuper Super, FVals Vals)
{
	StockEngine::TakeStartingLinks(*this, Vals, WindowLinks);
	return Super(Vals);
}

bool FReplenishProduct::AskLinksOnWrite_Implementation(FSuper Super, FVals Vals)
{
	StockEngine::RequireGivenSeen(Env(), Vals, WindowLinks);
	return Super(Vals);
}

bool FReplenishRule::ActionReplenish_Implementation()
{
	CheckAccess(EPerm::Write);
	Ask(Sudo(), true); // access: needs of the warehouses of rules the user may change, answered as the system; what is bought is a draft
	return true;
}

bool FReplenishRule::ActionAutomate_Implementation()
{
	ActionReplenish_Implementation(); // first: what was typed to order counts for a manual rule alone
	return Base::Write(*this, Env().Vals({{"trigger", "auto"}, {"snoozed_until", FValue()}}));
}

void FReplenishMove::ActionConfirm_Implementation(FSuper Super)
{
	Env().Atomic([&]
	{
		Super();
		Call(Stock::ReplenishAfter);
	});
}

// access: as the system, like every day's look at the rules; what is bought is a draft that only a buyer can confirm
void FReplenishMove::ReplenishAfter_Implementation()
{
	const FRecordset Read = Sudo().Exists();                           // one that was bought for is a line of an order now
	if (Read.IsEmpty() || Read.Env().Context("replenishing").AsBool()) // what one warehouse sends another for a rule is that warehouse's to look at every day: two that supply each other would go on for ever
	{
		return;
	}
	const FRecordset Rules = Base::Search(Read.Env()["stock.warehouse.orderpoint"], FDomain{{.Field = "trigger", .OperatorCode = ST_EQ, .Value = "auto"}, {.Field = "product_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Read.Mapped("product_id"))}});
	const FContextScope Replenishing = Read.Env().WithContext({{"replenishing", true}});
	for (const FRecordset&& Rule : Rules)
	{
		// review: a rule, and then a draft order, are kept after the moves here, and a purchase order before them elsewhere
		if (IsTakenFrom(Rule, Read) && Rule.Get("qty_to_order").AsFloat() > 0.0)
		{
			Follow(Rule);
		}
	}
}

void FReplenishRule::CronReplenish_Implementation()
{
	const FRecordset All = Base::Search(Sudo(), FDomain{{.Field = "trigger", .OperatorCode = ST_EQ, .Value = "auto"}, {.Field = "product_id.active", .OperatorCode = ST_EQ, .Value = true}});
	for (const FRecordset&& Rule : All)
	{
		Follow(Rule);
		Env().Commit(); // the orders of this one are let go of before the next
	}
}

#undef LOCTEXT_NAMESPACE
