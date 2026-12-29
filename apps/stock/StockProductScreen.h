// What a product and a category have on their own screens beside their stock: tags, the panel with messages and notes, the
// words for whoever receives or sends the product, how long a customer waits, and how many putaway rules and products
// there are to go on to. Typed anywhere, a product is found by its reference and its barcode as by its name.
#pragma once

#include "StockLots.h"
#include "StockPutaway.h"

#include <cstdint>
#include <string_view>

#define LOCTEXT_NAMESPACE "Stock"

// class ProductTag(models.Model):
//     _name = 'product.tag'
struct FProductTag : Strata::TModel<FProductTag>
{
	STRATA_MODEL_CLASS(FProductTag)
	static constexpr auto _name = "product.tag";
	static constexpr auto _description = "Product Tag";
	static constexpr auto _order = "name, id";

	Strata::FChar Name = Char("name").Required();
	Strata::FInteger Color = Integer("color").String("Color").Default(0);

	Strata::FConstraint NameOnce = Unique("name_uniq", {"name"}, "There is a tag of this name already.");
};

// class ProductProduct(models.Model):
//     _name = 'product.product'
//     _inherit = ['product.product', 'mail.thread', 'mail.activity.mixin']
//
// Notes about a product are written in the panel below its messages, and nowhere else.
struct FProductScreen : Strata::TModel<FProductScreen>
{
	STRATA_MODEL_CLASS(FProductScreen)
	static constexpr auto _name = "product.product";
	static constexpr auto _inherit = "product.product, mail.thread, mail.activity.mixin";

	// speed: what is typed is looked for in any part of the reference and the barcode, as in the name
	Strata::FChar DefaultCode = Char("default_code").TextIndex();
	Strata::FChar Barcode = Char("barcode").TextIndex();
	Strata::FMany2many ProductTagIds = Many2many("product_tag_ids", "product.tag").String("Tags");
	Strata::FMany2many RouteIds = Many2many("route_ids", "stock.route").Domain("[('product_selectable', '=', True)]");
	Strata::FText DescriptionPickingIn = Text("description_pickingin").String("Note on Receipts").Help("Stands beside the product on every receipt, for whoever takes it in.");
	Strata::FText DescriptionPickingOut = Text("description_pickingout").String("Note on Deliveries").Help("Stands beside the product on every delivery, for whoever sends it.");
	Strata::FText DescriptionPicking = Text("description_picking").String("Note on Internal Transfers").Help("Stands beside the product on every transfer inside the warehouses.");
	Strata::FInteger SaleDelay = Integer("sale_delay").String("Customer Lead Time (days)").Default(0).Help("The days a customer is told to wait between the order and the delivery.");

	Strata::FOne2many StockQuantIds = One2many("stock_quant_ids", "stock.quant", "product_id").String("Stock on Hand").Groups("stock.group_stock_user").Readonly();
	Strata::FInteger PutawayRuleCount = Integer("putaway_rule_count").String("Putaway Rules").Compute("_compute_putaway_rule_count").Depends({"categ_id"}).Groups("stock.group_stock_user").Help("Those of the product, of its category and of the categories above it.");

	Strata::FConstraint LeadTimeNotNegative = Check("sale_delay_not_negative", Strata::FDomain{{.Field = "sale_delay", .OperatorCode = ST_GE, .Value = 0}}, "A customer cannot get the goods before the order.");

	STRATA_METHOD("_compute_putaway_rule_count", ComputePutawayRuleCount)
	void ComputePutawayRuleCount_Implementation();
	// Opens the putaway rules the button counts.
	STRATA_METHOD("action_view_related_putaway_rules", OpenPutawayRules)
	Strata::FVals OpenPutawayRules_Implementation();
	// By a part of the name, the reference or the barcode. The product whose reference or barcode it is as a whole comes first:
	// it is what a scanner types.
	STRATA_METHOD("name_search", FindByCodesToo)
	Strata::FRecordset FindByCodesToo_Implementation(Strata::FSuper Super, std::string_view Asked, Strata::FDomain Domain, int64_t Limit);
};

// class ProductCategory(models.Model):
//     _inherit = 'product.category'
struct FCategoryScreen : Strata::TExtend<FCategoryScreen, FProductCategory>
{
	STRATA_MODEL_CLASS(FCategoryScreen)
	Strata::FMany2many OfferedRouteIds = Many2many("route_ids", "stock.route").Domain("[('product_categ_selectable', '=', True)]");
	Strata::FInteger ProductCount = Integer("product_count").String("Products").Compute("_compute_product_count").Help("In this category and those under it.");
	Strata::FOne2many PutawayRuleIds = One2many("putaway_rule_ids", "stock.putaway.rule", "category_id").String("Putaway Rules").Groups("stock.group_stock_user").Readonly();
	Strata::FInteger PutawayRuleCount = Integer("putaway_rule_count").String("Putaway Rules").CountOf("putaway_rule_ids").Groups("stock.group_stock_user");

	STRATA_METHOD("_compute_product_count", ComputeProductCount)
	void ComputeProductCount_Implementation();
};

// class StockRoute(models.Model):
//     _inherit = 'stock.route'
//
// As in Odoo, a route made by hand may be chosen on products until somebody says otherwise.
struct FRouteScreen : Strata::TExtend<FRouteScreen, FStockRoute>
{
	STRATA_MODEL_CLASS(FRouteScreen)
	Strata::FBoolean OfferedOnProducts = Boolean("product_selectable").Default(true);
};

// class StockMove(models.Model):
//     _inherit = 'stock.move'
struct FProductNoteOnMove : Strata::TExtend<FProductNoteOnMove, FStockMove>
{
	STRATA_MODEL_CLASS(FProductNoteOnMove)
	// A move says what its product says to whoever does that kind of work, unless it was given words of its own; given another
	// product, or work of another kind (the pick before a delivery), it says what belongs there.
	STRATA_AFTER_CHANGE("_take_product_note", TakeProductNote, "product_id", "picking_type_id")
	void TakeProductNote_Implementation();
};

#undef LOCTEXT_NAMESPACE
