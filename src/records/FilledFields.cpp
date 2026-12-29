// The order in which stored fields are worked out for whole tables: what others need first.
#include "records/FilledFields.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "models/Registry.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{
		const FField& FieldAt(const FRegistry& Registry, FFilledFields::FPlace Place)
		{
			return Registry.ModelAt(Place.first)->Fields.at(Place.second);
		}

		// Every field that depends on these, directly or through others.
		std::set<FFilledFields::FPlace> DependentsOf(const FRegistry& Registry, uint32_t Model, const std::set<uint32_t>& Slots)
		{
			std::set<FFilledFields::FPlace> Found;
			std::vector<FFilledFields::FPlace> Left;
			Left.reserve(Slots.size());
			for (const uint32_t Slot : Slots)
			{
				Left.emplace_back(Model, Slot);
			}
			while (!Left.empty())
			{
				const FFilledFields::FPlace From = Left.back();
				Left.pop_back();
				for (const FField::FTrigger& Trigger : FieldAt(Registry, From).Triggers)
				{
					if (const FFilledFields::FPlace To{Trigger.Target->Abi.index, Trigger.Slot}; Found.insert(To).second)
					{
						Left.push_back(To);
					}
				}
			}
			return Found;
		}
	} // namespace

	std::optional<FFilledFields::FByModel::value_type> FFilledFields::TakeNext(const FRegistry& Registry)
	{
		if (Waiting.empty())
		{
			return std::nullopt;
		}
		std::set<FPlace> Later;
		for (const auto& [Model, Slots] : Waiting)
		{
			for (const FPlace Field : DependentsOf(Registry, Model, Slots))
			{
				if (Field.first != Model)
				{
					Later.insert(Field);
				}
			}
		}
		const auto NeedsNone = [&Later](const auto& One)
		{ return std::ranges::none_of(One.second, [&](uint32_t Slot)
		  { return Later.contains({One.first, Slot}); }); };
		auto Next = std::ranges::find_if(Waiting, NeedsNone);
		if (Next == Waiting.end())
		{
			Next = Waiting.begin(); // they need each other: what comes out of date again is worked out as at any change
		}
		auto Taking = *Next;
		Waiting.erase(Next);
		for (const uint32_t Slot : Taking.second)
		{
			Taken.emplace(Taking.first, Slot);
		}
		return Taking;
	}

	bool FFilledFields::PutOff(const FRegistry& Registry, FPlace Field)
	{
		if (Taken.contains(Field))
		{
			return false;
		}
		if (FieldAt(Registry, Field).Stored())
		{
			Waiting[Field.first].insert(Field.second);
			return true;
		}
		const auto [Answer, bNew] = Known.try_emplace(Field, true); // kept nowhere itself: what depends on it in turn waits
		if (bNew)
		{
			bool bWaits = true;
			for (const FField::FTrigger& Trigger : FieldAt(Registry, Field).Triggers)
			{
				bWaits = PutOff(Registry, {Trigger.Target->Abi.index, Trigger.Slot}) && bWaits;
			}
			Answer->second = bWaits;
		}
		return Answer->second;
	}

} // namespace Strata::Core
