// Inventory's records of what is where and what goes where: lots, quants, moves, their lines and transfers (packages
// are in StockPackages.h).
// The engine that writes them (confirming, reserving, doing, cancelling) is in StockEngine.cpp, StockReserve.cpp and
// StockDone.cpp.
#pragma once

#include "Stock.h"
#include "Strata/Base.h"

#include <map>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#define LOCTEXT_NAMESPACE "Stock"

namespace Stock
{
	// The quantities of stock: as Odoo's "Product Unit" precision, with room for weights and lengths.
	// review: Odoo keeps these at the precision its settings name (2 by default); four places here, without that setting.
	inline constexpr int QuantityDigits = 4;
	// Moves that are neither finished nor drafts: what reservation and the forecast read, a small share of a huge table.
	inline Strata::FDomain OpenMoves()
	{
		return Strata::FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "done"}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}, {.Field = "state", .OperatorCode = ST_NE, .Value = "draft"}};
	}
	// The engine's steps by name, for other apps and tests to call (StockEngine.cpp).
	inline constexpr Strata::TMethod<void()> ConfirmMoves{"_action_confirm"};
	inline constexpr Strata::TMethod<void()> ReserveMoves{"_action_assign"};
	inline constexpr Strata::TMethod<void(bool)> FinishMoves{"_action_done"};
	inline constexpr Strata::TMethod<void()> CancelMoves{"_action_cancel"};
	inline constexpr Strata::TMethod<void()> UnreserveMoves{"_do_unreserve"};
	inline constexpr Strata::TMethod<bool()> ReserveTransfer{"action_assign"};
	inline constexpr Strata::TMethod<bool()> ValidateTransfer{"button_validate"};
	// The version of an app the database had until now, while the app's data files are loaded; none while it is being installed.
	inline std::string VersionBefore(const Strata::FEnv& Env, const std::string& App)
	{
		// access: only whether the app was there and in which version, for a method of the system's own
		const Strata::FRecordset Row = Strata::Base::Search(Env.Sudo()["ir.module.module"], Strata::FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = App}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "installed"}});
		return Row.IsEmpty() ? std::string() : std::string(Row.Get("latest_version").AsStr());
	}
	// Whether the upgrade under way has made a record of the app's data files again that somebody had deleted, for a method they call.
	inline bool IsMadeAgain(const Strata::FEnv& Env, std::string_view Id)
	{
		const Strata::FValue Again = Env.Context("records_made_again");
		return ("," + std::string(Again.AsStr()) + ",").find("," + std::string(Id) + ",") != std::string::npos;
	}
	// Whether a place is another one or somewhere in it; one that is archived is in none.
	inline bool IsWithin(const Strata::FRecordset& Place, const Strata::FRecordset& Other)
	{
		const Strata::FRecordset Read = Place.Sudo(); // access: only compared; nothing of the places above it is told
		Strata::FRecordset At = Read.IsEmpty() || !Read.Get("active").AsBool() ? Read.Browse(std::vector<st_id>{}) : Read;
		while (!At.IsEmpty() && At.Id() != Other.Id())
		{
			At = At.Related("location_id");
		}
		return !At.IsEmpty();
	}
	// Writes each record its own value of a field, by its id: a number, or a text, of which an empty one is none. Those that
	// are given the same are written together.
	template <typename TValue>
	void WriteEach(const Strata::FRecordset& Records, const std::string_view& Field, const std::map<st_id, TValue>& Values)
	{
		std::map<TValue, std::vector<st_id>> Alike;
		for (const auto& [Id, Value] : Values)
		{
			Alike[Value].push_back(Id);
		}
		for (const auto& [Value, Ids] : Alike)
		{
			Strata::FValue Given(Value);
			if constexpr (std::is_same_v<TValue, std::string>)
			{
				Given = Value.empty() ? Strata::FValue() : Given;
			}
			Strata::Base::Write(Records.Browse(Ids), Records.Env().Vals({{Field, Given}}));
		}
	}
	// What a company's records are seen by: the users working in it; with no company, everybody.
	inline Strata::FDomain InUserCompanies()
	{
		return Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = Strata::FValue()}} || Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}};
	}
} // namespace Stock

// class StockLot(models.Model):
//     _name = 'stock.lot'
//
// A lot or serial number of a product: stock of the same product in one lot came in together, and is followed by it.
struct FStockLot : Strata::TModel<FStockLot>
{
	STRATA_MODEL_CLASS(FStockLot)
	static constexpr auto _name = "stock.lot";
	static constexpr auto _description = "Lot/Serial";
	static constexpr auto _inherit = "mail.thread, mail.activity.mixin";
	static constexpr auto _order = "name, id";

	Strata::FChar Name = Char("name").String("Lot/Serial Number").Required().Index();
	Strata::FChar Ref = Char("ref").String("Internal Reference").Help("A number of the lot apart from its own, such as the maker's.");
	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product").Required().Index().OnDelete(Strata::Restrict);
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Index();
	Strata::FHtml Note = Html("note").String("Description");

	Strata::FConstraint NameUnique = UniqueKey("name_ref_uniq", {"name", "product_id", "company_id"}, "This lot or serial number is there already for this product in this company.");
	Strata::FRecordRule LotCompanyRule = Rule("stock_lot_comp_rule", LOCTEXT("RuleLotCompany", "Lots of the companies the user works in"), Stock::InUserCompanies()).Global();

	// The product and company it is given are ones the user sees (StockEngine.cpp), as Odoo's company check asks.
	STRATA_METHOD("create", CheckOnCreate)
	Strata::FRecordset CheckOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", CheckOnWrite)
	bool CheckOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

// class StockQuant(models.Model):
//     _name = 'stock.quant'
//
// How much of a product is at one place, in one lot, package and ownership: one record for each, written by the engine
// alone (by adding by key), never by a person.
struct FStockQuant : Strata::TModel<FStockQuant>
{
	STRATA_MODEL_CLASS(FStockQuant)
	static constexpr auto _name = "stock.quant";
	static constexpr auto _description = "Quants";
	static constexpr auto _rec_name = "product_id";
	static constexpr auto _order = "in_date, id";

	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product").Required().OnDelete(Strata::Restrict);
	Strata::FMany2one LocationId = Many2one("location_id", "stock.location").String("Location").Required().OnDelete(Strata::Restrict);
	Strata::FMany2one LotId = Many2one("lot_id", "stock.lot").String("Lot/Serial Number").Groups("stock.group_production_lot").Index().OnDelete(Strata::Restrict);
	Strata::FMany2one PackageId = Many2one("package_id", "stock.package").String("Package").Groups("stock.group_tracking_lot").Index().OnDelete(Strata::Restrict);
	Strata::FMany2one OwnerId = Many2one("owner_id", "res.partner").String("Owner").OnDelete(Strata::Restrict).Help("Whose stock this is, when it is not the company's own.");
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Index();
	Strata::FFloat Quantity = Float("quantity").String("Quantity").Digits(Stock::QuantityDigits).Help("On hand, in the product's own unit.");
	Strata::FFloat ReservedQuantity = Float("reserved_quantity").String("Reserved Quantity").Digits(Stock::QuantityDigits).Default(0.0).Help("Held by open moves.");
	Strata::FFloat AvailableQuantity = Float("available_quantity").String("Available Quantity").Digits(Stock::QuantityDigits).Compute("_compute_available_quantity").Depends({"quantity", "reserved_quantity"});
	Strata::FDatetime InDate = Datetime("in_date").String("Incoming Date").Help("When the oldest of it came in: what goes out first.");

	// One record for each product, place, lot, package and owner; none of the last three is a value too (F3).
	Strata::FConstraint QuantKey = UniqueKey("quant_key", {"product_id", "location_id", "lot_id", "package_id", "owner_id"}, "There is one quant for each product, location, lot, package and owner.");
	// An engine that held back more than there is would be wrong: the database refuses it, loudly.
	Strata::FConstraint ReservedNotNegative = Check("reserved_not_negative", Strata::FDomain{{.Field = "reserved_quantity", .OperatorCode = ST_GE, .Value = 0.0}}, "A quant cannot hold back less than nothing.");
	// speed: reservation reads the quants of a product at a place, oldest first
	Strata::FConstraint ProductPlace = Index("product_location_in_date", {"product_id", "location_id", "in_date"});

	Strata::FRecordRule QuantCompanyRule = Rule("stock_quant_rule", LOCTEXT("RuleQuantCompany", "Stock of the companies the user works in"), Stock::InUserCompanies()).Global();

	STRATA_METHOD("_compute_available_quantity", ComputeAvailable)
	void ComputeAvailable_Implementation()
	{
		for (const FStockQuant& Quant : *this)
		{
			Quant.AvailableQuantity = Quant.Quantity.Get() - Quant.ReservedQuantity.Get();
		}
	}
};

// class StockMoveLine(models.Model):
//     _name = 'stock.move.line'
//
// One part of a move: which lot, package and shelf it takes from and puts to, and how much.
struct FStockMoveLine : Strata::TModel<FStockMoveLine>
{
	STRATA_MODEL_CLASS(FStockMoveLine)
	static constexpr auto _name = "stock.move.line";
	static constexpr auto _description = "Product Moves (Stock Move Line)";
	static constexpr auto _rec_name = "product_id";
	static constexpr auto _order = "result_package_id desc, id";

	Strata::FMany2one MoveId = Many2one("move_id", "stock.move").String("Stock Operation").Index().OnDelete(Strata::Cascade);
	Strata::FMany2one PickingId = Many2one("picking_id", "stock.picking").String("Transfer").Index();
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Required().Index();
	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product").Required().OnDelete(Strata::Restrict);
	Strata::FMany2one UomId = Many2one("uom_id", "uom.uom").String("Unit").Required();
	Strata::FFloat Quantity = Float("quantity").String("Quantity").Digits(Stock::QuantityDigits).Copy(false);
	Strata::FFloat QuantityProductUom = Float("quantity_product_uom").String("Quantity in Product UoM").Digits(Stock::QuantityDigits).Compute("_compute_product_qty").Depends({"quantity", "uom_id", "uom_id.factor", "uom_id.category_id", "uom_id.rounding", "product_id.uom_id", "product_id.uom_id.factor", "product_id.uom_id.category_id", "product_id.uom_id.rounding"}).Store().Help("In the product's own unit: what the quants add up.");
	Strata::FBoolean Picked = Boolean("picked").String("Picked").Copy(false);
	// The owner's rule that no quant holds back more than it has: what is said beyond the free stock is not held back.
	Strata::FFloat QuantityHeld = Float("quantity_held").String("Held Back").Digits(Stock::QuantityDigits).Default(0.0).Readonly().Copy(false).Help("What the line holds back of the stock at its source, in the product's unit: its quantity, or what was free there when that was less.");
	Strata::FMany2one LocationId = Many2one("location_id", "stock.location").String("From").Required();
	Strata::FMany2one LocationDestId = Many2one("location_dest_id", "stock.location").String("To").Required();
	Strata::FMany2one LotId = Many2one("lot_id", "stock.lot").String("Lot/Serial Number").Groups("stock.group_production_lot").Index().OnDelete(Strata::Restrict);
	Strata::FChar LotName = Char("lot_name").String("Lot/Serial Number Name").Groups("stock.group_production_lot").Help("A lot made when it is received.");
	Strata::FMany2one PackageId = Many2one("package_id", "stock.package").String("Source Package").Groups("stock.group_tracking_lot").Index().OnDelete(Strata::Restrict); // as Odoo's: a line's package is not deleted from under it
	Strata::FMany2one ResultPackageId = Many2one("result_package_id", "stock.package").String("Destination Package").Groups("stock.group_tracking_lot").Index().OnDelete(Strata::Restrict);
	Strata::FMany2one OwnerId = Many2one("owner_id", "res.partner").String("From Owner").OnDelete(Strata::Restrict);
	// The move's, kept beside it: the indexes over open lines need it on the line.
	Strata::FSelection State = Selection("state", {{"draft", "New"}, {"waiting", "Waiting Another Move"}, {"confirmed", "Waiting Availability"}, {"partially_available", "Partially Available"}, {"assigned", "Available"}, {"done", "Done"}, {"cancel", "Cancelled"}}).String("Status").Related("move_id.state").Store().Readonly();
	Strata::FDatetime LineDate = Datetime("date").String("Date").Required().DefaultFrom("_default_now");
	Strata::FChar Reference = Char("reference").String("Reference");

	// speed: reservation finds the open lines of a product at a place, lot and package
	Strata::FConstraint OpenAt = Index("open_product_location", {"product_id", "location_id", "lot_id", "package_id"}, Stock::OpenMoves());
	// speed: the history of a product
	Strata::FConstraint DoneByDate = Index("done_product_date", {"product_id", "date"}, Strata::FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}});
	// A line of less than nothing would let go of what others hold.
	Strata::FConstraint QuantityNotNegative = Check("quantity_not_negative", Strata::FDomain{{.Field = "quantity", .OperatorCode = ST_GE, .Value = 0.0}}, "You can not enter negative quantities.");

	Strata::FRecordRule LineCompanyRule = Rule("stock_move_line_comp_rule", LOCTEXT("RuleMoveLineCompany", "Move lines of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();

	STRATA_METHOD("_compute_product_qty", ComputeProductQty)
	void ComputeProductQty_Implementation();
	// An open line holds back what it takes from the quant it takes it from: whoever makes, changes or deletes a line,
	// the quant's reserved quantity follows (StockEngine.cpp).
	STRATA_METHOD("create", HoldOnCreate)
	Strata::FRecordset HoldOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", HoldOnWrite)
	bool HoldOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("unlink", HoldOnUnlink)
	bool HoldOnUnlink_Implementation(Strata::FSuper Super);
};

// class StockMove(models.Model):
//     _name = 'stock.move'
//
// A quantity of one product going from one place to another: what is asked for, what is held back for it, and what
// was done. Moves are chained, each step's move waiting for the one before it. A copy, as Odoo's, starts a draft holding
// nothing, outside any chain; its reference stays (Odoo works it out from the transfer, which a copy of a move keeps).
struct FStockMove : Strata::TModel<FStockMove>
{
	STRATA_MODEL_CLASS(FStockMove)
	static constexpr auto _name = "stock.move";
	static constexpr auto _description = "Stock Move";
	static constexpr auto _rec_name = "product_id";
	static constexpr auto _order = "sequence, id";

	Strata::FChar Reference = Char("reference").String("Reference").Index();
	Strata::FChar Origin = Char("origin").String("Source Document");
	// Set by the documents' own code alone: a count leaves out what other counts moved, and knows them by it.
	Strata::FChar OriginModel = Char("origin_model").String("Origin Model").Readonly().Help("The kind of document the move came from: a sale, a purchase, a production.");
	Strata::FInteger OriginId = Integer("origin_id").String("Origin Record").Readonly();
	Strata::FInteger Sequence = Integer("sequence").String("Sequence").Default(10);
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Required().Index().DefaultFrom("_default_company");
	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product").Required().Index().OnDelete(Strata::Restrict);
	Strata::FMany2one UomId = Many2one("uom_id", "uom.uom").String("Unit").Required();
	Strata::FText DescriptionPicking = Text("description_picking").String("Description of Picking");
	Strata::FFloat ProductUomQty = Float("product_uom_qty").String("Demand").Digits(Stock::QuantityDigits).Default(0.0).Required();
	Strata::FFloat ProductQty = Float("product_qty").String("Real Quantity").Digits(Stock::QuantityDigits).Compute("_compute_product_qty").Depends({"product_uom_qty", "uom_id", "uom_id.factor", "uom_id.category_id", "uom_id.rounding", "product_id.uom_id", "product_id.uom_id.factor", "product_id.uom_id.category_id", "product_id.uom_id.rounding"}).Store().Help("The demand in the product's own unit.");
	Strata::FFloat Quantity = Float("quantity").String("Quantity").Digits(Stock::QuantityDigits).Default(0.0).Help("Held back or picked: the sum of its lines.").Copy(false);
	Strata::FBoolean Picked = Boolean("picked").String("Picked").Copy(false);
	Strata::FSelection State = Selection("state", {{"draft", "New"}, {"waiting", "Waiting Another Move"}, {"confirmed", "Waiting Availability"}, {"partially_available", "Partially Available"}, {"assigned", "Available"}, {"done", "Done"}, {"cancel", "Cancelled"}}).String("Status").Default("draft").Index().Readonly().Copy(false);
	Strata::FDatetime MoveDate = Datetime("date").String("Date Scheduled").Required().Index().Help("Planned while it is open, the moment it was done afterwards.");
	Strata::FDatetime DateDeadline = Datetime("date_deadline").String("Deadline").Copy(false);
	Strata::FDate ReservationDate = Date("reservation_date").String("Date to Reserve").Compute("_compute_reservation_date").Depends({"state", "date", "priority", "picking_type_id.reservation_method", "picking_type_id.reservation_days_before", "picking_type_id.reservation_days_before_priority"}).Help("The day stock is held back for it, where the operation type reserves before the scheduled date.");
	Strata::FSelection Priority = Selection("priority", {{"0", "Normal"}, {"1", "Urgent"}}).String("Priority").Default("0");
	Strata::FMany2one LocationId = Many2one("location_id", "stock.location").String("Source Location").Required().Index();
	Strata::FMany2one LocationDestId = Many2one("location_dest_id", "stock.location").String("Destination Location").Required().Index();
	Strata::FMany2one LocationFinalId = Many2one("location_final_id", "stock.location").String("Final Location").Help("Where the chain of moves ends.");
	Strata::FMany2one PickingId = Many2one("picking_id", "stock.picking").String("Transfer").Index();
	Strata::FMany2one PickingTypeId = Many2one("picking_type_id", "stock.picking.type").String("Operation Type");
	Strata::FMany2one WarehouseId = Many2one("warehouse_id", "stock.warehouse").String("Warehouse");
	Strata::FMany2one RuleId = Many2one("rule_id", "stock.rule").String("Stock Rule").Readonly();
	Strata::FMany2many RouteIds = Many2many("route_ids", "stock.route").Relation("stock_route_move", "move_id", "route_id").String("Destination route");
	Strata::FSelection ProcureMethod = Selection("procure_method", {{"make_to_stock", "Default: Take From Stock"}, {"make_to_order", "Advanced: Apply Procurement Rules"}, {"mts_else_mto", "Take From Stock, Order the Rest"}}).String("Supply Method").Default("make_to_stock").Required().Copy(false);
	Strata::FMany2many MoveOrigIds = Many2many("move_orig_ids", "stock.move").Relation("stock_move_move_rel", "move_dest_id", "move_orig_id").String("Original Move").Readonly().Copy(false);
	Strata::FMany2many MoveDestIds = Many2many("move_dest_ids", "stock.move").Relation("stock_move_move_rel", "move_orig_id", "move_dest_id").String("Destination Moves").Readonly().Copy(false);
	Strata::FMany2one PartnerId = Many2one("partner_id", "res.partner").String("Destination Address");
	Strata::FMany2one RestrictPartnerId = Many2one("restrict_partner_id", "res.partner").String("Owner").OnDelete(Strata::Restrict).Help("Only stock of this owner is taken.");
	// Said by returns and corrections alone: what a move back asks for lessens what can still be returned.
	Strata::FMany2one OriginReturnedMoveId = Many2one("origin_returned_move_id", "stock.move").String("Origin return move").Index().Copy(false).Readonly();
	Strata::FOne2many ReturnedMoveIds = One2many("returned_move_ids", "stock.move", "origin_returned_move_id").String("All returned moves");
	Strata::FBoolean ToRefund = Boolean("to_refund").String("Update quantities on SO/PO").Help("A return that lowers what its order line delivered or received.");
	Strata::FFloat PriceUnit = Float("price_unit").String("Unit Price").Help("The cost of one, in the company's currency.").Copy(false);
	Strata::FBoolean PropagateCancel = Boolean("propagate_cancel").String("Propagate cancel and split");
	Strata::FOne2many MoveLineIds = One2many("move_line_ids", "stock.move.line", "move_id").String("Move Lines");

	// speed: reservation and the forecast read open moves by product and place
	Strata::FConstraint OpenFrom = Index("open_product_location", {"product_id", "location_id"}, Stock::OpenMoves());
	Strata::FConstraint OpenTo = Index("open_product_location_dest", {"product_id", "location_dest_id"}, Stock::OpenMoves());
	// speed: what a document made
	Strata::FConstraint ByOrigin = Index("origin", {"origin_model", "origin_id"});
	// speed: the history of a product
	Strata::FConstraint DoneByDate = Index("done_product_date", {"product_id", "date"}, Strata::FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}});
	// Odoo takes a negative demand for a move the other way at confirmation; returns are not built yet, so it is refused.
	Strata::FConstraint DemandNotNegative = Check("product_uom_qty_not_negative", Strata::FDomain{{.Field = "product_uom_qty", .OperatorCode = ST_GE, .Value = 0.0}}, "A move cannot ask for less than nothing.");

	Strata::FRecordRule MoveCompanyRule = Rule("stock_move_rule", LOCTEXT("RuleMoveCompany", "Moves of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();

	STRATA_METHOD("_compute_product_qty", ComputeProductQty)
	void ComputeProductQty_Implementation();
	STRATA_METHOD("_compute_reservation_date", ComputeReservationDate)
	void ComputeReservationDate_Implementation();
	// The daily job: holds back stock for the moves whose day to reserve has come (StockReserveByDate.cpp).
	STRATA_METHOD("_cron_reserve_by_date", ReserveByDate)
	void ReserveByDate_Implementation();

	// The engine (StockEngine.cpp, StockReserve.cpp, StockDone.cpp): Odoo's steps of a move, run by its transfer's buttons
	// and by other apps.
	// Draft moves wait for others or for stock, and join a transfer; those whose operation type reserves at once do.
	STRATA_METHOD("_action_confirm", ActionConfirm)
	void ActionConfirm_Implementation();
	// Holds back stock for each open move: as much as there is free under its source, oldest first, or of what the moves
	// before it brought.
	STRATA_METHOD("_action_assign", ActionAssign)
	void ActionAssign_Implementation();
	// Moves the stock of the lines picked (of all lines, when none is): the rest of a move goes to a backorder, or is
	// cancelled when `bCancelRest`.
	STRATA_METHOD("_action_done", ActionDone)
	void ActionDone_Implementation(bool bCancelRest);
	STRATA_METHOD("_action_cancel", ActionCancel)
	void ActionCancel_Implementation();
	// Lets go of what the lines not yet picked hold back.
	STRATA_METHOD("_do_unreserve", DoUnreserve)
	void DoUnreserve_Implementation();
	// Told of moves just done: other apps add to it (received quantities, forecasts, valuation).
	STRATA_METHOD("_stock_after_done", AfterDone)
	void AfterDone_Implementation() noexcept(false)
	{
	}
	// A move made, copied too, is one whose transfer and places the user sees (RequirePlacesSeen), asked of what is given
	// before it is made and of what it is after.
	STRATA_METHOD("create", CheckOnCreate)
	Strata::FRecordset CheckOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// As Odoo, a done move's unit stays: what it moved would read otherwise. A move written is one whose transfer and
	// places the user sees, before and after: the barrier of the quants (RequirePlacesSeen) holds for what is linked.
	STRATA_METHOD("write", CheckOnWrite)
	bool CheckOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// Only moves never confirmed, or cancelled, are deleted, as in Odoo: done stock has a history.
	STRATA_METHOD("unlink", RefuseUnlink)
	bool RefuseUnlink_Implementation(Strata::FSuper Super);
};

// class StockPicking(models.Model):
//     _name = 'stock.picking'
//
// A transfer: moves of one operation type that go from one place to another together, such as a receipt or a delivery.
// Its state is written by the engine from its moves.
struct FStockPicking : Strata::TModel<FStockPicking>
{
	STRATA_MODEL_CLASS(FStockPicking)
	static constexpr auto _name = "stock.picking";
	static constexpr auto _description = "Transfer";
	static constexpr auto _inherit = "mail.thread, mail.activity.mixin";
	static constexpr auto _order = "priority desc, scheduled_date asc, id desc";

	Strata::FChar Name = Char("name").String("Reference").Default("/").Index().TextIndex().Copy(false);
	// The name again, kept once in the company by the database. Empty for a transfer without a number ("/") and for those of
	// before this version, two of which may have the same: what was given out is not changed (StockTransferNumber.cpp).
	Strata::FChar UniqueNumber = Char("unique_number").String("Kept Reference").Readonly().Copy(false);
	Strata::FChar Origin = Char("origin").String("Source Document").Index().TextIndex();
	Strata::FChar OriginModel = Char("origin_model").String("Origin Model").Readonly();
	Strata::FInteger OriginId = Integer("origin_id").String("Origin Record").Readonly();
	Strata::FMany2one PartnerId = Many2one("partner_id", "res.partner").String("Contact").Index();
	Strata::FMany2one PickingTypeId = Many2one("picking_type_id", "stock.picking.type").String("Operation Type").Required().Index().DefaultFrom("_default_picking_type");
	Strata::FMany2one LocationId = Many2one("location_id", "stock.location").String("Source Location").Required().Index();
	Strata::FMany2one LocationDestId = Many2one("location_dest_id", "stock.location").String("Destination Location").Required().Index();
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Required().Index().DefaultFrom("_default_company");
	Strata::FMany2one UserId = Many2one("user_id", "res.users").String("Responsible").DefaultFrom("_default_user").Copy(false);
	Strata::FSelection Priority = Selection("priority", {{"0", "Normal"}, {"1", "Urgent"}}).String("Priority").Default("0");
	Strata::FHtml Note = Html("note").String("Notes");
	Strata::FSelection State = Selection("state", {{"draft", "Draft"}, {"waiting", "Waiting Another Operation"}, {"confirmed", "Waiting"}, {"assigned", "Ready"}, {"done", "Done"}, {"cancel", "Cancelled"}}).String("Status").Default("draft").Index().Copy(false).Readonly();
	Strata::FDatetime ScheduledDate = Datetime("scheduled_date").String("Scheduled Date").Required().Index().DefaultFrom("_default_now");
	Strata::FDatetime DateDeadline = Datetime("date_deadline").String("Deadline");
	Strata::FDatetime DateDone = Datetime("date_done").String("Date of Transfer").Copy(false).Readonly();
	Strata::FSelection MoveType = Selection("move_type", {{"direct", "As soon as possible"}, {"one", "When all products are ready"}}).String("Shipping Policy").Default("direct").Required();
	Strata::FMany2one OwnerId = Many2one("owner_id", "res.partner").String("Assign Owner").OnDelete(Strata::Restrict).Help("Whose stock comes in, when it is not the company's own.");
	Strata::FMany2one BackorderId = Many2one("backorder_id", "stock.picking").String("Back Order of").Readonly().Index().Copy(false);
	Strata::FMany2one ReturnId = Many2one("return_id", "stock.picking").String("Return of").Readonly().Index().Copy(false);
	Strata::FOne2many MoveIds = One2many("move_ids", "stock.move", "picking_id").String("Stock Moves").Copy(true);
	Strata::FOne2many MoveLineIds = One2many("move_line_ids", "stock.move.line", "picking_id").String("Operations");

	// In just the order of _order: the first page of a list of millions is read from here alone.
	Strata::FConstraint InListOrder = Index("list_order", {"priority desc", "scheduled_date", "id desc"});
	// What the overview counts of each operation type: the open ones, the late among them, and those done in the last days.
	Strata::FConstraint ForOverview = Index("overview", {"state", "picking_type_id", "company_id", "scheduled_date"});
	Strata::FConstraint ForDoneLately = Index("done_lately", {"state", "date_done", "picking_type_id", "company_id"});
	Strata::FConstraint NumberOnce = Unique("picking_name_uniq", {"unique_number", "company_id"}, "Another transfer of this company has this number already.");
	Strata::FRecordRule PickingCompanyRule = Rule("stock_picking_rule", LOCTEXT("RulePickingCompany", "Transfers of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();

	STRATA_METHOD("_default_user", DefaultUser)
	Strata::FValue DefaultUser_Implementation()
	{
		return Strata::FValue::Ref(Env().Uid());
	}

	// A new transfer is numbered by its operation type's sequence (StockEngine.cpp).
	STRATA_METHOD("create", NumberOnCreate)
	Strata::FRecordset NumberOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// The buttons of a transfer: each runs the engine on its moves.
	STRATA_METHOD("action_confirm", ActionConfirm)
	bool ActionConfirm_Implementation();
	STRATA_METHOD("action_assign", ActionAssign)
	bool ActionAssign_Implementation();
	// Validates: what was not done goes to a backorder, unless the operation type never makes one.
	STRATA_METHOD("button_validate", ButtonValidate)
	bool ButtonValidate_Implementation();
	STRATA_METHOD("action_cancel", ActionCancel)
	bool ActionCancel_Implementation();
	STRATA_METHOD("do_unreserve", DoUnreserve)
	bool DoUnreserve_Implementation();
	// Keeps what is held or picked, and puts what is still missing into a transfer of its own, before anything is done.
	STRATA_METHOD("action_split_transfer", ActionSplitTransfer)
	bool ActionSplitTransfer_Implementation();
	// A transfer deleted takes its moves with it, cancelled first; a done one is refused.
	// The rules are asked of a transfer before it is written: one given another operation type is asked again (StockEngine.cpp).
	STRATA_METHOD("write", CheckOnWrite)
	bool CheckOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("unlink", CancelMovesOnUnlink)
	bool CancelMovesOnUnlink_Implementation(Strata::FSuper Super);
};

#undef LOCTEXT_NAMESPACE
