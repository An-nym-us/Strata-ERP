// Turns at something there is only so much of (FairTurns.h).
#include "basics/FairTurns.h"
#include "basics/WithoutThrowing.h"

#include <Strata/sdk/SdkChecks.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>

namespace Strata::Core
{
	namespace
	{
		// How often one that waits asks whether whoever it waits for is still there.
		constexpr std::chrono::milliseconds AskEvery{250};
	} // namespace

	const FTurnRules& FFairTurns::RulesNow()
	{
		LastRules = Rules();
		return LastRules;
	}

	// What is kept of a holder, begun when there is nothing yet. The lock is held.
	FFairTurns::FHolders::iterator FFairTurns::Find(const FTurnHolder& Holder)
	{
		if (const auto Found = ByHolder.find(Holder.Number); Found != ByHolder.end())
		{
			return Found;
		}
		FHolder New;
		if (Holder.Group != 0)
		{
			New.Group = ByGroup.try_emplace(Holder.Group).first;
		}
		return ByHolder.emplace(Holder.Number, New).first;
	}

	// Whether one turn more leaves a holder and their group within what those have at the most.
	bool FFairTurns::MayHaveMore(const FTurnRules& Now, const FHolder& Who) noexcept
	{
		const int OfGroup = Now.MostOfGroup - ((Who.Held != 0) ? Now.MostOfGroup / 4 : 0);
		return Who.Held < Now.MostEach && (!Who.Group || (*Who.Group)->second.Held < OfGroup);
	}

	bool FFairTurns::MayWait(const FTurnRules& Now, const FHolder& Who) noexcept
	{
		return Who.Waiting < Now.MostWaitingEach && (!Who.Group || (*Who.Group)->second.Waiting < Now.MostWaitingOfGroup);
	}

	// Counts one more turn as held. The lock is held.
	void FFairTurns::Give(FHolder& Who) noexcept
	{
		++AllHeld;
		++Who.Held;
		if (Who.Group)
		{
			++(*Who.Group)->second.Held;
		}
	}

	// Gives the turns that are free to those who wait, the first come first, passing over whoever has all of their own. It
	// asks for no memory, so nothing can stop it half way. The lock is held.
	void FFairTurns::HandOver() noexcept
	{
		WithoutThrowing("asking how many turns there are", [this]
		{ RulesNow(); });
		for (auto At = Line.begin(); At != Line.end() && AllHeld < LastRules.Most;)
		{
			FWaiter& Next = **At;
			if (!MayHaveMore(LastRules, *Next.Who))
			{
				++At;
				continue;
			}
			Give(*Next.Who);
			Next.bMine = true;
			At = Line.erase(At);
			Next.Called.notify_one(); // with the lock held: once it is let go, the waiter may be over and this gone
		}
	}

	// One more who waits (1), or one fewer (-1). The lock is held.
	void FFairTurns::CountWaiting(FHolder& Who, int Change) noexcept
	{
		Who.Waiting += Change;
		if (Who.Group)
		{
			(*Who.Group)->second.Waiting += Change;
		}
	}

	void FFairTurns::ForgetIfIdle(FHolders::iterator Who) noexcept
	{
		if (Who->second.Held != 0 || Who->second.Waiting != 0)
		{
			return;
		}
		const std::optional<FGroups::iterator> Group = Who->second.Group;
		ByHolder.erase(Who);
		if (Group && (*Group)->second.Held == 0 && (*Group)->second.Waiting == 0)
		{
			ByGroup.erase(*Group);
		}
	}

	ECame FFairTurns::Take(const FTurnHolder& Holder, std::chrono::milliseconds Patience, bool (*HasGone)() noexcept)
	{
		using FClock = std::chrono::steady_clock;
		std::unique_lock<std::mutex> Lock(Mutex);
		const FTurnRules Limits = RulesNow();
		const auto Who = Find(Holder); // stays where it is while anything of it is held or waits
		if (AllHeld < Limits.Most && MayHaveMore(Limits, Who->second))
		{ // whoever waits though a turn is free has all of their own or their group's already, so nobody is overtaken here
			Give(Who->second);
			return ECame::Mine;
		}
		const bool bWaits = Patience > std::chrono::milliseconds::zero();
		if (!bWaits || Waiters() >= Limits.MostWaiting || !MayWait(Limits, Who->second))
		{
			ForgetIfIdle(Who);
			return bWaits ? ECame::Full : ECame::Late;
		}
		FWaiter Waiter(&Who->second);
		const auto Place = Line.insert(Line.end(), &Waiter);
		CountWaiting(Who->second, 1);
		const FClock::time_point Until = FClock::now() + Patience;
		ECame Came = ECame::Mine;
		while (!Waiter.bMine && Came == ECame::Mine)
		{
			const FClock::time_point Now = FClock::now();
			if (Now >= Until) // untested (>= as >): a tick later
			{
				Came = ECame::Late;
				continue;
			}
			Waiter.Called.wait_until(Lock, (HasGone != nullptr) ? std::min(Until, Now + AskEvery) : Until);
			if (Waiter.bMine || (HasGone == nullptr))
			{
				continue;
			}
			Lock.unlock(); // looking at a connection takes a moment: the others go on meanwhile
			const bool bGone = HasGone();
			Lock.lock();
			// untested (without "!Waiter.bMine"): a turn that came in that very moment is used, and given back after it
			Came = bGone && !Waiter.bMine ? ECame::Gone : ECame::Mine;
		}
		CountWaiting(Who->second, -1);
		if (Came != ECame::Mine)
		{
			Line.erase(Place);
		}
		ForgetIfIdle(Who);
		return Came;
	}

	void FFairTurns::TakeAnyway(const FTurnHolder& Holder)
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		Give(Find(Holder)->second);
	}

	bool FFairTurns::TakeFirst(const FTurnHolder& Holder)
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		const FTurnRules Now = RulesNow();
		const auto Who = Find(Holder);
		const std::optional<FGroups::iterator> Group = Who->second.Group;
		if (Who->second.Held > 0 || (Group && (AllHeld >= Now.MostWithFirst || (*Group)->second.Held >= Now.MostOfGroup)))
		{
			ForgetIfIdle(Who);
			return false;
		}
		Give(Who->second);
		return true;
	}

	void FFairTurns::Leave(int64_t Holder) noexcept
	{
		WithoutThrowing("giving back a turn", [this, Holder]
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			const auto Who = ByHolder.find(Holder);
			if (Who == ByHolder.end() || Who->second.Held == 0)
			{
				return; // they have none to give back
			}
			--AllHeld;
			--Who->second.Held;
			if (Who->second.Group)
			{
				--(*Who->second.Group)->second.Held;
			}
			HandOver();
			ForgetIfIdle(Who);
		});
	}

	int FFairTurns::Held()
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		return AllHeld;
	}

	// How many wait. The lock is held.
	int FFairTurns::Waiters() const
	{
		return NumberAs<int>(Line.size());
	}

	int FFairTurns::Waiting()
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		return Waiters();
	}

	size_t FFairTurns::Holders()
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		return ByHolder.size() + ByGroup.size();
	}
} // namespace Strata::Core
