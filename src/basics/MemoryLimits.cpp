// The memory one piece of work and all of them together may hold (MemoryLimits.h).
#include "basics/MemoryLimits.h"
#include "basics/ComputerMemory.h"
#include "basics/Text.h"

#include <Strata/Sdk.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>

namespace Strata::Core
{
	namespace
	{
		std::atomic<size_t> GAllHeld{0};
		std::atomic<size_t> GMostHeld{0}; // what the whole program may really hold when more is asked for; 0: nobody looks
		std::atomic<size_t> GFreed{0};    // since memory was last given back
		std::atomic<size_t> GRaised{0};   // since it was last looked at what the program really holds
		constinit thread_local int64_t OfThisThread = 0;

		// Gives it back, one thread at a time: the others would only wait for the first.
		void GiveBack() noexcept
		{
			static std::atomic_flag bGiving;
			if (!bGiving.test_and_set())
			{
				GFreed = 0;
				GiveMemoryBack();
				bGiving.clear();
			}
		}
	} // namespace

	constinit std::atomic<size_t> GMemoryLimit{0};
	constinit std::atomic<size_t> GWholeMemoryLimit{0};

	void TakeMemoryLimitGiven()
	{
		const std::string Given = EnvironmentValue("STRATA_MEMORY_MB");
		if (Given.empty())
		{
			return;
		}
		const std::optional<int64_t> Megabytes = WholeNumber(Trimmed(Given));
		if (!Megabytes || *Megabytes < 0 || NumberCutTo<uint64_t>(*Megabytes) > (std::numeric_limits<size_t>::max() >> 20U))
		{ // whoever wrote it wanted a limit, and would run without one (526)
			throw FError("STRATA_MEMORY_MB is not a whole number of megabytes");
		}
		GMemoryLimit = NumberAs<size_t>(*Megabytes) << 20U;
	}

	// Half as much again as the work may hold, beside what the program holds before there is any: with the usual limit of half the
	// computer, a quarter of it stays for everything else.
	void LimitWholeMemory(size_t Bytes) noexcept
	{
		GWholeMemoryLimit = 0;
		ChangeWholeMemory(Bytes);
	}

	void ChangeWholeMemory(size_t Bytes) noexcept
	{
		const size_t Before = GWholeMemoryLimit.exchange(Bytes);
		const size_t Own = (Before != 0) ? GMostHeld - (Before / 2 * 3) : MemoryHeld();
		GMostHeld = (Bytes != 0U) ? Own + (Bytes / 2 * 3) : 0;
	}

	FMemoryShare::~FMemoryShare()
	{
		Keep(0);
	}

	void FMemoryShare::Hold(size_t Bytes)
	{
		const size_t Limit = GWholeMemoryLimit.load(std::memory_order_relaxed);
		const size_t Before = Held;
		Keep(Bytes);
		// review: the sum is raised first and looked at after, so two that ask at once may both be refused, but never both pass.
		if ((Limit != 0U) && Bytes > Before && (AllHeld() > Limit || !IsThereRoom(Bytes - Before)))
		{
			Keep(Before);
			throw FError(NoMemoryNow);
		}
	}

	void FMemoryShare::Keep(size_t Bytes) noexcept
	{
		GFreed += Bytes < Held ? Held - Bytes : 0;
		GAllHeld += Bytes - Held; // what is let go of wraps round, and back again with the sum
		OfThisThread += NumberCutTo<int64_t>(Bytes - Held);
		Held = Bytes;
	}

	// Whether the program may take this much more, by what it really holds: freed memory may stay with it, and the count knows
	// nothing of that. What was counted may not be there yet: beside all of it stands what is freed and not given back.
	// review: Often is what may be taken past the limit, in small pieces, before anybody looks.
	bool FMemoryShare::IsThereRoom(size_t More) noexcept
	{
		constexpr size_t Often = size_t{16} << 20U;
		constexpr size_t Large = size_t{1} << 20U;
		const size_t Most = GMostHeld;
		if (Most == 0U)
		{
			return true;
		}
		if (More < Large) // untested (< as <=): a byte sooner or later
		{
			const size_t Raised = GRaised.fetch_add(More) + More;
			if (Raised < Often) // untested (< as <=): as above
			{
				return true;
			}
		}
		GRaised = 0;
		if (GAllHeld + MemoryHeld() <= Most) // even if all that is counted were still to come
		{
			return true;
		}
		GiveBack();
		return std::max(GAllHeld + FreedMemoryHeld(), MemoryHeld()) <= Most; // untested (<= as <): to the byte
	}

	void GiveFreedBack() noexcept
	{
		constexpr size_t Often = size_t{64} << 20U; // small requests do not pay for it each time
		if (GFreed >= Often)
		{
			GiveBack();
		}
	}

	size_t FMemoryShare::AllHeld() noexcept
	{
		return GAllHeld.load(std::memory_order_relaxed);
	}

	int64_t FMemoryShare::OfThread() noexcept
	{
		return OfThisThread;
	}

	bool FMemoryShare::IsFull() noexcept
	{
		const size_t Limit = GWholeMemoryLimit.load(std::memory_order_relaxed);
		return (Limit != 0U) && AllHeld() >= Limit;
	}

} // namespace Strata::Core
