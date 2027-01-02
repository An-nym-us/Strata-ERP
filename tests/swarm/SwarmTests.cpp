// A server's place among those that work with one database: which is the Dom, which Sub moves up, who is taken out and when, and
// that no two ever plan at once, whatever happens to them.
#include "swarm/Swarm.h"
#include "Harness.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "storage/Store.h"
#include "worlds/ServersWorld.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <stop_token>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;
using namespace Strata::Core;

namespace
{
	using std::chrono::milliseconds;

	// One server of a database: its connection, and its place among the others.
	struct FOneServer
	{
		std::unique_ptr<IStore> Store;
		FSwarm Swarm;
		FSwarm::FInTransaction InTransaction = [this](const std::function<void(IStore&)>& Work)
		{ InTransactionOf(*Store, Work); };

		explicit FOneServer(IStore& Of, milliseconds BeatEvery = milliseconds(0), milliseconds SilentAfter = AnHour)
			: Store(Of.Connect()), Swarm(BeatEvery, SilentAfter)
		{
		}
		FOneServer(const FOneServer&) = delete;
		FOneServer& operator=(const FOneServer&) = delete;
		FOneServer(FOneServer&&) = delete;
		FOneServer& operator=(FOneServer&&) = delete;
		~FOneServer() = default;

		void Beat()
		{
			Swarm.Beat(InTransaction);
		}
		void Leave()
		{
			Swarm.Leave(InTransaction);
		}
		// Whether it is the Dom now.
		bool IsDom()
		{
			bool bFirst = false;
			InTransactionOf(*Store, [&](IStore& Own)
			{ bFirst = Swarm.HoldFirstPlace(Own); });
			return bFirst;
		}
	};

	// A database, and the list of its servers as it is seen from outside.
	struct FServersWorld
	{
		const std::string Where = Storage("servers");
		const std::unique_ptr<IStore> Store = MakeStore(Where);

		FServersWorld() = default;
		FServersWorld(const FServersWorld&) = delete;
		FServersWorld& operator=(const FServersWorld&) = delete;
		FServersWorld(FServersWorld&&) = delete;
		FServersWorld& operator=(FServersWorld&&) = delete;
		~FServersWorld() = default;

		[[nodiscard]] FStrings Listed() const
		{
			return ServersListed(Where, *Store);
		}
		// One that was there and is silent for hours.
		void AddSilent(const std::string& Mark) const
		{
			InTransactionOf(*Store, [&](IStore& Own)
			{ Own.JoinServers(Mark); });
			SetLastBeat(Where, *Store, Mark, TwoHours);
		}
	};

	void PlaceTests()
	{
		Run("swarm: one server is the Dom at once after joining; of two the first alone, also when the Sub asks first, and the Sub once it left", []
		{
			const FServersWorld World;
			FOneServer One(*World.Store, AnHour);
			FOneServer Two(*World.Store, AnHour);
			CHECK(!One.IsDom()); // it has not joined
			One.Leave();         // nor is there anything to leave
			One.Beat();
			CHECK(One.IsDom());
			Two.Beat();
			CHECK(!Two.IsDom());
			CHECK(One.IsDom() && !Two.IsDom());
			const FStrings Both = World.Listed();
			CHECK(Both.size() == 2 && Both.at(0).size() == 32 && Both.at(1).size() == 32 && Both.at(0) != Both.at(1));
			One.Leave();
			CHECK(!One.IsDom() && Two.IsDom());
			CHECK_EQ(World.Listed(), FStrings{Both.at(1)});
		});
		Run("swarm: a server beats when its time has come, and not before", []
		{
			const FServersWorld World;
			FOneServer Seldom(*World.Store, AnHour);
			FOneServer Often(*World.Store);
			Seldom.Beat();
			Often.Beat();
			const FStrings Both = World.Listed();
			for (const std::string& Mark : Both)
			{
				SetLastBeat(World.Where, *World.Store, Mark, TwoHours);
			}
			Seldom.Beat();
			Often.Beat();
			InTransactionOf(*World.Store, [](IStore& Own)
			{ Own.RemoveSilentServers(AnHour.count()); });
			CHECK_EQ(World.Listed(), FStrings{Both.at(1)});
		});
		Run("swarm: a Dom that was taken out comes back as the last Sub, with a new mark, and the next one is the Dom meanwhile", []
		{
			const FServersWorld World;
			FOneServer One(*World.Store);
			FOneServer Two(*World.Store);
			FOneServer Three(*World.Store);
			One.Beat();
			Two.Beat();
			Three.Beat();
			const FStrings Before = World.Listed();
			SetLastBeat(World.Where, *World.Store, Before.at(0), TwoHours);
			InTransactionOf(*World.Store, [](IStore& Own)
			{ Own.RemoveSilentServers(AnHour.count()); });
			CHECK(!One.IsDom() && !Three.IsDom() && Two.IsDom());
			One.Beat();
			const FStrings After = World.Listed();
			CHECK(After.size() == 3 && After.at(0) == Before.at(1) && After.at(1) == Before.at(2) && After.at(2) != Before.at(0));
			CHECK(!One.IsDom() && !Three.IsDom() && Two.IsDom());
			Two.Leave();
			Three.Leave();
			CHECK(One.IsDom());
		});
		Run("swarm: whether a server that lost the answer to its joining is on the list is found out by its next beat, and it is there once", []
		{
			const FServersWorld World;
			FOneServer One(*World.Store, AnHour);
			CHECK_ERROR("nothing was saved", One.Swarm.Beat(Throwing<void>(FError("nothing was saved"))));
			CHECK(World.Listed().empty());
			One.Beat();
			CHECK(One.IsDom());
			FOneServer Two(*World.Store, AnHour);
			CHECK_ERROR("the answer was lost", Two.Swarm.Beat([&](const std::function<void(IStore&)>& Work)
			{
				Two.InTransaction(Work);
				throw FError("the answer was lost");
			}));
			const FStrings Joined = World.Listed();
			CHECK_EQ(Joined.size(), size_t{2});
			Two.Beat();
			CHECK_EQ(World.Listed(), Joined);
			One.Leave();
			CHECK(Two.IsDom());
		});
	}

	void SilentTests()
	{
		static constexpr milliseconds Short(300);
		Run("swarm: a server takes out silent ones only once it has beaten long enough without a gap", []
		{
			const FServersWorld World;
			World.AddSilent("gone");
			FOneServer Patient(*World.Store);
			Patient.Beat();
			Patient.Beat();
			CHECK_EQ(World.Listed().size(), size_t{2}); // an hour is not over
			Patient.Leave();
			FOneServer One(*World.Store, milliseconds(0), Short);
			const auto Began = std::chrono::steady_clock::now();
			One.Beat();
			CHECK(!One.IsDom());
			CHECK(Becomes([&]
			{ One.Beat(); return World.Listed().size() == 1; }));
			CHECK(std::chrono::steady_clock::now() - Began >= Short);
			CHECK(One.IsDom());
			// It is taken out itself: from its coming back on it has to beat as long again.
			const std::string Mine = World.Listed().at(0);
			World.AddSilent("gone too");
			InTransactionOf(*World.Store, [&](IStore& Own)
			{ Own.LeaveServers(Mine); });
			One.Beat();
			One.Beat();
			CHECK(World.Listed().size() == 2 && World.Listed().at(0) == "gone too");
		});
		Run("swarm: when all were silent at once, as with the database away, nobody is taken out and all keep their places", []
		{
			const FServersWorld World;
			FOneServer One(*World.Store, milliseconds(0), Short);
			FOneServer Two(*World.Store, milliseconds(0), Short);
			One.Beat();
			Two.Beat();
			World.AddSilent("gone");
			CHECK(Becomes([&] // from then on they take out who is silent
			{ One.Beat(); Two.Beat(); return World.Listed().size() == 2 && std::ranges::count(World.Listed(), "gone") == 0; }));
			const FStrings Both = World.Listed();
			std::this_thread::sleep_for(Short + milliseconds(100));
			const auto BeatsAfterSilence = [&](FOneServer& Each)
			{
				for (const std::string& Mark : Both)
				{
					SetLastBeat(World.Where, *World.Store, Mark, TwoHours);
				}
				Each.Beat();
				CHECK_EQ(World.Listed(), Both);
			};
			BeatsAfterSilence(Two);
			BeatsAfterSilence(One);
			CHECK(One.IsDom() != Two.IsDom());
		});
		Run("swarm: a server that had to wait for long before it could take out silent ones takes out nobody", []
		{
			const FServersWorld World;
			FOneServer One(*World.Store, milliseconds(0), Short);
			World.AddSilent("gone");
			CHECK(Becomes([&]
			{ One.Beat(); return World.Listed().size() == 1; }));
			World.AddSilent("silent");
			int Transactions = 0;
			One.Swarm.Beat([&](const std::function<void(IStore&)>& Work)
			{
				if (++Transactions == 2) // the first says that it lives
				{
					std::this_thread::sleep_for(Short + milliseconds(100));
				}
				One.InTransaction(Work);
			});
			CHECK_EQ(World.Listed().size(), size_t{2});
			CHECK(Becomes([&]
			{ One.Beat(); return World.Listed().size() == 1; }));
		});
	}

	// ---- no two ever plan at once ----

	constexpr int LongestStill = 200; // milliseconds a server may stand still in a transaction, in the test below

	// From one moment to another, by this program's clock.
	struct FTimeBetween
	{
		std::chrono::steady_clock::time_point From;
		std::chrono::steady_clock::time_point Until;
	};

	// When the servers of the test below were told that they are the Dom, and when they planned. A turn that was saved was planned
	// in a transaction that lived from when its Dom was told yes until it sent its commit: nobody may have asked and been told yes
	// within that time. Nothing is let pass here.
	class FTimesPlanned
	{
	public:
		FTimesPlanned() = default;
		FTimesPlanned(const FTimesPlanned&) = delete;
		FTimesPlanned& operator=(const FTimesPlanned&) = delete;
		FTimesPlanned(FTimesPlanned&&) = delete;
		FTimesPlanned& operator=(FTimesPlanned&&) = delete;
		~FTimesPlanned() = default;

		// A Dom was told yes: when it asked, and when it knew.
		void NoteYes(const FTimeBetween& Asking)
		{
			const std::scoped_lock<std::mutex> Lock(Guard);
			Yeses.push_back(Asking);
		}
		// A turn was saved: from when its Dom knew to when it was about to commit.
		void NoteSaved(const FTimeBetween& Planning)
		{
			const std::scoped_lock<std::mutex> Lock(Guard);
			Saved.push_back(Planning);
		}
		// How often one was told yes while another certainly was the Dom. To be asked when all servers have ended.
		[[nodiscard]] int64_t YesesWithinATurn()
		{
			const std::scoped_lock<std::mutex> Lock(Guard);
			int64_t Out = 0;
			for (const FTimeBetween& Turn : Saved)
			{
				Out += std::ranges::count_if(Yeses, [&](const FTimeBetween& Yes) noexcept
				{ return Yes.From > Turn.From && Yes.Until < Turn.Until; });
			}
			return Out;
		}

	private:
		std::mutex Guard{};
		std::vector<FTimeBetween> Yeses{};
		std::vector<FTimeBetween> Saved{};
	};

	// What the servers of the test below do together, and what they saw. A Dom takes a key that it keeps to its end. When that is
	// not free, PostgreSQL is asked who keeps it; one whose transaction is over is let pass, as its keys are freed a moment later.
	struct FWildTurns
	{
		FWildTurns(std::string InWhere, IStore& InOf) noexcept
			: Where(std::move(InWhere)), Of(InOf)
		{
		}
		FWildTurns(const FWildTurns&) = delete;
		FWildTurns& operator=(const FWildTurns&) = delete;
		FWildTurns(FWildTurns&&) = delete;
		FWildTurns& operator=(FWildTurns&&) = delete;
		~FWildTurns() = default;

		std::string Where;
		IStore& Of;
		st_id Counter = 0;               // the row that says which turn is planned next
		std::atomic<bool> bWild{true};   // they freeze, leave and lose their connections
		std::atomic<int> Planned{0};     // turns whose saving was confirmed
		std::atomic<int> KeyNotFree{0};  // times a Dom found the key taken; each is one of the three that follow
		std::atomic<int> Overlaps{0};    // by one that planned, while this Dom did
		std::atomic<int> KeeperOver{0};  // by one whose transaction was over: let pass
		std::atomic<int> DomOver{0};     // by whomever, but PostgreSQL had ended this Dom's own transaction: let pass
		std::atomic<int> FrozeAtWork{0}; // times one stood still for too long while it planned
		std::atomic<int> LongTurns{0};   // turns that were saved though the others had long missed their Dom's beat
		std::atomic<uint32_t> Doms{0};   // which of them have planned, a bit each
		FTimesPlanned Times{};
	};

	// One server that joins, beats, plans, freezes, leaves, loses its connection and comes back, as chance has it.
	class FWildServer
	{
	public:
		FWildServer(FWildTurns& InShared, uint32_t InNumber, uint64_t Seed)
			: Shared(InShared), Number(InNumber), Chances(Seed + InNumber), Beside(InShared.Where)
		{
		}
		FWildServer(const FWildServer&) = delete;
		FWildServer& operator=(const FWildServer&) = delete;
		FWildServer(FWildServer&&) = delete;
		FWildServer& operator=(FWildServer&&) = delete;
		~FWildServer() = default;

		void Work(const std::stop_token& Over)
		{
			while (!Over.stop_requested())
			{
				try
				{
					Round();
				}
				catch (const std::exception&) // its connection was ended, by the test or by the limit
				{
					Store.reset();
				}
				std::this_thread::sleep_for(milliseconds(UpTo(20)));
			}
		}

	private:
		int UpTo(int Most)
		{
			return std::uniform_int_distribution<int>(0, Most)(Chances);
		}
		bool HappensOnceIn(int Times)
		{
			return UpTo(Times - 1) == 0 && Shared.bWild;
		}
		// Often longer than PostgreSQL lets it stand still, and than the others wait for its beat.
		bool Freezes(int Times)
		{
			const bool bFreezes = HappensOnceIn(Times);
			if (bFreezes)
			{
				std::this_thread::sleep_for(milliseconds(100 + UpTo(600)));
			}
			return bFreezes;
		}
		void Round()
		{
			if (!Store)
			{
				Store = Shared.Of.Connect();
			}
			const FSwarm::FInTransaction InTransaction = [this](const std::function<void(IStore&)>& Work)
			{
				InTransactionOf(*Store, [&](IStore& Own)
				{ Work(Own); Freezes(30); });
			};
			if (!Swarm || HappensOnceIn(40)) // one that crashed, and was started anew
			{
				Swarm.emplace(milliseconds(50), milliseconds(300));
			}
			if (HappensOnceIn(40))
			{
				Swarm->Leave(InTransaction);
			}
			Swarm->Beat(InTransaction);
			Freezes(30);
			Plan();
		}
		// Plans the next turn, when this server is the Dom.
		void Plan()
		{
			using FClock = std::chrono::steady_clock;
			std::optional<FTimeBetween> Planning;
			const bool bLong = HappensOnceIn(4);
			InTransactionOf(*Store, [&](IStore& Own)
			{
				const FClock::time_point Asked = FClock::now();
				if (!Swarm->HoldFirstPlace(Own))
				{
					return;
				}
				const FClock::time_point Told = FClock::now();
				Shared.Times.NoteYes({.From = Asked, .Until = Told});
				const FVal Turn = Own.Read("counter", {Shared.Counter}, {"turn"}).at(0).at(0);
				Own.Insert("planned", {{"turn", Turn}}, {}); // before the key is asked for: PostgreSQL then knows it as one that writes
				LookForAnother(Own);
				std::this_thread::sleep_for(milliseconds(20 + UpTo(20))); // long enough for another to come upon it
				// Longer than the others wait for its beat, and never standing still for so long that it is ended for it.
				for (int Piece = 0; bLong && Piece < 8; ++Piece)
				{
					std::this_thread::sleep_for(milliseconds(LongestStill / 3));
					std::ignore = Own.ClockMicros();
				}
				const bool bFroze = Freezes(12);
				Own.Update("counter", {Shared.Counter}, {{"turn", FVal::OfInt(Turn.IntValue + 1)}});
				const bool bFrozeLast = Freezes(12); // between the last it writes and its saving
				Shared.FrozeAtWork += static_cast<int>(bFroze || bFrozeLast);
				Planning = {.From = Told, .Until = FClock::now()};
			});
			if (Planning)
			{
				Shared.Times.NoteSaved(*Planning);
				++Shared.Planned;
				Shared.LongTurns += static_cast<int>(bLong);
				Shared.Doms |= 1U << Number;
			}
		}
		// Takes the key of who plans, and says what it means when that is not free.
		void LookForAnother(IStore& Own)
		{
			if (Own.TakeKeyIfFree("who plans"))
			{
				return;
			}
			++Shared.KeyNotFree;
			const bool bAnotherPlans = Beside.IsNameKeptByOneThatRuns();
			try
			{
				std::ignore = Own.ClockMicros(); // asked last: this one's own transaction was there all the while
			}
			catch (const std::exception&)
			{
				++Shared.DomOver;
				throw;
			}
			++(bAnotherPlans ? Shared.Overlaps : Shared.KeeperOver);
		}

		FWildTurns& Shared;
		const uint32_t Number;
		std::mt19937_64 Chances;
		FAskedBeside Beside;
		std::unique_ptr<IStore> Store{};
		std::optional<FSwarm> Swarm{};
	};

	// Ends one of the storage's connections, whichever: its transaction is taken back.
	void EndOneConnection(const std::string& Where)
	{
		RunByHand(Where, "DO $$ BEGIN PERFORM pg_terminate_backend(pid) FROM (SELECT pid FROM pg_stat_activity "
		                 "WHERE application_name = 'strata:' || current_schema() AND pid <> pg_backend_pid() ORDER BY random() LIMIT 1) one; END $$");
	}

	// The turns that were planned, in order, as the database has them.
	std::vector<int64_t> TurnsPlanned(IStore& Store)
	{
		std::vector<int64_t> Out;
		for (const std::vector<FVal>& Row : Store.Read("planned", Store.Search("planned", {}, {}), {"turn"}))
		{
			Out.push_back(Row.at(0).IntValue);
		}
		return Sorted(std::move(Out));
	}

	// In memory nothing ends a transaction that stands still, and whoever joins does not wait: this is PostgreSQL's alone.
	void NeverTwoTests()
	{
		Run("swarm: whatever servers do at whatever moment, no two ever plan at once, each turn is planned once, and turns go on being planned", []
		{
			if (!OnPostgres())
			{
				Skip("servers beside each other are PostgreSQL's");
				return;
			}
			const std::string Given = EnvironmentValue("STRATA_TEST_SEED"); // the one a failure named
			const uint64_t Seed = Given.empty() ? uint64_t{std::random_device{}()} : std::stoull(Given);
			const int FailedBefore = GFailed;
			const FServersWorld World;
			const auto OneNumber = [](const char* Name)
			{ return FColumnSpec{.Name = Name, .Type = ST_F_INT, .bRequired = false, .Digits = -1, .Formerly = {}}; };
			World.Store->EnsureTable("counter", {OneNumber("turn")});
			World.Store->EnsureTable("planned", {OneNumber("turn")});
			FWildTurns Shared(World.Where, *World.Store);
			InTransactionOf(*World.Store, [&](IStore& Own)
			{ Shared.Counter = Own.Insert("counter", {{"turn", FVal::OfInt(0)}}, {}); });
			EndServersIdleAfter(LongestStill);
			{
				std::vector<std::unique_ptr<FWildServer>> Servers;
				for (uint32_t Number = 0; Number < 6; ++Number)
				{
					Servers.push_back(std::make_unique<FWildServer>(Shared, Number, Seed));
				}
				std::vector<std::jthread> Threads;
				for (const std::unique_ptr<FWildServer>& Server : Servers)
				{
					Threads.emplace_back([&Server](const std::stop_token& Over)
					{ Server->Work(Over); });
				}
				const auto Until = std::chrono::steady_clock::now() + std::chrono::seconds(6);
				int Looks = 0;
				CHECK(Becomes([&]
				{
					if (++Looks % 50 == 0)
					{
						EndOneConnection(World.Where);
					}
					return std::chrono::steady_clock::now() >= Until && Shared.Planned >= 20 && Shared.FrozeAtWork >= 3 && Shared.LongTurns >= 3 && std::popcount(Shared.Doms.load()) >= 3;
				}));
				// What went wrong until here holds nobody up for good.
				EndServersIdleAfter(10000);
				Shared.bWild = false;
				CHECK(Becomes([&, Wanted = Shared.Planned + 10]() noexcept
				{ return Shared.Planned >= Wanted; }));
			}
			CHECK_EQ(Shared.Overlaps.load(), 0);
			const int64_t Within = Shared.Times.YesesWithinATurn();
			CHECK_EQ(Within, int64_t{0});
			const std::unique_ptr<IStore> Fresh = World.Store->Connect(); // the first may have been ended
			const std::vector<int64_t> Turns = TurnsPlanned(*Fresh);
			std::vector<int64_t> OnceEach(Turns.size());
			std::ranges::generate(OnceEach, [Next = int64_t{0}]() mutable noexcept
			{ return Next++; });
			CHECK_EQ(Show(Turns), Show(OnceEach));
			CHECK(std::cmp_greater_equal(Turns.size(), Shared.Planned.load())); // one whose saving was not confirmed may be there
			if (GFailed != FailedBefore || !Given.empty())
			{
				std::cout << "  beside: " << Turns.size() << " turns; the key was not free " << Shared.KeyNotFree << " times: " << Shared.Overlaps << " by another that planned, "
						  << Shared.KeeperOver << " by one that was over, " << Shared.DomOver << " asked by one that was over; " << Within
						  << " times told yes within another's turn; again with STRATA_TEST_SEED=" << Seed << "\n";
			}
		});
	}

	void SwarmSwarmTestsEach()
	{
		PlaceTests();
		SilentTests();
		NeverTwoTests();
	}
} // namespace

extern const FArea SwarmSwarmTests;
constinit const FArea SwarmSwarmTests("swarm", {}, SwarmSwarmTestsEach);
