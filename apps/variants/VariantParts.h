// What the files of the Variants app share and nobody else uses: the families and their combinations as the system sees them,
// and the two marks that say the app itself is at work.
#pragma once

#include "Choosing.h"
#include "Variants.h"

#include <string_view>
#include <vector>

namespace Variants
{
	inline constexpr int64_t MostCombinations = 2000; // products made of one family
	inline constexpr size_t MostPictures = 40;        // of one product

	// While one lives, the app itself writes what makes a product a family or a combination. Nobody else may: the fields are
	// refused from everywhere else, and a combination's price and name are its family's. Only C++ sets it; no request can.
	class FKeepingChoices
	{
	public:
		FKeepingChoices();
		~FKeepingChoices();
		FKeepingChoices(const FKeepingChoices&) = delete;
		FKeepingChoices& operator=(const FKeepingChoices&) = delete;
		static bool IsOn();
	};

	// While one lives, the products whose values or pictures change are gathered in place of being settled one value at a
	// time: a form saves many lines together, and what stands between two of them need not make sense.
	class FGatheringChanged
	{
	public:
		FGatheringChanged();
		~FGatheringChanged();
		FGatheringChanged(const FGatheringChanged&) = delete;
		FGatheringChanged& operator=(const FGatheringChanged&) = delete;
		const std::vector<st_id>& Changed() const
		{
			return Products;
		}
		// Tells the innermost of them; false when there is none.
		static bool Tell(const std::vector<st_id>& More);

	private:
		std::vector<st_id> Products{};
		FGatheringChanged* Outer;
	};

	// Brings products in line with their values and pictures after these changed: whether each is a family, that its choices
	// can be used, and the prices of its combinations. Settles them later when they are being gathered. Given as the system,
	// by whoever asked the user's right to change them. Those that are gone are passed over.
	void SettleProducts(const Strata::FRecordset& Products);

	// Runs a step that may change values and pictures of several products, and settles those once, all in one step.
	template <class F>
	void SettleAfter(const Strata::FEnv& Where, F&& Step)
	{
		Where.Atomic([&]
		{
			std::vector<st_id> Products;
			{
				FGatheringChanged Gathering;
				Step();
				Products = Gathering.Changed();
			}
			// access: what is settled follows from what the step wrote, and the step asked the user's right to that
			SettleProducts(Where.Sudo()["product.product"].Browse(Products));
		});
	}

	// Refuses unless the user may change the products of these values or pictures, and keeps those to this work: whoever makes
	// a combination of one meanwhile, or changes its values, waits. Gives them as the system.
	Strata::FRecordset HoldProductsOf(const Strata::FRecordset& Parts, std::string_view Link);
	void HoldFamily(const Strata::FRecordset& Family);

	// ---- a family as the system sees it ----

	Strata::FRecordset LinesOf(const Strata::FRecordset& Family);        // its values, those not offered too, in order
	Strata::FRecordset CombinationsOf(const Strata::FRecordset& Family); // every one there is, archived ones too
	FChoosing ChoosingOf(const Strata::FRecordset& Lines);
	FChoosing OfferedOf(const Strata::FRecordset& Family); // without the combinations that were archived
	// The family's price with what these values cost more. The one place where the two are added.
	double PriceWith(const Strata::FRecordset& Family, const Strata::FRecordset& Lines, const std::vector<st_id>& Values);
	// Gives each combination its price again where it is another one now.
	void WritePrices(const Strata::FRecordset& Family, const Strata::FRecordset& Lines);

	// ---- what a combination takes from its family ----

	// Whether the values change something the combinations of a family take from it.
	bool GivesFollowed(const Strata::FVals& Vals);
	// Puts what a family gives its combinations into the values of a new one.
	void TakeFromFamily(const Strata::FRecordset& Family, Strata::FVals& Vals);
	// Writes to every combination of these families what was just written to the families, with the user's own rights.
	void FollowFamilies(const Strata::FEnv& UserEnv, const Strata::FRecordset& Families, const Strata::FVals& Vals);
	// Refuses a combination that no longer has what its family gives it, after these values were written to it.
	void RequireAsFamily(const Strata::FRecordset& Products, const Strata::FVals& Vals);

	// Refuses a product that has choices, in words that say what to do instead.
	void RefuseFamily(const Strata::FRecordset& Product);
	// Refuses records of stock, and what is said of one product's goods, when the product has choices.
	void RefuseFamilies(const Strata::FRecordset& Records);
	// For the app's end: every combination gets a name of its own, and the families are put away (Variants.cpp).
	void LeaveNames(const Strata::FEnv& Env);
} // namespace Variants
