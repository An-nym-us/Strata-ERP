// The least and the most a warehouse should have of a product, and asking for more by hand: whatever brings the goods, another
// warehouse, a vendor (apps/purchase adds that) or manufacturing. What the steps do is in StockReplenish.cpp.
#pragma once

#include "StockScreens.h"

#define LOCTEXT_NAMESPACE "Stock"

namespace Stock
{
	// Has a rule followed now, for other apps and tests to call.
	inline constexpr Strata::TMethod<bool()> Replenish{"action_replenish"};
	// Orders at once what runs low because these confirmed moves take goods out of a warehouse, by the rules left to themselves,
	// as Odoo's _trigger_scheduler; what cannot be ordered is told on its rule and holds up nothing.
	inline constexpr Strata::TMethod<void()> ReplenishAfter{"_replenish_after"};

	// What only the app that brings the goods knows, asked of a rule, a Replenish window and a product (their methods below).
	inline constexpr Strata::TMethod<double(double)> DaysToArrive{"_days_to_arrive"};
	inline constexpr Strata::TMethod<Strata::FRecordset(double)> SoldInUnit{"_sold_in_unit"};
	inline constexpr Strata::TMethod<double()> DaysUntilThere{"_days_until_there"};
	inline constexpr Strata::TMethod<Strata::FVals(Strata::FValue)> OpenMade{"_open_what_was_made"};
	inline constexpr Strata::TMethod<double(Strata::FRecordset)> AskedForAt{"_asked_for_at"};
	inline constexpr Strata::TMethod<double(Strata::FRecordset)> DaysToWarehouse{"_days_to_warehouse"};

	// Opens a record for whoever may read it; for others the window only closes.
	inline Strata::FVals OpenIfSeen(const Strata::FEnv& Env, const char* Model, st_id Id)
	{
		try
		{
			Env[Model].Browse({Id}).CheckAccess(Strata::EPerm::Read);
		}
		catch (const Strata::FAccessError&)
		{
			return Env.Vals({{"type", "ir.actions.act_window_close"}});
		}
		return Env.Vals({{"type", "ir.actions.act_window"}, {"res_model", Model}, {"res_id", Strata::FValue(Id)}, {"view_mode", "form"}});
	}
	// The same day so many months later (or earlier), or the last of that month.
	Strata::FDateValue MonthsAfter(const Strata::FDateValue& Day, int Months);
} // namespace Stock

// class ResConfigSettings(models.TransientModel):
//     _inherit = 'res.config.settings'
struct FReplenishSettings : Strata::TExtend<FReplenishSettings, FStockSettings>
{
	STRATA_MODEL_CLASS(FReplenishSettings)
	Strata::FFloat HorizonDays = Float("horizon_days").String("Replenishment Horizon").Digits(0).Default(365.0).Help("How many days beyond the delivery time replenishment looks ahead. What is asked for later than that is not ordered yet.");
};

// class ProductProduct(models.Model):
//     _inherit = 'product.product'
//
// What is asked for of a product that no move brings yet, and how long it takes to a warehouse: nothing, until an app that
// brings goods says otherwise (Purchase's requests, a vendor's days).
struct FReplenishedProduct : Strata::TExtend<FReplenishedProduct, FProductProduct>
{
	STRATA_MODEL_CLASS(FReplenishedProduct)
	STRATA_METHOD("_asked_for_at", AskedForAt)
	double AskedForAt_Implementation(Strata::FRecordset /*Place*/) noexcept(false)
	{
		return 0.0;
	}
	STRATA_METHOD("_days_to_warehouse", DaysToWarehouse)
	double DaysToWarehouse_Implementation(Strata::FRecordset /*Warehouse*/) noexcept(false)
	{
		return 0.0;
	}
};

// class StockMove(models.Model):
//     _inherit = 'stock.move'
//
// A confirmed move that takes goods out has the rules of what it takes looked at.
struct FReplenishMove : Strata::TExtend<FReplenishMove, FStockMove>
{
	STRATA_MODEL_CLASS(FReplenishMove)
	STRATA_METHOD("_action_confirm", ActionConfirm)
	void ActionConfirm_Implementation(Strata::FSuper Super);
	STRATA_METHOD("_replenish_after", ReplenishAfter)
	void ReplenishAfter_Implementation();
};

// class StockWarehouseOrderpoint(models.Model):
//     _name = 'stock.warehouse.orderpoint'
//
// The least and the most a warehouse should have of a product, in its whole stock or at one place of it.
struct FReplenishRule : Strata::TModel<FReplenishRule>
{
	STRATA_MODEL_CLASS(FReplenishRule)
	static constexpr auto _name = "stock.warehouse.orderpoint";
	static constexpr auto _description = "Minimum Inventory Rule";
	static constexpr auto _inherit = "mail.thread, mail.activity.mixin";
	static constexpr auto _order = "warehouse_id, product_id, id";

	Strata::FChar Name = Char("name").String("Name").Readonly().Copy(false).Required().Default("New");
	Strata::FBoolean Active = Boolean("active").String("Active").Default(true);
	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product").Domain("[('type', '=', 'consu'), ('is_storable', '=', True)]").Required().Index().OnDelete(Strata::Cascade).CheckCompany();
	Strata::FMany2one ProductUom = Many2one("product_uom", "uom.uom").String("Unit").Related("product_id.uom_id");
	Strata::FMany2one WarehouseId = Many2one("warehouse_id", "stock.warehouse").String("Warehouse").Required().DefaultFrom("_default_warehouse").OnDelete(Strata::Cascade);
	// The warehouse's stock as a whole, until a place in it is named: a shelf may have a least and a most of its own.
	Strata::FMany2one LocationId = Many2one("location_id", "stock.location").String("Location").Compute("_compute_location").Depends({"warehouse_id"}).Store().Readonly(false).Index().Domain("[('usage', '=', 'internal'), ('warehouse_id', '=', warehouse_id)]").CheckCompany().OnDelete(Strata::Cascade);
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Related("warehouse_id.company_id").Store().Index();
	Strata::FSelection Trigger = Selection("trigger", {{"auto", "Auto"}, {"manual", "Manual"}}).String("Trigger").Default("auto").Required().Help("Auto: looked at whenever goods are asked for, and every day. Manual: only when somebody presses Order.");
	Strata::FFloat ProductMinQty = Float("product_min_qty").String("Min Quantity").Digits(Stock::QuantityDigits).Default(0.0).Required().Help("When less than this is forecasted, more is ordered.");
	Strata::FFloat ProductMaxQty = Float("product_max_qty").String("Max Quantity").Digits(Stock::QuantityDigits).Default(0.0).Required().Help("As much is ordered as brings the forecast up to this.");
	Strata::FFloat QtyForecast = Float("qty_forecast").String("Forecast").Digits(Stock::QuantityDigits).Compute("_compute_quantities").Depends({"product_id", "warehouse_id", "location_id", "product_min_qty", "product_max_qty", "route_id", "replenishment_uom_id"}).DependsOnModels({"stock.quant", "stock.move"}).Help("On hand, with what is to come in, what is asked for on draft orders, and less what is to go out.");
	Strata::FFloat QtyToOrder = Float("qty_to_order").String("To Order").Digits(Stock::QuantityDigits).Compute("_compute_quantities").Inverse("_inverse_qty_to_order").Depends({"trigger", "qty_to_order_manual", "product_id", "warehouse_id", "location_id", "product_min_qty", "product_max_qty", "route_id", "replenishment_uom_id"}).DependsOnModels({"stock.quant", "stock.move"}).Help("Up to the most there should be, once there is less than the least. Of a manual rule another number may be typed: the next Order asks for that.");
	Strata::FFloat QtyToOrderManual = Float("qty_to_order_manual").String("To Order, Typed").Digits(Stock::QuantityDigits).Default(0.0).Copy(false);
	Strata::FDate DeadlineDate = Date("deadline_date").String("Deadline").Compute("_compute_deadline").Depends({"product_id", "warehouse_id", "location_id", "product_min_qty", "route_id", "replenishment_uom_id"}).DependsOnModels({"stock.quant", "stock.move"}).Help("The last day to order, for the goods to be there before less than the least is left.");

	Strata::FMany2one RouteId = Many2one("route_id", "stock.route").String("Route").Domain("[('product_selectable', '=', True)]").CheckCompany().OnDelete(Strata::SetNull).Help("How what is missing is brought. Empty: as the product's own routes say.");
	Strata::FMany2one ReplenishmentUomId = Many2one("replenishment_uom_id", "uom.uom").String("Multiple").Domain("[('category_id', '=', product_uom_category_id)]").OnDelete(Strata::Restrict).Help("What is ordered is rounded up to whole ones of this unit. Empty: to the unit it is sold in, where a vendor sells it.");
	Strata::FMany2one ProductUomCategoryId = Many2one("product_uom_category_id", "uom.category").String("Kind of Unit").Related("product_id.uom_id.category_id");
	Strata::FBoolean ByForecast = Boolean("by_forecast").String("From the Forecast").Default(false).Readonly().Copy(false).Help("Made because the warehouse would run short of the product, and gone once it does not.");
	Strata::FSelection MinMaxBasedOn = Selection("min_max_based_on", {{"one_week", "Last 7 days"}, {"one_month", "Last 30 days"}, {"three_months", "Last 3 months"}, {"one_year", "Last 12 months"}, {"last_year", "Same month last year"}, {"last_year_2", "Next month last year"}, {"last_year_3", "After next month last year"}, {"last_year_quarter", "Last year quarter"}}).String("Limits Based on").Default("one_month").Required();
	Strata::FInteger MinMaxFactor = Integer("min_max_based_on_factor").String("Limits, Percent").Default(100).Required();
	Strata::FDate SnoozedUntil = Date("snoozed_until").String("Snoozed Until").Copy(false).Help("The rule is not shown among those to look at before this day.");

	Strata::FConstraint OnePerProduct = UniqueKey("product_location_uniq", {"product_id", "location_id"}, "A location has one replenishment rule for each product.");
	Strata::FConstraint LeastNotNegative = Check("product_min_qty_not_negative", Strata::FDomain{{.Field = "product_min_qty", .OperatorCode = ST_GE, .Value = 0.0}}, "The least quantity cannot be less than nothing.");

	Strata::FRecordRule CompanyRule = Rule("stock_warehouse_orderpoint_company_rule", LOCTEXT("RuleOrderpointCompany", "Replenishment rules of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global().Formerly("purchase.stock_warehouse_orderpoint_company_rule");

	STRATA_METHOD("_default_warehouse", DefaultWarehouse)
	Strata::FValue DefaultWarehouse_Implementation();
	Strata::FConstraint TypedNotNegative = Check("qty_to_order_manual_not_negative", Strata::FDomain{{.Field = "qty_to_order_manual", .OperatorCode = ST_GE, .Value = 0.0}}, "Less than nothing cannot be ordered.");

	STRATA_METHOD("_inverse_qty_to_order", InverseToOrder)
	void InverseToOrder_Implementation();
	STRATA_METHOD("_compute_quantities", ComputeQuantities)
	void ComputeQuantities_Implementation();
	// Opens the window that suggests the limits (StockSuggest.h).
	STRATA_METHOD("action_replenishment_info", OpenSuggestion)
	Strata::FVals OpenSuggestion_Implementation();
	STRATA_METHOD("_compute_deadline", ComputeDeadline)
	void ComputeDeadline_Implementation();
	STRATA_METHOD("_compute_location", ComputeLocation)
	void ComputeLocation_Implementation();
	STRATA_CONSTRAINS("_check_place", CheckPlace, "location_id", "warehouse_id")
	void CheckPlace_Implementation();
	STRATA_CONSTRAINS("_check_limits", CheckLimits, "product_min_qty", "product_max_qty")
	void CheckLimits_Implementation();
	STRATA_CONSTRAINS("_check_product", CheckProduct, "product_id")
	void CheckProduct_Implementation();
	STRATA_CONSTRAINS("_check_multiple", CheckMultiple, "product_id", "replenishment_uom_id")
	void CheckMultiple_Implementation();
	STRATA_CONSTRAINS("_check_snooze", CheckSnooze, "snoozed_until", "trigger")
	void CheckSnooze_Implementation();
	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", AskLinksOnWrite)
	bool AskLinksOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// Asks the rules of the warehouse for what is missing: bought, or brought from another warehouse.
	STRATA_METHOD("action_replenish", ActionReplenish)
	bool ActionReplenish_Implementation();
	// The same, and from now on by itself.
	STRATA_METHOD("action_replenish_auto", ActionAutomate)
	bool ActionAutomate_Implementation();
	// Opens the rules, with one for every product that a warehouse would run short of and nobody made a rule for.
	STRATA_METHOD("action_open_orderpoints", OpenRules)
	Strata::FVals OpenRules_Implementation();
	// Opens the window that asks until when these rules are not to be shown.
	STRATA_METHOD("open_snooze", OpenSnooze)
	Strata::FVals OpenSnooze_Implementation();
	STRATA_METHOD("_cron_replenish", CronReplenish)
	void CronReplenish_Implementation();
	// How many days so much of it takes to be there once it is asked for, and the unit it is sold in: nothing is known of
	// either here, Purchase says both of a vendor.
	STRATA_METHOD("_days_to_arrive", DaysToArrive)
	double DaysToArrive_Implementation(double /*Quantity*/) noexcept(false)
	{
		return 0.0;
	}
	STRATA_METHOD("_sold_in_unit", SoldInUnit)
	Strata::FRecordset SoldInUnit_Implementation(double /*Quantity*/)
	{
		return Env()["uom.uom"];
	}
};

// class ProductReplenish(models.TransientModel):
//     _name = 'product.replenish'
//
// So much of a product that a person has ordered for a warehouse now, whatever its rules say.
struct FReplenishProduct : Strata::TModel<FReplenishProduct>
{
	STRATA_MODEL_CLASS(FReplenishProduct)
	static constexpr auto _name = "product.replenish";
	static constexpr auto _description = "Product Replenish";
	static constexpr auto _rec_name = "product_id";
	static constexpr bool _transient = true;

	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product").Domain("[('type', '=', 'consu')]").Required().OnDelete(Strata::Cascade).CheckCompany();
	Strata::FMany2one WarehouseId = Many2one("warehouse_id", "stock.warehouse").String("Warehouse").Required().DefaultFrom("_default_warehouse").OnDelete(Strata::Cascade);
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Related("warehouse_id.company_id");
	Strata::FFloat Forecasted = Float("forecasted_quantity").String("Forecasted").Digits(Stock::QuantityDigits).Default(0.0).Help("What the warehouse will have once all that is under way came and went.");
	Strata::FFloat Quantity = Float("quantity").String("Quantity").Digits(Stock::QuantityDigits).Default(1.0).Required();
	Strata::FMany2one UomId = Many2one("uom_id", "uom.uom").String("Unit").Domain("[('category_id', '=', uom_category_id)]").OnDelete(Strata::Cascade);
	Strata::FMany2one UomCategoryId = Many2one("uom_category_id", "uom.category").String("Kind of Unit").Related("product_id.uom_id.category_id");
	Strata::FDatetime DatePlanned = Datetime("date_planned").String("Scheduled Date").Help("When the goods are to be here. Follows the time they take to come until it is changed.");
	Strata::FMany2one RouteId = Many2one("route_id", "stock.route").String("Route").Domain("[('product_selectable', '=', True)]").OnDelete(Strata::Cascade).CheckCompany().Help("How they get here. Empty: as the product's own routes say.");

	Strata::FRecordRule OwnRule = Rule("product_replenish_own_rule", LOCTEXT("RuleOwnReplenish", "The user's own words about what to order"), Strata::FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).Global();

	STRATA_METHOD("create", AskLinksOnCreate)
	Strata::FRecordset AskLinksOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", AskLinksOnWrite)
	bool AskLinksOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("_default_warehouse", DefaultWarehouse)
	Strata::FValue DefaultWarehouse_Implementation();
	STRATA_ONCHANGE("_onchange_goods", OnchangeGoods, "product_id", "warehouse_id")
	void OnchangeGoods_Implementation();
	STRATA_ONCHANGE("_onchange_arrival", OnchangeArrival, "product_id", "warehouse_id", "quantity", "uom_id")
	void OnchangeArrival_Implementation();
	// Has the goods bought or brought, and opens what was made for it when the user may see that.
	STRATA_METHOD("launch_replenishment", LaunchReplenishment)
	Strata::FVals LaunchReplenishment_Implementation();
	// What was made since that moment for what the window asked for: its transfer. Purchase opens the order.
	STRATA_METHOD("_open_what_was_made", OpenMade)
	Strata::FVals OpenMade_Implementation(Strata::FValue Since);
	// How many days what it asks for takes to come: nothing is known of that here, Purchase says it of a vendor.
	STRATA_METHOD("_days_until_there", DaysUntilThere)
	double DaysUntilThere_Implementation() noexcept(false)
	{
		return 0.0;
	}
};

// class StockOrderpointSnooze(models.TransientModel):
//     _name = 'stock.orderpoint.snooze'
//
// Until when replenishment rules left to people are not to be shown among those to look at.
struct FReplenishSnooze : Strata::TModel<FReplenishSnooze>
{
	STRATA_MODEL_CLASS(FReplenishSnooze)
	static constexpr auto _name = "stock.orderpoint.snooze";
	static constexpr auto _description = "Snooze Replenishment Rules";
	static constexpr bool _transient = true;

	Strata::FMany2many OrderpointIds = Many2many("orderpoint_ids", "stock.warehouse.orderpoint").String("Rules").Readonly();
	Strata::FSelection PredefinedDate = Selection("predefined_date", {{"day", "1 Day"}, {"week", "1 Week"}, {"month", "1 Month"}, {"custom", "Custom"}}).String("Snooze For").Required().Default("day");
	Strata::FDate SnoozedUntil = Date("snoozed_until").String("Snooze Date");

	Strata::FRecordRule OwnRule = Rule("stock_orderpoint_snooze_own_rule", LOCTEXT("RuleOwnSnooze", "The user's own words about how long to wait"), Strata::FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).Global();

	STRATA_ONCHANGE("_onchange_predefined_date", OnchangeDate, "predefined_date")
	void OnchangeDate_Implementation();
	STRATA_METHOD("action_snooze", ActionSnooze)
	bool ActionSnooze_Implementation();
};

#undef LOCTEXT_NAMESPACE
