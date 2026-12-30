// What a piece of work really holds, whoever asked for it, and what becomes of one that takes too much (src/basics/HeldMemory.h).
#include "Harness.h"
#include "Strata/Host.h"
#include "Strata/Sdk.h"
#include "basics/HeldMemory.h"
#include "basics/MemoryLimits.h"
#include "basics/MemoryOperators.h"
#include "records/Cache.h"

#include "basics/MemoryByName.h"
#include "basics/WorkMeasure.h"
#include "records/Environment.h"
#include "worlds/SmallMemory.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <list>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;
using Core::FHeldMemory;
using Core::FMemoryShare;

namespace
{
	// With a limit of a megabyte: twice that, and what any work is given.
	constexpr size_t MostWithOne = (2 * Megabyte) + NumberAs<size_t>(FHeldMemory::AlwaysGiven);

	// So many bytes, asked for in a way no compiler may leave out; throws when there are none and that was not asked for.
	using FBlock = std::unique_ptr<void, void (*)(void*)>;
	FBlock Block(size_t Bytes, bool bNullIfNone = false) noexcept(false)
	{
		return {bNullIfNone ? NewBytesOrNone(Bytes, std::nothrow) : NewBytes(Bytes), &DeleteBytes};
	}

	// What `new` says of so many bytes, which are let go of at once; "" when it gives them.
	std::string Refusal(size_t Bytes)
	{
		try
		{
			const FBlock Much = Block(Bytes);
			return "";
		}
		catch (const Core::FMemoryRefused& Problem)
		{
			return Problem.what();
		}
	}

	void AddSmall(std::list<std::string>& Many, size_t Bytes)
	{
		constexpr size_t Each = 1000;
		for (size_t Made = 0; Made < Bytes; Made += Each)
		{
			Many.emplace_back(Each, 'x');
		}
	}

	// Small blocks until the work holds nearly so much.
	void HoldNearly(std::list<std::string>& Many, int64_t Bytes)
	{
		while (FHeldMemory::OfWork() < Bytes - 10'000)
		{
			AddSmall(Many, 1000);
		}
	}

	// Adds records to a cache until it is refused memory; whether it was.
	bool FillsUp(Core::FCache& Cache, st_id& Next)
	{
		constexpr st_id Enough = 4'000'000;
		try
		{
			for (; Next < Enough; ++Next)
			{
				Cache.AddRow(Next);
			}
			return false;
		}
		catch (const Core::FMemoryRefused&)
		{
			return true;
		}
	}

	// Whether every column has as many rows as there are records, and is where apps are told that it is.
	bool IsWhole(const Core::FCache& Cache)
	{
		const size_t Rows = Cache.Ids.size();
		bool bWhole = Cache.Gone.size() == Rows && Cache.Seen.size() == Rows && Cache.Unasked.size() == Rows && Cache.Stamps.size() == Rows && Cache.RowOf.size() == Rows;
		bWhole = bWhole && Cache.Abi.nrows == Rows && Cache.Abi.ids == Cache.Ids.data() && Cache.Abi.cols == Cache.ColumnList.data();
		for (size_t Index = 0; Index < Cache.Cells.size(); ++Index)
		{
			bWhole = bWhole && Cache.Cells.at(Index).size() == Rows && Cache.States.at(Index).size() == Rows;
			bWhole = bWhole && std::equal_to<const void*>{}(Cache.ColumnList.at(Index).cells, Cache.Cells.at(Index).data()) && std::equal_to<const void*>{}(Cache.ColumnList.at(Index).state, Cache.States.at(Index).data());
		}
		return bWhole;
	}

	void BasicsHeldMemoryTestsEach()
	{
		Run("held memory: a large block is refused while the program really holds too much, whoever took it", []
		{
			if (!IsMemoryCounted())
			{
				return;
			}
			const FSmallMemory Small(1000 * Megabyte);
			Core::LimitWholeMemory(8 * Megabyte); // and 12 of all kinds
			const std::vector<std::string> NobodyCounted(24, std::string(Megabyte, 'x'));
			const FHeldMemory Work;
			CHECK_EQ(Refusal(2 * Megabyte), Core::NoMemoryNow);
			CHECK_EQ(std::string(FHeldMemory::TakeRefusal()), Core::NoMemoryNow);
			CHECK_EQ(FHeldMemory::OfWork(), int64_t(0));
			CHECK_EQ(Refusal(1000), "");
			Core::ChangeWholeMemory(200 * Megabyte);
			CHECK_EQ(Refusal(2 * Megabyte), "");
			Core::ChangeWholeMemory(8 * Megabyte);              // of what is held by now none became the program's own
			CHECK_EQ(Refusal(4 * Megabyte), Core::NoMemoryNow); // more than the work ever held: what it had is kept for it and not asked about again
			Core::LimitWholeMemory(0);
		});

		Run("held memory: a large block past the limit is refused at once and is not counted, small ones are given until the next stop", []
		{
			if (!IsMemoryCounted())
			{
				return;
			}
			const FSmallMemory Small(Megabyte);
			CHECK_EQ(Refusal(3 * MostWithOne), ""); // no work, so nobody to refuse it to
			FHeldMemory::Check();
			const FHeldMemory Work;
			CHECK_EQ(Refusal(MostWithOne - Megabyte), "");
			CHECK_EQ(Refusal(MostWithOne + Megabyte), Core::TooMuchHeld);
			CHECK_EQ(FHeldMemory::OfWork(), int64_t{0});
			FHeldMemory::Check();
			CHECK_EQ(std::string(FHeldMemory::TakeRefusal()), Core::TooMuchHeld);
			CHECK(!FHeldMemory::TakeRefusal()); // told once
			std::list<std::string> Many;
			AddSmall(Many, MostWithOne);
			CHECK_ERROR(Core::TooMuchHeld, FHeldMemory::Check());
			CHECK_EQ(Refusal(2 * Megabyte), Core::TooMuchHeld);
			CHECK_EQ(Refusal(1000), "");
			Many.clear(); // a list keeps an end of its own
			CHECK(FHeldMemory::OfWork() < 1000);
			FHeldMemory::Check(); // it may go on
		});

		Run("held memory: work that never comes to a stop is refused small blocks too, before it holds much more than twice what it may", []
		{
			if (!IsMemoryCounted())
			{
				return;
			}
			const FSmallMemory Small(Megabyte);
			const FHeldMemory Work;
			std::list<std::string> Many;
			const char* Why = ""; // no text of its own: there is no memory for one
			try
			{
				AddSmall(Many, 4 * MostWithOne);
			}
			catch (const Core::FMemoryRefused& Problem)
			{
				Why = Problem.what();
			}
			const int64_t Held = FHeldMemory::OfWork();
			Many.clear();
			CHECK_EQ(std::string(Why), Core::TooMuchHeld);
			CHECK(std::cmp_greater(Held, (2 * MostWithOne) - (2 * Megabyte)));
			CHECK(std::cmp_less(Held, (2 * MostWithOne) + (2 * Megabyte)));
		});

		Run("held memory: whoever deals with a refusal has a little more for what may throw nothing, but not each time again", []
		{
			if (!IsMemoryCounted())
			{
				return;
			}
			const FSmallMemory Small(Megabyte);
			const FHeldMemory Work;
			std::list<std::string> Many;
			constexpr int Rounds = 3 * FHeldMemory::MostGrants;
			constexpr int64_t MostHeld{(2 * MostWithOne) + ((FHeldMemory::MostGrants + 2) * Megabyte)};
			for (int Again = 0; Again < 2; ++Again) // it holds nothing in between, and all is as at first
			{
				int Refusals = 0;
				bool bFirst = false;
				bool bLast = true;
				for (int Round = 0; Round < Rounds; ++Round)
				{
					try
					{
						AddSmall(Many, 4 * MostWithOne);
					}
					catch (const Core::FMemoryRefused&)
					{
						++Refusals;
						bLast = Block(100'000, true) != nullptr;
						bFirst = bFirst || (Round == 0 && bLast);
					}
				}
				const int64_t Held = FHeldMemory::OfWork();
				Many.clear();
				CHECK_EQ(Refusals, Rounds);
				CHECK(bFirst && !bLast);
				CHECK(Held < MostHeld);
			}
			// Close below the place where small blocks are refused: whoever catches the refusal of a large one, or that of a stop.
			HoldNearly(Many, 2 * MostWithOne);
			const bool bLarge = Block(2 * Megabyte, true) == nullptr && Block(100'000, true) != nullptr;
			Many.clear();
			FHeldMemory::Check();
			HoldNearly(Many, 2 * MostWithOne);
			bool bStopped = false;
			try
			{
				FHeldMemory::Check();
			}
			catch (const FError&)
			{
				bStopped = Block(100'000, true) != nullptr;
			}
			Many.clear();
			CHECK(bLarge && bStopped);
		});

		Run("held memory: a limit of more than there is, twice over, is none", []
		{
			if (!IsMemoryCounted())
			{
				return;
			}
			const FSmallMemory Small(std::numeric_limits<size_t>::max());
			const FHeldMemory Work;
			CHECK_EQ(Refusal(100 * Megabyte), "");
			FHeldMemory::Check();
		});

		Run("held memory: a cache of records that is refused memory for one more is whole, and apps read it where it is", []
		{
			if (!IsMemoryCounted())
			{
				return;
			}
			CHECK(Start(Storage("held_memory")));
			const auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			Core::FCache& Cache = *Core::CacheOf(Env["res.partner"].Raw().cache);
			st_id Next = 1'000'000;                                                       // of none that is there
			for (const size_t Megabytes : {size_t{1}, size_t{5}, size_t{12}, size_t{25}}) // refused now in one column, now in another
			{
				bool bRefused = false;
				{
					const FSmallMemory Small(Megabytes * Megabyte);
					const FHeldMemory Work;
					bRefused = FillsUp(Cache, Next);
				}
				CHECK(bRefused && IsWhole(Cache));
				CHECK_EQ(Cache.Ids.at(Cache.AddRow(Next)), Next); // it goes on
				CHECK(IsWhole(Cache));
				++Next;
			}
		});

		Run("held memory: what cleans up after an exception is refused nothing, nor is a library that would not outlive it", []
		{
			if (!IsMemoryCounted())
			{
				return;
			}
			const FSmallMemory Small(Megabyte);
			const FHeldMemory Work;
			bool bGiven = false;
			CHECK_ERROR("on the way out", [&]
			{
				const std::unique_ptr<bool, void (*)(bool*)> CleansUp(&bGiven, [](bool* Given)
				{
					const FBlock Much = Block(3 * MostWithOne);
					const FBlock LittleBeside = Block(1000);
					RequirePointed(Given) = Much != nullptr && LittleBeside != nullptr;
				});
				throw FError("on the way out");
			}());
			CHECK(bGiven);
			CHECK_EQ(Refusal(2 * MostWithOne), Core::TooMuchHeld); // though more was there a moment ago
			void* const Taken = Counted::TakeBlock(MostWithOne + Megabyte);
			CHECK(Taken != nullptr);
			CHECK_ERROR(Core::TooMuchHeld, FHeldMemory::Check()); // counted all the same
			CHECK_EQ(Refusal(3 * MostWithOne), Core::TooMuchHeld);
			Counted::GiveBlock(Taken);
			CHECK_EQ(FHeldMemory::OfWork(), int64_t{0});
		});

		Run("held memory: whoever asks for a null pointer instead of an exception gets one", []
		{
			if (!IsMemoryCounted())
			{
				return;
			}
			const FSmallMemory Small(Megabyte);
			const FHeldMemory Work;
			CHECK(Block(3 * MostWithOne, true) == nullptr);
			CHECK_ERROR(Core::TooMuchHeld, Core::SayingRefusals([]
			{ return Block(3 * MostWithOne) != nullptr; }));
			CHECK_EQ(Core::SayingRefusals([]
			{ return 5; }),
			         5);
		});

		Run("held memory: every size goes back as it came, whichever way it is given back", []
		{
			if (!IsMemoryCounted())
			{
				return;
			}
			const FHeldMemory Work;
			for (size_t Bytes = 0; Bytes < 3 * Megabyte; Bytes = (Bytes * 5 / 4) + 1)
			{
				DeleteBytes(NewBytes(Bytes));
				DeleteBytesOfSize(NewBytes(Bytes), Bytes);
				DeleteListOfBytes(NewListOfBytes(Bytes));
				CHECK_EQ(FHeldMemory::OfWork(), int64_t{0});
			}
			const FBlock Kept = Block(5 * Megabyte);
			CHECK(FHeldMemory::OfWork() > static_cast<int64_t>(5 * Megabyte));
			CHECK(FHeldMemory::OfWork() < static_cast<int64_t>((5 * Megabyte) + 10000));
		});

		Run("held memory: what one thread takes and another gives back is on neither's account once their work has ended", []
		{
			if (!IsMemoryCounted())
			{
				return;
			}
			const FSmallMemory Small(Megabyte);
			std::optional<FBlock> Given;
			for (int Round = 0; Round < 5; ++Round)
			{
				{
					const FHeldMemory Work;
					CHECK_EQ(FHeldMemory::OfWork(), int64_t{0});
					Given.emplace(Block(MostWithOne - Megabyte)); // five times this would be too much
				}
				std::thread([&]
				{
					const FHeldMemory Work;
					Given.reset();
					CHECK(FHeldMemory::OfWork() < 0);
					FHeldMemory::Check();
				}).join();
			}
			const FHeldMemory Work;
			const FBlock Around = Block(10 * Megabyte);
			{
				const FHeldMemory Inner; // work of its own in the middle of it
				CHECK_EQ(FHeldMemory::OfWork(), int64_t{0});
				CHECK_EQ(Refusal(MostWithOne - Megabyte), "");
			}
			CHECK_EQ(Refusal(MostWithOne - Megabyte), Core::TooMuchHeld);
		});

		Run("held memory: of what everybody may hold together, work takes what nobody counted, and gives it back at its end", []
		{
			if (!IsMemoryCounted())
			{
				return;
			}
			constexpr auto NotTold = NumberAs<size_t>(FHeldMemory::NotTold);
			const size_t Before = FMemoryShare::AllHeld();
			{
				const FSmallMemory Small(0, 30 * Megabyte);
				const Core::FWorkMeasure Work;
				const FBlock Uncounted = Block(10 * Megabyte);
				FHeldMemory::Check();
				CHECK(FMemoryShare::AllHeld() >= Before + (10 * Megabyte) - NotTold);
				CHECK(FMemoryShare::AllHeld() <= Before + (11 * Megabyte) - NotTold);
				Core::FWorkMeasure::CountAnswer(9 * Megabyte); // it is there already, and not held twice
				FHeldMemory::Check();
				CHECK(FMemoryShare::AllHeld() <= Before + (11 * Megabyte));
				CHECK_EQ(Refusal(30 * Megabyte), Core::NoMemoryNow);
				CHECK(FMemoryShare::AllHeld() <= Before + (11 * Megabyte)); // what was refused is not there
				FHeldMemory::Check();
				FMemoryShare Others; // of work on another thread
				std::thread([&Others]() noexcept
				{ Others.Keep(40 * Megabyte); })
					.join();
				FHeldMemory::Check(); // this work holds nothing uncounted that is worth a word
				CHECK_EQ(Refusal(8 * Megabyte), Core::NoMemoryNow);
			}
			CHECK_EQ(FMemoryShare::AllHeld(), Before);
		});
	}
} // namespace

extern const FArea BasicsHeldMemoryTests;
constinit const FArea BasicsHeldMemoryTests("held memory", {}, BasicsHeldMemoryTestsEach);
