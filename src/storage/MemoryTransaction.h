// What a transaction on a store kept in memory needs: how to take its changes back, and the rows it keeps to itself.
#pragma once

#include "storage/MemoryTables.h"

#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	// While a transaction is open, how to take back each change, oldest first.
	class FMemoryUndo
	{
	public:
		void Begin() noexcept
		{
			bOpen = true;
		}
		// The changes stay, or were taken back already: nothing is remembered any more.
		void End() noexcept
		{
			Steps.clear();
			Savepoints.clear();
			bOpen = false;
		}
		[[nodiscard]] bool IsOpen() const noexcept
		{
			return bOpen;
		}
		// Outside a transaction a change is there to stay.
		template <class F>
		void RememberHowToUndo(F&& TakeBack)
		{
			if (bOpen)
			{
				Steps.emplace_back(std::forward<F>(TakeBack));
			}
		}
		void TakeBackAll(FMemoryTables& Tables)
		{
			TakeBackStepsAfter(0, Tables);
		}
		void Savepoint(const std::string& Name)
		{
			Savepoints.emplace_back(Name, Steps.size());
		}
		// Takes back what came after the savepoint, which itself stays, like in SQL.
		void TakeBackTo(const std::string& Name, FMemoryTables& Tables);
		// Forgets the savepoint, and those set after it.
		void Release(const std::string& Name);

	private:
		// Takes back every step but the first `KeptSteps`, the newest first.
		void TakeBackStepsAfter(size_t KeptSteps, FMemoryTables& Tables);
		// The place of the newest savepoint of that name; how many there are when there is none.
		[[nodiscard]] size_t FindSavepoint(const std::string& Name) const;

		bool bOpen = false;
		std::vector<std::function<void(FMemoryTables&)>> Steps{};
		std::vector<std::pair<std::string, size_t>> Savepoints{}; // name -> length of `Steps` when it was set
	};

	// The rows kept by transactions, each by one of them. Whoever calls holds the store's lock.
	class FMemoryRowLocks
	{
	public:
		FMemoryRowLocks() = default;
		~FMemoryRowLocks() = default;
		FMemoryRowLocks(const FMemoryRowLocks&) = delete;
		FMemoryRowLocks& operator=(const FMemoryRowLocks&) = delete;
		FMemoryRowLocks(FMemoryRowLocks&&) = delete;
		FMemoryRowLocks& operator=(FMemoryRowLocks&&) = delete;

		// Whether a row is this owner's now, and since when.
		enum class EKept : uint8_t
		{
			ByOthers, // not taken: somebody else keeps it
			Before,   // this owner kept it already
			Now,      // taken just now
		};
		// Waits until nobody else keeps the row, the store's lock being let go of meanwhile. Throws when that one waits for a
		// row of this owner's, as PostgreSQL does: neither would ever end.
		EKept Take(std::unique_lock<std::mutex>& StoreLock, const std::string& Table, st_id Id, const IStore* Owner);
		// Keeps the row for this owner when nobody else keeps it, without waiting.
		EKept TakeIfFree(const std::string& Table, st_id Id, const IStore* Owner);
		void LetGo(const IStore* Owner);
		// Lets go of one row this owner took: what took it was taken back to a savepoint set before (418).
		void LetGoOfOne(const std::string& Table, st_id Id);

	private:
		bool WouldWaitForever(const IStore* Holder, const IStore* Owner) const;

		std::map<std::pair<std::string, st_id>, const IStore*> Owners{};
		std::map<const IStore*, std::pair<std::string, st_id>> Waiting{}; // who waits now, and for which row
		std::condition_variable Released{};
	};

} // namespace Strata::Core
