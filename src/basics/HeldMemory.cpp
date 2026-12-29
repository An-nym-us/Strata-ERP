// What a piece of work really holds of the computer's memory (HeldMemory.h).
#include "basics/HeldMemory.h"
#include "Strata/Sdk.h"
#include "basics/AppMemory.h"
#include "basics/MemoryLimits.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <limits>
#include <string_view>
#include <utility>

namespace Strata::Core
{
	namespace
	{
		// What a thread knows of its memory. speed: every `new` and `delete` of the program goes through it, and through
		// nothing else but once in a megabyte: numbers of the thread's own, which are there without being made first.
		struct FOfThread
		{
			int64_t Held = 0;                                        // what it took less what it gave back; below zero where others took it
			int64_t LookAbove = std::numeric_limits<int64_t>::max(); // the work's account is asked before it holds more than this
			FHeldMemory* Work = nullptr;
		};
		constinit thread_local FOfThread Here;

		// How much one piece of work may hold, whoever asked for it; 0: as much as there is.
		int64_t MostOfWork() noexcept
		{
			constexpr size_t Countable = size_t{1} << 60U; // more than there is: a limit past it, twice and twice again, would be a number below zero
			const size_t Limit = std::min(GMemoryLimit.load(std::memory_order_relaxed), Countable);
			return Limit == 0 ? 0 : (2 * NumberCutTo<int64_t>(Limit)) + FHeldMemory::AlwaysGiven;
		}
	} // namespace

	bool IsMemoryRefusal(std::string_view Words) noexcept
	{
		return Words == TooMuchHeld || Words == NoMemoryNow;
	}

	FHeldMemory::FHeldMemory() noexcept
		: Around(Here.Work), Begin(Here.Held), CountedAtBegin(FMemoryShare::OfThread())
	{
		Here.Work = this;
		Here.LookAbove = Begin + Step;
	}

	FHeldMemory::~FHeldMemory()
	{
		Here.Work = Around;
		Here.LookAbove = (Around != nullptr) ? Here.Held : std::numeric_limits<int64_t>::max();
	}

	int64_t FHeldMemory::OfWork() noexcept
	{
		return (Here.Work != nullptr) ? Here.Held - Here.Work->Begin : 0;
	}

	const char* FHeldMemory::TakeRefusal() noexcept
	{
		return (Here.Work != nullptr) ? std::exchange(Here.Work->Refused, nullptr) : nullptr;
	}

	const char* FHeldMemory::Refusal() noexcept
	{
		return (Here.Work != nullptr) ? Here.Work->Refused : nullptr;
	}

	void FHeldMemory::Check()
	{
		if (Here.Work == nullptr)
		{
			return;
		}
		if (const char* const Why = Here.Work->WhyNoMore(Here.Held))
		{
			Here.Work->GiveAfterRefusal();
			Here.Work->Refused = Why;
			throw FError(Why);
		}
		Here.Work->NoteWithin(Here.Held); // it may have held more, and others less
	}

	// Takes what the thread holds and nobody counted from what everybody may hold together. A little more or less is not said.
	void FHeldMemory::TellEverybody(int64_t Held) noexcept
	{
		const auto Said = NumberCutTo<int64_t>(Share.Bytes());
		const int64_t Counted = FMemoryShare::OfThread() - CountedAtBegin - Said;
		const int64_t NobodyCounted = Held - Begin - Counted;
		const int64_t Uncounted = NobodyCounted > NotTold ? NobodyCounted - NotTold : 0;
		if (std::max(Uncounted, Said) - std::min(Uncounted, Said) >= Step)
		{
			Share.Keep(NumberCutTo<size_t>(Uncounted));
		}
	}

	// Why the work may not hold so much, or not at this moment; null when it may.
	const char* FHeldMemory::WhyNoMore(int64_t Held) noexcept
	{
		TellEverybody(Held);
		if (const int64_t Most = MostOfWork(); Most > 0 && Held - Begin > Most) // untested (> as >=): to the byte, either way is a limit
		{
			return TooMuchHeld;
		}
		const size_t Whole = GWholeMemoryLimit.load(std::memory_order_relaxed);
		return Whole > 0 && Share.Bytes() > 0 && FMemoryShare::AllHeld() > Whole ? NoMemoryNow : nullptr; // untested (> as >=): as above
	}

	// Whether it holds twice what it may, or everybody together half as much again.
	bool FHeldMemory::IsFarPast(int64_t Held) const noexcept
	{
		const int64_t Most = MostOfWork();
		const size_t Whole = GWholeMemoryLimit.load(std::memory_order_relaxed);
		return (Most > 0 && Held - Begin > 2 * Most) || (Whole > 0 && FMemoryShare::AllHeld() / 3 > Whole / 2);
	}

	// Whoever catches a refusal may themself need a little memory where nothing may be thrown: to say what was wrong, to put
	// things back. Not without end: code that catches each refusal and goes on would hold more and more.
	void FHeldMemory::GiveAfterRefusal() noexcept
	{
		const bool bFar = IsFarPast(Here.Held);
		if (!bFar || Grants < MostGrants)
		{
			Grants += bFar ? 1 : 0;
			SmallUpTo = Here.Held + Step;
		}
		Here.LookAbove = Begin; // every block is looked at until the work is within its limit again
	}

	void FHeldMemory::NoteWithin(int64_t Held) noexcept
	{
		SmallUpTo = std::numeric_limits<int64_t>::min();
		Grants = 0;
		Here.LookAbove = Held + Step;
	}

	// review: what is refused here ends the whole server where the block is asked for in a function that may throw nothing. So a
	// small block is given even past the limit, until the work is far past it: work that has gone on for so long without a stop
	// has none, and would take all there is. Nothing is refused while an exception is on its way, and little to whoever caught
	// one (GiveAfterRefusal). What stays: a large block, or the first small one far past the limit, asked for in a noexcept
	// function or a destructor that does not catch. The analyzer finds ours (C26447); an app's own are the app's.
	void FHeldMemory::BeforeBlock(int64_t Held, int64_t Bytes)
	{
		const char* Why = WhyNoMore(Held);
		// review: freed memory may be given back in here, a few milliseconds long, by a thread that holds a lock of somebody else's:
		// only for a large block, and only where the program holds nearly all it may.
		if ((Why == nullptr) && Bytes >= Step && !FMemoryShare::IsThereRoom(NumberCutTo<size_t>(Bytes))) // untested (>= as >): to the byte
		{
			Why = NoMemoryNow;
		}
		if (Why == nullptr) // else every block is looked at: what was given past the limit may be gone before the next is asked for
		{
			NoteWithin(Held);
			return;
		}
		const bool bTooMuch = Bytes >= Step || (Held > SmallUpTo && IsFarPast(Held));
		if (bTooMuch && std::uncaught_exceptions() == 0)
		{
			TellEverybody(Here.Held); // without the block, which is not there
			GiveAfterRefusal();
			Refused = Why;
			throw FMemoryRefused(Why);
		}
	}

	const Counted::FHostMemory* MemoryForApps() noexcept
	{
		static constexpr Counted::FHostMemory Told{.Take = [](std::size_t Bytes) noexcept -> const char*
		{
			try
			{
				Counted::Take(Bytes);
				return nullptr;
			}
			catch (const FMemoryRefused& Refusal)
			{
				return Refusal.what();
			}
		},
		                                           .Note = &Counted::Note,
		                                           .Give = &Counted::Give};
		return &Told;
	}

} // namespace Strata::Core

namespace Strata::Counted
{
	void Take(std::size_t Bytes)
	{
		const int64_t Held = Core::Here.Held + NumberCutTo<int64_t>(Bytes);
		if (Held > Core::Here.LookAbove) // only where there is work: without any it is the largest number
		{
			Core::Here.Work->BeforeBlock(Held, NumberCutTo<int64_t>(Bytes));
		}
		Core::Here.Held = Held;
	}

	void Note(std::size_t Bytes) noexcept
	{
		Core::Here.Held += NumberCutTo<int64_t>(Bytes);
	}

	void Give(std::size_t Bytes) noexcept
	{
		Core::Here.Held -= NumberCutTo<int64_t>(Bytes);
	}
} // namespace Strata::Counted
