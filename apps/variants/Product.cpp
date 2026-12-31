// What choices add to a product itself: who writes which of its fields, its name with the choice, and finding it by that.
#include "VariantParts.h"

#include <algorithm>
#include <array>
#include <map>
#include <sstream>

#define LOCTEXT_NAMESPACE "Variants"

using namespace Strata;

namespace
{
	// What says that a product is a family or a combination. The app writes these; from anywhere else they are refused, as a
	// value and as one the context would start a new product with.
	constexpr std::array<std::string_view, 5> OwnFields{{"is_family", "family_id", "combination_value_ids", "combination_key", "combination_ids"}};
	// Of a text typed to find a product: longer than any name, it is no name; and each word looked at is two more conditions.
	constexpr size_t LongestAsked = 200, MostWords = 8;

	void RequireOwnFieldsLeft(const FEnv& Where, const FVals& Vals)
	{
		const bool bGiven = std::ranges::any_of(OwnFields, [&](std::string_view Field)
		{ return Vals.Has(Field) || !Where.Context("default_" + std::string(Field)).IsNull(); });
		if (bGiven && !Variants::FKeepingChoices::IsOn())
		{
			throw FUserError(LOCTEXT("MadeByChoosing", "The products of a choice are made by choosing one, and stay what they are."));
		}
	}

	// As much of a text as is looked at, up to the end of a letter.
	std::string_view Shortened(std::string_view Text)
	{
		size_t Length = std::min(Text.size(), LongestAsked);
		while (Length > 0 && Length < Text.size() && (NumberCutTo<unsigned char>(Text.at(Length)) & 0xC0U) == 0x80U) // untested (without "Length > 0"): a text holds whole letters, of four bytes at the most
		{
			--Length;
		}
		return Text.substr(0, Length);
	}

	// What was typed to find a product, with what stands in brackets behind it brought to the front: "Red, S City bike" for "City bike
	// (Red, S)", as orders name a combination. Only the first of many words are looked at, and the choice tells more than the end of a
	// long name. The brackets are left out: the last may still be missing, and nobody can say then which belong together.
	std::string WithChoiceFirst(std::string_view Asked)
	{
		const size_t Open = Asked.rfind('(');
		std::string Out = Open == std::string_view::npos ? std::string(Asked) : std::string(Asked.substr(Open)).append(" ").append(Asked.substr(0, Open));
		std::ranges::replace(Out, '(', ' ');
		std::ranges::replace(Out, ')', ' ');
		return Out;
	}

	// Of the products the user may see and asked for, the ones whose whole name this text ends with, in capitals or small letters:
	// "T-shirt (Red, S)" is not to be lost among those whose size or name holds an "s" too. `Products`: none of them.
	FRecordset NamedInFull(const FRecordset& Products, const FDomain& Which, std::string_view Asked)
	{
		if (!Asked.ends_with(')')) // untested (never so): it only spares reading every name
		{
			return Products;
		}
		const std::string Wanted = Ascii::Lower(Asked);
		return Base::Search(Products, Which).Filtered([&](const FRecordset& Product)
		{ return Wanted.ends_with(Ascii::Lower(Base::DisplayName(Product))); });
	}

	// "RB-S" of "[RB-S] City bike (Red, S)", as orders put a product's code before its name; empty where there is none.
	std::string_view CodeBeforeName(std::string_view Asked)
	{
		const size_t End = Asked.find("] ");
		return Asked.starts_with('[') && End != std::string_view::npos ? Asked.substr(1, End - 1) : std::string_view();
	}

	// What is said behind the name of a combination, " (Red, M)"; nothing of a product that is none.
	std::string ChoiceBehindName(const FRecordset& Product)
	{
		const std::string_view Words = Product.Get("combination_words").AsStr();
		return Words.empty() ? std::string() : std::string(" (").append(Words).append(")");
	}
} // namespace

FRecordset FVariantProduct::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	RequireOwnFieldsLeft(Env(), Vals);
	FRecordset Made = Browse({});
	Variants::SettleAfter(Env(), [&]
	{ Made = Super(Vals); });
	return Made;
}

bool FVariantProduct::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	RequireOwnFieldsLeft(Env(), Vals);
	const bool bFollowed = Variants::GivesFollowed(Vals);
	if (!bFollowed && !Vals.Has("family_value_ids") && !Vals.Has("picture_ids")) // untested (always so): the long way round gives the same
	{
		return Super(Vals);
	}
	bool bDone = false;
	Variants::SettleAfter(Env(), [&]
	{
		// access: only looked at, to know which are families and combinations; the write below asks the user's right
		const FRecordset Products = Sudo().Exists();
		const FRecordset Families = Products.Filtered([](const FRecordset& Product)
		{ return Product.Get("is_family").AsBool(); });
		for (const FRecordset&& Family : Families)
		{
			Variants::HoldFamily(Family);
		}
		bDone = Super(Vals);
		if (bFollowed) // untested (always so): then there is nothing to follow
		{
			Variants::FollowFamilies(Env(), Families, Vals);
			Variants::RequireAsFamily(Products, Vals);
		}
	});
	return bDone;
}

// Its values go with it, one after the other: they are settled when it is gone, which leaves nothing to settle.
bool FVariantProduct::OnUnlink_Implementation(FSuper Super)
{
	bool bDone = false;
	Variants::SettleAfter(Env(), [&]
	{ bDone = Super(); });
	return bDone;
}

// The copied values name each other, and pictures name them, so they are looked at once all of them are there; and those not
// offered go along, as not offered.
FRecordset FVariantProduct::OnCopy_Implementation(FSuper Super, FVals Vals)
{
	FRecordset Made = Browse({});
	Variants::SettleAfter(Env(), [&]
	{
		const FContextScope Archived = Env().WithContext({{"active_test", false}});
		Made = Super(Vals);
	});
	return Made;
}

// "Red, M", in the order the choices are asked in.
void FVariantProduct::ComputeCombinationWords_Implementation()
{
	for (FVariantProduct& Product : *this)
	{
		std::map<std::pair<int64_t, st_id>, std::string> Ordered;
		// access: the words of a product are a part of its name, for whoever may read it
		for (const FRecordset&& Value : Product.Sudo().Related("combination_value_ids"))
		{
			const FRecordset Attribute = Value.Related("attribute_id");
			Ordered[{Attribute.Get("sequence").AsInt(), Attribute.Id()}] = Value.Get("name").AsStr();
		}
		std::string Words;
		for (const auto& [Place, Name] : Ordered)
		{
			Words += (Words.empty() ? "" : ", ") + Name;
		}
		Product.Set("combination_words", Words.empty() ? FValue() : FValue(Words));
	}
}

FValue FVariantProduct::SearchCombinationWords_Implementation(int64_t Comparison, FValue Wanted)
{
	const std::string_view Asked = Wanted.IsNull() ? std::string_view() : Shortened(Wanted.AsStr());
	const bool bNot = Comparison == ST_NE || Comparison == ST_NOT_LIKE || Comparison == ST_NOT_ILIKE;
	if (Asked.empty())
	{
		return Env().Hold(FDomain{{.Field = "family_id", .OperatorCode = bNot ? ST_NE : ST_EQ, .Value = FValue()}});
	}
	FDomain Which{{.Field = "family_id", .OperatorCode = ST_NE, .Value = FValue()}};
	std::istringstream Parts{std::string(Asked)};
	std::string Part;
	for (size_t Looked = 0; Looked < MostWords && std::getline(Parts >> std::ws, Part, ','); ++Looked)
	{
		// access: the words of a product are a part of its name, for whoever may read it
		const FRecordset Values = Base::Search(Env().Sudo()["product.attribute.value"], FDomain{{.Field = "name", .OperatorCode = ST_ILIKE, .Value = Part}});
		Which = Which && FDomain{{.Field = "combination_value_ids", .OperatorCode = ST_IN, .Value = FValue::Ids(Values)}};
	}
	if (Env().IsSudo()) // untested (always so): the long way round finds the same
	{
		return Env().Hold(bNot ? !Which : Which);
	}
	// access: found as the system, as a condition on the values asks for the right to read those. What is given back names products
	// alone, and the user's own search goes on with it: of these it finds the ones the user may see.
	// speed: every product made with these values is named in the condition. Beside others, joined by "or", the database may go
	// through that list for each product: SearchWithChoice therefore asks as the system.
	const FRecordset Made = Base::Search(Browse({}).Sudo(), Which.WithArchived());
	return Env().Hold(FDomain{{.Field = "id", .OperatorCode = bNot ? ST_NOT_IN : ST_IN, .Value = FValue::Ids(Made)}});
}

void FVariantProduct::ComputeChoiceCounts_Implementation()
{
	const FDomain Mine{{.Field = "family_id", .OperatorCode = ST_IN, .Value = FValue::Ids(*this)}};
	// One grouped question for each, however many products there are.
	// access: only how many; whoever may read a product may know how many were made of it, as they are its own company's
	const auto Count = [&](std::string_view Model, FDomain Which)
	{
		std::map<st_id, int64_t> Out;
		for (const std::vector<FValue>& Row : Env().Sudo()[Model].ReadGroup(Which.WithArchived(), {"family_id"}, {"__count"}))
		{
			Out[Row[0].AsInt()] = Row[1].AsInt();
		}
		return Out;
	};
	const std::map<st_id, int64_t> Made = Count("product.product", Mine), Hidden = Count("product.family.value", Mine && FDomain{{.Field = "active", .OperatorCode = ST_EQ, .Value = false}});
	for (FVariantProduct& Product : *this)
	{
		Product.CombinationCount = Made.contains(Product.Id()) ? Made.at(Product.Id()) : 0;
		Product.HiddenValueCount = Hidden.contains(Product.Id()) ? Hidden.at(Product.Id()) : 0;
	}
}

std::string_view FVariantProduct::NameWithChoice_Implementation(FSuper Super)
{
	const std::string_view Name = Super();
	const std::string Choice = Num() == 1 ? ChoiceBehindName(*this) : std::string();
	return Choice.empty() ? Name : Env().Hold(std::string(Name).append(Choice));
}

// Whoever reads the paper knows nothing else of the product, and a vendor's own name for it does not say which one is wanted.
std::string FVariantProduct::NameOnPapers_Implementation(FSuper Super, std::string_view Called)
{
	return std::string(Super(Called)).append(ChoiceBehindName(*this));
}

FRecordset FVariantProduct::PricedAs_Implementation(FSuper Super)
{
	const FRecordset Own = Super();
	return Own | Related("family_id");
}

void FVariantProduct::CheckMayBeOrdered_Implementation(FSuper Super)
{
	Super(); // untested: Inventory itself refuses nothing here; it is there for an app between the two
	Variants::RefuseFamily(*this);
}

// What Inventory finds by the name comes first. While there is room, the combinations follow whose name and choice hold every
// word that was typed, in whatever order, also of a name as orders write it, with the choice in brackets and the product's code
// before it; of a whole such name only the one it names. Who asks for nothing but what is sold fills in an order, and finds no
// product with choices, as no order takes one.
FRecordset FVariantProduct::SearchWithChoice_Implementation(FSuper Super, std::string_view Asked, FDomain Conditions, int64_t Limit)
{
	if (Conditions.Fixed("sale_ok").AsBool())
	{
		Conditions = Conditions && FDomain{{.Field = "is_family", .OperatorCode = ST_EQ, .Value = false}};
	}
	FRecordset Out = Super(Asked, Conditions, Limit);
	const int64_t Room = Limit - static_cast<int64_t>(Out.Num());
	const std::string_view Looked = Shortened(Asked);
	const std::string_view Code = CodeBeforeName(Looked);
	std::istringstream Words{WithChoiceFirst(Code.empty() ? Looked : Looked.substr(Code.size() + 2))};
	std::string Word;
	if (Asked.size() > LongestAsked || (Limit > 0 && Room <= 0) || !(Words >> Word))
	{
		return Out;
	}
	FDomain Which{{.Field = "family_id", .OperatorCode = ST_NE, .Value = FValue()}, {.Field = "id", .OperatorCode = ST_NOT_IN, .Value = FValue::Ids(Out)}};
	if (!Code.empty()) // a name may begin with such brackets itself
	{
		Which = Which && (FDomain{{.Field = "default_code", .OperatorCode = ST_ILIKE, .Value = Code}} || FDomain{{.Field = "name", .OperatorCode = ST_ILIKE, .Value = Looked.substr(0, Code.size() + 2)}});
	}
	for (size_t Nth = 0; Nth < MostWords && Words; Words >> Word, ++Nth)
	{
		Which = Which && (FDomain{{.Field = "name", .OperatorCode = ST_ILIKE, .Value = Word}} || FDomain{{.Field = "combination_words", .OperatorCode = ST_ILIKE, .Value = Word}});
	}
	// access: found as the system, as the values are asked for; the user's own search goes on with these alone, and with what was asked
	// speed: two more questions for a text that few names hold, three for one that ends as a whole name does; of combinations alone
	const FRecordset Made = Base::Search(Browse({}).Sudo(), Which.WithArchived());
	FDomain Found = Conditions && FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Made)}};
	if (const FRecordset Whole = NamedInFull(Browse({}), Found, Looked); !Whole.IsEmpty())
	{
		Found = Found && FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Whole)}};
	}
	Out = Out | Base::Search(Browse({}), Limit > 0 ? Found.Limit(static_cast<uint32_t>(Room)) : Found);
	return Out;
}

#undef LOCTEXT_NAMESPACE
