// The servers that work with one database: each says every few seconds that it lives, and the one that has been there longest
// plans what is scheduled. The list of them is the database's own (IStore::JoinServers). Their two roles:
// Dom, Directs Other Machines: the server that holds the first place and plans the scheduled actions.
// Sub, Serves Until Bumped: every other server; it moves up when those before it are gone.
#pragma once

#include "storage/Store.h"

#include <chrono>
#include <functional>
#include <string>

namespace Strata::Core
{

	// One server's place among them. For one thread at a time.
	class FSwarm
	{
	public:
		// Does the work given in a transaction of its own, and commits it.
		using FInTransaction = std::function<void(const std::function<void(IStore&)>&)>;

		// `InSilentAfter`: one that did not beat for so long is taken out by the others.
		explicit FSwarm(std::chrono::milliseconds InBeatEvery = std::chrono::seconds(5), std::chrono::milliseconds InSilentAfter = std::chrono::seconds(15)) noexcept;
		// Never a second one with the same mark: both would hold the first place.
		FSwarm(const FSwarm&) = delete;
		FSwarm& operator=(const FSwarm&) = delete;
		FSwarm(FSwarm&&) = delete;
		FSwarm& operator=(FSwarm&&) = delete;
		~FSwarm() = default;

		// Says that this server lives, when it is time to. One that is not on the list (any more) joins it at the end. Takes out
		// those that are silent, once this one has beaten for so long without a gap: after the database was away for a while, all
		// have had the time to beat again by then, and keep their places.
		void Beat(const FInTransaction& InTransaction);
		// Whether this server is the Dom, and stays it until the transaction open on `Store` ends. To be asked first in that
		// transaction, and in every one that plans: nobody remembers it.
		[[nodiscard]] bool HoldFirstPlace(IStore& Store) const;
		// This server stops. When it was the Dom, the first Sub is it at once.
		void Leave(const FInTransaction& InTransaction);

	private:
		using FClock = std::chrono::steady_clock;
		void Join(const FInTransaction& InTransaction);

		const std::chrono::milliseconds BeatEvery;
		const std::chrono::milliseconds SilentAfter;
		std::string Mark{};              // what it is known by on the list; none: it never joined
		FClock::time_point LastBeat{};   // when its last beat was saved
		FClock::time_point BeatsSince{}; // since when it has beaten without a gap
	};

} // namespace Strata::Core
