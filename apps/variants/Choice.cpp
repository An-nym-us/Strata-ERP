// The window that asks for a combination, one choice after the other, and ends at its product (product.choice).
#include "VariantParts.h"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#define LOCTEXT_NAMESPACE "Variants"

using namespace Strata;

namespace
{
	// Only who may make products themselves has one made here: Inventory's administrators.
	void RequireMayMakeProducts(const FEnv& Where)
	{
		Where["product.product"].Browse({}).CheckAccess(EPerm::Create);
	}

	FVals OpenProduct(const FRecordset& Product)
	{
		return Product.Env().Vals({{"type", "ir.actions.act_window"}, {"res_model", "product.product"}, {"view_mode", "form"}, {"res_id", Product.Id()}});
	}

	// The values wanted that still answer the first questions, in the order the product asks for them now: a window keeps which they
	// are, not their order, and others may change the choices while it is open.
	std::vector<st_id> StillHolding(const Variants::FChoosing& Choosing, const Variants::FChoices& Choices, const std::vector<st_id>& Wanted)
	{
		std::vector<st_id> Out;
		for (const Variants::FPlace& Place : Choices.Chosen)
		{
			const st_id Value = Choosing.At(Place).Id;
			if (std::ranges::find(Wanted, Value) == Wanted.end())
			{
				break;
			}
			Out.push_back(Value);
		}
		return Out;
	}

	void AddLine(std::string& Words, std::string_view Line)
	{
		Words.append(Words.empty() ? "" : "\n").append(Line);
	}

	// What is said where not all that was chosen still holds, with the names of the values nobody can have any more.
	std::string WhatChanged(const FRecordset& Wanted, const Variants::FChoosing& Choosing, const Variants::FChoices& Choices)
	{
		std::string Words = LOCTEXT("ChoicesChanged", "What can be chosen has changed meanwhile. Go on from here.").ToString();
		for (const FRecordset&& Value : Wanted)
		{
			const std::optional<Variants::FPlace> Place = Choosing.PlaceOf(Value.Id());
			if (!Place || !Choices.Judged[Place->Question][Place->Option].bThere)
			{
				AddLine(Words, FLocText::Format(LOCTEXT("ValueGone", "{0}: not offered any more"), Value.Get("name").AsStr()));
			}
		}
		return Words;
	}

	// The window with the question that comes after these values. `Words`: what is said in it before what is not possible.
	FVals AskAfter(const FRecordset& Family, const Variants::FChoosing& Choosing, const Variants::FChoices& Choices, const std::vector<st_id>& Chosen, std::string Words)
	{
		const FEnv Where = Family.Env();
		const Variants::FQuestion& Asked = Choosing.Questions()[Chosen.size()];
		const std::vector<Variants::FJudged>& Judged = Choices.Judged[Chosen.size()];
		std::vector<st_id> Possible;
		for (size_t Option = 0; Option < Judged.size(); ++Option)
		{
			if (Judged[Option].bPossible)
			{
				Possible.push_back(Asked.Options[Option].Id);
			}
			else if (Judged[Option].bThere)
			{
				AddLine(Words, Asked.Options[Option].Name + ": " + Judged[Option].Why);
			}
		}
		const st_id First = Choosing.At(Choices.Chosen[Chosen.size()]).Id;
		const FRecordset Window = Base::Create(Where["product.choice"], Where.Vals({{"family_id", FValue::Ref(Family.Id())}, {"chosen_ids", FValue::Ids(Chosen)}, {"possible_ids", FValue::Ids(Possible)}, {"value_id", FValue::Ref(First)}, {"words", Words}}));
		return Where.Vals({{"type", "ir.actions.act_window"}, {"name", FLocText::Format(LOCTEXT("ChooseTitle", "Choose: {0}"), Asked.Name)}, {"res_model", "product.choice"}, {"view_mode", "form"}, {"target", "new"}, {"res_id", Window.Id()}});
	}

	// A window with the next question about a product once these values are chosen; its product when nothing is left to ask. Where some of
	// them do not hold any more it goes back to the first question that lost its answer and says why.
	FVals AskNext(const FRecordset& Family, const std::vector<st_id>& Values)
	{
		const FEnv Where = Family.Env();
		Family.CheckAccess(EPerm::Read);
		const Variants::FChoosing Choosing = Variants::OfferedOf(Family.Sudo()); // access: the user may see the product, and its choices with it
		const size_t Questions = Choosing.Questions().size();
		const Variants::FChoices Choices = Choosing.Choose(Values);
		if (Choices.Chosen.size() < Questions)
		{
			throw FUserError(LOCTEXT("NothingToChoose", "Every combination of this product is archived, so there is nothing to choose."));
		}
		std::vector<st_id> Chosen = StillHolding(Choosing, Choices, Values);
		const bool bChanged = Chosen.size() < Values.size();
		if (Chosen.size() == Questions && bChanged && !Chosen.empty())
		{
			Chosen.pop_back(); // nobody gets another product than they chose without being asked
		}
		if (Chosen.size() == Questions)
		{
			return OpenProduct(Family.Call(Variants::CombinationOf, Where["product.attribute.value"].Browse(Chosen)));
		}
		return AskAfter(Family, Choosing, Choices, Chosen, bChanged ? WhatChanged(Where["product.attribute.value"].Browse(Values), Choosing, Choices) : "");
	}
} // namespace

FVals FVariantProduct::OpenFamily_Implementation()
{
	EnsureOne();
	const FRecordset Family = Related("family_id");
	return OpenProduct(Family.IsEmpty() ? *this : Family);
}

FVals FVariantProduct::ChooseCombination_Implementation()
{
	EnsureOne();
	RequireMayMakeProducts(Env());
	return AskNext(*this, {});
}

FVals FProductChoice::Next_Implementation()
{
	EnsureOne();
	CheckAccess(EPerm::Write); // one's own window alone
	RequireMayMakeProducts(Env());
	const st_id Value = Related("value_id").Id();
	if (!Value)
	{
		throw FUserError(LOCTEXT("ChooseFirst", "Choose one first."));
	}
	std::vector<st_id> Chosen = Related("chosen_ids").Ids();
	Chosen.push_back(Value);
	return AskNext(Related("family_id"), Chosen);
}

#undef LOCTEXT_NAMESPACE
