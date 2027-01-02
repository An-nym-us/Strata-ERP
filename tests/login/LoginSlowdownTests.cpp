// Wrong passwords as they are counted in the database: by several servers of it, after one was started anew, when what the login
// did is taken back, and when they cannot be counted. How long they make anybody wait is in LoginTests.cpp.
#include "login/LoginSlowdown.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Sdk.h"
#include "basics/Addresses.h"
#include "basics/Crypto.h"
#include "basics/WorkMeasure.h"
#include "records/Environment.h"
#include "server/RedisBridge.h"
#include "storage/Store.h"
#include "worlds/LoginWorld.h"
#include "worlds/PretendRedis.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using namespace Strata;
using Core::Auth::EOutcome;
using Core::Auth::FLoginSlowdown;

namespace
{
	// Who tries a password at what: `Known` and `From` as FLoginSlowdown::Check takes them.
	struct FTrier
	{
		std::string Key;
		st_id Known = 0;
		std::string From{};
	};

	// Two servers of the world's database, by its clock.
	struct FTwoServers
	{
		FLoginWorld World{};
		FLoginSlowdown First;
		FLoginSlowdown Second;

		FTwoServers() noexcept(false)
			: First(Clock(), Sleep()), Second(Clock(), Sleep())
		{
		}
		FTwoServers(const FTwoServers&) = delete;
		FTwoServers& operator=(const FTwoServers&) = delete;
		FTwoServers(FTwoServers&&) = delete;
		FTwoServers& operator=(FTwoServers&&) = delete;
		~FTwoServers() = default;
		[[nodiscard]] std::function<double()> Clock()
		{
			return [this]() noexcept
			{ return World.Time; };
		}
		[[nodiscard]] std::function<void(double)> Sleep()
		{
			return [this](double Wait)
			{
				World.Waits.push_back(Wait);
				World.Time += Wait;
			};
		}
		// How long this attempt, which comes out so, had to wait at the server; none when it waited for nothing.
		double WaitOf(FLoginSlowdown& Server, const FTrier& Who, EOutcome Outcome)
		{
			World.Waits.clear();
			CHECK(Server.Check(Who.Key, Who.Known, Who.From, [Outcome]() noexcept
			{ return Outcome; }) == Outcome);
			CHECK(World.Waits.size() < 2);
			return World.Waits.empty() ? 0 : World.Waits.front();
		}
		// Ten wrong passwords from there, each at a login of its own: none waits.
		void Fill(FLoginSlowdown& Server, const std::string& From)
		{
			for (int Nth = 0; Nth < 10; ++Nth)
			{
				CHECK_EQ(WaitOf(Server, {.Key = "login\n" + From + std::to_string(Nth), .From = From}, EOutcome::Wrong), 0.0);
			}
		}
	};

	void SeveralServersTests()
	{
		Run("slowdown: wrong passwords at one server make the next at another wait as if they had been there, and a right one there ends it for all where the person is known", []
		{
			FTwoServers Two;
			for (const FTrier& Who : std::vector<FTrier>{{.Key = "login\nsal"}, {.Key = "device\nsal's", .Known = 7}, {.Key = "own\n7", .Known = 7}})
			{
				CHECK_EQ(Two.WaitOf(Two.First, Who, EOutcome::Wrong), 0.0);
				CHECK_EQ(Two.WaitOf(Two.Second, Who, EOutcome::Wrong), 1.0);
				CHECK_EQ(Two.WaitOf(Two.First, Who, EOutcome::Wrong), 2.0);
				CHECK_EQ(Two.WaitOf(Two.Second, Who, EOutcome::Right), 4.0);
				CHECK_EQ(Two.WaitOf(Two.First, Who, EOutcome::Wrong), Who.Known != 0 ? 0.0 : 4.0); // else whoever guesses there would see it
			}
		});
		Run("slowdown: an attempt that was neither wrong nor right forgets nothing and is no wrong one, and the next waits from it on, at any server", []
		{
			FTwoServers Two;
			const FTrier Who{.Key = "login\nsal"};
			CHECK_EQ(Two.WaitOf(Two.First, Who, EOutcome::Wrong), 0.0);
			CHECK_EQ(Two.WaitOf(Two.First, Who, EOutcome::Wrong), 1.0);
			CHECK_EQ(Two.WaitOf(Two.First, Who, EOutcome::Half), 2.0);
			CHECK_EQ(Two.WaitOf(Two.Second, Who, EOutcome::Half), 2.0);
			CHECK_EQ(Two.WaitOf(Two.Second, Who, EOutcome::Wrong), 2.0);
			CHECK_EQ(Two.WaitOf(Two.Second, Who, EOutcome::Wrong), 4.0); // three were wrong, not four
		});
		Run("slowdown: a network's wrong passwords, and an IPv6 site's, count together at all servers, and a right one forgets none of them", []
		{
			FTwoServers Two;
			const std::string Office = "198.51.100.7";
			Two.Fill(Two.First, Office);
			CHECK_EQ(Two.WaitOf(Two.Second, {.Key = "login\nnia", .From = Office}, EOutcome::Right), 30.0);
			CHECK_EQ(Two.WaitOf(Two.First, {.Key = "login\neva", .From = Office}, EOutcome::Wrong), 0.0); // those thirty seconds worked one off
			CHECK_EQ(Two.WaitOf(Two.Second, {.Key = "login\nsam", .From = Office}, EOutcome::Wrong), 30.0);
			CHECK_EQ(Two.WaitOf(Two.Second, {.Key = "login\nnia", .From = "198.51.100.8"}, EOutcome::Wrong), 0.0);
			for (int Nth = 1; Nth <= 8; ++Nth)
			{
				Two.Fill(Nth % 2 == 0 ? Two.First : Two.Second, "2001:db8:1:" + std::to_string(Nth) + "::1");
			}
			CHECK_EQ(Two.WaitOf(Two.First, {.Key = "login\nnia", .From = "2001:db8:1:9::1"}, EOutcome::Right), 3.75);
		});
		Run("slowdown: a server that was started anew has forgotten nothing", []
		{
			FTwoServers Two;
			const FTrier Who{.Key = "login\nsal", .From = "198.51.100.7"};
			std::optional<FLoginSlowdown> Server;
			Server.emplace(Two.Clock(), Two.Sleep());
			Two.Fill(*Server, Who.From);
			CHECK_EQ(Two.WaitOf(*Server, {.Key = Who.Key}, EOutcome::Wrong), 0.0);
			CHECK_EQ(Two.WaitOf(*Server, {.Key = Who.Key}, EOutcome::Wrong), 1.0);
			Server.emplace(Two.Clock(), Two.Sleep());
			CHECK_EQ(Two.WaitOf(*Server, {.Key = Who.Key}, EOutcome::Wrong), 2.0);
			Two.World.Time += 12;
			CHECK_EQ(Two.WaitOf(*Server, {.Key = "login\nnia", .From = Who.From}, EOutcome::Right), 15.0); // half of its thirty seconds have passed
		});
		Run("slowdown: the moment is the database's, and one still to come, as after its clock was put back, makes nobody wait longer", []
		{
			FTwoServers Two;
			const FTrier Who{.Key = "login\nsal"};
			CHECK_EQ(Two.WaitOf(Two.First, Who, EOutcome::Wrong), 0.0);
			CHECK_EQ(Two.WaitOf(Two.First, Who, EOutcome::Wrong), 1.0);
			Two.World.Time -= 500;
			CHECK_EQ(Two.WaitOf(Two.First, Who, EOutcome::Wrong), 2.0);
			const std::string Office = "198.51.100.7";
			Two.World.Time = 10000;
			Two.Fill(Two.First, Office);
			Two.World.Time -= 3600; // by far: nobody waits an hour for it to come back to where it was
			CHECK_EQ(Two.WaitOf(Two.First, {.Key = "login\nnia", .From = Office}, EOutcome::Wrong), 0.0);
			FLoginSlowdown Server(nullptr, nullptr);
			double Before = 0;
			double After = 0;
			std::vector<Core::FWrongKept> Kept;
			AsSystem([&](FEnv& Env)
			{ Before = static_cast<double>(Core::Owner(Env.Raw())->Store().ClockMicros()) / 1e6; });
			CHECK(Server.Check("login\nnia", 0, {}, []() noexcept
			{ return EOutcome::Wrong; }) == EOutcome::Wrong);
			AsSystem([&](FEnv& Env)
			{
				Core::IStore& Store = Core::Owner(Env.Raw())->Store();
				After = static_cast<double>(Store.ClockMicros()) / 1e6;
				Kept = Store.LoadWrongPasswords({{.Key = Core::Crypto::Sha256Hex("login\nnia")}});
			});
			CHECK_EQ(Kept.at(0).Wrong, 1.0);
			CHECK(Kept.at(0).At >= Before && Kept.at(0).At <= After);
			CHECK(Server.Check("login\nnia", 0, {}, []() noexcept
			{ return EOutcome::Right; }) == EOutcome::Right); // after a second, or what is left of it: this server waits by itself
		});
		Run("slowdown: a wrong password counts for its network from when it was checked, not from when it began to wait", []
		{
			FTwoServers Two;
			const std::string Office = "198.51.100.7";
			for (const double Waited : {0.0, 1.0, 2.0, 4.0, 8.0, 16.0})
			{
				CHECK_EQ(Two.WaitOf(Two.First, {.Key = "login\nsal", .From = "203.0.113.9"}, EOutcome::Wrong), Waited);
			}
			CHECK_EQ(Two.WaitOf(Two.First, {.Key = "login\nsal", .From = Office}, EOutcome::Wrong), 30.0); // counted only now
			for (int Nth = 0; Nth < 9; ++Nth)
			{
				CHECK_EQ(Two.WaitOf(Two.First, {.Key = "login\n" + std::to_string(Nth), .From = Office}, EOutcome::Wrong), 0.0);
			}
			CHECK_EQ(Two.WaitOf(Two.First, {.Key = "login\nnia", .From = Office}, EOutcome::Right), 30.0);
		});
	}

	// What is kept under this key.
	Core::FWrongKept KeptOf(const std::string& Key)
	{
		Core::FWrongKept Out;
		AsSystem([&](FEnv& Env)
		{ Out = Core::Owner(Env.Raw())->Store().LoadWrongPasswords({{.Key = Core::Crypto::Sha256Hex(Key)}}).front(); });
		return Out;
	}

	// Attempts that may start at these moments, at a server that goes before they are over.
	void LeaveUnderWay(const std::string& Key, const std::vector<double>& Starts)
	{
		AsSystem([&](FEnv& Env)
		{
			Core::IStore& Store = Core::Owner(Env.Raw())->Store();
			Store.HoldWrongPasswords(Core::Crypto::Sha256Hex(Key));
			Store.NoteAttempts(Core::Crypto::Sha256Hex(Key), Starts, Starts.back());
			Env.Commit();
		});
	}

	// What is left behind by a server that is gone, and what comes too late.
	void LeftBehindTests()
	{
		Run("slowdown: an attempt whose server is gone counts as a wrong one until two minutes after it might start, and no longer", []
		{
			FTwoServers Two;
			const FTrier Who{.Key = "device\nsal's", .Known = 7};
			LeaveUnderWay(Who.Key, {1000});
			Two.World.Time = 1120; // two minutes, and not longer
			CHECK_EQ(Two.WaitOf(Two.First, Who, EOutcome::Wrong), 0.0);
			CHECK_EQ(Two.WaitOf(Two.Second, Who, EOutcome::Right), 2.0); // the one that is gone, and the wrong one
			CHECK_EQ(Two.World.Time, 1122.0);
			CHECK_EQ(Two.WaitOf(Two.First, Who, EOutcome::Wrong), 0.0);
			CHECK_EQ(Two.WaitOf(Two.Second, Who, EOutcome::Wrong), 1.0); // the wrong one alone
			CHECK(KeptOf(Who.Key).UnderWay.empty());
			LeaveUnderWay("login\neva", {Two.World.Time});
			Two.World.Time += 901;
			CHECK_EQ(KeptOf("login\neva").UnderWay.size(), size_t{1});
			CHECK_EQ(Two.WaitOf(Two.First, Who, EOutcome::Wrong), 0.0); // what is over is looked for, and goes
			CHECK(KeptOf("login\neva").UnderWay.empty());
			LeaveUnderWay("login\nnia", {Two.World.Time});
			Two.World.Time -= 1000; // the clock was put back: as if that one had half a minute to wait, and not the thousand seconds
			CHECK_EQ(Two.WaitOf(Two.First, {.Key = "login\nnia"}, EOutcome::Right), 31.0);
		});
		Run("slowdown: twelve attempts left behind make nobody wait after two minutes, however often somebody logs in there meanwhile", []
		{
			FTwoServers Two;
			const FTrier Who{.Key = "login\nsal"};
			LeaveUnderWay(Who.Key, std::vector<double>(12, 1000));
			std::vector<double> Waits;
			for (const double Time : {1001.0, 1031.0, 1061.0, 1091.0, 1121.0, 1151.0})
			{
				Two.World.Time = Time;
				Waits.push_back(Two.WaitOf(Time < 1060 ? Two.First : Two.Second, Who, EOutcome::Right));
			}
			CHECK(Waits == (std::vector<double>{29, 29, 29, 29, 0, 0}));
			CHECK_EQ(SlowedKeys({}), size_t{0});
			LeaveUnderWay(Who.Key, {1200, 1201, 1290}); // each by its own moment, not by the last one's
			Two.World.Time = 1321;
			CHECK_EQ(Two.WaitOf(Two.First, Who, EOutcome::Right), 0.0); // two are left, 31 seconds after the last of them
			CHECK(KeptOf(Who.Key).UnderWay == (std::vector<double>{1201, 1290}));
		});
		Run("slowdown: an end that comes after two minutes, or twice, changes nothing of the attempts of others", []
		{
			FTwoServers Two;
			const FTrier Who{.Key = "login\nsal"};
			const auto Ends = [&](double Started)
			{
				AsSystem([&](FEnv& Env)
				{
					Core::Owner(Env.Raw())->Store().EndAttempt(Core::Crypto::Sha256Hex(Who.Key), Started, false);
					Env.Commit();
				});
			};
			LeaveUnderWay(Who.Key, {1000, 1100});
			Two.World.Time = 1121;
			CHECK(Two.First.Check(Who.Key, 0, {}, [&]
			{
				CHECK(KeptOf(Who.Key).UnderWay == (std::vector<double>{1100, 1121}));
				Ends(1000); // it was no longer among them
				CHECK(KeptOf(Who.Key).UnderWay == (std::vector<double>{1100, 1121}));
				Ends(1100);
				Ends(1100);
				CHECK(KeptOf(Who.Key).UnderWay == std::vector<double>{1121});
				return EOutcome::Wrong;
			}) == EOutcome::Wrong);
			CHECK(KeptOf(Who.Key).UnderWay.empty());
			CHECK_EQ(KeptOf(Who.Key).Wrong, 1.0);
			// One that took longer than two minutes is no longer among them when it ends, and a wrong one is counted all the same.
			CHECK(Two.First.Check(Who.Key, 0, {}, [&]
			{
				Two.World.Time += 121;
				CHECK(Two.Second.Check(Who.Key, 0, {}, []() noexcept
				{ return EOutcome::Half; }) == EOutcome::Half);
				CHECK(KeptOf(Who.Key).UnderWay.empty());
				return EOutcome::Wrong;
			}) == EOutcome::Wrong);
			CHECK_EQ(KeptOf(Who.Key).Wrong, 2.0);
			CHECK(KeptOf(Who.Key).UnderWay.empty());
		});
	}

	void UnderWayTests()
	{
		Run("slowdown: of six attempts that arrive together at two servers, three at each, every one waits behind the others as at one server", []
		{
			const FLoginWorld World;
			std::mutex Mutex;
			std::condition_variable Go;
			bool bOpen = false;
			std::vector<double> Waits; // 0 for the one that waits for nothing
			const auto HoldBack = [&](double Wait)
			{
				std::unique_lock<std::mutex> Lock(Mutex);
				Waits.push_back(Wait);
				Go.wait(Lock, [&]
				{ return bOpen; });
			};
			const auto Clock = []() noexcept
			{ return 5000.0; };
			FLoginSlowdown First(Clock, HoldBack);
			FLoginSlowdown Second(Clock, HoldBack);
			std::atomic<int> Wrong = 0;
			{
				std::vector<std::jthread> Threads;
				for (int Index = 0; Index < 6; ++Index)
				{
					Threads.emplace_back([&, Index]
					{
						const std::optional<EOutcome> Got = (Index % 2 == 0 ? First : Second).Check("login\nnia", 0, "203.0.113." + std::to_string(Index), [&]
						{
							std::unique_lock<std::mutex> Lock(Mutex);
							const bool bFirst = !bOpen; // the others slept until it was open
							Lock.unlock();
							if (bFirst)
							{
								HoldBack(0);
							}
							return EOutcome::Wrong;
						});
						Wrong += static_cast<int>(Got == EOutcome::Wrong);
					});
				}
				CHECK(Becomes([&]
				{
					const std::scoped_lock<std::mutex> Lock(Mutex);
					return Waits.size() == 6;
				}));
				CHECK_EQ(KeptOf("login\nnia").UnderWay.size(), size_t{6});
				{
					const std::scoped_lock<std::mutex> Lock(Mutex);
					bOpen = true;
				}
				Go.notify_all();
			}
			std::ranges::stable_sort(Waits);
			CHECK(Waits == (std::vector<double>{0, 1, 3, 7, 15, 31}));
			CHECK_EQ(Wrong.load(), 6);
			CHECK(KeptOf("login\nnia").UnderWay.empty());
			CHECK_EQ(KeptOf("login\nnia").Wrong, 6.0);
		});
		Run("slowdown: a right password at one server forgets the wrong ones before it, and not an attempt under way at another", []
		{
			FTwoServers Two;
			const FTrier Who{.Key = "device\nsal's", .Known = 7};
			CHECK_EQ(Two.WaitOf(Two.First, Who, EOutcome::Wrong), 0.0);
			CHECK_EQ(Two.WaitOf(Two.First, Who, EOutcome::Wrong), 1.0);
			CHECK(Two.First.Check(Who.Key, Who.Known, {}, [&]
			{
				CHECK_EQ(Two.WaitOf(Two.Second, Who, EOutcome::Right), 4.0); // two wrong ones and this one
				CHECK_EQ(Two.WaitOf(Two.Second, Who, EOutcome::Half), 1.0);  // this one
				CHECK_EQ(KeptOf(Who.Key).UnderWay.size(), size_t{1});
				return EOutcome::Wrong;
			}) == EOutcome::Wrong);
			CHECK_EQ(KeptOf(Who.Key).Wrong, 1.0);
			CHECK(KeptOf(Who.Key).UnderWay.empty());
		});
		Run("slowdown: an attempt there is no place for leaves nothing behind, neither a row nor one more under way", []
		{
			const FLoginWorld World;
			const std::string Office = "198.51.100.7";
			const auto Rows = []
			{ return SlowedKeys({}); };
			int Asleep = 0;
			std::optional<FLoginSlowdown> Server;
			const auto Wrong = []() noexcept
			{ return EOutcome::Wrong; };
			Server.emplace([]() noexcept
			{ return 5000.0; }, [&](double)
			{
				if (++Asleep == 1)
				{
					CHECK(Server->Check("login\nsecond", 0, Office, Wrong) == EOutcome::Wrong);
					return;
				}
				const size_t Before = Rows();
				CHECK(!Server->Check("login\nthird", 0, Office, Wrong)); // one network has two places
				CHECK(!Server->Check("login\nsecond", 0, Office, Wrong));
				CHECK_EQ(Rows(), Before);
				CHECK_EQ(KeptOf("login\nsecond").UnderWay.size(), size_t{1});
			});
			for (int Nth = 0; Nth < 10; ++Nth)
			{
				CHECK(Server->Check("login\n" + std::to_string(Nth), 0, Office, Wrong) == EOutcome::Wrong);
			}
			CHECK(Server->Check("login\nfirst", 0, Office, Wrong) == EOutcome::Wrong);
			CHECK_EQ(Asleep, 2);
			CHECK_EQ(Server->HoldersOfPlaces(), size_t{0});
		});
		Run("slowdown: of twenty threads at two servers no two start at the same moment at one login, each has its turn, and nothing is left under way", []
		{
			const FLoginWorld World;
			static thread_local double Arrived = 0; // what the clock said to this thread last
			static thread_local double Waited = 0;
			std::mutex Mutex;
			double Time = 5000; // only a wait that is over moves it on, however long the computer takes for the rest
			const std::function<double()> Clock = [&]
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				Arrived = Time;
				return Arrived;
			};
			const std::function<void(double)> Sleep = [&](double Wait)
			{
				Waited = Wait;
				std::this_thread::sleep_for(std::chrono::duration<double>(Wait / 1000));
				const std::scoped_lock<std::mutex> Lock(Mutex);
				Time = std::max(Time, Arrived + Wait);
			};
			FLoginSlowdown First(Clock, Sleep);
			FLoginSlowdown Second(Clock, Sleep);
			std::vector<double> Starts;
			std::atomic<int> Failed = 0;
			{
				std::vector<std::jthread> Threads;
				for (int Index = 0; Index < 20; ++Index)
				{
					Threads.emplace_back([&, Index]
					{
						try
						{
							const auto Try = [&]
							{
								Waited = 0;
								return (Index % 2 == 0 ? First : Second).Check("login\nnia", 0, "203.0.113." + std::to_string(Index), [&]
								{
									const std::scoped_lock<std::mutex> Lock(Mutex);
									Starts.push_back(Arrived + Waited);
									return EOutcome::Wrong;
								}).has_value();
							};
							while (!Try()) // no place: a moment later
							{
								std::this_thread::sleep_for(std::chrono::milliseconds(2));
							}
						}
						catch (const FError&)
						{
							++Failed;
						}
					});
				}
			}
			CHECK_EQ(Failed.load(), 0);
			CHECK_EQ(Starts.size(), size_t{20});
			std::ranges::stable_sort(Starts);
			CHECK(std::ranges::adjacent_find(Starts, [](double One, double Next) noexcept
			{ return Next - One < 0.999; }) == Starts.end()); // a second apart at the least
			CHECK(KeptOf("login\nnia").UnderWay.empty());
			CHECK_EQ(First.HoldersOfPlaces() + Second.HoldersOfPlaces() + First.KeysUnderWay() + Second.KeysUnderWay(), size_t{0});
		});
	}

	void MakePartner(const FEnv& Env)
	{
		(void)Base::Create(Env["res.partner"], Env.Vals({{"name", "Taken back"}}));
	}

	// A password's check that ends with an error of its own, after it wrote something.
	EOutcome CheckThatBreaksOff()
	{
		AsSystem([](const FEnv& Env)
		{
			MakePartner(Env);
			throw FError("the check broke off");
		});
		return EOutcome::Right;
	}

	void KeepingTests()
	{
		Run("slowdown: what a login did is taken back, by who asked or by an error of its own, and the wrong password stays counted", []
		{
			FTwoServers Two;
			const FTrier Who{.Key = "login\nsal"};
			AsSystem([&](const FEnv& Env)
			{
				MakePartner(Env);
				CHECK_EQ(Two.WaitOf(Two.First, Who, EOutcome::Wrong), 0.0);
			}); // not committed
			CHECK_ERROR("the check broke off", Two.First.Check(Who.Key, 0, {}, CheckThatBreaksOff));
			AsSystem([](const FEnv& Env)
			{ CHECK(Base::Search(Env["res.partner"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "Taken back"}}).IsEmpty()); });
			CHECK_EQ(Two.First.KeysUnderWay(), size_t{0});
			CHECK_EQ(Two.WaitOf(Two.Second, Who, EOutcome::Right), 2.0); // both are counted
		});
		Run("slowdown: a wrong password counts also when the request has used up its time", []
		{
			FTwoServers Two;
			const FTrier Who{.Key = "login\nsal"};
			{
				const Core::FWorkMeasure Spent(std::chrono::milliseconds(1));
				std::this_thread::sleep_for(std::chrono::milliseconds(20));
				CHECK_ERROR("limit_time_request", Core::FWorkMeasure::CheckTime());
				CHECK_EQ(Two.WaitOf(Two.First, Who, EOutcome::Wrong), 0.0);
			}
			CHECK_EQ(Two.WaitOf(Two.First, Who, EOutcome::Right), 1.0);
		});
		Run("slowdown: neither a login nor an address can be read where wrong passwords are counted", []
		{
			const FLoginWorld World;
			const std::string From = "2001:db8:1:1::5";
			CHECK_EQ(In("sal", "a guess", {{"Remote-Address", From}}).Status, 401);
			CHECK_EQ(SlowedKeys({}), size_t{3}); // and these are they: each the hash of what it is counted for
			CHECK_EQ(WrongKeptFor({"login\n" + Core::Crypto::Sha256Hex("sal")}), size_t{1});
			CHECK_EQ(SlowedNetworks({Core::NetworkOfAddress(From), Core::SiteOfAddress(From)}), size_t{2});
		});
		Run("slowdown: a wrong password that cannot be counted makes the next one wait as if it were under way still, for two minutes", []
		{
			FTwoServers Two;
			const FTrier Who{.Key = "login\nsal"};
			int Looks = 0;
			FLoginSlowdown Failing([&]
			{
				if (++Looks == 2) // when it comes, and then to count it
				{
					throw FError("no clock any more");
				}
				return Two.World.Time;
			}, Two.Sleep());
			CHECK_ERROR("no clock any more", Failing.Check(Who.Key, 0, {}, []() noexcept
			{ return EOutcome::Wrong; }));
			CHECK_EQ(Looks, 2);
			CHECK_EQ(Failing.KeysUnderWay(), size_t{0});
			CHECK_EQ(KeptOf(Who.Key).UnderWay.size(), size_t{1});
			CHECK_EQ(KeptOf(Who.Key).Wrong, 0.0);
			CHECK_EQ(Two.WaitOf(Two.Second, Who, EOutcome::Half), 1.0);
			Two.World.Time += 120;
			CHECK_EQ(Two.WaitOf(Two.Second, Who, EOutcome::Half), 0.0);
			CHECK(KeptOf(Who.Key).UnderWay.empty());
		});
		Run("slowdown: a wrong password that cannot be counted is an error and no login, and stays under way; a right one whose count cannot be forgotten stays right", []
		{
			if (!OnPostgres())
			{
				Skip("memory keeps what it is told");
				return;
			}
			FTwoServers Two;
			const std::string& Where = Program().Opened;
			RunByHand(Where, "ALTER TABLE strata_wrong_password ADD CONSTRAINT by_hand CHECK (1 / (wrong - 1) <> 0) NOT VALID"); // the first wrong one cannot be worked out, an attempt under way can
			const Server::FReply Failed = In("sal", "a guess");
			CHECK(Failed.Status != 200 && CookieSet(Failed, "session_id").empty()); // which refusal it is depends on the database's version
			CHECK(!Has(Failed.Body, "sal") && !Has(Failed.Body, "uid") && !Has(Failed.Body, Core::Crypto::Sha256Hex("sal")));
			CHECK_EQ(In("sal", SalPw).Status, 200);
			CHECK_ERROR("the check broke off", Two.First.Check("login\nsal", 0, {}, CheckThatBreaksOff)); // its own error, not that of counting it
			RunByHand(Where, "ALTER TABLE strata_wrong_password DROP CONSTRAINT by_hand");
			for (const std::string& Uncounted : {"login\n" + Core::Crypto::Sha256Hex("sal"), std::string("login\nsal")})
			{
				CHECK_EQ(KeptOf(Uncounted).UnderWay.size(), size_t{1}); // the right one after it is over
				CHECK_EQ(KeptOf(Uncounted).Wrong, 0.0);
			}
			const FTrier Who{.Key = "login\nnia"};
			CHECK_EQ(Two.WaitOf(Two.First, Who, EOutcome::Wrong), 0.0);
			CHECK(Two.First.Check(Who.Key, 0, {}, [&]
			{
				RunByHand(Where, "ALTER TABLE strata_wrong_password RENAME TO put_away");
				return EOutcome::Right;
			}) == EOutcome::Right);
			CHECK_EQ(In("sal", SalPw).Status, 500); // what was tried before cannot be read: nobody gets in
			RunByHand(Where, "ALTER TABLE put_away RENAME TO strata_wrong_password");
			CHECK_EQ(In("sal", SalPw).Status, 200);
			CHECK_EQ(Two.First.KeysUnderWay() + Core::Auth::Slowdown().KeysUnderWay(), size_t{0});
			CHECK_EQ(Two.WaitOf(Two.Second, Who, EOutcome::Right), 2.0); // the wrong one is not forgotten, and the right one counts as under way
		});
	}

	void WithRedisTests()
	{
		Run("slowdown: with Redis the waits are those without it, and no login that was tried is told over it", []
		{
			const Pretend::FRedis Redis;
			FLoginWorld const World;
			Server::FRedisSetting Setting;
			Setting.Address = "redis://127.0.0.1:" + std::to_string(Redis.Port());
			const std::unique_ptr<Server::FRedisBridge> Bridge = Server::BridgeThroughRedis(Setting, "acme", "the servers' key");
			CHECK(Becomes([&]() noexcept
			{ return Bridge->IsListening(); }));
			for (int Nth = 0; Nth < 3; ++Nth)
			{
				CHECK_EQ(In("sal", "a guess").Status, 401);
			}
			CHECK_EQ(In("sal", SalPw).Status, 200);
			CHECK_EQ(In("sal", SalPw).Status, 200);
			CHECK(World.Waits == (std::vector<double>{1, 2, 4, 4}));
			Bridge->TellApps(); // the last: once it is there, all before it is
			const auto HasHeard = [&](const std::string& Part)
			{
				return std::ranges::any_of(Redis.Heard(), [&](const FStrings& Words)
				{ return Words.front() == "PUBLISH" && std::ranges::any_of(Words, [&](const std::string& Word) noexcept
				  { return Has(Word, Part); }); });
			};
			CHECK(Becomes([&]
			{ return HasHeard("acme:apps"); }));
			CHECK(!HasHeard("login") && !HasHeard(Core::Crypto::Sha256Hex("login\n" + Core::Crypto::Sha256Hex("sal"))));
		});
	}

	void LoginSlowdownTestsEach()
	{
		SeveralServersTests();
		UnderWayTests();
		LeftBehindTests();
		KeepingTests();
		WithRedisTests();
	}
} // namespace

extern const FArea LoginLoginSlowdownTests;
constinit const FArea LoginLoginSlowdownTests("slowdown of wrong passwords", {}, LoginSlowdownTestsEach);
