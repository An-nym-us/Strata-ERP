// What vendors charge: which of their prices holds for what is asked, what it comes to in another unit and currency, and
// what a price may say.
#include "PurchasePrices.h"
#include "purchase/Purchase.h"

#include "Strata/Base.h"
#include "Strata/Model.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include <base/models/ir_wording.h>
#include <stock/Stock.h>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Purchase"

namespace
{
	// The smallest differences that count: amounts nearer to each other are the same.
	constexpr double PriceStep = 0.0001;

	// Holds from its first day to its last one, either of which may be open.
	FDomain HoldsOn(FDateValue Day)
	{
		const FDomain Begun = FDomain{{.Field = "date_start", .OperatorCode = ST_EQ, .Value = FValue()}} || FDomain{{.Field = "date_start", .OperatorCode = ST_LE, .Value = FValue(Day)}};
		const FDomain NotOver = FDomain{{.Field = "date_end", .OperatorCode = ST_EQ, .Value = FValue()}} || FDomain{{.Field = "date_end", .OperatorCode = ST_GE, .Value = FValue(Day)}};
		return Begun && NotOver;
	}
	double InUnit(double Quantity, const FRecordset& From, const FRecordset& To)
	{
		return Cast<FUnitOfMeasure>(From).ComputeQuantity(Quantity, To, false);
	}
	// What one of the product comes to at a price, the discount taken off: in the product's unit and the company's currency,
	// as each vendor may have their own.
	double CostAt(const FRecordset& Price, const Purchase::FPriceAsked& Asked)
	{
		return Purchase::PriceInUnit(Price, Asked.Product.Related("uom_id"), Asked.Company.Related("currency_id"), Asked) * (1 - (Price.Get("discount").AsFloat() / 100));
	}
} // namespace

std::string_view FProductSupplierInfo::NameWithPrice_Implementation(FSuper Super)
{
	std::string Name(Super());
	if (!IsEmpty() && !Get("partner_id").IsNull())
	{
		const std::string Least(Base::Worded(*this, "min_qty"));
		const std::string Unit(Base::DisplayName(Related("uom_id")));
		const std::string Costs(Base::WordedMoney(Related("currency_id"), Get("price").AsFloat()));
		Name += " (" + Least + " " + Unit + " - " + Costs + ")";
	}
	return Env().Hold(Name);
}

FRecordset Purchase::PricesOf(const FPriceAsked& Asked)
{
	const FEnv Env = Asked.Product.Env();
	FDomain Wanted = FDomain{{.Field = "product_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Asked.Product.Call(Stock::PricedAs))}} &&
	                 (FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue()}} || FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Asked.Company.Id())}});
	if (!Asked.bAnyDay)
	{
		Wanted = Wanted && HoldsOn(Asked.Day);
	}
	if (Asked.Vendor.IsEmpty())
	{
		Wanted = Wanted && FDomain{{.Field = "partner_id.active", .OperatorCode = ST_EQ, .Value = true}};
	}
	else
	{
		Wanted = Wanted && FDomain{{.Field = "partner_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Asked.Vendor | Asked.Vendor.Related("parent_id"))}};
	}
	const FRecordset Unit = Asked.Product.Related("uom_id");
	// By the vendor's place in the list, then the price for the most, then the cheapest.
	return Base::Search(Env["product.supplierinfo"], Wanted).Call(PricesForOrder, Asked.Order).Sorted([&](const FRecordset& Price)
	{
		const double Least = InUnit(Price.Get("min_qty").AsFloat(), Price.Related("uom_id"), Unit);
		return std::tuple(Price.Get("sequence").AsInt(), -Least, CostAt(Price, Asked), Price.Id());
	});
}

FRecordset Purchase::PriceReached(const FPriceAsked& Asked)
{
	const FRecordset Reached = PricesOf(Asked).Filtered([&](const FRecordset& Price)
	{ return InUnit(Asked.Quantity, Asked.Unit, Price.Related("uom_id")) > Price.Get("min_qty").AsFloat() - (Purchase::QuantityStep / 2); });
	if (Reached.IsEmpty())
	{
		return Reached.Browse({});
	}
	// As Odoo: the order of the list says which vendor, and theirs is taken at the best price they give.
	const st_id Vendor = Reached[0].Related("partner_id").Id();
	return Reached.Filtered([Vendor](const FRecordset& Price)
	{ return Price.Related("partner_id").Id() == Vendor; })
	    .Sorted([&](const FRecordset& Price)
	{ return std::tuple(CostAt(Price, Asked), Price.Get("sequence").AsInt(), Price.Id()); })[0];
}

double Purchase::PriceInUnit(const FRecordset& Price, const FRecordset& Unit, const FRecordset& Currency, const FPriceAsked& Asked)
{
	const double OfOne = Price.Get("price").AsFloat() * Unit.Get("factor").AsFloat() / Price.Related("uom_id").Get("factor").AsFloat();
	const double Amount = Cast<FResCurrency>(Price.Related("currency_id")).Convert(OfOne, Currency, Asked.Company, FValue(Asked.Day), false);
	return RoundTo(Amount, PriceStep);
}

std::string Purchase::DescriptionFor(const FRecordset& Product, const FRecordset& Price)
{
	const auto Theirs = [&](std::string_view Field)
	{ return Price.IsEmpty() ? std::string() : std::string(Price.Get(Field).AsStr()); };
	const std::string TheirCode = Theirs("product_code");
	const std::string Code = TheirCode.empty() ? std::string(Product.Get("default_code").AsStr()) : TheirCode;
	const std::string TheirName = Theirs("product_name");
	const std::string More(Product.Get("description_purchase").AsStr());
	return (Code.empty() ? "" : "[" + Code + "] ") + std::string(Product.Call(Stock::NameOnPapers, std::string_view(TheirName))) + (More.empty() ? "" : "\n" + More);
}

void Purchase::RequireSameKind(const FRecordset& Product, const FRecordset& Unit)
{
	if (Unit.Related("category_id").Id() != Product.Related("uom_id").Related("category_id").Id())
	{
		throw FError(FLocText::Format(LOCTEXT("OtherKindOfUnit", "{0} is not measured in {1}: choose a unit of the same kind as {2}."), std::string(Product.Get("name").AsStr()), std::string(Unit.Get("name").AsStr()), std::string(Product.Related("uom_id").Get("name").AsStr())));
	}
}

void Purchase::RememberVendor(const FRecordset& Order)
{
	constexpr size_t MostVendors = 10; // as Odoo: a product bought from everywhere does not list everyone
	const FRecordset Buys = Order.Related("partner_id");
	const FRecordset Above = Buys.Related("parent_id");
	const FRecordset Vendor = Above.IsEmpty() ? Buys : Above;
	const FEnv Env = Order.Env();
	const FRecordset Lines = Order.Related("order_line");
	const FRecordset Prices = Env["product.supplierinfo"];
	std::map<st_id, FRecordset> PricedAs; // by product: those whose prices are its own as well
	FRecordset Priced = Lines.Mapped("product_id");
	for (const FRecordset&& Product : Lines.Mapped("product_id"))
	{
		Priced = Priced | PricedAs.emplace(Product.Id(), Product.Call(Stock::PricedAs)).first->second;
	}
	const FRecordset All = Base::Search(Prices, FDomain{{.Field = "product_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Priced)}});
	std::set<st_id> Seen; // products: of two lines of one the first says what is remembered
	std::vector<FVals> New;
	for (const FRecordset&& Line : Lines)
	{
		const FRecordset Product = Line.Related("product_id");
		const FRecordset Known = All.Filtered([&Shared = PricedAs.at(Product.Id())](const FRecordset& Price)
		{ return Shared.Contains(Price.Get("product_id").AsInt()); });
		const FRecordset Vendors = Known.Mapped("partner_id");
		if (!Seen.insert(Product.Id()).second || Known.Num() > MostVendors || Vendors.Contains(Vendor.Id()) || Vendors.Contains(Buys.Id()))
		{
			continue;
		}
		const FRecordset Last = Known.Sorted("sequence", true);
		New.push_back(Env.Vals({{"partner_id", FValue::Ref(Vendor.Id())},
		                        {"product_id", FValue::Ref(Product.Id())},
		                        {"sequence", FValue(Last.IsEmpty() ? int64_t{1} : Last[0].Get("sequence").AsInt() + 1)},
		                        {"min_qty", FValue(1.0)},
		                        {"uom_id", Line.Get("uom_id")},
		                        {"price", Line.Get("price_unit")},
		                        {"discount", Line.Get("discount")},
		                        {"currency_id", Order.Get("currency_id")},
		                        {"delay", FValue(int64_t{0})},
		                        {"company_id", Order.Get("company_id")}}));
	}
	if (!New.empty())
	{
		Prices.CreateMany(New);
	}
}

// Every price holds for every order, until another app says otherwise.
FRecordset FProductSupplierInfo::PricesForOrder_Implementation(int64_t /*Order*/) noexcept(false)
{
	const FRecordset& Mine = *this;
	return Mine;
}

FVals FProductSupplierInfo::OrderValues_Implementation(FVals Values) noexcept(false)
{
	return Values;
}

double FPurchaseProduct::VendorPrice_Implementation(FVals Asked)
{
	EnsureOne();
	const FRecordset& Mine = *this;
	const auto Named = [&](std::string_view Key, std::string_view Model)
	{
		const FValue Id = Asked.Get(Key);
		return Env()[Model].Browse(Id.IsNull() ? std::vector<st_id>{} : std::vector<st_id>{Id.AsInt()});
	};
	const Purchase::FPriceAsked Wanted{.Product = Mine, .Unit = Named("unit", "uom.uom"), .Quantity = Asked.Get("quantity").AsFloat(), .Vendor = Named("vendor", "res.partner"), .Company = Named("company", "res.company"), .Day = Asked.Get("day").AsDate()};
	const FRecordset Price = Purchase::PriceReached(Wanted);
	return Price.IsEmpty() ? 0.0 : Purchase::PriceInUnit(Price, Wanted.Unit, Named("currency", "res.currency"), Wanted) * (1 - (Price.Get("discount").AsFloat() / 100));
}

void FProductSupplierInfo::CheckUnit_Implementation()
{
	for (const FRecordset& One : *this)
	{
		const FRecordset Read = One.Sudo();
		Purchase::RequireSameKind(Read.Related("product_id"), Read.Related("uom_id"));
	}
}

void FProductSupplierInfo::CheckDays_Implementation()
{
	for (const FProductSupplierInfo& One : *this)
	{
		const FValue First = One.Get("date_start");
		const FValue Last = One.Get("date_end");
		if (!First.IsNull() && !Last.IsNull() && Last.AsDate() < First.AsDate())
		{
			throw FError(LOCTEXT("PriceEndsFirst", "The last day of a price cannot be before its first."));
		}
	}
}

void FProductSupplierInfo::OnchangeProduct_Implementation()
{
	for (const FProductSupplierInfo& One : *this)
	{
		One.UomId = One.Mapped("product_id.uom_id");
	}
}

FRecordset FProductSupplierInfo::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	const FValue Product = Vals.Has("product_id") ? Vals.Get("product_id") : Env().Context("default_product_id");
	if (!Vals.Has("uom_id") && !Product.IsNull())
	{
		Vals.Set("uom_id", Env()["product.product"].Browse({Product.AsInt()}).Get("uom_id"));
	}
	return Super(Vals);
}

#undef LOCTEXT_NAMESPACE
