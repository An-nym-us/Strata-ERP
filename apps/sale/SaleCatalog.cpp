// The catalogue of a sales order: products as cards, with what one costs this customer and how many are on the order.
#include "Sale.h"
#include "SaleDelivery.h"
#include "SalePrices.h"
#include "Strata/Base.h"
#include "Strata/Model.h"

#include <cstdint>
#include <string>

#include <stock/ProductCatalog.h>

using namespace Strata;

namespace
{
	Stock::FCatalogOrder CatalogOf(const FRecordset& Order)
	{
		return {.Order = Order, .Lines = "line_ids", .Quantity = "product_uom_qty", .Unit = "product_uom_id", .Price = "price", .bOpen = Order.Get("state").AsStr() != "cancel" && !Order.Get("locked").AsBool()};
	}
	// What one costs a customer who orders one: after the discount, whether or not the order shows it apart.
	double CostToCustomer(const FRecordset& Order, const FRecordset& Product)
	{
		const Sale::FPriceFound Found = Sale::PriceOf({.Product = Product, .Unit = Product.Related("uom_id"), .List = Order.Related("pricelist_id"), .Company = Order.Related("company_id"), .Quantity = 1.0, .Day = Order.Get("date_order").AsDatetime()});
		return Found.Price * (1 - (Found.Discount / 100));
	}
} // namespace

std::string FSaleOrder::CatalogCards_Implementation(FValue Products)
{
	EnsureOne();
	return Stock::CatalogCards(CatalogOf(*this), Stock::ProductsNamed(Env(), Products), [this](const FRecordset& Product)
	{ return CostToCustomer(*this, Product); });
}

std::string FSaleOrder::CatalogPut_Implementation(int64_t Product, double Quantity)
{
	EnsureOne();
	const FRecordset Chosen = Env()["product.product"].Browse({Product});
	Stock::FCatalogOrder Of = CatalogOf(*this);
	const FRecordset Lines = Stock::CatalogLines(Of, Chosen);
	Of.bDeletes = Get("state").AsStr() != "sale" && !Sale::HaveMoves(Lines);
	Stock::PutFromCatalog(Of, Chosen, Quantity);
	return CatalogCards_Implementation(FValue::Ids(Chosen.Ids()));
}
