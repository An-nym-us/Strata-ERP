// Price lists (SalePrices.h): which rule of a list fits, what it makes of a price, whose list it is, and the lines that follow it.
#include "SalePrices.h"

#include "Sale.h"
#include "SaleCredit.h"
#include "SaleDelivery.h"

#include "Strata/Base.h"
#include "Strata/Model.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <stock/Stock.h>
#include <stock/StockRoles.h>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Sale"

namespace
{
	constexpr double PriceStep = 0.000001; // a gram of what is sold by the ton still has a price
	// So many lists worked out from one another are followed. A circle is refused when it is made; two made at once could still close one.
	constexpr int MostLists = 50;

	// A price of one, and the same before discounts that a customer is shown.
	struct FStep
	{
		double Price = 0;
		double Full = 0;
	};

	double In(const FRecordset& Currency, double Price, const FRecordset& From, const Sale::FSoldGoods& Sold)
	{
		return Cast<FResCurrency>(From).Convert(Price, Currency, Sold.Company, FValue(Sold.Day), false);
	}
	// How many of the product's own unit one of the unit sold is.
	double OwnUnitsIn(const Sale::FSoldGoods& Sold, double Quantity)
	{
		return Cast<FUnitOfMeasure>(Sold.Unit).ComputeQuantity(Quantity, Sold.Product.Related("uom_id"), false);
	}

	// The product's category and those above it, the nearest first.
	std::vector<st_id> CategoriesOf(const FRecordset& Product)
	{
		std::vector<st_id> Out;
		for (FRecordset Category = Product.Related("categ_id"); !Category.IsEmpty() && std::ranges::find(Out, Category.Id()) == Out.end(); Category = Category.Related("parent_id"))
		{
			Out.push_back(Category.Id());
		}
		return Out;
	}
	// The rule of a list that prices these goods; none when they cost what the product says.
	// speed: one search for each line that is priced; a list of a hundred thousand rules is looked through by its index alone.
	FRecordset RuleFor(const FRecordset& List, const Sale::FSoldGoods& Sold)
	{
		const std::vector<st_id> Categories = CategoriesOf(Sold.Product);
		const std::vector<st_id> Products = Sold.Product.Call(Stock::PricedAs).Ids();
		const FDomain OfProduct{{.Field = "applied_on", .OperatorCode = ST_EQ, .Value = "0_product_variant"}, {.Field = "product_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Products)}};
		const FDomain OfCategory{{.Field = "applied_on", .OperatorCode = ST_EQ, .Value = "2_product_category"}, {.Field = "categ_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Categories)}};
		const FDomain OfAll{{.Field = "applied_on", .OperatorCode = ST_EQ, .Value = "3_global"}};
		const FDomain Begun = FDomain{{.Field = "date_start", .OperatorCode = ST_EQ, .Value = FValue()}} || FDomain{{.Field = "date_start", .OperatorCode = ST_LE, .Value = FValue(Sold.Day)}};
		const FDomain NotOver = FDomain{{.Field = "date_end", .OperatorCode = ST_EQ, .Value = FValue()}} || FDomain{{.Field = "date_end", .OperatorCode = ST_GE, .Value = FValue(Sold.Day)}};
		const FDomain Enough{{.Field = "pricelist_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(List.Id())}, {.Field = "min_quantity", .OperatorCode = ST_LE, .Value = std::max(OwnUnitsIn(Sold, Sold.Quantity), 0.0) + PriceStep}};
		const FRecordset Fitting = Base::Search(List.Env()["product.pricelist.item"], Enough && (OfProduct || OfCategory || OfAll) && Begun && NotOver);

		const auto PlaceIn = [](const std::vector<st_id>& Ids, const FValue& Id)
		{ return std::distance(Ids.begin(), std::ranges::find(Ids, Id.AsInt())); };
		std::optional<std::tuple<std::string, std::ptrdiff_t, double, std::ptrdiff_t, st_id>> Least;
		for (const FRecordset&& Rule : Fitting)
		{
			std::string Kind(Rule.Get("applied_on").AsStr());
			const std::ptrdiff_t Nearness = Kind == "0_product_variant" ? PlaceIn(Products, Rule.Get("product_id")) : 0; // its own before one it only shares
			const std::ptrdiff_t Distance = Kind == "2_product_category" ? PlaceIn(Categories, Rule.Get("categ_id")) : 0;
			const std::tuple<std::string, std::ptrdiff_t, double, std::ptrdiff_t, st_id> Rank{std::move(Kind), Nearness, -Rule.Get("min_quantity").AsFloat(), Distance, -Rule.Id()};
			Least = Least ? (std::min)(*Least, Rank) : Rank;
		}
		return Fitting.Browse(Least ? std::vector<st_id>{-std::get<4>(*Least)} : std::vector<st_id>{});
	}
	// Whether a rule only takes a part off, so that the customer can be shown the full price beside it.
	bool IsPlainDiscount(const FRecordset& Rule)
	{
		const auto IsNone = [&Rule](std::string_view Field)
		{ return Detail::IsNothing(Rule.Get(Field).AsFloat()); };
		return Rule.Get("compute_price").AsStr() == "discount" && !IsNone("price_discount") && IsNone("price_round") && IsNone("price_surcharge") && IsNone("price_min_margin") && IsNone("price_max_margin");
	}
	// What a rule makes of the price it is based on. Its fee and margins are for one of the product's own unit, of which `Units` are priced.
	double Applied(const FRecordset& Rule, double Based, double Units)
	{
		const auto Number = [&Rule](std::string_view Field)
		{ return Rule.Get(Field).AsFloat(); };
		const bool bDiscount = Rule.Get("compute_price").AsStr() == "discount";
		double Price = Based * (1 + ((bDiscount ? -Number("price_discount") : Number("price_markup")) / 100));
		if (Number("price_round") > 0)
		{
			Price = RoundTo(Price, Number("price_round"));
		}
		Price += Number("price_surcharge") * Units;
		if (!Detail::IsNothing(Number("price_min_margin")))
		{
			Price = (std::max)(Price, Based + (Number("price_min_margin") * Units));
		}
		if (!Detail::IsNothing(Number("price_max_margin")))
		{
			Price = (std::min)(Price, Based + (Number("price_max_margin") * Units));
		}
		return Price;
	}
	// What one of the unit costs by a list, or by the product alone when there is none, in a currency.
	FStep StepBy(const FRecordset& List, const Sale::FSoldGoods& Sold, const FRecordset& Currency, int Lists = 0)
	{
		if (Lists >= MostLists)
		{
			throw FError(LOCTEXT("TooManyLists", "This pricelist is worked out from too many others, one from the next."));
		}
		const double Units = OwnUnitsIn(Sold, 1.0);
		const auto OfProduct = [&](const FRecordset& Wanted)
		{
			const double Price = In(Wanted, Sold.Product.Get("list_price").AsFloat() * Units, Sold.Company.Related("currency_id"), Sold);
			return FStep{.Price = Price, .Full = Price};
		};
		const FRecordset Rule = List.IsEmpty() ? List : RuleFor(List, Sold);
		if (Rule.IsEmpty())
		{
			return OfProduct(Currency);
		}
		const FRecordset Own = List.Related("currency_id");
		if (Rule.Get("compute_price").AsStr() == "fixed")
		{
			const double Price = In(Currency, Rule.Get("fixed_price").AsFloat() * Units, Own, Sold);
			return {.Price = Price, .Full = Price};
		}
		const FStep Based = Rule.Get("base").AsStr() == "pricelist" ? StepBy(Rule.Related("base_pricelist_id"), Sold, Own, Lists + 1) : OfProduct(Own);
		const double Price = Applied(Rule, Based.Price, Units);
		return {.Price = In(Currency, Price, Own, Sold), .Full = In(Currency, IsPlainDiscount(Rule) ? Based.Full : Price, Own, Sold)};
	}

	FRecordset RowOf(const FRecordset& Holder, const FRecordset& Company)
	{
		return Base::Search(Holder.Env()["sale.customer.pricelist"], FDomain{{.Field = "partner_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Holder.Id())}, {.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Company.Id())}});
	}
	// The lists a company sells by, in their order.
	FRecordset ListsOf(const FEnv& Env, const FRecordset& Company)
	{
		return Base::Search(Env["product.pricelist"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue()}} || FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Company.Id())}});
	}
	// The list of whoever was given none.
	FRecordset GeneralList(const FRecordset& Holder, const FRecordset& Company)
	{
		const FRecordset Lists = ListsOf(Holder.Env(), Company);
		const st_id Country = Holder.Related("country_id").Id();
		const FRecordset ForCountry = Lists.Filtered([Country](const FRecordset& List)
		{ return Country != 0 && List.Related("country_ids").Contains(Country); });
		const FRecordset ForAll = Lists.Filtered([](const FRecordset& List)
		{ return List.Related("country_ids").IsEmpty(); });
		const FRecordset& Others = ForAll.IsEmpty() ? Lists : ForAll;
		const FRecordset& Fitting = ForCountry.IsEmpty() ? Others : ForCountry;
		return Fitting.IsEmpty() ? Fitting : Fitting[0];
	}

	// What is sold on a line, by the list of its order. None when it sells words alone, or in a unit of another kind.
	std::optional<Sale::FSoldGoods> GoodsOf(const FRecordset& Line)
	{
		const FRecordset Product = Line.Related("product_id").Seen();
		const FRecordset Unit = Line.Related("product_uom_id").IsEmpty() ? Product.Related("uom_id") : Line.Related("product_uom_id");
		if (Product.IsEmpty() || Unit.Related("category_id").Id() != Product.Related("uom_id").Related("category_id").Id())
		{
			return std::nullopt;
		}
		const FEnv Env = Line.Env();
		const FRecordset Order = Line.Related("order_id");
		const FValue Named = Env.Context("pricelist_id"); // of an order whose form is open, saved or not: false once it is emptied there
		const FRecordset OfOrder = Order.IsEmpty() ? Env["product.pricelist"].Browse({}) : Order.Related("pricelist_id");
		const FRecordset List = Named.IsNull() ? OfOrder : Env["product.pricelist"].Browse({Named.AsInt()}).Seen();
		return Sale::FSoldGoods{.Product = Product, .Unit = Unit, .List = List, .Company = Order.IsEmpty() ? Env.Company() : Order.Related("company_id"), .Quantity = Line.Get(Sale::QtyOrdered), .Day = Order.IsEmpty() ? Now() : Order.Get("date_order").AsDatetime()};
	}
	FVals PricesOf(const FRecordset& Line, const Sale::FSoldGoods& Sold)
	{
		const Sale::FPriceFound Found = Sale::PriceOf(Sold);
		FVals Out = Line.Env().Vals({{"price", Found.Price}, {"price_proposed", Found.Price}});
		if (Sale::ShowsDiscounts(Sold.Company))
		{
			Out.Set("discount", FValue(Found.Discount));
		}
		return Out;
	}
	// Whether somebody typed the price of a line, or nobody knows any more.
	bool IsTyped(const FRecordset& Line)
	{
		const FValue Proposed = Line.Get("price_proposed");
		return Proposed.IsNull() || std::abs(Line.Get(Sale::Price) - Proposed.AsFloat()) > 1e-9;
	}
	// Whether a list is worked out from `Sought`, itself or by way of others.
	bool LeadsTo(const FRecordset& List, st_id Sought)
	{
		std::set<st_id> Seen;
		std::vector<st_id> Next{List.Id()};
		while (!Next.empty())
		{
			if (std::ranges::find(Next, Sought) != Next.end())
			{
				return true;
			}
			Seen.insert(Next.begin(), Next.end());
			const FRecordset Rules = Base::Search(List.Env()["product.pricelist.item"], FDomain{{.Field = "pricelist_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Next)}, {.Field = "base", .OperatorCode = ST_EQ, .Value = "pricelist"}, {.Field = "compute_price", .OperatorCode = ST_NE, .Value = "fixed"}});
			Next = Rules.Mapped("base_pricelist_id").Ids();
			std::erase_if(Next, [&Seen](st_id Id)
			{ return Seen.contains(Id); });
		}
		return false;
	}
	void RequireServes(const FRecordset& List, const FRecordset& Base)
	{
		const st_id Owner = Base.Related("company_id").Id();
		if (Owner != 0 && Owner != List.Related("company_id").Id())
		{
			throw FError(FLocText::Format(LOCTEXT("BaseOfOtherCompany", "{0} is worked out from {1}, which is another company's: only a pricelist of the same company or of every one can be a base."), std::string(List.Get("name").AsStr()), std::string(Base.Get("name").AsStr())));
		}
	}
} // namespace

bool Sale::ShowsDiscounts(const FRecordset& Company)
{
	return Sale::IsSwitchedOn(Company, "group_discount_per_so_line");
}

// access: the rules of a list the caller chose are read as the system, as a list may be worked out from one of another kind;
// only the price is told
Sale::FPriceFound Sale::PriceOf(const FSoldGoods& Sold)
{
	const FRecordset List = Sold.List.Sudo();
	const FStep Found = StepBy(List, Sold, (List.IsEmpty() ? Sold.Company : List).Related("currency_id"));
	const bool bShown = Found.Full > Found.Price && ShowsDiscounts(Sold.Company);
	return {.Price = RoundTo(bShown ? Found.Full : Found.Price, PriceStep), .Discount = bShown ? RoundTo((Found.Full - Found.Price) / Found.Full * 100, 0.01) : 0.0};
}

// access: as the system: which list a customer has is told to whoever may write their orders, though the row is written by code alone
FRecordset Sale::PricelistFor(const FRecordset& Customer, const FRecordset& Company)
{
	FRecordset Lists = Customer.Env()["product.pricelist"].Browse({});
	if (Customer.IsEmpty() || Company.IsEmpty() || !Sale::IsSwitchedOn(Company, "group_product_pricelist"))
	{
		return Lists;
	}
	const FRecordset Holder = Sale::HolderOf(Customer.Sudo());
	const FRecordset Own = RowOf(Holder, Company).Related("pricelist_id").Filtered([](const FRecordset& List)
	{ return List.Get("active").AsBool(); });
	Lists = Lists.Browse((Own.IsEmpty() ? GeneralList(Holder, Company) : Own).Ids());
	return Lists;
}

void Sale::FillPrice(const FRecordset& Line)
{
	const auto Typed = Cast<FSaleOrderLine>(Line);
	if (const std::optional<FSoldGoods> Sold = GoodsOf(Line))
	{
		const FPriceFound Found = PriceOf(*Sold);
		Typed.Price = Found.Price;
		Typed.PriceProposed = Found.Price;
		Typed.Discount = Sold->List.IsEmpty() ? Typed.Discount.Get() : Found.Discount;
	}
}

void Sale::FillPrice(const FEnv& Env, FVals& Vals)
{
	const FRecordset Order = Env["sale.order"].Browse({Vals.Get("order_id").IsNull() ? 0 : Vals.Get("order_id").AsInt()}).Seen(); // one the user may not see is refused when the line is made
	const FPriceFound Found = PriceOf({.Product = Env["product.product"].Browse({Vals.Get("product_id").AsInt()}),
	                                   .Unit = Env["uom.uom"].Browse({Vals.Get("product_uom_id").AsInt()}),
	                                   .List = Order.IsEmpty() ? Env["product.pricelist"].Browse({}) : Order.Related("pricelist_id"),
	                                   .Company = Order.IsEmpty() ? Env.Company() : Order.Related("company_id"),
	                                   .Quantity = Vals.Has("product_uom_qty") ? Vals.Get("product_uom_qty").AsFloat() : 1.0,
	                                   .Day = Order.IsEmpty() ? Now() : Order.Get("date_order").AsDatetime()});
	Vals.Set("price", FValue(Found.Price));
	Vals.Set("price_proposed", FValue(Found.Price));
	if (!Vals.Has("discount"))
	{
		Vals.Set("discount", FValue(Found.Discount));
	}
}

void Sale::RepriceLines(const FRecordset& Lines)
{
	for (const FRecordset&& Line : Lines)
	{
		if (const std::optional<FSoldGoods> Sold = GoodsOf(Line))
		{
			Base::Write(Line, PricesOf(Line, *Sold));
		}
	}
}

void Sale::FollowPrices(const FRecordset& Lines)
{
	RepriceLines(Lines.Filtered([](const FRecordset& Line)
	{ return !Line.Related("order_id").Related("pricelist_id").IsEmpty() && !IsTyped(Line); }));
}

void Sale::FollowPricelistSwitch(const FEnv& Where)
{
	Stock::KeepRoleInStep(Where, "group_product_pricelist", "sale.group_product_pricelist", "sale.group_sale_salesman");
	const FEnv System = Where.Sudo();
	const FRecordset Company = Where.Company().Sudo();
	if (!Company.IsEmpty() && Sale::IsSwitchedOn(Company, "group_product_pricelist") && ListsOf(System, Company).IsEmpty())
	{
		Base::Create(System["product.pricelist"], System.Vals({{"name", LOCTEXT("DefaultList", "Default").ToString()}, {"company_id", FValue::Ref(Company.Id())}, {"currency_id", Company.Get("currency_id")}}));
	}
}

// access: every rule that builds on the list is looked at as the system, also those the user may not see: that one stands in the way is all that is told
void FPricelist::CheckBases_Implementation()
{
	const FEnv System = Env().Sudo();
	for (const FRecordset&& Rule : Base::Search(System["product.pricelist.item"], FDomain{{.Field = "base_pricelist_id", .OperatorCode = ST_IN, .Value = FValue::Ids(*this)}}))
	{
		RequireServes(Rule.Related("pricelist_id"), Rule.Related("base_pricelist_id"));
	}
	for (const FRecordset&& Rule : Sudo().Mapped("item_ids"))
	{
		if (const FRecordset Other = Rule.Related("base_pricelist_id"); !Other.IsEmpty())
		{
			RequireServes(Rule.Related("pricelist_id"), Other);
		}
	}
}

FValue FPricelistItem::DefaultAppliedOn_Implementation()
{
	if (!Env().Context("default_product_id").IsNull())
	{
		return "0_product_variant";
	}
	return Env().Context("default_categ_id").IsNull() ? "3_global" : "2_product_category";
}

void FPricelistItem::ComputePriceWords_Implementation()
{
	for (const FPricelistItem& Rule : *this)
	{
		const std::string_view Kind = Rule.Get("compute_price").AsStr();
		if (Kind == "fixed")
		{
			Rule.Price = FLocText::Format(LOCTEXT("PriceFixed", "{0} {1}"), Rule.FixedPrice.Get(), std::string(Rule.Related("currency_id").IsEmpty() ? "" : Rule.Related("currency_id").Get("name").AsStr()));
			continue;
		}
		const FRecordset Other = Rule.Related("base_pricelist_id");
		const std::string Based = Rule.Get("base").AsStr() == "pricelist" && !Other.IsEmpty() ? std::string(Other.Get("name").AsStr()) : LOCTEXT("SalesPrice", "Sales Price").ToString();
		std::string Words = Kind == "discount" ? FLocText::Format(LOCTEXT("PriceOff", "{0} % off {1}"), Rule.PriceDiscount.Get(), Based) : FLocText::Format(LOCTEXT("PriceOn", "{0} % on top of {1}"), Rule.PriceMarkup.Get(), Based);
		if (!Detail::IsNothing(Rule.PriceSurcharge))
		{
			Words = FLocText::Format(LOCTEXT("PriceFee", "{0}, extra fee {1}"), Words, Rule.PriceSurcharge.Get());
		}
		Rule.Price = Words;
	}
}

void FPricelistItem::CheckRule_Implementation()
{
	for (const FPricelistItem& Rule : *this)
	{
		const std::string_view For = Rule.Get("applied_on").AsStr();
		if ((For == "0_product_variant" && Rule.Get("product_id").IsNull()) || (For == "2_product_category" && Rule.Get("categ_id").IsNull()))
		{
			throw FError(LOCTEXT("RuleForWhat", "Say which product or product category the price rule is for."));
		}
		const FValue From = Rule.Get("date_start");
		const FValue Until = Rule.Get("date_end");
		if (!From.IsNull() && !Until.IsNull() && From.AsDatetime().Micros >= Until.AsDatetime().Micros)
		{
			throw FError(LOCTEXT("RuleEndsFirst", "A price rule ends after it starts."));
		}
		if (Rule.PriceMaxMargin > 0 && Rule.PriceMinMargin > Rule.PriceMaxMargin)
		{
			throw FError(LOCTEXT("RuleMargins", "The least margin of a price rule is not more than its greatest."));
		}
	}
}

// access: the lists it leads to are followed as the system: that the list comes back to itself is all that is told
void FPricelistItem::CheckBase_Implementation()
{
	for (const FRecordset&& Rule : Sudo())
	{
		const FRecordset Other = Rule.Related("base_pricelist_id");
		if (Rule.Get("compute_price").AsStr() == "fixed" || Rule.Get("base").AsStr() != "pricelist")
		{
			continue;
		}
		if (Other.IsEmpty())
		{
			throw FError(LOCTEXT("RuleWithoutBase", "Say which other pricelist the price rule is based on."));
		}
		const FRecordset List = Rule.Related("pricelist_id");
		if (LeadsTo(Other, List.Id()))
		{
			throw FError(FLocText::Format(LOCTEXT("RuleInCircle", "{0} would be worked out from itself."), std::string(List.Get("name").AsStr())));
		}
		RequireServes(List, Other);
	}
}

void FSalePartner::ComputePricelist_Implementation()
{
	const FRecordset Company = Env().Company();
	for (const FSalePartner& Contact : *this)
	{
		Contact.PropertyProductPricelist = Sale::PricelistFor(Contact, Company);
	}
}

// The list they would have anyway is the same as none of their own, as in Odoo.
// access: the row is written as the system, once the user may change the contact and sees the list
void FSalePartner::InversePricelist_Implementation()
{
	const FRecordset Company = Env().Company();
	for (const FSalePartner& Contact : *this)
	{
		const FRecordset Given = Contact.Related("property_product_pricelist");
		if (Given.Seen().Num() != Given.Num())
		{
			throw FAccessError(LOCTEXT("PricelistNotSeen", "The pricelist does not exist, or you may not read it."));
		}
		if (const st_id Owner = Given.Related("company_id").Id(); Owner != 0 && Owner != Company.Id())
		{
			throw FError(LOCTEXT("PricelistElsewhere", "A customer's pricelist is kept for the company you work in now: choose one of that company."));
		}
		const FRecordset Holder = Sale::HolderOf(Contact.Sudo());
		if (Holder.Id() != Contact.Id())
		{
			if (Given.Ids() != Sale::PricelistFor(Contact, Company).Ids())
			{
				throw FError(FLocText::Format(LOCTEXT("PricelistOfHolder", "{0} buys by the pricelist of {1}: change it there."), std::string(Contact.Get("name").AsStr()), std::string(Holder.Get("name").AsStr())));
			}
			continue;
		}
		const FRecordset Row = RowOf(Holder, Company);
		if (Given.IsEmpty() || Given.Id() == GeneralList(Holder, Company).Id())
		{
			Base::Unlink(Row);
		}
		else if (Row.IsEmpty())
		{
			Base::Create(Row, Row.Env().Vals({{"partner_id", FValue::Ref(Holder.Id())}, {"company_id", FValue::Ref(Company.Id())}, {"pricelist_id", FValue::Ref(Given.Id())}}));
		}
		else
		{
			Base::Write(Row, Row.Env().Vals({{"pricelist_id", FValue::Ref(Given.Id())}}));
		}
	}
}

void FSaleOrder::ComputePricelist_Implementation()
{
	for (const FSaleOrder& Order : *this)
	{
		Order.PricelistId = Sale::PricelistFor(Order.Related("partner_id"), Order.Related("company_id"));
	}
}

void FSaleOrder::ComputeCurrency_Implementation()
{
	for (const FSaleOrder& Order : *this)
	{
		const FRecordset List = Order.Sudo().Related("pricelist_id"); // access: its currency alone
		Order.CurrencyId = (List.IsEmpty() ? Order.Related("company_id") : List).Related("currency_id");
	}
}

void FSaleOrder::ComputeCurrencyRate_Implementation()
{
	for (const FSaleOrder& Order : *this)
	{
		const FRecordset Company = Order.Related("company_id");
		const FRecordset From = Company.Related("currency_id");
		const FRecordset To = Order.Related("currency_id");
		Order.CurrencyRate = From.IsEmpty() || To.IsEmpty() ? 1.0 : Cast<FResCurrency>(From).Convert(1.0, To, Company, Order.Get("date_order"), false);
	}
}

void FSaleOrder::ComputeTotalInCompany_Implementation()
{
	for (const FSaleOrder& Order : *this)
	{
		Order.TotalInCompany = Sale::InCompanyCurrency(Order, Order.TotalAmount);
	}
}

double Sale::InCompanyCurrency(const FRecordset& Order, double Worth)
{
	const double Rate = Order.Get("currency_rate").AsFloat();
	const FRecordset Currency = Order.Related("company_id").Related("currency_id");
	return Detail::IsNothing(Rate) || Detail::IsNothing(Rate - 1) || Currency.IsEmpty() ? Worth : Cast<FResCurrency>(Currency).Round(Worth / Rate);
}

void FSaleOrderLine::OnchangeQuantity_Implementation()
{
	const Sale::FPlainWriting Typing;
	for (const FSaleOrderLine& Line : *this)
	{
		const std::optional<Sale::FSoldGoods> Sold = GoodsOf(Line);
		if (Sold && !Sold->List.IsEmpty() && !IsTyped(Line))
		{
			Sale::FillPrice(Line);
		}
	}
}

void FSaleOrderLine::OnchangeUnit_Implementation()
{
	const Sale::FPlainWriting Typing;
	for (const FSaleOrderLine& Line : *this)
	{
		if (Line.Get("price_proposed").IsNull() || !IsTyped(Line)) // another price that somebody typed stays, as in Odoo
		{
			Sale::FillPrice(Line);
		}
	}
}

#undef LOCTEXT_NAMESPACE
