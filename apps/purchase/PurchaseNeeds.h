// Buying what is needed: the rule by which a warehouse is supplied by its vendors, the draft orders that needs are put on,
// and the least and the most a warehouse should have of a product. What the steps do is in PurchaseNeeds.cpp and
// PurchaseReplenish.cpp.
#pragma once

#include "PurchaseStock.h"

#define LOCTEXT_NAMESPACE "Purchase"

namespace Purchase
{
	inline constexpr Strata::TMethod<bool()> Replenish{"action_replenish"};

	// So much of a product that somebody needs, to be bought.
	struct FNeed
	{
		Strata::FRecordset Product;
		double Quantity = 0; // in the product's own unit
		Strata::FDatetimeValue By{};
		Strata::FRecordset ReceiptType;
		Strata::FRecordset Company;
		std::string Document;       // what asks for it, in words
		Strata::FRecordset Waiting; // the moves that take the goods on once they are here
	};
	// Puts a need on the draft order for the product's vendor that is there, or on a new one. When nobody sells the product, moves
	// that wait for it take it from stock, and a need that nothing waits for is refused in clear words.
	// access: made as the system, whatever step raised the need; the order is a draft that only a buyer can confirm
	void BuyFor(const FNeed& Need);
	// The vendor's price a need of so much is bought by; empty when nobody sells the product.
	Strata::FRecordset PriceFor(const Strata::FRecordset& Product, double Quantity, const Strata::FRecordset& Company);
	// Orders so much more on a line of a draft. A price its vendor charges follows the quantity, one typed by hand stays.
	void AddToLine(const Strata::FRecordset& Line, double More);
	// Adds a line to a draft for a need, filled in as any line is, at the prices of today where the order's own day is past.
	Strata::FRecordset AddNeededLine(const Strata::FRecordset& Order, Strata::FVals Values);
	// The moves that wait for what the lines bring are supplied by the receipts that now bring it, or by stock again once
	// nothing comes for them.
	void SupplyWaiting(const Strata::FRecordset& Lines);
	void LetWaitingGo(const Strata::FRecordset& Lines);
	// So much, in the product's own unit, that a line was to bring is not needed any more, for what `Document` names: taken off a
	// draft, which says so in its notes, and told to the buyer of an order that went to its vendor already, as in Odoo.
	void NeedLess(const Strata::FRecordset& Line, double Quantity, const std::string& Document);
	// Orders at once what runs low because these confirmed moves take goods out of a warehouse, by the rules left to themselves,
	// as Odoo's _trigger_scheduler; what cannot be ordered is told on its rule and holds up nothing.
	// access: as the system, like every day's look at the rules; what is bought is a draft that only a buyer can confirm
	void ReplenishAfter(const Strata::FRecordset& Moves);
} // namespace Purchase

// class StockRule(models.Model):
//     _inherit = 'stock.rule'
struct FPurchaseRule : Strata::TModel<FPurchaseRule>
{
	STRATA_MODEL_CLASS(FPurchaseRule)
	static constexpr auto _inherit = "stock.rule";

	Strata::FSelection Action = Selection("action").SelectionAdd({{"buy", "Buy"}});
};

// class StockWarehouse(models.Model):
//     _inherit = 'stock.warehouse'
//
// Whether what a warehouse lacks is bought: it then has a rule in the route "Buy".
struct FPurchaseWarehouse : Strata::TModel<FPurchaseWarehouse>
{
	STRATA_MODEL_CLASS(FPurchaseWarehouse)
	static constexpr auto _inherit = "stock.warehouse";

	Strata::FBoolean BuyToResupply = Boolean("buy_to_resupply").String("Buy to Resupply").Default(true).Help("What is needed here and not in stock is put on a draft order for the product's vendor.");

	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// The same for every warehouse there is: run when Purchase is installed or upgraded (data/purchase_data.xml).
	STRATA_METHOD("_apply_buy_rules", ApplyBuyRules)
	void ApplyBuyRules_Implementation();
};

// class StockMove(models.Model):
//     _inherit = 'stock.move'
//
// A need answered by a rule that buys is no move: it is put on an order, whose receipt brings the goods.
struct FNeedMove : Strata::TModel<FNeedMove>
{
	STRATA_MODEL_CLASS(FNeedMove)
	static constexpr auto _inherit = "stock.move";

	Strata::FMany2one CreatedPurchaseLineId = Many2one("created_purchase_line_id", "purchase.order.line").String("Bought by").Index().Readonly().Copy(false).OnDelete(Strata::SetNull);

	STRATA_METHOD("_action_confirm", ActionConfirm)
	void ActionConfirm_Implementation(Strata::FSuper Super);
	// What is left of a move waits for the same order line.
	STRATA_METHOD("_part_values", KeepOrderOfRest)
	Strata::FVals KeepOrderOfRest_Implementation(Strata::FSuper Super, Strata::FVals Values);
	// A move bought for that asks for less, or is cancelled, needs less of what is bought.
	STRATA_METHOD("write", BuyLessOnWrite)
	bool BuyLessOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("_stock_after_cancel", BuyLessAfterCancel)
	void BuyLessAfterCancel_Implementation(Strata::FSuper Super);
};

// class StockWarehouseOrderpoint(models.Model):
//     _name = 'stock.warehouse.orderpoint'
//
// The least and the most a warehouse should have of a product.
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
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Related("warehouse_id.company_id").Store().Index();
	Strata::FSelection Trigger = Selection("trigger", {{"auto", "Auto"}, {"manual", "Manual"}}).String("Trigger").Default("auto").Required().Help("Auto: looked at whenever goods are asked for, and every day. Manual: only when somebody presses Order.");
	Strata::FFloat ProductMinQty = Float("product_min_qty").String("Min Quantity").Digits(Stock::QuantityDigits).Default(0.0).Required().Help("When less than this is forecasted, more is ordered.");
	Strata::FFloat ProductMaxQty = Float("product_max_qty").String("Max Quantity").Digits(Stock::QuantityDigits).Default(0.0).Required().Help("As much is ordered as brings the forecast up to this.");
	Strata::FFloat QtyForecast = Float("qty_forecast").String("Forecast").Digits(Stock::QuantityDigits).Compute("_compute_quantities").Depends({"product_id", "warehouse_id", "product_min_qty", "product_max_qty"}).DependsOnModels({"stock.quant", "stock.move", "purchase.order", "purchase.order.line", "product.supplierinfo"}).Help("On hand, with what is to come in, what is asked for on draft orders, and less what is to go out.");
	Strata::FFloat QtyToOrder = Float("qty_to_order").String("To Order").Digits(Stock::QuantityDigits).Compute("_compute_quantities").Depends({"product_id", "warehouse_id", "product_min_qty", "product_max_qty"}).DependsOnModels({"stock.quant", "stock.move", "purchase.order", "purchase.order.line", "product.supplierinfo"});
	Strata::FMany2one VendorId = Many2one("vendor_id", "res.partner").String("Vendor").Compute("_compute_quantities").Depends({"product_id", "warehouse_id", "product_min_qty", "product_max_qty"}).DependsOnModels({"stock.quant", "stock.move", "purchase.order", "purchase.order.line", "product.supplierinfo"}).Help("Who it would be bought from.");

	Strata::FConstraint OnePerProduct = UniqueKey("product_warehouse_uniq", {"product_id", "warehouse_id"}, "A warehouse has one replenishment rule for each product.");
	Strata::FConstraint LeastNotNegative = Check("product_min_qty_not_negative", Strata::FDomain{{.Field = "product_min_qty", .OperatorCode = ST_GE, .Value = 0.0}}, "The least quantity cannot be less than nothing.");

	Strata::FRecordRule CompanyRule = Rule("stock_warehouse_orderpoint_company_rule", LOCTEXT("RuleOrderpointCompany", "Replenishment rules of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();

	STRATA_METHOD("_default_warehouse", DefaultWarehouse)
	Strata::FValue DefaultWarehouse_Implementation();
	STRATA_METHOD("_compute_quantities", ComputeQuantities)
	void ComputeQuantities_Implementation();
	STRATA_CONSTRAINS("_check_limits", CheckLimits, "product_min_qty", "product_max_qty")
	void CheckLimits_Implementation();
	STRATA_CONSTRAINS("_check_product", CheckProduct, "product_id")
	void CheckProduct_Implementation();
	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// Asks the rules of the warehouse for what is missing: bought, or brought from another warehouse.
	STRATA_METHOD("action_replenish", ActionReplenish)
	bool ActionReplenish_Implementation();
	STRATA_METHOD("_cron_replenish", CronReplenish)
	void CronReplenish_Implementation();
};

#undef LOCTEXT_NAMESPACE
