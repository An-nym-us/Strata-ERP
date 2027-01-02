// Which shelf goods go to when they arrive at a place (stock.putaway.rule), and how much a shelf may hold
// (stock.storage.category): the models. How a shelf is chosen, one person after the other, is in StockPutaway.cpp.
#pragma once

#include "StockPackages.h"

#define LOCTEXT_NAMESPACE "Stock"

// class StockStorageCategory(models.Model):
//     _name = 'stock.storage.category'
//
// A kind of shelf: what weight it bears, how much of a product or how many packages of a type it takes, and whether
// goods may lie beside others there. Read when a shelf is chosen for goods; what a person puts somewhere stays there.
struct FStockStorageCategory : Strata::TModel<FStockStorageCategory>
{
	STRATA_MODEL_CLASS(FStockStorageCategory)
	static constexpr auto _name = "stock.storage.category";
	static constexpr auto _description = "Storage Category";
	static constexpr auto _order = "name, id";

	Strata::FChar Name = Char("name").String("Storage Category").Required();
	Strata::FFloat MaxWeight = Float("max_weight").String("Greatest Weight").Digits(Stock::QuantityDigits).Default(0.0).Help("What a shelf bears, in the unit products are weighed in. Zero: no limit.");
	Strata::FSelection AllowNewProduct = Selection("allow_new_product", {{"empty", "If the location is empty"}, {"same", "If all products are the same"}, {"mixed", "Allow mixed products"}}).String("Allow New Product").Required().Default("mixed");
	Strata::FOne2many CapacityIds = One2many("capacity_ids", "stock.storage.category.capacity", "storage_category_id").String("Capacity").Copy(true);
	Strata::FOne2many LocationIds = One2many("location_ids", "stock.location", "storage_category_id").String("Locations").Readonly();
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Index().Help("Empty: every company's.");

	Strata::FConstraint MaxWeightNotNegative = Check("positive_max_weight", Strata::FDomain{{.Field = "max_weight", .OperatorCode = ST_GE, .Value = 0.0}}, "The greatest weight cannot be negative.");
	Strata::FRecordRule StorageCategoryCompanyRule = Rule("stock_storage_category_comp_rule", LOCTEXT("RuleStorageCategoryCompany", "Storage categories of every company, and of the companies the user works in"), Stock::InUserCompanies()).Global();

	// The company it is given is one the user sees, and places and rules of another company are not left naming it.
	STRATA_METHOD("create", AskLinksOnCreate)
	Strata::FRecordset AskLinksOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", AskLinksOnWrite)
	bool AskLinksOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

// class StockStorageCategoryCapacity(models.Model):
//     _name = 'stock.storage.category.capacity'
//
// How much of one product, or how many packages of one type, a shelf of a category takes.
struct FStockStorageCapacity : Strata::TModel<FStockStorageCapacity>
{
	STRATA_MODEL_CLASS(FStockStorageCapacity)
	static constexpr auto _name = "stock.storage.category.capacity";
	static constexpr auto _description = "Storage Category Capacity";
	static constexpr auto _rec_name = "storage_category_id";
	static constexpr auto _order = "storage_category_id, id";

	Strata::FMany2one StorageCategoryId = Many2one("storage_category_id", "stock.storage.category").String("Storage Category").Required().Index().OnDelete(Strata::Cascade);
	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product").OnDelete(Strata::Cascade);
	Strata::FMany2one PackageTypeId = Many2one("package_type_id", "stock.package.type").String("Package Type").Groups("stock.group_tracking_lot").OnDelete(Strata::Cascade);
	Strata::FFloat Quantity = Float("quantity").String("Quantity").Digits(Stock::QuantityDigits).Required().Help("How much one place takes: of a product, in its own unit.");
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Related("storage_category_id.company_id").Store().Readonly();

	Strata::FConstraint QuantityPositive = Check("positive_quantity", Strata::FDomain{{.Field = "quantity", .OperatorCode = ST_GT, .Value = 0.0}}, "A capacity is more than nothing.");
	Strata::FConstraint OneOfTwo = Check("product_or_package_type", Strata::FDomain{{.Field = "product_id", .OperatorCode = ST_NE, .Value = Strata::FValue()}, {.Field = "package_type_id", .OperatorCode = ST_EQ, .Value = Strata::FValue()}} || Strata::FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = Strata::FValue()}, {.Field = "package_type_id", .OperatorCode = ST_NE, .Value = Strata::FValue()}}, "A capacity is of one product or of one package type.");
	Strata::FConstraint ProductOnce = Unique("unique_product", {"storage_category_id", "product_id"}, "A product has one capacity in a storage category.");
	Strata::FConstraint PackageTypeOnce = Unique("unique_package_type", {"storage_category_id", "package_type_id"}, "A package type has one capacity in a storage category.");
	Strata::FRecordRule CapacityCompanyRule = Rule("stock_storage_capacity_comp_rule", LOCTEXT("RuleStorageCapacityCompany", "Capacities of every company, and of the companies the user works in"), Stock::InUserCompanies()).Global();

	// The category, product and package type it is given are ones the user sees.
	STRATA_METHOD("create", AskLinksOnCreate)
	Strata::FRecordset AskLinksOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", AskLinksOnWrite)
	bool AskLinksOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

// class StockPutawayRule(models.Model):
//     _name = 'stock.putaway.rule'
//
// Goods that arrive at one place go on to another under it: all of them, or those of a product, a category or a type of
// package. Of several rules the most particular is tried first: by package type, by product, by category, then the rest.
struct FStockPutawayRule : Strata::TModel<FStockPutawayRule>
{
	STRATA_MODEL_CLASS(FStockPutawayRule)
	static constexpr auto _name = "stock.putaway.rule";
	static constexpr auto _description = "Putaway Rule";
	static constexpr auto _rec_name = "location_in_id";
	static constexpr auto _order = "sequence, id";

	Strata::FInteger Sequence = Integer("sequence").Default(10).Help("The lower first, of rules that are as particular.");
	Strata::FBoolean Active = Boolean("active").Default(true);
	Strata::FMany2one LocationInId = Many2one("location_in_id", "stock.location").String("When Goods Arrive In").Required().Index().OnDelete(Strata::Cascade);
	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product").OnDelete(Strata::Cascade);
	Strata::FMany2one CategoryId = Many2one("category_id", "product.category").String("Product Category").OnDelete(Strata::Cascade);
	Strata::FMany2many PackageTypeIds = Many2many("package_type_ids", "stock.package.type").String("Package Types").Groups("stock.group_tracking_lot");
	Strata::FMany2one LocationOutId = Many2one("location_out_id", "stock.location").String("Store To").Required().OnDelete(Strata::Cascade);
	Strata::FSelection Sublocation = Selection("sublocation", {{"no", "That place itself"}, {"last_used", "Where the product went last"}, {"closest_location", "The first with room"}}).String("Place Under It").Required().Default("no");
	Strata::FMany2one StorageCategoryId = Many2one("storage_category_id", "stock.storage.category").String("Having Category").OnDelete(Strata::Restrict).Help("Of the places under it, those of this category are tried: first one that has the goods already.");
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Index().DefaultFrom("_default_company").Help("Empty: every company's.");

	Strata::FConstraint CategoryWithFirst = Check("category_with_closest", Strata::FDomain{{.Field = "sublocation", .OperatorCode = ST_NE, .Value = "closest_location"}, {.Field = "storage_category_id", .OperatorCode = ST_EQ, .Value = Strata::FValue()}} || Strata::FDomain{{.Field = "sublocation", .OperatorCode = ST_EQ, .Value = "closest_location"}, {.Field = "storage_category_id", .OperatorCode = ST_NE, .Value = Strata::FValue()}}, "The first place with room is sought among those of a storage category: choose one, and only then.");
	Strata::FRecordRule PutawayCompanyRule = Rule("stock_putaway_rule_comp_rule", LOCTEXT("RulePutawayCompany", "Putaway rules of every company, and of the companies the user works in"), Stock::InUserCompanies()).Global();

	STRATA_METHOD("_default_company", DefaultCompany)
	Strata::FValue DefaultCompany_Implementation()
	{
		return Strata::FValue::Ref(Env().Company().Id());
	}
	// Goods stay under the place they arrived at, and a rule leads to places and categories of its own company.
	STRATA_CONSTRAINS("_check_places", CheckPlaces, "location_in_id", "location_out_id", "storage_category_id", "company_id")
	void CheckPlaces_Implementation();
	// What it is given is what the user sees.
	STRATA_METHOD("create", AskLinksOnCreate)
	Strata::FRecordset AskLinksOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", AskLinksOnWrite)
	bool AskLinksOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

// class StockLocation(models.Model):
//     _inherit = 'stock.location'
struct FPutawayLocation : Strata::TExtend<FPutawayLocation, FStockLocation>
{
	STRATA_MODEL_CLASS(FPutawayLocation)
	Strata::FMany2one StorageCategoryId = Many2one("storage_category_id", "stock.storage.category").String("Storage Category").Index().OnDelete(Strata::Restrict).Help("How much the place holds, asked when a shelf is chosen for goods.");
	Strata::FOne2many PutawayRuleIds = One2many("putaway_rule_ids", "stock.putaway.rule", "location_in_id").String("Putaway Rules");

	STRATA_CONSTRAINS("_check_storage_category", CheckStorageCategory, "storage_category_id", "company_id")
	void CheckStorageCategory_Implementation();
	STRATA_METHOD("create", AskCategoryOnCreate)
	Strata::FRecordset AskCategoryOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", AskCategoryOnWrite)
	bool AskCategoryOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

#undef LOCTEXT_NAMESPACE
