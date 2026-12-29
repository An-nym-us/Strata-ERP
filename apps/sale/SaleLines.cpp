// What a line of an order is worth and starts with: its subtotal, and the words, unit and price its product gives it; what
// there is of the product, said while the line is typed; and the deliveries of a confirmed order, which follow its lines.
#include "Sale.h"
#include "SaleDelivery.h"
#include "Strata/Base.h"
#include "Strata/Model.h"

#include <stock/StockTasks.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Sale"

namespace
{
	constexpr double PriceStep = 0.000001; // a gram of what is sold by the ton still has a price

	// The product's sales price for one of `Unit`: a dozen costs twelve times as much.
	double PriceIn(const FRecordset& Product, const FRecordset& Unit)
	{
		return RoundTo(Product.Get("list_price").AsFloat() * Cast<FUnitOfMeasure>(Unit).ComputeQuantity(1.0, Product.Related("uom_id"), false), PriceStep);
	}
	// The days a customer is told to wait for a product.
	int64_t LeadTimeOf(const FRecordset& Product)
	{
		return Product.Get("sale_delay").AsInt();
	}
	// What a customer reads of a product, on one line as a table shows it: "[LMP] Lamp - Brass, with a clear globe".
	std::string WordsOf(const FRecordset& Product)
	{
		const std::string Code(Product.Get("default_code").AsStr());
		std::string More(Product.Get("description_sale").AsStr());
		std::ranges::replace(More, '\n', ' ');
		return (Code.empty() ? "" : "[" + Code + "] ") + std::string(Product.Get("name").AsStr()) + (More.empty() ? "" : " - " + More);
	}
	bool AreOfOneKind(const FRecordset& Unit, const FRecordset& Other)
	{
		return Unit.Related("category_id").Id() == Other.Related("category_id").Id();
	}
	// Refuses a product or unit given that the user may not see, before a later check names it.
	void RequireGivenSeen(const FEnv& Env, const FVals& Vals)
	{
		for (const auto& Given : std::to_array<std::pair<std::string_view, std::string_view>>({{"product_id", "product.product"}, {"product_uom_id", "uom.uom"}}))
		{
			if (const FValue Id = Vals.Get(Given.first); Vals.Has(Given.first) && !Id.IsNull() && Env[Given.second].Browse({Id.AsInt()}).Seen().IsEmpty())
			{
				throw FAccessError(LOCTEXT("GoodsNotSeen", "The product or unit of this line does not exist, or you may not read it."));
			}
		}
	}
	// Refuses to sell what is marked as not for sale, given to these lines anew: a line that has it already keeps it. Not
	// asked of the system, which writes down what was delivered (Sale::SellWhatWasAdded).
	void RequireForSale(const FRecordset& Lines, const FVals& Vals)
	{
		if (Lines.Env().IsSudo() || !Vals.Has("product_id") || Vals.Get("product_id").IsNull())
		{
			return;
		}
		const FRecordset Product = Lines.Env()["product.product"].Browse({Vals.Get("product_id").AsInt()});
		const bool bKept = !Lines.IsEmpty() && Lines.Filtered([&](const FRecordset& Line)
		{ return Line.Get("product_id").AsInt() != Product.Id(); })
		                                           .IsEmpty();
		if (!bKept && !Product.Get("sale_ok").AsBool())
		{
			throw FError(FLocText::Format(LOCTEXT("NotForSale", "{0} is not sold: \"Can be Sold\" is not ticked on the product."), std::string(Product.Get("name").AsStr())));
		}
	}
	// What the product given says of a line that is made without it: its words, unit, price and lead time.
	void FillFromProduct(const FEnv& Env, FVals& Vals)
	{
		if (!Vals.Has("product_id") || Vals.Get("product_id").IsNull())
		{
			return;
		}
		const FRecordset Product = Env["product.product"].Browse({Vals.Get("product_id").AsInt()});
		if (!Vals.Has("name") || Vals.Get("name").IsNull())
		{
			Vals.Set("name", WordsOf(Product));
		}
		if (!Vals.Has("product_uom_id") || Vals.Get("product_uom_id").IsNull())
		{
			Vals.Set("product_uom_id", Product.Get("uom_id"));
		}
		if (!Vals.Has("customer_lead"))
		{
			Vals.Set("customer_lead", FValue(LeadTimeOf(Product)));
		}
		const FRecordset Unit = Env["uom.uom"].Browse({Vals.Get("product_uom_id").AsInt()});
		if (!Vals.Has("price") && AreOfOneKind(Unit, Product.Related("uom_id")))
		{
			Vals.Set("price", PriceIn(Product, Unit));
			Vals.Set("price_proposed", Vals.Get("price"));
		}
	}
	// Refused when a line's product belongs to another company than its order.
	// access: read as the system, to compare companies alone; the words name the product the user gave
	void RequireProductsOfCompany(const FRecordset& Lines)
	{
		for (const FRecordset&& Line : Lines.Sudo())
		{
			const FRecordset Product = Line.Related("product_id");
			const FRecordset Owner = Product.Related("company_id");
			if (!Owner.IsEmpty() && Owner.Id() != Line.Related("order_id").Related("company_id").Id())
			{
				throw FError(FLocText::Format(LOCTEXT("ProductOfOtherCompany", "{0} is not a product of the company that sells it on order {1}."), std::string(Product.Get("name").AsStr()), std::string(Line.Related("order_id").Get("name").AsStr())));
			}
		}
	}
} // namespace

void FSaleOrderLine::ComputePriceSubtotal_Implementation()
{
	for (const FSaleOrderLine& Line : *this)
	{
		// One of something costs its price as it was typed: a line from before there were quantities keeps its amount.
		const bool bOne = std::abs(Line.ProductUomQty - 1.0) < 1e-9;
		const FRecordset Order = Line.Related("order_id");
		const FRecordset Company = Order.IsEmpty() ? Env().Company() : Order.Related("company_id"); // a line typed on a new order knows none yet
		Line.PriceSubtotal = bOne ? Line.Price.Get() : RoundTo(Line.ProductUomQty * Line.Price, Company.Related("currency_id").Get("rounding").AsFloat());
	}
}

void FSaleOrderLine::CheckProduct_Implementation()
{
	RequireProductsOfCompany(*this);
	for (const FRecordset&& Line : Sudo()) // access: only whether two units convert is read, and the names of what the user gave
	{
		const FRecordset Product = Line.Related("product_id");
		const FRecordset Unit = Line.Related("product_uom_id");
		if (!Product.IsEmpty() && !Unit.IsEmpty() && !AreOfOneKind(Unit, Product.Related("uom_id")))
		{
			throw FError(FLocText::Format(LOCTEXT("UnitOfOtherKind", "{0} is not sold in {1}: choose a unit that converts to {2}."), std::string(Product.Get("name").AsStr()), std::string(Unit.Get("name").AsStr()), std::string(Product.Related("uom_id").Get("name").AsStr())));
		}
	}
}

void FSaleOrder::CheckCompanyProducts_Implementation()
{
	RequireProductsOfCompany(Mapped("line_ids"));
}

void FSaleOrderLine::OnchangeProduct_Implementation()
{
	const Sale::FPlainWriting Typing;
	for (const FSaleOrderLine& Line : *this)
	{
		const FRecordset Product = Line.Related("product_id").Seen();
		Line.ProductUomId = Product.Related("uom_id");
		if (!Product.IsEmpty())
		{
			Line.Name = WordsOf(Product);
			Line.Price = Product.Get("list_price").AsFloat();
			Line.PriceProposed = Line.Price.Get();
			Line.CustomerLead = LeadTimeOf(Product);
		}
	}
}

void FSaleOrderLine::OnchangeUnit_Implementation()
{
	const Sale::FPlainWriting Typing;
	for (const FSaleOrderLine& Line : *this)
	{
		const FRecordset Product = Line.Related("product_id").Seen();
		const FRecordset Unit = Line.Related("product_uom_id");
		const FValue Proposed = Line.Get("price_proposed");
		if (!Proposed.IsNull() && std::abs(Line.Price - Proposed.AsFloat()) > 1e-9)
		{
			continue; // somebody typed another price: it stays, as in Odoo
		}
		if (!Product.IsEmpty() && !Unit.IsEmpty() && AreOfOneKind(Unit, Product.Related("uom_id")))
		{
			Line.Price = PriceIn(Product, Unit);
			Line.PriceProposed = Line.Price.Get();
		}
	}
}

namespace
{
	// The warehouse a line takes from, when the user may see it: the one its form names (a line of an order not saved yet
	// knows no order), else its order's.
	FRecordset WarehouseOf(const FRecordset& Line)
	{
		const FValue Named = Line.Env().Context("warehouse_id");
		return Named.IsNull() ? Line.Related("order_id").Related("warehouse_id").Seen() : Line.Env()["stock.warehouse"].Browse({Named.AsInt()}).Seen();
	}
	// Whether the product is ordered when it is sold: that there is none now is as it should be.
	// access: how a product is supplied is read as the system, for one the user sees
	bool IsMadeToOrder(const FRecordset& Product)
	{
		const FRecordset Own = Product.Sudo();
		return (Own.Related("route_ids") | Own.Related("categ_id").Related("route_ids")).Contains(Own.Env().Ref("stock.route_warehouse0_mto").Id());
	}

	// What a confirmed order may not change once goods of its line were asked for: the goods themselves, their unit, and the order.
	constexpr auto GoodsOfLine = std::to_array<std::string_view>({"product_id", "product_uom_id", "order_id"});
	bool IsConfirmed(const FRecordset& Line)
	{
		return Line.Related("order_id").Get(Sale::State) == "sale";
	}
	void RefuseOtherGoods(const FRecordset& Lines, const FVals& Vals)
	{
		for (const FRecordset&& Line : Lines)
		{
			const bool bOther = std::ranges::any_of(GoodsOfLine, [&](std::string_view Field)
			{ return Vals.Has(Field) && Vals.Get(Field).AsInt() != Line.Get(Field).AsInt(); });
			if (bOther && (IsConfirmed(Line) || Sale::HaveMoves(Line)) && (Sale::IsOfGoods(Line) || Vals.Has("product_id")))
			{
				throw FError(FLocText::Format(LOCTEXT("OtherGoods", "{0} was ordered already: its product and unit stay. Set its quantity to 0 and add a line for the other."), std::string(Line.Get("name").AsStr())));
			}
		}
	}
	void RefuseLessThanDelivered(const FRecordset& Lines, const FVals& Vals)
	{
		if (!Vals.Has(Sale::QtyOrdered.Text))
		{
			return;
		}
		const double Wanted = Vals.Get(Sale::QtyOrdered.Text).AsFloat();
		for (const FRecordset&& Line : Lines)
		{
			if (const double Delivered = Sale::QuantityMoved(Line, false); Wanted < Delivered - Sale::LeastOf(Line))
			{
				throw FError(FLocText::Format(LOCTEXT("LessThanDelivered", "{0} were delivered already, so the order cannot ask for {1}. Take goods back with a return first."), Sale::InWords(Line, Delivered), Wanted));
			}
		}
	}
	// The orders the lines are of, and the one they are given to.
	FRecordset OrdersOf(const FRecordset& Lines, const FVals& Vals)
	{
		const FRecordset Orders = Lines.Mapped("order_id");
		return Vals.Has("order_id") && !Vals.Get("order_id").IsNull() ? Orders | Orders.Browse({Vals.Get("order_id").AsInt()}) : Orders;
	}
	// What each line asks of Inventory: nothing before its order is confirmed.
	std::map<st_id, double> AskedOf(const FRecordset& Lines)
	{
		std::map<st_id, double> Asked;
		for (const FRecordset&& Line : Lines)
		{
			Asked[Line.Id()] = IsConfirmed(Line) ? Line.Get(Sale::QtyOrdered) : 0.0;
		}
		return Asked;
	}
	// Tells below each confirmed order, once for all its lines, what is ordered now instead of `Before` (Odoo's
	// _update_line_quantity).
	void NoteQuantities(const FRecordset& Lines, const std::map<st_id, double>& Before)
	{
		std::map<st_id, std::string> TextOf;
		for (const FRecordset&& Line : Lines)
		{
			const double Was = Before.at(Line.Id());
			const double Is = Line.Get(Sale::QtyOrdered);
			if (!IsConfirmed(Line) || std::abs(Is - Was) < Sale::LeastOf(Line))
			{
				continue;
			}
			TextOf[Line.Related("order_id").Id()] += "\n" + FLocText::Format(LOCTEXT("QuantityChanged", "{0}: {1} -> {2}, delivered {3}"), std::string(Line.Get("name").AsStr()), Was, Is, Line.Get("qty_delivered").AsFloat());
		}
		for (const auto& [Order, Text] : TextOf)
		{
			Stock::PostNote(Lines.Env()["sale.order"].Browse({Order}), LOCTEXT("QuantitiesChanged", "The ordered quantity was changed.").ToString() + Text);
		}
	}
	// The deliveries take on what the lines ask for now beyond `Before`, or let go of what they no longer do.
	void FollowQuantities(const FRecordset& Lines, const std::map<st_id, double>& Before)
	{
		const std::map<st_id, double> Now = AskedOf(Lines);
		const FRecordset More = Lines.Filtered([&](const FRecordset& Line)
		{ return Now.at(Line.Id()) > Before.at(Line.Id()); });
		if (!More.IsEmpty())
		{
			Sale::AskForMore(More);
		}
		Sale::AskForLess(Lines.Filtered([&](const FRecordset& Line)
		{ return Now.at(Line.Id()) < Before.at(Line.Id()); }));
	}
} // namespace

namespace
{
	struct FStockFigures
	{
		double OnHand = 0, Forecast = 0; // in the product's own unit
	};
	// What a warehouse has of these products, by product.
	// access: read as the system, of products and a warehouse the user sees: a salesperson has no role in Inventory and is
	// told these two, for the warehouse they sell from.
	std::map<st_id, FStockFigures> FiguresIn(const FRecordset& Products, st_id Warehouse)
	{
		std::map<st_id, FStockFigures> Figures;
		const auto At = Products.Env().WithContext({{"warehouse_id", FValue::Ref(Warehouse)}, {"location", FValue()}});
		for (const FRecordset&& Product : Products.Sudo())
		{
			Figures[Product.Id()] = {.OnHand = Product.Get("qty_available").AsFloat(), .Forecast = Product.Get("virtual_available").AsFloat()};
		}
		return Figures;
	}
} // namespace

void FSaleOrderLine::ComputeStockFigures_Implementation()
{
	const auto WarehouseTold = [](const FRecordset& Line) // none of what the user may not see, nor for what is not kept in stock
	{
		const FRecordset Warehouse = WarehouseOf(Line);
		return Warehouse.IsEmpty() || Line.Related("product_id").Seen().IsEmpty() || !Sale::IsOfGoods(Line) ? 0 : Warehouse.Id();
	};
	std::map<st_id, FRecordset> ProductsIn; // by warehouse, so that each is asked for its products together
	for (const FSaleOrderLine& Line : *this)
	{
		if (const st_id Warehouse = WarehouseTold(Line); Warehouse != 0)
		{
			const auto [Place, bNew] = ProductsIn.try_emplace(Warehouse, Line.Related("product_id"));
			Place->second = Place->second | Line.Related("product_id");
		}
	}
	std::map<st_id, std::map<st_id, FStockFigures>> Figures;
	for (const auto& [Warehouse, Products] : ProductsIn)
	{
		Figures[Warehouse] = FiguresIn(Products, Warehouse);
	}
	for (const FSaleOrderLine& Line : *this)
	{
		FValue OnHand;
		FValue Forecast;
		if (const st_id Warehouse = WarehouseTold(Line); Warehouse != 0)
		{
			const FRecordset Product = Line.Related("product_id");
			const FRecordset Own = Product.Related("uom_id");
			const FRecordset Unit = Line.Related("product_uom_id").IsEmpty() ? Own : Line.Related("product_uom_id");
			const FStockFigures Told = Figures[Warehouse][Product.Id()];
			OnHand = Cast<FUnitOfMeasure>(Own).ComputeQuantity(Told.OnHand, Unit, false);
			Forecast = Cast<FUnitOfMeasure>(Own).ComputeQuantity(Told.Forecast, Unit, false);
		}
		Line.Set("qty_available_today", OnHand);
		Line.Set("virtual_available_at_date", Forecast);
	}
}

FVals FSaleOrderLine::OnchangeEnoughStock_Implementation()
{
	EnsureOne();
	const FRecordset Warehouse = WarehouseOf(*this);
	const FRecordset Product = Related("product_id").Seen();
	if (Warehouse.IsEmpty() || Product.IsEmpty() || !Sale::IsOfGoods(*this) || IsMadeToOrder(Product))
	{
		return Env().Vals();
	}
	const double Wanted = ProductUomQty - Sale::QuantityMoved(*this, true); // what is under way already is out of the forecast
	const double Forecast = QtyForecast;
	if (Wanted <= Forecast + Sale::LeastOf(*this))
	{
		return Env().Vals();
	}
	const FRecordset Unit = Related("product_uom_id").IsEmpty() ? Product.Related("uom_id") : Related("product_uom_id");
	return Env().Vals({{"title", FLocText::Format(LOCTEXT("NotEnoughTitle", "Not enough of {0}"), std::string(Product.Get("name").AsStr()))},
	                   {"message", FLocText::Format(LOCTEXT("NotEnough", "{0} {1} are needed, but {2} has {3} on hand and {4} forecasted."), RoundTo(Wanted, 0.01), std::string(Unit.Get("name").AsStr()), std::string(Warehouse.Get("name").AsStr()), RoundTo(QtyOnHand, 0.01), RoundTo(Forecast, 0.01))},
	                   {"type", "notification"}});
}

FRecordset FSaleOrderLine::FillOnCreate_Implementation(FSuper Super, FVals Vals)
{
	FRecordset::Browse({}).CheckAccess(EPerm::Create); // before anything else is read, which may be refused for a reason of its own
	RequireGivenSeen(Env(), Vals);
	RequireForSale(FRecordset::Browse({}), Vals);
	FillFromProduct(Env(), Vals);
	FRecordset Made;
	Env().Atomic([&]
	{
		Made = Super(Vals);
		if (!Made.Filtered(&IsConfirmed).IsEmpty())
		{
			Sale::KeepWithDeliveries(Made.Mapped("order_id"));
			std::map<st_id, double> Nothing;
			for (const FRecordset&& Line : Made)
			{
				Nothing[Line.Id()] = 0.0;
			}
			FollowQuantities(Made, Nothing);
			for (const FRecordset&& Line : Made.Filtered(&IsConfirmed))
			{
				Stock::PostNote(Line.Related("order_id"), FLocText::Format(LOCTEXT("LineAdded", "Added to the order: {0}"), std::string(Line.Get("name").AsStr())));
			}
		}
	});
	return Made;
}

bool FSaleOrderLine::FollowOnWrite_Implementation(FSuper Super, FVals Vals)
{
	const bool bFollowed = Vals.Has(Sale::QtyOrdered.Text) || Vals.Has(Sale::Price.Text) || Vals.Has(Sale::CustomerLead.Text) || std::ranges::any_of(GoodsOfLine, [&](std::string_view Field)
	{ return Vals.Has(Field); });
	if (!bFollowed || Sale::FPlainWriting::IsOn())
	{
		return Super(Vals);
	}
	CheckAccess(EPerm::Write);
	RequireGivenSeen(Env(), Vals);
	RequireForSale(*this, Vals);
	bool bDone = false;
	Env().Atomic([&]
	{
		const FRecordset Orders = OrdersOf(*this, Vals);
		Sale::KeepWithDeliveries(Orders);
		RefuseOtherGoods(*this, Vals);
		RefuseLessThanDelivered(*this, Vals);
		const std::map<st_id, double> Before = AskedOf(*this);
		bDone = Super(Vals);
		FollowQuantities(*this, Before);
		NoteQuantities(*this, Before);
		if (Vals.Has(Sale::CustomerLead.Text))
		{
			Sale::FollowLeadTime(*this);
		}
	});
	return bDone;
}

bool FSaleOrderLine::RefuseUnlink_Implementation(FSuper Super)
{
	if (!IsEmpty()) // deleting nothing is refused to nobody
	{
		CheckAccess(EPerm::Unlink);
	}
	if (!FRecordset::Filtered(IsConfirmed).IsEmpty())
	{
		throw FError(LOCTEXT("LineConfirmed", "The order is confirmed: set the quantity of the line to 0 instead of deleting it."));
	}
	if (Sale::HaveMoves(*this))
	{
		throw FError(LOCTEXT("LineHasMoves", "Goods of this line are under way or were delivered: set its quantity to 0 instead of deleting it."));
	}
	return Super();
}

#undef LOCTEXT_NAMESPACE
