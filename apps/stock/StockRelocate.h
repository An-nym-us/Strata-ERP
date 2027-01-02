// What is done about stock from where one looks at it: moving it to another place on the spot, and saying how much there
// is. Two windows, each opened by one button of the stock's own screens.
#pragma once

#include "StockScreens.h"

#define LOCTEXT_NAMESPACE "Stock"

// class RelocateStockQuant(models.TransientModel):
//     _name = 'stock.quant.relocate'
//
// Stock chosen in a list goes to another place, into a package, or both, without a transfer. For Inventory administrators,
// as in Odoo. All of each goes: what was held back for transfers is let go of, and they look for stock again.
struct FStockQuantRelocate : Strata::TModel<FStockQuantRelocate>
{
	STRATA_MODEL_CLASS(FStockQuantRelocate)
	static constexpr auto _name = "stock.quant.relocate";
	static constexpr auto _description = "Stock Relocation";
	static constexpr auto _rec_name = "message";
	static constexpr bool _transient = true;

	Strata::FMany2many QuantIds = Many2many("quant_ids", "stock.quant").String("Stock");
	Strata::FOne2many ChosenIds = One2many("chosen_ids", "stock.quant").String("What Goes").Compute("_compute_chosen").Depends({"quant_ids"}); // the same, as a form lists it: links that are chosen are shown by name, and stock has none
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").OnDelete(Strata::Cascade);
	Strata::FMany2one DestLocationId = Many2one("dest_location_id", "stock.location").String("To Location").Domain("[('usage', '=', 'internal'), ('company_id', '=', company_id)]").OnDelete(Strata::Cascade).Help("Empty: it stays where it is.");
	Strata::FMany2one DestPackageId = Many2one("dest_package_id", "stock.package").String("To Package").Groups("stock.group_tracking_lot").Domain("['|', ('company_id', '=', False), ('company_id', '=', company_id)]").OnDelete(Strata::Cascade).Help("An empty package, or one that is at that place already.");
	Strata::FChar Message = Char("message").String("Reason").Help("Kept in the history of the goods.");
	Strata::FChar OpenedPackages = Char("partial_package_names").String("Packages Opened").Groups("stock.group_tracking_lot").Compute("_compute_opened_packages").Depends({"quant_ids"}).Help("Not everything in them was chosen, so what was is taken out of them.");

	Strata::FRecordRule OwnRule = Rule("stock_quant_relocate_own_rule", LOCTEXT("RuleRelocateOwn", "The user's own questions about moving stock"), Strata::FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).Global();

	STRATA_METHOD("_compute_chosen", ComputeChosen)
	void ComputeChosen_Implementation();
	STRATA_METHOD("_compute_opened_packages", ComputeOpenedPackages)
	void ComputeOpenedPackages_Implementation();
	STRATA_METHOD("create", CheckOnCreate)
	Strata::FRecordset CheckOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", CheckOnWrite)
	bool CheckOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("action_relocate_quants", Relocate)
	void Relocate_Implementation();
};

// Odoo has quantities typed into the list of stock itself. Here a quantity is a count of one line, so that it is kept,
// compared and approved like every other: who may not post it alone has an administrator look at it. The name is that of
// the window Odoo had for it.
struct FStockChangeQuantity : Strata::TModel<FStockChangeQuantity>
{
	STRATA_MODEL_CLASS(FStockChangeQuantity)
	static constexpr auto _name = "stock.change.product.qty";
	static constexpr auto _description = "Update Quantity";
	static constexpr auto _rec_name = "product_id";
	static constexpr bool _transient = true;

	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product").Required().Domain("[('type', '=', 'consu'), ('is_storable', '=', True)]").OnDelete(Strata::Cascade);
	Strata::FMany2one LocationId = Many2one("location_id", "stock.location").String("Location").Required().DefaultFrom("_default_place").Domain("[('usage', 'in', ['internal', 'transit'])]").OnDelete(Strata::Cascade);
	Strata::FMany2one LotId = Many2one("lot_id", "stock.lot").String("Lot/Serial Number").Groups("stock.group_production_lot").Domain("[('product_id', '=', product_id)]").OnDelete(Strata::Cascade);
	Strata::FBoolean HasLots = Boolean("has_lots").String("Has Lots or Serial Numbers").Related("product_id.has_lots").Groups("stock.group_production_lot").Readonly();
	Strata::FChar LotName = Char("lot_name").String("New Lot/Serial").Groups("stock.group_production_lot").Help("The number on the goods, when it is not among the known ones yet.");
	Strata::FMany2one PackageId = Many2one("package_id", "stock.package").String("Package").Groups("stock.group_tracking_lot").OnDelete(Strata::Cascade);
	Strata::FMany2one OwnerId = Many2one("owner_id", "res.partner").String("Owner").OnDelete(Strata::Cascade).Help("Whose goods these are, when they are not the company's own.");
	// What the person was shown when they gave their number: the form sends it back, and it is held against what is there then.
	Strata::FFloat OnHand = Float("quantity").String("On Hand Now").Digits(Stock::QuantityDigits).Default(0.0);
	Strata::FFloat NewQuantity = Float("new_quantity").String("New Quantity").Digits(Stock::QuantityDigits).Required().Default(0.0).Help("How much there is, in the product's own unit.");
	Strata::FBoolean IsTyped = Boolean("quantity_typed").String("Number Typed").Default(false); // the new quantity is the person's own: it no longer follows what is on hand
	Strata::FMany2one UomId = Many2one("uom_id", "uom.uom").String("Unit").Related("product_id.uom_id").Readonly();

	Strata::FRecordRule OwnRule = Rule("stock_change_quantity_own_rule", LOCTEXT("RuleChangeQuantityOwn", "The user's own words about how much there is"), Strata::FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).Global();

	STRATA_METHOD("_default_place", DefaultPlace)
	Strata::FValue DefaultPlace_Implementation();
	// Both numbers begin with what is on hand of the goods named, and anew when others are named; but a number the person
	// typed stays theirs, whatever they name after it.
	STRATA_ONCHANGE("_onchange_goods", OnchangeGoods, "product_id", "location_id", "lot_id", "lot_name", "package_id", "owner_id")
	void OnchangeGoods_Implementation();
	STRATA_ONCHANGE("_onchange_new_quantity", OnchangeNumber, "new_quantity")
	void OnchangeNumber_Implementation();
	STRATA_METHOD("create", CheckOnCreate)
	Strata::FRecordset CheckOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", CheckOnWrite)
	bool CheckOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("change_product_qty", ChangeQuantity)
	std::string ChangeQuantity_Implementation();
};

// class StockQuant(models.Model):
//     _inherit = 'stock.quant'
struct FRelocateQuant : Strata::TExtend<FRelocateQuant, FStockQuantScreen>
{
	STRATA_MODEL_CLASS(FRelocateQuant)
	// The buttons that open the two windows, for the stock chosen.
	STRATA_METHOD("action_stock_quant_relocate", AskWhereTo)
	Strata::FVals AskWhereTo_Implementation();
	STRATA_METHOD("action_set_quantity", AskHowMuch)
	Strata::FVals AskHowMuch_Implementation();
};

// class ProductProduct(models.Model):
//     _inherit = 'product.product'
struct FQuantityOfProduct : Strata::TExtend<FQuantityOfProduct, FStockProductFigures>
{
	STRATA_MODEL_CLASS(FQuantityOfProduct)
	// The same window for a product, at the stock place of the user's warehouse.
	STRATA_METHOD("action_update_quantity_on_hand", AskHowMuch)
	Strata::FVals AskHowMuch_Implementation();
};

#undef LOCTEXT_NAMESPACE
