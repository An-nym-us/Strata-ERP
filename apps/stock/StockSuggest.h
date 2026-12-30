// The window that suggests the least and the most of a replenishment rule, from how much of the product is asked for in a day.
#pragma once

#include "StockReplenish.h"

#define LOCTEXT_NAMESPACE "Stock"

// class StockReplenishmentInfo(models.TransientModel):
//     _name = 'stock.replenishment.info'
//
// What customers took in a day over a period, and the limits a rule needs for that to last. Which rule it is about, and what is
// so of it, is written by the rule's own button alone.
struct FReplenishSuggestion : Strata::TModel<FReplenishSuggestion>
{
	STRATA_MODEL_CLASS(FReplenishSuggestion)
	static constexpr auto _name = "stock.replenishment.info";
	static constexpr auto _description = "Min - Max Suggestion";
	static constexpr auto _rec_name = "product_id";
	static constexpr bool _transient = true;

	Strata::FMany2one OrderpointId = Many2one("orderpoint_id", "stock.warehouse.orderpoint").String("Rule").Readonly().OnDelete(Strata::Cascade);
	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product").Readonly().OnDelete(Strata::Cascade);
	Strata::FMany2one ProductUom = Many2one("product_uom", "uom.uom").String("Unit").Related("product_id.uom_id");
	Strata::FFloat LeadDays = Float("lead_days").String("Days to Arrive").Digits(1).Readonly().Help("From ordering to having the goods, as far as that is known.");
	Strata::FFloat OldMin = Float("old_min_qty").String("Min Now").Digits(Stock::QuantityDigits).Readonly();
	Strata::FFloat OldMax = Float("old_max_qty").String("Max Now").Digits(Stock::QuantityDigits).Readonly();

	Strata::FSelection BasedOn = Selection("based_on", {{"one_week", "Last 7 days"}, {"one_month", "Last 30 days"}, {"three_months", "Last 3 months"}, {"one_year", "Last 12 months"}, {"last_year", "Same month last year"}, {"last_year_2", "Next month last year"}, {"last_year_3", "After next month last year"}, {"last_year_quarter", "Last year quarter"}}).String("Based on").Required().Default("one_month");
	Strata::FInteger PercentFactor = Integer("percent_factor").String("Percent").Default(100).Required().Help("120 for a fifth more than in that time.");
	Strata::FFloat DailyDemand = Float("daily_demand").String("Demand per Day").Default(0.0).Help("What customers were sent or are waiting for in that time, less what they brought back, for each day of it. Another number may be typed.");
	Strata::FFloat CoverDays = Float("cover_days").String("Min Covers (Days)").Default(0.0).Help("How long the least lasts at that demand. It should be longer than new goods take to arrive.");
	Strata::FFloat OrderEveryDays = Float("frequency_days").String("Order Every (Days)").Default(0.0).Help("How long what lies between the least and the most lasts.");
	Strata::FFloat ProductMinQty = Float("product_min_qty").String("Min Quantity").Digits(Stock::QuantityDigits).Compute("_compute_limits").Depends({"daily_demand", "cover_days", "frequency_days", "old_min_qty", "old_max_qty"});
	Strata::FFloat ProductMaxQty = Float("product_max_qty").String("Max Quantity").Digits(Stock::QuantityDigits).Compute("_compute_limits").Depends({"daily_demand", "cover_days", "frequency_days", "old_min_qty", "old_max_qty"});
	Strata::FSelection Cover = Selection("cover", {{"enough", "Lasts until goods arrive"}, {"just", "Just lasts until goods arrive"}, {"short", "Runs out before goods arrive"}}).String("The Minimum").Compute("_compute_limits").Depends({"daily_demand", "cover_days", "lead_days"});

	Strata::FConstraint NothingNegative = Check("nothing_negative", Strata::FDomain{{.Field = "percent_factor", .OperatorCode = ST_GE, .Value = 0}, {.Field = "daily_demand", .OperatorCode = ST_GE, .Value = 0.0}, {.Field = "cover_days", .OperatorCode = ST_GE, .Value = 0.0}, {.Field = "frequency_days", .OperatorCode = ST_GE, .Value = 0.0}}, "Demand, percent and days cannot be less than nothing.");

	Strata::FRecordRule OwnRule = Rule("stock_replenishment_info_own_rule", LOCTEXT("RuleOwnSuggestion", "The user's own look at a rule's limits"), Strata::FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).Global();

	STRATA_METHOD("_compute_limits", ComputeLimits)
	void ComputeLimits_Implementation();
	STRATA_ONCHANGE("_onchange_period", OnchangePeriod, "based_on", "percent_factor")
	void OnchangePeriod_Implementation();
	// Gives the rule the limits, and keeps what they were based on for the next look.
	STRATA_METHOD("action_save", ActionSave)
	bool ActionSave_Implementation();
};

#undef LOCTEXT_NAMESPACE
