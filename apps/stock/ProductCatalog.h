// The catalogue of an order: products as cards, each with what one costs on the order and how many are on it (Odoo's
// product.catalog.mixin). Sales and Purchase each say what their lines are called and what a product costs; the cards are
// asked for and changed through the order's methods `catalog_cards` and `catalog_put` (client/src/boards/catalog.js).
#pragma once

#include "Strata/Base.h"
#include "Strata/Sdk.h"

#include <json.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#define LOCTEXT_NAMESPACE "Stock"

namespace Stock
{
	// What the lines of a kind of order are called, and how one of a product is priced there.
	struct FCatalogOrder
	{
		Strata::FRecordset Order;
		std::string_view Lines;
		std::string_view Quantity;
		std::string_view Unit;
		std::string_view Price;
		bool bOpen = false;   // whether its lines may be changed
		bool bDeletes = true; // whether a line of none is taken away, not kept with nothing asked for
	};

	inline Strata::FRecordset CatalogLines(const FCatalogOrder& Of, const Strata::FRecordset& Product)
	{
		return Of.Order.Related(Of.Lines).Filtered([&Product](const Strata::FRecordset& Line)
		{ return Line.Related("product_id").Id() == Product.Id(); });
	}
	// Why a product's quantity is changed on the order alone, and not in its catalogue; "" when it can be.
	inline std::string WhyNotInCatalog(const FCatalogOrder& Of, const Strata::FRecordset& Lines)
	{
		if (!Of.bOpen)
		{
			return LOCTEXT("CatalogClosed", "This order cannot be changed any more.").ToString();
		}
		return Lines.Num() > 1 ? LOCTEXT("CatalogSeveral", "This product is on several lines of the order: change them there.").ToString() : std::string();
	}
	// The cards of these products as JSON, by their ids: {"quantity", "price", "unit", "symbol", "after", "fixed"}. `PriceOf` says what
	// one costs that is not on the order yet. Products the user does not see are left out.
	template <typename TPriceOf>
	std::string CatalogCards(const FCatalogOrder& Of, const Strata::FRecordset& Products, const TPriceOf& PriceOf)
	{
		const Strata::FRecordset Currency = Of.Order.Related("currency_id");
		nlohmann::json Out = nlohmann::json::object();
		for (const Strata::FRecordset&& Product : Products.Seen())
		{
			const Strata::FRecordset Lines = CatalogLines(Of, Product);
			double Quantity = 0;
			for (const Strata::FRecordset&& Line : Lines)
			{
				Quantity += Line.Get(Of.Quantity).AsFloat();
			}
			const Strata::FRecordset First = Lines.IsEmpty() ? Lines : Lines[0];
			const double Price = First.IsEmpty() ? PriceOf(Product) : First.Get(Of.Price).AsFloat() * (1 - (First.Get("discount").AsFloat() / 100));
			const Strata::FRecordset Unit = First.IsEmpty() || First.Get(Of.Unit).IsNull() ? Product.Related("uom_id") : First.Related(Of.Unit);
			nlohmann::json Card = {{"quantity", Quantity}, {"price", Strata::RoundTo(Price, 0.0001)}, {"unit", std::string(Unit.Get("name").AsStr())}, {"symbol", std::string(Currency.Get("symbol").AsStr())}, {"after", Currency.Get("position").AsStr() == "after"}, {"fixed", WhyNotInCatalog(Of, Lines)}};
			Out.emplace(std::to_string(Product.Id()), std::move(Card));
		}
		return Out.dump();
	}
	// Puts so much of a product on the order, as the user: a line is made, changed or taken away as if it were typed there.
	inline void PutFromCatalog(const FCatalogOrder& Of, const Strata::FRecordset& Product, double Quantity)
	{
		const Strata::FEnv Env = Of.Order.Env();
		if (Quantity < 0)
		{
			throw Strata::FError(LOCTEXT("CatalogNegative", "A quantity in the catalogue is not less than nothing."));
		}
		Of.Order.Sudo().LockForChange(); // access: kept only, or two presses at once make two lines
		const Strata::FRecordset Lines = CatalogLines(Of, Product);
		if (const std::string Why = WhyNotInCatalog(Of, Lines); !Why.empty())
		{
			throw Strata::FError(Why);
		}
		if (!Lines.IsEmpty() && Quantity <= 0 && Of.bDeletes)
		{
			Strata::Base::Unlink(Lines);
		}
		else if (!Lines.IsEmpty())
		{
			Strata::Base::Write(Lines, Env.Vals({{Of.Quantity, Strata::FValue(Quantity)}}));
		}
		else if (Quantity > 0)
		{
			Strata::Base::Create(Lines, Env.Vals({{"order_id", Strata::FValue::Ref(Of.Order.Id())}, {"product_id", Strata::FValue::Ref(Product.Id())}, {Of.Quantity, Strata::FValue(Quantity)}}));
		}
	}
	// The products named in a call, at most as many as the client asks about at once.
	inline Strata::FRecordset ProductsNamed(const Strata::FEnv& Env, const Strata::FValue& Products)
	{
		constexpr uint32_t AtOnce = 200;
		std::vector<st_id> Ids;
		Ids.reserve(std::min(Products.Count(), AtOnce));
		for (uint32_t Index = 0; Index < std::min(Products.Count(), AtOnce); ++Index)
		{
			Ids.push_back(Products.IdAt(Index));
		}
		return Env["product.product"].Browse(Ids);
	}
} // namespace Stock

#undef LOCTEXT_NAMESPACE
