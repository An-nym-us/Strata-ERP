// The forecast of a product: what is there, what comes and goes on which day, and when it runs out. A question with its
// product, warehouse and time ahead, and the answer's days. How it is worked out is in StockForecast.cpp.
#pragma once

#include "StockScreens.h"

#define LOCTEXT_NAMESPACE "Stock"

namespace Stock
{
	// Answers the question: writes its figures and its days anew.
	inline constexpr Strata::TMethod<void()> WorkOutForecast{"action_forecast"};
} // namespace Stock

// Odoo's forecasted report (stock.forecasted_product_product) with its chart (report.stock.quantity). Open moves count on
// their planned day, those that are late today; drafts count nowhere, as in the product's own figures.
struct FStockForecast : Strata::TModel<FStockForecast>
{
	STRATA_MODEL_CLASS(FStockForecast)
	static constexpr auto _name = "stock.forecast";
	static constexpr auto _description = "Stock Forecast";
	static constexpr bool _transient = true;

	Strata::FChar Name = Char("name").String("Name").Related("product_id.name").Readonly();
	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product").Required().Domain("[('type', '=', 'consu'), ('is_storable', '=', True)]").OnDelete(Strata::Cascade);
	Strata::FMany2one WarehouseId = Many2one("warehouse_id", "stock.warehouse").String("Warehouse").OnDelete(Strata::Cascade).Help("Empty: all of your companies' warehouses together.");
	Strata::FSelection DaysAhead = Selection("days_ahead", {{"30", "30 Days"}, {"90", "90 Days"}, {"365", "One Year"}}).String("Look Ahead").Required().Default("30");
	Strata::FMany2one UomId = Many2one("uom_id", "uom.uom").String("Unit").Related("product_id.uom_id").Readonly();
	Strata::FDatetime WorkedOutAt = Datetime("worked_out_at").String("Worked Out").Readonly();

	Strata::FFloat OnHand = Float("quantity_on_hand").String("On Hand").Digits(Stock::QuantityDigits).Readonly();
	Strata::FFloat Incoming = Float("incoming_qty").String("Incoming").Digits(Stock::QuantityDigits).Readonly().Help("All that open moves will bring, however far ahead.");
	Strata::FFloat Outgoing = Float("outgoing_qty").String("Outgoing").Digits(Stock::QuantityDigits).Readonly().Help("All that open moves will take, however far ahead.");
	Strata::FFloat Forecasted = Float("virtual_available").String("Forecasted").Digits(Stock::QuantityDigits).Readonly().Help("On hand, with all that comes in and without all that goes out.");
	Strata::FFloat Lowest = Float("lowest_quantity").String("Lowest").Digits(Stock::QuantityDigits).Readonly().Help("The least there will be at the end of a day in this time. Below zero: so much is missing.");
	Strata::FDate RunsOutOn = Date("runs_out_on").String("Runs Out On").Readonly().Help("The first day at whose end there is nothing left.");
	Strata::FJson Bars = Json("bars").String("What There Will Be").Compute("_compute_bars").Depends({"line_ids", "line_ids.date", "line_ids.balance"});
	Strata::FOne2many LineIds = One2many("line_ids", "stock.forecast.line", "forecast_id").String("Every Day").Readonly();
	Strata::FOne2many ChangeIds = One2many("change_ids", "stock.forecast.line").String("Days With Moves").Compute("_compute_changes").Depends({"line_ids", "line_ids.incoming_qty", "line_ids.outgoing_qty"});

	Strata::FRecordRule OwnRule = Rule("stock_forecast_own_rule", LOCTEXT("RuleForecastOwn", "The user's own forecasts"), Strata::FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).Global();

	STRATA_METHOD("_compute_bars", ComputeBars)
	void ComputeBars_Implementation();
	STRATA_METHOD("_compute_changes", ComputeChanges)
	void ComputeChanges_Implementation();
	STRATA_METHOD("create", CheckOnCreate)
	Strata::FRecordset CheckOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", CheckOnWrite)
	bool CheckOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("action_forecast", WorkOut)
	void WorkOut_Implementation();
};

struct FStockForecastLine : Strata::TModel<FStockForecastLine>
{
	STRATA_MODEL_CLASS(FStockForecastLine)
	static constexpr auto _name = "stock.forecast.line";
	static constexpr auto _description = "Stock Forecast: one day";
	static constexpr auto _order = "date, id";
	static constexpr auto _rec_name = "date";
	static constexpr bool _transient = true;

	Strata::FMany2one ForecastId = Many2one("forecast_id", "stock.forecast").String("Forecast").Required().Index().OnDelete(Strata::Cascade);
	Strata::FDate Day = Date("date").String("Day").Required();
	Strata::FFloat Incoming = Float("incoming_qty").String("Coming In").Digits(Stock::QuantityDigits);
	Strata::FFloat Outgoing = Float("outgoing_qty").String("Going Out").Digits(Stock::QuantityDigits);
	Strata::FFloat Balance = Float("balance").String("There at Its End").Digits(Stock::QuantityDigits);

	Strata::FRecordRule OwnRule = Rule("stock_forecast_line_own_rule", LOCTEXT("RuleForecastLineOwn", "The days of the user's own forecasts"), Strata::FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).Global();
};

// class ProductProduct(models.Model):
//     _inherit = 'product.product'
struct FForecastOfProduct : Strata::TExtend<FForecastOfProduct, FStockProductFigures>
{
	STRATA_MODEL_CLASS(FForecastOfProduct)
	Strata::FBoolean CountsStock = Boolean("counts_stock").String("Stock Is Counted").Compute("_compute_counts_stock").Depends({"type", "store_by"}).Help("Whether it is kept how many there are: only then can they be counted, or run out.");

	STRATA_METHOD("_compute_counts_stock", ComputeCountsStock)
	void ComputeCountsStock_Implementation();
	// The button on a product: its forecast, worked out, for the warehouse the context names or for all.
	STRATA_METHOD("action_product_forecast_report", OpenForecast)
	Strata::FVals OpenForecast_Implementation();
};

#undef LOCTEXT_NAMESPACE
