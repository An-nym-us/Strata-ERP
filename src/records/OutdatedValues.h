// The stored computed values that are out of date in a transaction, by field: each is worked out when it is read, before a
// search, and at the latest before the commit.
#pragma once

#include <Strata/Abi.h>

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace Strata::Core
{

	class FOutdatedValues
	{
	public:
		// A field, and the records whose value of it waits.
		struct FWaiting
		{
			uint32_t Model, Slot;
			std::vector<st_id> Ids;
		};

		// Gives those of the records that did not wait already.
		std::vector<st_id> Add(uint32_t Model, uint32_t Slot, const std::vector<st_id>& Ids);
		void Add(uint32_t Model, uint32_t Slot, st_id Id)
		{
			Number += static_cast<size_t>(Waiting[{Model, Slot}].insert(Id).second);
		}
		// These have a value again, or are gone.
		void Remove(uint32_t Model, uint32_t Slot, const std::vector<st_id>& Ids);
		void Remove(uint32_t Model, uint32_t Slot, st_id Id);
		// Whoever takes them works them out.
		std::vector<st_id> Take(uint32_t Model, uint32_t Slot);
		std::optional<FWaiting> TakeNext();
		// The records that wait for this field; null when none does.
		[[nodiscard]] const std::set<st_id>* Find(uint32_t Model, uint32_t Slot) const;
		[[nodiscard]] bool Has(uint32_t Model, uint32_t Slot, st_id Id) const
		{
			const std::set<st_id>* const Ids = Find(Model, Slot);
			return (Ids != nullptr) && Ids->contains(Id);
		}
		// Whether a value of one of the model's records waits.
		[[nodiscard]] bool IsOf(uint32_t Model) const
		{
			for (auto Field = Waiting.lower_bound({Model, 0U}); Field != Waiting.end() && Field->first.first == Model; ++Field)
			{
				if (!Field->second.empty())
				{
					return true;
				}
			}
			return false;
		}
		// What they were worked out from was taken back.
		void Forget() noexcept
		{
			Waiting.clear();
			Number = 0;
		}
		// What one record that waits for one field takes in memory, and what all of them take.
		static constexpr size_t BytesOfOne = 48;
		[[nodiscard]] size_t Bytes() const noexcept
		{
			return Number * BytesOfOne;
		}

	private:
		std::map<std::pair<uint32_t, uint32_t>, std::set<st_id>> Waiting{}; // (model index, field slot): the records
		size_t Number = 0;                                                  // of the records in all of them
	};

} // namespace Strata::Core
