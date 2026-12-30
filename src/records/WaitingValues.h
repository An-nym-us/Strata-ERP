// Values on their way to storage: what compute methods worked out, and what was written to one record at a time. They wait
// here so that a batch of them goes out as one statement (WriteComputed).
#pragma once

#include "basics/Values.h"

#include <cstdint>
#include <map>
#include <utility>
#include <vector>

namespace Strata::Core
{

	class FWaitingValues
	{
	public:
		using FByRecord = std::map<st_id, FVal>;
		using FByField = std::map<std::pair<uint32_t, uint32_t>, FByRecord>; // (model index, field slot)

		void Add(uint32_t Model, uint32_t Slot, st_id Id, FVal Value)
		{
			Waiting.push_back(FWaiting{.Model = Model, .Slot = Slot, .Id = Id, .Value = std::move(Value)});
		}
		[[nodiscard]] bool IsEmpty() const noexcept
		{
			return Waiting.empty();
		}
		// There are enough for a batch: more of them only take memory.
		[[nodiscard]] bool IsFull() const noexcept
		{
			return Waiting.size() >= 100000;
		}
		// Whoever takes them stores them. The last value set for a record wins.
		FByField Take()
		{
			FByField Taken;
			for (FWaiting& One : Waiting)
			{
				Taken[{One.Model, One.Slot}][One.Id] = std::move(One.Value);
			}
			Waiting.clear();
			return Taken;
		}
		// What they came from was taken back.
		void Forget() noexcept
		{
			Waiting.clear();
		}

	private:
		struct FWaiting
		{
			uint32_t Model, Slot;
			st_id Id;
			FVal Value;
		};
		std::vector<FWaiting> Waiting{}; // the newest last
	};

} // namespace Strata::Core
