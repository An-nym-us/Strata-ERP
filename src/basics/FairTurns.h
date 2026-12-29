// Turns at something there is only so much of (a server's connections, a person's share of its threads): whoever asks for
// one when none is free waits, and those that come free go to whoever has waited longest, handed over under one lock. A
// turn is so never taken by somebody who came later, and none is given that nobody hears of.
#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <limits>
#include <list>
#include <map>
#include <mutex>
#include <optional>
#include <type_traits>
#include <utility>

namespace Strata::Core
{
	// How many turns there are, how many one holder has at the most, and how many may wait: in all, and of one holder. The same
	// of one group of holders together (FTurnHolder): the last quarter of a group's turns is for those of it who have none, so
	// that a few of them cannot keep out the others.
	struct FTurnRules
	{
		static constexpr int NoBound = std::numeric_limits<int>::max();
		int Most = NoBound;
		int MostEach = NoBound;
		int MostWaiting = NoBound;
		int MostWaitingEach = NoBound;
		int MostOfGroup = NoBound;
		int MostWaitingOfGroup = NoBound;
		int MostWithFirst = NoBound; // how many there may be when one of a group is given a first turn beyond `Most` (TakeFirst)
	};

	// Whose a turn is, and the group they are counted with beside themselves (a customer's many networks); 0: none. A holder
	// is in the group they were first named with for as long as they have a turn or wait for one.
	struct FTurnHolder
	{
		constexpr FTurnHolder(int64_t InNumber, int64_t InGroup = 0) noexcept
			: Number(InNumber), Group(InGroup)
		{
		}
		bool operator==(const FTurnHolder&) const = default;

		int64_t Number;
		int64_t Group;
	};

	// What came of asking for a turn. Only Mine is one, to be given back with Leave().
	enum class ECame : uint8_t
	{
		Mine,
		Full, // as many wait already as may
		Late, // none came in time
		Gone, // whoever it was for went away meanwhile
	};

	// review: every way out of Take leaves nobody in the line and counts a turn only for Mine; a turn handed over in the
	// very moment its waiter gives up is taken, not lost; and whoever waits holds nothing the holders of turns wait for.
	class FFairTurns
	{
	public:
		// `Rules` is asked, with the lock held, whenever a turn is asked for or comes free: what it says may change meanwhile. When
		// it says nothing as one comes free (it throws), what it said last holds.
		// The lists make their first piece of memory at once on Windows, which can fail.
		explicit FFairTurns(std::function<FTurnRules()> InRules) noexcept(std::is_nothrow_default_constructible_v<FHolders> && std::is_nothrow_default_constructible_v<std::list<FWaiter*>>)
			: Rules(std::move(InRules))
		{
		}
		FFairTurns(const FFairTurns&) = delete;
		FFairTurns& operator=(const FFairTurns&) = delete;
		FFairTurns(FFairTurns&&) = delete;
		FFairTurns& operator=(FFairTurns&&) = delete;
		~FFairTurns() = default;

		// Waits for a turn for `Holder`, `Patience` at the most (0: takes one that is free, or none). `HasGone`, when given,
		// is asked now and then while it waits, never with the lock held.
		ECame Take(const FTurnHolder& Holder, std::chrono::milliseconds Patience, bool (*HasGone)() noexcept = nullptr);
		// Takes one whatever the rules say, without waiting.
		void TakeAnyway(const FTurnHolder& Holder);
		// Takes one for a holder that has none, whatever the rules say of all and of each: so those who hold many cannot keep
		// others from their first. False when they have one, or are of a group and there is none for it (MostOfGroup, MostWithFirst):
		// whoever has any number of names would else have as many first turns.
		bool TakeFirst(const FTurnHolder& Holder);
		// Gives back a turn that was Mine, or taken anyway.
		void Leave(int64_t Holder) noexcept;

		// How many turns are held now, and how many wait for one.
		int Held();
		int Waiting();
		// For tests: how many holders and groups something is kept of now.
		size_t Holders();

	private:
		struct FCount
		{
			int Held = 0;
			int Waiting = 0;
		};
		using FGroups = std::map<int64_t, FCount>;
		struct FHolder : FCount
		{
			std::optional<FGroups::iterator> Group{}; // there for as long as any holder of it is
		};
		struct FWaiter
		{
			explicit FWaiter(FHolder* InWho) noexcept
				: Who(InWho)
			{
			}
			FWaiter(const FWaiter&) = delete;
			FWaiter& operator=(const FWaiter&) = delete;
			FWaiter(FWaiter&&) = delete;
			FWaiter& operator=(FWaiter&&) = delete;
			~FWaiter() = default;

			FHolder* Who;
			bool bMine = false; // handed over: it holds a turn, and is out of the line
			std::condition_variable Called{};
		};
		using FHolders = std::map<int64_t, FHolder>;

		FHolders::iterator Find(const FTurnHolder& Holder);
		static bool MayHaveMore(const FTurnRules& Now, const FHolder& Who) noexcept;
		static bool MayWait(const FTurnRules& Now, const FHolder& Who) noexcept;
		void Give(FHolder& Who) noexcept;
		static void CountWaiting(FHolder& Who, int Change) noexcept;
		const FTurnRules& RulesNow();
		[[nodiscard]] int Waiters() const;
		void HandOver() noexcept;
		void ForgetIfIdle(FHolders::iterator Who) noexcept;

		const std::function<FTurnRules()> Rules;
		std::mutex Mutex{};     // of all below
		FTurnRules LastRules{}; // what was said last
		FHolders ByHolder{};
		FGroups ByGroup{};
		std::list<FWaiter*> Line{}; // the first come first
		int AllHeld = 0;
	};
} // namespace Strata::Core
