// The lines of a purchase order: what a chosen product brings with it, what a line comes to, and when it may be changed.
#include "FormFilled.h"
#include "PurchaseNeeds.h"
#include "PurchasePrices.h"
#include "purchase/Purchase.h"
#include "purchase/PurchaseStock.h"

#include "Strata/Base.h"
#include "Strata/Model.h"

#include <stock/Stock.h>
#include <stock/StockTasks.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Purchase"

constinit thread_local bool Purchase::FFormFilled::bOn = false;

namespace
{
	// What a line needs to know of its order to be priced.
	struct FOrderAround
	{
		FRecordset Vendor;
		FRecordset Company;
		FRecordset Currency;
		FDatetimeValue Begun{};
		FDateValue PricedOn = Begun.Date();
		st_id Id = 0; // 0: not saved yet
	};
	FOrderAround AroundOf(const FRecordset& Order)
	{
		return {.Vendor = Order.Related("partner_id"), .Company = Order.Related("company_id"), .Currency = Order.Related("currency_id"), .Begun = Order.Get("date_order").AsDatetime(), .Id = Order.Id()};
	}
	// The same for what is put on a draft because it is needed: whose deadline is past is bought at the prices of today.
	FOrderAround AroundNeeded(const FRecordset& Order)
	{
		FOrderAround Around = AroundOf(Order);
		Around.PricedOn = std::max(Around.PricedOn, Now().Date());
		return Around;
	}
	// The record a form's context names, as far as the user may see it; `Else` when it names none.
	FRecordset Named(const FEnv& Env, std::string_view Key, std::string_view Model, const FRecordset& Else)
	{
		const FValue Id = Env.Context(Key);
		return Id.IsNull() ? Else : Env[Model].Browse({Id.AsInt()}).Seen();
	}
	FDatetimeValue BegunIn(const FEnv& Env)
	{
		const FValue Said = Env.Context("order_date");
		if (Said.Raw.type == ST_DATETIME)
		{
			return Said.AsDatetime();
		}
		if (FDatetimeValue Moment = Now(); Said.Raw.type == ST_STR && FDatetimeValue::Parse(Said.AsStr(), Moment))
		{
			return Moment;
		}
		return Now();
	}
	// The order of a line in a form, as the form shows it now, saved or not (views/purchase_views.xml gives it along).
	FOrderAround AroundInForm(const FRecordset& Line)
	{
		const FEnv Env = Line.Env();
		const FRecordset Order = Line.Related("order_id").Seen();
		const FRecordset Company = Named(Env, "order_company", "res.company", Order.IsEmpty() ? Env.Company() : Order.Related("company_id"));
		return {.Vendor = Named(Env, "order_vendor", "res.partner", Order.Related("partner_id")),
		        .Company = Company,
		        .Currency = Named(Env, "order_currency", "res.currency", Order.IsEmpty() ? Company.Related("currency_id") : Order.Related("currency_id")),
		        .Begun = Order.IsEmpty() || !Env.Context("order_date").IsNull() ? BegunIn(Env) : Order.Get("date_order").AsDatetime(),
		        .Id = Order.Id()};
	}

	// What the vendors' prices are asked for a quantity of a product on this order.
	Purchase::FPriceAsked AskedOn(const FOrderAround& Order, const FRecordset& Product, const FRecordset& Unit, double Quantity)
	{
		return {.Product = Product, .Unit = Unit.IsEmpty() ? Product.Related("uom_id") : Unit, .Quantity = std::abs(Quantity), .Vendor = Order.Vendor, .Company = Order.Company, .Day = Order.PricedOn, .Order = Order.Id};
	}
	FRecordset PriceOn(const FOrderAround& Order, const Purchase::FPriceAsked& Asked)
	{
		return Order.Vendor.IsEmpty() ? Asked.Product.Env()["product.supplierinfo"].Browse({}) : Purchase::PriceReached(Asked);
	}
	FDatetimeValue ArrivalAfter(const FOrderAround& Order, const FRecordset& Price)
	{
		return Price.IsEmpty() ? Order.Begun : Order.Begun.AddDays(Price.Get("delay").AsFloat());
	}

	// Whether a line still says what was filled in, and nobody typed something else. A line without that counts as typed.
	bool HasFilledPrice(const FRecordset& Line)
	{
		return std::abs(Line.Get("price_unit").AsFloat() - Line.Get("technical_price_unit").AsFloat()) < 0.00005;
	}
	bool HasFilledWords(const FRecordset& Line)
	{
		return Line.Get("name").AsStr() == Line.Get("technical_name").AsStr();
	}
	bool HasFilledDay(const FRecordset& Line)
	{
		const FValue Said = Line.Get("date_planned");
		const FValue Filled = Line.Get("technical_date_planned");
		return Said.IsNull() || (!Filled.IsNull() && Said.AsDatetime() == Filled.AsDatetime());
	}
	// The one place each where a line is given a price, a description and a day that no person typed.
	void FillPrice(FVals& Values, const FOrderAround& Order, const Purchase::FPriceAsked& Asked, const FRecordset& Price)
	{
		const FValue Cost(Price.IsEmpty() ? 0.0 : Purchase::PriceInUnit(Price, Asked.Unit, Order.Currency, Asked));
		Values.Set("price_unit", Cost);
		Values.Set("technical_price_unit", Cost);
	}
	void FillWords(const FEnv& Env, FVals& Values, const FRecordset& Product, const FRecordset& Price)
	{
		const FValue Words = Env.Hold(std::string_view(Purchase::DescriptionFor(Product, Price)));
		Values.Set("name", Words);
		Values.Set("technical_name", Words);
	}
	void FillDay(FVals& Values, const FDatetimeValue& Day)
	{
		Values.Set("date_planned", FValue(Day));
		Values.Set("technical_date_planned", FValue(Day));
	}

	FValue VendorOf(const FOrderAround& Order)
	{
		return Order.Vendor.IsEmpty() ? FValue() : FValue::Ref(Order.Vendor.Id());
	}

	// Has a line say what its order's vendor says of so much of the product, but for what was typed by hand; all of it when
	// another product is chosen. No price is known for so little: the buyer types one, and the day stays.
	void TakeVendor(const FRecordset& Line, const FOrderAround& Order, const Purchase::FPriceAsked& Asked, bool bOtherProduct)
	{
		const FRecordset Price = PriceOn(Order, Asked);
		FVals Values = Line.Env().Vals({{"priced_for_id", VendorOf(Order)}});
		if (bOtherProduct || HasFilledPrice(Line))
		{
			FillPrice(Values, Order, Asked, Price);
			Values.Set("discount", Price.IsEmpty() ? FValue(0.0) : Price.Get("discount"));
			if (!Price.IsEmpty() && HasFilledDay(Line))
			{
				FillDay(Values, ArrivalAfter(Order, Price));
			}
		}
		if (bOtherProduct || HasFilledWords(Line))
		{
			FillWords(Line.Env(), Values, Asked.Product, Price);
		}
		Base::Write(Line, Values);
	}

	// What a line made without them gets: the product's unit and description, and the price and day of its vendor.
	void FillLine(const FEnv& Env, const FOrderAround& Around, FVals& Vals)
	{
		const FRecordset Product = Env["product.product"].Browse({Vals.Get("product_id").AsInt()});
		const FRecordset Unit = Vals.Has("uom_id") ? Env["uom.uom"].Browse({Vals.Get("uom_id").AsInt()}) : Product.Related("uom_id");
		Purchase::RequireSameKind(Product, Unit);
		const Purchase::FPriceAsked Asked = AskedOn(Around, Product, Unit, Vals.Has("product_qty") ? Vals.Get("product_qty").AsFloat() : 1.0);
		const FRecordset Price = PriceOn(Around, Asked);
		const auto Fill = [&Vals](std::string_view Field, const FValue& Value)
		{
			if (!Vals.Has(Field))
			{
				Vals.Set(Field, Value);
			}
		};
		if (!Vals.Has("price_unit") && !Price.IsEmpty())
		{
			Fill("discount", Price.Get("discount"));
			FillPrice(Vals, Around, Asked, Price);
		}
		if (!Vals.Has("name"))
		{
			FillWords(Env, Vals, Product, Price);
		}
		if (!Vals.Has("date_planned"))
		{
			FillDay(Vals, ArrivalAfter(Around, Price));
		}
		Fill("uom_id", FValue::Ref(Unit.Id()));
		Fill("priced_for_id", VendorOf(Around));
	}

	// The orders of lines that are about to change: the user may change them, and nobody confirms, locks or cancels them
	// meanwhile. One that is locked or cancelled refuses.
	void KeepForLines(const FRecordset& Orders)
	{
		Orders.CheckAccess(EPerm::Write);
		Orders.Sudo().LockForChange();
		for (const FRecordset&& Order : Orders)
		{
			if (!Purchase::IsRequest(Order) && Order.Get("state").AsStr() != "purchase")
			{
				throw FError(FLocText::Format(LOCTEXT("LinesStay", "{0} is locked or cancelled: its lines stay as they are."), std::string(Order.Get("name").AsStr())));
			}
		}
	}
	// What came for a line is known by the line alone: it is neither deleted nor made one of another product.
	void RefuseIfGoodsCame(const FRecordset& Lines)
	{
		const FRecordset Came = Purchase::DoneMovesOf(Lines.Sudo());
		if (!Came.IsEmpty())
		{
			throw FError(FLocText::Format(LOCTEXT("GoodsCameForLine", "Goods were received for the line of {0}: it stays, with its product. Set its quantity to what was received, and add another line for something else."), std::string(Came[0].Related("purchase_line_id").Related("product_id").Get("name").AsStr())));
		}
	}
	struct FOrdered
	{
		double Quantity = 0, Price = 0;
	};
	FOrdered OrderedOn(const FRecordset& Line)
	{
		return {.Quantity = Line.Get("product_qty").AsFloat(), .Price = Line.Get("price_unit").AsFloat()};
	}
	// Refuses a received quantity somebody typed of goods: those are counted by their receipts. A form may send what stands
	// there; a new line has nothing yet.
	void RequireTypedOfServices(const FRecordset& Lines, const FValue& Typed, bool bNew)
	{
		const auto IsOther = [&](const FRecordset& Line)
		{
			const double There = bNew ? 0.0 : Line.Get("qty_received").AsFloat();
			return Purchase::IsOfGoods(Line) && std::abs(Typed.AsFloat() - There) > Purchase::QuantityStep / 2;
		};
		if (!Lines.Filtered(IsOther).IsEmpty())
		{
			throw FError(LOCTEXT("ReceivedOfGoods", "What was received is typed for services alone: goods are counted by their receipts."));
		}
	}
	// Tells below a placed order what one of its lines asks for now instead of `Before`, and at what price.
	void NoteChange(const FRecordset& Line, const FOrdered& Before)
	{
		const FOrdered Now = OrderedOn(Line);
		std::string Text;
		if (std::abs(Now.Quantity - Before.Quantity) > Purchase::QuantityStep / 2)
		{
			Text += "\n" + FLocText::Format(LOCTEXT("QuantityChanged", "Quantity: {0} -> {1}"), Before.Quantity, Now.Quantity);
		}
		if (std::abs(Now.Price - Before.Price) > 0.00005)
		{
			Text += "\n" + FLocText::Format(LOCTEXT("PriceChanged", "Unit Price: {0} -> {1}"), Before.Price, Now.Price);
		}
		if (!Text.empty() && Purchase::IsPlaced(Line.Related("order_id")))
		{
			Stock::PostNote(Line.Related("order_id"), std::string(Line.Related("product_id").Get("name").AsStr()) + Text);
		}
	}
	// The receipts of placed lines follow what was written: another quantity than `Before`, another day.
	void FollowPlaced(const FRecordset& Lines, const FVals& Vals, const std::vector<FOrdered>& Before)
	{
		for (uint32_t Index = 0; Index < Lines.Num(); ++Index)
		{
			const FRecordset Line = Lines[Index];
			if (!Purchase::IsPlaced(Line.Related("order_id")))
			{
				continue;
			}
			if (Vals.Has("product_qty"))
			{
				Purchase::FollowQuantity(Line, Before.at(Index).Quantity);
			}
			NoteChange(Line, Before.at(Index));
			if (Vals.Has("date_planned"))
			{
				Purchase::FollowDays(Line);
			}
			if (Vals.Has("date_promised"))
			{
				Purchase::FollowPromise(Line);
			}
		}
	}
} // namespace

void Purchase::AddToLine(const FRecordset& Line, double More)
{
	const double Quantity = Line.Get("product_qty").AsFloat() + More;
	const FOrderAround Order = AroundNeeded(Line.Related("order_id"));
	const FPriceAsked Asked = AskedOn(Order, Line.Related("product_id"), Line.Related("uom_id"), Quantity);
	const FRecordset Price = PriceOn(Order, Asked);
	FVals Values = Line.Env().Vals({{"product_qty", FValue(Quantity)}});
	if (!Price.IsEmpty() && HasFilledPrice(Line))
	{
		FillPrice(Values, Order, Asked, Price);
		Values.Set("discount", Price.Get("discount"));
	}
	Base::Write(Line, Values);
}

void Purchase::GiveLineTo(const FRecordset& Line, const FRecordset& Order)
{
	const Purchase::FFormFilled Unasked; // a line stays with its order, whoever else writes it
	Base::Write(Line, Line.Env().Vals({{"order_id", FValue::Ref(Order.Id())}}));
}

FRecordset Purchase::AddNeededLine(const FRecordset& Order, FVals Values)
{
	FillLine(Order.Env(), AroundNeeded(Order), Values);
	if (!Values.Has("price_unit")) // none holds today: nor does an older one, of the order's day
	{
		Values.Set("price_unit", FValue(0.0));
	}
	return Base::Create(Order.Env()["purchase.order.line"], Values);
}

void Purchase::FollowVendor(const FRecordset& Lines)
{
	for (const FRecordset&& Line : Lines)
	{
		const FOrderAround Order = AroundOf(Line.Related("order_id"));
		if (Line.Get("priced_for_id").AsInt() == Order.Vendor.Id())
		{
			continue;
		}
		TakeVendor(Line, Order, AskedOn(Order, Line.Related("product_id"), Line.Related("uom_id"), Line.Get("product_qty").AsFloat()), false);
	}
}

void Purchase::ExpectNewOn(const FRecordset& Lines, const FValue& Day)
{
	Base::Write(Lines.Filtered(HasFilledDay), Lines.Env().Vals({{"date_planned", Day}, {"technical_date_planned", FValue()}}));
}

FValue FPurchaseOrderLine::DefaultArrival_Implementation()
{
	return {BegunIn(Env())};
}

void FPurchaseOrderLine::ComputeSubtotal_Implementation()
{
	for (const FPurchaseOrderLine& Line : *this)
	{
		const double Amount = Line.ProductQty * Line.PriceUnit * (1 - (Line.Discount / 100));
		const FRecordset Currency = Line.Related("currency_id");
		Line.PriceSubtotal = Currency.IsEmpty() ? Amount : Cast<FResCurrency>(Currency).Round(Amount);
	}
}

void FPurchaseOrderLine::CheckUnit_Implementation()
{
	for (const FRecordset& Line : *this)
	{
		const FRecordset Read = Line.Sudo();
		Purchase::RequireSameKind(Read.Related("product_id"), Read.Related("uom_id"));
	}
}

void FPurchaseOrderLine::CheckProduct_Implementation()
{
	for (const FRecordset& Line : *this)
	{
		const FRecordset Product = Line.Sudo().Related("product_id");
		Product.Call(Stock::CheckMayBeOrdered);
		if (!Product.Get("purchase_ok").AsBool() || Product.Get("type").AsStr() == "combo")
		{
			throw FError(FLocText::Format(LOCTEXT("NotBought", "{0} is not a product that is bought: see \"Can be Purchased\" on the product."), std::string(Product.Get("name").AsStr())));
		}
	}
}

void FPurchaseOrderLine::OnchangeProduct_Implementation()
{
	const Purchase::FFormFilled Typing;
	for (const FPurchaseOrderLine& Line : *this)
	{
		const FRecordset Product = Line.Related("product_id");
		if (Product.IsEmpty())
		{
			continue;
		}
		const FOrderAround Order = AroundInForm(Line);
		Purchase::FPriceAsked Asked = AskedOn(Order, Product, Product.Related("uom_id"), 1.0);
		const FRecordset Prices = Order.Vendor.IsEmpty() ? Env()["product.supplierinfo"].Browse({}) : Purchase::PricesOf(Asked).Sorted("min_qty");
		if (!Prices.IsEmpty()) // as Odoo: the least this vendor sells, in their unit
		{
			const double Least = Prices[0].Get("min_qty").AsFloat();
			Asked.Unit = Prices[0].Related("uom_id");
			Asked.Quantity = Least > 0 ? Least : 1.0;
		}
		Line.UomId = Asked.Unit;
		Line.ProductQty = Asked.Quantity;
		TakeVendor(Line, Order, Asked, true);
	}
}

void FPurchaseOrderLine::OnchangeQuantity_Implementation()
{
	const Purchase::FFormFilled Typing;
	for (const FPurchaseOrderLine& Line : *this)
	{
		const FRecordset Product = Line.Related("product_id");
		const FRecordset Unit = Line.Related("uom_id");
		if (Product.IsEmpty() || Unit.IsEmpty() || Unit.Related("category_id").Id() != Product.Related("uom_id").Related("category_id").Id())
		{
			continue; // the save says what is wrong with it
		}
		const FOrderAround Order = AroundInForm(Line);
		TakeVendor(Line, Order, AskedOn(Order, Product, Unit, Line.ProductQty), false);
	}
}

FRecordset FPurchaseOrderLine::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	// What the context starts a line with counts as given: the order is asked, and the rest is filled in from the product.
	for (const std::string_view Field : {"order_id", "product_id"})
	{
		const FValue Said = Env().Context("default_" + std::string(Field));
		if (!Vals.Has(Field) && !Said.IsNull())
		{
			Vals.Set(Field, Said);
		}
	}
	const FRecordset Order = Env()["purchase.order"].Browse(Vals.Get("order_id").IsNull() ? std::vector<st_id>{} : std::vector<st_id>{Vals.Get("order_id").AsInt()});
	KeepForLines(Order);
	if (!Order.IsEmpty() && !Vals.Get("product_id").IsNull())
	{
		FillLine(Env(), AroundOf(Order), Vals);
	}
	if (!Order.IsEmpty() && Purchase::IsRequest(Order) && !Vals.Has("qty_received") && Env().Context("default_qty_received").IsNull())
	{
		return Super(Vals); // nothing is left to ask or to do, so it needs no step of its own: many lines are saved together
	}
	FRecordset Made;
	Env().Atomic([&]
	{
		if (Purchase::IsPlaced(Order) && !Vals.Has("date_promised"))
		{
			Vals.Set("date_promised", Vals.Get("date_planned"));
		}
		Made = Super(Vals);
		RequireTypedOfServices(Made, Made.Get("qty_received"), true);
		if (Purchase::IsPlaced(Order))
		{
			Purchase::ExpectGoods(Made);
			Stock::PostNote(Order, FLocText::Format(LOCTEXT("LineAdded", "Added to the order: {0}"), std::string(Made.Get("name").AsStr())));
		}
	});
	return Made;
}

bool FPurchaseOrderLine::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	// What came of goods is written by CountReceived alone, as the system, of a locked order too.
	if (Purchase::FFormFilled::IsOn() || (Vals.Has("qty_received") && IsSudo()))
	{
		return Super(Vals);
	}
	CheckAccess(EPerm::Write);
	if (Vals.Has("qty_received"))
	{
		RequireTypedOfServices(*this, Vals.Get("qty_received"), false);
	}
	bool bDone = false;
	Env().Atomic([&]
	{
		KeepForLines(Mapped("order_id"));
		Sudo().LockForChange(); // read as whoever had the order left them
		for (const FRecordset& Line : *this)
		{
			for (const std::string_view Field : {"order_id", "product_id", "uom_id"})
			{
				const bool bOther = Vals.Has(Field) && Vals.Get(Field).AsInt() != Line.Related(Field).Id();
				if (bOther && (Field == "order_id" || !Purchase::IsRequest(Line.Related("order_id"))))
				{
					throw FError(LOCTEXT("LineKeepsProduct", "A line stays with its order, and once the order is confirmed it keeps its product and unit. Add another line instead."));
				}
				if (bOther && Field == "product_id")
				{
					RefuseIfGoodsCame(Line);
				}
			}
		}
		std::vector<FOrdered> Before;
		for (const FRecordset& Line : *this)
		{
			Before.push_back(OrderedOn(Line));
		}
		bDone = Super(Vals);
		FollowPlaced(*this, Vals, Before);
		if (Vals.Has("uom_id")) // a cancelled order made a request again may have received something
		{
			Purchase::CountReceived(*this);
		}
	});
	return bDone;
}

void FPurchaseOrderLine::ComputeReceivedMethod_Implementation()
{
	for (const FPurchaseOrderLine& Line : *this)
	{
		Line.QtyReceivedMethod = Purchase::IsOfGoods(Line) ? "stock_moves" : "manual";
	}
}

bool FPurchaseOrderLine::OnUnlink_Implementation(FSuper Super)
{
	CheckAccess(EPerm::Unlink);
	bool bDone = false;
	Env().Atomic([&]
	{
		const FRecordset Orders = Mapped("order_id");
		Orders.Sudo().LockForChange();
		if (!Orders.Filtered([](const FRecordset& Order)
		{ return Purchase::IsPlaced(Order); })
		         .IsEmpty())
		{
			throw FError(LOCTEXT("PlacedLineStays", "A line of a confirmed order is not deleted: set its quantity to 0 instead."));
		}
		RefuseIfGoodsCame(*this);
		Purchase::LetWaitingGo(Sudo());
		bDone = Super();
	});
	return bDone;
}

#undef LOCTEXT_NAMESPACE
