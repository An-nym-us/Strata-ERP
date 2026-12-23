// Work that clashed with somebody else's (they changed a record it had read, or the two waited for rows of each other's) is
// done again at once: the requests of the server and the background jobs, by one rule.
#pragma once

#include "storage/Store.h"

namespace Strata::Core
{

	// How often work is done, the first time included, before a clash is what comes of it.
	inline constexpr int TriesOnClash = 3;

	// Does `Work`, which makes its own environment and saves at its end. After a clash all of it was taken back and nothing
	// of it answered, and it is done again from the start, on what is stored now. No wait is needed: the other one has
	// finished, which is how the clash came to be known. Every clash means that somebody's work did go through, so the
	// tries are few; the clash of the last one is the caller's.
	template <typename TWork>
	auto DoAgainOnClash(const TWork& Work)
	{
		for (int Again = TriesOnClash - 1; Again > 0; --Again)
		{
			try
			{
				return Work();
			}
			catch (const FError& Refusal)
			{
				if (!IsClash(Refusal.what()))
				{
					throw;
				}
			}
		}
		return Work();
	}

} // namespace Strata::Core
