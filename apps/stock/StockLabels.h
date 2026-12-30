// Labels for goods: the window that asks how many of which size to print, for products somebody chose or for what a transfer
// moves, and the labels themselves. How each size looks is written in views/label_views.xml.
#pragma once

#include "StockMoves.h"

#define LOCTEXT_NAMESPACE "Stock"

namespace Stock
{
	inline constexpr Strata::TMethod<Strata::FVals()> OpenLabels{"action_open_labels"};           // of some products, or of some transfers
	inline constexpr Strata::TMethod<double(Strata::FRecordset)> LabelPriceOf{"_label_price_of"}; // of a window: what one of a product costs
} // namespace Stock

// class ProductLabelLayout(models.TransientModel):
//     _name = 'product.label.layout'
//
// Which labels are printed, and how many of each. Odoo's lot.label.layout and picking.label.type are asked in this window too.
struct FLabelWindow : Strata::TModel<FLabelWindow>
{
	STRATA_MODEL_CLASS(FLabelWindow)
	static constexpr auto _name = "product.label.layout";
	static constexpr auto _description = "Labels to Print";
	static constexpr auto _order = "id desc";
	static constexpr bool _transient = true;

	Strata::FOne2many LineIds = One2many("line_ids", "product.label.layout.line", "layout_id").String("Items");
	Strata::FOne2many ChosenLineIds = One2many("chosen_line_ids", "product.label.layout.line").String("What Is Printed").Compute("_compute_chosen").Depends({"kind", "how_many", "custom_quantity", "line_ids.is_lot", "line_ids.moved_pieces"});
	Strata::FBoolean HasTransfer = Boolean("has_transfer").String("Is About a Transfer").Default(false).Readonly().Copy(false);
	Strata::FBoolean HasLots = Boolean("has_lots").String("Has Lot/Serial Numbers").Groups("stock.group_production_lot").Default(false).Readonly().Copy(false);
	Strata::FSelection Kind = Selection("kind", {{"product", "Products"}, {"lot", "Lot/Serial Numbers"}}).String("Labels for").Groups("stock.group_production_lot").Required().Default("product");
	Strata::FSelection PrintFormat = Selection("print_format", {{"dymo", "Roll, 57 x 32 mm"}, {"2x7", "Sheet of 2 x 7"}, {"4x7", "Sheet of 4 x 7"}, {"4x12", "Sheet of 4 x 12"}}).String("Size").Required().Default("4x12");
	Strata::FSelection HowMany = Selection("how_many", {{"custom", "Custom"}, {"moved", "As many as are moved"}}).String("How Many").Required().Default("custom");
	Strata::FInteger CustomQuantity = Integer("custom_quantity").String("Copies").Required().Default(1).Help("How many labels of each.");
	Strata::FBoolean PriceIncluded = Boolean("price_included").String("Print the Price").Default(true);
	Strata::FChar ExtraText = Char("extra_text").String("Extra Text").Size(120).Help("Stands on every label, where the size has room for it.");
	Strata::FInteger LabelCount = Integer("label_count").String("Labels").Compute("_compute_chosen").Depends({"kind", "how_many", "custom_quantity", "line_ids.is_lot", "line_ids.moved_pieces"});

	Strata::FConstraint AtLeastOne = Check("custom_quantity_positive", Strata::FDomain{{.Field = "custom_quantity", .OperatorCode = ST_GT, .Value = 0}}, "Print at least one label of each.");

	Strata::FRecordRule OwnRule = Rule("product_label_layout_own_rule", LOCTEXT("RuleOwnLabels", "Labels the user is about to print"), Strata::FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).Global();

	STRATA_METHOD("_compute_chosen", ComputeChosen)
	void ComputeChosen_Implementation();
	// The sales price here; an app with price lists may know better.
	STRATA_METHOD("_label_price_of", LabelPriceOf)
	double LabelPriceOf_Implementation(Strata::FRecordset Product);
};

// class ProductLabelLayoutLine(models.TransientModel):
//     _name = 'product.label.layout.line'
//
// One item labels are printed for: a product, or one lot or serial number of it. Its documents are the labels.
struct FLabelLine : Strata::TModel<FLabelLine>
{
	STRATA_MODEL_CLASS(FLabelLine)
	static constexpr auto _name = "product.label.layout.line";
	static constexpr auto _description = "Item to Print Labels for";
	static constexpr auto _order = "id";
	static constexpr auto _rec_name = "product_id";
	static constexpr bool _transient = true;

	Strata::FMany2one LayoutId = Many2one("layout_id", "product.label.layout").String("Window").Required().Index().OnDelete(Strata::Cascade);
	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product").Required().OnDelete(Strata::Cascade);
	Strata::FBoolean IsLot = Boolean("is_lot").String("Is a Lot/Serial Number").Groups("stock.group_production_lot").Default(false);
	Strata::FChar LotName = Char("lot_name").String("Lot/Serial Number").Groups("stock.group_production_lot").Help("Also one that is typed on a receipt and made when that is done.");
	Strata::FInteger MovedPieces = Integer("moved_pieces").String("Moved").Default(1).Help("How many pieces the transfer moves, one for goods that are weighed or measured.");
	Strata::FInteger Copies = Integer("copies").String("Labels").Compute("_compute_label").Depends({"moved_pieces", "layout_id.how_many", "layout_id.custom_quantity", "product_id.list_price"});
	Strata::FMany2one CurrencyId = Many2one("currency_id", "res.currency").String("Currency").Readonly().OnDelete(Strata::Cascade);
	Strata::FMonetary Price = Monetary("price").String("Price").Compute("_compute_label").Depends({"moved_pieces", "layout_id.how_many", "layout_id.custom_quantity", "product_id.list_price"});

	Strata::FRecordRule OwnRule = Rule("product_label_layout_line_own_rule", LOCTEXT("RuleOwnLabelLines", "Items the user is about to print labels for"), Strata::FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).Global();

	STRATA_METHOD("_compute_label", ComputeLabel)
	void ComputeLabel_Implementation();
};

// class ProductProduct(models.Model):
//     _inherit = 'product.product'
struct FLabelledProduct : Strata::TExtend<FLabelledProduct, FProductProduct>
{
	STRATA_MODEL_CLASS(FLabelledProduct)
	STRATA_METHOD("action_open_labels", ActionOpenLabels)
	Strata::FVals ActionOpenLabels_Implementation();
};

// class StockPicking(models.Model):
//     _inherit = 'stock.picking'
struct FLabelledTransfer : Strata::TExtend<FLabelledTransfer, FStockPicking>
{
	STRATA_MODEL_CLASS(FLabelledTransfer)
	STRATA_METHOD("action_open_labels", ActionOpenLabels)
	Strata::FVals ActionOpenLabels_Implementation();
};

#undef LOCTEXT_NAMESPACE
