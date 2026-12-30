// The window that takes something off a whole order: a discount on each of its lines, or an amount on a line of its own.
#pragma once

#include "Strata/Base.h"
#include "Strata/Model.h"

#define LOCTEXT_NAMESPACE "Sale"

// class SaleOrderDiscount(models.TransientModel):
//     _name = 'sale.order.discount'
struct FSaleDiscount : Strata::TModel<FSaleDiscount>
{
	STRATA_MODEL_CLASS(FSaleDiscount)
	static constexpr auto _name = "sale.order.discount";
	static constexpr auto _description = "Discount";
	static constexpr bool _transient = true;

	Strata::FMany2one OrderId = Many2one("sale_order_id", "sale.order").String("Order").Required().OnDelete(Strata::Cascade);
	Strata::FSelection Kind = Selection("discount_type", {{"sol_discount", "On All Order Lines"}, {"so_discount", "Global Discount"}, {"amount", "Fixed Amount"}}).String("Discount Type").Required().Default("sol_discount");
	Strata::FFloat Percentage = Float("discount_percentage").String("Discount (%)").Digits(2).Default(0.0);
	Strata::FFloat Amount = Float("discount_amount").String("Amount").Default(0.0).Help("What is taken off the order, in its currency.");

	Strata::FConstraint PercentageFits = Check("discount_percentage_fits", Strata::FDomain{{.Field = "discount_percentage", .OperatorCode = ST_GE, .Value = 0.0}, {.Field = "discount_percentage", .OperatorCode = ST_LE, .Value = 100.0}}, "A discount is between 0 and 100 percent.");
	Strata::FConstraint AmountNotNegative = Check("discount_amount_not_negative", Strata::FDomain{{.Field = "discount_amount", .OperatorCode = ST_GE, .Value = 0.0}}, "What is taken off cannot be less than nothing.");

	Strata::FRecordRule OwnRule = Rule("sale_order_discount_own_rule", LOCTEXT("RuleOwnDiscount", "The discounts the user is giving"), Strata::FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).Global();

	// Takes it off, as the user: what they may not change in the order they cannot change here either.
	STRATA_METHOD("action_apply_discount", Apply)
	bool Apply_Implementation();
};

#undef LOCTEXT_NAMESPACE
