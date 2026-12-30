// The catalogue of a purchase order: products as cards, with what this vendor charges and how many are on the order.
#include "PurchasePrices.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "purchase/Purchase.h"

#include <cstdint>
#include <string>

#include <stock/ProductCatalog.h>

using namespace Strata;

namespace
{
	Stock::FCatalogOrder CatalogOf(const FRecordset& Order)
	{
		const std::string State(Order.Get("state").AsStr());
		return {.Order = Order, .Lines = "order_line", .Quantity = "product_qty", .Unit = "uom_id", .Price = "price_unit", .bOpen = State != "cancel" && State != "locked", .bDeletes = Purchase::IsRequest(Order)};
	}
	// What the vendor charges for one, or for as few as they sell; nothing where they have no price for it, as on a line.
	double CostFromVendor(const FRecordset& Order, const FRecordset& Product)
	{
		Purchase::FPriceAsked Asked{.Product = Product, .Unit = Product.Related("uom_id"), .Quantity = 1.0, .Vendor = Order.Related("partner_id"), .Company = Order.Related("company_id"), .Day = Order.Get("date_order").AsDatetime().Date(), .Order = Order.Id()};
		FRecordset Price = Purchase::PriceReached(Asked);
		if (Price.IsEmpty())
		{
			const FRecordset Any = Purchase::PricesOf(Asked);
			Price = Any.IsEmpty() ? Any : Any.Sorted([](const FRecordset& One)
			{ return One.Get("min_qty").AsFloat(); })[0];
			Asked.Quantity = Price.IsEmpty() ? 1.0 : Price.Get("min_qty").AsFloat();
		}
		return Price.IsEmpty() ? 0.0 : Purchase::PriceInUnit(Price, Asked.Unit, Order.Related("currency_id"), Asked) * (1 - (Price.Get("discount").AsFloat() / 100));
	}
} // namespace

std::string FPurchaseOrder::CatalogCards_Implementation(FValue Products)
{
	EnsureOne();
	return Stock::CatalogCards(CatalogOf(*this), Stock::ProductsNamed(Env(), Products), [this](const FRecordset& Product)
	{ return CostFromVendor(*this, Product); });
}

std::string FPurchaseOrder::CatalogPut_Implementation(int64_t Product, double Quantity)
{
	EnsureOne();
	const FRecordset Chosen = Env()["product.product"].Browse({Product});
	Stock::PutFromCatalog(CatalogOf(*this), Chosen, Quantity);
	return CatalogCards_Implementation(FValue::Ids(Chosen.Ids()));
}
