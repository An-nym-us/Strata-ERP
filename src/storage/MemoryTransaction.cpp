// Savepoints, taking changes back, and waiting for a row (MemoryTransaction.h).
#include "storage/MemoryTransaction.h"
#include "Strata/Sdk.h"
#include "storage/MemoryTables.h"
#include "storage/Store.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>

namespace Strata::Core
{
	namespace
	{
		std::atomic<int64_t> WaitingInEveryStore = 0; // TransactionsWaitingInMemory

		// Counts a transaction as waiting for as long as it is.
		struct FCountedWait
		{
			FCountedWait() noexcept
			{
				++WaitingInEveryStore;
			}
			~FCountedWait()
			{
				--WaitingInEveryStore;
			}
			FCountedWait(const FCountedWait&) = delete;
			FCountedWait& operator=(const FCountedWait&) = delete;
			FCountedWait(FCountedWait&&) = delete;
			FCountedWait& operator=(FCountedWait&&) = delete;
		};

		// As long as a test waits for what is to come (Becomes in tests/Harness.h): the memory store is the tests' alone, and a
		// busy computer must not end a wait a test is about to end itself.
		constexpr std::chrono::milliseconds LongestWaitInMemory = std::chrono::minutes(5);
	} // namespace

	int64_t TransactionsWaitingInMemory() noexcept
	{
		return WaitingInEveryStore;
	}

	void FMemoryUndo::TakeBackTo(const std::string& Name, FMemoryTables& Tables)
	{
		const size_t Found = FindSavepoint(Name);
		if (Found < Savepoints.size()) // untested (always so; < as <=): only a savepoint that was set is ever asked for
		{
			TakeBackStepsAfter(Savepoints.at(Found).second, Tables);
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
			if (Savepoints.at(Index).first == Name)
			{
				return Index;
			}
		}
		return Savepoints.size();
	}

	// Whom one waits for is whoever keeps the row it waits for now: a row let go of meanwhile, whose waiter has yet to wake,
	// ends the line, also when the one that let go of it keeps others (418).
	bool FMemoryRowLocks::WouldWaitForever(const IStore* Holder, const IStore* Owner) const
	{
		for (auto Next = Waiting.find(Holder); Next != Waiting.end();)
		{
			const auto Keeping = Owners.find(Next->second);
			if (Keeping == Owners.end()) // untested: without it the end of the map is read past, which only the sanitizers see
			{
				return false;
			}
			if (Keeping->second == Owner)
			{
				return true;
			}
			Next = Waiting.find(Keeping->second);
		}
		return false;
	}

	FMemoryRowLocks::EKept FMemoryRowLocks::Take(std::unique_lock<std::mutex>& StoreLock, const std::string& Table, st_id Id, const IStore* Owner, std::optional<std::chrono::milliseconds> AtMost)
	{
		const auto Until = std::chrono::steady_clock::now() + AtMost.value_or(LongestWaitInMemory);
		for (;;)
		{
			if (const EKept Kept = TakeIfFree(Table, Id, Owner); Kept != EKept::ByOthers)
			{
				return Kept;
			}
			const IStore* Holder = Owners[{Table, Id}];
			if (WouldWaitForever(Holder, Owner))
			{
				throw FError("Somebody else changed the same records at the same time: try again");
			}
			Waiting[Owner] = {Table, Id};
			const std::cv_status Woken = [&]
			{
				const FCountedWait Counted;
				return Released.wait_until(StoreLock, Until);
			}();
			Waiting.erase(Owner);
			if (Woken == std::cv_status::timeout) // untested: a test would wait the five minutes
			{
				if (AtMost) // untested (always so): only the words differ
				{
					throw FStoreRefusal("55P03", "");
				}
				throw FError("this record is being changed by somebody else: try again"); // untested: as above
			}
		}
	}

	FMemoryRowLocks::EKept FMemoryRowLocks::TakeIfFree(const std::string& Table, st_id Id, const IStore* Owner)
	{
		const IStore*& Holder = Owners[{Table, Id}];
		if (Holder != nullptr)
		{
			return Holder == Owner ? EKept::Before : EKept::ByOthers;
		}
		Holder = Owner;
		return EKept::Now;
	}

	void FMemoryRowLocks::LetGoOfOne(const std::string& Table, st_id Id)
	{
		Owners.erase({Table, Id});
		Released.notify_all();
	}

	void FMemoryRowLocks::LetGo(const IStore* Owner)
	{
		std::erase_if(Owners, [Owner](const auto& One)
		{ return One.second == Owner; });
		Released.notify_all();
	}

	void FMemoryClassesLock::Share(std::unique_lock<std::mutex>& StoreLock, const IStore* Owner)
	{
		const auto IsFree = [this]() noexcept
		{ return Alone == nullptr && Trying == 0; };
		if (!IsFree())
		{
			const FCountedWait Counted;
			if (!Changed.wait_for(StoreLock, LongestWaitInMemory, IsFree)) // untested: a test would wait the five minutes
			{
				throw FStoreRefusal("55P03", ""); // untested: as above
			}
		}
		Sharers.insert(Owner);
	}

	bool FMemoryClassesLock::TakeAlone(std::unique_lock<std::mutex>& StoreLock, const IStore* Owner, std::chrono::milliseconds LongestWait)
	{
		++Trying;
		const bool bFree = Changed.wait_for(StoreLock, LongestWait, [this]() noexcept
		{ return Alone == nullptr && Sharers.empty(); });
		--Trying;
		if (bFree)
		{
			Alone = Owner;
		}
		Changed.notify_all(); // who waited behind this one may share them, when it gave up
		return bFree;
	}

	void FMemoryClassesLock::LetGo(const IStore* Owner)
	{
		Sharers.erase(Owner);
		Alone = Alone == Owner ? nullptr : Alone;
		Changed.notify_all();
	}

} // namespace Strata::Core
