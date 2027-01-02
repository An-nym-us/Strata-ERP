// strata serve as a person starts it, on a database of its own: what it says to whoever is at its console, and what a stranger gets
// who a tunnel on the same computer passes on without a word.
#include "databases/ManagerWorld.h"
#include "Harness.h"
#include "Strata/Server.h"
#include "basics/ChildProcess.h"
#include "basics/Crypto.h"
#include "basics/Secrets.h"
#include "basics/Text.h"
#include "databases/DatabaseServers.h"
#include "databases/DatabasesWorld.h"
#include "server/Certificate.h"
#include "server/HttpEdge.h"
#include "server/PublicDemo.h"
#include "server/ServerSettings.h"
#include "storage/PostgresConnection.h"
#include "storage/PostgresDatabases.h"
#include "storage/PostgresSql.h"
#include "worlds/FixedText.h"
#include "worlds/LoginWorld.h"
#include "worlds/TestDatabase.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	constexpr FFixedText Local = "127.0.0.1";

	int FreePort()
	{
		Server::FServer One;
		std::string ErrorText;
		CHECK(One.Start(Local, 0, ErrorText));
		return One.Port();
	}

	// A server that runs until the test is over, and what it has said.
	class FStarted
	{
	public:
		explicit FStarted(const FStrings& Words, const std::string& Given = "")
		{
			Process = std::make_unique<Core::FChildProcess>(StrataProgram(), Words, [this](const std::string& Line)
			{ Hear(Line); });
			Process->WriteLine(Given);
		}
		~FStarted()
		{
			TakeDown("ending the server", [this]
			{ Process->Stop(0); }); // nothing closes its input, which it does not read
		}
		FStarted(const FStarted&) = delete;
		FStarted& operator=(const FStarted&) = delete;
		FStarted(FStarted&&) = delete;
		FStarted& operator=(FStarted&&) = delete;

		// All it said until a line with `Text`, or until it ended. One that runs for ten minutes without it hangs, and the test says
		// so with what was heard of it: a start takes seconds, on a busy computer a minute or two (812).
		std::string SaysUntil(const std::string& Text)
		{
			const auto Until = std::chrono::steady_clock::now() + std::chrono::minutes(10);
			std::unique_lock<std::mutex> Lock(Mutex);
			while (!Has(Said, Text) && Process->IsRunning())
			{
				if (std::chrono::steady_clock::now() >= Until)
				{
					throw FError("the server runs and has not said '" + Text + "' in ten minutes; it said: " + Said);
				}
				Heard.wait_for(Lock, std::chrono::milliseconds(100));
			}
			return Said;
		}

		// Closes its input, at which one behind a front door ends by itself.
		void CloseAndWait()
		{
			Process->Stop(300);
		}

	private:
		void Hear(const std::string& Line)
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			Said += Line + "\n";
			Heard.notify_all();
		}
		std::mutex Mutex{};
		std::condition_variable Heard{};
		std::string Said{};
		std::unique_ptr<Core::FChildProcess> Process{}; // last: it speaks to the others
	};

	std::string After(const std::string& Said, const std::string& Words)
	{
		const size_t At = Said.find(Words);
		return At == std::string::npos ? "" : Said.substr(At + Words.size(), Said.find_first_of("\r\n ,.", At + Words.size()) - At - Words.size());
	}

	// What a program said that has ended with 1.
	std::string SaysAndEnds(const FStrings& Words, const Core::FEnvironment& Environment = {})
	{
		const Core::FProgramResult Result = Core::RunToEnd(StrataProgram(), Words, Environment, "", []() noexcept
		{ return true; });
		CHECK_EQ(Result.Code, 1);
		std::string Said;
		for (const std::string& Line : Result.Lines)
		{
			Said += Line + "\n";
		}
		return Said;
	}

	// A database of its own, and strata's words to serve it alone at a port that was free.
	struct FServedWorld
	{
		FOwnFolder Own{"served"};
		std::string Name = "served" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
		std::string User{}; // empty: the tests' own
		int Port = FreePort();

		FServedWorld() noexcept(false)
		{
			Core::MakeDatabase(Program().Postgres, Name);
		}
		// It belongs to a PostgreSQL user who has nothing else.
		void GiveToOwnUser()
		{
			Core::FPostgresConnection Connection(Program().Postgres);
			User = Name + "_owner";
			Connection.RunStatement("CREATE ROLE " + Connection.QuotedName(User) + " LOGIN", "making a user");
			Connection.RunStatement("ALTER DATABASE " + Connection.QuotedName(Name) + " OWNER TO " + Connection.QuotedName(User), "giving the user a database");
		}
		~FServedWorld()
		{
			TakeDown("removing the database and its user", [this]
			{
				RemoveTestDatabase(Name);
				if (!User.empty())
				{
					Core::FPostgresConnection Connection(Program().Postgres);
					Connection.RunStatement("DROP ROLE " + Connection.QuotedName(User), "removing a user");
				}
			});
		}
		FServedWorld(const FServedWorld&) = delete;
		FServedWorld& operator=(const FServedWorld&) = delete;
		FServedWorld(FServedWorld&&) = delete;
		FServedWorld& operator=(FServedWorld&&) = delete;

		[[nodiscard]] FStrings Words(const FStrings& More = {}) const
		{
			FStrings Out = WordsFor("serve", Name, Own.Path, User);
			Out.back() = "--port"; // in place of the word that puts it behind a front door
			Out.push_back(std::to_string(Port));
			Out.insert(Out.end(), More.begin(), More.end());
			return Out;
		}
		// A statement as the tests' own user, in this database.
		void RunInside(const std::string& Statement) const
		{
			std::string There;
			for (const auto& [Part, Value] : PostgresParts())
			{
				There += Part + "=" + (Part == "dbname" ? Name : Value) + " ";
			}
			RunByHand("[public]", Statement, There);
		}
		[[nodiscard]] std::string AsUser() const
		{
			std::string Out;
			for (const auto& [Part, Value] : PostgresParts())
			{
				Out += Part == "dbname" ? "" : Part + "=" + (Part == "user" ? User : Value) + " ";
			}
			return Out;
		}
		// The administrator chooses AdminPassword, from the console.
		void SetPassword() const
		{
			FStrings Words = WordsFor("passwd", Name, Own.Path, User);
			Words.emplace_back("admin");
			CHECK_EQ(Core::RunToEnd(StrataProgram(), Words, {}, AdminPassword, []() noexcept
			{ return true; })
			             .Code,
			         0);
		}
		// The administrator's session, once the server listens.
		Server::FHeaders LogIn(FStarted& Server) const
		{
			Server.SaysUntil("press Ctrl+C");
			const std::string Cookie = "session_id=" + CookieSet(Ask("POST", "/api/session/login", {{"login", "admin"}, {"password", AdminPassword}}), "session_id");
			return {{"Cookie", Cookie}};
		}
		// As a stranger's request comes out of a forwarder that adds nothing: from this computer, naming it as they like.
		[[nodiscard]] Server::FReply Ask(const std::string& Method, const std::string& Path, const FJsonDoc& Body = nullptr, Server::FHeaders Who = {}) const
		{
			Who.emplace_back("Host", "localhost:" + std::to_string(Port));
			return Server::Request(Local, Port, Method, Path, Body.is_null() ? "" : Body.dump(), Who);
		}
	};

	void DatabasesServeTestsEach()
	{
		Run("serve: a new database is begun with the code on the console alone, and never with admin/admin", []
		{
			if (!OnPostgres())
			{
				Skip("databases are PostgreSQL's");
				return;
			}
			const FServedWorld World;
			const auto LogIn = [&](const std::string& Password)
			{ return World.Ask("POST", "/api/session/login", {{"login", "admin"}, {"password", Password}}); };
			{
				FStarted Server(World.Words());
				const std::string Code = After(Server.SaysUntil("press Ctrl+C"), "with this code as the password: ");
				CHECK_EQ(Code.size(), size_t{20});
				CHECK_EQ(LogIn("admin").Status, 403);
				const Server::FReply In = LogIn(Code);
				CHECK_EQ(In.Status, 200);
				CHECK_EQ(World.Ask("POST", "/api/session/password", {{"new", "chosen at once"}}, {{"Cookie", "session_id=" + CookieSet(In, "session_id")}}).Status, 200);
				CHECK_EQ(LogIn(Code).Status, 401);
			}
			FStarted Again(World.Words());
			CHECK(!Has(Again.SaysUntil("press Ctrl+C"), "first login"));

			// What a server behind the front door prints is in the log of every database: that a password is missing, never the code.
			const FServedWorld Served;
			const auto Behind = [&]
			{
				FStarted Server(WordsFor("serve", Served.Name, Served.Own.Path, ""), "a secret");
				const std::string Said = Server.SaysUntil(Databases::ReadyLine);
				CHECK_EQ(Has(Said, Databases::ReadyLine) && !Has(Said, "with this code") ? "" : Said, "");
				return Has(Said, "nobody can log in as admin: `strata passwd admin -d " + Served.Name + "` sets one");
			};
			CHECK(Behind());
			Served.SetPassword(); // as README has it done for several servers of one database as well
			CHECK(!Behind());
		});

		Run("strata views: the screens changed in the browser are listed and taken back from the console, and nothing else is", []
		{
			if (!OnPostgres())
			{
				Skip("databases are PostgreSQL's");
				return;
			}
			const FServedWorld World;
			const auto Views = [&](const FStrings& More)
			{
				FStrings Words = WordsFor("views", World.Name, World.Own.Path);
				Words.insert(Words.end(), More.begin(), More.end());
				const Core::FProgramResult Result = Core::RunToEnd(StrataProgram(), Words, {}, "", []
				{ return true; });
				std::string Said;
				for (const std::string& Line : Result.Lines)
				{
					Said += Line;
					Said += '\n';
				}
				return std::pair(Result.Code, Said);
			};
			World.SetPassword();
			CHECK(Has(Views({}).second, "no screen was changed"));
			const auto [NoWord, Usage] = Views({"--take-back"});
			CHECK(NoWord != 0 && Has(Usage, "strata views [<apps-folder>]"));
			{
				FStarted Server(World.Words());
				const FJsonDoc Change{{"model", "res.partner"}, {"view_type", "form"}, {"version", 0}, {"arch", R"(<xpath expr="/form" position="inside"><p>Hello</p></xpath>)"}};
				const Server::FReply Saved = World.Ask("POST", "/api/debug/view/save", Change, World.LogIn(Server));
				CHECK_EQ(Saved.Status == 200 ? "" : Saved.Body, "");
			}
			const auto [Listed, Lines] = Views({});
			CHECK(Listed == 0 && Has(Lines, "  res.partner  form  1 change, last by "));
			const auto [Wrong, Why] = Views({"--take-back", "1"}); // a view of base's, which is nobody's change
			CHECK(Wrong != 0 && Has(Why, "no screen is changed under the number 1"));
			CHECK(Has(Views({}).second, "1 change"));
			const std::string Before = Lines.substr(0, Lines.find("  res.partner")); // the last word of it is the number
			const auto [Gone, Said] = Views({"--take-back", Before.substr(Before.rfind('\n') + 1)});
			CHECK(Gone == 0 && Has(Said, "1 screen is as the apps ship it again"));
			CHECK(Has(Views({}).second, "no screen was changed"));
		});

		Run("serve: a new database is prepared for the administrator it is told, and not at all for one without a login (579)", []
		{
			if (!OnPostgres())
			{
				Skip("databases are PostgreSQL's");
				return;
			}
			const FServedWorld World;
			const auto Prepare = [&](const std::string& Login)
			{
				return Core::RunToEnd(StrataProgram(), WordsFor("prepare-database", World.Name, World.Own.Path), {}, FJsonDoc{{"login", Login}, {"password", AdminPassword}}.dump(), []() noexcept
				{ return true; });
			};
			for (const char* None : {"", "  "})
			{
				const Core::FProgramResult Refused = Prepare(None);
				CHECK(Refused.Code != 0 && std::ranges::any_of(Refused.Lines, [](const std::string& Line) noexcept
				{ return Has(Line, "the first administrator needs a login"); }));
			}
			CHECK_EQ(Prepare("boss").Code, 0);
			FStarted Server(World.Words());
			CHECK(!Has(Server.SaysUntil("press Ctrl+C"), "first login"));
			const auto LogIn = [&](const char* Login, const std::string& Password)
			{ return World.Ask("POST", "/api/session/login", {{"login", Login}, {"password", Password}}).Status; };
			CHECK_EQ(LogIn("boss", AdminPassword), 200);
			CHECK(LogIn("admin", "admin") != 200 && LogIn("admin", AdminPassword) != 200);
		});

		Run("serve: the database manager is where the console says, and nowhere for who only seems to be at this computer", []
		{
			if (!OnPostgres())
			{
				Skip("databases are PostgreSQL's");
				return;
			}
			const FServedWorld World;
			FStrings Words = World.Words();
			WriteText(World.Own.Path / "strata.conf", "[options]\ndbfilter = ^" + World.Name + "$\nadmin_passwd = " + Core::Crypto::HashPassword(Master) + "\n");
			Words.erase(std::ranges::find(Words, "--database"), std::ranges::find(Words, World.Name) + 1);
			Words.insert(Words.end(), {"-c", Core::Utf8Of(World.Own.Path / "strata.conf")});
			const FileSystem::path File = World.Own.Path / "database-manager.txt";
			FileSystem::create_directory(World.Own.Path / "pages");
			WriteText(World.Own.Path / "pages" / "index.html", "<!DOCTYPE html><title>the client</title>");
			Words.insert(Words.end(), {"--client", Core::Utf8Of(World.Own.Path / "pages")});
			const std::string Place = Server::DatabasesPath;
			{
				FStarted Server(Words);
				const std::string Key = After(Server.SaysUntil("is in "), "/databases?key=");
				CHECK_EQ(Key.size(), size_t{32});
				CHECK_EQ(TextOf(File), "http://localhost:" + std::to_string(World.Port) + "/databases?key=" + Key + "\n");
				// A browser that opens it, on a server without databases, is shown the page; whoever has another key is told what everybody is (1052).
				const Server::FReply Opened = World.Ask("GET", "/databases?key=" + Key);
				CHECK_EQ(Opened.Status, 303);
				const std::string Cookie = Opened.Header("Set-Cookie");
				CHECK_EQ(World.Ask("GET", "/web", nullptr, {{"Cookie", Cookie.substr(0, Cookie.find(';'))}}).Status, 200);
				CHECK_EQ(World.Ask("GET", "/web").Status, 404);
				CHECK_EQ(World.Ask("GET", "/databases?key=" + Key.substr(1)).Body, World.Ask("GET", "/anything").Body);
				CHECK_EQ(World.Ask("HEAD", "/databases?key=" + Key).Status, 404);
				for (const Server::FHeaders& Stranger : {Server::FHeaders{}, Server::FHeaders{{"Cookie", "strata_manager=" + Key.substr(1)}}, Server::FHeaders{{"Cookie", "strata_manager=" + Key}, {"X-Forwarded-For", "8.8.8.8"}},
				                                         Server::FHeaders{{"Cookie", "strata_manager=" + Key}, {"x-client-ip", "8.8.8.8"}}, Server::FHeaders{{"Cookie", "strata_manager=" + Key}, {"CF-Visitor", "{}"}}, Server::FHeaders{{"Cookie", "strata_manager=" + Key}, {"X-Forwarded-Server", "front"}}})
				{
					const Server::FReply Entered = World.Ask("POST", Place + "/enter", {{"password", Master}}, Stranger);
					CHECK(Entered.Status == 404 && !Has(Entered.Body, "NoDatabaseHere") && !Has(Entered.Body, "pass"));
					CHECK_EQ(World.Ask("GET", "/api/session", nullptr, Stranger).Body, World.Ask("GET", Place, nullptr, Stranger).Body); // no hint of it
				}
				CHECK_EQ(World.Ask("POST", Place + "/enter", {{"password", Master}}, {{"Cookie", "strata_manager=" + Key}}).Status, 200);
			}
			Words.insert(Words.end(), {"--proxy-from", "127.0.0.1"});
			FStarted Behind(Words); // told of a proxy: nobody is at this computer, whatever a request shows
			CHECK(Has(Behind.SaysUntil("the database manager"), "answers nobody"));
			CHECK(!FileSystem::exists(File));
		});

		Run("serve: a PostgreSQL on another computer is not connected to without a certificate that is checked, and less is said loudly", []
		{
			const FOwnFolder Own("away");
			const std::string File = Core::Utf8Of(Own.Path / "strata.conf");
			const std::string Apps = Core::Utf8Of(Own.Path);
			const auto Serve = [&](const std::string& Settings, const FStrings& More, const Core::FEnvironment& Environment)
			{
				WriteText(Own.Path / "strata.conf", "[options]\n" + Settings);
				FStrings Words = {"serve", Apps, "-c", File, "--allow-unsafe-start"}; // a build folder is for the tests' own account to change
				Words.insert(Words.end(), More.begin(), More.end());
				return SaysAndEnds(Words, Environment);
			};
			const std::string Refused = "PostgreSQL is on another computer";
			const std::string Loud = "THE CONNECTION TO POSTGRESQL IS NOT SAFE";
			CHECK(Has(Serve("db_name = x\n", {"--db_sslmode", "require"}, {{"PGHOST", "db.invalid"}}), Refused));
			// libpq's own variables count as they do when it connects.
			CHECK(Has(Serve("", {"--db", "postgres:dbname=x sslmode=prefer"}, {{"PGHOST", "db.invalid"}}), Refused));
			CHECK(Has(Serve("db_host = localhost\ndb_name = x\n", {"--db_sslmode", "prefer"}, {{"PGHOSTADDR", "192.0.2.1"}}), Refused));
			// With less in the file it is tried, after a warning; that name leads nowhere. The door of many databases says it as well.
			CHECK(Has(Serve("db_host = db.invalid\ndb_name = x\ndb_sslmode = require\n", {}, {}), Loud));
			CHECK(Has(Serve("db_host = db.invalid\ndbfilter = %d\ndb_sslmode = require\n", {"--port", std::to_string(FreePort())}, {}), Loud));
			const std::string Checked = Serve("db_host = db.invalid\ndb_name = x\n", {}, {});
			CHECK(!Has(Checked, Loud) && Has(Checked, "could not open the database")); // it came as far as the others
		});

		Run("serve: a request may hold as much memory as the settings say, no limit is said loudly, and one that cannot be read ends the program", []
		{
			for (const char* Wrong : {"lots", "0x10", "-1", "1.5", "17592186044416"}) // the last: one more than this computer can count the bytes of
			{
				CHECK(Has(SaysAndEnds({}, {{"STRATA_MEMORY_MB", Wrong}}), "STRATA_MEMORY_MB is not a whole number of megabytes"));
			}
			const FOwnFolder Own("unlimited");
			const FStrings Nowhere{"serve", Core::Utf8Of(Own.Path), "--allow-unsafe-start", "--db_host", "127.0.0.1", "--db_port", "1", "-d", "x"};
			for (const char* Right : {"0", "1048576", "", " 512 "}) // 0 is no limit
			{
				CHECK(Has(SaysAndEnds(Nowhere, {{"STRATA_MEMORY_MB", Right}}), "could not open the database")); // it came as far as the others
			}
			CHECK(!Has(SaysAndEnds(Nowhere, {{"STRATA_MEMORY_MB", "17592186044415"}}), "is not a whole number of megabytes")); // one, though more than the setting takes
			const auto With = [&](const char* Megabytes)
			{
				FStrings Out = Nowhere;
				Out.insert(Out.end(), {"--limit-memory-mb", Megabytes});
				return Out;
			};
			CHECK(Has(SaysAndEnds(With("0")), "MEMORY IS NOT LIMITED"));
			FStrings Everybody = With("0");
			Everybody.insert(Everybody.end(), {"--limit-memory-all-mb", "0"});
			CHECK(Has(SaysAndEnds(With("0")), "leaves to everybody") && Has(SaysAndEnds(Everybody), "all of the computer's memory, and end this server"));
			Everybody.insert(Everybody.end(), {"--limit-memory-mb", "1"});
			CHECK(Has(SaysAndEnds(Everybody), "limit_memory_all_mb is 0"));
			for (const std::string& Limited : {SaysAndEnds(With("1")), SaysAndEnds(Nowhere)})
			{
				CHECK(!Has(Limited, "MEMORY IS NOT LIMITED") && Has(Limited, "could not open the database")); // it came as far as the others
			}
			if (!OnPostgres())
			{
				Skip("databases are PostgreSQL's");
				return;
			}
			const FServedWorld World;
			World.SetPassword();
			FStarted Server(World.Words({"--limit-memory-mb", "1"}));
			const Server::FHeaders Admin = World.LogIn(Server);
			FJsonDoc Many = FJsonDoc::array();
			for (int Nth = 0; Nth < 60; ++Nth)
			{
				Many.push_back({{"name", "One"}, {"street", std::string(20000, 'x')}});
			}
			for (int Nth = 0; Nth < 60; Nth += 10)
			{ // each is less than a megabyte to save
				const FJsonDoc Values(Many.begin() + Nth, Many.begin() + Nth + 10);
				const Server::FReply Made = World.Ask("POST", "/api/models/res.partner/create", {{"values", Values}}, Admin);
				CHECK_EQ(Made.Status == 200 ? "" : Made.Body, "");
			}
			const auto Read = [&](int Limit)
			{ return World.Ask("POST", "/api/models/res.partner/search", {{"domain", FJsonDoc::array({FJsonDoc::array({"name", "=", "One"})})}, {"fields", FJsonDoc::array({"street"})}, {"limit", Limit}}, Admin); };
			CHECK_EQ(Read(10).Status == 200 ? "" : Read(10).Body, "");
			const Server::FReply Refused = Read(60);
			CHECK(Refused.Status == 422 && Has(Refused.Body, "more than 1 MB"));
		});

		Run("serve: all requests together hold what the settings say, and a request lasts as long", []
		{
			if (!OnPostgres())
			{
				Skip("databases are PostgreSQL's");
				return;
			}
			FServedWorld const World;
			World.SetPassword();
			World.RunInside("INSERT INTO res_partner (name, street, active) SELECT 'One', repeat('x', 100000), true FROM generate_series(1, 60)");
			const FJsonDoc Read{{"fields", FJsonDoc::array({"street"})}, {"domain", FJsonDoc::array({FJsonDoc::array({"name", "=", "One"})})}};
			Server::FHeaders Admin; // logged in once, at a server that takes its time: on a busy computer a login may need longer than a second
			{
				FStarted Server(World.Words({"--limit-memory-all-mb", "2"}));
				Admin = World.LogIn(Server);
				const Server::FReply Busy = World.Ask("POST", "/api/models/res.partner/search", Read, Admin);
				CHECK_EQ(Busy.Status == 503 && Has(Busy.Body, "for everybody together") ? "" : Busy.Body.substr(0, 300), "");
				CHECK_EQ(World.Ask("POST", "/api/models/res.partner/count", FJsonDoc::object(), Admin).Status, 200);
			}
			World.RunInside("CREATE FUNCTION slow() RETURNS trigger LANGUAGE plpgsql AS $$ BEGIN PERFORM pg_sleep(1.2); RETURN NULL; END $$; "
			                "CREATE TRIGGER slow AFTER UPDATE ON res_partner FOR EACH STATEMENT EXECUTE FUNCTION slow()");
			const FJsonDoc Rename{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "res.partner.write"}, {"params", {{"ids", {1}}, {"values", {{"name", "Slow"}}}}}};
			{
				const FJsonDoc Count{{"jsonrpc", "2.0"}, {"id", 2}, {"method", "res.partner.count"}, {"params", FJsonDoc::object()}};
				FStarted Server(World.Words({"--limit-time-batch", "1"}));
				Server.SaysUntil("press Ctrl+C");
				CHECK(Has(World.Ask("POST", "/api/rpc/atomic", FJsonDoc::array({Rename, Count, Count}), Admin).Body, "limit_time_batch"));
			}
			FStarted Server(World.Words({"--limit-time-request", "1"}));
			Server.SaysUntil("press Ctrl+C");
			const Server::FReply Said = World.Ask("POST", "/api/rpc", FJsonDoc::array({Rename, Rename}), Admin);
			const FJsonDoc Replies = JsonOf(Said);
			// On a busy computer the second may be over before the first call begins: then the whole request is refused, as one.
			CHECK(Has(Replies.is_array() ? Replies[1].dump() : Said.Body, "limit_time_request"));
		});

		Run("serve: what only reads is asked of db_read_hosts, from the first request that does", []
		{
			if (!OnPostgres())
			{
				Skip("databases are PostgreSQL's");
				return;
			}
			const FServedWorld World;
			World.SetPassword();
			const auto Readers = [&]
			{
				Core::FParams Database;
				Database.Add(Core::FVal::OfStr(World.Name));
				return std::string(PQgetvalue(Core::FPostgresConnection(Program().Postgres).RunPrepared("SELECT count(*) FROM pg_catalog.pg_stat_activity WHERE application_name LIKE 'strata-read:%' AND datname = $1", Database, "counting connections").get(), 0, 0));
			};
			std::string Host = "localhost";
			for (const auto& [Part, Value] : PostgresParts())
			{
				Host = Part == "host" ? Value : Host;
			}
			const auto CountOfOne = [&World](const Server::FHeaders& Admin)
			{ return World.Ask("POST", "/api/models/res.partner/count", {{"domain", {{"name", "=", "One"}}}}, Admin).Body; };
			{
				FStarted Server(World.Words({"--db_read_hosts", Host}));
				const Server::FHeaders Admin = World.LogIn(Server);
				CHECK_EQ(Readers(), std::string("0"));
				CHECK_EQ(World.Ask("POST", "/api/models/res.partner/create", {{"values", {{"name", "One"}}}}, Admin).Status, 200);
				CHECK_EQ(Readers(), std::string("0"));
			}
			{ // another one, which knows of nothing this person saved a moment ago
				FStarted Server(World.Words({"--db_read_hosts", Host}));
				const Server::FHeaders Admin = World.LogIn(Server);
				CHECK_EQ(Readers(), std::string("0"));
				CHECK_EQ(CountOfOne(Admin), std::string(R"({"count":1})"));
				CHECK_EQ(Readers(), std::string("1"));
			}
		});

		Run("serve: a public demo does not start while something is left open, and says what, before it loads anything", []
		{
			const FOwnFolder Own("demo");
			const std::string Apps = Core::Utf8Of(BuiltFolder() / "apps");
			const std::string Title = "NOT SAFE AS A PUBLIC DEMO";
			const std::string List = Core::Utf8Of(Own.Path / "apps.allowed");
			const auto Says = [&](const FStrings& More)
			{
				FStrings Words{"serve", Apps, "--db_host", "127.0.0.1", "--db_port", "1", "-d", "x", "--public-demo"};
				Words.insert(Words.end(), More.begin(), More.end());
				return SaysAndEnds(Words);
			};
			// What another start may be allowed to do, a demo may not: typed or, as anybody writes it down, in the settings file.
			const std::string Typed = Says({"--apps-trust-folder", "--allow-unsafe-start", "--limit-memory-mb", "0"});
			CHECK(Has(Typed, Title) && Has(Typed, "proxy_from is missing") && Has(Typed, "limit_memory_mb = 0") && Has(Typed, "apps_trust_folder is on") && Has(Typed, "allow_unsafe_start is on"));
			WriteText(Own.Path / "demo.conf", "[options]\npublic_demo = True\nproxy_from = 127.0.0.1\nallow_unsafe_start = True\n");
			const std::string Written = Says({"-c", Core::Utf8Of(Own.Path / "demo.conf")});
			CHECK(Has(Written, Title) && Has(Written, "allow_unsafe_start is on") && !Has(Written, "apps_trust_folder is on") && Has(Written, List + " is missing"));
			// With a list and nothing else open it goes on, to what every server is asked: the tests' own account can change this program.
			WriteText(Own.Path / "apps.allowed", "");
			const std::string Closed = Says({"--proxy-from", "127.0.0.1", "--apps-allowed", List});
			CHECK(!Has(Closed, Title) && Has(Closed, "THE SERVER DOES NOT START"));
		});

		Run("serve: a public demo's database is asked what its user may do, and whether the administrator has a password", []
		{
			if (!OnPostgres())
			{
				Skip("databases are PostgreSQL's");
				return;
			}
			FServedWorld World;
			std::optional<FLoginWorld> Asked(std::in_place); // the database this process has open, whose administrator is asked about
			const auto LeftOpen = [&](const std::string& As)
			{
				Server::FServerSettings Settings;
				Settings.Storage = "postgres:" + As + " dbname=" + World.Name;
				std::string Out;
				for (const std::string& Line : Server::LeftOpenInDatabase(Settings))
				{
					Out += Line + "\n";
				}
				return Out;
			};
			CHECK(Has(LeftOpen(Program().Postgres), "is a superuser"));
			World.GiveToOwnUser();
			CHECK_EQ(LeftOpen(World.AsUser()), "");
			World.RunInside("CREATE EXTENSION dblink");
			CHECK(Has(LeftOpen(World.AsUser()), "PostgreSQL may connect to other servers or run programs from this database: it has the extension dblink. "));
			World.RunInside("DROP EXTENSION dblink");
			Asked.emplace(false); // as made: nobody has chosen a password
			CHECK(Has(LeftOpen(World.AsUser()), "the administrator has no password yet"));
		});

		Run("serve: which databases a PostgreSQL user has besides the one connected to", []
		{
			if (!OnPostgres())
			{
				Skip("databases are PostgreSQL's");
				return;
			}
			FServedWorld World;
			FServedWorld Other;
			World.GiveToOwnUser();
			const std::string As = World.AsUser();
			CHECK(!Core::ReachesOtherDatabases(As + " dbname=" + World.Name));
			CHECK(Core::ReachesOtherDatabases(As + " dbname=" + Other.Name)); // from there its own is another
			CHECK(Core::ReachesOtherDatabases(Program().Postgres));
			Core::FPostgresConnection Connection(Program().Postgres);
			const Core::FSql User = Connection.QuotedName(World.User);
			const auto IsNoticed = [&](Core::FSqlView Given, Core::FSqlView Taken)
			{
				Connection.RunStatement(Given, "giving a right");
				CHECK(Core::ReachesOtherDatabases(As + " dbname=" + World.Name));
				Connection.RunStatement(Taken, "taking it back");
				CHECK(!Core::ReachesOtherDatabases(As + " dbname=" + World.Name));
			};
			IsNoticed("ALTER ROLE " + User + " CREATEDB", "ALTER ROLE " + User + " NOCREATEDB");
			IsNoticed("ALTER ROLE " + User + " REPLICATION", "ALTER ROLE " + User + " NOREPLICATION");
			IsNoticed("GRANT pg_read_all_data TO " + User, "REVOKE pg_read_all_data FROM " + User);
			IsNoticed("GRANT pg_write_all_data TO " + User, "REVOKE pg_write_all_data FROM " + User);
			// Whoever logs in is asked about, not whom they say they are afterwards: they may go back.
			const std::string Hidden = Program().Postgres + " options='-c role=" + World.User + "'";
			CHECK(Core::ReachesOtherDatabases(Hidden) && Core::ReachesServerComputer(Hidden));
			// A public demo by itself may have none besides its own; behind a front door the others are served as well.
			CHECK(Fresh({}));
			const FLoginWorld Asked; // an administrator is asked about too
			const auto MayHaveOthers = [&](bool bBehind)
			{
				Server::FServerSettings Settings;
				Settings.Storage = "postgres:" + As + " dbname=" + Other.Name;
				Settings.bBehind = bBehind;
				return std::ranges::none_of(Server::LeftOpenInDatabase(Settings), [](const std::string& Said) noexcept
				{ return Has(Said, "owns other databases"); });
			};
			CHECK(!MayHaveOthers(false) && MayHaveOthers(true));
		});

		Run("serve: whether PostgreSQL reaches other servers or runs unsafe code from a database", []
		{
			if (!OnPostgres())
			{
				Skip("databases are PostgreSQL's");
				return;
			}
			FServedWorld World;
			World.GiveToOwnUser();
			const std::string As = World.AsUser() + " dbname=" + World.Name;
			CHECK_EQ(Core::WaysToOtherServers(As), "");
			Core::FPostgresConnection Connection(Program().Postgres);
			const Core::FSql User = Connection.QuotedName(World.User);
			// untested by every version: the role for subscriptions came with PostgreSQL 16, which the tests run on or later
			Connection.RunStatement("GRANT pg_create_subscription TO " + User, "giving a right");
			CHECK_EQ(Core::WaysToOtherServers(As), "its user is in pg_create_subscription");
			Connection.RunStatement("REVOKE pg_create_subscription FROM " + User, "taking it back");
			// Each by its name, and one nobody put on the list of the harmless as well as those known to reach out (910).
			for (const std::string Name : {"extension dblink", "extension postgres_fdw", "extension file_fdw", "extension pg_walinspect", "language unsafe", "function public.own_code(text)"})
			{
				const std::string OfFunction = Name.starts_with("function") ? " RETURNS text LANGUAGE internal AS 'upper'" : "";
				const std::string Rest = Name.starts_with("language") ? " HANDLER plpgsql_call_handler" : OfFunction;
				World.RunInside(std::format("CREATE {}{}", Name, Rest));
				CHECK_EQ(Core::WaysToOtherServers(As), "it has the " + Name);
				World.RunInside("DROP " + Name);
			}
			World.RunInside("CREATE EXTENSION dblink; CREATE EXTENSION file_fdw");
			CHECK_EQ(Core::WaysToOtherServers(As), "it has the extension dblink, it has the extension file_fdw");
			World.RunInside("DROP EXTENSION dblink; DROP EXTENSION file_fdw");
			// Ones that reach nothing, in C as they are, a function in a safe language, and what anybody may make that PostgreSQL
			// itself calls "internal": an aggregate, and a type of ranges with the functions it brings.
			World.RunInside("CREATE EXTENSION pg_trgm; CREATE EXTENSION hstore; CREATE FUNCTION public.fine() RETURNS int LANGUAGE sql AS 'SELECT 1'; "
			                "CREATE AGGREGATE public.total(int) (SFUNC = pg_catalog.int4pl, STYPE = int); CREATE TYPE public.span AS RANGE (SUBTYPE = float8)");
			CHECK_EQ(Core::WaysToOtherServers(As), "");
		});

		Run("serve: a PostgreSQL user who rules PostgreSQL's computer is warned of at every start, and a public demo's front door ends", []
		{
			if (!OnPostgres())
			{
				Skip("databases are PostgreSQL's");
				return;
			}
			const std::string Loud = "STRATA'S POSTGRESQL USER MAY DO TOO MUCH";
			FServedWorld const World;
			{
				FStarted Server(World.Words()); // as the tests' own user, a superuser
				CHECK(Has(Server.SaysUntil("press Ctrl+C"), Loud));
			}
			FServedWorld Own;
			Own.GiveToOwnUser();
			{
				FStarted Server(Own.Words());
				const std::string Said = Server.SaysUntil("press Ctrl+C");
				CHECK(Has(Said, "press Ctrl+C") && !Has(Said, Loud));
			}
			// The door of many databases says it once, for all the servers behind it.
			const auto DoorOf = [](const FServedWorld& Of, const FStrings& More)
			{
				FStrings Words = Of.Words(More);
				WriteText(Of.Own.Path / "strata.conf", "[options]\ndbfilter = ^" + Of.Name + "$\n");
				Words.erase(std::ranges::find(Words, "--database"), std::ranges::find(Words, Of.Name) + 1);
				Words.insert(Words.end(), {"-c", Core::Utf8Of(Of.Own.Path / "strata.conf")});
				return Words;
			};
			{
				FStarted Server(DoorOf(World, {}));
				CHECK(Has(Server.SaysUntil("press Ctrl+C"), Loud));
			}
			{
				FStarted Server(DoorOf(Own, {}));
				const std::string Said = Server.SaysUntil("only the account that runs this server may read");
				CHECK(Has(Said, "press Ctrl+C") && !Has(Said, Loud) && Has(Said, "only the account that runs this server may read"));
			}
			{
				// Where the manager's address cannot be written, it is said and everything is served all the same. What is in the way lies in the data folder the
				// server is given, in place of the file the last start left there.
				const FileSystem::path Kept = Own.Own.Path / "database-manager.txt";
				FileSystem::remove(Kept);
				WriteText(Kept / "in the way", "");
				FStarted Server(DoorOf(Own, {}));
				const std::string Said = Server.SaysUntil("It could not be kept in ");
				CHECK(Has(Said, "It could not be kept in ") && Has(Said, "/databases?key="));
				CHECK(Server::Request("127.0.0.1", Own.Port, "GET", "/api/session", "", {}).Status != 0);
			}
			{
				FStarted Behind(WordsFor("serve", World.Name, World.Own.Path, ""), "a secret");
				const std::string Said = Behind.SaysUntil(Databases::ReadyLine);
				CHECK(Has(Said, Databases::ReadyLine) && !Has(Said, Loud));
			}
			const std::string Refused = SaysAndEnds(DoorOf(World, {"--public-demo", "--no-database-list", "--proxy-from", "127.0.0.1"}));
			CHECK(Has(Refused, "NOT SAFE AS A PUBLIC DEMO") && !Has(Refused, Loud));
		});

		Run("serve: a certificate given on the Settings screen is shown for its own names, and never in place of the operator's", []
		{
			if (!OnPostgres())
			{
				Skip("databases are PostgreSQL's");
				return;
			}
			const FServedWorld World;
			World.SetPassword(); // which makes the database and the key secrets are sealed with
			const Core::FCertificate Operators = Core::MakeCertificate({"127.0.0.1"});
			const Core::FCertificate Given = Core::MakeCertificate({"given.localhost"});
			const FileSystem::path Certificate = World.Own.Path / "erp.crt";
			const FileSystem::path Key = World.Own.Path / "erp.key";
			WriteText(Certificate, Operators.Certificate);
			WriteText(Key, Operators.Key);
			Core::SetSecretsFolder(Core::Utf8Of(World.Own.Path));
			const std::string Sealed = Core::SealSecret("certificate key", Given.Key);
			Core::SetSecretsFolder("");
			World.RunInside("INSERT INTO ir_certificate (name, names, certificate, sealed_key, fingerprint, ends_at) VALUES ('given', 'given', '" + Given.Certificate + "', '" + Sealed + "', 'x', now() + interval '300 days')");
			FStarted Server(World.Words({"--certificate", Core::Utf8Of(Certificate), "--key", Core::Utf8Of(Key)}));
			CHECK(Has(Server.SaysUntil("press Ctrl+C"), "press Ctrl+C"));
			const auto Status = [&](const std::string& Name, const Core::FCertificate& Trusted)
			{ return Server::Request(Name, World.Port, "GET", "/api/session", "", {}, "application/json", Trusted.Certificate).Status; };
			CHECK_EQ(Status("given.localhost", Given), 401);
			CHECK_EQ(Status("127.0.0.1", Operators), 401);
			CHECK_EQ(Status("127.0.0.1", Given), 0);
		});

		Run("serve: as it starts, a server seals the phones' seeds kept before, and says when its key is not the one of the others (476, 606)", []
		{
			if (!OnPostgres())
			{
				Skip("databases are PostgreSQL's");
				return;
			}
			const FServedWorld World;
			World.SetPassword();
			World.RunInside("INSERT INTO res_users_twofactor (user_id, secret) SELECT id, 'JBSWY3DPEHPK3PXP' FROM res_users WHERE login = 'admin'");
			const char* const Differs = "this server's secrets.key is not the one this database was sealed with";
			{
				FStarted First(World.Words());
				const std::string Said = First.SaysUntil("press Ctrl+C");
				CHECK(Has(Said, "press Ctrl+C") && !Has(Said, Differs) && !Has(Said, "JBSWY3DPEHPK3PXP"));
			}
			World.RunInside("DO $$ BEGIN IF NOT EXISTS (SELECT 1 FROM res_users_twofactor WHERE secret LIKE 's1:%') THEN RAISE EXCEPTION 'a seed is left as it was'; END IF; END $$");
			World.RunInside("UPDATE ir_config_parameter SET value = 'of another key' WHERE key = 'secrets.key_check'");
			World.RunInside("UPDATE res_users_twofactor SET secret = 'JBSWY3DPEHPK3PXP'");
			FStarted Second(World.Words());
			const std::string Said = Second.SaysUntil("press Ctrl+C");
			CHECK(Has(Said, "press Ctrl+C") && Has(Said, Differs));
			World.RunInside("DO $$ BEGIN IF NOT EXISTS (SELECT 1 FROM res_users_twofactor WHERE secret = 'JBSWY3DPEHPK3PXP') THEN RAISE EXCEPTION 'sealed with a key the others have not'; END IF; END $$");
		});

		Run("serve: a start that fails and a server that is stopped leave no trace of a crash, and one that ended before without a word is told of", []
		{
			if (!OnPostgres())
			{
				Skip("databases are PostgreSQL's");
				return;
			}
			const FServedWorld World;
			const std::filesystem::path Crashes = World.Own.Path / "filestore" / World.Name / "crashes";
			const auto Left = [&]
			{ return std::ranges::count_if(std::filesystem::directory_iterator(Crashes), [](const auto& Entry)
			  { return Core::Utf8Of(Entry.path().filename()).starts_with("crash-"); }); };
			std::filesystem::create_directories(Crashes);
			std::ofstream(Crashes / "crash-1.json") << ""; // as a server leaves it that was ended from outside
			{
				Server::FServer There;
				std::string ErrorText;
				CHECK(There.Start(Local, World.Port, ErrorText));
				const std::string Said = SaysAndEnds(World.Words());
				CHECK_EQ(Has(Said, "ended before with an end without a word: the report is report-") ? "" : Said, "");
			}
			CHECK_EQ(Left(), 0);
			World.RunInside("DO $$ BEGIN IF (SELECT count(*) FROM ir_notice WHERE kind = 'server' AND name LIKE '%ended without being able to say why%') <> 1 THEN RAISE EXCEPTION 'nobody is told'; END IF; END $$");
			FStarted Behind(WordsFor("serve", World.Name, World.Own.Path), "a secret");
			const std::string Said = Behind.SaysUntil(Databases::ReadyLine);
			CHECK_EQ(Has(Said, Databases::ReadyLine) && !Has(Said, "ended before") ? "" : Said, "");
			CHECK_EQ(Left(), 1); // its own, while it runs
			Behind.CloseAndWait();
			CHECK_EQ(Left(), 0);
		});

		Run("serve: a background job's statement may take as long as the settings say", []
		{
			if (!OnPostgres())
			{
				Skip("databases are PostgreSQL's");
				return;
			}
			const FServedWorld World;
			World.SetPassword();
			World.RunInside("CREATE FUNCTION t_slow_file() RETURNS trigger LANGUAGE plpgsql AS $$ BEGIN PERFORM pg_sleep(2.5); RETURN NULL; END $$; "
			                "CREATE TRIGGER t_slow_file BEFORE INSERT ON ir_attachment FOR EACH STATEMENT EXECUTE FUNCTION t_slow_file()");
			FStarted Server(World.Words({"--limit-time-cpu-cron", "1", "--jobs", "1"}));
			const Server::FHeaders Admin = World.LogIn(Server);
			const Server::FReply Begun = World.Ask("POST", "/api/models/res.partner/export", {{"ids", FJsonDoc::array({1})}, {"fields", FJsonDoc::array({"name"})}, {"format", "csv"}, {"later", "Slow"}}, Admin);
			CHECK_EQ(Begun.Status == 200 ? "" : Begun.Body, "");
			std::string Problem;
			while (Problem.empty())
			{
				const Server::FReply Seen = World.Ask("POST", "/api/models/ir.job/search_read", {{"domain", FJsonDoc::array({FJsonDoc::array({"name", "=", "Slow"})})}, {"fields", FJsonDoc::array({"state", "problem"})}}, Admin);
				CHECK_EQ(Seen.Status, 200);
				const FJsonDoc Job = JsonOf(Seen).at("records").at(0);
				const std::string Told = Job["problem"].is_string() ? Job["problem"].get<std::string>() : "";
				Problem = Job["state"] == "done" ? "it was not stopped" : Told;
				std::this_thread::sleep_for(std::chrono::milliseconds(100));
			}
			CHECK(Has(Problem, "took too long"));
		});
	}
} // namespace

extern const FArea DatabasesServeTests;
constinit const FArea DatabasesServeTests("serve", {}, DatabasesServeTestsEach);
