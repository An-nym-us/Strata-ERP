// Lots and serial numbers followed through the stock: how a product is stored, the numbers and dates of its lots, which
// stock goes out first (removal strategies), whose stock may be taken (consignment) and what other apps may call. What
// they do is in StockLots.cpp (products, lots, validation), StockLotNumbers.cpp (numbering), StockRemoval.cpp (the order
// stock goes out in) and StockTrace.cpp (where a lot came from and went).
#pragma once

#include "StockMoves.h"

#include <string>
#include <string_view>

namespace Stock
{
	// Gives every open line of a product stored by lot or serial that has no number yet the next one (StockLotNumbers.cpp).
	inline constexpr Strata::TMethod<std::string_view()> NumberLines{"action_number_lines"};
	// The daily job that tells the people responsible of lots about to expire (StockLots.cpp).
	inline constexpr Strata::TMethod<void()> AlertExpiry{"_cron_alert_expiry"};
	// Whether a line of this operation type may name a lot that is not there yet, which is then made: where the type
	// makes lots, and for a move of no operation type.
	bool MayCreateLots(const Strata::FRecordset& OperationType);
	// The done lines that brought what a done line took, and those that took what it brought, as the user may read them.
	Strata::FRecordset LinesBefore(const Strata::FRecordset& Line);
	Strata::FRecordset LinesAfter(const Strata::FRecordset& Line);
} // namespace Stock

namespace StockEngine
{
	// Refuses to switch lots and serial numbers off while a product is stored by them: nobody could name the lot its next
	// transfer asks for.
	void RequireNoNumberedProducts(const Strata::FEnv& Where);
	// Refuses to switch Consignment off while goods of somebody else lie in a warehouse or are on their way: no screen would
	// say any more whose they are.
	void RequireNoGoodsOfOthers(const Strata::FEnv& Where);
	// What a person typed or scanned, without the blanks before and after it.
	std::string WithoutSpacesAround(std::string_view Text);
	// Whether lots and serial numbers are switched on for people (the settings).
	bool UsesLots(const Strata::FEnv& Env);
	// Whether the lot is past its expiration date ("expired") or its removal date ("removal"): nothing when it is neither, and
	// nothing while lots are off, as a transfer would be held up by a date nobody is shown.
	Strata::FValue PastDateOf(const Strata::FRecordset& Lot);
	// Offers the removal strategies that go by lots or by packages while their part is switched on, and only then
	// (StockRemoval.cpp).
	void OfferRemovalStrategies(const Strata::FEnv& Where);
	// Whether the product's stock is counted: goods, unless they are stored without counting. What is not counted has no
	// quants, holds nothing back and is always all there.
	bool CountsProduct(const Strata::FRecordset& Product);
	// Whether the product is stored by lot or by serial, and whether by serial: one number for each piece.
	bool IsNumbered(const Strata::FRecordset& Product);
	bool IsSerial(const Strata::FRecordset& Product);
	// Whether a quant is kept for a move's or line's product at its place `Link` ("location_id", "location_dest_id"): one
	// that keeps stock, of a product that is counted.
	bool CountsStock(const Strata::FRecordset& One, std::string_view Link);
	// Before the stock moves: every line of a numbered product gets its lot (the one it says, or the one of its lot name,
	// found or made), or is refused. A serial is one piece. The rows of the serials are kept, by id, so that two who
	// bring the same one in at once are asked one after the other.
	void GiveLinesTheirLots(const Strata::FRecordset& Lines);
	// After the stock moved: refuses when a serial of the lines is now on hand more than once.
	void RefuseSerialsTwice(const Strata::FRecordset& Lines);
	// After the stock moved: writes on each line how much of a consignment vendor's stock it used up.
	void NoteConsigned(const Strata::FRecordset& Lines);
	// The lots a move may still take, once its lines are done: a serial that went does not go again with the rest.
	Strata::FRecordset LotsStillAsked(const Strata::FRecordset& Move);

	// Quants in the order they are to be taken from, the same for whoever asks: the company's own before a vendor's, those
	// with a number before those without, then by the removal strategy of the move's product and place. `Wanted`: how much
	// is to be taken, which decides which packages are opened (StockRemoval.cpp).
	std::vector<Strata::FRecordset> InRemovalOrder(const Strata::FRecordset& Move, const Strata::FDomain& Which, double Wanted);
	// The same of quants found already, in the database's order for the method (StoredOrderOf, RemovalMethodFor).
	std::vector<Strata::FRecordset> InRemovalOrder(const std::string& Method, const std::vector<Strata::FRecordset>& Quants, double Wanted);
	std::string RemovalMethodFor(const Strata::FRecordset& Move);
	std::string_view StoredOrderOf(const std::string& Method) noexcept;
} // namespace StockEngine

// class RemovalStrategy(models.Model):
//     _name = 'product.removal'
//
// Which stock goes out first. The five there are come with the app.
struct FProductRemoval : Strata::TModel<FProductRemoval>
{
	STRATA_MODEL_CLASS(FProductRemoval)
	static constexpr auto _name = "product.removal";
	static constexpr auto _description = "Removal Strategy";
	static constexpr auto _order = "id";

	Strata::FChar Name = Char("name").String("Name").Required();
	Strata::FSelection Method = Selection("method", {{"fifo", "First In First Out"}, {"lifo", "Last In First Out"}, {"fefo", "First Expired First Out"}, {"closest", "Closest Location"}, {"least_packages", "Least Packages"}}).String("Method").Required().Secret(); // for the engine: the name says it, and its choices would name a part that is switched off
	// One that goes by lots or packages is archived, and so not offered, while that part is switched off. Where it is chosen
	// already it stays.
	Strata::FBoolean Active = Boolean("active").String("Active").Default(true);

	STRATA_METHOD("create", OfferOnCreate)
	Strata::FRecordset OfferOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

// class ProductCategory(models.Model):
//     _inherit = 'product.category'
struct FRemovalCategory : Strata::TExtend<FRemovalCategory, FProductCategory>
{
	STRATA_MODEL_CLASS(FRemovalCategory)
	Strata::FMany2one RemovalStrategyId = Many2one("removal_strategy_id", "product.removal").String("Force Removal Strategy").OnDelete(Strata::Restrict).Help("Which stock of these products goes out first, wherever it is. Empty: as the place says.");
};

// class StockLocation(models.Model):
//     _inherit = 'stock.location'
struct FRemovalLocation : Strata::TExtend<FRemovalLocation, FStockLocation>
{
	STRATA_MODEL_CLASS(FRemovalLocation)
	Strata::FMany2one RemovalStrategyId = Many2one("removal_strategy_id", "product.removal").String("Removal Strategy").OnDelete(Strata::Restrict).Help("Which stock goes out of this place first. Empty: as the place it is in says, and first in, first out when none does.");
};

// class ResConfigSettings(models.TransientModel):
//     _inherit = 'res.config.settings'
//
// The switch that shows lots and serial numbers: on products, transfers, the stock on hand and in the menus; and, as in
// Odoo, one of its own for the slip that goes to the customer, which says nothing while lots are off.
struct FLotSettings : Strata::TExtend<FLotSettings, FStockSettings>
{
	STRATA_MODEL_CLASS(FLotSettings)
	Strata::FBoolean GroupStockProductionLot = Boolean("group_stock_production_lot").String("Lots & Serial Numbers").Help("Follow products by lot or serial number from their receipt to their customer, with expiration dates. While off, products are stored by quantity. It can be switched off once no product is stored by lot or serial number.").Default(false).ForDatabase().ImpliedGroup("stock.group_production_lot");
	Strata::FBoolean GroupLotOnDeliverySlip = Boolean("group_lot_on_delivery_slip").String("Lots & Serial Numbers on Delivery Slips").Help("The delivery slip says which lots and serial numbers were sent.").Default(false).ForDatabase().ImpliedGroup("stock.group_lot_on_delivery_slip");
	Strata::FBoolean GroupStockTrackingOwner = Boolean("group_stock_tracking_owner").String("Consignment").Help("Say whose the goods are that you store: a receipt names their owner, and stock shows it. It can be switched off once nothing of somebody else is stored.").Default(false).ForDatabase().ImpliedGroup("stock.group_tracking_owner");
};

// class ProductProduct(models.Model):
//     _inherit = 'product.product'
//
// How a product is stored, how its lots are numbered, and how long they keep.
struct FLotProduct : Strata::TExtend<FLotProduct, FProductProduct>
{
	STRATA_MODEL_CLASS(FLotProduct)
	Strata::FSelection StoreBy = Selection("store_by", {{"untracked", "Not Counted"}, {"quantity", "By Quantity"}, {"lot", "By Lots"}, {"serial", "By Unique Serial Number"}}).String("Store").Groups("stock.group_production_lot").Required().Default("quantity").Help("Not Counted: moved, but never on hand. By Quantity: how many there are. By Lots: how many there are of each lot. By Unique Serial Number: every piece has a number of its own.");
	// What is asked in place of `store_by` while lots and serial numbers are switched off.
	Strata::FBoolean IsStorable = Boolean("is_storable").String("Track Quantity").Compute("_compute_is_storable").Inverse("_inverse_is_storable").Search("_search_is_storable").Depends({"store_by"}).Help("Whether it is counted how many there are.");
	Strata::FChar SerialPrefixFormat = Char("serial_prefix_format").String("Number Format").Groups("stock.group_production_lot").Help("The text new lot and serial numbers begin with. It may hold %(year)s, %(y)s, %(month)s and %(day)s. Empty: the numbers all products share.");
	Strata::FBoolean HasLots = Boolean("has_lots").String("Has Lots or Serial Numbers").Groups("stock.group_production_lot").Compute("_compute_has_lots").Depends({"type", "store_by"}).Help("Whether each lot or piece of it has a number. Screens ask for a number only then.");
	Strata::FBoolean UseExpirationDate = Boolean("use_expiration_date").String("Expiration Date").Groups("stock.group_production_lot").Default(false).Help("Its lots have dates, worked out from the days below when they are received.");
	Strata::FInteger ExpirationTime = Integer("expiration_time").String("Expires After (days)").Groups("stock.group_production_lot").Default(0).Help("Days from the receipt until the goods may be dangerous and must not be used.");
	Strata::FInteger UseTime = Integer("use_time").String("Best Before (days)").Groups("stock.group_production_lot").Default(0).Help("Days before the expiration from which the goods lose quality.");
	Strata::FInteger RemovalTime = Integer("removal_time").String("Removal (days)").Groups("stock.group_production_lot").Default(0).Help("Days before the expiration from which the goods are no longer sent out.");
	Strata::FInteger AlertTime = Integer("alert_time").String("Alert (days)").Groups("stock.group_production_lot").Default(0).Help("Days before the expiration on which the person responsible is told.");
	Strata::FMany2one ResponsibleId = Many2one("responsible_id", "res.users").String("Responsible").Groups("stock.group_production_lot").Help("Who is told when a lot of the product is about to expire.");

	Strata::FConstraint DaysNotNegative = Check("lot_days_not_negative", Strata::FDomain{{.Field = "expiration_time", .OperatorCode = ST_GE, .Value = 0}, {.Field = "use_time", .OperatorCode = ST_GE, .Value = 0}, {.Field = "removal_time", .OperatorCode = ST_GE, .Value = 0}, {.Field = "alert_time", .OperatorCode = ST_GE, .Value = 0}}, "A number of days cannot be negative.");

	STRATA_METHOD("_compute_is_storable", ComputeIsStorable)
	void ComputeIsStorable_Implementation();
	STRATA_METHOD("_compute_has_lots", ComputeHasLots)
	void ComputeHasLots_Implementation();
	STRATA_METHOD("_inverse_is_storable", StoreAsAsked)
	void StoreAsAsked_Implementation();
	STRATA_METHOD("_search_is_storable", SearchIsStorable)
	Strata::FValue SearchIsStorable_Implementation(int64_t Comparison, Strata::FValue Wanted);
	STRATA_METHOD("create", CheckStorageOnCreate)
	Strata::FRecordset CheckStorageOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// How a product is stored changes only while there is none of it, and nothing under way (StockLots.cpp).
	STRATA_METHOD("write", CheckStorageOnWrite)
	bool CheckStorageOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

// class StockLot(models.Model):
//     _inherit = 'stock.lot'
//
// The dates of a lot, and how much of it there is.
struct FDatedLot : Strata::TExtend<FDatedLot, FStockLot>
{
	STRATA_MODEL_CLASS(FDatedLot)
	// A new lot is the company's at work, unless it is said to be every company's.
	Strata::FMany2one OwnCompanyId = Many2one("company_id", "res.company").DefaultFrom("_default_company");
	Strata::FBoolean UseExpirationDate = Boolean("use_expiration_date").String("Has Dates").Related("product_id.use_expiration_date");
	Strata::FDatetime ExpirationDate = Datetime("expiration_date").String("Expiration Date").Help("From this moment the goods may be dangerous and must not be used.");
	Strata::FDatetime UseDate = Datetime("use_date").String("Best Before Date").Help("From this moment the goods lose quality, without being dangerous yet.");
	Strata::FDatetime RemovalDate = Datetime("removal_date").String("Removal Date").Help("From this moment the goods are not sent out any more, and those with the earliest go first where that is the removal strategy.");
	Strata::FDatetime AlertDate = Datetime("alert_date").String("Alert Date").Index().Help("When the person responsible for the product is told.");
	Strata::FBoolean ExpiryReminded = Boolean("expiry_reminded").String("Alert Given").Default(false).Copy(false).Readonly();
	Strata::FOne2many QuantIds = One2many("quant_ids", "stock.quant", "lot_id").String("Where It Is");
	Strata::FFloat ProductQty = Float("product_qty").String("On Hand Quantity").Digits(Stock::QuantityDigits).Compute("_compute_lot_quantity").Depends({"quant_ids.quantity", "quant_ids.location_id"});

	// speed: the daily job reads the lots nobody was told about yet, by their alert date
	Strata::FConstraint ToAlert = Index("alert_not_given", {"alert_date"}, Strata::FDomain{{.Field = "expiry_reminded", .OperatorCode = ST_EQ, .Value = false}});

	STRATA_METHOD("_default_company", DefaultCompany)
	Strata::FValue DefaultCompany_Implementation()
	{
		return Strata::FValue::Ref(Env().Company().Id());
	}
	// A new lot gets its dates from its product.
	STRATA_METHOD("create", DateOnCreate)
	Strata::FRecordset DateOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// A lot that has stock or a history keeps its product and company. Its other dates go along with the expiration date.
	STRATA_METHOD("write", MoveDatesOnWrite)
	bool MoveDatesOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// A lot every company shares is the only one of its name: beside a company's own, a name typed would mean either.
	STRATA_CONSTRAINS("_check_shared_name", CheckSharedName, "name", "product_id", "company_id")
	void CheckSharedName_Implementation();
	STRATA_METHOD("_compute_lot_quantity", ComputeLotQuantity)
	void ComputeLotQuantity_Implementation();
	STRATA_METHOD("_cron_alert_expiry", AlertExpiry)
	void AlertExpiry_Implementation();
};

// class StockQuant(models.Model):
//     _inherit = 'stock.quant'
//
// The removal date of a quant's lot, kept beside the stock: what goes out first is read in one search of quants.
struct FDatedQuant : Strata::TExtend<FDatedQuant, FStockQuant>
{
	STRATA_MODEL_CLASS(FDatedQuant)
	// Switches Consignment on where goods of somebody else are stored: run when Inventory is installed or upgraded
	// (data/lot_data.xml), as the version before showed owners to everybody and had no switch.
	STRATA_METHOD("_show_owners_in_use", ShowOwnersInUse)
	void ShowOwnersInUse_Implementation();
	// speed: a lot given another date writes every quant of it
	Strata::FDatetime RemovalDate = Datetime("removal_date").String("Removal Date").Related("lot_id.removal_date").Groups("stock.group_production_lot").Store().Readonly();

	// speed: first expired, first out reads a product's quants at a place by the date they are to be gone
	Strata::FConstraint ByRemovalDate = Index("product_location_removal_date", {"product_id", "location_id", "removal_date", "in_date"}, Strata::FDomain{{.Field = "removal_date", .OperatorCode = ST_NE, .Value = Strata::FValue()}});
};

// class StockMove(models.Model):
//     _inherit = 'stock.move'
struct FLotMove : Strata::TExtend<FLotMove, FStockMove>
{
	STRATA_MODEL_CLASS(FLotMove)
	Strata::FBoolean HasLots = Boolean("has_lots").String("Has Lots or Serial Numbers").Related("product_id.has_lots").Groups("stock.group_production_lot").Readonly();
	Strata::FMany2many RestrictLotIds = Many2many("restrict_lot_ids", "stock.lot").Relation("stock_move_restrict_lot_rel", "move_id", "lot_id").String("Only These Lots").Groups("stock.group_production_lot").Help("Only stock of these lots or serials is taken, such as the ones a customer sends back.");
	Strata::FChar FirstNumber = Char("first_number").String("First Number").Groups("stock.group_production_lot").Copy(false).Help("The lines without a number are numbered from this one on. Empty: from the product's own next number.");

	// The lots asked for are of the product and company of the move, and there is one for each piece of a serial product.
	STRATA_METHOD("_action_confirm", ConfirmWithLots)
	void ConfirmWithLots_Implementation(Strata::FSuper Super);
	STRATA_METHOD("action_number_lines", NumberLines)
	std::string NumberLines_Implementation();
};

// class StockPicking(models.Model):
//     _inherit = 'stock.picking'
struct FLotTransfer : Strata::TExtend<FLotTransfer, FStockPicking>
{
	STRATA_MODEL_CLASS(FLotTransfer)
	// Its operation's own: where no lots are made, no numbers are offered.
	Strata::FBoolean UseCreateLots = Boolean("use_create_lots").String("Makes Lots").Related("picking_type_id.use_create_lots").Groups("stock.group_production_lot");
	// Worked out anew by each request that reads it, as only screens do.
	// speed: it does not say that it depends on the lines, as that would cost every line written a search
	Strata::FBoolean LacksNumbers = Boolean("lacks_numbers").String("Lacks Lot/Serial Numbers").Groups("stock.group_production_lot").Compute("_compute_lacks_numbers").Help("A line still open is of a product stored by lot or serial number, and says none.");

	STRATA_METHOD("_compute_lacks_numbers", ComputeLacksNumbers)
	void ComputeLacksNumbers_Implementation();

	STRATA_METHOD("action_number_lines", NumberLines)
	std::string NumberLines_Implementation();
};

// class StockMoveLine(models.Model):
//     _inherit = 'stock.move.line'
struct FLotLine : Strata::TExtend<FLotLine, FStockMoveLine>
{
	STRATA_MODEL_CLASS(FLotLine)
	Strata::FBoolean HasLots = Boolean("has_lots").String("Has Lots or Serial Numbers").Related("product_id.has_lots").Groups("stock.group_production_lot").Readonly();
	Strata::FBoolean UseExpirationDate = Boolean("use_expiration_date").String("Has Dates").Related("product_id.use_expiration_date").Groups("stock.group_production_lot").Readonly();
	Strata::FDatetime ExpirationDate = Datetime("expiration_date").String("Expiration Date").Groups("stock.group_production_lot").Copy(false).Help("Of the lot this line makes. Empty: worked out from the product.");
	Strata::FFloat ConsignedQuantity = Float("consigned_quantity").String("Consignment Used").Digits(Stock::QuantityDigits).Default(0.0).Readonly().Copy(false).Help("How much of a consignment vendor's stock went out with this line, in the product's unit; below zero when it came back.");
	Strata::FMany2many CameFromLineIds = Many2many("came_from_line_ids", "stock.move.line").String("Came From").Compute("_compute_trace").Depends({"move_id", "product_id", "lot_id", "location_id", "location_dest_id", "date", "state"});
	Strata::FMany2many WentToLineIds = Many2many("went_to_line_ids", "stock.move.line").String("Went To").Compute("_compute_trace").Depends({"move_id", "product_id", "lot_id", "location_id", "location_dest_id", "date", "state"});

	// speed: the report of consignment used reads the few lines that used any, by vendor and date
	Strata::FConstraint ConsignmentUsed = Index("consignment_used", {"owner_id", "date"}, Strata::FDomain{{.Field = "consigned_quantity", .OperatorCode = ST_NE, .Value = 0.0}});
	// speed: the history of a lot
	Strata::FConstraint LotHistory = Index("lot_date", {"lot_id", "date"}, Strata::FDomain{{.Field = "lot_id", .OperatorCode = ST_NE, .Value = Strata::FValue()}});

	// A lot is one product's: stock of another is not in it.
	STRATA_CONSTRAINS("_check_lot_product", CheckLotProduct, "lot_id", "product_id")
	void CheckLotProduct_Implementation();
	STRATA_METHOD("_compute_trace", ComputeTrace)
	void ComputeTrace_Implementation();
};

// class ResPartner(models.Model):
//     _inherit = 'res.partner'
//
// Not Odoo's, which has an owner on stock but never uses it for a delivery that names none (design 3.5).
struct FConsignmentPartner : Strata::TExtend<FConsignmentPartner, Strata::FResPartner>
{
	STRATA_MODEL_CLASS(FConsignmentPartner)
	Strata::FBoolean ConsignmentVendor = Boolean("consignment_vendor").String("Consignment Vendor").Default(false).Groups("stock.group_stock_user").Help("Their stock that lies here may be used: it is taken once the company's own is gone. What was used is in Inventory's consignment report.");
};
