// What follows once an environment's transaction is committed.
#include "records/AfterCommit.h"
#include "Strata/Sdk.h"
#include "basics/JobBell.h"
#include "basics/OutsideText.h"
#include "basics/Values.h"
#include "basics/WithoutThrowing.h"
#include "live/ChangeLog.h"
#include "records/Files.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <utility>
#include <vector>

namespace Strata::Core
{

	static constexpr const char* ScreensNotTold = "open screens were not told of a change, and show it late";

	void FAfterCommit::NoteTouched(const FModelClass* Model, TListView<const st_id> Ids)
	{
		if (Live::Changes().IsListening() && !Model->bTransient) // untested: only the memory and the time this takes
		{
			AddTouched(Model->Name, Ids);
		}
	}

	void FAfterCommit::AddTouched(st_name Model, TListView<const st_id> Ids)
	{
		constexpr size_t Many = 1000;
		std::vector<st_id>& Held = Touched[Model];
		if (Held.size() + Ids.size() > Many)
		{
			Held.assign(1, 0);
		}
		else if (Held.empty() || Held.front() != 0)
		{
			Held.insert(Held.end(), Ids.begin(), Ids.end());
		}
	}

	// review: the bytes come over without asking for memory: left with the other, they would go with it, and the rows that name
	// them would be saved all the same.
	void FAfterCommit::TakeOver(FAfterCommit& Other) noexcept
	{
		for (FStoredBytes& One : Other.Stored)
		{
			One.Savepoint = 0; // untested: the other numbered its savepoints its own way: these go only with the whole transaction, and stay with any savepoint of this one's
		}
		WithoutThrowing("the bytes of a file that was saved go", [&]
		{ Stored.splice(Stored.end(), Other.Stored); });
		LotsGoing = std::max(LotsGoing, std::exchange(Other.LotsGoing, 0));   // untested: they go with the next ones, or with the clean-up of the hour
		bJobPlanned = std::exchange(Other.bJobPlanned, false) || bJobPlanned; // untested: only sooner, as in Run()
		WithoutThrowing(ScreensNotTold, [&]
		{
			for (const auto& [Model, Ids] : Other.Touched)
			{
				AddTouched(Model, Ids);
			}
		});
		Other.Touched.clear(); // untested: the one who did it is about to go
	}

	void FAfterCommit::TakeBackBytesSince(uint32_t Savepoint)
	{
		const auto Since = std::ranges::stable_partition(Stored, [&](const FStoredBytes& One) noexcept
		{ return One.Savepoint < Savepoint; })
		                       .begin();
		const std::shared_ptr<IFileStore> Store = FileStore();
		for (auto One = Since; One != Stored.end() && Store; ++One)
		{
			try
			{
				Store->Remove(One->Key);
			}
			catch (const std::exception& Problem)
			{                                                                                                            // untested: somebody holds the file open, or the store is away
				std::cerr << "strata: bytes of a file that was not saved stay on the disk: " << ForLog(Problem) << "\n"; // untested: as above
			}
		}
		Stored.erase(Since, Stored.end());
	}

	void FAfterCommit::Forget()
	{
		TakeBackBytesSince(0);
		Touched.clear();
		LotsGoing = 0;
		bJobPlanned = false; // untested: they would only look for nothing
	}

	// What was just committed, handed over to whoever answers open screens. Nothing that goes wrong here reaches the save: it is done.
	void FAfterCommit::TellScreens(st_id Person) noexcept
	{
		if (Touched.empty())
		{
			return;
		}
		WithoutThrowing(ScreensNotTold, [&]
		{
			Live::FRecordsOf Changed;
			for (const auto& [Model, Ids] : Touched)
			{
				Changed.emplace(NameToText(Model), Ids);
			}
			Live::Changes().Add(Changed, Person);
		});
		Touched.clear();
	}

	void FAfterCommit::Run(FDatabase* Database, st_id Person)
	{
		Stored.clear(); // they are a saved row's now
		if (const int Lots = std::exchange(LotsGoing, 0))
		{
			RemoveNotedFiles(Database, Lots);
		}
		TellScreens(Person);
		if (std::exchange(bJobPlanned, false)) // untested: only sooner, whoever runs them looks every few seconds anyway
		{
			JobBell::Ring();
		}
	}

} // namespace Strata::Core
