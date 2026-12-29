// What a product and a category have on their own screens (StockProductScreen.h).
#include "StockProductScreen.h"
#include "Strata/Base.h"
#include "Strata/Model.h"

#include "StockEngineParts.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

using namespace Strata;
using namespace StockEngine;

FRecordset FProductScreen::FindByCodesToo_Implementation(FSuper Super, std::string_view Asked, FDomain Domain, int64_t Limit)
{
	if (Asked.empty())
	{
		return Super(Asked, std::move(Domain), Limit);
	}
	const auto Most = NumberAs<uint32_t>(std::clamp(Limit, int64_t{0}, int64_t{UINT32_MAX})); // none, when it is 0: all there are
	const FRecordset All = Env()["product.product"];
	const FDomain Whole = FDomain{{.Field = "barcode", .OperatorCode = ST_EQ, .Value = Asked}} || FDomain{{.Field = "default_code", .OperatorCode = ST_EQ, .Value = Asked}};
	FDomain Meant = Domain && Whole;
	if (Most > 0)
	{
		Meant.Limit(Most);
	}
	FRecordset Found = Base::Search(All, Meant);
	FDomain Near = Domain && FDomain::Any({FDomain{{.Field = "name", .OperatorCode = ST_ILIKE, .Value = Asked}}, FDomain{{.Field = "default_code", .OperatorCode = ST_ILIKE, .Value = Asked}}, FDomain{{.Field = "barcode", .OperatorCode = ST_ILIKE, .Value = Asked}}}) && FDomain{{.Field = "id", .OperatorCode = ST_NOT_IN, .Value = FValue::Ids(Found)}};
	if (Most > 0)
	{
		Near.Limit(Most - std::min(Found.Num(), Most));
	}
	if (Most == 0 || Found.Num() < Most) // a limit of 0 would be none
	{
		Found = Found | Base::Search(All, Near);
	}
	return Found;
}

void FCategoryScreen::ComputeProductCount_Implementation()
{
	// speed: one count for each category shown; only a category's own form shows it
	for (const FCategoryScreen& Category : *this)
	{
		Category.ProductCount = Base::SearchCount(Env()["product.product"], FDomain{{.Field = "categ_id", .OperatorCode = ST_CHILD_OF, .Value = FValue::Ref(Category.Id())}});
	}
}

namespace
{
	// The putaway rules that may choose a product's shelf by what it is: its own, its category's and those of the categories above.
	FDomain RulesFor(const FRecordset& Product)
	{
		return FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Product.Id())}} || FDomain{{.Field = "category_id", .OperatorCode = ST_PARENT_OF, .Value = Product.Get("categ_id")}};
	}
} // namespace

void FProductScreen::ComputePutawayRuleCount_Implementation()
{
	// speed: one count for each product shown; only a product's own form shows it
	for (const FProductScreen& Product : *this)
	{
		Product.PutawayRuleCount = Base::SearchCount(Env()["stock.putaway.rule"], RulesFor(Product));
	}
}

FVals FProductScreen::OpenPutawayRules_Implementation()
{
	const FRecordset Rules = Base::Search(Env()["stock.putaway.rule"], RulesFor(*this));
	return Env().Vals({{"type", "ir.actions.act_window"}, {"id", FValue(Env().Ref("stock.action_product_putaway").Id())}, {"res_ids", FValue::Ids(Rules.Ids())}, {"default_product_id", FValue::Ref(Id())}});
}

namespace
{
	// The product's field with its words for work of this kind (stock.picking.type's code); none for another kind.
	const char* NoteFieldOf(std::string_view Kind) noexcept
	{
		if (Kind == "incoming")
		{
			return "description_pickingin";
		}
		if (Kind == "outgoing")
		{
			return "description_pickingout";
		}
		return Kind == "internal" ? "description_picking" : nullptr;
	}
	// Whether these are the product's own words, for work of any kind.
	bool IsNoteOf(const FRecordset& Product, std::string_view Said)
	{
		return std::ranges::any_of(std::to_array<std::string_view>({"incoming", "outgoing", "internal"}), [&](std::string_view Kind)
		{ return Product.Get(NoteFieldOf(Kind)).AsStr() == Said; });
	}
} // namespace

void FProductNoteOnMove::TakeProductNote_Implementation()
{
	// access: words of the product and the kind of work, as the system, onto open moves whoever wrote them just changed
	for (const FRecordset&& Move : Unfinished(Sudo()))
	{
		const FRecordset Product = Move.Related("product_id");
		const std::string Said(Move.Get("description_picking").AsStr());
		const FValue Was = Move.Before("product_id");
		const bool bTaken = Said.empty() || IsNoteOf(Product, Said) || (!Was.IsNull() && IsNoteOf(Product.Browse({Was.AsInt()}), Said));
		const char* const Field = NoteFieldOf(ValueIn(Move.Related("picking_type_id"), "code").AsStr());
		const std::string Note(Field != nullptr ? Product.Get(Field).AsStr() : std::string_view());
		if (bTaken && Note != Said)
		{
			Base::Write(Move, Move.Env().Vals({{"description_picking", FValue(std::string_view(Note))}}));
		}
	}
}
