// The compute methods that are running in an environment, one called in the middle of another, with what each has set, and
// what may not be read while they run.
#pragma once

#include <Strata/Abi.h>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <ranges>
#include <utility>
#include <vector>

namespace Strata::Core
{

	struct FCache;
	struct FModelClass;

	class FRunningMethods
	{
	public:
		using FAssigned = std::map<uint32_t, std::vector<st_id>>; // field slot -> records it has set
		struct FRun
		{
			const FModelClass* ModelClass = nullptr;
			uint32_t Method = 0, Slot = 0; // none (0) for a related field, which no method works out; the field it was called for
			size_t AsideBefore = 0;        // the columns its model's cache had put aside when it began (FCache::HowManyAside)
			FAssigned Assigned{};
		};

		void Begin(const FModelClass* ModelClass, uint32_t Method, uint32_t Slot, size_t AsideBefore)
		{
			Running.emplace_back(ModelClass, Method, Slot, AsideBefore);
		}
		// The innermost one is done. Gives what it has set.
		FAssigned End()
		{
			FAssigned Assigned = std::move(Running.back().Assigned);
			Running.pop_back();
			return Assigned;
		}
		FRun& Innermost() noexcept
		{
			return Running.back();
		}
		[[nodiscard]] const FRun& Innermost() const noexcept
		{
			return Running.back();
		}
		// Whether a value is being worked out right now: until its method has set it, it reads as empty.
		[[nodiscard]] bool IsAny() const noexcept
		{
			return !Running.empty();
		}
		// The innermost one that works this field out, with the compute method `Method`; null when none does.
		FRun* Find(const FModelClass* ModelClass, uint32_t Slot, uint32_t Method) noexcept
		{
			for (auto& Run : std::views::reverse(Running))
			{
				if (Run.ModelClass == ModelClass && (Run.Slot == Slot || ((Run.Method != 0) && Run.Method == Method)))
				{
					return &Run;
				}
			}
			return nullptr;
		}

		// By cache, a mark for each field that the running method reads without saying so (FModelClass::Undeclared).
		using FMarks = std::vector<std::pair<FCache*, const uint8_t*>>;
		// From now on an app is refused these fields and no others. Gives the ones refused until now.
		FMarks Refuse(FMarks Marks) noexcept;

	private:
		std::deque<FRun> Running{}; // the innermost last; each stays where it is as others come
		FMarks Refused{};           // the caches whose `undeclared` is set, and to what
	};

} // namespace Strata::Core
