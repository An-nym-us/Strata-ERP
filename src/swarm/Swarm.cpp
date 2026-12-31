// A server's place among those that work with one database (Swarm.h).
#include "swarm/Swarm.h"
#include "basics/Crypto.h"
#include "storage/Store.h"

#include <chrono>

namespace Strata::Core
{

	FSwarm::FSwarm(std::chrono::milliseconds InBeatEvery, std::chrono::milliseconds InSilentAfter) noexcept
		: BeatEvery(InBeatEvery), SilentAfter(InSilentAfter)
	{
	}

	// The time is taken after each beat was saved: one the database kept waiting for long is a gap too.
	void FSwarm::Beat(const FInTransaction& InTransaction)
	{
		if (!Mark.empty() && FClock::now() - LastBeat < BeatEvery) // untested (< as <=): a moment later does not matter
		{
			return;
		}
		bool bThere = false;
		if (!Mark.empty())
		{
			InTransaction([&](IStore& Store)
			{ bThere = Store.BeatAsServer(Mark); });
		}
		if (!bThere)
		{
			Join(InTransaction);
			return;
		}
		const FClock::time_point Now = FClock::now();
		if (Now - LastBeat > SilentAfter) // untested (> as >=): as above
		{
			BeatsSince = Now;
		}
		LastBeat = Now;
		if (Now - BeatsSince >= SilentAfter) // untested (>= as >): as above
		{
			// It beats there once more before that: whatever this transaction has to wait for it waits for now, and when that was too
			// long, the others had no chance to beat either.
			InTransaction([this](IStore& Store)
			{
				if (Store.BeatAsServer(Mark) && FClock::now() - LastBeat <= SilentAfter) // untested (<= as <): as above
				{
					Store.RemoveSilentServers(SilentAfter.count());
				}
			});
		}
	}

	// The mark is noted before it is saved: whether a commit that broke off went through, the next beat finds out. For that one the
	// last was so long ago that it is due, and comes after a gap.
	void FSwarm::Join(const FInTransaction& InTransaction)
	{
		Mark = Crypto::Hex(Crypto::RandomBytes(16));
		LastBeat = FClock::now() - BeatEvery - SilentAfter;
		InTransaction([this](IStore& Store)
		{ Store.JoinServers(Mark); });
		LastBeat = FClock::now();
		BeatsSince = LastBeat;
	}

	bool FSwarm::HoldFirstPlace(IStore& Store) const
	{
		return Store.HoldFirstPlace(Mark);
	}

	void FSwarm::Leave(const FInTransaction& InTransaction)
	{
		if (!Mark.empty()) // untested (always so): it only spares the database the question
		{
			InTransaction([this](IStore& Store)
			{ Store.LeaveServers(Mark); });
		}
	}

} // namespace Strata::Core
