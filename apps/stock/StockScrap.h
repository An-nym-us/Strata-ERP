// Scrap: goods taken out of stock because they are broken, lost or out of date, each a numbered document with its reason.
#pragma once

#include "StockMoves.h"

#define LOCTEXT_NAMESPACE "Stock"

namespace Stock
{
	// Scraps the goods of the documents: their buttons and other apps call it (StockScrap.cpp).
	inline constexpr Strata::TMethod<Strata::FVals()> ValidateScrap{"action_validate"};
	// Opens a new scrap document of one transfer.
	inline constexpr Strata::TMethod<Strata::FVals()> ScrapGoods{"action_scrap_goods"};
} // namespace Stock

// class StockScrapReasonTag(models.Model):
//     _name = 'stock.scrap.reason.tag'
//
// Why goods are scrapped: broken in transport, out of date, a sample given away.
struct FStockScrapReason : Strata::TModel<FStockScrapReason>
{
	STRATA_MODEL_CLASS(FStockScrapReason)
	static constexpr auto _name = "stock.scrap.reason.tag";
	static constexpr auto _description = "Scrap Reason";
	static constexpr auto _order = "sequence, id";

	Strata::FChar Name = Char("name").String("Name").Required();
	Strata::FInteger Sequence = Integer("sequence").String("Sequence").Default(10);
	Strata::FInteger Color = Integer("color").String("Color");

	Strata::FConstraint NameUnique = UniqueKey("name_uniq", {"name"}, "There is a scrap reason of this name already.");
};

// class StockScrap(models.Model):
//     _name = 'stock.scrap'
//
// One product scrapped, from one place, lot, package and owner. A draft holds nothing back; validating it makes one done
// move to the scrap location, and from then on the document is not changed.
struct FStockScrap : Strata::TModel<FStockScrap>
{
	STRATA_MODEL_CLASS(FStockScrap)
	static constexpr auto _name = "stock.scrap";
	static constexpr auto _description = "Scrap";
	static constexpr auto _inherit = "mail.thread, mail.activity.mixin";
	static constexpr auto _order = "id desc";

	Strata::FChar Name = Char("name").String("Reference").Default("New").Required().Readonly().Index().Copy(false);
	Strata::FChar Origin = Char("origin").String("Source Document");
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Required().Index().DefaultFrom("_default_company");
	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product").Required().Index().OnDelete(Strata::Restrict).CheckCompany();
	Strata::FMany2one UomId = Many2one("uom_id", "uom.uom").String("Unit").Required().OnDelete(Strata::Restrict);
	Strata::FFloat ScrapQty = Float("scrap_qty").String("Quantity").Digits(Stock::QuantityDigits).Default(1.0).Required().Tracking();
	Strata::FBoolean HasLots = Boolean("has_lots").String("Has Lots or Serial Numbers").Related("product_id.has_lots").Groups("stock.group_production_lot").Readonly();
	Strata::FMany2one LotId = Many2one("lot_id", "stock.lot").String("Lot/Serial").Groups("stock.group_production_lot").Domain("[('product_id', '=', product_id)]").OnDelete(Strata::Restrict).CheckCompany();
	Strata::FMany2one PackageId = Many2one("package_id", "stock.package").String("Package").Groups("stock.group_tracking_lot").OnDelete(Strata::Restrict).CheckCompany();
	Strata::FMany2one OwnerId = Many2one("owner_id", "res.partner").String("Owner").OnDelete(Strata::Restrict).CheckCompany().Help("Whose goods these are, when they are not the company's own.");
	Strata::FMany2one LocationId = Many2one("location_id", "stock.location").String("Source Location").Domain("[('usage', 'in', ['internal', 'transit'])]").Required().DefaultFrom("_default_place").OnDelete(Strata::Restrict).CheckCompany();
	Strata::FMany2one ScrapLocationId = Many2one("scrap_location_id", "stock.location").String("Scrap Location").Domain("[('usage', '=', 'inventory')]").Required().DefaultFrom("_default_scrap_place").OnDelete(Strata::Restrict).CheckCompany();
	Strata::FMany2one PickingId = Many2one("picking_id", "stock.picking").String("Transfer").Index().CheckCompany().Help("The transfer the goods were found broken in.");
	Strata::FMany2one MoveId = Many2one("move_id", "stock.move").String("Scrap Move").Readonly().Index().Copy(false).OnDelete(Strata::Restrict);
	Strata::FMany2many ReasonTagIds = Many2many("scrap_reason_tag_ids", "stock.scrap.reason.tag").String("Scrap Reason");
	Strata::FSelection State = Selection("state", {{"draft", "Draft"}, {"done", "Done"}}).String("Status").Default("draft").Index().Readonly().Copy(false).Tracking();
	Strata::FDatetime DateDone = Datetime("date_done").String("Date").Readonly().Copy(false);

	Strata::FBoolean ShouldReplenish = Boolean("should_replenish").String("Replace It").Help("As much is brought to the place again, by the rule that supplies it.");

	Strata::FConstraint QuantityNotNegative = Check("scrap_qty_not_negative", Strata::FDomain{{.Field = "scrap_qty", .OperatorCode = ST_GE, .Value = 0.0}}, "You can only scrap a quantity above zero.");

	Strata::FRecordRule ScrapCompanyRule = Rule("stock_scrap_company_rule", LOCTEXT("RuleScrapCompany", "Scraps of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();

	// A form that is told the product, the transfer or the company shows what follows from it; one made without them (by an
	// app, an import) gets the same.
	STRATA_METHOD("_default_place", DefaultPlace)
	Strata::FValue DefaultPlace_Implementation();
	STRATA_METHOD("_default_scrap_place", DefaultScrapPlace)
	Strata::FValue DefaultScrapPlace_Implementation();
	STRATA_ONCHANGE("_onchange_product_id", OnchangeProduct, "product_id")
	void OnchangeProduct_Implementation();
	STRATA_ONCHANGE("_onchange_picking_id", OnchangePicking, "picking_id")
	void OnchangePicking_Implementation();
	STRATA_ONCHANGE("_onchange_company_id", OnchangeCompany, "company_id")
	void OnchangeCompany_Implementation();
	STRATA_METHOD("create", CheckOnCreate)
	Strata::FRecordset CheckOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", CheckOnWrite)
	bool CheckOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("unlink", RefuseUnlink)
	bool RefuseUnlink_Implementation(Strata::FSuper Super);

	// Takes the goods out of stock, numbers the document and closes it, all documents or none. It has nothing to ask.
	STRATA_METHOD("action_validate", ActionValidate)
	Strata::FVals ActionValidate_Implementation();
};

// class StockPicking(models.Model):
//     _inherit = 'stock.picking'
struct FScrapTransfer : Strata::TExtend<FScrapTransfer, FStockPicking>
{
	STRATA_MODEL_CLASS(FScrapTransfer)
	// Opens a new scrap document of the transfer, from its gear menu.
	STRATA_METHOD("action_scrap_goods", ScrapGoods)
	Strata::FVals ScrapGoods_Implementation();
};

#undef LOCTEXT_NAMESPACE
