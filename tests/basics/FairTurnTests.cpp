// Turns at something there is only so much of (src/basics/FairTurns.h): who waits longest is next, whoever has all of their
// own is passed over, and one that waits in vain leaves nothing behind.
#include "Harness.h"
#include "Strata/Sdk.h"
#include "basics/FairTurns.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <thread>
#include <vector>

using namespace Strata;
using Core::ECame;

namespace
{
	constexpr std::chrono::hours Unhurried{10};
	constexpr std::chrono::milliseconds AtOnce{0};

	// Somebody who waits for a turn on a thread of their own; made only once they are in the line.
	struct FInLine
	{
		FInLine(Core::FFairTurns& Turns, const Core::FTurnHolder& Holder)
		{
			const int Before = Turns.Waiting();
			Thread = std::jthread([this, &Turns, Holder]
			{ bHas = Turns.Take(Holder, Unhurried) == ECame::Mine; });
			CHECK(Becomes([&]
			{ return Turns.Waiting() == Before + 1; }));
		}
		~FInLine() = default; // once whoever waits has the turn
		FInLine(const FInLine&) = delete;
		FInLine& operator=(const FInLine&) = delete;
		FInLine(FInLine&&) = delete;
		FInLine& operator=(FInLine&&) = delete;
		bool Gets()
		{
			return Becomes([this]() noexcept
			{ return bHas.load(); });
		}
		std::atomic<bool> bHas{false};
		std::jthread Thread{}; // last: it is waited for before what it uses goes
	};

	void FairTurnTests()
	{
		Run("fair turns: whoever waits longest is next, and one who comes later overtakes nobody", []
		{
			std::atomic<int> Most{1};
			Core::FFairTurns Turns([&]() noexcept
			{ return Core::FTurnRules{.Most = Most}; });
			CHECK(Turns.Take(1, AtOnce) == ECame::Mine);
			CHECK_EQ(Turns.Held(), 1);
			{
				FInLine First(Turns, 2);
				FInLine Second(Turns, 3);
				FInLine Third(Turns, 4);
				FInLine Fourth(Turns, 5);
				CHECK(Turns.Take(6, AtOnce) == ECame::Late);
				Turns.Leave(1);
				CHECK(First.Gets());
				CHECK(!Second.bHas && !Third.bHas && !Fourth.bHas);
				CHECK_EQ(Turns.Waiting(), 3);
				CHECK(Turns.Take(6, AtOnce) == ECame::Late); // handed over, not left lying
				Most = 3;                                    // more there are from now on: the next one that is given back brings two in
				Turns.Leave(2);
				CHECK(Second.Gets() && Third.Gets() && Fourth.Gets());
				CHECK_EQ(Turns.Held(), 3);
				for (const int64_t Holder : {3, 4, 5})
				{
					Turns.Leave(Holder);
				}
			}
			CHECK_EQ(Turns.Held(), 0);
			CHECK_EQ(Turns.Holders(), size_t{0});
		});

		Run("fair turns: whoever has all of their own waits, while those behind them are let past", []
		{
			Core::FFairTurns Turns([]() noexcept
			{ return Core::FTurnRules{.Most = 3, .MostEach = 2}; });
			CHECK(Turns.Take(1, AtOnce) == ECame::Mine && Turns.Take(1, AtOnce) == ECame::Mine);
			{
				FInLine Greedy(Turns, 1);
				CHECK(Turns.Take(2, AtOnce) == ECame::Mine); // the third there is: not kept for the one who waits
				FInLine Behind(Turns, 3);
				Turns.Leave(2);
				CHECK(Behind.Gets());
				CHECK(!Greedy.bHas);
				Turns.Leave(1);
				CHECK(Greedy.Gets());
				Turns.Leave(1);
				Turns.Leave(1);
				Turns.Leave(3);
			}
			Turns.TakeAnyway(1);
			Turns.TakeAnyway(1);
			Turns.TakeAnyway(1); // more than there are for them
			CHECK_EQ(Turns.Held(), 3);
			CHECK(Turns.Take(1, AtOnce) == ECame::Late);
			Turns.Leave(1);
			CHECK(Turns.Take(1, AtOnce) == ECame::Late); // two are theirs still
			Turns.Leave(1);
			CHECK(Turns.Take(1, AtOnce) == ECame::Mine);
			Turns.Leave(1);
			Turns.Leave(1);
			CHECK_EQ(Turns.Holders(), size_t{0});
		});

		Run("fair turns: whoever has none gets a first one though others have them all, and no second", []
		{
			Core::FFairTurns Turns([]() noexcept
			{ return Core::FTurnRules{.Most = 2}; });
			Turns.TakeAnyway(1);
			Turns.TakeAnyway(1);
			CHECK(!Turns.TakeFirst(1));
			CHECK(Turns.TakeFirst(2) && !Turns.TakeFirst(2));
			CHECK_EQ(Turns.Held(), 3);
			for (const int64_t Who : {1, 1, 2})
			{
				Turns.Leave(Who);
			}
			CHECK(Turns.Held() == 0 && Turns.Holders() == 0);
		});

		Run("fair turns: holders of one group have so many together, the last quarter for those who have none, whatever another group does", []
		{
			Core::FFairTurns Turns([]() noexcept
			{ return Core::FTurnRules{.MostEach = 5, .MostOfGroup = 8, .MostWaitingOfGroup = 1}; });
			constexpr int64_t Group = 9;
			const auto Takes = [&](int64_t Number, int64_t Of)
			{ return Turns.Take({Number, Of}, AtOnce) == ECame::Mine; };
			for (int Index = 0; Index < 5; ++Index)
			{
				CHECK(Takes(1, Group));
			}
			CHECK(Takes(2, Group) && !Takes(2, Group)); // six of eight: the last two are for others
			CHECK(Takes(3, Group) && Takes(4, Group) && !Takes(5, Group));
			CHECK(Takes(5, 10) && Takes(6, 0) && Takes(9, 0)); // another group, and holders of none, one with the group's own number
			{
				FInLine Waits(Turns, {2, Group});
				CHECK(Turns.Take({3, Group}, Unhurried) == ECame::Full); // one of the group waits
				Turns.Leave(3);
				Turns.Leave(4);
				CHECK_EQ(Turns.Waiting(), 1); // six are held still
				Turns.Leave(1);
				CHECK(Waits.Gets());
			}
			CHECK(Turns.Take({3, Group}, std::chrono::milliseconds(1)) == ECame::Mine);
			CHECK(Turns.Take({3, Group}, std::chrono::milliseconds(1)) == ECame::Late); // it waited: the place in the line came free with the turn
			for (const int64_t Number : {1, 1, 1, 1, 2, 2, 3, 5, 6, 9})
			{
				Turns.Leave(Number);
			}
			CHECK(Turns.Held() == 0 && Turns.Holders() == 0);
		});

		Run("fair turns: a first turn beyond all there are is given to one of a group only while its group, and all together, have room for it", []
		{
			Core::FFairTurns Turns([]() noexcept
			{ return Core::FTurnRules{.Most = 1, .MostOfGroup = 2, .MostWithFirst = 3}; });
			CHECK(Turns.TakeFirst({1, 9}) && Turns.TakeFirst({2, 9}) && !Turns.TakeFirst({3, 9}));
			CHECK(Turns.TakeFirst({4, 10}) && !Turns.TakeFirst({5, 11}));
			CHECK(Turns.TakeFirst(6) && !Turns.TakeFirst(6)); // whoever is of no group gets one all the same
			CHECK_EQ(Turns.Holders(), size_t{6});             // four of them and two groups: of who got none nothing is kept
			for (const int64_t Number : {1, 2, 4, 6})
			{
				Turns.Leave(Number);
			}
			CHECK_EQ(Turns.Holders(), size_t{0});
		});

		Run("fair turns: only so many wait, and one that gives up, or whose asker went, leaves the line", []
		{
			Core::FFairTurns Turns([]() noexcept
			{ return Core::FTurnRules{.MostEach = 1, .MostWaiting = 2, .MostWaitingEach = 1}; });
			for (const int64_t Holder : {1, 2, 3})
			{
				CHECK(Turns.Take(Holder, AtOnce) == ECame::Mine);
			}
			CHECK(Turns.Take(1, std::chrono::milliseconds(1)) == ECame::Late);
			CHECK(Turns.Take(1, Unhurried, []() noexcept
			{ return true; }) == ECame::Gone);
			CHECK_EQ(Turns.Waiting(), 0);
			{
				FInLine One(Turns, 1);
				CHECK(Turns.Take(1, Unhurried) == ECame::Full); // of one's own
				FInLine Two(Turns, 2);
				CHECK(Turns.Take(3, Unhurried) == ECame::Full); // of all
				Turns.Leave(1);
				Turns.Leave(2);
				CHECK(One.Gets() && Two.Gets());
			}
			// Whose asker is still there waits on, however often that is asked.
			static std::atomic<int> TimesAsked{0};
			ECame Came = ECame::Late;
			std::thread Waits([&]
			{
				Came = Turns.Take(3, Unhurried, []() noexcept
				{ ++TimesAsked; return false; });
			});
			CHECK(Becomes([]() noexcept
			{ return TimesAsked >= 2; }));
			Turns.Leave(3);
			Waits.join();
			CHECK(Came == ECame::Mine);
			Turns.Leave(3);
			Turns.Leave(1);
			Turns.Leave(2);
			CHECK_EQ(Turns.Held(), 0);
			CHECK_EQ(Turns.Holders(), size_t{0});
		});

		Run("fair turns: many threads on few turns: never more than there are, all served, and the count is right at the end", []
		{
			Core::FFairTurns Turns([]() noexcept
			{ return Core::FTurnRules{.Most = 3, .MostEach = 2}; });
			std::atomic<int> Inside{0};
			std::atomic<int> MostInside{0};
			std::atomic<int> Served{0};
			std::vector<std::thread> Threads;
			Threads.reserve(16);
			for (int64_t Index = 0; Index < 16; ++Index)
			{
				Threads.emplace_back([&, Holder = Index % 5]
				{
					for (int Time = 0; Time < 500; ++Time)
					{
						if (Turns.Take(Holder, Unhurried) == ECame::Mine)
						{
							const int Now = ++Inside;
							for (int Most = MostInside; Now > Most && !MostInside.compare_exchange_weak(Most, Now);)
							{
							}
							++Served;
							--Inside;
							Turns.Leave(Holder);
						}
					}
				});
			}
			for (std::thread& Thread : Threads)
			{
				Thread.join();
			}
			CHECK_EQ(Served.load(), 16 * 500);
			CHECK(MostInside <= 3);
			CHECK(Turns.Held() == 0 && Turns.Waiting() == 0 && Turns.Holders() == 0);
		});

		Run("fair turns: when the rules throw as a turn comes free, it goes to the next by what they said last", []
		{
			std::atomic<bool> bSaying{true};
			Core::FFairTurns Turns([&]
			{
				if (!bSaying)
				{
					throw FError("the rules cannot be read");
				}
				return Core::FTurnRules{.Most = 1};
			});
			CHECK(Turns.Take(1, AtOnce) == ECame::Mine);
			{
				FInLine First(Turns, 2);
				FInLine Second(Turns, 3);
				bSaying = false;
				Turns.Leave(1);
				CHECK(First.Gets());
				CHECK_EQ(Turns.Held(), 1); // one at a time still
				CHECK_EQ(Turns.Waiting(), 1);
				Turns.Leave(2);
				CHECK(Second.Gets());
				Turns.Leave(3);
			}
			CHECK(Turns.Held() == 0 && Turns.Holders() == 0);
		});

		Run("fair turns: whoever has none gives none back", []
		{
			Core::FFairTurns Turns([]() noexcept
			{ return Core::FTurnRules{.Most = 1}; });
			Turns.Leave(7); // never heard of
			CHECK_EQ(Turns.Held(), 0);
			CHECK(Turns.Take(1, AtOnce) == ECame::Mine);
			{
				FInLine Next(Turns, 2);
				Turns.Leave(2); // waits, and has none yet
				CHECK_EQ(Turns.Held(), 1);
				CHECK_EQ(Turns.Waiting(), 1);
				Turns.Leave(1);
				CHECK(Next.Gets());
				Turns.Leave(2);
			}
			CHECK(Turns.Held() == 0 && Turns.Holders() == 0);
		});
	}

	void BasicsFairTurnTestsEach()
	{
		FairTurnTests();
	}
} // namespace

extern const FArea BasicsFairTurnTests;
constinit const FArea BasicsFairTurnTests("fair turns", {}, BasicsFairTurnTestsEach);
