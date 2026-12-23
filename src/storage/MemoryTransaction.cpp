// Savepoints, taking changes back, and waiting for a row (MemoryTransaction.h).
#include "storage/MemoryTransaction.h"

#include <chrono>

namespace Strata::Core
{

	void FMemoryUndo::TakeBackTo(const std::string& Name, FMemoryTables& Tables)
	{
		const size_t Found = FindSavepoint(Name);
		if (Found < Savepoints.size()) // untested (always so; < as <=): only a savepoint that was set is ever asked for
		{
			TakeBackStepsAfter(Savepoints[Found].second, Tables);
			Savepoints.resize(Found + 1);
		}
	}

	void FMemoryUndo::Release(const std::string& Name)
	{
		Savepoints.resize(FindSavepoint(Name));
	}

	void FMemoryUndo::TakeBackStepsAfter(size_t KeptSteps, FMemoryTables& Tables)
	{
		while (Steps.size() > KeptSteps)
		{
			Steps.back()(Tables);
			Steps.pop_back();
		}
	}

	size_t FMemoryUndo::FindSavepoint(const std::string& Name) const
	{
		for (size_t Index = Savepoints.size(); Index-- > 0;)
		{
			if (Savepoints[Index].first == Name)
			{
				return Index;
			}
		}
		return Savepoints.size();
	}

	bool FMemoryRowLocks::WouldWaitForever(const IStore* Holder, const IStore* Owner) const
	{
		for (auto Next = Waiting.find(Holder); Next != Waiting.end(); Next = Waiting.find(Next->second))
		{
			if (Next->second == Owner)
			{
				return true;
			}
		}
		return false;
	}

	void FMemoryRowLocks::Take(std::unique_lock<std::mutex>& StoreLock, const std::string& Table, st_id Id, const IStore* Owner)
	{
		const auto Until = std::chrono::steady_clock::now() + std::chrono::seconds(30);
		for (;;)
		{
			const IStore*& Holder = Owners[{Table, Id}];
			if (!Holder || Holder == Owner)
			{
				Holder = Owner;
				return;
			}
			if (WouldWaitForever(Holder, Owner))
			{
				throw FError("Somebody else changed the same records at the same time: try again");
			}
			Waiting[Owner] = Holder;
			const std::cv_status Woken = Released.wait_until(StoreLock, Until);
			Waiting.erase(Owner);
			if (Woken == std::cv_status::timeout) // untested: a test would wait the thirty seconds
			{
				throw FError("this record is being changed by somebody else: try again"); // untested: as above
			}
		}
	}

	bool FMemoryRowLocks::TakeIfFree(const std::string& Table, st_id Id, const IStore* Owner)
	{
		const IStore*& Holder = Owners[{Table, Id}];
		if (Holder && Holder != Owner)
		{
			return false;
		}
		Holder = Owner;
		return true;
	}

	void FMemoryRowLocks::LetGo(const IStore* Owner)
	{
		std::erase_if(Owners, [Owner](const auto& One)
		{ return One.second == Owner; });
		// Whoever waited for this one waits for nobody from now on, though their thread has yet to wake: this owner may be
		// back for a row of theirs before that, and it is no circle.
		std::erase_if(Waiting, [Owner](const auto& One)
		{ return One.second == Owner; });
		// untested: who waits looks for themselves as well, only later
		Released.notify_all();
	}

} // namespace Strata::Core
