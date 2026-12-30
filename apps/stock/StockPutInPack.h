// Packing a transfer: what its page "Packing" shows (what is left, what is in which package), and the window its goods are
// packed in, package after package. The server says what is left and reads it again when it packs.
#pragma once

#include "StockMoves.h"

#define LOCTEXT_NAMESPACE "Stock"

namespace Stock
{
	inline constexpr Strata::TMethod<Strata::FVals()> OpenPacking{"action_open_packing"};              // of a transfer
	inline constexpr Strata::TMethod<Strata::FVals()> TakeOutAndPackOn{"action_take_out_and_pack_on"}; // of some lines of a transfer
	inline constexpr Strata::TMethod<Strata::FVals()> LookFor{"action_look_for"};                      // of a window that shows not all there is
	inline constexpr Strata::TMethod<std::string_view()> Pack{"action_pack"};                          // of a filled in window
	inline constexpr Strata::TMethod<Strata::FVals()> PackAndGoOn{"action_pack_and_go_on"};            // of a filled in window
} // namespace Stock

// class StockPicking(models.Model):
//     _inherit = 'stock.picking'
//
// What the page "Packing" shows. The fields are worked out anew by each request that reads them, and only screens read them.
// speed: they do not say that they depend on the lines, as each would cost every line written a search
struct FPackingTransfer : Strata::TExtend<FPackingTransfer, FStockPicking>
{
	STRATA_MODEL_CLASS(FPackingTransfer)
	Strata::FBoolean ShowsPacking = Boolean("shows_packing").String("Is Packed").Compute("_compute_shows_packing").Depends({"package_required"});
	Strata::FChar PackingSummary = Char("packing_summary").String("Packed So Far").Compute("_compute_packing");
	Strata::FOne2many LeftToPackIds = One2many("left_to_pack_ids", "stock.move.line").String("Left to Pack").Compute("_compute_packing");
	Strata::FOne2many PackingLineIds = One2many("packing_line_ids", "stock.move.line").String("All Items").Compute("_compute_packing");
	Strata::FOne2many PackingPackageIds = One2many("packing_package_ids", "stock.package").String("Packages").Groups("stock.group_tracking_lot").Compute("_compute_packing_packages").Depends({"package_ids"}).Help("Those goods were put into on this transfer, and those it moves whole.");

	STRATA_METHOD("_compute_shows_packing", ComputeShowsPacking)
	void ComputeShowsPacking_Implementation();
	STRATA_METHOD("_compute_packing", ComputePacking)
	void ComputePacking_Implementation();
	STRATA_METHOD("_compute_packing_packages", ComputePackingPackages)
	void ComputePackingPackages_Implementation();

	// Opens the window the transfer's goods are packed in, with all that is left.
	STRATA_METHOD("action_open_packing", ActionOpenPacking)
	Strata::FVals ActionOpenPacking_Implementation();
};

// class StockMoveLine(models.Model):
//     _inherit = 'stock.move.line'
struct FPackingLine : Strata::TExtend<FPackingLine, FStockMoveLine>
{
	STRATA_MODEL_CLASS(FPackingLine)
	Strata::FChar PackedShare = Char("packed_share").String("Packed").Compute("_compute_packed").Depends({"picking_id", "product_id", "lot_id", "lot_name", "uom_id", "quantity", "quantity_product_uom", "state", "package_id", "result_package_id"}).Help("How much of these goods is packed on the transfer.");
	Strata::FChar PackedInto = Char("packed_into").String("Goes Into").Compute("_compute_packed").Depends({"package_id", "result_package_id"});

	STRATA_METHOD("_compute_packed", ComputePacked)
	void ComputePacked_Implementation();

	// From the packing window: the lines go into no package, and the window comes back with them among what is left.
	STRATA_METHOD("action_take_out_and_pack_on", ActionTakeOutAndPackOn)
	Strata::FVals ActionTakeOutAndPackOn_Implementation();
};

// class StockPutInPack(models.TransientModel):
//     _name = 'stock.put.in.pack'
//
// One package being filled: what is left to pack of a transfer, how much of each goes in, and into which package. It goes
// by itself after an hour, and only who began it sees it.
struct FStockPutInPack : Strata::TModel<FStockPutInPack>
{
	STRATA_MODEL_CLASS(FStockPutInPack)
	static constexpr auto _name = "stock.put.in.pack";
	static constexpr auto _description = "Goods Being Packed";
	static constexpr auto _order = "id desc";
	static constexpr bool _transient = true;

	Strata::FMany2one PickingId = Many2one("picking_id", "stock.picking").String("Transfer").Required().Index().OnDelete(Strata::Cascade);
	Strata::FMany2one ResultPackageId = Many2one("result_package_id", "stock.package").String("Package").Groups("stock.group_tracking_lot").OnDelete(Strata::Cascade).Help("Empty: a new package is made.");
	Strata::FMany2one PackageTypeId = Many2one("package_type_id", "stock.package.type").String("Type of the New Package").Groups("stock.group_tracking_lot").OnDelete(Strata::Cascade);
	Strata::FFloat PackageCapacity = Float("package_capacity").String("Package Size").Groups("stock.group_tracking_lot").Digits(Stock::QuantityDigits).Default(0.0).Help("How much of the one item goes into each package, in its unit: as many new packages are made as it takes, the last with what remains. Zero: all of it goes into one.");
	// Odoo's stock.package.destination, asked in this window.
	Strata::FMany2one LocationDestId = Many2one("location_dest_id", "stock.location").String("Goes To").Groups("stock.group_tracking_lot").OnDelete(Strata::Cascade).Help("Where the whole package goes, when what goes in was meant for several places.");
	Strata::FMany2many PlaceChoiceIds = Many2many("place_choice_ids", "stock.location").String("Places They Were Meant For").Groups("stock.group_tracking_lot").Compute("_compute_place_choices").Depends({"picking_id", "result_package_id", "line_ids.quantity", "line_ids.move_line_id"});
	Strata::FBoolean HasSeveralPlaces = Boolean("has_several_places").String("Is Meant for Several Places").Groups("stock.group_tracking_lot").Compute("_compute_place_choices").Depends({"picking_id", "result_package_id", "line_ids.quantity", "line_ids.move_line_id"});
	Strata::FOne2many LineIds = One2many("line_ids", "stock.put.in.pack.line", "wizard_id").String("Left to Pack");
	Strata::FBoolean Packed = Boolean("packed").String("Is Done").Default(false).Readonly().Copy(false);
	Strata::FChar LastPacked = Char("last_packed").String("Just Done").Readonly().Copy(false);
	Strata::FChar Hint = Char("hint").String("What Is Filled In").Readonly().Copy(false);
	Strata::FBoolean MoreLeft = Boolean("more_left").String("Has More Than It Shows").Default(false).Readonly().Copy(false);
	Strata::FChar LookFor = Char("look_for").String("Look For").Copy(false).Help("The name, code or number of an item, or part of it. What is found is shown first and goes in.");
	Strata::FMany2many PackageChoiceIds = Many2many("package_choice_ids", "stock.package").String("Packages of the Transfer").Groups("stock.group_tracking_lot").Compute("_compute_package_choices").Depends({"picking_id"});
	Strata::FOne2many PackedLineIds = One2many("packed_line_ids", "stock.move.line").String("Already Packed").Compute("_compute_packed_lines").Depends({"picking_id"});

	Strata::FConstraint SizeNotNegative = Check("package_capacity_not_negative", Strata::FDomain{{.Field = "package_capacity", .OperatorCode = ST_GE, .Value = 0.0}}, "A package size cannot be negative.");

	Strata::FRecordRule OwnRule = Rule("stock_put_in_pack_own_rule", LOCTEXT("RuleOwnPacking", "Goods the user is packing"), Strata::FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).Global();

	STRATA_METHOD("_compute_package_choices", ComputePackageChoices)
	void ComputePackageChoices_Implementation();
	STRATA_METHOD("_compute_place_choices", ComputePlaceChoices)
	void ComputePlaceChoices_Implementation();
	STRATA_METHOD("_compute_packed_lines", ComputePackedLines)
	void ComputePackedLines_Implementation();
	// What it is given is asked of the user, before it is kept.
	STRATA_METHOD("create", CheckOnCreate)
	Strata::FRecordset CheckOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", CheckOnWrite)
	bool CheckOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);

	// Looks for what the window says among all that is left, shown or not: the window comes back with that first.
	STRATA_METHOD("action_look_for", ActionLookFor)
	Strata::FVals ActionLookFor_Implementation();
	// Puts what was chosen into the package. The second opens the window again, with what is left then.
	STRATA_METHOD("action_pack", ActionPack)
	std::string ActionPack_Implementation();
	STRATA_METHOD("action_pack_and_go_on", ActionPackAndGoOn)
	Strata::FVals ActionPackAndGoOn_Implementation();
};

// class StockPutInPackLine(models.TransientModel):
//     _name = 'stock.put.in.pack.line'
struct FStockPutInPackLine : Strata::TModel<FStockPutInPackLine>
{
	STRATA_MODEL_CLASS(FStockPutInPackLine)
	static constexpr auto _name = "stock.put.in.pack.line";
	static constexpr auto _description = "Item Being Packed";
	static constexpr auto _order = "id";
	static constexpr bool _transient = true;

	Strata::FMany2one WizardId = Many2one("wizard_id", "stock.put.in.pack").String("Packing").Required().Index().OnDelete(Strata::Cascade);
	Strata::FMany2one MoveLineId = Many2one("move_line_id", "stock.move.line").String("Item").Required().Index().OnDelete(Strata::Cascade);
	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product").Related("move_line_id.product_id").Readonly();
	Strata::FMany2one LotId = Many2one("lot_id", "stock.lot").String("Lot/Serial Number").Groups("stock.group_production_lot").Related("move_line_id.lot_id").Readonly();
	Strata::FChar LotName = Char("lot_name").String("New Lot/Serial Number").Groups("stock.group_production_lot").Related("move_line_id.lot_name").Readonly();
	Strata::FMany2one UomId = Many2one("uom_id", "uom.uom").String("Unit").Related("move_line_id.uom_id").Readonly();
	Strata::FFloat QuantityLeft = Float("quantity_left").String("Left to Pack").Digits(Stock::QuantityDigits).Readonly().Help("What was not packed yet when this was opened. It is read again when it is packed.");
	Strata::FFloat Quantity = Float("quantity").String("Goes In").Digits(Stock::QuantityDigits).Default(0.0).Required();

	Strata::FConstraint QuantityNotNegative = Check("quantity_not_negative", Strata::FDomain{{.Field = "quantity", .OperatorCode = ST_GE, .Value = 0.0}}, "You cannot pack less than nothing.");
	Strata::FConstraint ItemOnce = Unique("stock_put_in_pack_line_item_uniq", {"wizard_id", "move_line_id"}, "An item is there once: say on its line how much of it goes in.");

	Strata::FRecordRule OwnRule = Rule("stock_put_in_pack_line_own_rule", LOCTEXT("RuleOwnPackingLines", "Items the user is packing"), Strata::FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).Global();

	STRATA_METHOD("write", CheckOnWrite)
	bool CheckOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

#undef LOCTEXT_NAMESPACE
