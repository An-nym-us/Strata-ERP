// What a line of an order is worth and starts with: its subtotal, and the words, unit and price its product gives it; what
// there is of the product, said while the line is typed; and the deliveries of a confirmed order, which follow its lines.
#include "Sale.h"
#include "SaleDelivery.h"
#include "SalePrices.h"
#include "Strata/Base.h"
#include "Strata/Model.h"

#include <stock/Stock.h>
#include <stock/StockTasks.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Sale"

namespace
{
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
		return (Code.empty() ? "" : "[" + Code + "] ") + std::string(Product.Call(Stock::NameOnPapers, std::string_view())) + (More.empty() ? "" : " - " + More);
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
	// Refuses routes the user does not see, and those of another company than the order's. Asked once they are written, as the
	// links given are only then known; the step they were written in is taken back.
	void RequireRoutesFit(const FRecordset& Lines, const FVals& Vals)
	{
		if (!Vals.Has("route_ids"))
		{
			return;
		}
		for (const FRecordset&& Line : Lines)
		{
			const FRecordset Given = Line.Sudo().Related("route_ids");
			if (Lines.Env()["stock.route"].Browse(Given.Ids()).Seen().Num() != Given.Num())
			{
				throw FAccessError(LOCTEXT("RouteNotSeen", "A route of this line does not exist, or you may not read it."));
			}
			const st_id Company = Line.Sudo().Related("order_id").Related("company_id").Id();
			for (const FRecordset&& Route : Given)
			{
				if (!Route.Get("company_id").IsNull() && Route.Get("company_id").AsInt() != Company)
				{
					throw FError(FLocText::Format(LOCTEXT("RouteOfOthers", "{0} is a route of another company than the order's."), std::string(Route.Get("name").AsStr())));
				}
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
		if (bKept)
		{
			return;
		}
		Product.Call(Stock::CheckMayBeOrdered);
		if (!Product.Get("sale_ok").AsBool())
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
			Sale::FillPrice(Env, Vals);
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
		const bool bOne = std::abs(Line.ProductUomQty - 1.0) < 1e-9 && Detail::IsNothing(Line.Discount);
		const FRecordset Order = Line.Related("order_id");
		const FRecordset Currency = (Order.IsEmpty() || Order.Get("currency_id").IsNull() ? Env().Company() : Order).Related("currency_id"); // a line typed on a new order knows none yet
		Line.PriceSubtotal = bOne ? Line.Price.Get() : RoundTo(Line.ProductUomQty * Line.Price * (1 - (Line.Discount / 100)), Currency.Get("rounding").AsFloat());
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
			Sale::FillPrice(Line);
			Line.CustomerLead = LeadTimeOf(Product);
		}
	}
}

namespace
{
	// The warehouse a line takes from, when the user may see it: the one its form names (a line of an order not saved yet
	// knows no order), else its order's.
	// Another one when the line's own routes begin there.
	FRecordset WarehouseOf(const FRecordset& Line)
	{
		const FValue Named = Line.Env().Context("warehouse_id");
		const FRecordset Usual = Named.IsNull() ? Line.Related("order_id").Related("warehouse_id").Seen() : Line.Env()["stock.warehouse"].Browse({Named.AsInt()}).Seen();
		return Sale::WarehouseByRoutes(Line, Usual).Seen();
	}
	// Whether the product is ordered when it is sold: that there is none now is as it should be. The line's own routes say so
	// before the product's.
	// access: how a product is supplied is read as the system, for one the user sees
	bool IsMadeToOrder(const FRecordset& Line, const FRecordset& Product)
	{
		const FRecordset Own = Product.Sudo();
		const FRecordset Chosen = Line.Sudo().Related("route_ids");
		return (Chosen.IsEmpty() ? Own.Related("route_ids") | Own.Related("categ_id").Related("route_ids") : Chosen).Contains(Own.Env().Ref("stock.route_warehouse0_mto").Id());
	}

	// What a confirmed order may not change once goods of its line were asked for: the goods themselves, their unit, and the order.
	constexpr auto GoodsOfLine = std::to_array<std::string_view>({"product_id", "product_uom_id"});
	// What a locked order's lines may not change, as in Odoo.
	constexpr auto KeptByLock = std::to_array<std::string_view>({"product_id", "name", "price", "discount", "product_uom_id", "product_uom_qty", "order_id"});
	// What reached the customer of goods is counted from the moves, and typed by nobody.
	void RefuseTypedDelivery(const FRecordset& Lines, const FVals& Vals, bool bNew)
	{
		if (!Vals.Has(Sale::QtyDelivered.Text) || Lines.IsSudo())
		{
			return;
		}
		const double Typed = Vals.Get(Sale::QtyDelivered.Text).AsFloat();
		if (!Lines.Filtered([&](const FRecordset& Line)
		{ return Sale::IsOfGoods(Line) && std::abs(Typed - (bNew ? 0.0 : Line.Get(Sale::QtyDelivered))) >= Sale::LeastOf(Line); }) // a form may send what stands there
		         .IsEmpty())
		{
			throw FError(LOCTEXT("DeliveredIsCounted", "What was delivered of goods is counted from their transfers. It is typed for services alone."));
		}
	}
	bool IsConfirmed(const FRecordset& Line)
	{
		return Line.Related("order_id").Get(Sale::State) == "sale";
	}
	bool IsUnderWay(const FRecordset& Line)
	{
		return Line.Get("qty_delivered").AsFloat() > 0 || Sale::HaveMoves(Line);
	}
	// What a line sells stays once goods of it are under way or were delivered, and a confirmed one stays in its order. The
	// lines that are given another product are answered: their order is to deliver that one instead.
	FRecordset GivenOtherProduct(const FRecordset& Lines, const FVals& Vals)
	{
		const auto IsOther = [&Vals](const FRecordset& Line, std::string_view Field)
		{ return Vals.Has(Field) && Vals.Get(Field).AsInt() != Line.Get(Field).AsInt(); };
		for (const FRecordset&& Line : Lines)
		{
			if (IsOther(Line, "order_id") && (IsConfirmed(Line) || Sale::HaveMoves(Line)))
			{
				throw FError(FLocText::Format(LOCTEXT("OtherOrder", "{0} was ordered already: it stays in its order. Set its quantity to 0 and add a line to the other."), std::string(Line.Get("name").AsStr())));
			}
			const bool bOther = std::ranges::any_of(GoodsOfLine, [&](std::string_view Field)
			{ return IsOther(Line, Field); });
			if (bOther && (Sale::IsOfGoods(Line) || Vals.Has("product_id")) && IsUnderWay(Line))
			{
				throw FError(FLocText::Format(LOCTEXT("OtherGoods", "{0} is under way or was delivered: its product and unit stay. Set its quantity to 0 and add a line for the other."), std::string(Line.Get("name").AsStr())));
			}
		}
		return Lines.Filtered([&IsOther](const FRecordset& Line)
		{ return IsOther(Line, "product_id"); });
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
			// An order set back to a draft may ask for less: confirmed again, it takes back the difference, as in Odoo.
			if (const double Delivered = IsConfirmed(Line) ? Sale::QuantityMoved(Line, false) : 0.0; Delivered > 0 && Wanted < Delivered - Sale::LeastOf(Line))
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
	// Whoever may not change an order, whatever rule says so, changes none of its lines (548), and takes one away only if they
	// may delete the order. A line is added to a quotation by whoever may make lines, as an order and its lines are made in one step.
	void RequireOrders(const FRecordset& Orders)
	{
		if (!Orders.IsEmpty())
		{
			Orders.CheckAccess(EPerm::Write);
		}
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
	// The warehouse a line is sold from, and the day until which what comes and goes counts: when a quotation's goods are to
	// be there. A confirmed order's are among what goes out already, so that all of it counts: no day.
	using FPlaceAndDay = std::pair<st_id, std::string>;
	std::string DayCounted(const FRecordset& Line, const FDatetimeValue& Today)
	{
		const FRecordset Order = Line.Related("order_id");
		if (!Order.IsEmpty() && IsConfirmed(Line))
		{
			return {};
		}
		const FValue Typed = Line.Env().Context("commitment_date"); // of an order whose form is open, saved or not
		if (!Typed.IsNull())
		{
			return std::string(Typed.AsStr());
		}
		const FValue Promised = Order.IsEmpty() ? FValue() : Order.Get("commitment_date");
		return (Promised.IsNull() ? Today.AddDays(static_cast<double>(Line.Get(Sale::CustomerLead))) : Promised.AsDatetime()).ToString();
	}
	// What the lines before this one on the same quotation take of its product until its day, in the product's own unit: each
	// product is promised once.
	double TakenBefore(const FRecordset& Line)
	{
		const FRecordset Order = Line.Related("order_id");
		if (Order.IsEmpty() || IsConfirmed(Line))
		{
			return 0;
		}
		const bool bOneDay = !Order.Get("commitment_date").IsNull();
		const st_id Warehouse = WarehouseOf(Line).Id();
		double Taken = 0;
		for (const FRecordset&& Other : Order.Related("line_ids"))
		{
			if (Other.Id() == Line.Id())
			{
				break;
			}
			if (Other.Related("product_id").Id() == Line.Related("product_id").Id() && (bOneDay || Other.Get(Sale::CustomerLead) <= Line.Get(Sale::CustomerLead)) && WarehouseOf(Other).Ids() == std::vector<st_id>{Warehouse})
			{
				const FRecordset Own = Other.Related("product_id").Related("uom_id");
				const FRecordset Unit = Other.Related("product_uom_id").IsEmpty() ? Own : Other.Related("product_uom_id");
				Taken += Cast<FUnitOfMeasure>(Unit).ComputeQuantity(std::max(Other.Get(Sale::QtyOrdered), 0.0), Own, false);
			}
		}
		return Taken;
	}
	// What a warehouse has of these products, and will have on a day, by product.
	// access: read as the system, of products and a warehouse the user sees: a salesperson has no role in Inventory and is
	// told these two, for the warehouse they sell from.
	std::map<st_id, FStockFigures> FiguresIn(const FRecordset& Products, const FPlaceAndDay& When)
	{
		std::map<st_id, FStockFigures> Figures;
		const auto At = Products.Env().WithContext({{"warehouse_id", FValue::Ref(When.first)}, {"location", FValue()}, {"to_date", When.second.empty() ? FValue() : FValue(When.second)}});
		for (const FRecordset&& Product : Products.Sudo())
		{
			Figures[Product.Id()] = {.OnHand = Product.Get("qty_available").AsFloat(), .Forecast = Product.Get("virtual_available").AsFloat()};
		}
		return Figures;
	}
} // namespace

void FSaleOrderLine::ComputeDeliveredMethod_Implementation()
{
	for (const FSaleOrderLine& Line : *this)
	{
		Line.QtyDeliveredMethod = Sale::IsOfGoods(Line) ? "stock_move" : "manual";
	}
}

void FSaleOrderLine::ComputeStockFigures_Implementation()
{
	const auto WarehouseTold = [](const FRecordset& Line) // none of what the user may not see, nor for what is not kept in stock
	{
		const FRecordset Warehouse = WarehouseOf(Line);
		return Warehouse.IsEmpty() || Line.Related("product_id").Seen().IsEmpty() || !Sale::IsOfGoods(Line) ? 0 : Warehouse.Id();
	};
	const FDatetimeValue Today = Now();
	std::map<FPlaceAndDay, FRecordset> ProductsIn; // so that each warehouse is asked for its products of a day together
	for (const FSaleOrderLine& Line : *this)
	{
		if (const st_id Warehouse = WarehouseTold(Line); Warehouse != 0)
		{
			const auto [Place, bNew] = ProductsIn.try_emplace({Warehouse, DayCounted(Line, Today)}, Line.Related("product_id"));
			Place->second = Place->second | Line.Related("product_id");
		}
	}
	std::map<FPlaceAndDay, std::map<st_id, FStockFigures>> Figures;
	for (const auto& [When, Products] : ProductsIn)
	{
		Figures[When] = FiguresIn(Products, When);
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
			const FStockFigures Told = Figures[{Warehouse, DayCounted(Line, Today)}][Product.Id()];
			OnHand = Cast<FUnitOfMeasure>(Own).ComputeQuantity(Told.OnHand, Unit, false);
			Forecast = Cast<FUnitOfMeasure>(Own).ComputeQuantity(Told.Forecast - TakenBefore(Line), Unit, false);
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
	if (Warehouse.IsEmpty() || Product.IsEmpty() || !Sale::IsOfGoods(*this) || IsMadeToOrder(*this, Product))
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

namespace
{
	// Whether nothing is left to ask or to do once a line of these values is made: its order is a quotation, and neither routes
	// nor a delivered quantity are given. Such a line needs no step of its own, so that many are saved, and their orders' totals
	// worked out, together.
	bool IsPlainLine(const FEnv& Env, const FVals& Vals)
	{
		if (Vals.Has("route_ids") || Vals.Has(Sale::QtyDelivered.Text) || Vals.Get("order_id").IsNull())
		{
			return false;
		}
		// access: whether the order is confirmed is not told; making the line asks whether the user may see the order
		return Env.Sudo()["sale.order"].Browse({Vals.Get("order_id").AsInt()}).Get(Sale::State) != "sale";
	}
} // namespace

FRecordset FSaleOrderLine::FillOnCreate_Implementation(FSuper Super, FVals Vals)
{
	FRecordset::Browse({}).CheckAccess(EPerm::Create);              // before anything else is read, which may be refused for a reason of its own
	for (const std::string_view Field : {"order_id", "product_id"}) // what the context starts a line with counts as given
	{
		if (const FValue Said = Env().Context("default_" + std::string(Field)); !Vals.Has(Field) && !Said.IsNull())
		{
			Vals.Set(Field, Said);
		}
	}
	RequireGivenSeen(Env(), Vals);
	RequireForSale(FRecordset::Browse({}), Vals);
	FillFromProduct(Env(), Vals);
	if (IsPlainLine(Env(), Vals))
	{
		return Super(Vals);
	}
	FRecordset Made;
	Env().Atomic([&]
	{
		Made = Super(Vals);
		RequireRoutesFit(Made, Vals);
		RefuseTypedDelivery(Made, Vals, true);
		if (!Made.Filtered(&IsConfirmed).IsEmpty())
		{
			RequireOrders(Made.Mapped("order_id"));
			Sale::KeepWithDeliveries(Made.Mapped("order_id"));
			if (!IsSudo()) // goods somebody added to its delivery come onto a locked order too, as in Odoo
			{
				Sale::RefuseLocked(Made.Mapped("order_id"));
			}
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

void FSaleOrderLine::ComputeProductUpdatable_Implementation()
{
	// access: as the system, as moves are Inventory's to read; that the line has any is all that is told
	const std::vector<st_id> Moved = Base::Search(Env().Sudo()["stock.move"], FDomain{{.Field = "sale_line_id", .OperatorCode = ST_IN, .Value = FValue::Ids(*this)}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}}).Related("sale_line_id").Ids();
	for (const FSaleOrderLine& Line : *this)
	{
		const FRecordset Order = Line.Related("order_id"); // none while a line is typed that has none yet
		Line.ProductUpdatable = Line.QtyDelivered <= 0 && (Order.IsEmpty() || Order.Get(Sale::State) != "cancel") && std::ranges::find(Moved, Line.Id()) == Moved.end();
	}
}

bool FSaleOrderLine::FollowOnWrite_Implementation(FSuper Super, FVals Vals)
{
	const bool bProtected = std::ranges::any_of(KeptByLock, [&](std::string_view Field)
	{ return Vals.Has(Field); });
	RefuseTypedDelivery(*this, Vals, false);
	if (!IsEmpty() && !Sale::FPlainWriting::IsOn()) // a form being filled in keeps nothing, and its line is not there yet
	{
		CheckAccess(EPerm::Write);
		RequireOrders(Mapped("order_id"));
	}
	if ((!bProtected && !Vals.Has(Sale::CustomerLead.Text) && !Vals.Has("route_ids")) || Sale::FPlainWriting::IsOn())
	{
		return Super(Vals);
	}
	RequireGivenSeen(Env(), Vals);
	RequireForSale(*this, Vals);
	bool bDone = false;
	Env().Atomic([&]
	{
		const FRecordset Orders = OrdersOf(*this, Vals);
		if (Vals.Has("order_id")) // the one they go to as well
		{
			RequireOrders(Orders);
		}
		Sale::KeepWithDeliveries(Orders);
		if (bProtected)
		{
			Sale::RefuseLocked(Orders);
		}
		const FRecordset Others = GivenOtherProduct(*this, Vals);
		RefuseLessThanDelivered(*this, Vals);
		const std::map<st_id, double> Before = AskedOf(*this);
		std::map<st_id, double> Brought = Before;
		for (const st_id Line : Others.Ids())
		{
			Brought[Line] = 0; // of the other product nothing is
		}
		bDone = Super(Vals);
		RequireRoutesFit(*this, Vals);
		if (!Vals.Has("price") && (Vals.Has(Sale::QtyOrdered.Text) || Vals.Has("product_uom_id") || Vals.Has("product_id")))
		{
			Sale::FollowPrices(*this);
		}
		FollowQuantities(*this, Brought);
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
		const FRecordset Orders = Mapped("order_id");
		try
		{
			Orders.CheckAccess(EPerm::Unlink);
		}
		catch (const FAccessError&)
		{ // whoever may delete the whole order may take a line from it too; for others that is a change of it
			RequireOrders(Orders);
		}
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
