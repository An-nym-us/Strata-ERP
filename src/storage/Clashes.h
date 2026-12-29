// Work that clashed with somebody else's (they changed a record it had read, or the two waited for rows of each other's) is
// done again at once: the requests of the server and the background jobs, by one rule.
#pragma once

#include "basics/HeldMemory.h"
#include "storage/Store.h"

#include <set>
#include <utility>

namespace Strata::Core
{

	// How often work is done, the first time included, before a clash is what comes of it.
	inline constexpr int TriesOnClash = 3;

	// What a try that clashed leaves to the next one on this thread. Most clashes are known because the other work has
	// finished. One is not: work that needs a group of the bytes of files out of order does not wait for who has it, who may
	// go on for long (HoldBytes in records/Files.h), and the tries would all be over meanwhile. So it says here which groups
	// it had and wanted, and the next try takes them all first, in their order, where it can wait for them.
	class FNextTry
	{
	public:
		FNextTry() noexcept(false) // Windows' std::set asks for memory as it is made
		{
			Here = this;
		}
		~FNextTry()
		{
			Here = Around;
		}
		FNextTry(const FNextTry&) = delete;
		FNextTry& operator=(const FNextTry&) = delete;
		FNextTry(FNextTry&&) = delete;
		FNextTry& operator=(FNextTry&&) = delete;
		// Nobody tries again: nothing is noted.
		static void HoldFirst(const std::set<int>& Groups)
		{
			if (Here != nullptr)
			{
				Here->Bytes.insert(Groups.begin(), Groups.end());
			}
		}
		// Told once: a second environment of the same try would wait for the first.
		static std::set<int> ToHoldFirst()
		{
			return (Here != nullptr) ? std::exchange(Here->Bytes, {}) : std::set<int>();
		}

	private:
		static constinit thread_local FNextTry* Here;
		FNextTry* const Around{Here};
		std::set<int> Bytes{};
	};

	// Does `Work`, which makes its own environment and saves at its end. After a clash all of it was taken back and nothing
	// of it answered, and it is done again from the start, on what is stored now, at once: the other one has finished, which
	// is how the clash came to be known, or is waited for where the next try can (FNextTry). Every clash means that
	// somebody's work did go through, so the tries are few; the clash of the last one is the caller's. Memory refused to a try
	// is said as a refusal, once all of it is let go of.
	template <typename TWork>
	auto DoAgainOnClash(const TWork& Work)
	{
		const FNextTry NextTry;
		for (int Again = TriesOnClash - 1; Again > 0; --Again)
		{
			try
			{
				return SayingRefusals(Work);
			}
			catch (const FError& Refusal)
			{
				if (!IsClash(Refusal.what()))
				{
					throw;
				}
			}
		}
		return SayingRefusals(Work);
	}

} // namespace Strata::Core
