// Packages: the boxes, pallets and crates stock is kept and moved in (stock.package), their kinds (stock.package.type), and
// what a transfer and its lines do with them. A package is a small place that moves: where it is follows from what it
// holds, never from what somebody types. The engine behind it is in StockPackage.cpp; ActionDone calls it.
#pragma once

#include "StockMoves.h"

#define LOCTEXT_NAMESPACE "Stock"

namespace Stock
{
	// How deep packages may stand in each other: a box, in a carton, in a crate, on a pallet, in a container.
	inline constexpr size_t DeepestNesting = 5;
	inline constexpr Strata::TMethod<std::string_view()> PutInPack{"action_put_in_pack"};          // of a transfer, some of its lines, or packages
	inline constexpr Strata::TMethod<std::string_view()> TakeOutOfPack{"action_take_out_of_pack"}; // of some lines of a transfer
	inline constexpr Strata::TMethod<bool()> Unpack{"unpack"};                                     // of packages
} // namespace Stock

// class ResConfigSettings(models.TransientModel):
//     _inherit = 'res.config.settings'
//
// The switch that shows packages, their types and the columns and buttons for them on a transfer.
struct FPackageSettings : Strata::TExtend<FPackageSettings, FStockSettings>
{
	STRATA_MODEL_CLASS(FPackageSettings)
	Strata::FBoolean GroupTrackingLot = Boolean("group_tracking_lot").String("Packages").Help("Put products in packs and move the packs: show packages, their types and what goes into which package on a transfer.").Default(false).ForDatabase().ImpliedGroup("stock.group_tracking_lot");
};

// class StockPackageType(models.Model):
//     _name = 'stock.package.type'
//
// A kind of package: its size, what it weighs empty and may weigh full, and whether it is used once or comes back.
struct FStockPackageType : Strata::TModel<FStockPackageType>
{
	STRATA_MODEL_CLASS(FStockPackageType)
	static constexpr auto _name = "stock.package.type";
	static constexpr auto _description = "Package Type";
	static constexpr auto _order = "sequence, id";

	Strata::FChar Name = Char("name").String("Package Type").Required();
	Strata::FInteger Sequence = Integer("sequence").Default(1);
	Strata::FBoolean Active = Boolean("active").Default(true);
	Strata::FFloat Height = Float("height").String("Height").Digits(2).Help("In millimeters.");
	Strata::FFloat Width = Float("width").String("Width").Digits(2).Help("In millimeters.");
	Strata::FFloat PackagingLength = Float("packaging_length").String("Length").Digits(2).Help("In millimeters.");
	Strata::FFloat BaseWeight = Float("base_weight").String("Own Weight").Digits(Stock::QuantityDigits).Help("What it weighs empty, in the unit products are weighed in.");
	Strata::FFloat MaxWeight = Float("max_weight").String("Greatest Weight").Digits(Stock::QuantityDigits).Help("What it may weigh with everything in it, itself included. Zero: no limit.");
	Strata::FChar Barcode = Char("barcode").String("Barcode").Copy(false);
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Index().Help("Empty: every company's.");
	Strata::FSelection PackageUse = Selection("package_use", {{"disposable", "Disposable Box"}, {"reusable", "Reusable Box"}}).String("Package Use").Required().Default("disposable").Help("A disposable box goes along when everything in it is taken. A reusable one is emptied and stays, unless it is put on the transfer itself.");
	Strata::FMany2many RouteIds = Many2many("route_ids", "stock.route").String("Routes").Domain("[('package_type_selectable', '=', True)]").Groups("stock.group_stock_multi_locations").Help("The way goods go on that arrive in such a package. They count before those of the product.");

	Strata::FConstraint BarcodeUnique = Unique("barcode_uniq", {"barcode"}, "A barcode can only be given to one package type.");
	Strata::FConstraint HeightNotNegative = Check("positive_height", Strata::FDomain{{.Field = "height", .OperatorCode = ST_GE, .Value = 0.0}}, "The height cannot be negative.");
	Strata::FConstraint WidthNotNegative = Check("positive_width", Strata::FDomain{{.Field = "width", .OperatorCode = ST_GE, .Value = 0.0}}, "The width cannot be negative.");
	Strata::FConstraint LengthNotNegative = Check("positive_length", Strata::FDomain{{.Field = "packaging_length", .OperatorCode = ST_GE, .Value = 0.0}}, "The length cannot be negative.");
	Strata::FConstraint BaseWeightNotNegative = Check("positive_base_weight", Strata::FDomain{{.Field = "base_weight", .OperatorCode = ST_GE, .Value = 0.0}}, "The own weight cannot be negative.");
	Strata::FConstraint MaxWeightNotNegative = Check("positive_max_weight", Strata::FDomain{{.Field = "max_weight", .OperatorCode = ST_GE, .Value = 0.0}}, "The greatest weight cannot be negative.");

	Strata::FRecordRule TypeCompanyRule = Rule("stock_package_type_comp_rule", LOCTEXT("RulePackageTypeCompany", "Package types of every company, and of the companies the user works in"), Stock::InUserCompanies()).Global();

	// Its company is one the user sees, and stays once packages are of it, unless it becomes every company's.
	STRATA_METHOD("create", CheckOnCreate)
	Strata::FRecordset CheckOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", CheckOnWrite)
	bool CheckOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

namespace Stock
{
	// What the contents and the weight of a package are worked out from: its trees, the stock in them, and what each weighs.
	// Written out where it is given: kept as a constexpr std::initializer_list its names were empty where Visual Studio 2022
	// built it for debugging (820).
	template <typename TDeclared>
	TDeclared& ReadsContents(TDeclared& Field)
	{
		return Field.Depends({"quant_ids", "quant_ids.package_id", "quant_ids.quantity", "quant_ids.product_id", "quant_ids.product_id.weight", "child_package_ids", "parent_package_id", "package_dest_id", "location_id", "company_id", "package_type_id", "package_type_id.package_use", "package_type_id.base_weight"}).DependsOnModels({"stock.package", "stock.move.line"});
	}
} // namespace Stock

// class StockPackage(models.Model):   (Odoo 18: stock.quant.package)
//     _name = 'stock.package'
//     _parent_name = 'parent_package_id'
//     _parent_store = True
//
// A box, pallet or crate that stock is kept and moved in; it may be inside another. Everything in it, and in the packages
// inside it, is at one place: its own. The engine writes that place and its company from what it holds; an empty one that
// is in no other package is nowhere, and stays its company's.
struct FStockPackage : Strata::TModel<FStockPackage>
{
	STRATA_MODEL_CLASS(FStockPackage)
	static constexpr auto _name = "stock.package";
	static constexpr auto _description = "Package";
	static constexpr auto _order = "name, id";
	static constexpr auto _parent_name = "parent_package_id";
	static constexpr bool _parent_store = true;

	Strata::FChar Name = Char("name").String("Package Reference").Required().Default("/").Index().Copy(false).Help("Left as it is, the next number is given.");
	Strata::FMany2one PackageTypeId = Many2one("package_type_id", "stock.package.type").String("Package Type").Index().OnDelete(Strata::Restrict);
	Strata::FMany2one LocationId = Many2one("location_id", "stock.location").String("Location").Index().Readonly().Copy(false).Help("Where what it holds is. A transfer moves it.");
	Strata::FMany2one ParentPackageId = Many2one("parent_package_id", "stock.package").String("Container").Index().OnDelete(Strata::Restrict).Copy(false).Help("The package this one is in. Both are at the same place.");
	// Odoo 19's package_dest_id. Written by the engine alone: packed on a transfer, a package stands in the other one only once
	// the transfer is done.
	Strata::FMany2one PackageDestId = Many2one("package_dest_id", "stock.package").String("Goes Into").Index().Readonly().Copy(false).Help("The package an open transfer puts this one into.");
	Strata::FOne2many ChildPackageIds = One2many("child_package_ids", "stock.package", "parent_package_id").String("Contained Packages");
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Index().Readonly().DefaultFrom("_default_company");
	Strata::FOne2many QuantIds = One2many("quant_ids", "stock.quant", "package_id").String("Bulk Content").Readonly();
	Strata::FOne2many ContainedQuantIds = One2many("contained_quant_ids", "stock.quant").String("Contents").Compute("_compute_contained").Depends({"quant_ids", "quant_ids.package_id", "child_package_ids", "parent_package_id", "location_id", "company_id", "package_type_id", "package_type_id.package_use"});
	Strata::FChar ContentDescription = Stock::ReadsContents(Char("content_description").String("Contents").Compute("_compute_contents")).Help("What is in it and in the packages inside it, with what an open transfer is putting in.");
	Strata::FFloat Weight = Stock::ReadsContents(Float("weight").String("Weight").Digits(Stock::QuantityDigits).Compute("_compute_contents")).Help("What it weighs with everything in it, reckoned from the products' and packages' own weights.");
	Strata::FFloat ShippingWeight = Float("shipping_weight").String("Shipping Weight").Digits(Stock::QuantityDigits).Copy(false).Help("What the scale says.");
	Strata::FDate PackDate = Date("pack_date").String("Pack Date").DefaultFrom("_default_today").Copy(false);

	Strata::FRecordRule PackageCompanyRule = Rule("stock_package_comp_rule", LOCTEXT("RulePackageCompany", "Packages of the companies the user works in"), Stock::InUserCompanies()).Global();

	STRATA_METHOD("_compute_contained", ComputeContained)
	void ComputeContained_Implementation();
	STRATA_METHOD("_compute_contents", ComputeContents)
	void ComputeContents_Implementation();

	// Numbered when it is given no name; its place and company are not typed.
	STRATA_METHOD("create", NumberOnCreate)
	Strata::FRecordset NumberOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// Putting it into another package, or taking it out: both at one place, no deeper than DeepestNesting, no heavier than
	// their types carry.
	STRATA_METHOD("write", NestOnWrite)
	bool NestOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("unlink", CheckOnUnlink)
	bool CheckOnUnlink_Implementation(Strata::FSuper Super);
	// Odoo's unpack: what lies in it, and the packages in it, are taken out where they are. A move done says so.
	STRATA_METHOD("unpack", Unpack)
	bool Unpack_Implementation();
	// The packages chosen are put into a new one.
	STRATA_METHOD("action_put_in_pack", PutInPack)
	std::string PutInPack_Implementation();
};

// class StockPicking(models.Model):
//     _inherit = 'stock.picking'
//
// A transfer and the packages it moves whole. Naming a package here is Odoo's "Add package": the lines for everything in it
// and in the packages inside it are made at once; taking it off takes them away.
struct FPackagePicking : Strata::TExtend<FPackagePicking, FStockPicking>
{
	STRATA_MODEL_CLASS(FPackagePicking)
	Strata::FBoolean PackageRequired = Boolean("package_required").String("Must Be Packed").Related("picking_type_id.package_required");
	Strata::FMany2many PackageIds = Many2many("package_ids", "stock.package").Relation("stock_picking_package_rel", "picking_id", "package_id").String("Packages Moved Whole").Groups("stock.group_tracking_lot").Copy(false).Help("Everything in these packages goes with this transfer, and so do they.");

	STRATA_METHOD("create", AddPackagesOnCreate)
	Strata::FRecordset AddPackagesOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", AddPackagesOnWrite)
	bool AddPackagesOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// Odoo's: the lines picked, else all, that go into no package go into a new one; when each has one, those packages do.
	STRATA_METHOD("action_put_in_pack", PutInPack)
	std::string PutInPack_Implementation();
};

// class StockMoveLine(models.Model):
//     _inherit = 'stock.move.line'
//
// The lines chosen, put into a new package or taken out of the one they were to go in.
struct FPackageMoveLine : Strata::TExtend<FPackageMoveLine, FStockMoveLine>
{
	STRATA_MODEL_CLASS(FPackageMoveLine)
	STRATA_METHOD("action_put_in_pack", PutInPack)
	std::string PutInPack_Implementation();
	STRATA_METHOD("action_take_out_of_pack", TakeOutOfPack)
	std::string TakeOutOfPack_Implementation();
};

#undef LOCTEXT_NAMESPACE
