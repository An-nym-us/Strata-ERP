// The values that a write or create in progress gives computed fields which a person may overwrite (FField::bOverwritable):
// while it goes on, nothing else it changes has them worked out again. What changes afterwards does.
#pragma once

#include "records/OutdatedValues.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

namespace Strata::Core
{

	struct FModelClass;

	// A value that was written to records and is being carried over by the field's inverse method. What would put it out of date
	// meanwhile, such as a row the method keeps it in, waits until the method is done: the records after the first still need it.
	class FCarriedValue
	{
	public:
		// `InAside`: how many columns of the field the context has put aside (FCache::TimesAside), as the values are in the one in use.
		FCarriedValue(FCarriedValue*& InInnermost, const FModelClass* InModel, uint32_t InSlot, size_t InAside) noexcept
			: Innermost(InInnermost), Around(InInnermost), Model(InModel), Slot(InSlot), Aside(InAside)
		{
			Innermost = this;
		}
		~FCarriedValue()
		{
			Innermost = Around;
		}
		FCarriedValue(const FCarriedValue&) = delete;
		FCarriedValue(FCarriedValue&&) = delete;
		FCarriedValue& operator=(const FCarriedValue&) = delete;
		FCarriedValue& operator=(FCarriedValue&&) = delete;

		// Which column of the field is held by this or by one around it, where it is noted that it is to be read anew.
		static std::optional<size_t> PutOff(FCarriedValue* Newest, const FModelClass* Model, uint32_t Slot) noexcept
		{
			for (FCarriedValue* One = Newest; One != nullptr; One = One->Around)
			{
				if (One->Model == Model && One->Slot == Slot)
				{
					One->bOutdated = true;
					return One->Aside;
				}
			}
			return std::nullopt;
		}
		[[nodiscard]] bool IsOutdated() const noexcept
		{
			return bOutdated;
		}

	private:
		FCarriedValue*& Innermost;
		FCarriedValue* Around;
		const FModelClass* Model;
		uint32_t Slot;
		size_t Aside;
		bool bOutdated = false;
	};

	class FGivenValues
	{
	public:
		// The records whose value of this field was given; null when none was.
		[[nodiscard]] const std::set<st_id>* Find(uint32_t Model, uint32_t Slot) const
		{
			const auto Field = Given.find({Model, Slot});
			return Field == Given.end() ? nullptr : &Field->second;
		}

		// One write or create, for as long as it lives.
		class FGiving
		{
		public:
			FGiving(FGivenValues& Of, FOutdatedValues& InOutdated) noexcept
				: Values(Of), Outdated(InOutdated)
			{
			}
			~FGiving();
			// These records were given a value: it does not wait to be worked out any more, and is not while this lives.
			void Protect(uint32_t Model, uint32_t Slot, const std::vector<st_id>& Ids);
			FGiving(const FGiving&) = delete;
			FGiving(FGiving&&) = delete;
			FGiving& operator=(const FGiving&) = delete;
			FGiving& operator=(FGiving&&) = delete;

		private:
			FGivenValues& Values;
			FOutdatedValues& Outdated;
			std::vector<std::tuple<uint32_t, uint32_t, st_id>> Mine{}; // model, slot and record: not those a write around this one gave
		};

	private:
		std::map<std::pair<uint32_t, uint32_t>, std::set<st_id>> Given{}; // (model index, field slot): the records
	};

} // namespace Strata::Core
