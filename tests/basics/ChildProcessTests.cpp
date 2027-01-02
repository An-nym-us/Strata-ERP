// Programs started by this one (src/basics/ChildProcess.h): this test program itself plays the other (Harness.cpp, --say-words).
#include "Harness.h"
#include "Strata/Sdk.h"
#include "basics/ChildProcess.h"
#include "basics/Crypto.h"
#include "basics/Text.h"
#include "storage/PostgresConnection.h"
#include "storage/PostgresDatabases.h"
#include "storage/PostgresQuery.h"
#include "worlds/HeardLog.h"
#include "worlds/TestDatabase.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <format>
#include <functional>
#include <libpq-fe.h>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#ifdef _WIN32
#	include "basics/WindowsNames.h"
#else
#	include <cstdlib>
#endif

using namespace Strata;

namespace
{
	// The lines a program printed so far.
	struct FHeard
	{
		FHeard() = default;
		FHeard(const FHeard&) = delete;
		FHeard& operator=(const FHeard&) = delete;
		FHeard(FHeard&&) = delete;
		FHeard& operator=(FHeard&&) = delete;
		~FHeard() = default;

		std::mutex Mutex{};
		std::condition_variable More{};
		std::vector<std::string> Lines{};

		std::function<void(const std::string&)> Ear()
		{
			return [this](const std::string& Line)
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				Lines.push_back(Line);
				More.notify_all();
			};
		}
		// Waits for this line without hurry.
		bool Waits(const std::string& Line)
		{
			std::unique_lock<std::mutex> Lock(Mutex);
			return More.wait_for(Lock, std::chrono::minutes(2), [&]
			{ return std::ranges::find(Lines, Line) != Lines.end(); });
		}
	};
	// What runs of each kind left in a database of its own, which no test works in (the schemas looked at are the database's, as
	// is the lock --old waits for), and on the whole server, and what people named so that it looks alike. The database itself
	// has the name of the living run of this build, so that no other run's sweep drops it.
	struct FSweptWorld
	{
		const std::string Random = Core::Crypto::Hex(Core::Crypto::RandomBytes(6)), Before = Random.substr(0, 8);
		const std::string Digits = std::format("{:013}", std::stoull(Before, nullptr, 16));
		// Runs: this build's over and living (its lock on the server), one with a word for its name; 8706780d's (base 36) over,
		// living in this database or in another; two of builds before it (digits), one with a table somebody holds.
		const std::string Word = "b" + Random, OldLivesRun = Before + "xbx1", OldElsewhereRun = Before + "xcx1";
		const std::string Own = "strata_test_k" + Random + "b_t1_0_tidy", In = Program().Postgres + " dbname=" + Own; // of the living run
		const std::string Lives = Schema("k" + Random + "b", "_t1_0_s"), Old = Schema(Before + "xax1", "_1_0_s"), OldLives = Schema(OldLivesRun, "_1_0_s");
		const std::string OldElsewhere = Schema(OldElsewhereRun, "_1_0_s"), Older = Schema(Digits + "x1x1", "_1_0_s"), Locked = Schema(Digits + "x2x1", "_1_0_s");
		const std::string OldUser = "strata_test_" + Before + "xax1_1_0_owner", Owned = "strata_test_owned_" + Random;
		Core::FPostgresConnection Super{Program().Postgres};
		std::optional<Core::FPostgresConnection> There{}, Holder{};
		FHeard Heard{};
		std::optional<Core::FChildProcess> Living{}; // holds the living run of this build, as the browser walk does

		FSweptWorld() noexcept(false)
		{
			Living.emplace(Core::OwnProgram(), FStrings{"--hold-run"}, Heard.Ear(), Core::FEnvironment{{"STRATA_TEST_RUN", "k" + Random + "b"}, {"STRATA_TEST_WORK", ""}});
			CHECK(Heard.Waits("held")); // before its database is made
			Super.RunStatement("CREATE DATABASE " + Super.QuotedName(Own), "making a database");
			There.emplace(In);
			for (const std::string& Name : {Lives, Old, OldLives, OldElsewhere, Older, Locked, Schema("k" + Random + "a", "_t1_0_s"), Schema(Word, "_t1_0_s")})
			{
				There->RunStatement("CREATE SCHEMA " + There->QuotedName(Name), "making a schema");
			}
			There->RunStatement("CREATE TABLE " + There->QuotedName(Locked) + ".held (x int)", "making a table");
			Holder.emplace(In);
			Holder->RunStatement("BEGIN", "beginning");
			Holder->RunStatement("LOCK TABLE " + Holder->QuotedName(Locked) + ".held IN ACCESS SHARE MODE", "holding a table");
			Super.RunStatement("CREATE ROLE " + Super.QuotedName(OldUser), "making a user");
			for (const std::string& Name : PeoplesNames())
			{
				Super.RunStatement("CREATE DATABASE " + Super.QuotedName(Name), "making a database");
			}
			Super.RunStatement("CREATE DATABASE " + Super.QuotedName(Owned) + " OWNER " + Super.QuotedName(OldUser), "making a database");
			Lock(*There, OldLivesRun);
			Lock(Super, OldElsewhereRun);
		}
		~FSweptWorld()
		{
			TakeDown("removing the databases and the user", [this]
			{
				for (const std::string& Name : {Own, Owned})
				{
					RemoveTestDatabase(Name);
				}
				for (const std::string& Name : PeoplesNames())
				{
					RemoveTestDatabase(Name);
				}
				Super.RunStatement("DROP ROLE IF EXISTS " + Super.QuotedName(OldUser), "removing a user");
			});
		}
		FSweptWorld(const FSweptWorld&) = delete;
		FSweptWorld& operator=(const FSweptWorld&) = delete;
		FSweptWorld(FSweptWorld&&) = delete;
		FSweptWorld& operator=(FSweptWorld&&) = delete;

		static std::string Schema(const std::string& Run, const char* Form)
		{
			return "strata_test_" + Run + Form;
		}
		// A dated copy of the tests' database, one beginning with the name of a run that is over, and one that only looks so.
		[[nodiscard]] std::set<std::string> PeoplesNames() const
		{
			return {"strata_test_" + Word + "_2026_12_22", "strata_test_2026_12_22_" + Random};
		}
		std::set<std::string> People()
		{
			std::set<std::string> Out;
			for (const std::string& Name : PeoplesNames())
			{
				Core::FParams Named;
				Named.Push(Name);
				Out.insert((PQntuples(Super.RunPrepared("SELECT 1 FROM pg_database WHERE datname = $1", Named, "looking for a database").get()) != 0) ? Name : "");
			}
			Out.erase("");
			return Out;
		}
		std::set<std::string> Left()
		{
			std::set<std::string> Out;
			if (!There)
			{
				Out.insert("the database was not made");
				return Out;
			}
			const Core::FQueryResult Found = There->RunPrepared("SELECT nspname FROM pg_namespace WHERE starts_with(nspname, 'strata_test_')", Core::FParams(), "listing schemas");
			for (int Row = 0; Row < PQntuples(Found.get()); ++Row)
			{
				Out.insert(PQgetvalue(Found.get(), Row, 0));
			}
			return Out;
		}
		[[nodiscard]] Core::FProgramResult Tidy(const FStrings& Words) const
		{
			return Core::RunToEnd(Core::OwnProgram(), Words, {{"STRATA_TEST_POSTGRES", In}, {"STRATA_TEST_WORK", ""}}, "", []() noexcept
			{ return true; });
		}
		// A run's lock, or with none the lock that says a test works in the database.
		static void Lock(Core::FPostgresConnection& Connection, const std::string& Run)
		{
			Core::FParams Named;
			Named.Push(Run);
			(void)(Run.empty() ? Connection.RunPrepared("SELECT pg_advisory_lock_shared(325)", Core::FParams(), "holding a lock")
			                   : Connection.RunPrepared("SELECT pg_advisory_lock_shared(325, hashtext($1))", Named, "holding a run's lock"));
		}
	};

	void BasicsChildProcessTestsEach()
	{
		Run("child: these tests refuse a run's name that is not one, or longer than every name made of it can keep", []
		{
			const auto GoOn = []() noexcept
			{ return true; };
			const auto Listed = [&](const std::string& Run)
			{ return Core::RunToEnd(Core::OwnProgram(), {"--list"}, {{"STRATA_TEST_RUN", Run}, {"STRATA_TEST_WORK", ""}}, "", GoOn); };
			for (const std::string& Wrong : {std::string("abc_1"), std::string("Abc"), std::string(21, 'a')})
			{
				const Core::FProgramResult Refused = Listed(Wrong);
				CHECK(Refused.Code == 2 && Refused.Lines.size() == 1 && Has(Refused.Lines.at(0), "STRATA_TEST_RUN may hold only"));
			}
			CHECK_EQ(Listed(Core::Crypto::Hex(Core::Crypto::RandomBytes(10))).Code, 0); // twenty: the most
			CHECK_EQ(Core::RunToEnd(Core::OwnProgram(), {"--clean", "abc_1"}, {}, "", GoOn).Code, 2);
			// A clean-up that could not ask PostgreSQL does not say that all is gone.
			for (const char* Words : {"--clean", "--tidy"})
			{
				const Core::FProgramResult NotAsked = Core::RunToEnd(Core::OwnProgram(), {Words, "abc1"}, {{"STRATA_TEST_POSTGRES", "host=127.0.0.1 port=1 connect_timeout=5"}, {"STRATA_TEST_WORK", ""}}, "", GoOn);
				CHECK(NotAsked.Code == 1 && NotAsked.Lines.size() == 1 && Has(NotAsked.Lines.at(0), "nothing was cleared: PostgreSQL could not be asked: "));
			}
		});
		Run("child: a run that ends otherwise after its summary than the summary says ends with that code", []
		{
			if (!Core::EnvironmentValue("STRATA_TEST_END_AFTER_SUMMARY").empty()) // as the child of this test
			{
				CHECK(true);
				return;
			}
			const Core::FProgramResult Ended = Core::RunToEnd(Core::OwnProgram(), {"--only", std::to_string(ThisTestNumber())},
			                                                  {{"STRATA_TEST_END_AFTER_SUMMARY", "7"}, {"STRATA_TEST_WORK", ""}}, "", []() noexcept
			{ return true; });
			CHECK(Ended.Code == 7 && !Ended.Lines.empty() && Ended.Lines.back() == "1 checks, 0 failed"); // tools/tests.mjs counts it as failed
		});
		Run("child: what runs of this build that are over left is cleared before a run, what builds before it left is only said, and "
		    "dropped only when asked, and nobody's own names go",
		    []
		{
			if (!OnPostgres())
			{
				Skip("what runs leave is PostgreSQL's");
				return;
			}
			FSweptWorld World;
			CHECK_EQ(World.Tidy({"--tidy"}).Code, 0);
			CHECK(World.Left() == (std::set<std::string>{World.Lives, World.Old, World.OldLives, World.OldElsewhere, World.Older, World.Locked}));
			CHECK(World.People() == World.PeoplesNames()); // one begins with the name of the run that is over
			// What builds before this one left is said, and stays.
			std::set<std::string> Ours;
			for (const std::string& Thing : {"database " + World.Owned, "user " + World.OldUser, "schema " + World.Old, "schema " + World.OldLives, "schema " + World.OldElsewhere,
			                                 "schema " + World.Older, "schema " + World.Locked})
			{
				Ours.insert("would drop " + Thing);
			}
			const Core::FProgramResult Said = World.Tidy({"--tidy", "--old"});
			std::set<std::string> SaidOnce(Said.Lines.begin(), Said.Lines.end());
			CHECK(Said.Code == 0 && SaidOnce.size() == Said.Lines.size() && std::ranges::includes(SaidOnce, Ours));
			CHECK(World.Left().contains(World.Old) && World.People() == World.PeoplesNames() && World.Tidy({"--tidy", "--old", "dropp"}).Code == 2);
			// Not while a test says that it works in the database.
			std::optional<Core::FPostgresConnection> Working(std::in_place, World.In);
			FSweptWorld::Lock(*Working, "");
			const Core::FProgramResult Refused = World.Tidy({"--tidy", "--old", "drop"});
			CHECK(Refused.Code == 0 && Refused.Lines == FStrings{"tests are working in this database: nothing was dropped"} && World.Left().contains(World.Old));
			Working.reset();
			// Asked, it drops older builds' databases and users of the whole server too: only when there are none but this test's.
			if (SaidOnce == Ours)
			{
				const Core::FProgramResult Dropped = World.Tidy({"--tidy", "--old", "drop"});
				std::set<std::string> Lines(Dropped.Lines.begin(), Dropped.Lines.end());
				CHECK(std::erase_if(Lines, [&](const std::string& Line)
				{ return Line == "kept schema " + World.Locked + ": canceling statement due to lock timeout"; }) == 1); // a drop that failed is said so
				const std::set<std::string> Meant{"dropped database " + World.Owned, "dropped user " + World.OldUser, "dropped schema " + World.Old, "dropped schema " + World.Older,
				                                  "kept what run " + World.OldLivesRun + " left: a test of it is working", "kept what run " + World.OldElsewhereRun + " left: a test of it is working"};
				CHECK_EQ(FStrings(Lines.begin(), Lines.end()), FStrings(Meant.begin(), Meant.end()));
				CHECK(World.Left() == (std::set<std::string>{World.Lives, World.OldLives, World.OldElsewhere, World.Locked}) && World.People() == World.PeoplesNames());
			}
			// What a run left is dropped when asked by its name, but never the database the clean-up works in (nor is its own
			// connection ended), though its name is of that run.
			const Core::FProgramResult Cleaned = World.Tidy({"--clean", "k" + World.Random + "b"});
			CHECK(Cleaned.Code == 0 && Cleaned.Lines == FStrings{"dropped schema " + World.Lives} && !World.Left().contains(World.Lives));
			CHECK_ERROR("is in use by", Core::RemoveDatabase(World.In, World.Own)); // it is this one's own
		});
		Run("child: a test over its memory ends, says so, and with a code of its own, which the runner does not ask again", []
		{
			if (Core::EnvironmentValue("STRATA_TEST_EAT_MEMORY") == "1") // as the child of this test, under a ceiling of a gigabyte
			{
				std::vector<std::string> Eaten;
				Eaten.reserve(256);
				for (int Piece = 0; Piece < 256; ++Piece) // four gigabytes at the most, should the ceiling not hold
				{
					Eaten.emplace_back(size_t{16} << 20U, 'x'); // written, so it is held and not only promised
				}
				CHECK(Eaten.empty()); // not come to
				return;
			}
			const Core::FProgramResult Ended = Core::RunToEnd(Core::OwnProgram(), {"--only", std::to_string(ThisTestNumber())},
			                                                  {{"STRATA_TEST_EAT_MEMORY", "1"}, {"STRATA_TEST_MEMORY", "1024"}, {"STRATA_TEST_WORK", ""}}, "", []() noexcept
			{ return true; });
			// The address sanitizer finds the same want of memory at the same moment, and may end the program with its own code.
			const auto Said = [&](const char* What)
			{ return std::ranges::count_if(Ended.Lines, [&](const std::string& Line) noexcept
			  { return Has(Line, What); }); };
			CHECK((Ended.Code == OverItsMemory && Said("  over its memory") == 1) || (bAddressSanitized && Ended.Code != 0 && Said("AddressSanitizer: out of memory") == 1));
		});
		Run("child: a program that makes names as the tests do holds its run while it lives, and what it made is cleared after it", []
		{
			const auto GoOn = []() noexcept
			{ return true; };
			CHECK_EQ(Core::RunToEnd(Core::OwnProgram(), {"--hold-run"}, {{"STRATA_TEST_RUN", ""}, {"STRATA_TEST_WORK", ""}}, "", GoOn).Code, 2); // it names none
			const std::string Run = Core::Crypto::Hex(Core::Crypto::RandomBytes(10));
			const std::string Made = "strata_test_" + Run + "_t0_0_walk";
			FHeard Heard;
			Core::FChildProcess Holder(Core::OwnProgram(), {"--hold-run"}, Heard.Ear(), {{"STRATA_TEST_RUN", Run}, {"STRATA_TEST_WORK", ""}});
			CHECK(Heard.Waits("held"));
			if (!OnPostgres())
			{
				Skip("a run's locks are PostgreSQL's");
				return;
			}
			Core::FPostgresConnection Super(Program().Postgres);
			Super.RunStatement("CREATE SCHEMA " + Super.QuotedName(Made), "making a schema");
			const auto Count = [&](Core::FSqlView Question, const std::string& Name)
			{
				Core::FParams Named;
				Named.Push(Name);
				return std::string(PQgetvalue(Super.RunPrepared(Question, Named, "counting").get(), 0, 0));
			};
			constexpr const char* Held = "SELECT count(*) FROM pg_locks WHERE locktype = 'advisory' AND classid = 325 AND objid = hashtext($1)::oid AND objsubid = 2 AND granted";
			constexpr const char* There = "SELECT count(*) FROM pg_namespace WHERE nspname = $1";
			CHECK(Count(Held, Run) == "1" && Count(There, Made) == "1"); // a sweep leaves it (the test of the sweep holds a run so)
			Holder.Stop(120);
			CHECK(Count(Held, Run) == "0");
			const Core::FProgramResult Cleaned = Core::RunToEnd(Core::OwnProgram(), {"--clean", Run}, {{"STRATA_TEST_WORK", ""}}, "", GoOn);
			CHECK(Cleaned.Code == 0 && Cleaned.Lines == FStrings{"dropped schema " + Made} && Count(There, Made) == "0");
		});
		Run("child: a test whose run's locks were lost fails, as another run may have dropped what it made", []
		{
			if (Core::EnvironmentValue("STRATA_TEST_LOSE_LOCK") == "1") // as the child of the test below: its locks are ended
			{
				(void)NameOnServer("lost");
				Core::FPostgresConnection Super(Program().Postgres);
				Core::FParams Named;
				Named.Push(RunLockName());
				const Core::FQueryResult Ended = Super.RunPrepared("SELECT count(*) FILTER (WHERE pg_terminate_backend(pid, 60000)) FROM pg_catalog.pg_stat_activity WHERE application_name = $1",
				                                                   Named, "ending the run's locks");
				CHECK_EQ(std::string(PQgetvalue(Ended.get(), 0, 0)), "2");
				return;
			}
			if (!OnPostgres())
			{
				Skip("a run's locks are PostgreSQL's");
				return;
			}
			const Core::FProgramResult Result = Core::RunToEnd(Core::OwnProgram(), {"--only", std::to_string(ThisTestNumber())},
			                                                   {{"STRATA_TEST_LOSE_LOCK", "1"}, {"STRATA_TEST_RUN", Core::Crypto::Hex(Core::Crypto::RandomBytes(10))}, {"STRATA_TEST_WORK", ""}}, "", []() noexcept
			{ return true; });
			const auto Failed = [&](std::string_view Why)
			{ return std::ranges::count_if(Result.Lines, [&](const std::string& Line) noexcept
			  { return Line.starts_with("  FAIL ") && Has(Line, Why); }); };
			CHECK(Result.Code == 1 && Failed("): ") == 1 && Failed("): the run's lock was lost while the test ran") == 1); // that alone
		});
		Run("child: a program gets its words as they are, hears what is written to it, and ends when that does", []
		{
			FHeard Heard;
			const std::vector<std::string> Words = {"plain", "/option", "https://strata.test/a", "two words", "a \"quoted\" one", "back\\slash\\", R"(both \" and \\")", "", "café"};
			{
				std::vector<std::string> Given = {"--say-words"};
				Given.insert(Given.end(), Words.begin(), Words.end());
				Core::FChildProcess Child(Core::OwnProgram(), Given, Heard.Ear());
				CHECK(Heard.Waits("word plain"));
				CHECK(Child.IsRunning());
				Child.WriteLine("hello");
				CHECK(Heard.Waits("heard hello"));
				Child.Stop(120);
				CHECK(!Child.IsRunning());
				Child.WriteLine("nobody reads this");
				Child.Stop(0); // once more is no harm
			}
			std::vector<std::string> Expected;
			Expected.reserve(Words.size());
			for (const std::string& Word : Words)
			{
				Expected.push_back("word " + Word);
			}
			Expected.emplace_back("found ");
			Expected.emplace_back("heard hello");
			Expected.emplace_back("the end");
			CHECK_EQ(FJsonDoc(Heard.Lines), FJsonDoc(Expected));
		});
		Run("child: a line whose listener meets a trouble does not end the reading of the others", []
		{
			FHeard Heard;
			const FHeardLog Log;
			{
				Core::FChildProcess Child(Core::OwnProgram(), FStrings{"--say-words", "one", "two"}, [Hears = Heard.Ear()](const std::string& Line)
				{
					if (Line == "word one")
					{
						throw FError("not this one");
					}
					Hears(Line);
				});
				CHECK(Heard.Waits("word two"));
				Child.Stop(120);
			}
			CHECK(Has(Log.Text(), "telling what another program says: not this one"));
		});
		Run("child: one that does not end by itself is ended", []
		{
			FHeard Heard;
			Core::FChildProcess Child(Core::OwnProgram(), {"--say-words", "stay"}, Heard.Ear());
			CHECK(Heard.Waits("word stay"));
			Child.Stop(0);
			CHECK(!Child.IsRunning());
			CHECK_ERROR("could not be started", std::ignore = Core::FChildProcess(OwnTempPath("no_program"), {}, Heard.Ear()));
		});
		Run("child: one run to its end gives its last lines and what it ended with, and finds what it was given in its environment", []
		{
			const auto GoOn = []() noexcept
			{ return true; };
			std::vector<std::string> Words = {"--say-words"};
			for (int Index = 0; Index < 200; ++Index)
			{
				Words.push_back(std::to_string(Index));
			}
			Words.emplace_back("leave");
			const Core::FProgramResult Result = Core::RunToEnd(Core::OwnProgram(), Words, {{"STRATA_TEST_WORD", "a/secret café"}}, "hello", GoOn);
			CHECK(Result.Code == 7 && Result.Lines.size() == 200 && Result.Lines.front() == "word 3");
			CHECK(Result.Lines.at(198) == "found a/secret café" && Result.Lines.at(199) == "heard hello");
			CHECK(Core::EnvironmentValue("STRATA_TEST_WORD").empty()); // in its own alone
			// A line longer than 64 KiB is cut, where a letter begins (S49): "heard " and 65,529 x's, then an é across the cut.
			const std::string Long = std::string(65529, 'x') + "\xC3\xA9" + std::string(100000, 'y');
			const Core::FProgramResult Cut = Core::RunToEnd(Core::OwnProgram(), {"--say-words", "leave"}, {}, Long, GoOn);
			CHECK(Cut.Lines.back().size() == 65535 && Cut.Lines.back().starts_with("heard xx") && Cut.Lines.back().ends_with("xx"));
			CHECK_ERROR("stopped before it was done", Core::RunToEnd(Core::OwnProgram(), {"--say-words", "stay"}, {}, "", []() noexcept
			{ return false; }));
		});
		Run("child: what it is given in its environment takes the place of this program's own, whatever the case of its name", []
		{
#ifdef _WIN32
			for (const wchar_t* Own : {L"mine", L""})
			{
				SetEnvironmentVariableW(L"STRATA_TEST_WORD", Own);
				const Core::FProgramResult Result = Core::RunToEnd(Core::OwnProgram(), {"--say-words", "leave"}, {{"strata_test_word", "given"}}, "x", []() noexcept
				{ return true; });
				CHECK_EQ(std::ranges::count(Result.Lines, std::string("found given")), 1);
			}
			SetEnvironmentVariableW(L"STRATA_TEST_WORD", nullptr);
#else
			// Elsewhere the case of a name counts: the same name in the same case takes the place of this program's own.
			setenv("STRATA_TEST_WORD", "mine", 1);
			const Core::FProgramResult Result = Core::RunToEnd(Core::OwnProgram(), {"--say-words", "leave"}, {{"STRATA_TEST_WORD", "given"}}, "x", []() noexcept
			{ return true; });
			CHECK_EQ(std::ranges::count(Result.Lines, std::string("found given")), 1);
			unsetenv("STRATA_TEST_WORD");
#endif
		});
	}
} // namespace

extern const FArea BasicsChildProcessTests;
constinit const FArea BasicsChildProcessTests("child", {}, BasicsChildProcessTestsEach);
