// Discounts of a whole order (SaleDiscount.h), and the roles that show discounts and price lists for as long as they are switched on.
#include "SaleDiscount.h"

#include "Sale.h"
#include "SalePrices.h"

#include "Strata/Base.h"
#include "Strata/Model.h"

#include <string>
#include <string_view>

#include <stock/StockRoles.h>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Sale"

namespace
{
	void KeepRolesInStep(const FEnv& Where)
	{
		Sale::FollowPricelistSwitch(Where);
		Stock::KeepRoleInStep(Where, "group_discount_per_so_line", "sale.group_discount_per_so_line", "sale.group_sale_salesman");
	}
	// A number as people write it: 10, 12.5.
	std::string InPercent(double Percentage)
	{
		std::string Out = std::to_string(Percentage);
		Out.erase(Out.find_last_not_of('0') + 1);
		return Out.ends_with('.') ? Out.substr(0, Out.size() - 1) : Out;
	}
} // namespace

FRecordset FSaleSetting::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	const FRecordset Made = Super(Vals);
	KeepRolesInStep(Env());
	return Made;
}

bool FSaleSetting::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	const bool bDone = Super(Vals);
	KeepRolesInStep(Env());
	return bDone;
}

bool FSaleDiscount::Apply_Implementation()
{
	const FRecordset Order = Related("sale_order_id");
	const double Percent = Get("discount_percentage").AsFloat();
	const std::string_view Asked = Get("discount_type").AsStr();
	if (Asked == "sol_discount")
	{
		return Base::Write(Order.Related("line_ids"), Env().Vals({{"discount", Percent}}));
	}
	const bool bAmount = Asked == "amount";
	const double Off = bAmount ? Get("discount_amount").AsFloat() : RoundTo(Order.Get(Sale::TotalAmount) * Percent / 100, Order.Related("currency_id").Get("rounding").AsFloat());
	const std::string Words = bAmount ? LOCTEXT("Discount", "Discount").ToString() : FLocText::Format(LOCTEXT("DiscountOf", "Discount {0}%"), InPercent(Percent));
	Base::Create(Env()["sale.order.line"], Env().Vals({{"order_id", FValue::Ref(Order.Id())}, {"name", Words}, {"product_uom_qty", 1.0}, {"price", -Off}}));
	return true;
}

#undef LOCTEXT_NAMESPACE
