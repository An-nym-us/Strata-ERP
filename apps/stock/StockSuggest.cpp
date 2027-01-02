// How much of a product is asked for in a day, and the limits of a replenishment rule that follow from it (StockSuggest.h).
#include "StockSuggest.h"
#include "StockReplenish.h"
#include "Strata/Base.h"
#include "Strata/Model.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	struct FPeriod
	{
		FDatetimeValue From{}, Until{};
		int64_t Days = 1;
	};

	FDatetimeValue BeginOf(const FDateValue& Day) noexcept
	{
		return FDatetimeValue::Of(1970, 1, 1).AddDays(NumberCutTo<double>(Day - FDateValue::Of(1970, 1, 1)));
	}
	// The time a suggestion looks back at. The last days go up to now; what is of last year is whole months, from the first of the
	// same month on.
	FPeriod PeriodOf(const std::string& Name)
	{
		const FDateValue Today = FDateValue::Today();
		if (Name.starts_with("last_year"))
		{
			const std::chrono::year_month_day Now{std::chrono::floor<FDays>(std::chrono::system_clock::now())};
			const int Later = (Name == "last_year_2" ? 1 : 0) + (Name == "last_year_3" ? 2 : 0);
			const FDateValue First = Stock::MonthsAfter(FDateValue::Of(static_cast<int>(Now.year()) - 1, NumberAs<int>(static_cast<unsigned>(Now.month())), 1), Later);
			const FDateValue Next = Stock::MonthsAfter(First, Name == "last_year_quarter" ? 3 : 1);
			return {.From = BeginOf(First), .Until = BeginOf(Next).AddSeconds(-1), .Days = Next - First};
		}
		FDateValue First = Stock::MonthsAfter(Today, Name == "three_months" ? -3 : -12);
		if (Name == "one_week" || Name == "one_month")
		{
			First = Today - (Name == "one_week" ? 7 : 30);
		}
		return {.From = Now().AddDays(-NumberCutTo<double>(Today - First)), .Until = Now(), .Days = Today - First};
	}
	// What customers and production took of a product from a company in the time, less what customers brought back.
	// access: added up as the system, for whoever may change the rule about the product; it is the rule's forecast looked at backwards
	double TakenIn(const FRecordset& Rule, const FPeriod& Period)
	{
		const FRecordset Moves = Rule.Sudo().Env()["stock.move"];
		const FDomain Alive = FDomain::Not(FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "draft"}} || FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "cancel"}} || FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "waiting"}});
		const FDomain Mine = Alive && FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = Rule.Get("product_id")}, {.Field = "company_id", .OperatorCode = ST_EQ, .Value = Rule.Get("company_id")}, {.Field = "date", .OperatorCode = ST_GE, .Value = FValue(Period.From)}, {.Field = "date", .OperatorCode = ST_LE, .Value = FValue(Period.Until)}};
		const auto Sum = [&](const FDomain& Which)
		{
			const std::vector<std::vector<FValue>> Rows = Moves.ReadGroup(Mine && Which, {}, {"product_qty:sum"});
			return Rows.empty() ? 0.0 : Rows.at(0).at(0).AsFloat();
		};
		const FDomain ToThem{{.Field = "location_dest_id.usage", .OperatorCode = ST_EQ, .Value = "customer"}};
		const FDomain Used{{.Field = "location_dest_id.usage", .OperatorCode = ST_EQ, .Value = "production"}};
		return Sum(ToThem || Used) - Sum(FDomain{{.Field = "location_id.usage", .OperatorCode = ST_EQ, .Value = "customer"}});
	}
	double DemandOf(const FRecordset& Rule, const std::string& BasedOn, int64_t Percent)
	{
		const FPeriod Period = PeriodOf(BasedOn);
		return std::max(TakenIn(Rule, Period) / NumberCutTo<double>(std::max<int64_t>(Period.Days, 1)) * NumberCutTo<double>(Percent) / 100.0, 0.0);
	}
	constexpr double LeastDemand = 1e-9;
} // namespace

FVals FReplenishRule::OpenSuggestion_Implementation()
{
	EnsureOne();
	CheckAccess(EPerm::Write);
	const std::string BasedOn(Get("min_max_based_on").AsStr());
	const int64_t Percent = Get("min_max_based_on_factor").AsInt();
	const double Demand = DemandOf(*this, BasedOn, Percent);
	const bool bAny = Demand > LeastDemand;
	const FRecordset Window = Base::Create(Env()["stock.replenishment.info"], Env().Vals({{"orderpoint_id", FValue::Ref(Id())},
	                                                                                      {"product_id", Get("product_id")},
	                                                                                      {"lead_days", FValue(Sudo().Call(Stock::DaysToArrive, 1.0))}, // access: when a rule's goods would arrive, for whoever may change it
	                                                                                      {"old_min_qty", Get("product_min_qty")},
	                                                                                      {"old_max_qty", Get("product_max_qty")},
	                                                                                      {"based_on", Get("min_max_based_on")},
	                                                                                      {"percent_factor", FValue(Percent)},
	                                                                                      {"daily_demand", FValue(Demand)},
	                                                                                      {"cover_days", FValue(bAny ? ProductMinQty / Demand : 0.0)},
	                                                                                      {"frequency_days", FValue(bAny ? (ProductMaxQty - ProductMinQty) / Demand : 0.0)}}));
	return Env().Vals({{"type", "ir.actions.act_window"}, {"name", Env().Hold(LOCTEXT("SuggestionTitle", "Min - Max Suggestion").ToString())}, {"res_model", "stock.replenishment.info"}, {"res_id", FValue(Window.Id())}, {"view_mode", "form"}, {"target", "new"}});
}

// As Odoo, to one decimal. Where nothing is asked for in a day the rule keeps its limits: Odoo makes them 0 then, which would take
// away what somebody typed.
void FReplenishSuggestion::ComputeLimits_Implementation()
{
	for (const FReplenishSuggestion& Window : *this)
	{
		const double Demand = Window.DailyDemand;
		const bool bAny = Demand > LeastDemand;
		const double Least = bAny ? RoundTo(Demand * Window.CoverDays, 0.1) : Window.OldMin.Get();
		Window.ProductMinQty = Least;
		Window.ProductMaxQty = bAny ? std::max(Least, RoundTo(Least + (Demand * Window.OrderEveryDays), 0.1)) : Window.OldMax.Get();
		const double Over = Window.CoverDays - Window.LeadDays;
		const char* const Tight = Over < -0.05 ? "short" : "just";
		Window.Set("cover", !bAny || Over > 0.05 ? "enough" : Tight);
	}
}

void FReplenishSuggestion::OnchangePeriod_Implementation()
{
	for (const FReplenishSuggestion& Window : *this)
	{
		const FRecordset Rule = Env()["stock.warehouse.orderpoint"].Browse(Window.Related("orderpoint_id").Ids());
		if (!Rule.IsEmpty())
		{
			Rule.CheckAccess(EPerm::Write); // a request may name any rule here
			Window.DailyDemand = DemandOf(Rule, std::string(Window.Get("based_on").AsStr()), Window.Get("percent_factor").AsInt());
		}
	}
}

bool FReplenishSuggestion::ActionSave_Implementation()
{
	EnsureOne();
	const FRecordset Rule = Env()["stock.warehouse.orderpoint"].Browse(Related("orderpoint_id").Ids());
	return Base::Write(Rule, Env().Vals({{"product_min_qty", Get("product_min_qty")}, {"product_max_qty", Get("product_max_qty")}, {"min_max_based_on", Get("based_on")}, {"min_max_based_on_factor", Get("percent_factor")}}));
}

#undef LOCTEXT_NAMESPACE
