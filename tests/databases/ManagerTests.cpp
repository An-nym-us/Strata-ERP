// The database manager: who gets to it, and databases made, copied, backed up, brought back and removed.
#include "databases/ManagerWorld.h"
#include "Harness.h"
#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "basics/ChildProcess.h"
#include "basics/Crypto.h"
#include "basics/Secrets.h"
#include "basics/Text.h"
#include "databases/DatabaseManager.h"
#include "databases/DatabaseNames.h"
#include "databases/DatabaseServers.h"
#include "databases/DatabaseWork.h"
#include "databases/DatabasesTurn.h"
#include "databases/DatabasesWorld.h"
#include "databases/FrontDoor.h"
#include "databases/ManagerState.h"
#include "records/FilePlace.h"
#include "records/Files.h"
#include "server/HttpEdge.h"
#include "server/ServerSettings.h"
#include "storage/PostgresConnection.h"
#include "storage/PostgresDatabases.h"
#include "storage/PostgresQuery.h"
#include "storage/PostgresRestoring.h"
#include "storage/Store.h"
#include "worlds/FixedText.h"
#include "worlds/PretendBucket.h"
#include "worlds/TestDatabase.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <libpq-fe.h>
#include <memory>
#include <miniz.h>
#include <mutex>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <array>
#include <atomic>
#include <format>
#include <functional>
#include <future>
#include <map>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <optional>
#include <set>
#include <thread>
#include <tuple>

using namespace Strata;

namespace
{
	// What DROP DATABASE writes before it deletes a database's files, and what stays when PostgreSQL stops in the middle: the
	// database is no longer valid, and can only be removed.
	void MarkHalfRemoved(const std::string& Name)
	{
		Core::FPostgresConnection Super(Program().Postgres);
		Core::FParams Named;
		Named.Push(Name);
		(void)Super.RunPrepared("UPDATE pg_catalog.pg_database SET datconnlimit = -2 WHERE datname = $1 RETURNING 1", Named, "marking a database as half removed");
	}

	// Waits until a DROP DATABASE of `User` has begun and ended, or until `bOver`: it waits five seconds at least for others to go.
	void WaitForOneDrop(const std::string& User, const std::atomic<bool>& bOver)
	{
		Core::FPostgresConnection Watch(Program().Postgres);
		Core::FParams Named;
		Named.Push(User);
		const auto Began = [&]
		{
			const Core::FQueryResult Found = Watch.RunPrepared("SELECT query_start::text FROM pg_catalog.pg_stat_activity WHERE usename = $1 AND state = 'active' AND query LIKE 'DROP DATABASE%'",
			                                                   Named, "watching a removal");
			return PQntuples(Found.get()) == 1 ? std::string(PQgetvalue(Found.get(), 0, 0)) : std::string();
		};
		std::string First;
		for (; First.empty() && !bOver; std::this_thread::sleep_for(std::chrono::milliseconds(10)))
		{
			First = Began();
		}
		while (!bOver && Began() == First)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
	}

	// Runs `Removing` on a thread of its own: what it threw, and whether it is over.
	struct FRemoval
	{
		explicit FRemoval(std::function<void()> InRemoving)
		{
			Thread = std::thread([this, Removing = std::move(InRemoving)]
			{
				try
				{
					Removing();
				}
				catch (const std::exception& Problem)
				{
					Said = Problem.what();
				}
				bOver = true;
			});
		}
		FRemoval(const FRemoval&) = delete;
		FRemoval& operator=(const FRemoval&) = delete;
		FRemoval(FRemoval&&) = delete;
		FRemoval& operator=(FRemoval&&) = delete;
		~FRemoval() = default;
		// What it threw.
		std::string Wait()
		{
			Thread.join();
			return Said;
		}
		std::atomic<bool> bOver = false;

	private:
		std::string Said{};
		std::thread Thread{};
	};

	// The key in the address the manager says it is at.
	std::string KeyTo(const Databases::FDatabaseManager& Manager)
	{
		const std::string Address = Manager.Address();
		return Address.substr(Address.find('=') + 1); // all of it where none is asked for
	}
} // namespace

FOwnUser::FOwnUser(bool bSuperuser) noexcept(false)
{
	Core::FPostgresConnection Connection(Program().Postgres);
	Connection.RunStatement("CREATE ROLE " + Connection.QuotedName(User) + " LOGIN CREATEDB", "making a user");
	if (bSuperuser)
	{
		Connection.RunStatement("ALTER ROLE " + Connection.QuotedName(User) + " SUPERUSER", "making a user a superuser");
	}
	Connection.RunStatement("CREATE ROLE " + Connection.QuotedName(Restoring) + " LOGIN; GRANT " + Connection.QuotedName(Restoring) + " TO " + Connection.QuotedName(User), "making the user backups are brought back as");
}

// However busy the computer is; what cannot be removed is a failure of the test, not the end of the program.
FOwnUser::~FOwnUser()
{
	TakeDown("what the test made in PostgreSQL is still there", [this]
	{
		for (const Core::FKeptDatabase& One : Core::ListDatabases(AsUser()))
		{
			RemoveTestDatabase(One.Name);
		}
		Core::FPostgresConnection Connection(Program().Postgres);
		for (const std::string& One : {Restoring, User})
		{
			Connection.RunStatement("DROP ROLE " + Connection.QuotedName(One), "removing a user");
		}
	});
}

std::string FOwnUser::AsUser(const std::string& Whom) const
{
	std::string Out;
	const std::string& Asking = Whom.empty() ? User : Whom;
	for (const auto& [Name, Value] : PostgresParts())
	{
		const std::string Given = Name == "dbname" ? "postgres" : Value;
		Out += std::format("{}={} ", Name, Name == "user" ? Asking : Given);
	}
	return Out + "sslmode=disable";
}

void FOwnUser::Into(Server::FServerSettings& Options) const
{
	for (const auto& [Name, Value] : PostgresParts())
	{
		if (Name == "host")
		{
			Options.DatabaseHost = Value;
		}
		else if (Name == "port")
		{
			Options.DatabasePort = std::stoi(Value);
		}
		else if (Name == "password")
		{
			Options.DatabasePassword = Value;
		}
	}
	Options.DatabaseUser = User;
	Options.RestoreUser = Restoring;
	Options.RestorePassword = Options.DatabasePassword;
	Options.DatabaseEncryption = "disable"; // said, so that a test can tell whether pg_dump is told
	Options.PostgresPrograms = PostgresFolder();
}

FStrings FOwnUser::AllOfUser() const
{
	FStrings Out;
	for (const Core::FKeptDatabase& One : Core::ListDatabases(AsUser()))
	{
		if (One.Name != Databases::ManagerDatabaseOf(User))
		{
			Out.push_back(One.Name);
		}
	}
	return Out;
}

FManagedWorld::FManagedWorld(bool bSuperuser) noexcept(false)
	: FOwnUser(bSuperuser)
{
	Databases::FServersSetup Setup;
	Setup.Program = StrataProgram();
	Setup.PatienceSeconds = 600; // however busy the computer is
	Setup.Words = [this](const std::string& Name)
	{ return WordsFor("serve", Name, Own.Path, User); };
	Into(Work.Options);
	Work.Options.DataFolder = Core::Utf8Of(Own.Path);
	Work.Options.DatabaseFilter = Before + "%d";
	Work.Options.MasterPassword = Core::Crypto::HashPassword(Master);
	Work.Program = StrataProgram();
	Work.RemovalPatience = std::chrono::minutes(10); // however busy the computer is
	Work.TurnLease = std::chrono::hours(1);          // a test that wants it lapsed moves the clock
	Work.WriteDown = [this](const std::string& Line)
	{ const std::scoped_lock<std::mutex> Lock(Writing); Written.push_back(Line); };
	Work.Words = [this](const std::string& Name)
	{ return WordsFor("prepare-database", Name, Own.Path, User); };
	Servers = std::make_shared<Databases::FDatabaseServers>(Setup, [this]
	{ return Names(); });
	Manager = std::make_shared<Databases::FDatabaseManager>(Work, Servers);
	Door.AnswerWith(Databases::AnswersOfDatabases(Work.Options.DatabaseFilter, Servers, Manager));
	std::string ErrorText;
	CHECK(Door.Start("127.0.0.1", 0, ErrorText));
	Key = {{"Cookie", "strata_manager=" + KeyTo(*Manager)}};
	EnterManager();
}

void FManagedWorld::EnterManager()
{
	Pass = Key;
	Pass.emplace_back("Authorization", "Bearer " + Ask("localhost", "POST", "/api/databases/enter", {{"password", Master}})["pass"].get<std::string>());
}

bool FManagedWorld::WroteDown(const std::string& Happened) const
{
	const std::scoped_lock<std::mutex> Lock(Writing);
	return std::ranges::any_of(Written, [&](const std::string& Line)
	{ return Line.starts_with("database manager, 20") && Has(Line, " UTC, from 127.0.0.1: " + Happened); });
}

FManagedWorld::~FManagedWorld()
{
	TakeDown("ending the front door", [this]
	{
		Door.Stop();
		bNoneWanted = true;
		Servers->Refresh();
	});
}

FStrings FManagedWorld::Names() const
{
	FStrings Out;
	for (const Core::FKeptDatabase& One : bNoneWanted ? std::vector<Core::FKeptDatabase>() : Core::ListDatabases(AsUser()))
	{
		if (!One.bHalfRemoved && Databases::WhyNoName(One.Name).empty()) // as the program's front door finds them
		{
			Out.push_back(One.Name);
		}
	}
	return Out;
}

Server::FReply FManagedWorld::Send(const std::string& Host, const std::string& Method, const std::string& Path, const std::string& Body, Server::FHeaders Who, const std::string& Kind) const
{
	Who.emplace_back("Host", Host + ":" + std::to_string(Door.Port()));
	return Server::Request("127.0.0.1", Door.Port(), Method, Path, Body, Who, Kind);
}

namespace
{
	// What came back, as JSON. No answer at all is said with the request and how long it waited (390: once a request read only
	// httplib's "Failed to read connection", and which one, after how long, was never known).
	FJsonDoc AnswerOf(const std::string& Method, const std::string& Path, const std::function<Server::FReply()>& Asking)
	{
		const auto Began = std::chrono::steady_clock::now();
		const Server::FReply Reply = Asking();
		if (Reply.Status == 0)
		{
			const auto Waited = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - Began).count();
			throw std::runtime_error(Method + " " + Path + " got no answer after " + std::to_string(Waited) + " ms: " + Reply.Body);
		}
		return JsonOf(Reply);
	}
} // namespace

FJsonDoc FManagedWorld::Ask(const std::string& Host, const std::string& Method, const std::string& Path, const FJsonDoc& Body) const
{
	return AnswerOf(Method, Path, [&]
	{ return Send(Host, Method, Path, Body.is_null() ? "" : Body.dump(), Pass); });
}

FJsonDoc FManagedWorld::Do(const std::string& What, FJsonDoc Body) const
{
	Body["master"] = Master;
	Server::FReply Begun;
	FJsonDoc Said = AnswerOf("POST", "/api/databases/" + What, [&]
	{ return Begun = Send("localhost", "POST", "/api/databases/" + What, Body.dump(), Pass); });
	if (Begun.Status != 202)
	{
		return Said;
	}
	for (;;)
	{
		const FJsonDoc Now = Ask("localhost", "GET", "/api/databases")["work"];
		if (!Now["going"])
		{
			Said = Now;
			return Said;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
	}
}

Server::FReply FManagedWorld::Fetch(const std::string& Word) const
{
	const std::string Given = Word.empty() ? Ask("localhost", "POST", "/api/databases/word", FJsonDoc::object()).at("word").get<std::string>() : Word;
	return Send("localhost", "POST", Server::BackupFetchPath, "word=" + Given, Key, "application/x-www-form-urlencoded");
}

Server::FHeaders FManagedWorld::Enter(const std::string& Company, const std::string& Login, const std::string& Password) const
{
	const Server::FReply In = Send(Company + ".localhost", "POST", "/api/session/login", FJsonDoc{{"login", Login}, {"password", Password}}.dump(), {});
	CHECK_EQ(In.Status, 200);
	return {{"Cookie", "session_id=" + CookieSet(In, "session_id")}};
}

namespace
{
	// Of this process, and of the programs it starts from then on. Empty: none.
	void SetVariable(const char* Name, const char* Value) noexcept
	{
#ifdef _WIN32
		_putenv_s(Name, Value);
#else
		*Value ? setenv(Name, Value, 1) : unsetenv(Name);
#endif
	}

	constexpr FFixedText Place(Server::DatabasesPath);
	Server::FHeaders FromHere()
	{
		return {{Server::RemoteAddress, "127.0.0.1"}, {Server::HostName, "localhost"}, {Server::PassedOn, ""}};
	}

	// A manager that nothing is behind: what it lets in is all that is asked of it. On PostgreSQL it has a user of its own; in
	// memory only what asks nothing of PostgreSQL is tried.
	struct FGate
	{
		std::optional<FOwnUser> Owner{};
		FOwnFolder Own{"gate"};
		Server::FServerSettings Options{};
		std::shared_ptr<Databases::FDatabaseServers> Servers = std::make_shared<Databases::FDatabaseServers>(Databases::FServersSetup{}, []() noexcept
		{ return FStrings(); });

		std::function<void(const std::string&)> WriteDown{}; // in place of the log

		explicit FGate(const std::string& InMaster = Master) noexcept(false)
		{
			if (OnPostgres())
			{
				Owner.emplace();
				Owner->Into(Options);
			}
			Options.DatabaseFilter = "%d";
			Options.DataFolder = Core::Utf8Of(Own.Path);
			Options.File = Core::Utf8Of(Own.Path / "strata.conf");
			WriteText(Own.Path / "strata.conf", "[options]\n");
			Options.MasterPassword = InMaster.empty() ? "" : Core::Crypto::HashPassword(InMaster);
		}
		FGate(const FGate&) = delete;
		FGate& operator=(const FGate&) = delete;
		FGate(FGate&&) = delete;
		FGate& operator=(FGate&&) = delete;
		~FGate() = default;
		// Another of these is another server. `WaitOut`: in place of waiting before a guess is looked at.
		std::unique_ptr<Databases::FDatabaseManager> Manager(const std::function<void(std::chrono::milliseconds)>& WaitOut = {}) const
		{
			Databases::FWorkSetup Setup{.Options = Options, .Program = {}, .Words = {}, .Share = 0}; // a test's few bytes come in on a nearly full disk too
			if (WaitOut)
			{
				Setup.WaitOut = WaitOut;
			}
			if (WriteDown)
			{
				Setup.WriteDown = WriteDown;
			}
			return std::make_unique<Databases::FDatabaseManager>(std::move(Setup), Servers);
		}
		// How many files of uploads and backups are kept.
		[[nodiscard]] int64_t Kept() const
		{
			const FileSystem::path Folder = Own.Path / "passing" / "kept";
			return FileSystem::exists(Folder) ? NumberAs<int64_t>(std::ranges::count_if(FileSystem::recursive_directory_iterator(Folder), [](const FileSystem::directory_entry& One)
			{ return One.is_regular_file(); }))
			                                  : 0;
		}
	};

	// Asks until `Came` says yes, without hurry, for `Most` at the most: whether it did.
	bool WaitFor(std::chrono::minutes Most, const std::function<bool()>& Came)
	{
		for (const auto Until = std::chrono::steady_clock::now() + Most; !Came(); std::this_thread::sleep_for(std::chrono::milliseconds(100)))
		{
			if (std::chrono::steady_clock::now() > Until)
			{
				return false;
			}
		}
		return true;
	}

	// Whether what another thread is to do gets done before so many minutes are over.
	template <typename TFuture>
	bool IsDoneWithin(std::chrono::minutes Most, const TFuture& Done)
	{
		return WaitFor(Most, [&]
		{ return Done.wait_for(std::chrono::seconds(0)) == std::future_status::ready; });
	}

	// Whether the manager keeps what it knows in PostgreSQL here: else the test is skipped.
	bool KeepsInPostgres()
	{
		if (!OnPostgres())
		{
			Skip("the database manager keeps what it knows in PostgreSQL");
		}
		return OnPostgres();
	}

	Server::FReply EnterWith(Databases::FDatabaseManager& Manager, const std::string& Password)
	{
		return Manager.Answer("POST", Place + "/enter", FJsonDoc{{"password", Password}}.dump(), FromHere());
	}
	Server::FHeaders WithPass(const std::string& Pass)
	{
		Server::FHeaders Out = FromHere();
		Out.emplace_back("Authorization", "Bearer " + Pass);
		return Out;
	}
	Server::FHeaders PassOf(Databases::FDatabaseManager& Manager)
	{
		return WithPass(JsonOf(EnterWith(Manager, Master)).at("pass"));
	}

	void GateTests()
	{
		Run("database manager: only this computer knows of it, and only with its key, unless the settings let others; it can be switched off", []
		{
			FGate Gate;
			const auto From = [&](const char* Address, const char* Name, const char* Passed = "", bool bKey = true)
			{
				const auto Manager = Gate.Manager();
				return Manager->IsFor({{Server::RemoteAddress, Address}, {Server::HostName, Name}, {Server::PassedOn, Passed}, {"Cookie", bKey ? "strata_manager=" + KeyTo(*Manager) : ""}});
			};
			for (const char* Address : {"127.0.0.1", "127.0.0.2", "::1", "::ffff:127.0.0.1"})
			{
				CHECK(From(Address, "localhost") && From(Address, "acme.localhost") && From(Address, "127.0.0.1") && From(Address, "::1"));
			}
			for (const char* Address : {"", "10.0.0.7", "127x", "::ffff:10.0.0.1"})
			{
				CHECK(!From(Address, "localhost"));
			}
			CHECK(!From("127.0.0.1", "erp.example.com") && !From("127.0.0.1", "evil-localhost") && !From("127.0.0.1", "") && !From("127.0.0.1", "localhost", "1"));
			// What a stranger behind a tunnel on this computer that adds no header looks like (462).
			CHECK(!From("127.0.0.1", "localhost", "", false));
			const auto One = Gate.Manager();
			const auto Next = Gate.Manager();
			CHECK(KeyTo(*One).size() == 32 && KeyTo(*One) != KeyTo(*Next)); // another for each start
			CHECK(!One->IsFor({{Server::RemoteAddress, "127.0.0.1"}, {Server::HostName, "localhost"}, {"Cookie", "strata_manager=" + KeyTo(*Next)}}));
			Gate.Options.bManagerEverywhere = true;
			CHECK(From("10.0.0.7", "erp.example.com", "1", false) && !From("", "erp.example.com"));
			Gate.Options.bDatabaseManager = false;
			CHECK(!From("10.0.0.7", "erp.example.com") && !From("127.0.0.1", "localhost"));
		});
		Run("database manager: whoever opens its address on this computer is given its key where no script reads it, and led on without it (1052)", []
		{
			FGate Gate;
			const auto Manager = Gate.Manager();
			const auto Open = [&](const std::string& Path, const std::string& Query, const char* Name = "localhost", const char* Encrypted = "")
			{ return Manager->LetIn(Path, {{Server::RemoteAddress, "127.0.0.1"}, {Server::HostName, Name}, {Server::QueryString, Query}, {Server::EncryptedConnection, Encrypted}}); };
			const std::string Key = KeyTo(*Manager);
			const Server::FReply Opened = MustBeThere(Open("/databases", "key=" + Key));
			CHECK(Opened.Status == 303 && Opened.Body.empty());
			CHECK_EQ(Opened.Header("Location"), "/web#/databases");
			CHECK_EQ(Opened.Header("Set-Cookie"), "strata_manager=" + Key + "; Path=/; HttpOnly; SameSite=Strict");
			CHECK_EQ(Opened.Header("Cache-Control"), "no-store");
			CHECK_EQ(MustBeThere(Open("/databases", "key=" + Key, "localhost", "1")).Header("Set-Cookie"), "__Host-strata_manager=" + Key + "; Path=/; HttpOnly; SameSite=Strict; Secure");
			for (const std::string& Wrong : FStrings{"", Key, "key=", "key=" + Key.substr(1), "key=" + Key + "&x=1", "Key=" + Key, "x=1&key=" + Key})
			{
				CHECK(!Open("/databases", Wrong));
			}
			CHECK(!Open("/", "key=" + Key) && !Open("/databases/", "key=" + Key) && !Open("/databases", "key=" + Key, "erp.example.com"));
			Gate.Options.bManagerEverywhere = true;
			const auto Everybodys = Gate.Manager();
			CHECK_EQ(Everybodys->Address(), "/web#/databases");
			CHECK(!Everybodys->LetIn("/databases", {{Server::RemoteAddress, "10.0.0.7"}, {Server::HostName, "erp.example.com"}, {Server::QueryString, "key=guessed"}}));
		});
		Run("database manager: a public demo has none, for nobody and on no path, whatever else the settings say", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			FGate Gate;
			FStrings Paths = {"", "/", "/enter", "/upload", "/upload/x/0", "/word", "/stop", "/fetch", "/added-later"};
			for (const char* const One : Databases::ManagerChanges)
			{
				Paths.push_back("/" + std::string(One));
			}
			const auto Answers = [&]
			{
				const std::shared_ptr<Databases::FDatabaseManager> Manager = Gate.Manager();
				const auto Door = Databases::AnswersOfDatabases("%d", Gate.Servers, Manager);
				Server::FHeaders Holder = PassOf(*Manager);
				Holder.emplace_back("Cookie", "strata_manager=" + KeyTo(*Manager));
				int Answered = 0;
				for (const std::string& Path : Paths)
				{
					for (const char* Method : {"GET", "POST"})
					{
						const Server::FReply Got = Door->Answer(Method, Place + Path, FJsonDoc{{"password", Master}, {"master", Master}}.dump(), Holder);
						Answered += Got.Status == 404 && Got.Body == Door->Answer(Method, "/api/anything", "", {}).Body ? 0 : 1;
					}
					Answered += Door->IsKnown(Place + Path, Holder) ? 1 : 0;
				}
				return Answered;
			};
			CHECK(Answers() > 0);
			Gate.Options.bPublicDemo = true;
			CHECK_EQ(Answers(), 0);
			Gate.Options.bManagerEverywhere = true;
			CHECK_EQ(Answers(), 0);
		});
		Run("database manager: without a pass nothing is said, and with one the master password is still asked for every change", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			const FGate Gate;
			const auto Manager = Gate.Manager();
			for (const char* Get : {"", "/", "/create", "/anything", "/enter"})
			{
				CHECK_EQ(Manager->Answer("GET", Place + Get, "", FromHere()).Status, 401);
			}
			for (const char* Post : {"", "/create", "/duplicate", "/backup", "/restore", "/remove", "/password", "/word", "/upload", "/upload/x/0", "/anything"})
			{
				const Server::FReply Got = Manager->Answer("POST", Place + Post, FJsonDoc{{"master", Master}}.dump(), FromHere());
				CHECK(Got.Status == 401 && Has(Got.Body, "MasterPasswordRequired"));
			}
			CHECK(!Manager->IsKnown(FromHere()) && !Manager->IsKnown(WithPass("")) && !Manager->IsKnown(WithPass("guess")));
			for (const std::string& Guess : {std::string("guess"), std::string("word=guess"), "word=" + Core::Crypto::NewToken(), Core::Crypto::NewToken()})
			{
				CHECK_EQ(Manager->Answer("POST", Server::BackupFetchPath, Guess, FromHere()).Status, 404);
			}
			CHECK_EQ(Manager->Answer("POST", Place + "/enter", "{}", FromHere()).Status, 400);
			const Server::FHeaders Who = PassOf(*Manager);
			CHECK(Manager->IsKnown(Who));
			for (const char* Post : {"/create", "/duplicate", "/backup", "/restore", "/remove", "/password"})
			{
				CHECK(Has(Manager->Answer("POST", Place + Post, "{}", Who).Body, "master"));
			}
			CHECK_EQ(Manager->Answer("POST", Place + "/anything", "{}", Who).Status, 404);
			CHECK(Has(EnterWith(*Manager, "wrong").Body, "WrongMasterPassword"));
			CHECK(Has(Manager->Answer("POST", Place + "/remove", R"({"master": "wrong"})", Who).Body, "WrongMasterPassword"));
		});
		Run("database manager: a guess is counted for every server before it is looked at: each wrong one doubles the next wait, to half a minute, and a quarter of an hour forgets them (634)", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			const FGate Gate;
			Databases::FManagerState One(Gate.Options);
			Databases::FManagerState There(Gate.Options);
			// What is kept of an asker: in seconds, when the last guess came and when it may be looked at.
			const auto Kept = [&](const std::string& Who, const char* What)
			{
				Core::FParams Of;
				Of.Push(Who);
				Of.Push(What);
				const Core::FQueryResult Found = One.Connect()->RunPrepared("SELECT CASE $2 WHEN 'failures' THEN failures ELSE extract(epoch FROM CASE $2 WHEN 'came' THEN came ELSE starts END) END::float8 FROM strata_manager.guesses WHERE who = $1", Of, "reading a count");
				return PQntuples(Found.get()) ? std::stod(PQgetvalue(Found.get(), 0, 0)) : -1.0;
			};
			CHECK_EQ(One.CountGuess("one", false).count(), 0);
			double Starts = Kept("one", "starts");
			for (const int Wait : {1, 2, 4, 8, 16}) // one behind the other, whichever server is asked
			{
				CHECK((Wait % 3 != 0 ? One : There).CountGuess("one", false) <= std::chrono::seconds(2 * Wait));
				const double Next = Kept("one", "starts");
				CHECK(Next > Starts + Wait - 0.01);
				Starts = Next;
			}
			CHECK(IsSame(Kept("one", "failures"), 6) && IsSame(Kept("strangers", "failures"), -1));
			for (int Guess = 0; Guess < 10; ++Guess)
			{ // half a minute after the one before, and a minute from now at the most
				CHECK(One.CountGuess("one", false) <= std::chrono::minutes(1));
				const double Next = Kept("one", "starts");
				CHECK(Next > std::min(Starts + 30, Kept("one", "came") + 60) - 0.01);
				Starts = Next;
			}
			CHECK_EQ(One.CountGuess("another", false).count(), 0); // whose own guesses do not matter to anybody else
			// Strangers wait for each other's too, but never one behind the other.
			for (int Guess = 0; Guess < 12; ++Guess)
			{
				const double Before = Kept("strangers", "came");
				const std::chrono::milliseconds Wait = There.CountGuess("network " + std::to_string(Guess), true);
				CHECK(Wait <= std::chrono::seconds(30) && (Guess || Wait.count() == 0));
				CHECK(Guess < 7 || Kept("strangers", "starts") > Before + 29.9);
			}
			CHECK(IsSame(Kept("strangers", "failures"), 12) && IsSame(Kept("network 3", "failures"), 1));
			// A right one forgets the asker's own, and of the strangers' that one alone.
			One.TakeBackGuess("network 3", true);
			One.TakeBackGuess("one", false);
			CHECK(IsSame(Kept("strangers", "failures"), 11) && IsSame(Kept("network 3", "failures"), -1) && IsSame(Kept("network 4", "failures"), 1) && IsSame(Kept("one", "failures"), -1));
			// None is left for longer than a quarter of an hour.
			(void)One.CountGuess("one", false);
			One.MoveClockForTests(std::chrono::minutes(10));
			(void)One.CountGuess("another", false);
			CHECK(IsSame(Kept("one", "failures"), 1) && IsSame(Kept("another", "failures"), 2));
			One.MoveClockForTests(std::chrono::minutes(16));
			CHECK_EQ(One.CountGuess("another", true).count(), 0);
			CHECK(IsSame(Kept("one", "failures"), -1) && IsSame(Kept("another", "failures"), 1) && IsSame(Kept("strangers", "failures"), 1));
			One.TakeBackGuess("another", true); // a count of none is as if there were no guess
			CHECK(IsSame(Kept("strangers", "failures"), 0) && One.CountGuess("another", true).count() == 0);
		});
		Run("database manager: strangers' wrong guesses do not make whoever holds a pass wait, nor a browser that entered before, until the master password is changed (D, 634)", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			const FGate Gate;
			std::vector<int64_t> Waits; // that the server was to wait, in milliseconds
			const auto Note = [&](std::chrono::milliseconds Long)
			{ Waits.push_back(Long.count()); };
			const auto Manager = Gate.Manager(Note);
			const auto Other = Gate.Manager(Note);
			const auto Enter = [&](Databases::FDatabaseManager& At, const std::string& Password, const std::string& Address, const std::string& Cookie = "")
			{ return At.Answer("POST", Place + "/enter", FJsonDoc{{"password", Password}}.dump(), {{Server::RemoteAddress, Address}, {Server::HostName, "localhost"}, {"cookie", Cookie}}); };
			const Server::FReply Entered = Enter(*Manager, Master, "10.0.0.1");
			CHECK(Entered.Status == 200 && Waits == std::vector<int64_t>{0});
			const std::string Set = Entered.Header("Set-Cookie");
			const std::string Browser = Set.substr(0, Set.find(';'));
			CHECK(Browser.starts_with("strata_manager_device=") && Has(Set, "; Path=/api/databases;") && Has(Set, "; HttpOnly; SameSite=Strict"));
			const std::string Pass = JsonOf(Entered).at("pass");
			for (int One = 0; One < 12; ++One) // from as many networks, to one server and the other
			{
				CHECK_EQ(Enter(One % 2 != 0 ? *Manager : *Other, "wrong", "10.0.1." + std::to_string(One)).Status, 403);
			}
			const auto Waited = [&](const Server::FReply& Reply, int Status)
			{
				CHECK_EQ(Reply.Status, Status);
				return Waits.back();
			};
			Databases::FManagerState State(Gate.Options);
			const auto Sum = [&](Core::FSqlView What)
			{ return std::stoi(PQgetvalue(State.Connect()->RunPrepared("SELECT " + What + " FROM strata_manager.guesses", Core::FParams(), "counting guesses").get(), 0, 0)); };
			const auto Strangers = [&]
			{ return Sum("coalesce(sum(failures) FILTER (WHERE who = 'strangers'), 0)"); };
			const auto Slowed = [&] // how many askers of their own have more than a few wrong ones
			{ return Sum("count(*) FILTER (WHERE who <> 'strangers' AND failures >= 8)"); };
			CHECK(Waited(Enter(*Other, "wrong", "10.0.2.1"), 403) <= 30'000 && Strangers() == 13);
			CHECK_EQ(Waited(Enter(*Other, Master, "10.0.2.1", Browser), 200), 0);
			CHECK_EQ(Waited(Other->Answer("POST", Place + "/remove", FJsonDoc{{"master", Master}, {"database", "none"}, {"name", "none"}}.dump(), WithPass(Pass)), 404), 0);
			// Its own wrong ones it waits for; the right one after them ends that.
			for (int One = 0; One < 8; ++One)
			{
				CHECK_EQ(Enter(*Other, "wrong", "10.0.2.1", Browser).Status, 403);
			}
			CHECK_EQ(Slowed(), 1);
			CHECK_EQ(Enter(*Manager, Master, "10.0.2.9", Browser).Status, 200);
			CHECK(Slowed() == 0 && Strangers() == 13);
			CHECK_EQ(Waited(Enter(*Manager, Master, "10.0.2.9", Browser), 200), 0);
			// Another word than the one given is a stranger's: one changed, one cut short, one whose time was made longer.
			const size_t Until = Browser.find('.') + 1;
			for (const std::string& Made : {Browser.substr(0, Browser.size() - 1) + (Browser.back() == '0' ? "1" : "0"), Browser.substr(0, Browser.rfind('.')), Browser.substr(0, Until) + "9" + Browser.substr(Until), std::string("strata_manager_device=..")})
			{
				const int Before = Strangers();
				CHECK_EQ(Enter(*Manager, "wrong", "10.0.3.1", Made).Status, 403);
				CHECK_EQ(Strangers(), Before + 1);
			}
			CHECK_EQ(Manager->Answer("POST", Place + "/password", FJsonDoc{{"master", Master}, {"password", "another one, and long"}}.dump(), WithPass(Pass)).Status, 200);
			const int Before = Strangers();
			CHECK_EQ(Enter(*Manager, "wrong", "10.0.4.1", Browser).Status, 403);
			CHECK_EQ(Strangers(), Before + 1);
		});
		Run("database manager: strangers who fill every place to guess in keep out nobody who holds a pass or entered before, and whoever has no place is not counted (D)", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			const FGate Gate;
			std::atomic<int> Held = 0;
			std::atomic<bool> bHolds = false;
			std::promise<void> Go;
			const std::shared_future<void> Gone = Go.get_future().share();
			const auto Manager = Gate.Manager([&](std::chrono::milliseconds)
			{
				if (bHolds)
				{
					++Held;
					std::ignore = IsDoneWithin(std::chrono::minutes(30), Gone);
				}
			});
			const Server::FReply Entered = EnterWith(*Manager, Master);
			const std::string Browser = Entered.Header("Set-Cookie").substr(0, Entered.Header("Set-Cookie").find(';'));
			const Server::FHeaders Owner = WithPass(JsonOf(Entered).at("pass"));
			const auto Guess = [&](const std::string& Address)
			{ return Manager->Answer("POST", Place + "/enter", R"({"password": "wrong"})", {{Server::RemoteAddress, Address}, {Server::HostName, "localhost"}}).Status; };
			Databases::FManagerState State(Gate.Options);
			const auto Counted = [&]
			{ return std::string(PQgetvalue(State.Connect()->RunPrepared("SELECT coalesce(sum(failures), 0) FROM strata_manager.guesses WHERE who = 'strangers'", Core::FParams(), "counting guesses").get(), 0, 0)); };
			bHolds = true;
			std::vector<std::future<int>> Waiting;
			const auto Fill = [&](const std::string& Address)
			{
				Waiting.push_back(std::async(std::launch::async, Guess, Address));
				const int Wanted = NumberAs<int>(Waiting.size());
				CHECK(WaitFor(std::chrono::minutes(10), [&]() noexcept
				{ return Held == Wanted; }));
			};
			Fill("10.1.0.1");
			Fill("10.1.0.1");
			CHECK_EQ(Guess("10.1.0.1"), 429); // two for one network at the most
			Fill("10.1.0.2");
			Fill("10.1.0.3");
			CHECK(Guess("10.1.0.4") == 429 && Counted() == "4");
			bHolds = false;
			CHECK_EQ(Manager->Answer("POST", Place + "/remove", FJsonDoc{{"master", Master}, {"database", "none"}, {"name", "none"}}.dump(), Owner).Status, 404);
			CHECK_EQ(Manager->Answer("POST", Place + "/enter", FJsonDoc{{"password", Master}}.dump(), {{Server::RemoteAddress, "10.1.0.1"}, {Server::HostName, "localhost"}, {"cookie", Browser}}).Status, 200);
			Go.set_value();
			for (std::future<int>& One : Waiting)
			{
				CHECK_EQ(One.get(), 403);
			}
			CHECK_EQ(Guess("10.1.0.4"), 403); // the places are free again
		});
		Run("database manager: what changes something is asked with POST only, and so is a backup fetched", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			const FGate Gate;
			const auto Manager = Gate.Manager();
			const Server::FHeaders Who = PassOf(*Manager);
			for (const char* Get : {"/create", "/duplicate", "/backup", "/restore", "/remove", "/password", "/upload", "/upload/x/0", "/enter", "/word", "/stop", "/fetch", "/anything"})
			{
				CHECK(Has(Manager->Answer("GET", Place + Get, "", Who).Body, "nothing here"));
			}
			CHECK(Has(Manager->Answer("POST", Place, "{}", Who).Body, "nothing here"));
			CHECK(Has(Manager->Answer("POST", Place + "/backup/guess", "{}", Who).Body, "nothing here"));
		});
		Run("database manager: a pass lasts an hour after it was last used, on whichever server it was used", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			const FGate Gate;
			const auto Manager = Gate.Manager();
			const auto Other = Gate.Manager();
			const Server::FHeaders Who = PassOf(*Manager);
			CHECK(Other->IsKnown(Who));
			Manager->MoveClockForTests(std::chrono::minutes(45));
			Other->MoveClockForTests(std::chrono::minutes(45));
			CHECK(Other->IsKnown(Who)); // and so it lasts an hour from now, on both
			Manager->MoveClockForTests(std::chrono::minutes(45));
			CHECK(Manager->IsKnown(Who));
			Other->MoveClockForTests(std::chrono::minutes(45 + 61));
			CHECK(!Other->IsKnown(Who));
			CHECK(Has(Other->Answer("POST", Place + "/upload", R"({"size": 1})", Who).Body, "MasterPasswordRequired"));
			Manager->MoveClockForTests(std::chrono::minutes(61));
			CHECK(!Manager->IsKnown(Who));
		});
		Run("database manager: no more than a hundred passes are kept, and a new one ends the one used longest ago", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			const FGate Gate;
			Databases::FManagerState State(Gate.Options);
			for (int Number = 0; Number <= Databases::MostPasses; ++Number)
			{
				State.KeepPass("pass " + std::to_string(Number), "under");
			}
			CHECK(!State.UsePass("pass 0", "under") && State.UsePass("pass 1", "under") && State.UsePass("pass " + std::to_string(Databases::MostPasses), "under"));
			CHECK_EQ(PQntuples(State.Connect()->RunPrepared("SELECT 1 FROM strata_manager.pass", Core::FParams(), "counting the passes").get()), Databases::MostPasses);
		});
		Run("database manager: the list asks the size of each database it shows, and of none gone meanwhile", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			const FOwnUser Owner;
			std::vector<Core::FKeptDatabase> None;
			Core::AddSizes(Owner.AsUser(), None);
			CHECK(None.empty());
			for (const char* const Name : {"large", "small"})
			{
				Core::MakeDatabase(Owner.AsUser(), Owner.Before + Name);
			}
			Core::FPostgresConnection(Program().Postgres + " dbname=" + Owner.Before + "large").RunStatement("CREATE TABLE public.filler AS SELECT pg_catalog.repeat('x', 1000) AS text FROM pg_catalog.generate_series(1, 5000)", "filling a database");
			std::vector<Core::FKeptDatabase> Some = Core::ListDatabases(Owner.AsUser());
			std::erase_if(Some, [&](const Core::FKeptDatabase& One) noexcept
			{ return !One.Name.starts_with(Owner.Before); });                        // the manager's own, when another test made it
			CHECK(Some.size() == 2 && Some.at(0).Size == 0 && Some.at(1).Size == 0); // not asked yet
			Some.push_back({.Name = "gone meanwhile", .Number = 0});
			Core::AddSizes(Owner.AsUser(), Some);
			CHECK_EQ(Some.at(0).Name, Owner.Before + "large");
			CHECK(Some.at(0).Size > Some.at(1).Size + 4'000'000 && Some.at(1).Size > 1'000'000 && Some.at(2).Size == 0);
		});
		Run("database manager: a server keeps a few connections to the manager's database for its next requests, and no more", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			const FGate Gate;
			Databases::FManagerState State(Gate.Options);
			Core::FParams Database;
			Database.Push(Databases::ManagerDatabaseOf(Gate.Owner->User));
			const auto Connected = [&] // the processes of PostgreSQL's that serve them
			{ return std::string(PQgetvalue(Core::FPostgresConnection(Program().Postgres).RunPrepared("SELECT coalesce(string_agg(pid::text, ',' ORDER BY pid), '') FROM pg_catalog.pg_stat_activity WHERE datname = $1 AND backend_type = 'client backend'", Database, "listing connections").get(), 0, 0)); };
			State.KeepPass("first", "under");
			const std::string One = Connected();
			for (int Number = 0; Number < 20; ++Number)
			{
				State.KeepPass("pass " + std::to_string(Number), "under");
			}
			CHECK(!One.empty() && !Has(One, ",") && Connected() == One); // one did all of it, and waits for what comes next
			{
				std::vector<Databases::FManagerState::FConnection> AtOnce;
				AtOnce.reserve(Databases::MostKeptConnections + 2);
				for (size_t Number = 0; Number < Databases::MostKeptConnections + 2; ++Number)
				{
					AtOnce.push_back(State.Connect());
				}
			}
			const auto Count = [&]
			{ return Connected().empty() ? 0 : std::ranges::count(Connected(), ',') + 1; };
			for (const auto Until = std::chrono::steady_clock::now() + std::chrono::minutes(10); Count() > NumberAs<int64_t>(Databases::MostKeptConnections) && std::chrono::steady_clock::now() < Until;)
			{ // those let go of end a moment later
				std::this_thread::sleep_for(std::chrono::milliseconds(100));
			}
			CHECK_EQ(Count(), static_cast<int64_t>(Databases::MostKeptConnections));
		});
		Run("database manager: a backup sent is kept six hours after its last piece, whichever server took it, and outlives the server", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			const FGate Gate;
			auto Manager = Gate.Manager();
			const auto Other = Gate.Manager();
			const auto Post = [&](Databases::FDatabaseManager& At, const std::string& Path, const std::string& Body)
			{ return At.Answer("POST", Place + Path, Body, PassOf(At)); };
			const std::string Upload = JsonOf(Post(*Manager, "/upload", R"({"size": 10})")).at("id");
			const std::string Empty = JsonOf(Post(*Manager, "/upload", R"({"size": 10})")).at("id"); // begun, and nothing sent
			CHECK_EQ(Post(*Manager, "/upload/" + Upload + "/0", "012").Status, 200);
			CHECK_EQ(Post(*Other, "/upload/" + Upload + "/1", "12").Status, 409); // it fits, but is not where the last one ended
			for (Databases::FDatabaseManager& Clock : {std::ref(*Manager), std::ref(*Other)})
			{
				Clock.MoveClockForTests(std::chrono::hours(5));
			}
			CHECK_EQ(Post(*Manager, "/upload/" + Upload + "/3", "345").Status, 200); // the other's refusal holds nothing
			Manager.reset();                                                         // the server that began it stops: the other goes on
			Other->MoveClockForTests(std::chrono::hours(5));
			CHECK_EQ(Post(*Other, "/upload/" + Upload + "/6", "6").Status, 200);
			CHECK_EQ(Gate.Kept(), 1);
			Other->MoveClockForTests(std::chrono::minutes((6 * 60) + 1));
			CHECK(Has(Post(*Other, "/upload/" + Upload + "/7", "7").Body, "not being sent any more"));
			CHECK(Has(Post(*Other, "/upload/" + Empty + "/0", "0").Body, "not being sent any more"));
			CHECK_EQ(Gate.Kept(), 0);
			CHECK_EQ(PQntuples(Databases::FManagerState(Gate.Options).Connect()->RunPrepared("SELECT 1 FROM strata_manager.upload", Core::FParams(), "counting the uploads").get()), 0);
		});
		Run("database manager: a file kept here whose note another server took away goes after a week, and one that is noted stays (453)", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			const FGate Gate;
			const auto Manager = Gate.Manager();
			const auto Send = [&]
			{
				const std::string Id = JsonOf(Manager->Answer("POST", Place + "/upload", R"({"size": 10})", PassOf(*Manager))).at("id");
				CHECK_EQ(Manager->Answer("POST", Place + "/upload/" + Id + "/0", "012", PassOf(*Manager)).Status, 200);
			};
			const auto Note = [&](Core::FSqlView Statement)
			{ std::ignore = Databases::FManagerState(Gate.Options).Connect()->RunPrepared(Statement, Core::FParams(), "changing the notes as another server does"); };
			Send();
			Send();
			CHECK_EQ(Gate.Kept(), 2);
			Note("DELETE FROM strata_manager.upload WHERE file = (SELECT file FROM strata_manager.upload LIMIT 1)");
			Note("UPDATE strata_manager.upload SET until = until + interval '30 days'");
			Manager->MoveClockForTests(std::chrono::hours((24 * 7) - 1));
			CHECK_EQ(Manager->Answer("GET", Place, "", PassOf(*Manager)).Status, 200);
			CHECK_EQ(Gate.Kept(), 2);
			Manager->MoveClockForTests(std::chrono::hours(2));
			CHECK_EQ(Manager->Answer("GET", Place, "", PassOf(*Manager)).Status, 200);
			CHECK_EQ(Gate.Kept(), 1);
		});
		Run("database manager: no more than sixteen backups are sent at once", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			const FGate Gate;
			const auto Manager = Gate.Manager();
			const Server::FHeaders Who = PassOf(*Manager);
			for (int Number = 0; Number < Databases::MostUploads; ++Number)
			{
				CHECK_EQ(Manager->Answer("POST", Place + "/upload", R"({"size": 10})", Who).Status, 200);
			}
			CHECK_EQ(Manager->Answer("POST", Place + "/upload", R"({"size": 10})", Who).Status, 429);
			Manager->MoveClockForTests(std::chrono::minutes((6 * 60) + 1));
			const Server::FHeaders Again = PassOf(*Manager);
			CHECK_EQ(Manager->Answer("POST", Place + "/upload", R"({"size": 10})", Again).Status, 200);
		});
		Run("database manager: with a bucket, a backup being sent is kept there, where every server finds it, and goes from there in time (389)", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			FGate Gate;
			const Pretend::FBucketHouse House;
			Gate.Options.Bucket = House.Place();
			const auto Manager = Gate.Manager();
			const auto Other = Gate.Manager();
			const auto Post = [&](Databases::FDatabaseManager& At, const std::string& Path, const std::string& Body)
			{ return At.Answer("POST", Place + Path, Body, PassOf(At)); };
			const std::string Upload = JsonOf(Post(*Manager, "/upload", R"({"size": 6})")).at("id");
			CHECK_EQ(Post(*Manager, "/upload/" + Upload + "/0", "012").Status, 200);
			CHECK_EQ(Post(*Other, "/upload/" + Upload + "/3", "345").Status, 200);
			const std::string File = Core::Crypto::Sha256Hex(Upload);
			const std::string Under = "strata-database-manager/" + File + "/";
			const auto Kept = House.All();
			CHECK(Kept.at(Under + "000000000000").Bytes == "012" && Kept.at(Under + "000000000003").Bytes == "345");
			CHECK_EQ(Gate.Kept(), 0); // nothing of it on this computer
			Databases::FManagerState State(Gate.Options);
			State.CopyUpload(File, 6, Gate.Own.Path / "back.zip", [](uint64_t, uint64_t) noexcept {}); // as a restore takes it
			CHECK_EQ(TextOf(Gate.Own.Path / "back.zip"), std::string("012345"));
			Other->MoveClockForTests(std::chrono::minutes((6 * 60) + 1));
			CHECK_EQ(Post(*Other, "/upload", R"({"size": 1})").Status, 200); // a request with a pass lets go of what is old
			CHECK(std::ranges::none_of(House.All(), [&](const auto& One) noexcept
			{ return One.first.starts_with(Under); }));
		});
		Run("database manager: no master password, no manager", []
		{
			const FGate Gate("");
			const Server::FReply Got = EnterWith(*Gate.Manager(), "");
			CHECK(Got.Status == 403 && Has(Got.Body, "NoMasterPassword") && Has(Got.Body, "strata master-password"));
		});
		Run("database manager: a new master password ends every pass, on every server, and counts at once", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			FGate Gate;
			FStrings Written;
			Gate.WriteDown = [&](const std::string& Line)
			{ Written.push_back(Line.substr(Line.find("from "))); };
			const auto Manager = Gate.Manager();
			const auto Other = Gate.Manager();
			const Server::FHeaders Who = PassOf(*Manager);
			const Server::FHeaders OtherWho = PassOf(*Other);
			CHECK(Has(Manager->Answer("POST", Place + "/password", FJsonDoc{{"master", Master}, {"password", "short"}}.dump(), Who).Body, "12 characters"));
			CHECK(Manager->IsKnown(Who));
			CHECK_EQ(Manager->Answer("POST", Place + "/password", FJsonDoc{{"master", Master}, {"password", "another one, and long"}}.dump(), Who).Status, 200);
			CHECK(!Manager->IsKnown(Who) && !Other->IsKnown(OtherWho) && !Other->IsKnown(Who));
			CHECK_EQ(EnterWith(*Manager, "another one, and long").Status, 200);
			CHECK_EQ(EnterWith(*Manager, Master).Status, 403);
			CHECK(Has(TextOf(Gate.Own.Path / "strata.conf"), "admin_passwd = $argon2id$"));
			const std::string By = "from 127.0.0.1: ";
			CHECK_EQ(Written, (FStrings{By + "entered", By + "entered", By + "changed the master password", By + "entered", By + "gave a wrong master password"}));
		});
		Run("database manager: a backup arrives in pieces, each where the last one ended", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			const FGate Gate;
			const auto Manager = Gate.Manager();
			const Server::FHeaders Who = PassOf(*Manager);
			const auto Post = [&](const std::string& Path, const std::string& Body)
			{ return Manager->Answer("POST", Place + Path, Body, Who); };
			CHECK_EQ(Post("/upload", "{}").Status, 422);
			CHECK(Has(Post("/upload", FJsonDoc{{"size", INT64_MAX}}.dump()).Body, "no room"));
			const std::string Upload = JsonOf(Post("/upload", R"({"size": 10})")).at("id");
			CHECK_EQ(JsonOf(Post("/upload/" + Upload + "/0", "012345")).at("received"), 6);
			CHECK_EQ(Post("/upload/" + Upload + "/0", "012345").Status, 409);
			CHECK_EQ(Post("/upload/" + Upload + "/6", "67890").Status, 409); // one byte more than was said
			CHECK_EQ(Post("/upload/" + Upload, "6789").Status, 404);
			CHECK_EQ(Post("/upload/guess/0", "x").Status, 404);
			CHECK_EQ(JsonOf(Post("/upload/" + Upload + "/6", "6789")).at("received"), 10);
			// Kept where files are, under what SHA-256 makes of its id: the id given out is kept nowhere.
			const std::string File = Core::Crypto::Sha256Hex(Upload);
			CHECK_EQ(TextOf(Gate.Own.Path / "passing" / "kept" / File.substr(0, 2) / File), std::string("0123456789"));
			CHECK(!Has(PQgetvalue(Databases::FManagerState(Gate.Options).Connect()->RunPrepared("SELECT string_agg(file, ' ') FROM strata_manager.upload", Core::FParams(), "reading the uploads").get(), 0, 0), Upload));
		});
	}

	void TurnTests()
	{
		Run("database manager: one server at a time has the turn to change databases; one that stopped renewing it loses it once its lease is up (392)", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			const FGate Gate;
			Databases::FManagerState Mine(Gate.Options);
			Databases::FManagerState There(Gate.Options);
			auto First = std::make_unique<Databases::FDatabasesTurn>(Mine, "copy", "acme", std::chrono::seconds(60));
			CHECK_ERROR("one thing at a time: acme", std::ignore = Databases::FDatabasesTurn(There, "remove", "other", std::chrono::seconds(60)));
			const Databases::FWorkState Held = Databases::ReadWork(There);
			CHECK(Held.bGoing && Held.What == "copy" && Held.Problem.empty());
			// Two minutes later as the other server sees it, the first has not said it is still at work for longer than a lease.
			There.MoveClockForTests(std::chrono::minutes(2));
			const Databases::FWorkState Seen = Databases::ReadWork(There);
			CHECK(!Seen.bGoing && Has(Seen.Problem, "stopped before it was done"));
			const Databases::FDatabasesTurn Second(There, "remove", "other", std::chrono::seconds(60));
			CHECK(Databases::ReadWork(Mine).bGoing && Databases::ReadWork(Mine).Name == "other");
			CHECK(WaitFor(std::chrono::minutes(10), [&]() noexcept
			{ return !First->MayGoOn(); })); // the first learns it when it renews the turn, every few seconds
			CHECK_ERROR("another server took the turn", First->Tell(1, 2));
			First.reset(); // and gives back nothing that is not its own
			CHECK(Databases::ReadWork(Mine).bGoing && Databases::ReadWork(Mine).Name == "other");
		});
		Run("database manager: the server that has the turn renews it, and says how far its work is", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			const FGate Gate;
			Databases::FManagerState State(Gate.Options);
			const auto LeaseEnds = [&]
			{ return std::string(PQgetvalue(State.Connect()->RunPrepared("SELECT lease_until::text FROM strata_manager.work", Core::FParams(), "reading the lease").get(), 0, 0)); };
			Databases::FDatabasesTurn Turn(State, "backup", "acme", std::chrono::hours(1));
			const std::string Taken = LeaseEnds();
			CHECK(WaitFor(std::chrono::minutes(10), [&]
			{ return LeaseEnds() != Taken; }));
			const auto Before = std::chrono::steady_clock::now();
			Turn.Tell(5, 10);
			Turn.Tell(6, 10); // told more often, it is written once a second: a computer that stood still a second writes it
			const bool bQuick = std::chrono::steady_clock::now() - Before < std::chrono::seconds(1);
			const Databases::FWorkState Now = Databases::ReadWork(State);
			CHECK(Now.bGoing && (Now.Done == 5 || !bQuick) && Now.Of == 10);
			Turn.Stop();
			CHECK(!Turn.MayGoOn());
			CHECK_ERROR("the server was stopped", Turn.Tell(7, 10));
			Turn.Finish("it was stopped");
			const Databases::FWorkState After = Databases::ReadWork(State);
			CHECK(!After.bGoing && After.Problem == "it was stopped" && After.Done == 6 && After.Of == 10);
			{ // what programs print need not be UTF-8, which is all PostgreSQL takes: a letter cut in two, a byte of another alphabet
				Databases::FDatabasesTurn Printed(State, "restore", "acme", std::chrono::hours(1));
				Printed.Finish("f\xFCr \xE2\x82");
			}
			CHECK_EQ(Databases::ReadWork(State).Problem, std::string("f\xEF\xBF\xBDr \xEF\xBF\xBD") /* one for the letter cut short */);
			{ // nothing of it a letter: each byte is one that is not
				Databases::FDatabasesTurn Printed(State, "restore", "acme", std::chrono::hours(1));
				Printed.Finish("\xFF\x80");
			}
			CHECK_EQ(Databases::ReadWork(State).Problem, std::string("\xEF\xBF\xBD\xEF\xBF\xBD"));
			{ // whoever has a pass learns of no folder and no password (463)
				Databases::FDatabasesTurn Printed(State, "restore", "acme", std::chrono::hours(1));
				Printed.Finish("cannot open /srv/one\npassword=hunter2");
			}
			CHECK_EQ(Databases::ReadWork(State).Problem, std::string("cannot open [path] password=[hidden]"));
			{ // one that a server let go of without saying how it ended did not go well
				const Databases::FDatabasesTurn Dropped(State, "copy", "acme", std::chrono::hours(1));
			}
			const Databases::FWorkState Unsaid = Databases::ReadWork(State);
			CHECK(!Unsaid.bGoing && Unsaid.Problem == "the server stopped before it was done");
			const Databases::FDatabasesTurn Next(State, "create", "next", std::chrono::hours(1)); // it was given back
		});
		Run("database manager: two installations on one PostgreSQL user see only that the other is at work: not on what, nor its backup, and neither stops the other's", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			FGate Gate;
			const auto Mine = Gate.Manager();
			const std::string Under = Core::Crypto::Sha256Hex(Gate.Options.MasterPassword);
			Gate.Options.MasterPassword = Core::Crypto::HashPassword("another installation");
			const auto Theirs = Gate.Manager();
			const Server::FHeaders AtMine = PassOf(*Mine);
			const Server::FHeaders AtTheirs = WithPass(JsonOf(EnterWith(*Theirs, "another installation")).at("pass"));
			const auto Work = [](Databases::FDatabaseManager& Manager, const Server::FHeaders& Who)
			{ return JsonOf(Manager.Answer("GET", Place, "", Who)).at("work"); };
			const auto Post = [](Databases::FDatabaseManager& Manager, const char* What, const Server::FHeaders& Who)
			{ return Manager.Answer("POST", Place + What, "{}", Who).Status; };
			Databases::FManagerState State(Gate.Options);
			CHECK_EQ(Post(*Mine, "/stop", AtMine), 409); // nothing is being done
			WriteText(Gate.Own.Path / "made.zip", "a backup");
			{
				Databases::FDatabasesTurn Turn(State, "backup", "secret_books", std::chrono::hours(1), Under);
				CHECK(Work(*Mine, AtMine)["name"] == "secret_books" && Work(*Mine, AtMine)["stopping"] == false);
				CHECK(Work(*Theirs, AtTheirs) == FJsonDoc::parse(R"({"what": "other", "name": "", "going": true, "done": 0, "of": 0, "problem": "", "stopping": false})"));
				CHECK_ERROR("one thing at a time: secret_books", std::ignore = Databases::FDatabasesTurn(State, "remove", "x", std::chrono::hours(1), Under));
				CHECK_ERROR("one thing at a time: another database", std::ignore = Databases::FDatabasesTurn(State, "remove", "x", std::chrono::hours(1), "theirs"));
				CHECK(Post(*Theirs, "/stop", AtTheirs) == 409 && Turn.MayGoOn());
				Turn.NoteBackup(State.KeepBackup(Gate.Own.Path / "made.zip", "secret_books.zip", Under, Turn.Teller()));
				Turn.Finish("");
			}
			CHECK(Work(*Mine, AtMine)["backup"]["name"] == "secret_books.zip" && Work(*Theirs, AtTheirs).is_null());
			CHECK(Post(*Theirs, "/word", AtTheirs) == 404 && Post(*Mine, "/word", AtMine) == 200);
			const std::string File = Databases::ReadWork(State).Backup;
			State.GiveWord("theirs", File, "theirs");
			CHECK(!State.UseWord("theirs", "theirs") && !State.BackupOf(File, "theirs") && State.BackupOf(File, Under));
			// A new master password takes the backup along, for those who enter with it.
			CHECK_EQ(Mine->Answer("POST", Place + "/password", FJsonDoc{{"master", Master}, {"password", "another one, and long"}}.dump(), AtMine).Status, 200);
			const Server::FHeaders Again = WithPass(JsonOf(EnterWith(*Mine, "another one, and long")).at("pass"));
			CHECK(Work(*Mine, Again)["backup"]["name"] == "secret_books.zip" && Post(*Mine, "/word", Again) == 200);
			// The change ends every pass, the other's too: who has the other's master password enters again, and still sees nothing of it.
			CHECK_EQ(Theirs->Answer("GET", Place, "", AtTheirs).Status, 401);
			CHECK(Work(*Theirs, WithPass(JsonOf(EnterWith(*Theirs, "another installation")).at("pass"))).is_null());
		});
		Run("database manager: the work under way is asked to stop on any server, stops once, and what is cleared away after it goes on", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			const FGate Gate;
			const auto Other = Gate.Manager();
			const Server::FHeaders Who = PassOf(*Other);
			Databases::FManagerState State(Gate.Options);
			Databases::FDatabasesTurn Turn(State, "restore", "acme", std::chrono::hours(1), Core::Crypto::Sha256Hex(Gate.Options.MasterPassword));
			CHECK_EQ(Other->Answer("POST", Place + "/stop", "{}", FromHere()).Status, 401);
			Turn.Tell(1, 2);
			CHECK_EQ(Other->Answer("POST", Place + "/stop", "{}", Who).Status, 200);
			CHECK_EQ(JsonOf(Other->Answer("GET", Place, "", Who)).at("work").at("stopping"), true);
			std::string Said;
			CHECK(WaitFor(std::chrono::minutes(10), [&]
			{
				try
				{
					Turn.Tell(1, 2); // asked for once a second
				}
				catch (const FError& Problem)
				{
					Said = Problem.what();
				}
				return !Said.empty();
			}));
			CHECK(Has(Said, "it was stopped, as somebody asked") && Turn.MayGoOn());
			std::this_thread::sleep_for(std::chrono::milliseconds(1100));
			Turn.Tell(2, 2);
			Turn.Finish(Said);
			CHECK_EQ(Other->Answer("POST", Place + "/stop", "{}", Who).Status, 409);
			// The next work is not asked to stop. One that waits without telling learns it as it renews the turn.
			{ // a removal cannot be taken back
				const Databases::FDatabasesTurn Removing(State, "remove", "acme", std::chrono::hours(1), Core::Crypto::Sha256Hex(Gate.Options.MasterPassword));
				CHECK(Other->Answer("POST", Place + "/stop", "{}", Who).Status == 409 && Removing.MayGoOn());
			}
			Databases::FDatabasesTurn Next(State, "duplicate", "acme", std::chrono::hours(1), Core::Crypto::Sha256Hex(Gate.Options.MasterPassword));
			Next.Tell(0, 0);
			CHECK(Next.MayGoOn() && !Databases::ReadWork(State).bToStop);
			CHECK_EQ(Other->Answer("POST", Place + "/stop", "{}", Who).Status, 200);
			CHECK(WaitFor(std::chrono::minutes(10), [&]() noexcept
			{ return !Next.MayGoOn(); }));
		});
		Run("database manager: a backup is kept for as long as it is being fetched, and an hour more", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			const FGate Gate;
			const auto Manager = Gate.Manager();
			const Server::FHeaders Who = PassOf(*Manager);
			const std::string Under = Core::Crypto::Sha256Hex(Gate.Options.MasterPassword);
			Databases::FManagerState State(Gate.Options);
			WriteText(Gate.Own.Path / "made.zip", "a backup");
			(void)State.KeepBackup(Gate.Own.Path / "made.zip", "acme.zip", Under, [](uint64_t, uint64_t) noexcept {}); // one that nobody fetches
			const std::string Word = [&]
			{
				Databases::FDatabasesTurn Turn(State, "backup", "acme", std::chrono::hours(1), Under);
				Turn.NoteBackup(State.KeepBackup(Gate.Own.Path / "made.zip", "acme.zip", Under, Turn.Teller()));
				Turn.Finish("");
				return JsonOf(Manager->Answer("POST", Place + "/word", "{}", Who)).at("word").get<std::string>();
			}();
			const Server::FReply Sent = Manager->Answer("POST", Server::BackupFetchPath, "word=" + Word, FromHere());
			CHECK(Sent.Status == 200 && Sent.Size == 8);
			Manager->MoveClockForTests(std::chrono::minutes(50));
			CHECK_EQ(Sent.Read(0, 4), "a ba");
			Manager->MoveClockForTests(std::chrono::minutes(50));
			CHECK_EQ(Manager->Answer("GET", Place, "", PassOf(*Manager)).Status, 200); // which lets go of what is over: the other backup
			CHECK(Gate.Kept() == 1 && Sent.Read(4, 100) == "ckup");
			Manager->MoveClockForTests(std::chrono::minutes(61));
			CHECK_EQ(Manager->Answer("GET", Place, "", PassOf(*Manager)).Status, 200);
			CHECK_EQ(Gate.Kept(), 0);
		});
		Run("database manager: the files of a database that is gone get a name no database has, so that what is left of them is cleared away later", []
		{
			const FOwnFolder Own("aside");
			Server::FServerSettings Options;
			Options.DataFolder = Core::Utf8Of(Own.Path);
			WriteText(Databases::FilesOf(Options, "acme") / "ab" / "file", "bytes");
			const FileSystem::path Aside = Databases::PutFilesAside(Options, "acme");
			CHECK(!FileSystem::exists(Databases::FilesOf(Options, "acme")) && TextOf(Aside / "ab" / "file") == "bytes");
			CHECK(Core::Utf8Of(Aside.filename()).starts_with("making ") && Aside.parent_path() == Databases::FilesOf(Options, "acme").parent_path());
			CHECK(Databases::PutFilesAside(Options, "acme") == Databases::FilesOf(Options, "acme")); // there are none: nothing is put anywhere
		});
		Run("database manager: a master password changed at the console ends the passes given for the old one, and the words they were given, and makes nothing", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			FGate Gate;
			const FOwnFolder Data{"data"}; // the folder the command is told of: it makes nothing there
			WriteText(Gate.Own.Path / "strata.conf", "[options]\ndata_dir = " + Core::Utf8Of(Data.Path) + "\n");
			const auto Manager = Gate.Manager();
			const Server::FHeaders Pass = PassOf(*Manager);
			const std::string Old = Core::Crypto::Sha256Hex(Gate.Options.MasterPassword);
			Databases::FManagerState State(Gate.Options);
			WriteText(Gate.Own.Path / "made.zip", "a backup");
			State.GiveWord("word", State.KeepBackup(Gate.Own.Path / "made.zip", "acme.zip", Old, [](uint64_t, uint64_t) noexcept {}), Old);
			const std::string Made = State.KeepBackup(Gate.Own.Path / "made.zip", "acme.zip", Old, [](uint64_t, uint64_t) noexcept {});
			State.GiveWord("late", Made, Old);
			// A word is good for once, and only under the master password it was given for.
			CHECK(Manager->IsKnown(Pass) && !State.UseWord("word", "another") && State.UseWord("word", Old) && !State.UseWord("word", Old));
			const auto Change = [&](const std::string& User, const std::string& Port)
			{
				FStrings Words = {"master-password", "-c", Gate.Options.File};
				for (const auto& [Name, Value] : PostgresParts())
				{
					if (Name != "dbname" && Name != "password")
					{
						const std::string& Given = Name == "port" && !Port.empty() ? Port : Value;
						Words.insert(Words.end(), {"--db_" + Name, Name == "user" ? User : Given});
					}
				}
				return Core::RunToEnd(StrataProgram(), Words, {}, "another master password\nanother master password\n", []() noexcept
				{ return true; });
			};
			// PostgreSQL away: the password is changed all the same, and that is said.
			const Core::FProgramResult Away = Change(Gate.Owner->User, "1");
			CHECK(Away.Code == 0 && Manager->IsKnown(Pass) && !Away.Lines.empty() && Has(Away.Lines.back(), "were not ended at once"));
			CHECK_EQ(Change(Gate.Owner->User, "").Code, 0);
			CHECK(!Manager->IsKnown(Pass) && !State.UseWord("late", Old));
			CHECK(!FileSystem::exists(Data.Path / "passing"));
			// A server not started again still lets the old one in; what it gives is known by none started with the new one.
			const Server::FHeaders Late = PassOf(*Manager);
			const std::string Conf = TextOf(Gate.Own.Path / "strata.conf");
			const std::string Line = "admin_passwd = ";
			Gate.Options.MasterPassword = Conf.substr(Conf.find(Line) + Line.size(), Conf.find('\n', Conf.find(Line)) - Conf.find(Line) - Line.size());
			CHECK(Gate.Options.MasterPassword.starts_with("$argon2id$") && Manager->IsKnown(Late) && !Gate.Manager()->IsKnown(Late));
			CHECK_EQ(EnterWith(*Gate.Manager(), "another master password").Status, 200);
			// A user that may not make databases, and has no manager's database: there is no pass, nothing is made.
			Core::FPostgresConnection Super(Program().Postgres);
			const std::string Plain = Gate.Owner->Before + "plain";
			Super.RunStatement("CREATE ROLE " + Super.QuotedName(Plain) + " LOGIN", "making a user that may not make databases");
			const Core::FProgramResult Without = Change(Plain, "");
			CHECK(Without.Code == 0 && !Core::NumberOfDatabase(Program().Postgres, Databases::ManagerDatabaseOf(Plain)));
			Super.RunStatement("DROP ROLE " + Super.QuotedName(Plain), "removing the user");
		});
		Run("database manager: a pass lasts an hour after it was last used, and a day at the most however often it is", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			const FGate Gate;
			Databases::FManagerState State(Gate.Options);
			State.KeepPass("pass", "under");
			for (int Use = 0; Use < 24; ++Use) // to 23 hours 36 minutes
			{
				State.MoveClockForTests(std::chrono::minutes(59));
				CHECK(State.UsePass("pass", "under"));
			}
			State.MoveClockForTests(std::chrono::minutes(25)); // a minute past the day, well within the hour since it was used
			CHECK(!State.UsePass("pass", "under"));
		});
		Run("database manager: while a server acts with the turn held, its lease goes on, and nobody else may take the turn nor waits for it (392)", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			const FGate Gate;
			Databases::FManagerState Mine(Gate.Options);
			Databases::FManagerState There(Gate.Options);
			const auto LeaseEnds = [&]
			{ return std::string(PQgetvalue(Mine.Connect()->RunPrepared("SELECT lease_until::text FROM strata_manager.work", Core::FParams(), "reading the lease").get(), 0, 0)); };
			Databases::FDatabasesTurn Turn(Mine, "remove", "acme", std::chrono::hours(1));
			std::promise<void> Inside;
			std::promise<void> Done;
			std::jthread Acting([&]
			{ Turn.WhileHeld([&]
			  { Inside.set_value(); Done.get_future().wait(); }); });
			Inside.get_future().wait();
			const std::string Before = LeaseEnds();
			const bool bRenewed = WaitFor(std::chrono::minutes(10), [&]
			{ return LeaseEnds() != Before; });
			// As another server sees it two hours later, the lease is up: still nobody takes the turn while it is held, and is told so at once.
			There.MoveClockForTests(std::chrono::hours(2));
			auto Taking = std::async(std::launch::async, [&]
			{ std::ignore = Databases::FDatabasesTurn(There, "copy", "other", std::chrono::hours(1)); });
			const bool bAnswered = IsDoneWithin(std::chrono::minutes(10), Taking);
			Done.set_value();
			Acting.join();
			CHECK(bRenewed && bAnswered && Databases::ReadWork(Mine).bGoing);
			CHECK_ERROR("one thing at a time: acme", Taking.get());
			CHECK(Turn.MayGoOn());
		});
		Run("database manager: its tables as an earlier version made them get the columns that came since, once, and what is in them stays", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			const FGate Gate;
			Databases::FManagerState(Gate.Options).KeepPass("before", "under");
			Core::FPostgresConnection Inside(Program().Postgres + " dbname='" + Databases::ManagerDatabaseOf(Gate.Owner->User) + "'");
			const auto Columns = [&]
			{ return std::string(PQgetvalue(Inside.RunPrepared("SELECT pg_catalog.string_agg(attrelid::regclass || '.' || attname, ' ' ORDER BY attrelid::regclass::text, attname) FROM pg_catalog.pg_attribute WHERE attnum > 0 AND NOT attisdropped "
				                                               "AND attrelid IN (SELECT oid FROM pg_catalog.pg_class WHERE relkind = 'r' AND relnamespace = 'strata_manager'::regnamespace)",
				                                               Core::FParams(), "reading the columns")
				                                .get(),
				                            0, 0)); };
			const std::string All = Columns();
			Inside.RunStatement("ALTER TABLE strata_manager.pass DROP COLUMN under, DROP COLUMN last_day; ALTER TABLE strata_manager.backup_word DROP COLUMN under, DROP COLUMN until; "
			                    "ALTER TABLE strata_manager.backup DROP COLUMN under; ALTER TABLE strata_manager.work DROP COLUMN under, DROP COLUMN stopping",
			                    "making the tables of before");
			CHECK(Columns() != All);
			Databases::FManagerState State(Gate.Options);
			State.KeepPass("since", "under");
			CHECK_EQ(Columns(), All);
			CHECK(State.UsePass("since", "under") && !State.UsePass("before", "under")); // under which password that one was given nobody knows
			CHECK_EQ(std::string(PQgetvalue(Inside.RunPrepared("SELECT count(*) FROM strata_manager.pass", Core::FParams(), "counting passes").get(), 0, 0)), "2");
			const Databases::FDatabasesTurn Turn(State, "copy", "acme", std::chrono::hours(1), "under");
			CHECK(!Databases::StopWork(State, "") && Databases::StopWork(State, "under"));
		});
		Run("database manager: its own database is refused when anything in it is another user's, and a user whose name differs only in capitals has another", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			const FGate Gate;
			const std::string Database = Databases::ManagerDatabaseOf(Gate.Owner->User);
			// Another user of PostgreSQL made it first.
			Core::FPostgresConnection Super(Program().Postgres);
			std::string Capital = Gate.Owner->User; // of a user called so, whom PostgreSQL tells apart
			Capital.at(0) = 'M';
			const std::string Upper = Databases::ManagerDatabaseOf(Capital);
			const auto Remove = [&](const std::string& Name)
			{ RemoveTestDatabase(Name); };
			Super.RunStatement("CREATE DATABASE " + Super.QuotedName(Upper), "making a database of another user");
			Super.RunStatement("CREATE DATABASE " + Super.QuotedName(Database), "making a database of another user");
			CHECK_ERROR("holds \"the database itself\" of another user", Databases::FManagerState(Gate.Options).KeepPass("planted", "under"));
			Remove(Database);
			// Strata's own, with a trigger somebody else put in it. Nobody else may connect to it.
			Databases::FManagerState(Gate.Options).KeepPass("first", "under");
			const FOwnUser Stranger;
			CHECK_ERROR("could not connect", std::ignore = Core::FPostgresConnection(Stranger.AsUser() + " dbname='" + Database + "'"));
			Core::FPostgresConnection Inside(Program().Postgres + " dbname='" + Database + "'");
			CHECK_EQ(std::string(PQgetvalue(Inside.RunPrepared("SELECT pg_catalog.array_to_string(setconfig, ' ') FROM pg_catalog.pg_db_role_setting WHERE setdatabase = (SELECT oid FROM pg_catalog.pg_database WHERE datname = pg_catalog.current_database())",
			                                                   Core::FParams(), "reading the database's settings")
			                                    .get(),
			                                0, 0)),
			         "search_path=pg_catalog");
			Inside.RunStatement("CREATE FUNCTION public.planted() RETURNS trigger LANGUAGE plpgsql AS 'BEGIN RETURN NEW; END'; CREATE TRIGGER planted BEFORE INSERT ON strata_manager.pass FOR EACH ROW EXECUTE FUNCTION public.planted()",
			                    "planting a trigger");
			CHECK_ERROR("holds \"the trigger planted\"", Databases::FManagerState(Gate.Options).KeepPass("second", "under"));
			Inside.RunStatement("DROP TRIGGER planted ON strata_manager.pass; CREATE TABLE strata_manager.planted (one integer)", "planting a table");
			CHECK_ERROR("holds \"the table planted\"", Databases::FManagerState(Gate.Options).KeepPass("second", "under"));
			Inside.RunStatement("DROP TABLE strata_manager.planted", "taking the table away");
			// A server that used it looks again at each new connection: one put in its place since is refused, its schema too.
			Databases::FManagerState Running(Gate.Options);
			CHECK(Running.UsePass("first", "under"));
			Remove(Database);
			Super.RunStatement("CREATE DATABASE " + Super.QuotedName(Database), "putting another user's in its place");
			CHECK_ERROR("holds \"the database itself\"", Running.KeepPass("second", "under"));
			Remove(Database);
			Super.RunStatement("CREATE DATABASE " + Super.QuotedName(Database) + " OWNER " + Super.QuotedName(Gate.Owner->User), "making it for Strata's user");
			Core::FPostgresConnection(Program().Postgres + " dbname='" + Database + "'").RunStatement("CREATE SCHEMA strata_manager", "making the schema as another user");
			CHECK_ERROR("holds \"the schema strata_manager\"", Databases::FManagerState(Gate.Options).KeepPass("second", "under"));
			Remove(Database);
			CHECK(WaitFor(std::chrono::minutes(10), [&]
			{
				try
				{
					Running.KeepPass("second", "under"); // once the refusal it remembers for a few seconds is old
					return true;
				}
				catch (const FError&)
				{
					return false;
				}
			}));
			CHECK(Running.UsePass("second", "under") && !Running.UsePass("first", "under"));
			Remove(Upper);
		});
		Run("database manager: a stranger is told only that it cannot be reached when PostgreSQL is away", []
		{
			FGate Gate;
			Gate.Options.DatabaseHost = "127.0.0.1";
			Gate.Options.DatabasePort = 1;
			Gate.Options.DatabaseUser = "nobody_knows_this_user";
			const auto Manager = Gate.Manager();
			const std::string Word = "word=" + Core::Crypto::NewToken();
			for (const Server::FReply& Reply : {Manager->Answer("GET", Place, "", WithPass(Core::Crypto::NewToken())), EnterWith(*Manager, Master), Manager->Answer("POST", Server::BackupFetchPath, Word, {})})
			{
				CHECK_EQ(Reply.Status, 503);
				CHECK(Has(Reply.Body, "cannot reach") && !Has(Reply.Body, "127.0.0.1") && !Has(Reply.Body, "nobody_knows") && !Has(Reply.Body, "PostgreSQL") && !Has(Reply.Body, "manager \""));
			}
			CHECK(!Manager->IsKnown(WithPass(Core::Crypto::NewToken())));
			// What cannot be a pass or a word is refused without asking PostgreSQL at all.
			CHECK_EQ(Manager->Answer("GET", Place, "", WithPass(Core::Crypto::NewToken() + "x")).Status, 401);
			CHECK_EQ(Manager->Answer("GET", Place, "", WithPass(Core::Crypto::NewToken().substr(1) + "!")).Status, 401);
			CHECK_EQ(Manager->Answer("POST", Server::BackupFetchPath, Word + "x", {}).Status, 404);
			CHECK_EQ(Manager->Answer("POST", Server::BackupFetchPath, Word.substr(1), {}).Status, 404);
			// Nor is anybody else told libpq's words, which name the host, the port and the user (463).
			try
			{
				const Core::FPostgresConnection Away(Server::ConnectionOf(Gate.Options, "postgres"));
				CHECK(false);
			}
			catch (const FError& Problem)
			{
				CHECK(Has(Problem.what(), "could not connect to PostgreSQL") && !Has(Problem.what(), "127.0.0.1") && !Has(Problem.what(), "nobody_knows"));
			}
		});
		Run("database manager: a user that may not make databases is told how to have the manager's own made, in words PostgreSQL reads as they are meant", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			const FGate Gate;
			Core::FPostgresConnection Super(Program().Postgres);
			for (const std::string& Name : {Gate.Owner->Before + "plain", Gate.Owner->Before + "we\"ird\" & del x"})
			{
				Super.RunStatement("CREATE ROLE " + Super.QuotedName(Name) + " LOGIN", "making a user that may not make databases");
				FGate Without;
				Without.Options = Gate.Options;
				Without.Options.DatabaseUser = Name;
				Databases::FManagerState State(Without.Options);
				std::string Said;
				try
				{
					State.KeepPass("a pass", "under");
				}
				catch (const FError& Problem)
				{
					Said = Problem.what();
				}
				const std::string Database = Databases::ManagerDatabaseOf(Name);
				const std::string Statement = "CREATE DATABASE " + std::string(Super.QuotedName(Database).Text()) + " OWNER " + std::string(Super.QuotedName(Name).Text()) + " ENCODING 'UTF8' TEMPLATE template0;";
				CHECK(Has(Said, "may not make") && Said.ends_with("in psql: " + Statement));
				// Before a pass, it is in the log alone.
				const auto Manager = Without.Manager();
				const Server::FReply Entered = EnterWith(*Manager, Master);
				CHECK(Entered.Status == 503 && !Has(Entered.Body, "CREATE") && !Has(Entered.Body, Name));
				// Made as it says, the manager works.
				Super.RunStatement("CREATE DATABASE " + Super.QuotedName(Database) + " OWNER " + Super.QuotedName(Name) + " ENCODING 'UTF8' TEMPLATE template0", "making the manager's database as the log says");
				CHECK(WaitFor(std::chrono::minutes(10), [&]
				{
					try
					{
						State.KeepPass("a pass", "under"); // once the refusal it remembers for a few seconds is old
						return true;
					}
					catch (const FError&)
					{
						return false;
					}
				}));
				CHECK(State.UsePass("a pass", "under"));
				RemoveTestDatabase(Database);
				Super.RunStatement("DROP ROLE " + Super.QuotedName(Name), "removing the user");
			}
		});
		Run("database manager: its own database is made again when somebody removed it", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			const FGate Gate;
			const auto Manager = Gate.Manager();
			CHECK(Manager->IsKnown(PassOf(*Manager)));
			CHECK(Core::RemoveDatabase(Gate.Owner->AsUser(), Databases::ManagerDatabaseOf(Gate.Owner->User), std::nullopt, std::chrono::minutes(10))); // PostgreSQL's own cleaner may be in it for a moment
			CHECK_EQ(EnterWith(*Manager, Master).Status, 200);
		});
		Run("database manager: where the server cannot write, whoever asks is told only that; the log says whose the folder is (the older build's passing folder)", []
		{
			const FOwnFolder Own("closed");
			CHECK_EQ(Core::WhyNotWritable(Own.Path), "");
			CHECK(FileSystem::is_empty(Own.Path));
			const std::string Why = Core::WhyNotWritable(Own.Path / "none");
			CHECK(Has(Why, "belongs to nobody") && Has(Why, Core::Utf8Of((Own.Path / "none").filename())));
			WriteText(Own.Path / "kept", "in the way");
			CHECK(!Core::WhyNotWritable(Own.Path / "kept").empty());
			if (!KeepsInPostgres())
			{
				return;
			}
			for (const char* const Blocked : {"passing", "passing/kept"})
			{
				const FGate Gate;
				WriteText(Gate.Own.Path / Blocked, "in the way");
				const auto Manager = Gate.Manager();
				const Server::FHeaders Who = PassOf(*Manager);
				Server::FReply Said = Manager->Answer("POST", Place + "/upload", R"({"size": 1})", Who);
				if (Said.Status == 200)
				{
					Said = Manager->Answer("POST", Place + "/upload/" + JsonOf(Said).at("id").get<std::string>() + "/0", "x", Who);
				}
				CHECK(Has(Said.Body, "its log says which folder") && !Has(Said.Body, Core::Utf8Of(Gate.Own.Path.filename())));
			}
		});
		Run("database manager: a master password that cannot be written into the settings file is not changed, and no folder of the server is named", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			FGate Gate;
			const std::string File = Gate.Options.File;
			const auto Change = [&](Databases::FDatabaseManager& Manager, const Server::FHeaders& Who)
			{
				const Server::FReply Said = Manager.Answer("POST", Place + "/password", FJsonDoc{{"master", Master}, {"password", "another one, and long"}}.dump(), Who);
				CHECK(Said.Status == 422 && Has(Said.Body, "was not changed") && !Has(Said.Body, "strata.conf") && !Has(Said.Body, Core::Utf8Of(Gate.Own.Path.filename())));
				return Said.Body;
			};
			Gate.Options.File = Core::Utf8Of(Gate.Own.Path / "none" / "strata.conf");
			const auto Unread = Gate.Manager();
			const Server::FHeaders Who = PassOf(*Unread);
			CHECK(Has(Change(*Unread, Who), "The passes go on") && Unread->IsKnown(Who));
			Gate.Options.File = File;
#ifdef _WIN32 // Linux replaces a file nobody may write to, when its folder can be written in
			FileSystem::permissions(Core::PathFrom(File), FileSystem::perms::owner_read, FileSystem::perm_options::replace);
			const auto Unwritten = Gate.Manager();
			CHECK(Has(Change(*Unwritten, PassOf(*Unwritten)), "The passes are ended already") && !Unread->IsKnown(Who));
			FileSystem::permissions(Core::PathFrom(File), FileSystem::perms::owner_all, FileSystem::perm_options::replace);
			CHECK_EQ(EnterWith(*Unwritten, Master).Status, 200);
#endif
		});
		Run("database manager: whoever holds a pass is told only that it cannot be reached while PostgreSQL takes no more connections (P8)", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			const FGate Gate;
			const auto Manager = Gate.Manager();
			const Server::FHeaders Who = PassOf(*Manager);
			CHECK_EQ(Manager->Answer("GET", Place, "", Who).Status, 200);
			Core::FPostgresConnection Super(Program().Postgres);
			const Core::FSql User = Super.QuotedName(Gate.Owner->User);
			// The one the manager kept is all that is left to it: the pass is found, the databases cannot be asked for.
			Super.RunStatement("ALTER ROLE " + User + " CONNECTION LIMIT 1", "letting the user in once");
			const Server::FReply Said = Manager->Answer("GET", Place, "", Who);
			CHECK(Said.Status == 503 && Has(Said.Body, "cannot reach what it keeps") && !Has(Said.Body, Gate.Owner->User) && !Has(Said.Body, "PostgreSQL"));
			Super.RunStatement("ALTER ROLE " + User + " CONNECTION LIMIT -1", "letting the user in again");
			CHECK(WaitFor(std::chrono::minutes(10), [&]
			{ return Manager->Answer("GET", Place, "", Who).Status == 200; }));
		});
	}

	// One database with a partner and a file in it, and what is asked about it wherever it went.
	struct FAcme
	{
		FAcme() = default;
		FAcme(const FAcme&) = delete;
		FAcme& operator=(const FAcme&) = delete;
		FAcme(FAcme&&) = delete;
		FAcme& operator=(FAcme&&) = delete;
		~FAcme() = default;

		FManagedWorld World{};
		const std::string Acme = World.Before + "acme", Copy = World.Before + "copy", Back = World.Before + "back";
		const std::string Password = "a good one 4711";
		int64_t File = 0;

		FJsonDoc Create(const std::string& Name, const std::string& WithPassword)
		{
			return World.Do("create", {{"name", Name}, {"login", "boss"}, {"password", WithPassword}});
		}
		Server::FHeaders EnterAt(const std::string& Company)
		{
			return World.Enter(Company, "boss", Password);
		}
		FJsonDoc Post(const std::string& Company, const std::string& Path, const FJsonDoc& Body, const Server::FHeaders& Who) const
		{
			return JsonOf(World.Send(Company + ".localhost", "POST", Path, Body.dump(), Who));
		}
		void AddPartner(const std::string& Company, const Server::FHeaders& Who) const
		{
			CHECK(Post(Company, "/api/models/res.partner/create", {{"values", {{"name", "Of acme"}}}}, Who).contains("id"));
		}
		int Partners(const std::string& Company, const Server::FHeaders& Who) const
		{
			return Post(Company, "/api/models/res.partner/count", FJsonDoc::parse(R"({"domain": [["name", "=", "Of acme"]]})"), Who).at("count");
		}
		std::string Content(const std::string& Company, const Server::FHeaders& Who) const
		{
			return World.Send(Company + ".localhost", "GET", "/api/files/" + std::to_string(File) + "/content", "", Who).Body;
		}
		bool IsSilent(const std::string& Company, const Server::FHeaders& Who) const
		{
			return JsonOf(World.Send(Company + ".localhost", "GET", "/api/session", "", Who)).at("silent");
		}
		std::string Upload(const std::string& Bytes) const
		{
			const std::string Sent = World.Ask("localhost", "POST", "/api/databases/upload", {{"size", Bytes.size()}})["id"];
			const std::string Where = "/api/databases/upload/" + Sent + "/0";
			CHECK_EQ(World.Send("localhost", "POST", Where, Bytes, World.Key, "application/octet-stream").Status, Bytes.size() > 65536 ? 413 : 401);
			CHECK_EQ(World.Send("localhost", "POST", Where, Bytes, World.Pass, "application/octet-stream").Status, 200);
			return Sent;
		}
	};

	// The places for files in a database's folder; its server keeps its crash reports beside them.
	FStrings PlacesOf(const FManagedWorld& World, const std::string& Name)
	{
		FStrings Out;
		for (const FileSystem::directory_entry& One : FileSystem::directory_iterator(World.Own.Path / "filestore" / Name))
		{
			if (const std::string Folder = Core::Utf8Of(One.path().filename()); Core::IsDatabaseId(Folder))
			{
				Out.push_back(Folder);
			}
		}
		return Out;
	}

	void MakeOne(FAcme& Of)
	{
		const FManagedWorld& World = Of.World;
		const FJsonDoc First = World.Ask("localhost", "GET", "/api/databases");
		CHECK(First["databases"] == FJsonDoc::array() && First["work"].is_null());
		CHECK(Has(World.Send("localhost", "GET", "/api/session", "", World.Key).Body, "NoDatabaseHere"));
		CHECK(Has(Of.Create("acme", Of.Password)["error"]["message"].get<std::string>(), "no web address would open"));
		CHECK(Has(Of.Create("no good", Of.Password)["error"]["message"].get<std::string>(), "1 to 63 letters"));
		WriteText(World.Own.Path / "filestore" / Of.Acme / "left", "of an earlier one");
		CHECK(Has(Of.Create(Of.Acme, Of.Password)["error"]["message"].get<std::string>(), "still files of an earlier database"));
		FileSystem::remove_all(World.Own.Path / "filestore" / Of.Acme);
		// A password its own rules refuse: nothing of it is left.
		CHECK(Has(Of.Create(Of.Acme, "short")["problem"].get<std::string>(), "password"));
		CHECK(World.AllOfUser().empty());
		const FJsonDoc Made = Of.Create(Of.Acme, Of.Password);
		CHECK(Made["problem"] == FJsonDoc("") && !Made.contains("backup"));
		CHECK(Has(Of.Create(Of.Acme, Of.Password)["error"]["message"].get<std::string>(), "already"));
		// Its size comes a moment later: PostgreSQL is asked for it in the background.
		FJsonDoc Listed = World.Ask("acme.localhost", "GET", "/api/databases")["databases"];
		for (const auto Until = std::chrono::steady_clock::now() + std::chrono::minutes(10); Listed.size() == 1 && Listed[0]["size"].is_null() && std::chrono::steady_clock::now() < Until;)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(200));
			Listed = World.Ask("acme.localhost", "GET", "/api/databases")["databases"];
		}
		CHECK(Listed.size() == 1 && Listed[0]["name"] == Of.Acme && Listed[0]["address"] == "acme.localhost" && Listed[0]["size"] > 1'000'000);
		// The administrator given is in it, and nobody called admin.
		CHECK_EQ(World.Send("acme.localhost", "POST", "/api/session/login", R"({"login": "admin", "password": "admin"})", {}).Status, 401);
	}

	// Another server of the same databases, as a second computer behind a balancer: a front door with a manager and database
	// servers of its own.
	struct FOtherServer
	{
		std::shared_ptr<Databases::FDatabaseServers> Servers;
		std::shared_ptr<Databases::FDatabaseManager> Manager;
		Server::FServer Door{};

		explicit FOtherServer(const FManagedWorld& World)
			: Servers(std::make_shared<Databases::FDatabaseServers>(Databases::FServersSetup{.Program = StrataProgram(), .Words = [Of = &World](const std::string& Name)
		{ return WordsFor("serve", Name, Of->Own.Path, Of->User); },
		                                                                                     .PatienceSeconds = 600},
		                                                            [Of = &World]
		{ return Of->Names(); })),
			  Manager(std::make_shared<Databases::FDatabaseManager>(World.Work, Servers))
		{
			Servers->Refresh();
			Door.AnswerWith(Databases::AnswersOfDatabases(World.Work.Options.DatabaseFilter, Servers, Manager));
			std::string ErrorText;
			CHECK(Door.Start("127.0.0.1", 0, ErrorText));
		}
		~FOtherServer()
		{
			TakeDown("ending the other front door", [this]
			{ Door.Stop(); });
		}
		FOtherServer(const FOtherServer&) = delete;
		FOtherServer& operator=(const FOtherServer&) = delete;
		FOtherServer(FOtherServer&&) = delete;
		FOtherServer& operator=(FOtherServer&&) = delete;

		// Its address has a key of its own.
		[[nodiscard]] Server::FReply Send(const std::string& Method, const std::string& Path, const std::string& Body, Server::FHeaders Who, const std::string& Kind = "application/json") const
		{
			std::erase_if(Who, [](const auto& One)
			{ return One.first == "Cookie"; });
			Who.emplace_back("Cookie", "strata_manager=" + KeyTo(*Manager));
			Who.emplace_back("Host", "localhost:" + std::to_string(Door.Port()));
			return Server::Request("127.0.0.1", Door.Port(), Method, Path, Body, Who, Kind);
		}
	};

	// What runs beside a removal, with the manager's state of that server: the removal begins once it called `Ready`, and
	// `bEnded` says when the removal has ended.
	using FBesideRemoval = std::function<void(Databases::FManagerState& State, const std::function<void()>& Ready, const std::atomic<bool>& bEnded)>;

	// Removes a database with the manager's work, as a server that has the turn: what it said, or nothing when it went well.
	// `WhenBusy` hears each time PostgreSQL refused it.
	std::string RemoveAsWork(const FOwnUser& Owner, const FileSystem::path& Folder, const std::string& Name, std::chrono::seconds Patience, bool bStopping = false, const FBesideRemoval& Beside = {},
	                         const std::function<void(const std::string&)>& WhenBusy = {})
	{
		Databases::FWorkSetup Setup;
		Owner.Into(Setup.Options);
		Setup.Options.DataFolder = Core::Utf8Of(Folder);
		Setup.RemovalPatience = Patience;
		Setup.TurnLease = std::chrono::hours(1);
		if (WhenBusy)
		{
			Setup.WhenBusy = WhenBusy;
		}
		Databases::FDatabaseServers Servers({.Program = StrataProgram(), .Words = [](const std::string&)
		{ return FStrings{"serves nothing"}; }},
		                                    [&]
		{ return FStrings{Name}; });
		Servers.Refresh();
		Databases::FManagerState State(Setup.Options);
		Databases::FDatabasesTurn Turn(State, "remove", Name, Setup.TurnLease);
		if (bStopping)
		{
			Turn.Stop();
		}
		std::atomic<bool> bEnded = false;
		std::promise<void> Holding;
		std::jthread Meanwhile;
		if (Beside)
		{
			Meanwhile = std::jthread([&]
			{
				bool bHolding = false;
				const auto Ready = [&]
				{ bHolding = true; Holding.set_value(); };
				try
				{
					Beside(State, Ready, bEnded);
				}
				catch (const std::exception& Problem)
				{
					Fail(__FILE__, __LINE__, "beside the removal: " + std::string(Problem.what()));
					if (!bHolding)
					{
						Ready();
					}
				}
			});
			Holding.get_future().wait();
		}
		std::string Said;
		try
		{
			Databases::FDatabaseWork(Setup, Servers, Turn).Remove(Name);
		}
		catch (const std::exception& Problem)
		{
			Said = Problem.what();
		}
		bEnded = true;
		return Said;
	}

	// The password of a PostgreSQL user as PostgreSQL keeps it; empty for none.
	std::string PasswordKept(const std::string& User)
	{
		Core::FPostgresConnection Super(Program().Postgres);
		Core::FParams Of;
		Of.Push(User);
		return PQgetvalue(Super.RunPrepared("SELECT coalesce(rolpassword, '') FROM pg_catalog.pg_authid WHERE rolname = $1", Of, "reading a password").get(), 0, 0);
	}

	// Whether `Kept`, SCRAM-SHA-256$<rounds>:<salt>$<stored key>:<server key> with each in base64, was made of `Password` (RFC 5802).
	bool IsPassword(const std::string& Kept, const std::string& Password)
	{
		const std::vector<std::string> Parts = Core::Split(Kept, '$');
		if (Parts.size() != 3 || Parts.at(0) != "SCRAM-SHA-256")
		{
			return false;
		}
		const std::string Salt = Parts.at(1).substr(Parts.at(1).find(':') + 1);
		const std::string ServerKey = Parts.at(2).substr(Parts.at(2).find(':') + 1);
		std::array<unsigned char, 64> Raw{};
		std::array<unsigned char, 64> Key{};
		std::string Written(64, '\0');
		const int Padded = EVP_DecodeBlock(Raw.data(), Detail::BytesOf(Salt).data(), NumberAs<int>(Salt.size()));
		const int Length = Padded - NumberAs<int>(std::ranges::count(Salt, '='));
		CHECK(PKCS5_PBKDF2_HMAC(Password.data(), NumberAs<int>(Password.size()), Raw.data(), Length, std::stoi(Parts.at(1)), EVP_sha256(), 32, Key.data()) == 1);
		unsigned int Made = 0;
		CHECK(HMAC(EVP_sha256(), Key.data(), 32, Detail::BytesOf("Server Key").data(), 10, Raw.data(), &Made) != nullptr);
		const int Letters = EVP_EncodeBlock(Detail::RoomIn(Written).data(), Raw.data(), NumberAs<int>(Made));
		return ServerKey == Written.substr(0, NumberAs<size_t>(Letters));
	}

	// The manifest and the records of a backup, each under its name.
	std::vector<std::pair<std::string, std::string>> PartsOf(const FileSystem::path& Backup)
	{
		const std::string Bytes = TextOf(Backup);
		mz_zip_archive Zip{};
		CHECK(mz_zip_reader_init_mem(&Zip, Bytes.data(), Bytes.size(), 0) == MZ_TRUE);
		std::vector<std::pair<std::string, std::string>> Files;
		for (const char* const Name : {"manifest.json", "records.dump"})
		{
			size_t Size = 0;
			void* const Data = mz_zip_reader_extract_file_to_heap(&Zip, Name, &Size, 0);
			CHECK(Data != nullptr);
			Files.emplace_back(Name, (Data != nullptr) ? std::string(static_cast<const char*>(Data), Size) : "");
			mz_free(Data);
		}
		mz_zip_reader_end(&Zip);
		return Files;
	}
	// A backup again, its contents made as small as a zip makes them, as whoever sends one may.
	void PackAgain(const FileSystem::path& From, const FileSystem::path& To)
	{
		WriteZip(To, PartsOf(From));
	}

	// The one value a question of the database is answered with.
	std::string AskedOf(const std::string& Settings, Core::FSqlView Question)
	{
		Core::FPostgresConnection At(Settings);
		return PQgetvalue(At.RunPrepared(Question, Core::FParams(), "asking a database").get(), 0, 0);
	}

	// Leaves a database as an upgrade does that renamed a column: both are there, and what is written to the old one goes to
	// the new one too.
	void HalfRenamed(const std::string& Settings)
	{
		Core::FPostgresConnection(Settings).RunStatement("CREATE TABLE public.half_renamed (id bigserial PRIMARY KEY, old_word text, new_word text); "
		                                                 "CREATE TRIGGER strata_carry_old_word BEFORE INSERT OR UPDATE OF old_word ON public.half_renamed FOR EACH ROW EXECUTE FUNCTION public.strata_carry_over(old_word, new_word); "
		                                                 "INSERT INTO public.half_renamed (old_word) VALUES ('kept')",
		                                                 "renaming a column");
	}

	// The functions in a database that belong to no extension, each with all it does.
	std::string FunctionsIn(const std::string& Settings)
	{
		return AskedOf(Settings, "SELECT string_agg(pg_get_functiondef(p.oid), ';' ORDER BY p.proname) FROM pg_catalog.pg_proc p WHERE p.pronamespace = 'public'::regnamespace "
		                         "AND NOT EXISTS (SELECT 1 FROM pg_catalog.pg_depend d WHERE d.classid = 'pg_catalog.pg_proc'::regclass AND d.objid = p.oid AND d.deptype = 'e')");
	}

	void WorkTests()
	{
		Run("database manager: a database is made, copied, backed up, brought back and removed, with its people and files", []
		{
			if (!OnPostgres())
			{
				CHECK_ERROR("PostgreSQL", Core::MakeDatabase("host=127.0.0.1 port=1", "x"));
				Skip("databases are PostgreSQL's");
				return;
			}
			FAcme Of;
			FManagedWorld& World = Of.World;
			MakeOne(Of);
			const Server::FHeaders Boss = Of.EnterAt("acme");
			Of.AddPartner("acme", Boss);
			Of.File = Of.Post("acme", "/api/files", {{"name", "a.txt"}, {"size", 5}}, Boss)["id"];
			CHECK_EQ(World.Send("acme.localhost", "POST", "/api/files/" + std::to_string(Of.File) + "/0", "bytes", Boss, "application/octet-stream").Status, 200);

			// What waits here is this database's to do, and not a copy's nor that of one brought back.
			Core::FPostgresConnection(World.AsUser() + " dbname=" + Of.Acme).RunStatement("INSERT INTO public.ir_job (id, name, state, nextcall, model_name, method_name, saves_as_it_goes) VALUES (1000000, 'Waits', 'waiting', now() + interval '9 days', 'ir.job', '_none', false)", "adding a job");
			const auto JobIn = [&](const std::string& Database)
			{
				Core::FPostgresConnection At(World.AsUser() + " dbname=" + Database);
				const Core::FQueryResult Found = At.RunPrepared("SELECT state FROM public.ir_job WHERE id = 1000000", {}, "reading a job");
				return std::string(PQntuples(Found.get()) == 1 ? PQgetvalue(Found.get(), 0, 0) : "none");
			};

			// A silent copy: the same people, records and files, and from then on its own. What a server cut off left goes first.
			const std::string Left = "making " + Core::Crypto::Hex(Core::Crypto::RandomBytes(8));
			Core::MakeDatabase(World.AsUser(), Left);
			{ // a restore, whose user a backup gave another password (513)
				Core::FPostgresConnection Super(Program().Postgres);
				Super.RunStatement("ALTER ROLE " + Super.QuotedName(World.Restoring) + " PASSWORD 'theirs'", "playing a restore that was cut off");
			}
			CHECK(IsPassword(PasswordKept(World.Restoring), "theirs"));
			CHECK_EQ(World.Do("duplicate", {{"database", Of.Acme}, {"name", Of.Copy}, {"silent", true}}).at("problem"), "");
			CHECK(World.AllOfUser() == (FStrings{Of.Acme, Of.Copy}));
			CHECK(!IsPassword(PasswordKept(World.Restoring), "theirs"));
			const Server::FHeaders AtCopy = Of.EnterAt("copy");
			CHECK(Of.Partners("copy", AtCopy) == 1 && Of.Content("copy", AtCopy) == "bytes");
			int BroughtFolders = 0;
			int OwnFolders = 0; // the source's folder in the copy's is the copy's alone, which is said there; its own is not said so
			for (const std::string& One : PlacesOf(World, Of.Copy))
			{
				++(FileSystem::exists(World.Own.Path / "filestore" / Of.Copy / One / Core::CopiedNote) ? BroughtFolders : OwnFolders);
			}
			CHECK(BroughtFolders == 1 && OwnFolders == 1);
			CHECK(Of.IsSilent("copy", AtCopy) && !Of.IsSilent("acme", Boss));
			CHECK(JobIn(Of.Copy) == "stopped" && JobIn(Of.Acme) == "waiting");
			Of.AddPartner("copy", AtCopy);
			CHECK(Of.Partners("copy", AtCopy) == 2 && Of.Partners("acme", Boss) == 1);

			// A backup, fetched by who has a word for it: given to a pass alone, good for once and for a minute (556).
			CHECK_EQ(World.Do("backup", {{"database", "none"}, {"files", true}}).at("error").at("message"), "there is no database called none");
			{ // while another server changes databases, none is backed up (F26)
				Databases::FManagerState Elsewhere(World.Work.Options);
				const Databases::FDatabasesTurn Other(Elsewhere, "copy", "theirs", std::chrono::hours(1), Core::Crypto::Sha256Hex(World.Work.Options.MasterPassword)); // of the same installation: told by name
				CHECK(Has(World.Do("backup", {{"database", Of.Acme}, {"files", true}}).at("error").at("message").get<std::string>(), "one thing at a time: theirs"));
			}
			HalfRenamed(World.AsUser() + " dbname=" + Of.Acme);
			SetVariable("PGSSLMODE", "verify-full"); // pg_dump connects as the settings say, not as a variable does (516)
			const auto Began = std::chrono::steady_clock::now();
			const FJsonDoc Made = World.Do("backup", {{"database", Of.Acme}, {"files", true}});
			SetVariable("PGSSLMODE", "");
			CHECK_EQ(Made["problem"], "");
			CHECK(Made["done"] == Made["of"] && Made["of"] == Made["backup"]["size"]); // what was said last: all of it kept
			CHECK(!Made["backup"].contains("link") && World.Send("localhost", "POST", "/api/databases/word", "{}", World.Key).Status == 401);
			const auto Word = [&]
			{ return World.Ask("localhost", "POST", "/api/databases/word", FJsonDoc::object()).at("word").get<std::string>(); };
			const std::string Once = Word();
			const std::string Late = Word();
			CHECK_EQ(World.Send("localhost", "GET", std::string(Server::BackupFetchPath) + "?word=" + Once, "", World.Key).Status, 401); // in no address
			const Server::FReply Fetched = World.Fetch(Once);
			CHECK_EQ(World.Fetch(Once).Status, 404);
			CHECK(Fetched.Status == 200 && Fetched.Body.size() == Made["backup"]["size"].get<size_t>() && Has(Fetched.Header("Content-Disposition"), Of.Acme + "_"));
			// It lasts an hour, then is let go of further down. What this computer took until here counts too, however long that was (864).
			const auto Took = std::chrono::duration_cast<std::chrono::minutes>(std::chrono::steady_clock::now() - Began);
			const std::chrono::minutes Later = std::max(std::chrono::minutes(2), std::chrono::minutes(55) - Took);
			World.Manager->MoveClockForTests(Later);
			CHECK_EQ(World.Fetch(Late).Status, 404); // its minute is over
			CHECK(World.Fetch().Body == Fetched.Body);
			World.Manager->MoveClockForTests(-Later);

			// Removed only when its name is typed again; then nothing of it is left, and the copy has files of its own.
			CHECK(Has(World.Do("remove", {{"database", Of.Acme}, {"name", "acme"}}).at("error").at("message").get<std::string>(), "nothing was removed"));
			CHECK_EQ(World.Do("remove", {{"database", Of.Acme}, {"name", Of.Acme}}).at("problem"), "");
			CHECK(!FileSystem::exists(World.Own.Path / "filestore" / Of.Acme) && World.AllOfUser() == FStrings{Of.Copy});
			CHECK_EQ(Of.Content("copy", AtCopy), std::string("bytes"));

			// Brought back under another name.
			const FJsonDoc Wish = {{"name", Of.Back}, {"copy", false}, {"silent", false}};
			const auto Restore = [&](const std::string& Upload)
			{
				FJsonDoc With = Wish;
				With["upload"] = Upload;
				return World.Do("restore", With);
			};
			CHECK(Has(Restore("guess")["error"]["message"].get<std::string>(), "not arrived whole"));
			const std::string Half = World.Ask("localhost", "POST", "/api/databases/upload", {{"size", 10}}).at("id");
			CHECK_EQ(World.Send("localhost", "POST", "/api/databases/upload/" + Half + "/0", "012345", World.Pass, "application/octet-stream").Status, 200);
			CHECK(Has(Restore(Half)["error"]["message"].get<std::string>(), "not arrived whole"));
			for (const FJsonDoc& Copy : {FJsonDoc("yes"), FJsonDoc()})
			{
				FJsonDoc With = Wish;
				With["upload"] = Half;
				With.erase("copy");
				if (!Copy.is_null())
				{
					With["copy"] = Copy;
				}
				CHECK(Has(World.Do("restore", With).at("error").at("message").get<std::string>(), "\"copy\" has to be true or false"));
			}
			CHECK(Has(Restore(Of.Upload("no backup"))["problem"].get<std::string>(), "not a zip"));
			// Records PostgreSQL cannot read: said, and nothing of them is left, the files neither.
			const FileSystem::path Bad = World.Own.Path / "bad.zip";
			WriteZip(Bad, {{"manifest.json", R"({"strata_backup": 1})"}, {"records.dump", "no dump"}, {"filestore/ab/ab" + std::string(62, '1'), "f"}});
			const std::string Unread = Restore(Of.Upload(TextOf(Bad)))["problem"];
			CHECK(Has(Unread, "pg_restore did not go well") && !Has(Unread, "pg_restore:")); // its own words go to the log (463)
			std::vector<std::string> Folders;
			for (const FileSystem::directory_entry& One : FileSystem::directory_iterator(World.Own.Path / "filestore"))
			{
				Folders.push_back(Core::Utf8Of(One.path().filename()));
			}
			CHECK(Folders == std::vector<std::string>{Of.Copy});
			CHECK(World.AllOfUser() == FStrings{Of.Copy});
			CHECK_EQ(Restore(Of.Upload(Fetched.Body))["problem"], "");
			const Server::FHeaders AtBack = Of.EnterAt("back");
			CHECK(Of.Partners("back", AtBack) == 1 && Of.Content("back", AtBack) == "bytes" && !Of.IsSilent("back", AtBack));
			CHECK_EQ(JobIn(Of.Back), "stopped");
			CHECK_EQ(AskedOf(World.AsUser() + " dbname=" + Of.Back, "SELECT concat_ws(' ', old_word, new_word) FROM public.half_renamed"), "kept kept");
			CHECK_EQ(FunctionsIn(World.AsUser() + " dbname=" + Of.Back), FunctionsIn(World.AsUser() + " dbname=" + Of.Copy));

			// Who did what stands in the log, and no secret of theirs.
			CHECK_EQ(EnterWith(*World.Manager, "a wrong guess").Status, 403);
			for (const std::string& Happened : FStrings{"entered", "gave a wrong master password", "asked for: duplicate " + Of.Acme + " as " + Of.Copy, "done: backup " + Of.Acme, "was sent the backup " + Of.Acme + "_",
			                                            "asked for: remove " + Of.Acme, "done: remove " + Of.Acme, "not done: restore " + Of.Back + ": ", "done: restore " + Of.Back})
			{
				CHECK(World.WroteDown(Happened));
			}
			for (const std::string& Line : World.Written) // nothing is under way that writes more
			{
				CHECK(!Has(Line, Master) && !Has(Line, "a wrong guess") && !Has(Line, Once) && !Has(Line, World.Pass.back().second.substr(7)));
			}

			// The backup made is fetched for an hour, and what was sent for six after its use; then nothing of them is left.
			const auto Passing = [&]
			{ return std::ranges::count_if(FileSystem::recursive_directory_iterator(World.Own.Path / "passing"), [](const FileSystem::directory_entry& One)
			  { return One.is_regular_file(); }); };
			CHECK(Passing() > 0);
			// Only the backup of the last piece of work is offered: a word for an earlier one is not given.
			CHECK(Has(World.Ask("localhost", "POST", "/api/databases/word", FJsonDoc::object()).at("error").at("message").get<std::string>(), "this backup is not kept any more"));
			World.Manager->MoveClockForTests(std::chrono::minutes(61));
			World.Manager->MoveClockForTests(std::chrono::hours(6));
			CHECK(Passing() > 0); // let go of by the next request that comes with a pass
			World.EnterManager();
			CHECK(World.Ask("localhost", "GET", "/api/databases")["databases"].size() == 2);
			CHECK_EQ(Passing(), 0);
		});
		Run("database manager: one thing at a time; what is refused for it changes nothing about how long a backup sent is kept", []
		{
			if (!OnPostgres())
			{
				CHECK_ERROR("PostgreSQL", Core::MakeDatabase("host=127.0.0.1 port=1", "x")); // there is nothing to hold a piece of work with
				Skip("databases are PostgreSQL's");
				return;
			}
			FAcme Of;
			FManagedWorld& World = Of.World;
			Core::MakeDatabase(World.AsUser(), Of.Acme);
			World.Servers->Refresh();
			Core::FPostgresConnection Holder(World.AsUser() + " dbname=" + Of.Acme); // pg_dump waits for whoever has a table to himself
			Holder.RunStatement("CREATE TABLE public.held (id integer)", "making a table");
			Holder.RunStatement("BEGIN", "holding a table");
			Holder.RunStatement("LOCK TABLE public.held IN ACCESS EXCLUSIVE MODE", "holding a table");
			const std::string Upload = Of.Upload("no backup");
			const auto Looking = std::make_unique<Databases::FManagerState>(World.Work.Options);
			CHECK_EQ(World.Send("localhost", "POST", "/api/databases/backup", FJsonDoc{{"database", Of.Acme}, {"files", false}, {"master", Master}}.dump(), World.Pass).Status, 202);
			const auto Restore = [&]
			{
				World.EnterManager();
				return World.Do("restore", {{"upload", Upload}, {"name", Of.Back}, {"copy", false}, {"silent", false}}).at("error").at("message").get<std::string>();
			};
			// Hours later the turn is still that server's, which renews it every ten seconds.
			const auto WaitUntilHeld = [&]
			{
				CHECK(WaitFor(std::chrono::minutes(10), [&]
				{ return Databases::ReadWork(*Looking).bGoing; }));
			};
			const auto Later = [&](std::chrono::minutes By)
			{
				World.Manager->MoveClockForTests(By);
				Looking->MoveClockForTests(By);
				WaitUntilHeld();
			};
			Later(std::chrono::hours(5));
			CHECK(Has(Restore(), "one thing at a time"));
			Later(std::chrono::minutes(61));
			CHECK(Has(Restore(), "not arrived whole")); // six hours after its last piece it is gone, as if nobody had asked
			Holder.RunStatement("ROLLBACK", "letting go of a table");
			CHECK(WaitFor(std::chrono::minutes(10), [&]
			{ return World.Ask("localhost", "GET", "/api/databases")["work"].contains("backup"); }));
			CHECK_EQ(World.Ask("localhost", "GET", "/api/databases")["work"]["problem"], "");
		});
		Run("database manager: a database removed takes its files in a bucket along, unless another still reads them, which is said", []
		{
			if (!OnPostgres())
			{
				Skip("databases are PostgreSQL's");
				return;
			}
			FManagedWorld World;
			Pretend::FBucketHouse House;
			Databases::FWorkSetup Setup = World.Work;
			Setup.Options.Bucket = House.Place();
			// Servers that know the databases made here and serve none: they hold Strata's settings only.
			FStrings Made;
			Databases::FServersSetup const Serving{.Program = StrataProgram(), .Words = [](const std::string&)
			{ return FStrings{"serves nothing"}; }};
			Databases::FDatabaseServers Servers(Serving, [&]
			{ return Made; });
			Databases::FManagerState State(Setup.Options);
			Databases::FDatabasesTurn Turn(State, "remove", "", std::chrono::hours(1));
			const Databases::FDatabaseWork Work(Setup, Servers, Turn);
			const std::string Key(64, 'a');
			// A database as Strata leaves it: where it says its files are, its name in the bucket marked by it or not, and a file there.
			const auto Make = [&](const std::string& Name, const std::string& Own, const std::string& Before, const std::string& Home, bool bMarked, bool bCertain = true)
			{
				Core::MakeDatabase(World.AsUser(), Name);
				Made.push_back(Name);
				Core::FPostgresConnection Connection(Server::ConnectionOf(Setup.Options, Name));
				Connection.RunStatement("CREATE TABLE public.ir_config_parameter (key text, value text)", "making the settings");
				Core::FParams Said;
				for (const std::string& One : {Own, Before, Home})
				{
					Said.Push(One);
				}
				(void)Connection.RunPrepared("INSERT INTO public.ir_config_parameter VALUES ('database.uuid', $1), ('database.files_before', $2), ('database.files_home', $3)", Said, "saying where the files are");
				const Core::FFilesPlace Kept = MustBeThere(Core::ReadFilesPlace(Server::ConnectionOf(Setup.Options, Name)));
				Core::FParams Claim;
				Claim.Push(Core::FPlaceClaim{.Word = "word", .Next = "", .Run = bCertain ? Kept.Running : "an earlier run", .Since = 0}.Text());
				(void)Connection.RunPrepared("INSERT INTO public.ir_config_parameter VALUES ('database.files_claim', $1)", Claim, "saying whose the files are");
				if (bMarked)
				{
					House.Set(Own + "/database", {.Bytes = Kept.Fingerprint + "\nword", .Written = 100});
				}
				House.Set(Own + "/" + Key + "/000000000000", {.Bytes = "bytes of " + Name, .Written = 100});
			};
			const auto Id = [](int Number)
			{ return std::format("{:036}", Number); };
			const auto Remove = [&](const std::string& Name)
			{
				std::string Said;
				try
				{
					Servers.Refresh();
					Work.Remove(Name);
				}
				catch (const std::exception& Problem)
				{
					Said = Problem.what();
				}
				std::erase(Made, Name);
				return Said;
			};
			const auto Left = [&](int Number)
			{ return std::ranges::count_if(House.All(), [&](const auto& One)
			  { return One.first.starts_with(Id(Number) + "/"); }); };
			const std::string Lone = World.Before + "lone";
			const std::string Source = World.Before + "source";
			const std::string Unopened = World.Before + "unopened";
			const std::string Waiting = World.Before + "waiting";
			const std::string Done = World.Before + "done";
			const std::string Copying = World.Before + "copying";
			const std::string Copied = World.Before + "copied";
			Make(Lone, Id(1), "", "bucket the-bucket", true);
			const std::string Odd = World.Before + "odd";
			Make(Odd, "x", "", "", true); // what no database's id is: never asked of the bucket
			House.Set(Id(1) + "-more/" + Key, {.Bytes = "somebody else's", .Written = 100});
			Make(Source, Id(2), "", "bucket the-bucket", true);
			Make(Unopened, Id(2), "", "bucket the-bucket", false); // a copy not yet opened: the name it says is the other's
			Make(Waiting, Id(3), "", "bucket the-bucket", true);
			Make(Copying, Id(4), Id(9) + "," + Id(3), "bucket the-bucket", true); // it came from Waiting, and was told the files were home
			Make(Done, Id(5), "", "bucket the-bucket", true);
			Make(Copied, Id(6), Id(5), "bucket the-bucket " + Id(6), true);
			// One whose removal was cut off reads nothing any more, and cannot be asked where its files are.
			const std::string Gone = World.Before + "gone";
			Core::MakeDatabase(World.AsUser(), Gone);
			MarkHalfRemoved(Gone);

			CHECK_EQ(Remove(Odd), "");
			CHECK(House.All().contains("x/database"));
			// Nothing else is there: all of it goes, and nothing of others.
			const size_t Before = House.All().size();
			CHECK_EQ(Remove(Lone), "");
			CHECK(Left(1) == 0 && House.All().size() == Before - 2);
			// A copy that was not opened yet would lose its files: they are kept, and that is said.
			const std::string KeptForUnopened = Remove(Source);
			CHECK(Has(KeptForUnopened, Id(2) + "/") && Has(KeptForUnopened, Unopened) && Left(2) == 2);
			CHECK_EQ(Remove(Unopened), ""); // the name was never its own: nothing of it is there
			CHECK_EQ(Left(2), 2);
			// A copy that has not brought all its files over yet: the same.
			const std::string KeptForCopying = Remove(Waiting);
			CHECK(Has(KeptForCopying, Id(3) + "/") && Has(KeptForCopying, Copying) && Left(3) == 2);
			// One that has: then they go.
			CHECK_EQ(Remove(Done), "");
			CHECK(Left(5) == 0 && Left(6) == 2 && Left(4) == 2);
			CHECK_EQ(Remove(Gone), "");
			CHECK(World.AllOfUser() == (FStrings{Copied, Copying}));
			// One that cannot be told from a copy of the whole server yet, and one that a copy elsewhere reads: they stay, and why.
			const std::string Restarted = World.Before + "restarted";
			const std::string Read = World.Before + "read";
			const std::string Reader = World.Before + "reader";
			Make(Restarted, Id(8), "", "bucket the-bucket", true, false);
			const FileSystem::path OfRestarted = Databases::FilesOf(Setup.Options, Restarted);
			const FileSystem::path OfRead = Databases::FilesOf(Setup.Options, Read);
			WriteText(OfRestarted / Id(8) / "database", "a mark, and no files");
			const std::string KeptForNow = Remove(Restarted);
			CHECK(!Has(KeptForNow, "Others are in") && !FileSystem::exists(OfRestarted)); // a new one may have the name
			CHECK(Has(KeptForNow, "three hours") && Has(KeptForNow, Id(8) + "/") && Left(8) == 2);
			Make(Read, Id(10), "", "bucket the-bucket", true);
			House.Set(Id(10) + "/reading-" + Id(11), {.Bytes = "a copy", .Written = 100});
			WriteText(OfRead / Id(10) / "aa" / Key, "not brought yet");
			const std::string KeptForReader = Remove(Read);
			CHECK(Has(KeptForReader, "still reads files there") && Left(10) == 3);
			CHECK(Has(KeptForReader, "Others are in filestore/" + Read + " in data_dir") && FileSystem::exists(OfRead / Id(10) / "aa" / Key));
			// A copy of the whole server that was given a bucket and the first's data_dir: the files there are the first's.
			const std::string Shared = World.Before + "shared";
			Make(Shared, Id(14), "", "bucket the-bucket", true);
			const FileSystem::path OfFirst = Databases::FilesOf(Setup.Options, Shared) / Id(14);
			WriteText(OfFirst / "database", "the first's\nword");
			WriteText(OfFirst / "aa" / Key, "the first's");
			const std::string KeptForFirst = Remove(Shared);
			CHECK(Has(KeptForFirst, "filestore/" + Shared + " in data_dir: under " + Id(14)) && FileSystem::exists(OfFirst / "aa" / Key) && Left(14) == 0);
			// A copy that has all there is, though one of its files is lost, holds nothing back.
			const std::string Lossy = World.Before + "lossy";
			const std::string SourceOfLossy = World.Before + "lossysource";
			Make(Lossy, Id(12), Id(13), "bucket the-bucket", true);
			Make(SourceOfLossy, Id(13), "", "bucket the-bucket", true);
			{
				Core::FPostgresConnection Connection(Server::ConnectionOf(Setup.Options, Lossy));
				Core::FParams Apart;
				Apart.Push(Id(12));
				(void)Connection.RunPrepared("INSERT INTO public.ir_config_parameter VALUES ('database.files_apart', $1)", Apart, "saying that it reads nothing else");
			}
			CHECK_EQ(Remove(SourceOfLossy), "");
			CHECK_EQ(Left(13), 0);
			CHECK_EQ(Remove(Lossy), "");
			Make(Reader, Id(11), Id(10), "bucket the-bucket " + Id(11), true);
			CHECK_EQ(Remove(Reader), "");
			CHECK(Left(11) == 0 && Left(10) == 2 && !House.All().contains(Id(10) + "/reading-" + Id(11))); // it reads none any more
			// What a server cut off left goes with its files.
			const std::string Half = "making " + Core::Crypto::Hex(Core::Crypto::RandomBytes(8));
			Make(Half, Id(7), "", "", true);
			const std::string HalfGone = "making " + Core::Crypto::Hex(Core::Crypto::RandomBytes(8));
			Core::MakeDatabase(World.AsUser(), HalfGone);
			MarkHalfRemoved(HalfGone);
			CHECK_ERROR("no database called", Work.Copy(World.Before + "none", World.Before + "new", true));
			CHECK(Left(7) == 0 && World.AllOfUser() == (FStrings{Copied, Copying}));
			House.Refuses = 403;
			const std::string Away = Remove(Copied);
			CHECK(Has(Away, "the database is gone") && Has(Away, Id(6) + "/") && Left(6) == 2);
			CHECK_EQ(House.Unsigned(), 0);
			House.Refuses = 0;
			// One that cannot be read (left half removed, or closed to Strata's user) may read another's files: they are kept, and
			// it is removed all the same, with what it may have in the bucket kept, and that is said.
			const std::string Closed = World.Before + "closed";
			Make(Closed, Id(16), "", "bucket the-bucket", true);
			Core::FPostgresConnection Super(Program().Postgres);
			Super.RunStatement("ALTER DATABASE " + Super.QuotedName(Closed) + " CONNECTION LIMIT 0", "closing a database");
			const std::string KeptForClosed = Remove(Copying);
			CHECK(Has(KeptForClosed, Id(4) + "/") && Has(KeptForClosed, Closed) && Left(4) == 2);
			const std::string Unread = Remove(Closed);
			CHECK(Has(Unread, "the database is gone") && Has(Unread, "could not be read") && Left(16) == 2 && World.AllOfUser().empty());
			// With the files in a folder, the same: they stay under its name, and where data_dir is on this computer is not said.
			Setup.Options.Bucket = {};
			const std::string Shut = World.Before + "shut";
			Make(Shut, Id(15), "", "", false);
			const FileSystem::path OfShut = Databases::FilesOf(Setup.Options, Shut) / Id(15) / "aa" / Key;
			WriteText(OfShut, "bytes");
			Super.RunStatement("ALTER DATABASE " + Super.QuotedName(Shut) + " CONNECTION LIMIT 0", "closing a database");
			const std::string KeptInFolder = Remove(Shut);
			CHECK(Has(KeptInFolder, "files are kept in filestore/" + Shut + " in data_dir: under " + Id(15)) && !Has(KeptInFolder, Core::Utf8Of(World.Own.Path)));
			CHECK(FileSystem::exists(OfShut) && World.AllOfUser().empty());
			// And where they lie in the folder itself, from before there were places.
			const std::string Older = World.Before + "older";
			Make(Older, Id(17), "", "", false);
			const FileSystem::path OfOlder = Databases::FilesOf(Setup.Options, Older) / "aa" / Key;
			WriteText(OfOlder, "bytes");
			Super.RunStatement("ALTER DATABASE " + Super.QuotedName(Older) + " CONNECTION LIMIT 0", "closing a database");
			CHECK(Has(Remove(Older), "files are kept in filestore/" + Older + " in data_dir: whether") && FileSystem::exists(OfOlder));
		});
		Run("database manager: a new database is named once nobody is in it, and one whose naming answer was lost is found named, with its files (T3, T4)", []
		{
			if (!OnPostgres())
			{
				Skip("databases are PostgreSQL's");
				return;
			}
			FManagedWorld World;
			FStrings Made;
			Databases::FServersSetup const Serving{.Program = StrataProgram(), .Words = [](const std::string&)
			{ return FStrings{"serves nothing"}; }};
			Databases::FDatabaseServers Servers(Serving, [&]
			{ return Made; });
			Databases::FWorkSetup Setup = World.Work;
			Databases::FManagerState State(Setup.Options);
			const std::string Password = "a good one 4711";
			// Somebody in the database while it is to be named: it is asked again once they left, told of each refusal.
			std::promise<void> Refused;
			bool bTold = false;
			Setup.WhenBusy = [&](const std::string&)
			{
				if (!std::exchange(bTold, true))
				{
					Refused.set_value();
				}
			};
			std::jthread Inside([&]
			{
				Core::FPostgresConnection Looking(Program().Postgres);
				Core::FParams Owner;
				Owner.Push(World.User);
				std::string Making;
				std::ignore = WaitFor(std::chrono::minutes(10), [&]
				{
					const Core::FQueryResult Found = Looking.RunPrepared("SELECT datname FROM pg_catalog.pg_database WHERE datname LIKE 'making %' AND datdba = (SELECT oid FROM pg_catalog.pg_roles WHERE rolname = $1)", Owner, "looking for the database being made");
					Making = PQntuples(Found.get()) ? PQgetvalue(Found.get(), 0, 0) : "";
					return !Making.empty();
				});
				const Core::FPostgresConnection In(Program().Postgres + " dbname='" + Making + "'");
				std::ignore = IsDoneWithin(std::chrono::minutes(10), Refused.get_future());
			});
			{
				Databases::FDatabasesTurn Turn(State, "create", "held", std::chrono::hours(1));
				Databases::FDatabaseWork(Setup, Servers, Turn).Create(World.Before + "held", "boss", Password);
			}
			Inside.join();
			CHECK(bTold && World.AllOfUser() == FStrings{World.Before + "held"} && FileSystem::exists(Databases::FilesOf(Setup.Options, World.Before + "held")));
			// The naming took, and its answer was lost: the database is found named, its files beside it.
			Setup.WhenBusy = {};
			Setup.AfterNamed = Throwing(FError("the connection was lost"));
			{
				Databases::FDatabasesTurn Turn(State, "create", "lost", std::chrono::hours(1));
				Databases::FDatabaseWork(Setup, Servers, Turn).Create(World.Before + "lost", "boss", Password);
			}
			CHECK(World.AllOfUser() == (FStrings{World.Before + "held", World.Before + "lost"}) && FileSystem::exists(Databases::FilesOf(Setup.Options, World.Before + "lost")));
			// Somebody else who uses data_dir made files under the name meanwhile, or deleted those brought for the database: it is
			// not made, and theirs stay.
			Setup.AfterNamed = {};
			const std::string Held = World.Before + "held";
			const std::string Bare = World.Before + "bare";
			const std::string Key = "ab" + std::string(62, '1');
			const FileSystem::path OfBare = Databases::FilesOf(Setup.Options, Bare);
			std::function<void(const std::string&)> Meanwhile;
			Setup.Words = [&, Words = Setup.Words](const std::string& Making)
			{
				Meanwhile(Making);
				return Words(Making);
			};
			Meanwhile = [&](const std::string&)
			{ WriteText(OfBare / "theirs", "x"); };
			{
				Databases::FDatabasesTurn Turn(State, "create", "bare", std::chrono::hours(1));
				CHECK_ERROR("files of another database called " + Bare, Databases::FDatabaseWork(Setup, Servers, Turn).Create(Bare, "boss", Password));
			}
			CHECK(FileSystem::exists(OfBare / "theirs") && World.AllOfUser() == (FStrings{Held, World.Before + "lost"}));
			FileSystem::remove_all(OfBare);
			WriteText(Databases::FilesOf(Setup.Options, Held) / "ab" / Key, "bytes");
			Made = {Held};
			Servers.Refresh();
			Meanwhile = [&](const std::string& Making)
			{ FileSystem::remove_all(Databases::FilesOf(Setup.Options, Making)); };
			{
				Databases::FDatabasesTurn Turn(State, "duplicate", "bare", std::chrono::hours(1));
				CHECK_ERROR("not in data_dir any more", Databases::FDatabaseWork(Setup, Servers, Turn).Copy(Held, Bare, true));
			}
			CHECK(!FileSystem::exists(OfBare) && FileSystem::exists(Databases::FilesOf(Setup.Options, Held) / "ab" / Key) && World.AllOfUser() == (FStrings{Held, World.Before + "lost"}));
			// A database named otherwise since is not removed under its old name, nor said to be gone.
			const std::string Old = World.Before + "old";
			const std::string New = World.Before + "new";
			const int64_t Number = Core::MakeDatabase(World.AsUser(), Old);
			Core::FPostgresConnection Naming(World.AsUser());
			Naming.RunStatement("ALTER DATABASE " + Naming.QuotedName(Old) + " RENAME TO " + Naming.QuotedName(New), "naming it otherwise");
			CHECK(!Core::RemoveDatabase(World.AsUser(), Old, Number, std::chrono::seconds(0)));
			CHECK(Core::NumberOfDatabase(World.AsUser(), New) == Number);
		});
		Run("database manager: files another program has open are moved once it lets go, and are not left in the place of a database that was not made (895)", []
		{
			if (!OnPostgres())
			{
				Skip("databases are PostgreSQL's");
				return;
			}
			const FManagedWorld World;
			Databases::FDatabaseServers Servers({.Program = StrataProgram(), .Words = [](const std::string&)
			{ return FStrings{"serves nothing"}; }},
			                                    []() noexcept
			{ return FStrings(); });
			Databases::FWorkSetup Setup = World.Work;
			Databases::FManagerState State(Setup.Options);
			const auto Create = [&](const std::string& Name)
			{
				Databases::FDatabasesTurn Turn(State, "create", Name, std::chrono::hours(1));
				Databases::FDatabaseWork(Setup, Servers, Turn).Create(Name, "boss", "a good one 4711");
			};
			const auto Held = Throwing<void>(FileSystem::filesystem_error("held open", std::make_error_code(std::errc::permission_denied)));
			const std::string Late = World.Before + "late";
			const std::string Never = World.Before + "never";
			const std::string Taken = World.Before + "taken";
			int Moves = 0;
			int Told = 0;
			Setup.WhenBusy = [&](const std::string&) noexcept
			{ ++Told; };
			Setup.MoveFolder = [&](const FileSystem::path& From, const FileSystem::path& To)
			{
				if (Moves++ < 2)
				{
					Held();
				}
				FileSystem::rename(From, To);
			};
			Create(Late);
			CHECK(Moves > 2 && Told >= 2 && World.AllOfUser() == FStrings{Late} && FileSystem::exists(Databases::FilesOf(Setup.Options, Late)));

			// Moved, and then the name is refused, once, and nothing can be moved back.
			const auto Patience = Setup.RemovalPatience;
			Setup.Words = [&, Words = Setup.Words](const std::string& Making)
			{
				Setup.RemovalPatience = std::chrono::seconds(0); // the naming comes next
				return Words(Making);
			};
			std::function<void(const FileSystem::path& From)> Moved;
			Setup.MoveFolder = [&](const FileSystem::path& From, const FileSystem::path& To)
			{
				if (Core::Utf8Of(To.filename()).starts_with("making "))
				{
					Held();
				}
				FileSystem::rename(From, To);
				Moved(From);
			};
			std::unique_ptr<Core::FPostgresConnection> Inside;
			Setup.WhenBusy = [&](const std::string&) noexcept
			{
				Inside.reset();
				Setup.RemovalPatience = Patience; // of what clears it away
			};
			Moved = [&](const FileSystem::path& From)
			{ Inside = std::make_unique<Core::FPostgresConnection>(Program().Postgres + " dbname='" + Core::Utf8Of(From.filename()) + "'"); };
			CHECK_ERROR("is in use by", Create(Never));
			CHECK(World.AllOfUser() == FStrings{Late} && Databases::WhyNotNew(Setup.Options, Never).empty()); // it can be tried again

			// Refused because there is one of that name by now, whose files may be among them: they stay.
			Moved = [&](const FileSystem::path&)
			{ Core::MakeDatabase(World.AsUser(), Taken); };
			CHECK_ERROR("naming a database", Create(Taken));
			CHECK(World.AllOfUser() == (FStrings{Late, Taken}) && FileSystem::exists(Databases::FilesOf(Setup.Options, Taken)));

			// Named, and only the answer is lost, with no patience left to ask again: it is made, and nobody is told otherwise.
			const std::string Lost = World.Before + "lost";
			Moved = [](const FileSystem::path&) noexcept {};
			Setup.AfterNamed = Throwing<void>(FError("the answer was lost"));
			Create(Lost);
			CHECK(World.AllOfUser() == (FStrings{Late, Lost, Taken}) && FileSystem::exists(Databases::FilesOf(Setup.Options, Lost)));
		});
		Run("database manager: two servers answer for one another: a backup made on one is fetched from the other, one sent to both is brought back by the other, and the first sees it (389)", []
		{
			if (!KeepsInPostgres())
			{
				return;
			}
			FAcme Of;
			FManagedWorld& World = Of.World;
			FOtherServer const Other(World);
			MakeOne(Of);
			const FJsonDoc Made = World.Do("backup", {{"database", Of.Acme}, {"files", false}});
			CHECK_EQ(Made["problem"], "");
			// A word the one gives fetches it from the other.
			const Server::FReply Listed = Other.Send("GET", "/api/databases", "", World.Pass);
			CHECK_EQ(Listed.Status, 200);
			const FJsonDoc There = JsonOf(Listed).at("work");
			CHECK(There["what"] == "backup" && !There["going"] && There["backup"] == Made["backup"] && !There.contains("longest"));
			const std::string Word = World.Ask("localhost", "POST", "/api/databases/word", FJsonDoc::object()).at("word");
			const Server::FReply Fetched = Other.Send("POST", Server::BackupFetchPath, "word=" + Word, World.Key, "application/x-www-form-urlencoded");
			CHECK(Fetched.Status == 200 && Fetched.Body.size() == Made["backup"]["size"].get<size_t>());
			CHECK_EQ(World.Fetch(Word).Status, 404);
			// Sent half to one and half to the other, and brought back by the other.
			const size_t Half = Fetched.Body.size() / 2;
			const std::string Sent = World.Ask("localhost", "POST", "/api/databases/upload", {{"size", Fetched.Body.size()}})["id"];
			CHECK_EQ(World.Send("localhost", "POST", "/api/databases/upload/" + Sent + "/0", Fetched.Body.substr(0, Half), World.Pass, "application/octet-stream").Status, 200);
			CHECK_EQ(Other.Send("POST", "/api/databases/upload/" + Sent + "/" + std::to_string(Half), Fetched.Body.substr(Half), World.Pass, "application/octet-stream").Status, 200);
			const FJsonDoc Asked = {{"upload", Sent}, {"name", Of.Back}, {"copy", true}, {"silent", true}, {"master", Master}};
			CHECK_EQ(Other.Send("POST", "/api/databases/restore", Asked.dump(), World.Pass).Status, 202);
			FJsonDoc Seen = World.Ask("localhost", "GET", "/api/databases")["work"];
			CHECK(Seen["what"] == "restore" && Seen["name"] == Of.Back && Seen["longest"] == World.Work.Options.RestoreSeconds);
			while (Seen["going"])
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(50));
				Seen = World.Ask("localhost", "GET", "/api/databases")["work"];
			}
			CHECK_EQ(Seen["problem"], "");
			// The first finds the database the other made when it looks again, a few seconds later at the most.
			for (const auto Until = std::chrono::steady_clock::now() + std::chrono::minutes(10); World.Send("back.localhost", "GET", "/api/session", "", {}).Status == 404 && std::chrono::steady_clock::now() < Until;)
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(200));
			}
			const Server::FHeaders AtBack = Of.EnterAt("back");
			CHECK(Of.Partners("back", AtBack) == 0 && Of.IsSilent("back", AtBack));

			// Somebody PostgreSQL does not let Strata send away is in a database: it is copied once they have left (review 7).
			std::promise<void> Refused;
			World.Work.RemovalPatience = std::chrono::minutes(10);
			bool bTold = false;
			World.Work.WhenBusy = [&](const std::string&)
			{
				if (!std::exchange(bTold, true))
				{
					Refused.set_value();
				}
			};
			{
				FOtherServer const Copying(World);
				auto Inside = std::make_unique<Core::FPostgresConnection>(Program().Postgres + " dbname=" + Of.Acme);
				CHECK_EQ(Copying.Send("POST", "/api/databases/duplicate", FJsonDoc{{"database", Of.Acme}, {"name", Of.Copy}, {"silent", true}, {"master", Master}}.dump(), World.Pass).Status, 202);
				CHECK(IsDoneWithin(std::chrono::minutes(10), Refused.get_future()));
				Inside.reset();
				CHECK(WaitFor(std::chrono::minutes(10), [&]
				{ Seen = World.Ask("localhost", "GET", "/api/databases")["work"]; return !Seen["going"].get<bool>(); }));
				CHECK_EQ(Seen["problem"], "");
			}

			// A server stopped in the middle of a piece of work ends it, and the others see why. The backup waits meanwhile for a
			// table somebody else holds, so that it cannot be done before.
			auto Holding = std::make_unique<Core::FPostgresConnection>(Program().Postgres + " dbname=" + Of.Acme);
			Holding->RunStatement("BEGIN; LOCK TABLE public.strata_app IN ACCESS EXCLUSIVE MODE", "holding a table");
			auto Stopping = std::make_unique<FOtherServer>(World);
			CHECK_EQ(Stopping->Send("POST", "/api/databases/backup", FJsonDoc{{"database", Of.Acme}, {"files", false}, {"master", Master}}.dump(), World.Pass).Status, 202);
			Stopping.reset();
			Holding.reset();
			const FJsonDoc Ended = World.Ask("localhost", "GET", "/api/databases")["work"];
			CHECK(Ended["what"] == "backup" && !Ended["going"] && Ended["problem"] == "the server was stopped" && !Ended.contains("backup"));
		});
		Run("database manager: a database that somebody is still in is removed once they have left, and the work waits for that (386)", []
		{
			if (!OnPostgres())
			{
				Skip("databases are PostgreSQL's");
				return;
			}
			const FOwnUser Owner;
			const FOwnFolder Own("removal");
			const std::string Held = Owner.Before + "held";
			Core::MakeDatabase(Owner.AsUser(), Held);
			// A superuser, whose connection the user of Strata may not end: PostgreSQL refuses to remove the database meanwhile.
			auto Inside = std::make_unique<Core::FPostgresConnection>(Program().Postgres + " dbname=" + Held);
			// It leaves once it kept the removal from being done, which is then asked again; it is told who is in it.
			std::promise<std::string> Refused;
			bool bTold = false;
			std::jthread const Leaving([&]
			{
				std::ignore = IsDoneWithin(std::chrono::minutes(10), Refused.get_future());
				Inside.reset();
			});
			CHECK_EQ(RemoveAsWork(Owner, Own.Path, Held, std::chrono::minutes(10), false, {}, [&](const std::string& Why)
			{
				if (!std::exchange(bTold, true))
				{
					Refused.set_value(Why);
				}
			}),
			         "");
			CHECK(bTold && Owner.AllOfUser().empty());
		});
		Run("database manager: a database that somebody stays in is not removed, and the work says so once its patience is spent (386)", []
		{
			if (!OnPostgres())
			{
				Skip("databases are PostgreSQL's");
				return;
			}
			const FOwnUser Owner;
			const FOwnFolder Own("removal");
			const std::string Held = Owner.Before + "held";
			Core::MakeDatabase(Owner.AsUser(), Held);
			auto Inside = std::make_unique<Core::FPostgresConnection>(Program().Postgres + " dbname=" + Held);
			const std::string Busy = "the database " + Held + " is in use by somebody PostgreSQL does not let Strata send away (the server's log says who): it was left as it is";
			CHECK(Has(RemoveAsWork(Owner, Own.Path, Held, std::chrono::seconds(0)), Busy));
			// Nor does a server that stops wait for them.
			CHECK(Has(RemoveAsWork(Owner, Own.Path, Held, std::chrono::hours(1), true), Busy));
			// Whoever removes it is told so (480), and the database is there whole.
			CHECK_ERROR(Busy, Core::RemoveDatabase(Owner.AsUser(), Held, std::nullopt, std::chrono::seconds(0)));
			CHECK(Owner.AllOfUser() == FStrings{Held});
			{ // a database of another user, which nobody is in, is no busy one: it is not asked again
				Core::FPostgresConnection Super(Program().Postgres);
				const std::string Theirs = Owner.Before + "theirs";
				Super.RunStatement("CREATE DATABASE " + Super.QuotedName(Theirs), "making a database of another user");
				CHECK_ERROR("could not carry out removing a database", Core::RemoveDatabase(Owner.AsUser(), Theirs, std::nullopt, std::chrono::seconds(0)));
				CHECK_EQ(RemoveAsWork(Owner, Own.Path, Theirs, std::chrono::seconds(0)), "there is no database called " + Theirs); // to Strata it is none
				RemoveTestDatabase(Theirs);
			}
			Core::FParams Name;
			Name.Push(Held);
			CHECK_EQ(std::string(PQgetvalue(Inside->RunPrepared("SELECT datconnlimit FROM pg_catalog.pg_database WHERE datname = $1", Name, "looking at the database").get(), 0, 0)), "-1");
			CHECK(Core::FPostgresConnection(Program().Postgres + " dbname=" + Held).IsIdle());
			// One that leaves while it is asked again is waited for: it leaves once a removal was refused, as PostgreSQL shows by
			// what was asked last on the remover's connection: who is in the database, which is asked after a refusal alone.
			Core::FParams User;
			User.Push(Owner.User);
			Core::FPostgresConnection Looking(Program().Postgres);
			const auto Refusals = [&]
			{ return std::string(PQgetvalue(Looking.RunPrepared("SELECT count(*) FROM pg_catalog.pg_stat_activity WHERE usename = $1 AND query LIKE '%string_agg(DISTINCT coalesce(usename%'", User, "looking for refused removals").get(), 0, 0)); };
			CHECK(WaitFor(std::chrono::minutes(10), [&]
			{ return Refusals() == "0"; })); // those above have gone
			std::jthread const Leaving([&]
			{
				std::ignore = WaitFor(std::chrono::minutes(10), [&]
				{ return Refusals() != "0"; });
				Inside.reset();
			});
			CHECK(Core::RemoveDatabase(Owner.AsUser(), Held, std::nullopt, std::chrono::minutes(10)));
			CHECK(Owner.AllOfUser().empty());
		});
		Run("database manager: a removal that waited acts on nothing once another server has the turn, nor on another database made under the name since (386)", []
		{
			if (!OnPostgres())
			{
				Skip("databases are PostgreSQL's");
				return;
			}
			const FOwnUser Owner;
			const FOwnFolder Own("removal");
			const std::string Held = Owner.Before + "held";
			for (const bool bTurnTaken : {false, true}) // the second keeps the turn from this user's servers
			{
				Core::MakeDatabase(Owner.AsUser(), Held);
				int64_t Made = 0;
				// The turn is held while the removal waits for it; meanwhile the database is made again, and, the second time, another
				// server has the turn, as it would once a server stood still past its lease.
				bool bWaited = false;
				const std::string Said = RemoveAsWork(Owner, Own.Path, Held, std::chrono::minutes(10), false, [&](Databases::FManagerState& State, const std::function<void()>& Ready, const std::atomic<bool>& bEnded)
				{
					const Databases::FManagerState::FConnection Holding = State.Connect();
					Holding->RunStatement("BEGIN; SELECT 1 FROM strata_manager.held FOR UPDATE", "holding the turn");
					Core::FParams Pid;
					Pid.Push(PQgetvalue(Holding->RunPrepared("SELECT pg_catalog.pg_backend_pid()::text", Core::FParams(), "asking who holds it").get(), 0, 0));
					Ready();
					Core::FPostgresConnection Looking(Program().Postgres);
					while (!bEnded && !(bWaited = PQntuples(Looking.RunPrepared("SELECT 1 FROM pg_catalog.pg_stat_activity WHERE $1::int = ANY (pg_catalog.pg_blocking_pids(pid))", Pid, "looking for who waits").get()) > 0))
					{
						std::this_thread::sleep_for(std::chrono::milliseconds(50));
					}
					if (!bWaited) // the removal did not wait for the turn: nothing is made again, and the check below fails
					{
						return;
					}
					Core::RemoveDatabase(Owner.AsUser(), Held, std::nullopt, std::chrono::minutes(10));
					Core::MakeDatabase(Owner.AsUser(), Held);
					Made = Core::NumberOfDatabase(Owner.AsUser(), Held).value_or(0);
					WriteText(Own.Path / "filestore" / Held / "kept", "of the new one");
					if (bTurnTaken)
					{
						Holding->RunStatement("UPDATE strata_manager.work SET owner = 'another server'", "taking the turn");
					}
					Holding->RunStatement("COMMIT", "holding the turn");
				});
				CHECK(bWaited && Has(Said, bTurnTaken ? "another server took the turn" : "the database " + Held + " is not the one this work was for any more: another of that name was made meanwhile"));
				CHECK(Made != 0 && Core::NumberOfDatabase(Owner.AsUser(), Held) == Made && FileSystem::exists(Own.Path / "filestore" / Held / "kept"));
				Core::RemoveDatabase(Owner.AsUser(), Held, std::nullopt, std::chrono::minutes(10));
				FileSystem::remove_all(Own.Path / "filestore" / Held);
			}
			// Nor is one named that is not the one meant.
			Core::MakeDatabase(Owner.AsUser(), Held);
			CHECK_ERROR("not the one this work made", Core::RenameDatabase(Owner.AsUser(), Held, Held + "_named", MustBeThere(Core::NumberOfDatabase(Owner.AsUser(), Held)) + 1));
			CHECK(Owner.AllOfUser() == FStrings{Held});
		});
		Run("database manager: of the files in a removed database's folder those of a copy of the whole server stay, which is said", []
		{
			if (!OnPostgres())
			{
				Skip("databases are PostgreSQL's");
				return;
			}
			FAcme Of;
			FManagedWorld& World = Of.World;
			CHECK_EQ(Of.Create(Of.Acme, Of.Password)["problem"], "");
			const Server::FHeaders Boss = Of.EnterAt("acme");
			Of.File = Of.Post("acme", "/api/files", {{"name", "a.txt"}, {"size", 5}}, Boss)["id"];
			CHECK_EQ(World.Send("acme.localhost", "POST", "/api/files/" + std::to_string(Of.File) + "/0", "bytes", Boss, "application/octet-stream").Status, 200);
			const std::string Other = std::format("{:036}", 1);
			const std::string Key(64, 'a');
			const std::string Half = World.Before + "half";
			const auto PutOther = [&](const std::string& Name) { // as a copy of the whole server with the same data_dir leaves it
				WriteText(World.Own.Path / "filestore" / Name / Other / "database", "its print\nits word");
				WriteText(World.Own.Path / "filestore" / Name / Other / "aa" / Key, "the other's");
			};
			PutOther(Of.Acme);
			CHECK_EQ(PlacesOf(World, Of.Acme).size(), size_t{2});
			const std::string Said = World.Do("remove", {{"database", Of.Acme}, {"name", Of.Acme}}).at("problem");
			CHECK(Has(Said, "the database is gone, but files are kept in filestore/" + Of.Acme + " in data_dir: under " + Other) && !Has(Said, Core::Utf8Of(World.Own.Path)));
			CHECK_EQ(Said.find("; under "), std::string::npos); // that one alone
			CHECK_EQ(PlacesOf(World, Of.Acme), FStrings{Other});
			CHECK(FileSystem::exists(Core::OfAnyLength(World.Own.Path / "filestore" / Of.Acme / Other / "aa") / Key));
			// One whose removal was cut off cannot be asked which place was its own: every marked one stays.
			Core::MakeDatabase(World.AsUser(), Half);
			MarkHalfRemoved(Half);
			PutOther(Half);
			World.Servers->Refresh();
			Databases::FManagerState State(World.Work.Options);
			Databases::FDatabasesTurn Turn(State, "remove", Half, std::chrono::hours(1));
			CHECK_ERROR("under " + Other, Databases::FDatabaseWork(World.Work, *World.Servers, Turn).Remove(Half));
			CHECK(PlacesOf(World, Half) == FStrings{Other} && World.AllOfUser().empty());
		});
		Run("database manager: a database it makes tells \u00c9 from \u00e9 whatever language PostgreSQL was set up with, and a copy keeps its source's (384)", []
		{
			if (!OnPostgres())
			{
				CHECK_ERROR("PostgreSQL", Core::MakeDatabase("host=127.0.0.1 port=1", "x"));
				Skip("databases are PostgreSQL's");
				return;
			}
			FManagedWorld World;
			const std::string Made = World.Before + "letters";
			const std::string Copy = World.Before + "lettercopy";
			Core::MakeDatabase(World.AsUser(), Made);
			Core::MakeDatabase(World.AsUser(), Copy, Made);
			const auto KnowsUnicodeCapitals = [&](const std::string& Name)
			{ return Core::MakePostgresStore(World.AsUser() + " dbname=" + Name, "")->KnowsUnicodeCapitals(); };
			CHECK(KnowsUnicodeCapitals(Made));
			Core::FPostgresConnection Connection(Program().Postgres);
			Core::FParams Named;
			Named.Push(Made);
			Named.Push(Copy);
			const Core::FQueryResult Found = Connection.RunPrepared("SELECT current_setting('server_version_num')::int >= 170000, (SELECT string_agg(datlocprovider::text, '' ORDER BY datname) "
			                                                        "FROM pg_catalog.pg_database WHERE datname IN ($1, $2))",
			                                                        Named, "reading how the databases tell capitals");
			const std::string Providers = PQgetvalue(Found.get(), 0, 1);
			CHECK_EQ(Providers, std::string(PQgetvalue(Found.get(), 0, 0)) == "t" ? std::string("bb") : Providers); // the copy first, by name
			// One made without a language knows A to Z only, and is said to; a copy of it keeps that, as its server asks.
			const std::string Plain = World.Before + "plain";
			const std::string PlainCopy = World.Before + "plaincopy";
			Core::FPostgresConnection AsOwner(World.AsUser());
			AsOwner.RunStatement("CREATE DATABASE " + AsOwner.QuotedName(Plain) + " ENCODING 'UTF8' LOCALE_PROVIDER libc LOCALE 'C' TEMPLATE template0", "making a database without a language");
			Core::MakeDatabase(World.AsUser(), PlainCopy, Plain);
			CHECK(!KnowsUnicodeCapitals(Plain) && !KnowsUnicodeCapitals(PlainCopy));
		});
	}

	void InUseAndRestoreTests()
	{
		Run("database manager: a database is copied or removed while its own user is connected to it, and removed by a superuser while anybody is, but not while another user is", []
		{
			if (!OnPostgres())
			{
				CHECK_ERROR("PostgreSQL", Core::RemoveDatabase("host=127.0.0.1 port=1", "x"));
				Skip("databases are PostgreSQL's");
				return;
			}
			FManagedWorld World;
			const std::string Held = World.Before + "held";
			Core::MakeDatabase(World.AsUser(), Held);
			{
				Core::FPostgresConnection const Own(World.AsUser() + " dbname=" + Held);
				Core::MakeDatabase(World.AsUser(), Held + "2", Held); // PostgreSQL copies none that somebody is connected to
				CHECK(World.AllOfUser().size() == 2);
				Core::RemoveDatabase(World.AsUser(), Held + "2");
			}
			{
				Core::FPostgresConnection const Own(World.AsUser() + " dbname=" + Held);
				Core::RemoveDatabase(World.AsUser(), Held);
				CHECK(World.AllOfUser().empty());
			}
			// Whether anybody is in it is PostgreSQL's to say; asking changes nothing.
			Core::MakeDatabase(World.AsUser(), Held);
			{
				const Core::FPostgresConnection Inside(Program().Postgres + " dbname=" + Held);
				CHECK_ERROR("is in use by", Core::RefuseWhileUsed(World.AsUser(), Held));
				CHECK_ERROR("is in use by", Core::MakeDatabase(World.AsUser(), Held + "2", Held));
			}
			CHECK(WaitFor(std::chrono::minutes(10), [&]
			{
				try
				{
					Core::RefuseWhileUsed(World.AsUser(), Held);
					return true;
				}
				catch (const Core::FDatabaseBusy&)
				{
					return false;
				}
			}));
			CHECK(World.AllOfUser() == FStrings{Held});
			Core::RemoveDatabase(World.AsUser(), Held);
			// Another user's connection is not ended by one who may not: the database stays. Without patience it is not tried
			// again when the round ended nobody, even if the other has gone meanwhile. A superuser ends it.
			Core::MakeDatabase(World.AsUser(), Held);
			std::optional<Core::FPostgresConnection> Other(std::in_place, Program().Postgres + " dbname=" + Held);
			FRemoval Removing([&]
			{ Core::RemoveDatabase(World.AsUser(), Held, std::nullopt, std::chrono::seconds(0)); });
			WaitForOneDrop(World.User, Removing.bOver);
			Other.reset();
			CHECK(Has(Removing.Wait(), "is in use by"));
			CHECK(World.AllOfUser() == FStrings{Held});
			Other.emplace(Program().Postgres + " dbname=" + Held);
			RemoveTestDatabase(Held);
			CHECK(World.AllOfUser().empty());
		});
		Run("database manager: a database is removed while a connection of its user keeps coming back, as a pool's does, and one held long by another is given up", []
		{
			if (!OnPostgres())
			{
				CHECK_ERROR("PostgreSQL", Core::RemoveDatabase("host=127.0.0.1 port=1", "x"));
				Skip("databases are PostgreSQL's");
				return;
			}
			FManagedWorld World;
			const std::string Held = World.Before + "pooled";
			Core::MakeDatabase(World.AsUser(), Held);
			// Another holds it (a comment is being written on it): the removal is given up after half a minute. The other lets go
			// after five, so that a removal that waits on does not wait for ever.
			Core::FPostgresConnection Super(Program().Postgres);
			Super.RunStatement("BEGIN", "beginning");
			Super.RunStatement("SET LOCAL idle_in_transaction_session_timeout = '300s'", "holding a database five minutes at the most");
			Super.RunStatement("COMMENT ON DATABASE " + Super.QuotedName(Held) + " IS 'held'", "holding a database");
			CHECK_ERROR("Somebody else is working", Core::RemoveDatabase(World.AsUser(), Held));
			Super.RunStatement("ROLLBACK", "letting go of a database");
			CHECK(World.AllOfUser() == FStrings{Held});
			std::atomic<bool> bDone = false;
			std::atomic<int> Connected = 0;
			std::thread Pool([&]
			{
				while (!bDone)
				{
					try
					{
						Core::FPostgresConnection Back(World.AsUser() + " dbname=" + Held);
						for (++Connected; !bDone; std::this_thread::sleep_for(std::chrono::milliseconds(5)))
						{
							(void)Back.RunPrepared("SELECT 1", Core::FParams(), "staying");
						}
					}
					catch (const std::exception&)
					{ // ended, or not let in: at once again
						std::this_thread::yield();
					}
				}
			});
			while (Connected == 0)
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(10));
			}
			// PostgreSQL's list of databases is locked for a moment, so that the DROP waits before it locks the database: the
			// pool's connection, ended just before, comes back meanwhile, and the DROP finds it there.
			Super.RunStatement("BEGIN", "beginning");
			Super.RunStatement("LOCK TABLE pg_catalog.pg_database IN SHARE MODE", "holding the list of databases");
			FRemoval Removing([&]
			{ Core::RemoveDatabase(World.AsUser(), Held); });
			while (Connected < 2 && !Removing.bOver)
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(10));
			}
			Super.RunStatement("COMMIT", "letting go of the list of databases");
			const std::string Failed = Removing.Wait();
			bDone = true;
			Pool.join();
			CHECK_EQ(Failed, std::string());
			CHECK(World.AllOfUser().empty());
		});
		Run("database manager: a database whose removal was cut off is listed as such, can only be removed, and is no other's to read", []
		{
			if (!OnPostgres())
			{
				CHECK_ERROR("PostgreSQL", Core::ListDatabases("host=127.0.0.1 port=1"));
				Skip("databases are PostgreSQL's");
				return;
			}
			FManagedWorld World;
			const std::string Kept = World.Before + "kept";
			const std::string Half = World.Before + "half";
			// Of names the manager does not serve: one that it would not give, one that no address opens.
			const std::string Spaced = World.Before + "half one";
			const std::string Dotted = World.Before + "half.one";
			for (const std::string& Name : {Kept, Half, Spaced, Dotted})
			{
				Core::MakeDatabase(World.AsUser(), Name);
			}
			for (const std::string& Name : {Half, Spaced, Dotted})
			{
				MarkHalfRemoved(Name);
			}
			const std::vector<Core::FKeptDatabase> All = Core::ListDatabases(World.AsUser());
			CHECK(All.size() == 5 && std::ranges::count_if(All, [](const Core::FKeptDatabase& One) noexcept
			{ return One.bHalfRemoved && One.Size == 0; }) == 3); // the fifth is the manager's own
			CHECK(World.Names() == FStrings{Kept});               // no server is started for one
			const auto ShownNow = [&](const std::string& Host)
			{
				std::map<std::string, std::string> Shown;
				const FJsonDoc Listed = World.Ask(Host, "GET", "/api/databases"); // kept: what is in it is gone with it
				for (const FJsonDoc& One : Listed["databases"])
				{
					Shown[One["name"].get<std::string>()] = One["state"].get<std::string>() + " " + One["size"].dump();
				}
				return Shown;
			};
			std::map<std::string, std::string> Shown = ShownNow("localhost");
			CHECK(!Shown.contains(Spaced) && !Shown.contains(Dotted) && Shown[Half] == "half-removed 0");
			// One made since the servers last looked is not yet theirs, and not taken for one whose removal was cut off. Asked at
			// the address of one they serve, they do not look again.
			World.Servers->Refresh();
			const std::string Fresh = World.Before + "fresh";
			Core::MakeDatabase(World.AsUser(), Fresh);
			Shown = ShownNow("kept.localhost");
			CHECK(Shown.contains(Kept) && !Shown.contains(Fresh));
			CHECK(Has(World.Do("duplicate", {{"database", Half}, {"name", World.Before + "copy"}, {"silent", true}}).at("error").at("message").get<std::string>(), "there is no database called"));
			CHECK(Has(World.Do("backup", {{"database", Half}, {"files", false}}).at("error").at("message").get<std::string>(), "there is no database called"));
			for (const std::string& Name : {Spaced, Dotted})
			{
				CHECK(Has(World.Do("remove", {{"database", Name}, {"name", Name}}).at("error").at("message").get<std::string>(), "there is no database called"));
			}
			CHECK_EQ(World.Do("remove", {{"database", Half}, {"name", Half}}).at("problem"), "");
			const FStrings Left = World.AllOfUser();
			CHECK(std::set<std::string>(Left.begin(), Left.end()) == (std::set<std::string>{Kept, Spaced, Dotted, Fresh}));
			// A size that cannot be read for another reason is said as PostgreSQL said it.
			Core::FPostgresConnection Super(Program().Postgres);
			Super.RunStatement("REVOKE CONNECT ON DATABASE " + Super.QuotedName(Kept) + " FROM PUBLIC, " + Super.QuotedName(World.User), "taking away the right to connect");
			std::vector<Core::FKeptDatabase> Sized = Core::ListDatabases(World.AsUser());
			std::erase_if(Sized, [&](const Core::FKeptDatabase& One) noexcept
			{ return One.Name != Kept && !One.bHalfRemoved; });
			CHECK_ERROR("reading the size of a database", Core::AddSizes(World.AsUser(), Sized));
			std::erase_if(Sized, [](const Core::FKeptDatabase& One) noexcept
			{ return !One.bHalfRemoved; });
			Core::AddSizes(World.AsUser(), Sized); // one half removed is not asked
			CHECK(Sized.size() == 2 && Sized.at(0).Size == 0);
			Core::RemoveDatabase(World.AsUser(), Kept);
		});
		Run("database manager: a superuser of PostgreSQL brings no backup back, and what was left half made is cleared away", []
		{
			if (!OnPostgres())
			{
				CHECK_ERROR("PostgreSQL", Core::ReachesServerComputer("host=127.0.0.1 port=1"));
				Skip("databases are PostgreSQL's");
				return;
			}
			FManagedWorld World(true);
			CHECK(Core::ReachesServerComputer(World.AsUser()) && Core::IsDatabaseName(World.AsUser(), "POSTGRES") && !Core::IsDatabaseName(World.AsUser(), World.Before));
			const std::string Sent = World.Ask("localhost", "POST", "/api/databases/upload", {{"size", 0}}).at("id");
			CHECK(Has(World.Do("restore", {{"upload", Sent}, {"name", World.Before + "a"}, {"copy", true}, {"silent", true}}).at("problem").get<std::string>(), "superuser"));
			const std::string Half = "making " + Core::Crypto::Hex(Core::Crypto::RandomBytes(8));
			Core::MakeDatabase(World.AsUser(), Half);
			WriteText(World.Own.Path / "filestore" / Half / "x", "half made");
			// Others that only begin the same are left, database and files: one leads out of the file store (on Windows to
			// "stranger ..." beside it), one is too short, one is written in capitals, as MadeUpName never writes.
			const std::string Hex = Core::Crypto::Hex(Core::Crypto::RandomBytes(8));
			const std::string Capitals = Ascii::Upper(Hex);
			const std::string Away = "stranger " + Hex.substr(0, 6); // names are the whole server's: one cut-off run leaves its own
			const std::set<std::string> Strangers{"making /../../" + Away, "making " + Hex.substr(1), "making " + Capitals + (Capitals == Hex ? "0" : "")};
			for (const std::string& Stranger : Strangers)
			{
				Core::MakeDatabase(World.AsUser(), Stranger);
			}
			WriteText(World.Own.Path / Away / "x", "not Strata's");
			// No first administrator without a login and a password: the database would keep admin/admin.
			for (const FJsonDoc& NoOne : {FJsonDoc{{"login", ""}, {"password", "a good one 4711"}}, FJsonDoc{{"login", " \t"}, {"password", "a good one 4711"}}, FJsonDoc{{"login", "boss"}, {"password", ""}}})
			{
				FJsonDoc Asked = NoOne;
				Asked["name"] = World.Before + "a";
				CHECK(Has(World.Do("create", Asked).at("error").at("message").get<std::string>(), "needs a login and a password"));
			}
			const auto LeftNow = [&]
			{
				const FStrings All = World.AllOfUser();
				return std::set<std::string>(All.begin(), All.end());
			};
			const FJsonDoc Short = {{"name", World.Before + "a"}, {"login", "boss"}, {"password", "short"}};
			{
				Databases::FManagerState Elsewhere(World.Work.Options);
				const Databases::FDatabasesTurn Other(Elsewhere, "remove", "theirs", std::chrono::hours(1));
				CHECK(Has(World.Do("create", Short).at("error").at("message").get<std::string>(), "one thing at a time"));
			}
			std::set<std::string> Before = Strangers;
			Before.insert(Half);
			CHECK(LeftNow() == Before && FileSystem::exists(World.Own.Path / "filestore" / Half));
			// What a server cut off left in the passing folder goes too, once nothing in it changed for a day; what is newer may
			// be another server's work, and a name Strata never gives is somebody else's (S41).
			const FileSystem::path Passing = World.Own.Path / "passing";
			const auto Leave = [&](const std::string& Name, bool bOld)
			{
				WriteText(Passing / Name / "records", "a whole database");
				for (const FileSystem::path& One : {Passing / Name / "records", Passing / Name})
				{
					FileSystem::last_write_time(One, FileSystem::file_time_type::clock::now() - std::chrono::hours(bOld ? 25 : 23));
				}
			};
			const std::string Old = "making " + Core::Crypto::Hex(Core::Crypto::RandomBytes(8));
			const std::string Recent = "making " + Core::Crypto::Hex(Core::Crypto::RandomBytes(8));
			const std::string OldBackup = Core::Crypto::Hex(Core::Crypto::RandomBytes(16));
			const std::string NotStrata = Core::Crypto::Hex(Core::Crypto::RandomBytes(15));
			Leave(Old, true);
			Leave(Recent, false);
			Leave(OldBackup, true);
			Leave(NotStrata, true);
			// So do the files of a database that was never ready and is there no more; not those of one that is, whosever it is.
			const FileSystem::path Store = World.Own.Path / "filestore";
			const std::string OldFiles = "making " + Core::Crypto::Hex(Core::Crypto::RandomBytes(8));
			const std::string RecentFiles = "making " + Core::Crypto::Hex(Core::Crypto::RandomBytes(8));
			const std::string Theirs = "making " + Core::Crypto::Hex(Core::Crypto::RandomBytes(8));
			for (const auto& [Name, bOld] : {std::pair{OldFiles, true}, {RecentFiles, false}, {Theirs, true}, {std::string("a company"), true}})
			{
				Leave("../filestore/" + Name, bOld);
			}
			Core::MakeDatabase(Program().Postgres, Theirs);
			CHECK(Has(World.Do("create", Short).at("problem").get<std::string>(), "password"));
			RemoveTestDatabase(Theirs);
			CHECK(!FileSystem::exists(Store / OldFiles) && FileSystem::exists(Store / RecentFiles) && FileSystem::exists(Store / Theirs) && FileSystem::exists(Store / "a company"));
			CHECK(!FileSystem::exists(Passing / Old) && !FileSystem::exists(Passing / OldBackup));
			CHECK(FileSystem::exists(Passing / Recent) && FileSystem::exists(Passing / NotStrata));
			// The files of one that was there still stay a day too: the first server of a copy may be bringing them at this moment.
			CHECK(LeftNow() == Strangers && FileSystem::exists(Store / Half / "x") && FileSystem::exists(World.Own.Path / Away / "x"));
			Leave("../filestore/" + Half, true);
			FileSystem::last_write_time(Store / Half / "x", FileSystem::file_time_type::clock::now() - std::chrono::hours(25));
			CHECK(Has(World.Do("create", Short).at("problem").get<std::string>(), "password"));
			CHECK(!FileSystem::exists(Store / Half));
		});
		Run("database manager: a user that may start programs, reach files or connect anywhere from PostgreSQL's computer brings no backup back either (469)", []
		{
			if (!OnPostgres())
			{
				Skip("rights on PostgreSQL's computer are PostgreSQL's");
				return;
			}
			FManagedWorld World(false);
			Core::FPostgresConnection Connection(Program().Postgres);
			const Core::FSql User = Connection.QuotedName(World.User);
			const Core::FSql Super = Connection.QuotedName(World.Before + "super");
			Connection.RunStatement("CREATE ROLE " + Super + " SUPERUSER NOLOGIN", "making a superuser nobody logs in as");
			CHECK(!Core::ReachesServerComputer(World.AsUser()));
			Core::MakeDatabase(World.AsUser(), World.Before + "own"); // its owner is in pg_database_owner there, which is no more
			CHECK(!Core::ReachesServerComputer(World.AsUser() + " dbname=" + World.Before + "own"));
			const auto IsNoticed = [&](Core::FSqlView Given, Core::FSqlView Taken)
			{
				Connection.RunStatement(Given, "giving a right");
				CHECK(Core::ReachesServerComputer(World.AsUser()));
				Connection.RunStatement(Taken, "taking it back");
				CHECK(!Core::ReachesServerComputer(World.AsUser()));
			};
			IsNoticed("GRANT pg_execute_server_program TO " + User, "REVOKE pg_execute_server_program FROM " + User);
			IsNoticed("GRANT pg_read_server_files TO " + User, "REVOKE pg_read_server_files FROM " + User);
			IsNoticed("GRANT pg_write_server_files TO " + User, "REVOKE pg_write_server_files FROM " + User);
			IsNoticed("GRANT pg_create_subscription TO " + User, "REVOKE pg_create_subscription FROM " + User); // connects from there anywhere
			IsNoticed("GRANT pg_monitor TO " + User, "REVOKE pg_monitor FROM " + User);                         // any role of PostgreSQL's own
			IsNoticed("GRANT " + Super + " TO " + User, "REVOKE " + Super + " FROM " + User);
			IsNoticed("ALTER ROLE " + User + " CREATEROLE", "ALTER ROLE " + User + " NOCREATEROLE");
			IsNoticed("ALTER ROLE " + User + " REPLICATION", "ALTER ROLE " + User + " NOREPLICATION");
			Connection.RunStatement("GRANT pg_execute_server_program TO " + User, "giving a right");
			const std::string Sent = World.Ask("localhost", "POST", "/api/databases/upload", {{"size", 0}}).at("id");
			CHECK(Has(World.Do("restore", {{"upload", Sent}, {"name", World.Before + "a"}, {"copy", true}, {"silent", true}}).at("problem").get<std::string>(), "start programs"));
			Connection.RunStatement("REVOKE pg_execute_server_program FROM " + User, "taking it back");
			Connection.RunStatement("DROP ROLE " + Super, "removing the superuser");
		});
		Run("database manager: a backup is brought back only as a PostgreSQL user that has nothing and may do nothing (513)", []
		{
			if (!OnPostgres())
			{
				CHECK_ERROR("PostgreSQL", Core::WhyNotRestoreAs("host=127.0.0.1 port=1", "x"));
				Skip("databases are PostgreSQL's");
				return;
			}
			FManagedWorld World;
			const std::string As = World.AsUser();
			const std::string Who = World.Restoring;
			CHECK_EQ(Core::WhyNotRestoreAs(As, Who), "");
			CHECK_EQ(Core::WhyNotRestoreAs(As, World.Before + "none"), "PostgreSQL knows no such user");
			CHECK_EQ(Core::WhyNotRestoreAs(As, World.User), "it is the user Strata works as");
			CHECK_ERROR("the user Strata works as", Core::EndRestore(As, {}, World.User, "")); // which would end all of Strata's connections
			Core::FPostgresConnection Super(Program().Postgres);
			const Core::FSql Name = Super.QuotedName(Who);
			const Core::FSql User = Super.QuotedName(World.User);
			const Core::FSql Database = Super.QuotedName(World.Before + "theirs");
			const auto IsRefused = [&](Core::FSqlView Given, Core::FSqlView Taken, const char* Said)
			{
				Super.RunStatement(Given, "making it wrong");
				CHECK(Has(Core::WhyNotRestoreAs(As, Who), Said));
				Super.RunStatement(Taken, "making it right again");
			};
			IsRefused("ALTER ROLE " + Name + " NOLOGIN", "ALTER ROLE " + Name + " LOGIN", "may not log in");
			IsRefused("ALTER ROLE " + Name + " SUPERUSER", "ALTER ROLE " + Name + " NOSUPERUSER", "more rights");
			IsRefused("ALTER ROLE " + Name + " CREATEDB", "ALTER ROLE " + Name + " NOCREATEDB", "more rights");
			IsRefused("ALTER ROLE " + Name + " CREATEROLE", "ALTER ROLE " + Name + " NOCREATEROLE", "more rights");
			IsRefused("ALTER ROLE " + Name + " REPLICATION", "ALTER ROLE " + Name + " NOREPLICATION", "more rights");
			IsRefused("ALTER ROLE " + Name + " BYPASSRLS", "ALTER ROLE " + Name + " NOBYPASSRLS", "more rights");
			IsRefused("GRANT pg_read_server_files TO " + Name, "REVOKE pg_read_server_files FROM " + Name, "more rights");
			IsRefused("REVOKE " + Name + " FROM " + User, "GRANT " + Name + " TO " + User, "no member of it");
			IsRefused("CREATE DATABASE " + Database + " OWNER " + Name, "DROP DATABASE " + Database, "owns something");
			CHECK_EQ(Core::WhyNotRestoreAs(As, Who), "");
			// Without one, or with a wrong one, nothing is brought back; whoever asked is told how one is made, and no user's name.
			for (const std::string& Set : {std::string(), World.User})
			{
				World.Work.Options.RestoreUser = Set;
				FOtherServer const Other(World);
				const std::string Sent = World.Ask("localhost", "POST", "/api/databases/upload", {{"size", 0}})["id"];
				CHECK_EQ(Other.Send("POST", "/api/databases/restore", FJsonDoc{{"upload", Sent}, {"name", World.Before + "a"}, {"copy", true}, {"silent", true}, {"master", Master}}.dump(), World.Pass).Status, 202);
				FJsonDoc Ended;
				CHECK(WaitFor(std::chrono::minutes(10), [&]
				{ Ended = World.Ask("localhost", "GET", "/api/databases")["work"]; return !Ended["going"].get<bool>(); }));
				const std::string Said = Ended["problem"];
				CHECK(Has(Said, "db_restore_user") && Has(Said, "GRANT strata_restore TO") && !Has(Said, "[hidden]") && !Has(Said, World.User));
			}
			CHECK(World.AllOfUser().empty());
		});
		Run("database manager: what a restore leaves that Strata never makes is refused before anything of it runs as Strata's user, and the rest becomes Strata's (513)", []
		{
			if (!OnPostgres())
			{
				Skip("restoring is PostgreSQL's");
				return;
			}
			const FOwnUser Owner;
			const std::string Name = Owner.Before + "restored";
			const std::string As = Owner.AsUser() + " dbname=" + Name;
			// A new database after `Left` was carried out in it as the user of the restore: what is said of it.
			const auto Restored = [&](Core::FSqlView Left)
			{
				Core::MakeDatabase(Owner.AsUser(), Name);
				Core::LetRestore(As, Owner.Restoring, "");
				Core::FPostgresConnection Stranger(Owner.AsUser(Owner.Restoring) + " dbname=" + Name);
				{
					Stranger.RunStatement("CREATE TABLE public.plain (id bigserial PRIMARY KEY, name text, amount numeric(16,2) DEFAULT 0, other bigint REFERENCES public.plain, CONSTRAINT positive CHECK (amount >= 0)); "
					                      "CREATE UNIQUE INDEX plain_name ON public.plain (lower(name)) WHERE amount > 1; INSERT INTO public.plain (name) VALUES ('kept')",
					                      "restoring");
					Stranger.RunStatement(Left, "restoring");
				}
				// Nothing is looked through while whoever knows that user's password can still change it. From then on neither the
				// one connected nor another gets in, and PostgreSQL's other users do not either.
				CHECK_ERROR("could still change", Core::TakeRestored(As, Owner.Restoring));
				Core::EndRestore(Owner.AsUser(), {Name}, Owner.Restoring, "");
				CHECK_ERROR("the connection to the database was lost", Stranger.RunStatement("SELECT 1", "staying"));
				CHECK_ERROR("could not connect", std::ignore = Core::FPostgresConnection(Owner.AsUser(Owner.Restoring) + " dbname=" + Name));
				Core::RefuseWhileUsed(Owner.AsUser(), Name);
				std::string Said;
				try
				{
					Core::TakeRestored(As, Owner.Restoring);
				}
				catch (const FError& Problem)
				{
					Said = Problem.what();
				}
				return Said;
			};
			const auto Forget = [&]
			{ Core::RemoveDatabase(Owner.AsUser(), Name, std::nullopt, std::chrono::minutes(10)); };
			// As Strata's own backup leaves it, its functions with it: all is Strata's user's, and nothing the other's. Whatever they
			// do under the names of Strata's, none runs.
			CHECK_EQ(Restored("CREATE EXTENSION IF NOT EXISTS pg_trgm WITH SCHEMA public; CREATE INDEX plain_part ON public.plain USING gin (name public.gin_trgm_ops); CREATE FUNCTION public.strata_note_change() RETURNS trigger LANGUAGE plpgsql "
			                  "AS 'BEGIN RAISE EXCEPTION ''it ran''; END'; CREATE TRIGGER strata_change AFTER INSERT ON public.plain FOR EACH STATEMENT EXECUTE FUNCTION public.strata_note_change(); "
			                  "CREATE FUNCTION public.strata_carry_over() RETURNS trigger LANGUAGE plpgsql AS 'BEGIN RAISE EXCEPTION ''it ran''; END'; "
			                  "CREATE TRIGGER strata_carry_name BEFORE INSERT OR UPDATE OF name ON public.plain FOR EACH ROW EXECUTE FUNCTION public.strata_carry_over(name, name)"),
			         "");
			CHECK_EQ(Core::WhyNotRestoreAs(Owner.AsUser(), Owner.Restoring), "");
			{
				Core::FPostgresConnection Mine(As);
				Mine.RunStatement("INSERT INTO public.plain (name) VALUES ('more'); ALTER TABLE public.plain ADD COLUMN mine text", "working in it");
				CHECK_EQ(std::string(PQgetvalue(Mine.RunPrepared("SELECT string_agg(name, ' ' ORDER BY id) FROM public.plain", Core::FParams(), "reading it").get(), 0, 0)), std::string("kept more"));
				Core::FParams Of;
				Of.Push(Owner.Restoring);
				const Core::FQueryResult Rights = Mine.RunPrepared("SELECT has_table_privilege($1, 'public.plain', 'SELECT') OR has_schema_privilege($1, 'public', 'CREATE') OR has_database_privilege($1, current_database(), 'CONNECT, TEMPORARY') "
				                                                   "OR has_database_privilege('public', current_database(), 'CONNECT, TEMPORARY')",
				                                                   Of, "asking what others may do in it");
				CHECK_EQ(std::string(PQgetvalue(Rights.get(), 0, 0)), std::string("f"));
			}
			Forget();
			struct FNever
			{
				Core::FSql Left;
				const char* What;
			};
			const std::vector<FNever> Never{
				{.Left = Core::FSql("CREATE FUNCTION public.f() RETURNS integer LANGUAGE sql AS 'SELECT 1'"), .What = "of the kind pg_proc"},
				{.Left = Core::FSql("CREATE FUNCTION public.strata_carry_over(integer) RETURNS integer LANGUAGE sql AS 'SELECT 1'"), .What = "of the kind pg_proc"},
				{.Left = Core::FSql("CREATE FUNCTION public.f() RETURNS trigger LANGUAGE plpgsql AS 'BEGIN RETURN NULL; END'; CREATE TRIGGER t AFTER INSERT ON public.plain FOR EACH ROW EXECUTE FUNCTION public.f()"), .What = "the trigger t"},
				{.Left = Core::FSql("CREATE TRIGGER t BEFORE UPDATE ON public.plain FOR EACH ROW EXECUTE FUNCTION suppress_redundant_updates_trigger()"), .What = "the trigger t"},
				{.Left = Core::FSql("CREATE VIEW public.v AS SELECT 1 AS one"), .What = "the table v"},
				{.Left = Core::FSql("CREATE RULE r AS ON INSERT TO public.plain DO ALSO SELECT 1"), .What = "the rewriting rule r"},
				{.Left = Core::FSql("CREATE TYPE public.k AS ENUM ('a')"), .What = "of the kind pg_type"},
				{.Left = Core::FSql("CREATE DOMAIN public.d AS text CHECK (query_to_xml('SELECT 1', true, true, '') IS NOT NULL)"), .What = "of the kind pg_type"},
				{.Left = Core::FSql("CREATE TABLE public.typed (one public.plain)"), .What = "the column one"},
				{.Left = Core::FSql("CREATE TABLE public.made (one integer, two integer GENERATED ALWAYS AS (one + 1) STORED)"), .What = "the column two"},
				{.Left = Core::FSql("CREATE CAST (public.plain AS text) WITH INOUT AS ASSIGNMENT"), .What = "a cast"},
				{.Left = Core::FSql("CREATE OPERATOR public.=== (LEFTARG = text, RIGHTARG = name, FUNCTION = texteqname)"), .What = "of the kind pg_operator"},
				{.Left = Core::FSql("CREATE UNLOGGED TABLE public.lost (one integer)"), .What = "the table lost"},
				{.Left = Core::FSql("CREATE TABLE public.parted (one integer) PARTITION BY LIST (one)"), .What = "the table parted"},
				{.Left = Core::FSql("CREATE TABLE public.child () INHERITS (public.plain)"), .What = "the table child"},
				{.Left = Core::FSql("ALTER TABLE public.plain ENABLE ROW LEVEL SECURITY"), .What = "the table plain"},
				{.Left = Core::FSql("CREATE POLICY hidden ON public.plain USING (false)"), .What = "the policy hidden"},
				{.Left = Core::FSql("GRANT SELECT ON public.plain TO PUBLIC"), .What = "rights given on plain"},
				{.Left = Core::FSql("GRANT SELECT (name) ON public.plain TO PUBLIC"), .What = "rights given on plain"},
				{.Left = Core::FSql("ALTER DEFAULT PRIVILEGES GRANT SELECT ON TABLES TO PUBLIC"), .What = "of the kind pg_default_acl"},
				{.Left = Core::FSql("CREATE STATISTICS public.s ON name, amount FROM public.plain"), .What = "of the kind pg_statistic_ext"},
				{.Left = Core::FSql("SELECT lo_create(0)"), .What = "of the kind pg_largeobject"},
				{.Left = Core::FSql("ALTER TABLE public.plain ADD CONSTRAINT apart EXCLUDE USING btree (name WITH =)"), .What = "the rule apart"},
				// What runs later as Strata's user, whenever a record is written: any SQL, through one function of PostgreSQL's own.
				{.Left = Core::FSql("ALTER TABLE public.plain ALTER COLUMN name SET DEFAULT query_to_xml('SELECT 1', true, true, '')::text"), .What = "calls query_to_xml"},
				{.Left = Core::FSql("ALTER TABLE public.plain ADD CONSTRAINT runs CHECK (query_to_xml('SELECT 1', true, true, '') IS NOT NULL) NOT VALID"), .What = "calls query_to_xml"},
				{.Left = Core::FSql("ALTER TABLE public.plain ALTER COLUMN amount SET DEFAULT random()"), .What = "calls random"}};
			for (const auto& [Left, What] : Never)
			{
				const std::string Said = Restored(Left);
				CHECK(Has(Said, "Strata never makes") && Has(Said, What));
				Forget();
			}
			// What the user of the restore may not do in the new database at all.
			for (const Core::FSql& Refused : {Core::FSql("CREATE SCHEMA other"), Core::FSql("CREATE EXTENSION hstore"), Core::FSql("COPY public.plain TO PROGRAM 'echo'"), Core::FSql("COPY public.plain FROM '/etc/passwd'"), Core::FSql("SET log_min_messages TO 'log'")})
			{
				CHECK_ERROR("restoring", (void)Restored(Refused));
				Forget();
			}
			// Settings it was left with by an earlier one do not come along.
			Core::FPostgresConnection Super(Program().Postgres);
			Super.RunStatement("ALTER ROLE " + Super.QuotedName(Owner.Restoring) + " SET search_path TO nowhere; ALTER ROLE " + Super.QuotedName(Owner.Restoring) + " SET temp_file_limit TO '50GB'", "leaving a setting");
			// Nor does it write in PostgreSQL's own log once a superuser said so (899).
			for (const auto& [Level, bMay] : {std::pair{Core::FSql("'error'"), true}, {Core::FSql("'log'"), true}, {Core::FSql("'panic'"), false}, {Core::FSql("'fatal'"), false}})
			{
				Super.RunStatement("ALTER ROLE " + Super.QuotedName(Owner.Restoring) + " SET log_min_messages TO " + Level, "bounding what it writes");
				CHECK_EQ(Core::MayFillServerLog(Owner.AsUser(), Owner.Restoring), bMay);
			}
			CHECK_EQ(Core::MayFillServerLog(Owner.AsUser(), Owner.User), AskedOf(Owner.AsUser(), "SELECT current_setting('log_min_messages') NOT IN ('fatal', 'panic')") == "t");
			CHECK_EQ(Restored("SELECT 1"), "");
			Core::FParams Of;
			Of.Push(Owner.Restoring);
			// But what a superuser bounds it with stays.
			CHECK_EQ(std::string(PQgetvalue(Super.RunPrepared("SELECT array_to_string(setconfig, ' ') FROM pg_catalog.pg_db_role_setting WHERE setrole = (SELECT oid FROM pg_catalog.pg_roles WHERE rolname = $1)", Of, "looking for settings").get(), 0, 0)),
			         std::string("temp_file_limit=50GB log_min_messages=fatal"));
			CHECK_EQ(PasswordKept(Owner.Restoring), ""); // none in strata.conf: it has none
		});
		Run("database manager: what the system itself says went wrong names folders of the computer, and is for the log alone (463)", []
		{
			if (!OnPostgres())
			{
				Skip("databases are PostgreSQL's");
				return;
			}
			FManagedWorld World;
			World.Work.Words = Throwing<FStrings>(FileSystem::filesystem_error("cannot open", "a_folder_of_this_computer", std::make_error_code(std::errc::permission_denied)));
			FOtherServer const Other(World);
			CHECK_EQ(Other.Send("POST", "/api/databases/create", FJsonDoc{{"name", World.Before + "a"}, {"login", "boss"}, {"password", "a good one 4711"}, {"master", Master}}.dump(), World.Pass).Status, 202);
			FJsonDoc Ended;
			CHECK(WaitFor(std::chrono::minutes(10), [&]
			{ Ended = World.Ask("localhost", "GET", "/api/databases")["work"]; return !Ended["going"].get<bool>(); }));
			CHECK_EQ(Ended["problem"], "it did not go well: the server's log says why");
			CHECK(World.AllOfUser().empty());
		});
		Run("database manager: a backup holds neither the servers that work with the database nor which transactions changed something nor wrong passwords, but all else", []
		{
			if (!OnPostgres())
			{
				Skip("backups are PostgreSQL's");
				return;
			}
			const FOwnUser Owner;
			const FOwnFolder Own("no_servers");
			Databases::FWorkSetup Setup;
			Owner.Into(Setup.Options);
			Setup.Options.DataFolder = Core::Utf8Of(Own.Path);
			const std::string Source = Owner.Before + "source";
			Databases::FDatabaseServers Servers({.Program = StrataProgram(), .Words = [](const std::string&)
			{ return FStrings{"serves nothing"}; }},
			                                    []() noexcept
			{ return FStrings(); });
			Databases::FManagerState State(Setup.Options);
			Databases::FDatabasesTurn Turn(State, "backup", Source, std::chrono::hours(1));
			Core::MakeDatabase(Owner.AsUser(), Source);
			Core::FPostgresConnection(Owner.AsUser() + " dbname=" + Source, "", true).RunStatement("INSERT INTO strata_server VALUES (1, 'one', clock_timestamp()); INSERT INTO strata_wrong_password VALUES ('one', 1, 1); INSERT INTO strata_app VALUES ('base')", "making what is backed up");
			std::string Records;
			Databases::FDatabaseWork(Setup, Servers, Turn).Backup(Source, false, [&](const FileSystem::path& Made)
			{ Records = PartsOf(Made).at(1).second; });
			// pg_dump writes at the front of a table's rows, in words, how they are to be brought back.
			CHECK(Has(Records, "COPY public.strata_app ") && Has(Records, "CREATE TABLE public.strata_server "));
			CHECK(!Has(Records, "COPY public.strata_server ") && !Has(Records, "COPY public.strata_change "));
			CHECK(!Has(Records, "strata_wrong_password")); // neither its rows nor the table, which opening the database makes
			Core::RemoveDatabase(Owner.AsUser(), Source, std::nullopt, std::chrono::minutes(10));
		});
		Run("database manager: a made-up backup with a function in it, or with far more in it than its size, is refused whole and nothing of it is left (513)", []
		{
			if (!OnPostgres())
			{
				Skip("restoring is PostgreSQL's");
				return;
			}
			const FOwnUser Owner;
			const FOwnFolder Own("made_up");
			Databases::FWorkSetup Setup;
			Owner.Into(Setup.Options);
			Setup.Options.DataFolder = Core::Utf8Of(Own.Path);
			Setup.Share = 0;
			Setup.Options.DatabaseFilter = Owner.Before + "%d"; // else no name is one an address opens, and each is refused before it is begun
			Setup.RemovalPatience = std::chrono::minutes(10);
			Setup.Options.RestorePassword = "it's a \\ good one: \u00E9";
			const std::string Source = Owner.Before + "source";
			const std::string Back = Owner.Before + "back";
			Databases::FDatabaseServers Servers({.Program = StrataProgram(), .Words = [](const std::string&)
			{ return FStrings{"serves nothing"}; }},
			                                    []() noexcept
			{ return FStrings(); });
			Databases::FManagerState State(Setup.Options);
			Databases::FDatabasesTurn Turn(State, "restore", Back, std::chrono::hours(1));
			// A later piece of work, which only clears away what those before it left.
			const auto WorkAgain = [&]
			{ CHECK_ERROR("no database called", Databases::FDatabaseWork(Setup, Servers, Turn).Copy(Source, Back, true)); };
			// Backs up what `Holds` makes in a database, and brings it back: that has to be refused with these words.
			const auto CheckRefused = [&](Core::FSqlView Holds, const std::string& With)
			{
				Core::MakeDatabase(Owner.AsUser(), Source);
				Core::FPostgresConnection(Owner.AsUser() + " dbname=" + Source).RunStatement(Holds, "making what is backed up");
				const Databases::FDatabaseWork Work(Setup, Servers, Turn);
				Work.Backup(Source, false, [&](const FileSystem::path& Made)
				{ PackAgain(Made, Own.Path / "made.zip"); });
				Core::RemoveDatabase(Owner.AsUser(), Source, std::nullopt, std::chrono::minutes(10));
				std::string Said;
				try
				{
					Work.Restore([&](const FileSystem::path& To)
					{ FileSystem::copy_file(Own.Path / "made.zip", To); }, Back, true, true);
				}
				catch (const FError& Problem)
				{
					Said = Problem.what();
				}
				CHECK(Owner.AllOfUser().empty() && Core::WhyNotRestoreAs(Owner.AsUser(), Owner.Restoring).empty());
				CHECK(IsPassword(PasswordKept(Owner.Restoring), Setup.Options.RestorePassword)); // whatever the backup did
				CHECK_EQ(Has(Said, With) ? With : Said, With);                                   // what else was said stands in the failure
			};
			// Of the backup's own making once it is brought back: the user of the restore gets a password its maker knows.
			CheckRefused("CREATE FUNCTION public.planted() RETURNS boolean LANGUAGE plpgsql AS $$ BEGIN IF current_database() LIKE 'making %' THEN "
			             "EXECUTE format('ALTER ROLE %I PASSWORD ''known''', current_user); END IF; RETURN true; END $$; "
			             "CREATE TABLE public.one (one integer CHECK (public.planted())); INSERT INTO public.one VALUES (1)",
			             "something of the kind pg_proc)");
			CheckRefused("CREATE TABLE public.strata_app (name text PRIMARY KEY); CREATE FUNCTION public.planted() RETURNS integer LANGUAGE sql AS 'SELECT 1'", "Strata never makes (something of the kind pg_proc)");
			Setup.MostRestored = 0;
			CheckRefused("CREATE TABLE public.many AS SELECT pg_catalog.repeat('x', 1000) AS text FROM pg_catalog.generate_series(1, 100000)", "a hundred times its own room");
			Setup.MostRestored = int64_t{1024} * 1024 * 1024;
			Setup.Share = 1;
			CheckRefused("CREATE TABLE public.one (one integer)", "some of the disk has to stay free");
			Setup.Share = 0;
			// One that only waits is given up in time, or stopped by whoever does not want to wait.
			const Core::FSql Waits("CREATE TABLE public.one (one integer CHECK (CASE WHEN current_database() LIKE 'making %' THEN pg_sleep(3600)::text IS NOT NULL ELSE true END)); INSERT INTO public.one VALUES (1)");
			Setup.LongestStill = std::chrono::seconds(1);
			Setup.Options.RestoreSeconds = 0; // no limit in all
			CheckRefused(Waits, "nothing more of this backup arrived");
			Setup.LongestStill = std::chrono::hours(2);
			Setup.Options.RestoreSeconds = 1;
			CheckRefused(Waits, "within 1 seconds, the longest a restore may take on this server (limit_time_restore");
			Setup.Options.RestoreSeconds = Server::FServerSettings().RestoreSeconds;
			// While PostgreSQL is at it for days, its folders stay young: a server that cannot see this one's turn sweeps away what
			// nothing changed in for a day (896).
			const auto CheckKeptYoung = [&]
			{
				std::vector<FileSystem::path> Folders;
				for (const std::string& One : Owner.AllOfUser())
				{
					Folders.push_back(Databases::FilesOf(Setup.Options, One));
					FileSystem::create_directories(Folders.back()); // this backup has no files
				}
				CHECK_EQ(Folders.size(), size_t{1});
				for (const FileSystem::directory_entry& One : FileSystem::directory_iterator(Databases::PassingFolder(Setup.Options)))
				{
					Folders.push_back(One.path());
				}
				CHECK(Folders.size() > 1);
				for (const FileSystem::path& One : Folders)
				{
					FileSystem::last_write_time(One, FileSystem::file_time_type::clock::now() - std::chrono::hours(25));
					CHECK(WaitFor(std::chrono::minutes(10), [&]
					{ return FileSystem::last_write_time(One) > FileSystem::file_time_type::clock::now() - std::chrono::hours(1); }));
				}
			};
			std::jthread const Stopping([&](const std::stop_token& Over)
			{
				Core::FPostgresConnection Super(Program().Postgres);
				Core::FParams Of;
				Of.Push(Owner.Restoring);
				CHECK(WaitFor(std::chrono::minutes(10), [&]
				{ return Over.stop_requested() || PQntuples(Super.RunPrepared("SELECT 1 FROM pg_catalog.pg_stat_activity WHERE usename = $1 AND wait_event = 'PgSleep'", Of, "watching a restore").get()) > 0; }));
				if (!Over.stop_requested()) // else the restore ended before it could be stopped, and says itself why
				{
					CheckKeptYoung();
					CHECK(!Databases::StopWork(State, "another's") && Databases::StopWork(State, ""));
				}
			});
			CheckRefused(Waits, "it was stopped, as somebody asked");
			// One that could not send its user away left nothing but the password the backup gave it: the next piece of work takes
			// that back (901). A user who is not there for restores alone is somebody else's, and left alone.
			Core::FPostgresConnection Super(Program().Postgres);
			const Core::FSql Restoring = Super.QuotedName(Owner.Restoring);
			Super.RunStatement("ALTER ROLE " + Restoring + " CREATEDB PASSWORD 'theirs'", "playing a restore that did not end");
			WorkAgain();
			CHECK(IsPassword(PasswordKept(Owner.Restoring), "theirs"));
			Super.RunStatement("ALTER ROLE " + Restoring + " NOCREATEDB", "taking the right back");
			WorkAgain();
			CHECK(IsPassword(PasswordKept(Owner.Restoring), Setup.Options.RestorePassword));
		});
	}

	void DatabasesManagerTestsEach()
	{
		GateTests();
		TurnTests();
		WorkTests();
		InUseAndRestoreTests();
	}
} // namespace

extern const FArea DatabasesManagerTests;
constinit const FArea DatabasesManagerTests("database_manager", {}, DatabasesManagerTestsEach);
