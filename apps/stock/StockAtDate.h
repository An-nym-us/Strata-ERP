// What was in stock at a moment in the past: a question with its date and places, and the answer's lines. How it is
// worked out is in StockAtDate.cpp.
#pragma once

#include "StockMoves.h"

#define LOCTEXT_NAMESPACE "Stock"

namespace Stock
{
	// Answers the question: writes its lines anew.
	inline constexpr Strata::TMethod<void()> CountAtDate{"action_count"};
} // namespace Stock

// Not Odoo's, which works out every product's quantity at a date one by one from its moves.
struct FStockAtDate : Strata::TModel<FStockAtDate>
{
	STRATA_MODEL_CLASS(FStockAtDate)
	static constexpr auto _name = "stock.at.date";
	static constexpr auto _description = "Stock at a Date";
	static constexpr auto _rec_name = "moment";
	static constexpr bool _transient = true;

	Strata::FDatetime Moment = Datetime("moment").String("Stock at").Required().DefaultFrom("_default_moment").Help("What was there at this moment, whatever was moved since.");
	Strata::FMany2one LocationId = Many2one("location_id", "stock.location").String("Location").Domain("[('usage', 'in', ['internal', 'view'])]").Help("This place and those in it. Empty: every place of your companies.");
	Strata::FMany2one CategId = Many2one("categ_id", "product.category").String("Product Category").Help("The products of this category and those under it.");
	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product");
	Strata::FSelection Detail = Selection("detail", {{"product", "By Product"}, {"place", "By Product and Location"}, {"lot", "Every Detail"}}).String("Show").Required().Default("product");
	Strata::FDatetime CountedAt = Datetime("counted_at").String("Worked Out").Readonly();
	Strata::FOne2many LineIds = One2many("line_ids", "stock.at.date.line", "question_id").String("Stock").Readonly();

	Strata::FRecordRule OwnRule = Rule("stock_at_date_own_rule", LOCTEXT("RuleAtDateOwn", "The user's own questions about past stock"), Strata::FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).Global();

	STRATA_METHOD("_default_moment", DefaultMoment)
	Strata::FValue DefaultMoment_Implementation() noexcept(false)
	{
		return {Strata::Now()};
	}
	STRATA_METHOD("create", CheckOnCreate)
	Strata::FRecordset CheckOnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", CheckOnWrite)
	bool CheckOnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("action_count", CountAtDate)
	void CountAtDate_Implementation();
};

struct FStockAtDateLine : Strata::TModel<FStockAtDateLine>
{
	STRATA_MODEL_CLASS(FStockAtDateLine)
	static constexpr auto _name = "stock.at.date.line";
	static constexpr auto _description = "Stock at a Date: one product";
	static constexpr auto _order = "id";
	static constexpr bool _transient = true;

	Strata::FMany2one QuestionId = Many2one("question_id", "stock.at.date").String("Question").Required().Index().OnDelete(Strata::Cascade);
	Strata::FMany2one ProductId = Many2one("product_id", "product.product").String("Product").Required().OnDelete(Strata::Cascade);
	Strata::FMany2one LocationId = Many2one("location_id", "stock.location").String("Location").OnDelete(Strata::Cascade);
	Strata::FMany2one LotId = Many2one("lot_id", "stock.lot").String("Lot/Serial Number").Groups("stock.group_production_lot").OnDelete(Strata::Cascade);
	Strata::FMany2one OwnerId = Many2one("owner_id", "res.partner").String("Owner").OnDelete(Strata::Cascade);
	Strata::FFloat Quantity = Float("quantity").String("Quantity").Digits(Stock::QuantityDigits);
	Strata::FMany2one UomId = Many2one("uom_id", "uom.uom").String("Unit").Related("product_id.uom_id");

	Strata::FRecordRule OwnRule = Rule("stock_at_date_line_own_rule", LOCTEXT("RuleAtDateLineOwn", "The answers to the user's own questions about past stock"), Strata::FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).Global();
};

#undef LOCTEXT_NAMESPACE
