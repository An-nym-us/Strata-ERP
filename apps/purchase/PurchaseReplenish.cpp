// What buying adds to Inventory's replenishment rules and its Replenish window: whom it would be bought from, at which price and
// in which unit, how long that takes, and what requests for quotation ask for already.
#include "PurchaseNeeds.h"
#include "stock/StockReplenish.h"

#include "Strata/Base.h"
#include "Strata/Model.h"

using namespace Strata;

#define LOCTEXT_NAMESPACE "Purchase"

namespace
{
	// The vendor's price a rule buys so much at: the one it names, else the first of the product's that fits; none where its
	// route brings the goods from elsewhere.
	FRecordset PriceOf(const FRecordset& Rule, double Quantity)
	{
		const FRecordset Route = Rule.Related("route_id");
		const FRecordset Named = Purchase::PriceNamedBy(Rule);
		if (!Route.IsEmpty() && Route.Related("rule_ids").Filtered([](const FRecordset& Step)
		{ return Step.Get("action").AsStr() == "buy"; })
		                            .IsEmpty())
		{
			return Named.Browse({});
		}
		return Named.IsEmpty() ? Purchase::PriceFor(Rule.Related("product_id"), Quantity, Rule.Related("warehouse_id").Related("company_id")) : Named;
	}
	// How many days goods bought now take to be in a warehouse: until somebody confirmed the request, and the vendor's own.
	double DaysWhenBought(const FRecordset& Warehouse, const FRecordset& Price)
	{
		if (Price.IsEmpty())
		{
			return 0;
		}
		const FContextScope OfCompany = Warehouse.Env().WithCompany(Warehouse.Related("company_id"));
		return Price.Get("delay").AsFloat() + Warehouse.Env().Setting("days_to_purchase").AsFloat();
	}
	// The vendor's price what a Replenish window asks for is bought at: the one said there, else the one the rule of the
	// warehouse's stock names, else the first that fits; none when nobody sells it.
	FRecordset PriceSaidIn(const FRecordset& Question)
	{
		const FRecordset Said = Purchase::PriceNamedBy(Question);
		if (!Said.IsEmpty())
		{
			return Said[0];
		}
		const FRecordset Product = Question.Related("product_id");
		const FRecordset Warehouse = Question.Related("warehouse_id");
		const FRecordset Unit = Question.Related("uom_id");
		const double Wanted = Unit.IsEmpty() ? Question.Get("quantity").AsFloat() : Cast<FUnitOfMeasure>(Unit).ComputeQuantity(Question.Get("quantity").AsFloat(), Product.Related("uom_id"), false);
		const FRecordset Rule = Base::Search(Question.Env()["stock.warehouse.orderpoint"], FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Product.Id())}, {.Field = "location_id", .OperatorCode = ST_EQ, .Value = Warehouse.Get("lot_stock_id")}}.Limit(1));
		const FRecordset Named = Purchase::PriceNamedBy(Rule);
		return Named.IsEmpty() ? Purchase::PriceFor(Product, Wanted, Warehouse.Related("company_id")) : Named[0];
	}
	void TellPriced(const FRecordset& Records)
	{
		for (const FRecordset&& One : Records)
		{
			One.Set("priced_product_ids", FValue::Ids(Purchase::PricedWith(One)));
		}
	}
} // namespace

// How much of the product requests for quotation ask for that would be kept at the place, or anywhere in the warehouse when
// it is the whole stock: not on its way yet, but not to be asked for twice.
double FBoughtProduct::AskedForAt_Implementation(FSuper Super, FRecordset Place)
{
	EnsureOne();
	const FRecordset& Product = *this;
	double Asked = Super(Place);
	const FRecordset Warehouse = Place.Related("warehouse_id");
	const FDomain Theirs = FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Product.Id())}, {.Field = "order_id.picking_type_id.warehouse_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Warehouse.Id())}} &&
	                       (Warehouse.Get("lot_stock_id").AsInt() == Place.Id() ? FDomain() : FDomain{{.Field = "location_final_id", .OperatorCode = ST_CHILD_OF, .Value = FValue::Ref(Place.Id())}});
	const FDomain Requested = FDomain{{.Field = "order_id.state", .OperatorCode = ST_EQ, .Value = "draft"}} || FDomain{{.Field = "order_id.state", .OperatorCode = ST_EQ, .Value = "sent"}} || FDomain{{.Field = "order_id.state", .OperatorCode = ST_EQ, .Value = "to approve"}};
	for (const FRecordset&& Line : Base::Search(Product.Env()["purchase.order.line"], Theirs && Requested))
	{
		Asked += Cast<FUnitOfMeasure>(Line.Related("uom_id")).ComputeQuantity(Line.Get("product_qty").AsFloat(), Product.Related("uom_id"), false);
	}
	return Asked;
}

double FBoughtProduct::DaysToWarehouse_Implementation(FRecordset Warehouse)
{
	EnsureOne();
	return DaysWhenBought(Warehouse, Purchase::PriceFor(*this, 1.0, Warehouse.Related("company_id")));
}

double FBoughtByRule::DaysToArrive_Implementation(double Quantity)
{
	EnsureOne();
	return DaysWhenBought(Related("warehouse_id"), PriceOf(*this, Quantity));
}

FRecordset FBoughtByRule::SoldInUnit_Implementation(double Quantity)
{
	EnsureOne();
	return PriceOf(*this, Quantity).Related("uom_id");
}

void FBoughtByRule::ComputeVendor_Implementation()
{
	for (const FBoughtByRule& Rule : *this)
	{
		// access: whom one product would be bought from, for whoever may read the rule about it
		const FRecordset Read = Rule.Sudo();
		const bool bKnown = !Read.Related("product_id").IsEmpty() && !Read.Related("warehouse_id").IsEmpty();
		Rule.Set("vendor_id", bKnown ? FValue::Ref(PriceOf(Read, Rule.QtyToOrder).Related("partner_id").Id()) : FValue());
	}
}

void FBoughtByRule::ComputePricedProducts_Implementation()
{
	TellPriced(*this);
}

void FBoughtByHand::ComputePricedProducts_Implementation()
{
	TellPriced(*this);
}

void FBoughtByRule::CheckSupplier_Implementation()
{
	for (const FRecordset& Rule : *this)
	{
		const FRecordset Price = Rule.Sudo().Related("supplier_id");
		if (!Price.IsEmpty() && !Purchase::PricedWith(Rule.Sudo()).Contains(Price.Get("product_id").AsInt()))
		{
			throw FValidationError(LOCTEXT("PriceOfOther", "The vendor's price is for another product."));
		}
	}
}

double FBoughtByHand::DaysUntilThere_Implementation()
{
	EnsureOne();
	return DaysWhenBought(Related("warehouse_id"), PriceSaidIn(*this));
}

void FBoughtByHand::OnchangeVendor_Implementation()
{
	CallDynamic("_onchange_arrival");
}

FVals FBoughtByHand::LaunchAtPrice_Implementation(FSuper Super)
{
	EnsureOne();
	// access: which of the product's prices the need is bought at, and nothing else of them; whether the user may is asked by the step
	const FRecordset Asked = Sudo();
	const FRecordset Price = Asked.Related("product_id").IsEmpty() || Asked.Related("warehouse_id").IsEmpty() ? Asked.Env()["product.supplierinfo"] : PriceSaidIn(Asked);
	const FContextScope Said = Env().WithContext({{"replenish_price", Price.IsEmpty() ? FValue() : FValue(Price.Id())}});
	return Super();
}

FVals FBoughtByHand::OpenOrder_Implementation(FSuper Super, FValue Since)
{
	// As Odoo: what was written last about the product is what was made.
	// access: what was made for the user's own words, opened only for who may read it
	const FDomain Made = FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = Get("product_id")}, {.Field = "write_date", .OperatorCode = ST_GE, .Value = Since}}.OrderBy("write_date desc, id desc").Limit(1);
	const FRecordset Line = Base::Search(Env().Sudo()["purchase.order.line"], Made);
	return Line.IsEmpty() ? Super(Since) : Stock::OpenIfSeen(Env(), "purchase.order", Line.Related("order_id").Id());
}

#undef LOCTEXT_NAMESPACE
