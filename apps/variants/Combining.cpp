// The combinations of a product with choices: what can be chosen, the product of a whole choice, what it takes from its family,
// and its price.
//
// Who changes a family and who makes a combination of it take the same key first (HoldFamily), then the rows. So a combination
// is never made with a price or a value that is being changed, and two people who choose the same get the same product.
#include "VariantParts.h"

#include <json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

#define LOCTEXT_NAMESPACE "Variants"

using namespace Strata;

namespace
{
	using FDocument = nlohmann::json;

	// What every combination has as its family has it. Its code, barcode, weight, volume, value in counts, picture and
	// whether it is active are its own.
	constexpr std::array<std::string_view, 24> Followed{{"name", "type", "categ_id", "uom_id", "company_id", "sale_ok", "purchase_ok", "description", "description_sale", "description_purchase", "route_ids", "store_by", "serial_prefix_format", "use_expiration_date", "expiration_time", "use_time", "removal_time", "alert_time", "responsible_id", "sale_delay", "description_pickingin", "description_pickingout", "description_picking", "product_tag_ids"}};
	// What a new one starts with, and may then change.
	constexpr std::array<std::string_view, 3> StartsWith{{"weight", "volume", "count_value"}};

	bool IsList(std::string_view Field)
	{
		return Field == "route_ids" || Field == "product_tag_ids";
	}
	FValue ValueOf(const FRecordset& Product, std::string_view Field)
	{
		return IsList(Field) ? FValue::Ids(Product.Related(Field)) : Product.Get(Field);
	}
	bool IsSame(const FRecordset& One, const FRecordset& Other, std::string_view Field)
	{
		return IsList(Field) ? One.Related(Field).SameAs(Other.Related(Field)) : Detail::ValueOrder(One.Get(Field).Raw, Other.Get(Field).Raw) == 0;
	}

	// The values of a combination as the text it is found by: "3,7,12".
	std::string KeyOf(std::vector<st_id> Values)
	{
		std::ranges::stable_sort(Values);
		std::string Key;
		for (const st_id Value : Values)
		{
			Key += (Key.empty() ? "" : ",") + std::to_string(Value);
		}
		return Key;
	}

	FRecordset CombinationWith(const FRecordset& Family, const std::vector<st_id>& Values)
	{
		const std::string Key = KeyOf(Values);
		return Base::Search(Family.Browse({}), FDomain{{.Field = "family_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Family.Id())}, {.Field = "combination_key", .OperatorCode = ST_EQ, .Value = Key}}.WithArchived().Limit(1));
	}

	FRecordset MakeCombination(const FRecordset& Family, const std::vector<st_id>& Values)
	{
		if (Base::SearchCount(Family.Browse({}), FDomain{{.Field = "family_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Family.Id())}}.WithArchived()) >= Variants::MostCombinations) // untested: two thousand products would keep a test busy for minutes
		{
			throw FUserError(FLocText::Format(LOCTEXT("ManyCombinations", "\"{0}\" has {1} products already, which is the most one product can be made into."), Family.Get("name").AsStr(), Variants::MostCombinations));
		}
		const std::string Key = KeyOf(Values);
		const double Price = Variants::PriceWith(Family, Variants::LinesOf(Family), Values);
		FVals Vals = Family.Env().Vals({{"family_id", FValue::Ref(Family.Id())}, {"combination_value_ids", FValue::Ids(Values)}, {"combination_key", Key}, {"list_price", Price}, {"active", true}});
		Variants::TakeFromFamily(Family, Vals);
		const Variants::FKeepingChoices Keeping;
		return Base::Create(Family.Browse({}), Vals);
	}

	// One attribute with its values, as an app that shows them reads it.
	FDocument WrittenAttribute(const Variants::FQuestion& Question, const std::vector<Variants::FJudged>& Judged, st_id Chosen)
	{
		FDocument Values = FDocument::array();
		for (size_t Option = 0; Option < Judged.size(); ++Option)
		{
			const Variants::FOption& One = Question.Options[Option];
			if (Judged[Option].bThere)
			{
				Values.push_back({{"id", One.Id}, {"name", One.Name}, {"color", One.Color}, {"color2", One.SecondColor}, {"extra", One.Extra}, {"possible", Judged[Option].bPossible}, {"why", Judged[Option].Why}});
			}
		}
		return {{"id", Question.Id}, {"name", Question.Name}, {"shown", Question.Shown}, {"chosen", Chosen}, {"values", std::move(Values)}};
	}
} // namespace

namespace Variants
{
	FRecordset LinesOf(const FRecordset& Family)
	{
		return Base::Search(Family.Env()["product.family.value"], FDomain{{.Field = "family_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Family.Id())}}.WithArchived());
	}

	FRecordset CombinationsOf(const FRecordset& Family)
	{
		return Base::Search(Family.Browse({}), FDomain{{.Field = "family_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Family.Id())}}.WithArchived());
	}

	FChoosing ChoosingOf(const FRecordset& Lines)
	{
		std::vector<FQuestion> Questions;
		std::vector<std::pair<st_id, st_id>> Apart;
		for (const FRecordset&& Line : Lines) // those of one attribute stand together, by the model's order
		{
			const FRecordset Value = Line.Related("value_id"), Attribute = Line.Related("attribute_id");
			if (Questions.empty() || Questions.back().Id != Attribute.Id())
			{
				Questions.push_back({Attribute.Id(), std::string(Attribute.Get("name").AsStr()), std::string(Attribute.Get("display_type").AsStr()), {}});
			}
			FOption Option;
			Option.Id = Value.Id();
			Option.Name = Value.Get("name").AsStr();
			Option.Color = Value.Get("html_color").AsStr();
			Option.SecondColor = Value.Get("html_color2").AsStr();
			Option.Extra = Line.Get("price_extra").AsFloat();
			Option.bOffered = Line.Get("active").AsBool();
			Questions.back().Options.push_back(std::move(Option));
			for (const st_id Excluded : Line.Related("excluded_value_ids").Ids())
			{
				Apart.emplace_back(Value.Id(), Excluded);
			}
		}
		FChoosing Out(std::move(Questions), Apart);
		return Out;
	}

	FChoosing OfferedOf(const FRecordset& Family)
	{
		FChoosing Choosing = ChoosingOf(LinesOf(Family));
		for (const FRecordset&& Archived : Base::Search(Family.Browse({}), FDomain{{.Field = "family_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Family.Id())}, {.Field = "active", .OperatorCode = ST_EQ, .Value = false}}))
		{
			Choosing.Bar(Archived.Related("combination_value_ids").Ids());
		}
		return Choosing;
	}

	double PriceWith(const FRecordset& Family, const FRecordset& Lines, const std::vector<st_id>& Values)
	{
		double Price = Family.Get("list_price").AsFloat();
		for (const FRecordset&& Line : Lines)
		{
			Price += std::ranges::find(Values, Line.Related("value_id").Id()) != Values.end() ? Line.Get("price_extra").AsFloat() : 0;
		}
		return RoundDigits(Price, 6); // both are amounts of money already; this takes off what adding decimals leaves behind
	}

	void WritePrices(const FRecordset& Family, const FRecordset& Lines)
	{
		std::map<double, std::vector<st_id>> Changed; // by the new price: a changed extra gives many the same one
		// speed: each combination adds up its values by itself; the database could, for a family with very many
		for (const FRecordset&& Combination : CombinationsOf(Family))
		{
			const double Price = PriceWith(Family, Lines, Combination.Related("combination_value_ids").Ids());
			if (Detail::ValueOrder(Combination.Get("list_price").Raw, FValue(Price).Raw) != 0) // untested (always so): the same price written again changes nothing
			{
				Changed[Price].push_back(Combination.Id());
			}
		}
		const FKeepingChoices Keeping;
		for (const auto& [Price, Combinations] : Changed)
		{
			Base::Write(Family.Browse(Combinations), Family.Env().Vals({{"list_price", Price}}));
		}
	}

	bool GivesFollowed(const FVals& Vals)
	{
		return Vals.Has("list_price") || std::ranges::any_of(Followed, [&](std::string_view Field)
		{ return Vals.Has(Field); });
	}

	void TakeFromFamily(const FRecordset& Family, FVals& Vals)
	{
		for (const std::string_view Field : Followed)
		{
			Vals.Set(Field, ValueOf(Family, Field));
		}
		for (const std::string_view Field : StartsWith)
		{
			Vals.Set(Field, ValueOf(Family, Field));
		}
	}

	void FollowFamilies(const FEnv& UserEnv, const FRecordset& Families, const FVals& Vals)
	{
		for (const FRecordset&& Family : Families)
		{
			const FRecordset Combinations = CombinationsOf(Family);
			FVals Same = UserEnv.Vals();
			for (const std::string_view Field : Followed)
			{
				if (Vals.Has(Field))
				{
					// Of a list, those the user sees: the others are linked to both already.
					Same.Set(Field, ValueOf(IsList(Field) ? UserEnv[Family.Model()].Browse({Family.Id()}) : Family, Field));
				}
			}
			if (Same.Num() > 0 && !Combinations.IsEmpty()) // untested: nothing written to nobody changes nothing
			{
				const FKeepingChoices Keeping;
				Base::Write(UserEnv[Family.Model()].Browse(Combinations.Ids()), Same);
			}
			if (Vals.Has("list_price")) // untested (always so): prices that are right are not written again
			{
				WritePrices(Family, LinesOf(Family));
			}
		}
	}

	void RequireAsFamily(const FRecordset& Products, const FVals& Vals)
	{
		if (FKeepingChoices::IsOn())
		{
			return;
		}
		for (const FRecordset&& Product : Products)
		{
			const FRecordset Family = Product.Related("family_id");
			if (Family.IsEmpty())
			{
				continue;
			}
			const bool bSame = std::ranges::all_of(Followed, [&](std::string_view Field)
			{ return !Vals.Has(Field) || IsSame(Product, Family, Field); });
			if (!bSame)
			{
				throw FUserError(FLocText::Format(LOCTEXT("SetOnFamily", "This is the same for every \"{0}\". Change it on the product with the choices, and this one follows."), Family.Get("name").AsStr()));
			}
			if (Vals.Has("list_price") && std::abs(Product.Get("list_price").AsFloat() - PriceWith(Family, LinesOf(Family), Product.Related("combination_value_ids").Ids())) > 1e-6)
			{
				throw FUserError(FLocText::Format(LOCTEXT("PriceOfFamily", "This price is that of \"{0}\" and what its values cost more. Change it there."), Family.Get("name").AsStr()));
			}
		}
	}
} // namespace Variants

std::string_view FVariantProduct::ChoicesFor_Implementation(FRecordset Chosen, FRecordset OnlyThese, bool bOnlyThese)
{
	EnsureOne();
	CheckAccess(EPerm::Read);
	const FRecordset Product = Sudo(); // access: whether the user may see the product was asked just above; its values are a part of it
	Variants::FChoosing Choosing = Variants::OfferedOf(Product);
	if (bOnlyThese)
	{
		std::vector<std::vector<st_id>> Allowed;
		for (const FRecordset&& One : OnlyThese.Sudo())
		{
			if (One.Related("family_id").Id() == Id())
			{
				Allowed.push_back(One.Related("combination_value_ids").Ids());
			}
		}
		Choosing.AllowOnly(Allowed);
	}
	const Variants::FChoices Choices = Choosing.Choose(Chosen.Ids());
	const std::vector<Variants::FQuestion>& Questions = Choosing.Questions();
	FDocument Attributes = FDocument::array();
	std::vector<st_id> Values;
	for (const Variants::FPlace& Place : Choices.Chosen)
	{
		Values.push_back(Choosing.At(Place).Id);
		Attributes.push_back(WrittenAttribute(Questions[Place.Question], Choices.Judged[Place.Question], Values.back()));
	}
	const bool bComplete = Values.size() == Questions.size();
	const FRecordset Made = Questions.empty() ? Product : CombinationWith(Product, Values);
	return Env().Hold(FDocument{{"attributes", std::move(Attributes)}, {"chosen", Values}, {"complete", bComplete}, {"changes", Choices.Changes}, {"price", Variants::PriceWith(Product, Variants::LinesOf(Product), Values)}, {"product", Made.IsEmpty() ? FDocument() : FDocument(Made.Id())}}.dump(-1, ' ', false, FDocument::error_handler_t::replace));
}

FRecordset FVariantProduct::CombinationOf_Implementation(FRecordset Values)
{
	EnsureOne();
	CheckAccess(EPerm::Read);
	const std::vector<st_id> Chosen = Values.Ids();
	// access: whether the user may see the product was asked just above. The product of a combination is made by the system on
	// first use, as the design says: it holds nothing the family and its values do not say.
	// review: whoever may read a family can have its combinations made through an app that calls this, 2000 at the most
	const FRecordset Family = Sudo();
	const auto Find = [&]
	{
		Variants::OfferedOf(Family).RequireWhole(Chosen);
		return Family.Get("is_family").AsBool() ? CombinationWith(Family, Chosen) : Family;
	};
	FRecordset Found = Find();
	if (Found.IsEmpty())
	{
		// Whoever makes the same one, or changes the family, is waited for; then everything is looked at again.
		Variants::HoldFamily(Family);
		Family.LockForChange();
		Variants::LinesOf(Family).LockForChange();
		Found = Find();
	}
	return Browse({Found.IsEmpty() ? MakeCombination(Family, Chosen).Id() : Found.Id()});
}

#undef LOCTEXT_NAMESPACE
