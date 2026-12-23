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
		void Begin()
		{
			bOpen = true;
		}
		// The changes stay, or were taken back already: nothing is remembered any more.
		void End()
		{
			Steps.clear();
			Savepoints.clear();
			bOpen = false;
		}
		bool IsOpen() const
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
		size_t FindSavepoint(const std::string& Name) const;

		bool bOpen = false;
		std::vector<std::function<void(FMemoryTables&)>> Steps;
		std::vector<std::pair<std::string, size_t>> Savepoints; // name -> length of `Steps` when it was set
	};

	// The rows kept by transactions, each by one of them. Whoever calls holds the store's lock.
	class FMemoryRowLocks
	{
	public:
		// Waits until nobody else keeps the row, the store's lock being let go of meanwhile. Throws when that one waits for a
		// row of this owner's, as PostgreSQL does: neither would ever end.
		void Take(std::unique_lock<std::mutex>& StoreLock, const std::string& Table, st_id Id, const IStore* Owner);
		// Keeps the row for this owner when nobody else keeps it; false, without waiting, when somebody does.
		bool TakeIfFree(const std::string& Table, st_id Id, const IStore* Owner);
		void LetGo(const IStore* Owner);

	private:
		bool WouldWaitForever(const IStore* Holder, const IStore* Owner) const;

		std::map<std::pair<std::string, st_id>, const IStore*> Owners;
		std::map<const IStore*, const IStore*> Waiting; // who waits now, and for whom
		std::condition_variable Released;
	};

} // namespace Strata::Core
