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
#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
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
		Run("slowdown: wrong passwords at one server make the next at another wait as if they had been there, and a right one there ends it for all", []
		{
			FTwoServers Two;
			for (const FTrier& Who : std::vector<FTrier>{{.Key = "login\nsal"}, {.Key = "device\nsal's", .Known = 7}, {.Key = "own\n7", .Known = 7}})
			{
				CHECK_EQ(Two.WaitOf(Two.First, Who, EOutcome::Wrong), 0.0);
				CHECK_EQ(Two.WaitOf(Two.Second, Who, EOutcome::Wrong), 1.0);
				CHECK_EQ(Two.WaitOf(Two.First, Who, EOutcome::Wrong), 2.0);
				CHECK_EQ(Two.WaitOf(Two.Second, Who, EOutcome::Right), 4.0);
				CHECK_EQ(Two.WaitOf(Two.First, Who, EOutcome::Wrong), 0.0);
			}
		});
		Run("slowdown: an attempt that was neither wrong nor right forgets nothing and counts for nothing, at any server", []
		{
			FTwoServers Two;
			const FTrier Who{.Key = "login\nsal"};
			CHECK_EQ(Two.WaitOf(Two.First, Who, EOutcome::Wrong), 0.0);
			CHECK_EQ(Two.WaitOf(Two.First, Who, EOutcome::Wrong), 1.0);
			CHECK_EQ(Two.WaitOf(Two.First, Who, EOutcome::Half), 2.0);
			CHECK_EQ(Two.WaitOf(Two.Second, Who, EOutcome::Wrong), 0.0); // those two seconds have passed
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
			FLoginSlowdown Server;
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
		Run("slowdown: a wrong password that cannot be counted is an error and no login, and a right one whose count cannot be forgotten stays right", []
		{
			if (!OnPostgres())
			{
				Skip("memory keeps what it is told");
				return;
			}
			FTwoServers Two;
			const std::string& Where = Program().Opened;
			RunByHand(Where, "ALTER TABLE strata_wrong_password ADD CONSTRAINT by_hand CHECK (1 / (wrong - 1) > 0) NOT VALID"); // the first wrong one cannot be worked out
			const Server::FReply Failed = In("sal", "a guess");
			CHECK(Failed.Status == 500 && CookieSet(Failed, "session_id").empty());
			CHECK_EQ(In("sal", SalPw).Status, 200);
			CHECK_ERROR("the check broke off", Two.First.Check("login\nsal", 0, {}, CheckThatBreaksOff)); // its own error, not that of counting it
			RunByHand(Where, "ALTER TABLE strata_wrong_password DROP CONSTRAINT by_hand");
			CHECK_EQ(SlowedKeys({}), size_t{0});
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
			const std::unique_ptr<Server::FRedisBridge> Bridge = Server::BridgeThroughRedis(Setting, "acme");
			CHECK(Becomes([&]() noexcept
			{ return Bridge->IsListening(); }));
			for (int Nth = 0; Nth < 3; ++Nth)
			{
				CHECK_EQ(In("sal", "a guess").Status, 401);
			}
			CHECK_EQ(In("sal", SalPw).Status, 200);
			CHECK_EQ(In("sal", SalPw).Status, 200);
			CHECK(World.Waits == (std::vector<double>{1, 2, 4}));
			Bridge->TellApps(); // the last: once it is there, all before it is
			const auto HasHeard = [&](const std::string& Part)
			{
				return std::ranges::any_of(Redis.Heard(), [&](const FStrings& Words)
				{ return Words.front() == "PUBLISH" && std::ranges::any_of(Words, [&](const std::string& Word)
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
		KeepingTests();
		WithRedisTests();
	}
} // namespace

extern const FArea LoginLoginSlowdownTests;
constinit const FArea LoginLoginSlowdownTests("slowdown of wrong passwords", {}, LoginSlowdownTestsEach);
