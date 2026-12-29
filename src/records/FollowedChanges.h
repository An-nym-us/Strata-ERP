// What changed in a transaction on the fields whose changes a method is to be told of (AfterChange), and what it was before.
#pragma once

#include "basics/Values.h"

#include <cstdint>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace Strata::Core
{

	class FFollowedChanges
	{
	public:
		// The values before, by (model index, field slot) and record.
		using FBefore = std::map<std::pair<uint32_t, uint32_t>, std::map<st_id, FVal>>;

		// A record's value is about to change. Only the first one of a transaction's is kept: what it was before any of it.
		void Note(uint32_t Model, uint32_t Slot, st_id Id, FVal Before)
		{
			Waiting[{Model, Slot}].emplace(Id, std::move(Before));
			ToldOf.erase({Model, Id}); // changed once more: every method that follows it hears of it again
		}
		// This transaction made the record.
		void NoteMade(uint32_t Model, st_id Id)
		{
			Made.insert({Model, Id});
		}
		[[nodiscard]] bool IsMade(uint32_t Model, st_id Id) const
		{
			return Made.contains({Model, Id});
		}
		// Whether there are changes nobody was told of yet.
		[[nodiscard]] bool IsWaiting() const noexcept
		{
			return !Waiting.empty();
		}
		FBefore Take()
		{
			return std::exchange(Waiting, {});
		}
		// Telling of these failed: they wait again. Where a record changed once more meanwhile, what it was before all of it stays.
		void PutBack(FBefore Taken)
		{
			for (auto& [Field, Records] : Waiting)
			{
				Taken[Field].merge(Records);
			}
			Waiting = std::move(Taken);
		}
		// The changes were taken back: nobody is told of them.
		void Forget() noexcept
		{
			Waiting.clear();
		}
		// The method at `Watch` of the model's AfterChanges was told of these records. Should another method then refuse, and
		// the changes wait again, it is not told of them once more unless they change again (317).
		// `bTold` false: it was not told after all.
		void NoteTold(uint32_t Model, uint32_t Watch, const std::vector<st_id>& Ids, bool bTold)
		{
			for (const st_id Id : Ids)
			{
				if (bTold)
				{
					ToldOf[{Model, Id}].insert(Watch);
				}
				else if (const auto Found = ToldOf.find({Model, Id}); Found != ToldOf.end())
				{
					Found->second.erase(Watch);
				}
			}
		}
		[[nodiscard]] bool WasTold(uint32_t Model, uint32_t Watch, st_id Id) const
		{
			const auto Found = ToldOf.find({Model, Id});
			return Found != ToldOf.end() && Found->second.contains(Watch);
		}
		// Every method was told of everything: what each was told of is of no more use. Only memory is freed: what is told
		// of next was noted since, and noting a record forgets whom it was told to.
		void ForgetTold() noexcept
		{
			ToldOf.clear();
		}
		// These records are gone: nobody is told of what changed on them.
		void ForgetRecords(uint32_t Model, const std::vector<st_id>& Ids);
		// The transaction is over: what it made is like any other record.
		void ForgetMade() noexcept
		{
			Made.clear();
		}
		// Whether a method is being told of changes now, so that it may ask what was before.
		[[nodiscard]] bool IsTelling() const noexcept
		{
			return Told != nullptr;
		}
		// What the value was before the changes being told of; null when it did not change, or nobody follows it.
		[[nodiscard]] const FVal* Before(uint32_t Model, uint32_t Slot, st_id Id) const;

		// One round of telling, for as long as it lives. What the methods change in turn is told of in a round inside it.
		class FTelling
		{
		public:
			explicit FTelling(FFollowedChanges& Of) noexcept
				: Changes(Of), Earlier(Of.Told)
			{
				++Changes.Depth;
			}
			~FTelling()
			{
				Changes.Told = Earlier;
				--Changes.Depth;
			}
			FTelling(const FTelling&) = delete;
			FTelling(FTelling&&) = delete;
			FTelling& operator=(const FTelling&) = delete;
			FTelling& operator=(FTelling&&) = delete;
			// What the methods called from now on are told of.
			void Tell(const FBefore& What) noexcept
			{
				Changes.Told = &What;
			}
			// Whether the methods go on changing what they are told of, without end.
			[[nodiscard]] bool IsEndless() const noexcept
			{
				constexpr int DeepestTelling = 50;
				return Changes.Depth > DeepestTelling; // untested (> as >=): one round more or less, of so many
			}

		private:
			FFollowedChanges& Changes;
			const FBefore* Earlier;
		};

	private:
		FBefore Waiting{};
		std::set<std::pair<uint32_t, st_id>> Made{}; // (model index, id), of models whose changes are followed
		const FBefore* Told = nullptr;
		int Depth = 0;
		// (model index, id): the methods told of it, by place. One told before another refused is not told again until the record
		// changes again (317).
		std::map<std::pair<uint32_t, st_id>, std::set<uint32_t>> ToldOf{};
	};

} // namespace Strata::Core
