// The Inventory app's models: the categories units convert within (uom.category), the units themselves (uom.uom),
// where stock lives (stock.location, stock.warehouse), how it moves (stock.picking.type, stock.route, stock.rule),
// the product category tree (product.category) and the one product model (product.product). Other apps include this.
#pragma once

#include <Strata/BaseModels.h>

#include <cmath>
#include <string>
#include <string_view>
#include <vector>

#define LOCTEXT_NAMESPACE "Stock"

// class ResConfigSettings(models.TransientModel):
//     _inherit = 'res.config.settings'
//
// What Inventory lets an administrator choose: the switches that show its units and its storage locations.
struct FStockSettings : Strata::TExtend<FStockSettings, Strata::FResConfigSettings>
{
	STRATA_MODEL_CLASS(FStockSettings)
	Strata::FBoolean GroupUom = Boolean("group_uom").String("Units of measure").Help("Work with units other than Units, and show the unit screens under Inventory's Configuration. While off, quantities are in Units.").Default(false).ForDatabase().ImpliedGroup("stock.group_uom");
	Strata::FBoolean GroupStockMultiLocations =
		Boolean("group_stock_multi_locations").String("Storage Locations").Help("Store stock in more than one place: show the location, route and rule screens under Inventory's Configuration, and let products and categories choose routes.").Default(false).ForDatabase().ImpliedGroup("stock.group_stock_multi_locations");
	Strata::FBoolean GroupStockPickingBatch = Boolean("group_stock_picking_batch").String("Batch Transfers").Help("Pick several transfers in one walk: show the batches, and let operation types put ready transfers together by themselves.").Default(false).ForDatabase().ImpliedGroup("stock.group_stock_picking_batch");

	// Internal transfers are shown while there is more than one place to move goods between (StockOperationType.cpp).
	STRATA_METHOD("set_values", OnSetValues)
	bool OnSetValues_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

// class UomCategory(models.Model):
//     _name = 'uom.category'
//
// Units that convert among themselves, such as Weight or Length. The kind says what sort of quantity they measure.
struct FUnitCategory : Strata::TModel<FUnitCategory>
{
	STRATA_MODEL_CLASS(FUnitCategory)
	static constexpr auto _name = "uom.category";
	static constexpr auto _description = "Unit Category";
	static constexpr auto _order = "name, id";

	Strata::FChar Name = Char("name").Required();
	Strata::FSelection Kind = Selection("kind", {{"count", "Count"}, {"mass", "Mass"}, {"length", "Length"}, {"volume", "Volume"}, {"area", "Area"}, {"time", "Time"}, {"other", "Other"}})
	                              .String("Kind")
	                              .Required()
	                              .Default("other");
	Strata::FOne2many UomIds = One2many("uom_ids", "uom.uom", "category_id").String("Units");
};

// class UomUom(models.Model):
//     _name = 'uom.uom'
//
// A unit of measure within a category. Its factor is how many reference units of the category make one of it:
// g is 0.001 of kg, Dozens is 12 of Units. Rounding is the step one may sell or count in; 0 keeps exact quantities.
struct FUnitOfMeasure : Strata::TModel<FUnitOfMeasure>
{
	STRATA_MODEL_CLASS(FUnitOfMeasure)
	static constexpr auto _name = "uom.uom";
	static constexpr auto _description = "Unit of Measure";
	static constexpr auto _order = "name, id";

	Strata::FChar Name = Char("name").Required();
	Strata::FBoolean Active = Boolean("active").Default(true);
	Strata::FMany2one CategoryId = Many2one("category_id", "uom.category").String("Category").Required().Index().OnDelete(Strata::Restrict);
	Strata::FFloat Factor = Float("factor").String("Factor").Required().Default(1.0).Help("How many reference units of the category are in one of this unit: a dozen has 12.");
	Strata::FFloat Rounding = Float("rounding").String("Rounding Precision").Default(0.01).Help("The step one may sell or count in, such as 0.5 kg. 0 keeps exact quantities.");

	Strata::FConstraint FactorPositive = Check("factor_positive", Strata::FDomain{{.Field = "factor", .OperatorCode = ST_GT, .Value = 0.0}}, "The factor must be greater than zero.");
	Strata::FConstraint RoundingNotNegative = Check("rounding_not_negative", Strata::FDomain{{.Field = "rounding", .OperatorCode = ST_GE, .Value = 0.0}}, "The rounding step cannot be negative.");

	// A quantity of this unit in another unit of the same category, rounded to the target's rounding when asked.
	// Across categories it is refused: only units of one category convert among themselves.
	STRATA_METHOD("_compute_quantity", ComputeQuantity)
	double ComputeQuantity_Implementation(double Quantity, FRecordset ToUnit, bool bRound)
	{
		if (ToUnit.IsEmpty())
		{
			throw Strata::FError(LOCTEXT("MissingTargetUnit", "Choose a unit of measure to convert to."));
		}
		const FRecordset FromCategory = Related("category_id");
		const FRecordset ToCategory = ToUnit.Related("category_id");
		if (FromCategory.Id() != ToCategory.Id())
		{
			throw Strata::FError(Strata::FLocText::Format(LOCTEXT("DifferentCategories", "{0} ({1}) and {2} ({3}) are not units of the same category, so one cannot be converted into the other."), std::string(Name.Get()), std::string(FromCategory.Get("name").AsStr()), std::string(ToUnit.Get("name").AsStr()), std::string(ToCategory.Get("name").AsStr())));
		}
		const double Converted = Quantity * Factor.Get() / ToUnit.Get("factor").AsFloat();
		const double Step = ToUnit.Get("rounding").AsFloat();
		return bRound && Step > 0 ? Strata::RoundTo(Converted, Step) : Converted;
	}
	// Odoo's: what was moved, held or kept in a unit would mean another amount if its ratio or category changed. Asked as
	// the system, whoever may see the stock, once the user's right to change the units was asked (Super), in the same step.
	STRATA_METHOD("write", RefuseUsedChange)
	bool RefuseUsedChange_Implementation(Strata::FSuper Super, Strata::FVals Vals)
	{
		const Strata::FRecordset Changed = Strata::FRecordset::Filtered([&](const Strata::FRecordset& Unit)
		{
			const bool bFactor = Vals.Has("factor") && std::abs(Vals.Get("factor").AsFloat() - Unit.Get("factor").AsFloat()) > 1e-12;
			return bFactor || (Vals.Has("category_id") && Vals.Get("category_id").AsInt() != Unit.Related("category_id").Id());
		});
		const Strata::FValue Units = Strata::FValue::Ids(Changed);
		const auto bUsedBy = [&](std::string_view Model, Strata::FDomain Conditions)
		{ return !Changed.IsEmpty() && !Strata::Base::Search(Env().Sudo()[Model], Conditions.Limit(1)).IsEmpty(); };
		// A move or line counts in the unit when it is its own or its product's. Odoo counts open ones alone: its stored
		// product quantities do not follow a unit's ratio. Ours do (they are worked out from it), so a done one counts too,
		// else what it moved would read otherwise afterwards.
		const Strata::FDomain Counted = (Strata::FDomain{{.Field = "uom_id", .OperatorCode = ST_IN, .Value = Units}} || Strata::FDomain{{.Field = "product_id.uom_id", .OperatorCode = ST_IN, .Value = Units}}) && Strata::FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}};
		const Strata::FDomain Kept = Strata::FDomain{{.Field = "product_id.uom_id", .OperatorCode = ST_IN, .Value = Units}} && (Strata::FDomain{{.Field = "quantity", .OperatorCode = ST_NE, .Value = 0.0}} || Strata::FDomain{{.Field = "reserved_quantity", .OperatorCode = ST_NE, .Value = 0.0}});
		bool bDone = false;
		Env().Atomic([&]
		{
			bDone = Super(Vals);
			if (bUsedBy("stock.move", Counted) || bUsedBy("stock.move.line", Counted) || bUsedBy("stock.quant", Kept))
			{
				throw Strata::FError(LOCTEXT("UnitInUse", "You cannot change the ratio of this unit of measure as some products with this UoM have already been moved or are currently reserved."));
			}
		});
		return bDone;
	}
};

namespace Stock
{
	// Gives each place at or under these the warehouse it is part of, as Odoo's stored _compute_warehouse_id: that whose
	// view is the nearest place above it, or the place itself; none outside every warehouse. Routes, rules and
	// reports read it on every place, so it is kept whenever a place is made or moved and a warehouse gets its view
	// (Stock.cpp, StockWarehouse.cpp). As the system: of archived warehouses and places too. Gives the places it changed.
	std::vector<st_id> RefreshWarehouses(const Strata::FEnv& Where, const std::vector<st_id>& Places);
} // namespace Stock

// class StockLocation(models.Model):
//     _name = 'stock.location'
//     _parent_name = 'location_id'
//     _parent_store = True
//
// A place stock may be in: a warehouse's shelves, a vendor, a customer, or a virtual place such as production. Its
// complete name is the names on the way down from the root joined by slashes, and follows a rename or a move above it.
struct FStockLocation : Strata::TModel<FStockLocation>
{
	STRATA_MODEL_CLASS(FStockLocation)
	static constexpr auto _name = "stock.location";
	static constexpr auto _description = "Location";
	static constexpr auto _rec_name = "complete_name";
	static constexpr auto _order = "complete_name, id";
	static constexpr auto _parent_name = "location_id";
	static constexpr bool _parent_store = true;

	Strata::FChar Name = Char("name").Required();
	// Kept in the table so lists sort and search by the whole name; Stock.cpp works it out again whenever a name, a type or a parent changes.
	Strata::FChar CompleteName = Char("complete_name").String("Complete Name").Readonly();
	Strata::FBoolean Active = Boolean("active").Default(true);
	Strata::FChar Barcode = Char("barcode");
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Index();
	Strata::FMany2one LocationId = Many2one("location_id", "stock.location").String("Parent Location").Index().OnDelete(Strata::Cascade);
	Strata::FSelection Usage = Selection("usage", {{"supplier", "Vendor"}, {"view", "View"}, {"internal", "Internal"}, {"customer", "Customer"}, {"inventory", "Inventory Loss"}, {"production", "Production"}, {"transit", "Transit"}}).Required().Default("internal");
	// The warehouse the place is part of, kept by Stock::RefreshWarehouses: what is written to it is worked out again.
	Strata::FMany2one WarehouseId = Many2one("warehouse_id", "stock.warehouse").String("Warehouse").Readonly().Index();
	Strata::FInteger Sequence = Integer("sequence").Default(10).Help("The walking order on a pick round.");
	Strata::FBoolean ChainOnly = Boolean("chain_only").Help("Stock here belongs to the order it was brought for (pack zone, output, production staging).");
	Strata::FBoolean ReplenishLocation = Boolean("replenish_location").String("Replenish Location").Help("What runs short here is looked at by itself, beside the stock of the whole warehouse.");
	Strata::FInteger CyclicInventoryFrequency = Integer("cyclic_inventory_frequency").String("Inventory Frequency (days)");
	Strata::FDate LastInventoryDate = Date("last_inventory_date").String("Last Inventory Date");
	Strata::FDate NextInventoryDate = Date("next_inventory_date").String("Next Inventory Date");
	Strata::FBoolean AllowNegative = Boolean("allow_negative").Help("Quantities here may go below zero.");

	Strata::FConstraint CyclicInventoryNotNegative = Check("cyclic_inventory_frequency_not_negative", Strata::FDomain{{.Field = "cyclic_inventory_frequency", .OperatorCode = ST_GE, .Value = 0}}, "The inventory frequency cannot be negative.");

	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// Gives every place the complete name of now: run when Inventory is installed or upgraded (data/stock_route_data.xml).
	STRATA_METHOD("_name_anew", NameAnew)
	void NameAnew_Implementation();
	// Refused while other places are in it, or a warehouse or an operation type names it.
	STRATA_METHOD("unlink", RefuseUnlinkWhileUsed)
	bool RefuseUnlinkWhileUsed_Implementation(Strata::FSuper Super);
	Strata::FRecordRule LocationCompRule = Rule("stock_location_comp_rule", LOCTEXT("RuleLocationCompany", "Locations of every company, and of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = Strata::FValue()}} || Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();
};

// class StockWarehouse(models.Model):
//     _name = 'stock.warehouse'
//
// A place a company receives, stores and ships goods from. Its steps say how many operations a receipt or a delivery
// takes; the locations, operation types and routes they make are kept by the warehouse generator.
struct FStockWarehouse : Strata::TModel<FStockWarehouse>
{
	STRATA_MODEL_CLASS(FStockWarehouse)
	static constexpr auto _name = "stock.warehouse";
	static constexpr auto _description = "Warehouse";
	static constexpr auto _order = "sequence, id";

	Strata::FChar Name = Char("name").Required();
	Strata::FChar Code = Char("code").String("Short Name").Required().Size(5).DefaultFrom("_default_code");
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Required().DefaultFrom("_default_company");
	Strata::FMany2one PartnerId = Many2one("partner_id", "res.partner").String("Address");
	Strata::FInteger Sequence = Integer("sequence").Default(10);
	Strata::FBoolean Active = Boolean("active").Default(true);
	// later: the warehouse form's generated-links page needs a view condition that shows a page only in debug mode.
	Strata::FMany2one ViewLocationId = Many2one("view_location_id", "stock.location").String("View Location").Readonly();
	Strata::FMany2one LotStockId = Many2one("lot_stock_id", "stock.location").String("Stock Location").Readonly();
	Strata::FMany2one WhInputStockLocId = Many2one("wh_input_stock_loc_id", "stock.location").String("Input Location").Readonly();
	Strata::FMany2one WhQcStockLocId = Many2one("wh_qc_stock_loc_id", "stock.location").String("Quality Control Location").Readonly();
	Strata::FMany2one WhOutputStockLocId = Many2one("wh_output_stock_loc_id", "stock.location").String("Output Location").Readonly();
	Strata::FMany2one WhPackStockLocId = Many2one("wh_pack_stock_loc_id", "stock.location").String("Pack Location").Readonly();
	// later: the steps are drawn with widget="radio"; the client has no radio widget yet.
	Strata::FSelection ReceptionSteps = Selection("reception_steps", {{"one_step", "Receive and store (1 step)"}, {"two_steps", "Receive then store (2 steps)"}, {"three_steps", "Receive, inspect, then store (3 steps)"}}).String("Reception Steps").Required().Default("one_step");
	Strata::FSelection DeliverySteps = Selection("delivery_steps", {{"ship_only", "Deliver (1 step)"}, {"pick_ship", "Pick then deliver (2 steps)"}, {"pick_pack_ship", "Pick, pack, then deliver (3 steps)"}}).String("Delivery Steps").Required().Default("ship_only");
	Strata::FMany2one InTypeId = Many2one("in_type_id", "stock.picking.type").String("Receipt Type").Readonly();
	Strata::FMany2one QcTypeId = Many2one("qc_type_id", "stock.picking.type").String("Quality Control Type").Readonly();
	Strata::FMany2one StoreTypeId = Many2one("store_type_id", "stock.picking.type").String("Storage Type").Readonly();
	Strata::FMany2one IntTypeId = Many2one("int_type_id", "stock.picking.type").String("Internal Type").Readonly();
	Strata::FMany2one PickTypeId = Many2one("pick_type_id", "stock.picking.type").String("Pick Type").Readonly();
	Strata::FMany2one PackTypeId = Many2one("pack_type_id", "stock.picking.type").String("Pack Type").Readonly();
	Strata::FMany2one OutTypeId = Many2one("out_type_id", "stock.picking.type").String("Delivery Type").Readonly();
	Strata::FMany2one ReceptionRouteId = Many2one("reception_route_id", "stock.route").String("Reception Route").Readonly();
	Strata::FMany2one DeliveryRouteId = Many2one("delivery_route_id", "stock.route").String("Delivery Route").Readonly();
	Strata::FMany2many ResupplyWhIds = Many2many("resupply_wh_ids", "stock.warehouse").String("Resupply From");
	Strata::FOne2many ResupplyRouteIds = One2many("resupply_route_ids", "stock.route", "supplied_wh_id").String("Resupply Routes");

	Strata::FConstraint UniqueName = Unique("warehouse_name_company_uniq", {"name", "company_id"}, "Another warehouse of this company has this name already.");
	Strata::FConstraint UniqueCode = Unique("warehouse_code_company_uniq", {"code", "company_id"}, "Another warehouse of this company has this short name already.");

	// Makes what a warehouse is made of with it, and keeps it in step with its steps, name and code (StockWarehouse.cpp).
	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// Refused while places, operation types, rules or routes are of it: they would be left of no warehouse (archive it).
	STRATA_METHOD("unlink", RefuseUnlinkWhileUsed)
	bool RefuseUnlinkWhileUsed_Implementation(Strata::FSuper Super);

	STRATA_METHOD("_default_company", DefaultCompany)
	Strata::FValue DefaultCompany_Implementation()
	{
		return Strata::FValue::Ref(Env().Company().Id());
	}

	// A short name for a warehouse made without one: WH001, WH002, and so on, past those already used in its company.
	STRATA_METHOD("_default_code", DefaultCode)
	Strata::FValue DefaultCode_Implementation()
	{
		const Strata::FRecordset Existing = Env()["stock.warehouse"];
		const auto Company = Env().Company().Id();
		// untested: a thousand warehouses cannot all be made in one test, so the end of the loop is not reached
		for (int Number = 1; Number < 1000; ++Number)
		{
			const std::string Digits = std::to_string(Number);
			const std::string Candidate = "WH" + std::string(3 - Digits.size(), '0') + Digits;
			if (Strata::Base::Search(Existing, Strata::FDomain{{.Field = "code", .OperatorCode = ST_EQ, .Value = Candidate}, {.Field = "company_id", .OperatorCode = ST_EQ, .Value = Strata::FValue::Ref(Company)}}.WithArchived()).IsEmpty())
			{
				return {Env().Hold(Candidate)};
			}
		}
		// untested: as above
		return {};
	}
	Strata::FRecordRule WarehouseCompRule = Rule("stock_warehouse_comp_rule", LOCTEXT("RuleWarehouseCompany", "Warehouses of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();
};

// class StockPickingType(models.Model):
//     _name = 'stock.picking.type'
//
// One kind of operation a warehouse does, such as receiving, picking or shipping: its sequence, where it takes stock
// from and puts it, and how it reserves and batches the moves.
struct FStockPickingType : Strata::TModel<FStockPickingType>
{
	STRATA_MODEL_CLASS(FStockPickingType)
	static constexpr auto _name = "stock.picking.type";
	static constexpr auto _description = "Picking Type";
	static constexpr auto _order = "sequence, id";

	Strata::FChar Name = Char("name").Required();
	Strata::FSelection Code = Selection("code", {{"incoming", "Receipt"}, {"outgoing", "Delivery"}, {"internal", "Internal Transfer"}}).String("Type of Operation").Required().Default("incoming");
	Strata::FMany2one SequenceId = Many2one("sequence_id", "ir.sequence").String("Numbering").Copy(false).Help("Made with the operation type, from its prefix.");
	Strata::FChar SequenceCode = Char("sequence_code").String("Sequence Prefix").Required().Help("What the numbers of its transfers start with, after the short name of the warehouse: IN gives WH001/IN/00001.");
	Strata::FMany2one WarehouseId = Many2one("warehouse_id", "stock.warehouse").String("Warehouse").Index().DefaultFrom("_default_warehouse").CheckCompany();
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Required().DefaultFrom("_default_company");
	Strata::FBoolean Active = Boolean("active").Default(true);
	Strata::FInteger Sequence = Integer("sequence");
	Strata::FChar Barcode = Char("barcode").Copy(false);
	Strata::FSelection Step = Selection("step", {{"receive", "Receive"}, {"inspect", "Inspect"}, {"put_away", "Put away"}, {"pick", "Pick"}, {"pack", "Pack"}, {"ship", "Ship"}, {"transfer", "Between warehouses"}, {"internal", "Internal"}});
	Strata::FMany2one DefaultLocationSrcId = Many2one("default_location_src_id", "stock.location").String("Default Source Location").CheckCompany().Help("Where its transfers take goods from, unless a transfer says otherwise.");
	Strata::FMany2one DefaultLocationDestId = Many2one("default_location_dest_id", "stock.location").String("Default Destination Location").CheckCompany().Help("Where its transfers bring goods, unless a transfer says otherwise.");
	Strata::FMany2one ReturnPickingTypeId = Many2one("return_picking_type_id", "stock.picking.type").String("Operation Type for Returns").CheckCompany().Help("What goods of this operation come back with, or go back with, when they are returned.");
	Strata::FMany2one RejectLocationId = Many2one("reject_location_id", "stock.location").String("Reject Location").Help("Where an inspection sends what it rejects.");
	Strata::FBoolean PackageRequired = Boolean("package_required").String("Must Be Packed").Help("Every line leaves in a pack.");
	Strata::FSelection ReservationMethod = Selection("reservation_method", {{"at_confirm", "At confirmation"}, {"manual", "Manually"}, {"by_date", "Before the scheduled date"}}).String("Reservation Method").Default("at_confirm").Help("When goods are held back for its transfers.");
	Strata::FInteger ReservationDaysBefore = Integer("reservation_days_before").String("Days Before").Help("How many days before the scheduled date goods are held back for a transfer.");
	Strata::FInteger ReservationDaysBeforePriority = Integer("reservation_days_before_priority").String("Days Before When Starred").Help("The same for a transfer marked as urgent.");
	Strata::FSelection MoveType = Selection("move_type", {{"direct", "As soon as possible"}, {"one", "When all is ready"}}).String("Shipping Policy").Default("direct").Help("Whether its transfers go with what is there, or wait until everything is.");
	Strata::FSelection CreateBackorder = Selection("create_backorder", {{"ask", "Ask"}, {"always", "Always"}, {"never", "Never"}}).String("Create Backorder").Default("ask").Help("When only a part is done, whether the rest is kept as a transfer of its own.");
	Strata::FBoolean UseCreateLots = Boolean("use_create_lots").String("Create Lots").Groups("stock.group_production_lot").Default(true);
	Strata::FBoolean UseExistingLots = Boolean("use_existing_lots").String("Use Existing Lots").Groups("stock.group_production_lot").Default(true);
	// later: print_on_validate_ids, which needs a model for ir.actions.report.
	Strata::FInteger BatchMaxLines = Integer("batch_max_lines").String("Maximum Lines").Groups("stock.group_stock_picking_batch");
	Strata::FInteger BatchMaxPickings = Integer("batch_max_pickings").String("Maximum Transfers").Groups("stock.group_stock_picking_batch");
	Strata::FFloat BatchMaxWeight = Float("batch_max_weight").String("Maximum Weight").Groups("stock.group_stock_picking_batch");
	Strata::FBoolean BatchGroupByPartner = Boolean("batch_group_by_partner").String("Group by Contact").Groups("stock.group_stock_picking_batch");
	Strata::FBoolean BatchGroupByDestination = Boolean("batch_group_by_destination").String("Group by Destination").Groups("stock.group_stock_picking_batch");
	Strata::FBoolean BatchGroupBySrcLoc = Boolean("batch_group_by_src_loc").String("Group by Source Location").Groups("stock.group_stock_picking_batch");
	Strata::FBoolean BatchGroupByDestLoc = Boolean("batch_group_by_dest_loc").String("Group by Destination Location").Groups("stock.group_stock_picking_batch");

	STRATA_METHOD("_default_company", DefaultCompany)
	Strata::FValue DefaultCompany_Implementation()
	{
		return Strata::FValue::Ref(Env().Company().Id());
	}
	Strata::FRecordRule PickingTypeCompRule = Rule("stock_picking_type_comp_rule", LOCTEXT("RulePickingTypeCompany", "Operation types of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();

	// What was not given is filled in and what was given is asked for, its numbering is made with it and follows its prefix
	// and its warehouse, and a copy counts by itself (StockOperationType.cpp).
	STRATA_METHOD("create", MakeWhole)
	Strata::FRecordset MakeWhole_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", KeepNumbering)
	bool KeepNumbering_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("copy", CopyWithOwnCode)
	Strata::FRecordset CopyWithOwnCode_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_CONSTRAINS("_check_places", CheckPlaces, "default_location_src_id", "default_location_dest_id")
	void CheckPlaces_Implementation();
	STRATA_METHOD("_default_warehouse", DefaultWarehouse)
	Strata::FValue DefaultWarehouse_Implementation();
	STRATA_ONCHANGE("_onchange_operation", OnchangeOperation, "code", "warehouse_id")
	Strata::FVals OnchangeOperation_Implementation();
	STRATA_ONCHANGE("_onchange_company_id", OnchangeCompany, "company_id")
	void OnchangeCompany_Implementation();
	STRATA_ONCHANGE("_onchange_sequence_code", OnchangeSequenceCode, "sequence_code", "warehouse_id")
	Strata::FVals OnchangeSequenceCode_Implementation();
	// Gives the types there were before this version what they lack; run when Inventory is installed or upgraded.
	STRATA_METHOD("_bring_up_to_date", BringUpToDate)
	void BringUpToDate_Implementation();

private:
	void ProposePlaces();
};

// class StockRoute(models.Model):
//     _name = 'stock.route'
//
// A way stock goes from where it is to where it is wanted, made of rules. A product, a category or a warehouse may
// name it.
struct FStockRoute : Strata::TModel<FStockRoute>
{
	STRATA_MODEL_CLASS(FStockRoute)
	static constexpr auto _name = "stock.route";
	static constexpr auto _description = "Route";
	static constexpr auto _order = "sequence, id";

	Strata::FChar Name = Char("name").Required();
	Strata::FBoolean Active = Boolean("active").Default(true);
	Strata::FInteger Sequence = Integer("sequence");
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company");
	Strata::FOne2many RuleIds = One2many("rule_ids", "stock.rule", "route_id").String("Rules");
	Strata::FBoolean ProductSelectable = Boolean("product_selectable").String("Selectable on Products");
	Strata::FBoolean ProductCategSelectable = Boolean("product_categ_selectable").String("Selectable on Product Categories");
	Strata::FBoolean WarehouseSelectable = Boolean("warehouse_selectable").String("Selectable on Warehouses");
	Strata::FBoolean PackageTypeSelectable = Boolean("package_type_selectable").String("Selectable on Package Types").Groups("stock.group_tracking_lot").Help("A package type may name it: what arrives in such a package then goes this way.");
	Strata::FMany2many WarehouseIds = Many2many("warehouse_ids", "stock.warehouse").String("Warehouses");
	Strata::FMany2one SuppliedWhId = Many2one("supplied_wh_id", "stock.warehouse").String("Supplied Warehouse");
	Strata::FMany2one SupplierWhId = Many2one("supplier_wh_id", "stock.warehouse").String("Supplier Warehouse");
	Strata::FRecordRule RouteCompRule = Rule("stock_route_comp_rule", LOCTEXT("RuleRouteCompany", "Routes of every company, and of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = Strata::FValue()}} || Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();

	// The places, types, routes and warehouses it is given are ones the user sees (StockWarehouse.cpp).
	STRATA_METHOD("create", AskLinksOnCreate)
	Strata::FRecordset AskLinksOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", AskLinksOnWrite)
	bool AskLinksOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// A route's rules go with it: not while one of them is out of the user's sight.
	STRATA_METHOD("unlink", KeepRulesOfOthers)
	bool KeepRulesOfOthers_Implementation(Strata::FSuper Super);
};

// class StockRule(models.Model):
//     _name = 'stock.rule'
//
// One step of a route: stock is pulled from a source location to a destination, or pushed on to another route, by
// an operation type.
struct FStockRule : Strata::TModel<FStockRule>
{
	STRATA_MODEL_CLASS(FStockRule)
	static constexpr auto _name = "stock.rule";
	static constexpr auto _description = "Rule";
	static constexpr auto _order = "sequence, id";

	Strata::FChar Name = Char("name").Required();
	Strata::FSelection Action = Selection("action", {{"pull", "Pull from"}, {"push", "Push to"}, {"pull_push", "Pull and push"}}).Required();
	Strata::FMany2one LocationSrcId = Many2one("location_src_id", "stock.location").String("Source Location").Required();
	Strata::FMany2one LocationDestId = Many2one("location_dest_id", "stock.location").String("Destination Location").Required();
	Strata::FBoolean LocationDestFromRule = Boolean("location_dest_from_rule").String("Goes Straight to the Destination").Default(true).Help("Ticked, the move ends at the rule's destination. Otherwise it ends where its operation type puts goods down, and push rules take them on from there, step by step.");
	Strata::FMany2one RouteId = Many2one("route_id", "stock.route").String("Route").Required().OnDelete(Strata::Cascade);
	Strata::FMany2one PickingTypeId = Many2one("picking_type_id", "stock.picking.type").String("Operation Type").Required();
	Strata::FSelection ProcureMethod = Selection("procure_method", {{"make_to_stock", "Take from stock"}, {"make_to_order", "Order for this demand"}, {"mts_else_mto", "Stock, else order"}}).String("Procurement Method").Required().Default("make_to_stock");
	Strata::FInteger Delay = Integer("delay").Help("Days the move waits before it is expected.");
	Strata::FBoolean PropagateCancel = Boolean("propagate_cancel").String("Propagate Cancel");
	Strata::FMany2one WarehouseId = Many2one("warehouse_id", "stock.warehouse").String("Warehouse");
	Strata::FMany2one PropagateWarehouseId = Many2one("propagate_warehouse_id", "stock.warehouse").String("Propagate Warehouse");
	Strata::FSelection Auto = Selection("auto", {{"manual", "Manual"}, {"transparent", "Transparent"}}).Default("manual");
	Strata::FInteger Sequence = Integer("sequence");
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company");
	Strata::FMany2one PartnerAddressId = Many2one("partner_address_id", "res.partner").String("Partner Address");
	Strata::FBoolean Active = Boolean("active").Default(true);
	Strata::FRecordRule RuleCompRule = Rule("stock_rule_comp_rule", LOCTEXT("RuleRuleCompany", "Rules of every company, and of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = Strata::FValue()}} || Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();

	// The places, types, routes and warehouses it is given are ones the user sees (StockWarehouse.cpp).
	STRATA_METHOD("create", AskLinksOnCreate)
	Strata::FRecordset AskLinksOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", AskLinksOnWrite)
	bool AskLinksOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

// class ProductCategory(models.Model):
//     _name = 'product.category'
//
// A category of products, under another category or at the root of the tree. Its complete name is the names on the
// way down from the root joined by slashes, and follows a rename above it.
struct FProductCategory : Strata::TModel<FProductCategory>
{
	STRATA_MODEL_CLASS(FProductCategory)
	static constexpr auto _name = "product.category";
	static constexpr auto _description = "Product Category";
	static constexpr auto _rec_name = "complete_name";
	static constexpr auto _order = "complete_name, id";
	static constexpr bool _parent_store = true;

	Strata::FChar Name = Char("name").Required();
	Strata::FMany2one ParentId = Many2one("parent_id", "product.category").String("Parent Category").Index().OnDelete(Strata::Cascade);
	// Kept in the table so lists sort and search by the whole name; Stock.cpp works it out again whenever a name or a parent changes.
	Strata::FChar CompleteName = Char("complete_name").String("Complete Name").Readonly();
	Strata::FMany2many RouteIds = Many2many("route_ids", "stock.route").String("Routes");

	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

// class ProductProduct(models.Model):
//     _name = 'product.product'
//
// The one product model: no template or variant split. A product's unit may only change to another unit of the same
// category, even when nothing else has used the product yet.
struct FProductProduct : Strata::TModel<FProductProduct>
{
	STRATA_MODEL_CLASS(FProductProduct)
	static constexpr auto _name = "product.product";
	static constexpr auto _description = "Product";
	static constexpr auto _order = "name, id";

	Strata::FChar Name = Char("name").Required().TextIndex();
	Strata::FChar DefaultCode = Char("default_code").String("Internal Reference").Index();
	Strata::FSelection Type = Selection("type", {{"consu", "Goods"}, {"service", "Service"}, {"combo", "Combo"}}).String("Type").Required().Default("consu").Help("Goods are physical, Services are not, and a Combo groups several products.");
	Strata::FMany2one CategId = Many2one("categ_id", "product.category").String("Product Category").Required().DefaultFrom("_default_categ").OnDelete(Strata::Restrict);
	Strata::FMany2one UomId = Many2one("uom_id", "uom.uom").String("Unit of Measure").Required().DefaultFrom("_default_uom").OnDelete(Strata::Restrict);
	Strata::FMonetary ListPrice = Monetary("list_price").String("Sales Price").Default(1.0);
	Strata::FBoolean Active = Boolean("active").Default(true);
	Strata::FBoolean SaleOk = Boolean("sale_ok").String("Can be Sold").Default(true);
	Strata::FBoolean PurchaseOk = Boolean("purchase_ok").String("Can be Purchased").Default(true);
	Strata::FText Description = Text("description").String("Internal Note");
	Strata::FText DescriptionSale = Text("description_sale").String("Sales Description");
	Strata::FText DescriptionPurchase = Text("description_purchase").String("Purchase Description");
	Strata::FMany2one Image1920 = Image("image_1920").String("Image");
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Index().Help("Empty: shared by every company.");
	Strata::FFloat Weight = Float("weight").Default(0.0);
	Strata::FFloat Volume = Float("volume").Default(0.0);
	Strata::FMany2many RouteIds = Many2many("route_ids", "stock.route").String("Routes");

	// later: standard_price, the cost per company, waits for framework piece F8.
	// later: families, attributes and combinations (product.attribute, product.family.value, is_family, family_id, family_value_ids, combination_value_ids and combination_key).
	// later: anything needing the stock engine: quantities on hand (qty_available, virtual_available, free_qty, incoming_qty, outgoing_qty).
	// later: product.uom (product_uom_ids), barcode, sequence, product_tag_ids, the sale and purchase line warnings, and the purchase unit (product.supplierinfo.uom_id) wait for later cuts.

	Strata::FRecordRule CompanyRule = Rule("product_comp_rule", LOCTEXT("RuleProductCompany", "Products of every company, and of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = Strata::FValue()}} || Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}})
	                                      .Global();

	STRATA_METHOD("_default_categ", DefaultCateg)
	Strata::FValue DefaultCateg_Implementation()
	{
		return Strata::FValue::Ref(Env().Ref("stock.product_category_all").Id());
	}

	STRATA_METHOD("_default_uom", DefaultUom)
	Strata::FValue DefaultUom_Implementation()
	{
		return Strata::FValue::Ref(Env().Ref("stock.uom_units").Id());
	}

	// A product's unit changes only within its category, and not once it was moved (Stock.cpp). The routes a product
	// is given are ones the user sees.
	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);

	// What orders ask of a product, and another app may answer for those it makes (Stock.cpp, 1086).
	STRATA_METHOD("_name_on_papers", NameOnPapers)
	std::string NameOnPapers_Implementation(std::string_view Called);
	STRATA_METHOD("_priced_as", PricedAs)
	Strata::FRecordset PricedAs_Implementation() noexcept(false);
	STRATA_METHOD("_check_may_be_ordered", CheckMayBeOrdered)
	void CheckMayBeOrdered_Implementation();
};

namespace Stock
{
	// Asked of one product each, as whoever makes the order, and not callable from outside.
	inline constexpr Strata::TMethod<std::string_view(std::string_view)> NameOnPapers{"_name_on_papers"}; // what an order's line calls it, or makes of what a vendor calls it (empty: nothing of their own)
	inline constexpr Strata::TMethod<Strata::FRecordset()> PricedAs{"_priced_as"};                        // the products whose prices are its own as well, the nearest first
	inline constexpr Strata::TMethod<void()> CheckMayBeOrdered{"_check_may_be_ordered"};                  // refuses one that nobody can sell or buy as it is
} // namespace Stock

// class IrSetting(models.Model):
//     _inherit = 'ir.setting'
//
// Keeps the units role given to Inventory users in step with the Units of measure switch. The menus ask for that role,
// so how the setting stands is decided by the group on the server, also for menus.
struct FStockSetting : Strata::TExtend<FStockSetting, Strata::FIrSetting>
{
	STRATA_MODEL_CLASS(FStockSetting)
	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

#undef LOCTEXT_NAMESPACE
