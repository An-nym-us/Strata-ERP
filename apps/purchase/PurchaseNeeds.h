// Buying what is needed: the rule by which a warehouse is supplied by its vendors, the draft orders that needs are put on,
// and what buying adds to Inventory's replenishment rules (<stock/StockReplenish.h>). What the steps do is in
// PurchaseNeeds.cpp and PurchaseReplenish.cpp.
#pragma once

#include "PurchaseStock.h"

namespace Purchase
{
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
		Strata::FRecordset Price;   // the vendor's price a replenishment rule names; none: the first that fits
		Strata::FRecordset Place;   // where in the warehouse's stock it is kept in the end; none: anywhere
	};
	// Puts a need on the draft order for the product's vendor that is there, or on a new one. When nobody sells the product, moves
	// that wait for it take it from stock, and a need that nothing waits for is refused in clear words.
	// access: made as the system, whatever step raised the need; the order is a draft that only a buyer can confirm
	void BuyFor(const FNeed& Asked);
	// The vendor's price a need of so much is bought by; empty when nobody sells the product.
	Strata::FRecordset PriceFor(const Strata::FRecordset& Product, double Quantity, const Strata::FRecordset& Company);
	// The vendor's price that `Named` (a replenishment rule, a Replenish window) says to buy at, while it is one of its
	// product and the vendor is in use; or none.
	Strata::FRecordset PriceNamedBy(const Strata::FRecordset& Named);
	// The product a rule or a window is about, and those whose vendor prices are its own as well.
	Strata::FRecordset PricedWith(const Strata::FRecordset& Named);
	// Orders so much more on a line of a draft. A price its vendor charges follows the quantity, one typed by hand stays.
	void AddToLine(const Strata::FRecordset& Line, double More);
	// Hands a line of one request to another: the only way it leaves its order. The caller asked for both and keeps them.
	void GiveLineTo(const Strata::FRecordset& Line, const Strata::FRecordset& Order);
	// Adds a line to a draft for a need, filled in as any line is, at the prices of today where the order's own day is past.
	Strata::FRecordset AddNeededLine(const Strata::FRecordset& Order, Strata::FVals Values);
	// The moves that wait for what the lines bring are supplied by the receipts that now bring it, or by stock again once
	// nothing comes for them.
	void SupplyWaiting(const Strata::FRecordset& Lines);
	void LetWaitingGo(const Strata::FRecordset& Lines);
	// So much, in the product's own unit, that a line was to bring is not needed any more, for what `Document` names: taken off a
	// draft, which says so in its notes, and told to the buyer of an order that went to its vendor already, as in Odoo.
	void NeedLess(const Strata::FRecordset& Line, double Quantity, const std::string& Document);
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
//     _inherit = 'stock.warehouse.orderpoint'
//
// Whom a replenishment rule buys from: what is missing is rounded to the vendor's unit and expected after their days.
struct FBoughtByRule : Strata::TModel<FBoughtByRule>
{
	STRATA_MODEL_CLASS(FBoughtByRule)
	static constexpr auto _inherit = "stock.warehouse.orderpoint";

	Strata::FFloat QtyForecast = Float("qty_forecast").Depends({"product_id", "warehouse_id", "location_id", "product_min_qty", "product_max_qty", "supplier_id", "route_id", "replenishment_uom_id"}).DependsOnModels({"stock.quant", "stock.move", "purchase.order", "purchase.order.line", "product.supplierinfo", "res.partner"});
	Strata::FFloat QtyToOrder = Float("qty_to_order").Depends({"trigger", "qty_to_order_manual", "product_id", "warehouse_id", "location_id", "product_min_qty", "product_max_qty", "supplier_id", "route_id", "replenishment_uom_id"}).DependsOnModels({"stock.quant", "stock.move", "purchase.order", "purchase.order.line", "product.supplierinfo", "res.partner"});
	Strata::FDate DeadlineDate = Date("deadline_date").Depends({"product_id", "warehouse_id", "location_id", "product_min_qty", "supplier_id", "route_id", "replenishment_uom_id"}).DependsOnModels({"stock.quant", "stock.move", "product.supplierinfo", "res.partner"});
	Strata::FMany2one VendorId = Many2one("vendor_id", "res.partner").String("Vendor").Compute("_compute_vendor").Depends({"product_id", "warehouse_id", "qty_to_order", "supplier_id", "route_id"}).DependsOnModels({"product.supplierinfo", "res.partner"}).Help("Who it would be bought from.");
	Strata::FMany2many PricedProductIds = Many2many("priced_product_ids", "product.product").String("Products Priced Alike").Groups("purchase.group_purchase_user").Compute("_compute_priced_products").Depends({"product_id"}).Help("The product, and those whose vendor prices are its own as well.");
	Strata::FMany2one SupplierId = Many2one("supplier_id", "product.supplierinfo").String("Vendor Price").CheckCompany().Domain("[('product_id', 'in', priced_product_ids)]").OnDelete(Strata::SetNull).Groups("purchase.group_purchase_user").Help("Whom it is bought from, and at which price. Empty: the first of the product's vendors that fits.");

	STRATA_METHOD("_compute_priced_products", ComputePricedProducts)
	void ComputePricedProducts_Implementation();
	STRATA_METHOD("_compute_vendor", ComputeVendor)
	void ComputeVendor_Implementation();
	STRATA_CONSTRAINS("_check_supplier", CheckSupplier, "supplier_id", "product_id")
	void CheckSupplier_Implementation();
	STRATA_METHOD("_days_to_arrive", DaysToArrive)
	double DaysToArrive_Implementation(double Quantity);
	STRATA_METHOD("_sold_in_unit", SoldInUnit)
	Strata::FRecordset SoldInUnit_Implementation(double Quantity);
};

// class ProductReplenish(models.TransientModel):
//     _inherit = 'product.replenish'
struct FBoughtByHand : Strata::TModel<FBoughtByHand>
{
	STRATA_MODEL_CLASS(FBoughtByHand)
	static constexpr auto _inherit = "product.replenish";

	Strata::FMany2many PricedProductIds = Many2many("priced_product_ids", "product.product").String("Products Priced Alike").Groups("purchase.group_purchase_user").Compute("_compute_priced_products").Depends({"product_id"}).Help("The product, and those whose vendor prices are its own as well.");
	Strata::FMany2one SupplierId = Many2one("supplier_id", "product.supplierinfo").String("Vendor Price").Domain("[('product_id', 'in', priced_product_ids)]").OnDelete(Strata::Cascade).CheckCompany().Groups("purchase.group_purchase_user").Help("Whom to buy from. Empty: whom the warehouse's replenishment rule names, else the first of the product's vendors that fits.");

	STRATA_METHOD("_compute_priced_products", ComputePricedProducts)
	void ComputePricedProducts_Implementation();
	STRATA_ONCHANGE("_onchange_vendor", OnchangeVendor, "supplier_id")
	void OnchangeVendor_Implementation();
	// The vendor's price comes along with the need (PriceSaidFor in PurchaseNeeds.cpp).
	STRATA_METHOD("launch_replenishment", LaunchAtPrice)
	Strata::FVals LaunchAtPrice_Implementation(Strata::FSuper Super);
	STRATA_METHOD("_open_what_was_made", OpenOrder)
	Strata::FVals OpenOrder_Implementation(Strata::FSuper Super, Strata::FValue Since);
	STRATA_METHOD("_days_until_there", DaysUntilThere)
	double DaysUntilThere_Implementation();
};

// class ProductProduct(models.Model):
//     _inherit = 'product.product'
//
// What requests for quotation ask for of a product, and how long its first vendor takes.
struct FBoughtProduct : Strata::TModel<FBoughtProduct>
{
	STRATA_MODEL_CLASS(FBoughtProduct)
	static constexpr auto _inherit = "product.product";

	STRATA_METHOD("_asked_for_at", AskedForAt)
	double AskedForAt_Implementation(Strata::FSuper Super, Strata::FRecordset Place);
	STRATA_METHOD("_days_to_warehouse", DaysToWarehouse)
	double DaysToWarehouse_Implementation(Strata::FRecordset Warehouse);
};
