// Looking after the askers of requests that are passed on (AskerWatch.h).
#include "databases/AskerWatch.h"
#include "basics/WithoutThrowing.h"

#include <chrono>
#include <iterator>
#include <mutex>
#include <utility>

namespace Strata::Databases
{
	namespace
	{
		// How often each is asked after: soon enough for a hash or a line behind, and seldom enough to cost nothing.
		constexpr std::chrono::milliseconds LookEvery{250};
	} // namespace

	FAskerWatches::~FAskerWatches()
	{
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			bEnds = true;
		}
		Changed.notify_all();
		if (Thread.joinable())
		{
			Core::WithoutThrowing("ending the thread that looks whether whoever asked still waits", [this]
			{ Thread.join(); });
		}
	}

	FAskerWatches::FPlace FAskerWatches::Add(FWatched One)
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		if (!Thread.joinable())
		{
			Thread = std::thread(Core::ForLastingThread("looking whether whoever asked still waits", [this]
			{ Look(); }, [this](std::chrono::milliseconds Rest)
			{
				std::unique_lock<std::mutex> Waits(Mutex);
				return Changed.wait_for(Waits, Rest, [this]
				{ return bEnds; });
			}));
		}
		Watched.push_back(std::move(One));
		if (Watched.size() == 1)
		{
			Changed.notify_all();
		}
		return std::prev(Watched.end());
	}

	void FAskerWatches::Remove(FPlace Place) noexcept
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		Watched.erase(Place);
	}

	void FAskerWatches::Look()
	{
		std::unique_lock<std::mutex> Lock(Mutex);
		while (!bEnds)
		{
			if (Watched.empty())
			{
				Changed.wait(Lock);
				continue;
			}
			Changed.wait_for(Lock, LookEvery, [this]
			{ return bEnds; });
			for (const FWatched& One : Watched)
			{
				Core::WithoutThrowing("giving up what nobody waits for any more", [&One]
				{
					if (One.HasGone())
					{
						One.GiveUp();
					}
				});
			}
		}
	}

	FAskerWatch::FAskerWatch(FAskerWatches& InWatches, FWatched One)
		: Watches(InWatches)
	{
		if (!One.HasGone)
		{
			return;
		}
		One.GiveUp = [this, Break = std::move(One.GiveUp)]
		{
			bGone = true;
			Break();
		};
		Place = Watches.Add(std::move(One));
		bWatched = true;
	}

	FAskerWatch::~FAskerWatch()
	{
		End();
	}

	bool FAskerWatch::End() noexcept
	{
		if (std::exchange(bWatched, false))
		{
			Watches.Remove(Place);
		}
		return bGone;
	}
} // namespace Strata::Databases
