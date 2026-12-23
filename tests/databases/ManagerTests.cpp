// The database manager: who gets to it, and databases made, copied, backed up, brought back and removed.
#include "databases/ManagerWorld.h"
#include "basics/Crypto.h"
#include "server/BucketStore.h"
#include "server/HttpEdge.h"
#include "storage/PostgresConnection.h"
#include "worlds/PretendBucket.h"

#include <atomic>
#include <format>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <thread>

using namespace Strata;

// What DROP DATABASE writes before it deletes a database's files, and what stays when PostgreSQL stops in the middle: the
// database is no longer valid, and can only be removed.
static void MarkHalfRemoved(const std::string& Name)
{
	Core::FPostgresConnection Super(GPostgres);
	Core::FParams Named;
	Named.Push(Name);
	(void)Super.RunPrepared("UPDATE pg_catalog.pg_database SET datconnlimit = -2 WHERE datname = $1 RETURNING 1", Named, "marking a database as half removed");
}

// Waits until a DROP DATABASE of `User` has begun and ended, or until `bOver`: it waits five seconds at least for others to go.
static void WaitForOneDrop(const std::string& User, const std::atomic<bool>& bOver)
{
	Core::FPostgresConnection Watch(GPostgres);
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
	// What it threw.
	std::string Wait()
	{
		Thread.join();
		return Said;
	}
	std::atomic<bool> bOver = false;

private:
	std::string Said;
	std::thread Thread;
};

FManagedWorld::FManagedWorld(bool bSuperuser)
{
	Core::FPostgresConnection Connection(GPostgres);
	Connection.RunStatement("CREATE ROLE " + Connection.QuotedName(User) + " LOGIN CREATEDB", "making a user");
	if (bSuperuser)
	{
		Connection.RunStatement("ALTER ROLE " + Connection.QuotedName(User) + " SUPERUSER", "making a user a superuser");
	}
	Databases::FServersSetup Setup;
	Setup.Program = StrataProgram();
	Setup.PatienceSeconds = 600; // however busy the computer is
	Setup.Words = [this](const std::string& Name)
	{ return WordsFor("serve", Name, Own.Path, User); };
	for (const auto& [Name, Value] : PostgresParts())
	{
		if (Name == "host")
		{
			Work.Options.DatabaseHost = Value;
		}
		else if (Name == "port")
		{
			Work.Options.DatabasePort = std::stoi(Value);
		}
		else if (Name == "password")
		{
			Work.Options.DatabasePassword = Value;
		}
	}
	Work.Options.DatabaseUser = User;
	Work.Options.DataFolder = Core::Utf8Of(Own.Path);
	Work.Options.DatabaseFilter = Before + "%d";
	Work.Options.MasterPassword = Core::Crypto::HashPassword(Master);
	Work.Program = StrataProgram();
	Work.Words = [this](const std::string& Name)
	{ return WordsFor("prepare-database", Name, Own.Path, User); };
	Servers = std::make_shared<Databases::FDatabaseServers>(Setup, [this]
	{ return Names(); });
	Manager = std::make_shared<Databases::FDatabaseManager>(Work, Servers);
	Door.AnswerWith(Databases::AnswersOfDatabases(Work.Options.DatabaseFilter, Servers, Manager));
	std::string ErrorText;
	CHECK(Door.Start("127.0.0.1", 0, ErrorText));
	Pass = {{"Authorization", "Bearer " + Ask("localhost", "POST", "/api/databases/enter", {{"password", Master}})["pass"].get<std::string>()}};
}

FManagedWorld::~FManagedWorld()
{
	Door.Stop();
	const FStrings All = AllOfUser();
	bNoneWanted = true;
	Servers->Refresh();
	for (const std::string& Name : All)
	{
		Core::RemoveDatabase(GPostgres, Name);
	}
	Core::FPostgresConnection Connection(GPostgres);
	Connection.RunStatement("DROP ROLE " + Connection.QuotedName(User), "removing a user");
}

std::string FManagedWorld::AsUser() const
{
	std::string Out;
	for (const auto& [Name, Value] : PostgresParts())
	{
		Out += Name + "=" + (Name == "user" ? User : Name == "dbname" ? "postgres"
		                                                              : Value) +
		       " ";
	}
	return Out;
}

FStrings FManagedWorld::AllOfUser() const
{
	FStrings Out;
	for (const Core::FKeptDatabase& One : Core::ListDatabases(AsUser()))
	{
		Out.push_back(One.Name);
	}
	return Out;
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

Server::FReply FManagedWorld::Send(const std::string& Host, const std::string& Method, const std::string& Path, const std::string& Body, Server::FHeaders Who, const std::string& Kind)
{
	Who.emplace_back("Host", Host + ":" + std::to_string(Door.Port()));
	return Server::Request("127.0.0.1", Door.Port(), Method, Path, Body, Who, Kind);
}

// What came back, as JSON. No answer at all is said with the request and how long it waited (390: once a request read only
// httplib's "Failed to read connection", and which one, after how long, was never known).
static FJsonDoc AnswerOf(const std::string& Method, const std::string& Path, const std::function<Server::FReply()>& Asking)
{
	const auto Began = std::chrono::steady_clock::now();
	const Server::FReply Reply = Asking();
	if (Reply.Status == 0)
	{
		const auto Waited = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - Began).count();
		throw std::runtime_error(Method + " " + Path + " got no answer after " + std::to_string(Waited) + " ms: " + Reply.Body);
	}
	return FJsonDoc::parse(Reply.Body);
}

FJsonDoc FManagedWorld::Ask(const std::string& Host, const std::string& Method, const std::string& Path, const FJsonDoc& Body)
{
	return AnswerOf(Method, Path, [&]
	{ return Send(Host, Method, Path, Body.is_null() ? "" : Body.dump(), Pass); });
}

FJsonDoc FManagedWorld::Do(const std::string& What, FJsonDoc Body)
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
			return Now;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
	}
}

Server::FHeaders FManagedWorld::Enter(const std::string& Company, const std::string& Login, const std::string& Password)
{
	const Server::FReply In = Send(Company + ".localhost", "POST", "/api/session/login", FJsonDoc{{"login", Login}, {"password", Password}}.dump(), {});
	CHECK_EQ(In.Status, 200);
	return {{"Cookie", "session_id=" + CookieSet(In, "session_id")}};
}

namespace
{
	const std::string Place = Server::DatabasesPath;
	const Server::FHeaders Here = {{Server::RemoteAddress, "127.0.0.1"}, {Server::HostName, "localhost"}, {Server::PassedOn, ""}};

	// A manager that nothing is behind: what it lets in is all that is asked of it.
	struct FGate
	{
		FOwnFolder Own{"gate"};
		Server::FServerSettings Options;
		std::shared_ptr<Databases::FDatabaseServers> Servers = std::make_shared<Databases::FDatabaseServers>(Databases::FServersSetup{}, []
		{ return FStrings(); });

		explicit FGate(const std::string& InMaster = Master)
		{
			Options.DatabaseFilter = "%d";
			Options.DataFolder = Core::Utf8Of(Own.Path);
			Options.File = Core::Utf8Of(Own.Path / "strata.conf");
			WriteText(Own.Path / "strata.conf", "[options]\n");
			Options.MasterPassword = InMaster.empty() ? "" : Core::Crypto::HashPassword(InMaster);
		}
		std::unique_ptr<Databases::FDatabaseManager> Manager() const
		{
			return std::make_unique<Databases::FDatabaseManager>(Databases::FWorkSetup{Options, {}, {}}, Servers);
		}
	};

	Server::FReply EnterWith(Databases::FDatabaseManager& Manager, const std::string& Password)
	{
		return Manager.Answer("POST", Place + "/enter", FJsonDoc{{"password", Password}}.dump(), Here);
	}
	Server::FHeaders WithPass(const std::string& Pass)
	{
		Server::FHeaders Out = Here;
		Out.emplace_back("Authorization", "Bearer " + Pass);
		return Out;
	}
	Server::FHeaders PassOf(Databases::FDatabaseManager& Manager)
	{
		return WithPass(FJsonDoc::parse(EnterWith(Manager, Master).Body)["pass"]);
	}

	void GateTests()
	{
		Run("database manager: only this computer knows of it, unless the settings let others; it can be switched off", []
		{
			FGate Gate;
			const auto From = [&](const char* Address, const char* Name, const char* Passed = "")
			{ return Gate.Manager()->IsFor({{Server::RemoteAddress, Address}, {Server::HostName, Name}, {Server::PassedOn, Passed}}); };
			CHECK(From("127.0.0.1", "localhost") && From("::1", "localhost") && From("127.0.0.1", "acme.localhost") && From("127.0.0.1", "127.0.0.1"));
			CHECK(!From("10.0.0.7", "localhost") && !From("127.0.0.1", "erp.example.com") && !From("127.0.0.1", "evil-localhost") && !From("127.0.0.1", "localhost", "1") && !Gate.Manager()->IsFor({}));
			Gate.Options.bManagerEverywhere = true;
			CHECK(From("10.0.0.7", "erp.example.com"));
			Gate.Options.bDatabaseManager = false;
			CHECK(!From("10.0.0.7", "erp.example.com") && !From("127.0.0.1", "localhost"));
		});
		Run("database manager: without a pass nothing is said, and with one the master password is still asked for every change", []
		{
			const FGate Gate;
			const auto Manager = Gate.Manager();
			for (const char* Get : {"", "/", "/create", "/anything", "/enter"})
			{
				CHECK_EQ(Manager->Answer("GET", Place + Get, "", Here).Status, 401);
			}
			for (const char* Post : {"", "/create", "/duplicate", "/backup", "/restore", "/remove", "/password", "/upload", "/upload/x/0", "/anything"})
			{
				const Server::FReply Got = Manager->Answer("POST", Place + Post, FJsonDoc{{"master", Master}}.dump(), Here);
				CHECK(Got.Status == 401 && Has(Got.Body, "MasterPasswordRequired"));
			}
			CHECK(!Manager->IsKnown(Here) && !Manager->IsKnown(WithPass("")) && !Manager->IsKnown(WithPass("guess")));
			CHECK_EQ(Manager->Answer("GET", Place + "/backup/guess", "", Here).Status, 404);
			CHECK_EQ(Manager->Answer("POST", Place + "/enter", "{}", Here).Status, 400);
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
		Run("database manager: what changes something is asked with POST only, and a backup is fetched with GET only", []
		{
			const FGate Gate;
			const auto Manager = Gate.Manager();
			const Server::FHeaders Who = PassOf(*Manager);
			for (const char* Get : {"/create", "/duplicate", "/backup", "/restore", "/remove", "/password", "/upload", "/upload/x/0", "/enter", "/anything"})
			{
				CHECK(Has(Manager->Answer("GET", Place + Get, "", Who).Body, "nothing here"));
			}
			CHECK(Has(Manager->Answer("POST", Place, "{}", Who).Body, "nothing here"));
			CHECK(Has(Manager->Answer("POST", Place + "/backup/guess", "{}", Who).Body, "nothing here"));
		});
		Run("database manager: a pass lasts an hour after it was last used", []
		{
			const FGate Gate;
			const auto Manager = Gate.Manager();
			const Server::FHeaders Who = PassOf(*Manager);
			Manager->MoveClockForTests(std::chrono::minutes(45));
			CHECK(Manager->IsKnown(Who)); // and so it lasts an hour from now
			Manager->MoveClockForTests(std::chrono::minutes(45));
			CHECK(Manager->IsKnown(Who));
			Manager->MoveClockForTests(std::chrono::minutes(61));
			CHECK(!Manager->IsKnown(Who));
			CHECK(Has(Manager->Answer("POST", Place + "/upload", R"({"size": 1})", Who).Body, "MasterPasswordRequired"));
		});
		Run("database manager: a backup sent is kept six hours after its last piece, and nothing passing is left when the manager ends", []
		{
			const FGate Gate;
			auto Manager = Gate.Manager();
			const auto Post = [&](const std::string& Path, const std::string& Body)
			{ return Manager->Answer("POST", Place + Path, Body, PassOf(*Manager)); };
			const auto Passing = [&]
			{ return std::distance(FileSystem::directory_iterator(Gate.Own.Path / "passing"), FileSystem::directory_iterator()); };
			const std::string Upload = FJsonDoc::parse(Post("/upload", R"({"size": 10})").Body)["id"];
			const std::string Empty = FJsonDoc::parse(Post("/upload", R"({"size": 10})").Body)["id"]; // begun, and nothing sent
			CHECK_EQ(Post("/upload/" + Upload + "/0", "012").Status, 200);
			CHECK_EQ(Post("/upload/" + Upload + "/1", "12").Status, 409); // it fits, but is not where the last one ended
			Manager->MoveClockForTests(std::chrono::hours(5));
			CHECK_EQ(Post("/upload/" + Upload + "/3", "345").Status, 200);
			Manager->MoveClockForTests(std::chrono::hours(5));
			CHECK_EQ(Post("/upload/" + Upload + "/6", "6").Status, 200);
			CHECK_EQ(Passing(), 1);
			Manager->MoveClockForTests(std::chrono::minutes(6 * 60 + 1));
			CHECK(Has(Post("/upload/" + Upload + "/7", "7").Body, "not being sent any more"));
			CHECK(Has(Post("/upload/" + Empty + "/0", "0").Body, "not being sent any more"));
			CHECK_EQ(Passing(), 0);
			const std::string Last = FJsonDoc::parse(Post("/upload", R"({"size": 10})").Body)["id"];
			CHECK_EQ(Post("/upload/" + Last + "/0", "012").Status, 200);
			CHECK_EQ(Passing(), 1);
			Manager.reset();
			CHECK_EQ(Passing(), 0);
		});
		Run("database manager: no master password, no manager", []
		{
			const FGate Gate("");
			const Server::FReply Got = EnterWith(*Gate.Manager(), "");
			CHECK(Got.Status == 403 && Has(Got.Body, "NoMasterPassword") && Has(Got.Body, "strata master-password"));
		});
		Run("database manager: a new master password ends every pass, and counts at once", []
		{
			const FGate Gate;
			const auto Manager = Gate.Manager();
			const Server::FHeaders Who = PassOf(*Manager);
			CHECK(Has(Manager->Answer("POST", Place + "/password", FJsonDoc{{"master", Master}, {"password", "short"}}.dump(), Who).Body, "12 characters"));
			CHECK(Manager->IsKnown(Who));
			CHECK_EQ(Manager->Answer("POST", Place + "/password", FJsonDoc{{"master", Master}, {"password", "another one, and long"}}.dump(), Who).Status, 200);
			CHECK(!Manager->IsKnown(Who));
			CHECK_EQ(EnterWith(*Manager, "another one, and long").Status, 200);
			CHECK_EQ(EnterWith(*Manager, Master).Status, 403);
			CHECK(Has(TextOf(Gate.Own.Path / "strata.conf"), "admin_passwd = $argon2id$"));
		});
		Run("database manager: a backup arrives in pieces, each where the last one ended", []
		{
			const FGate Gate;
			const auto Manager = Gate.Manager();
			const Server::FHeaders Who = PassOf(*Manager);
			const auto Post = [&](const std::string& Path, const std::string& Body)
			{ return Manager->Answer("POST", Place + Path, Body, Who); };
			CHECK_EQ(Post("/upload", "{}").Status, 422);
			CHECK(Has(Post("/upload", FJsonDoc{{"size", INT64_MAX}}.dump()).Body, "no room"));
			const std::string Upload = FJsonDoc::parse(Post("/upload", R"({"size": 10})").Body)["id"];
			CHECK_EQ(FJsonDoc::parse(Post("/upload/" + Upload + "/0", "012345").Body)["received"], 6);
			CHECK_EQ(Post("/upload/" + Upload + "/0", "012345").Status, 409);
			CHECK_EQ(Post("/upload/" + Upload + "/6", "67890").Status, 409); // one byte more than was said
			CHECK_EQ(Post("/upload/" + Upload, "6789").Status, 404);
			CHECK_EQ(Post("/upload/guess/0", "x").Status, 404);
			CHECK_EQ(FJsonDoc::parse(Post("/upload/" + Upload + "/6", "6789").Body)["received"], 10);
			std::string Kept;
			for (const FileSystem::directory_entry& One : FileSystem::directory_iterator(Gate.Own.Path / "passing"))
			{
				Kept += TextOf(One.path());
			}
			CHECK_EQ(Kept, std::string("0123456789"));
		});
	}

	// One database with a partner and a file in it, and what is asked about it wherever it went.
	struct FAcme
	{
		FManagedWorld World;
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
		FJsonDoc Post(const std::string& Company, const std::string& Path, const FJsonDoc& Body, const Server::FHeaders& Who)
		{
			return FJsonDoc::parse(World.Send(Company + ".localhost", "POST", Path, Body.dump(), Who).Body);
		}
		void AddPartner(const std::string& Company, const Server::FHeaders& Who)
		{
			CHECK(Post(Company, "/api/models/res.partner/create", {{"values", {{"name", "Of acme"}}}}, Who).contains("id"));
		}
		int Partners(const std::string& Company, const Server::FHeaders& Who)
		{
			return Post(Company, "/api/models/res.partner/count", FJsonDoc::parse(R"({"domain": [["name", "=", "Of acme"]]})"), Who)["count"];
		}
		std::string Content(const std::string& Company, const Server::FHeaders& Who)
		{
			return World.Send(Company + ".localhost", "GET", "/api/files/" + std::to_string(File) + "/content", "", Who).Body;
		}
		bool IsSilent(const std::string& Company, const Server::FHeaders& Who)
		{
			return FJsonDoc::parse(World.Send(Company + ".localhost", "GET", "/api/session", "", Who).Body)["silent"];
		}
		std::string Upload(const std::string& Bytes)
		{
			const std::string Sent = World.Ask("localhost", "POST", "/api/databases/upload", {{"size", Bytes.size()}})["id"];
			const std::string Where = "/api/databases/upload/" + Sent + "/0";
			CHECK_EQ(World.Send("localhost", "POST", Where, Bytes, {}, "application/octet-stream").Status, Bytes.size() > 65536 ? 413 : 401);
			CHECK_EQ(World.Send("localhost", "POST", Where, Bytes, World.Pass, "application/octet-stream").Status, 200);
			return Sent;
		}
	};

	void MakeOne(FAcme& Of)
	{
		FManagedWorld& World = Of.World;
		CHECK_EQ(World.Ask("localhost", "GET", "/api/databases")["databases"], FJsonDoc::array());
		CHECK(Has(World.Send("localhost", "GET", "/api/session", "", {}).Body, "NoDatabaseHere"));
		CHECK(Has(Of.Create("acme", Of.Password)["error"]["message"].get<std::string>(), "no web address would open"));
		CHECK(Has(Of.Create("no good", Of.Password)["error"]["message"].get<std::string>(), "1 to 63 letters"));
		WriteText(World.Own.Path / "filestore" / Of.Acme / "left", "of an earlier one");
		CHECK(Has(Of.Create(Of.Acme, Of.Password)["error"]["message"].get<std::string>(), "still files of an earlier database"));
		FileSystem::remove_all(World.Own.Path / "filestore" / Of.Acme);
		// A password its own rules refuse: nothing of it is left.
		CHECK(Has(Of.Create(Of.Acme, "short")["problem"].get<std::string>(), "password"));
		CHECK(World.AllOfUser().empty());
		const FJsonDoc Made = Of.Create(Of.Acme, Of.Password);
		CHECK(Made["problem"] == "" && !Made.contains("backup"));
		CHECK(Has(Of.Create(Of.Acme, Of.Password)["error"]["message"].get<std::string>(), "already"));
		const FJsonDoc Listed = World.Ask("acme.localhost", "GET", "/api/databases")["databases"];
		CHECK(Listed.size() == 1 && Listed[0]["name"] == Of.Acme && Listed[0]["address"] == "acme.localhost" && Listed[0]["size"] > 1'000'000);
		// The administrator given is in it, and nobody called admin.
		CHECK_EQ(World.Send("acme.localhost", "POST", "/api/session/login", R"({"login": "admin", "password": "admin"})", {}).Status, 401);
	}

	void WorkTests()
	{
		Run("database manager: a database is made, copied, backed up, brought back and removed, with its people and files", []
		{
			if (!OnPostgres())
			{
				CHECK_ERROR("PostgreSQL", Core::MakeDatabase("host=127.0.0.1 port=1", "x"));
				return;
			}
			FAcme Of;
			FManagedWorld& World = Of.World;
			MakeOne(Of);
			const Server::FHeaders Boss = Of.EnterAt("acme");
			Of.AddPartner("acme", Boss);
			Of.File = Of.Post("acme", "/api/files", {{"name", "a.txt"}, {"size", 5}}, Boss)["id"];
			CHECK_EQ(World.Send("acme.localhost", "POST", "/api/files/" + std::to_string(Of.File) + "/0", "bytes", Boss, "application/octet-stream").Status, 200);

			// A silent copy: the same people, records and files, and from then on its own. What a server cut off left goes first.
			const std::string Left = "making " + Core::Crypto::Hex(Core::Crypto::RandomBytes(8));
			Core::MakeDatabase(World.AsUser(), Left);
			CHECK_EQ(World.Do("duplicate", {{"database", Of.Acme}, {"name", Of.Copy}, {"silent", true}})["problem"], "");
			CHECK(World.AllOfUser() == (FStrings{Of.Acme, Of.Copy}));
			const Server::FHeaders AtCopy = Of.EnterAt("copy");
			CHECK(Of.Partners("copy", AtCopy) == 1 && Of.Content("copy", AtCopy) == "bytes");
			CHECK(Of.IsSilent("copy", AtCopy) && !Of.IsSilent("acme", Boss));
			Of.AddPartner("copy", AtCopy);
			CHECK(Of.Partners("copy", AtCopy) == 2 && Of.Partners("acme", Boss) == 1);

			// A backup, fetched without a pass by who has its address.
			CHECK_EQ(World.Do("backup", {{"database", "none"}, {"files", true}})["error"]["message"], "there is no database called none");
			{ // while another server changes databases, none is backed up (F26)
				const Core::FDatabasesLock Other(World.AsUser());
				CHECK(Has(World.Do("backup", {{"database", Of.Acme}, {"files", true}})["problem"].get<std::string>(), "another server"));
			}
			const FJsonDoc Made = World.Do("backup", {{"database", Of.Acme}, {"files", true}});
			CHECK_EQ(Made["problem"], "");
			CHECK(Made["done"] > 0 && Made["of"] > Made["done"]); // what was said last: the dump done, the file still to come
			const Server::FReply Fetched = World.Send("localhost", "GET", Made["backup"]["link"], "", {});
			CHECK(Fetched.Status == 200 && Fetched.Body.size() == Made["backup"]["size"].get<size_t>() && Has(Fetched.Header("Content-Disposition"), Of.Acme + "_"));

			// Removed only when its name is typed again; then nothing of it is left, and the copy has files of its own.
			CHECK(Has(World.Do("remove", {{"database", Of.Acme}, {"name", "acme"}})["error"]["message"].get<std::string>(), "nothing was removed"));
			CHECK_EQ(World.Do("remove", {{"database", Of.Acme}, {"name", Of.Acme}})["problem"], "");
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
			const std::string Half = World.Ask("localhost", "POST", "/api/databases/upload", {{"size", 10}})["id"];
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
				CHECK(Has(World.Do("restore", With)["error"]["message"].get<std::string>(), "\"copy\" has to be true or false"));
			}
			CHECK(Has(Restore(Of.Upload("no backup"))["problem"].get<std::string>(), "not a zip"));
			// Records PostgreSQL cannot read: said, and nothing of them is left, the files neither.
			const FileSystem::path Bad = World.Own.Path / "bad.zip";
			WriteZip(Bad, {{"manifest.json", R"({"strata_backup": 1})"}, {"records.dump", "no dump"}, {"filestore/ab/ab" + std::string(62, '1'), "f"}});
			CHECK(Has(Restore(Of.Upload(TextOf(Bad)))["problem"].get<std::string>(), "pg_restore did not go well"));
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

			// The backup made is fetched for an hour, and what was sent for six after its use; then nothing of them is left.
			const auto Passing = [&]
			{ return std::distance(FileSystem::directory_iterator(World.Own.Path / "passing"), FileSystem::directory_iterator()); };
			CHECK(Passing() > 0);
			World.Manager->MoveClockForTests(std::chrono::minutes(30)); // half the hour: a busy computer may take minutes to get here
			CHECK_EQ(World.Send("localhost", "GET", Made["backup"]["link"], "", {}).Status, 200);
			World.Manager->MoveClockForTests(std::chrono::minutes(31));
			CHECK_EQ(World.Send("localhost", "GET", Made["backup"]["link"], "", {}).Status, 404);
			World.Manager->MoveClockForTests(std::chrono::hours(6));
			CHECK_EQ(World.Send("localhost", "GET", Made["backup"]["link"], "", {}).Status, 404);
			CHECK_EQ(Passing(), 0);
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
			Databases::FServersSetup Serving{StrataProgram(), [](const std::string&)
			{ return FStrings{"serves nothing"}; }};
			Databases::FDatabaseServers Servers(Serving, [&]
			{ return Made; });
			const Databases::FDatabaseWork Work(Setup, Servers, [](uint64_t, uint64_t) {});
			const std::string Key(64, 'a');
			// A database as Strata leaves it: where it says its files are, its name in the bucket marked by it or not, and a file there.
			const auto Make = [&](const std::string& Name, const std::string& Own, const std::string& Before, const std::string& Home, bool bMarked)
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
				if (bMarked)
				{
					House.Set(Own + "/database", {Core::ReadFilesPlace(Server::ConnectionOf(Setup.Options, Name))->Fingerprint, 100});
				}
				House.Set(Own + "/" + Key + "/000000000000", {"bytes of " + Name, 100});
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
			const std::string Lone = World.Before + "lone", Source = World.Before + "source", Unopened = World.Before + "unopened";
			const std::string Waiting = World.Before + "waiting", Done = World.Before + "done", Copying = World.Before + "copying", Copied = World.Before + "copied";
			Make(Lone, Id(1), "", "bucket the-bucket", true);
			const std::string Odd = World.Before + "odd";
			Make(Odd, "x", "", "", true); // what no database's id is: never asked of the bucket
			House.Set(Id(1) + "-more/" + Key, {"somebody else's", 100});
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
		});
		Run("database manager: a database it makes tells \u00c9 from \u00e9 whatever language PostgreSQL was set up with, and a copy keeps its source's (384)", []
		{
			if (!OnPostgres())
			{
				CHECK_ERROR("PostgreSQL", Core::KnowsUnicodeCapitals("host=127.0.0.1 port=1"));
				return;
			}
			FManagedWorld World;
			const std::string Made = World.Before + "letters", Copy = World.Before + "lettercopy";
			Core::MakeDatabase(World.AsUser(), Made);
			Core::MakeDatabase(World.AsUser(), Copy, Made);
			CHECK(Core::KnowsUnicodeCapitals(World.AsUser() + " dbname=" + Made));
			Core::FPostgresConnection Connection(GPostgres);
			Core::FParams Named;
			Named.Push(Made);
			Named.Push(Copy);
			const Core::FQueryResult Found = Connection.RunPrepared("SELECT current_setting('server_version_num')::int >= 170000, (SELECT string_agg(datlocprovider::text, '' ORDER BY datname) "
			                                                        "FROM pg_catalog.pg_database WHERE datname IN ($1, $2))",
			                                                        Named, "reading how the databases tell capitals");
			const std::string Providers = PQgetvalue(Found.get(), 0, 1);
			CHECK_EQ(Providers, std::string(PQgetvalue(Found.get(), 0, 0)) == "t" ? std::string("bb") : Providers); // the copy first, by name
			// One made without a language knows A to Z only, and is said to; a copy of it keeps that, as its server asks.
			const std::string Plain = World.Before + "plain", PlainCopy = World.Before + "plaincopy";
			Core::FPostgresConnection AsOwner(World.AsUser());
			AsOwner.RunStatement("CREATE DATABASE " + AsOwner.QuotedName(Plain) + " ENCODING 'UTF8' LOCALE_PROVIDER libc LOCALE 'C' TEMPLATE template0", "making a database without a language");
			Core::MakeDatabase(World.AsUser(), PlainCopy, Plain);
			CHECK(!Core::KnowsUnicodeCapitals(World.AsUser() + " dbname=" + Plain) && !Core::KnowsUnicodeCapitals(World.AsUser() + " dbname=" + PlainCopy));
		});
		Run("database manager: a database is copied or removed while its own user is connected to it, and removed by a superuser while anybody is, but not while another user is", []
		{
			if (!OnPostgres())
			{
				CHECK_ERROR("PostgreSQL", Core::RemoveDatabase("host=127.0.0.1 port=1", "x"));
				return;
			}
			FManagedWorld World;
			const std::string Held = World.Before + "held";
			Core::MakeDatabase(World.AsUser(), Held);
			{
				Core::FPostgresConnection Own(World.AsUser() + " dbname=" + Held);
				Core::MakeDatabase(World.AsUser(), Held + "2", Held); // PostgreSQL copies none that somebody is connected to
				CHECK(World.AllOfUser().size() == 2);
				Core::RemoveDatabase(World.AsUser(), Held + "2");
			}
			{
				Core::FPostgresConnection Own(World.AsUser() + " dbname=" + Held);
				Core::RemoveDatabase(World.AsUser(), Held);
				CHECK(World.AllOfUser().empty());
			}
			// Another user's connection is not ended by one who may not: the database stays. It is not tried again when the round
			// ended nobody, even if the other has gone meanwhile. A superuser ends it.
			Core::MakeDatabase(World.AsUser(), Held);
			std::optional<Core::FPostgresConnection> Other(std::in_place, GPostgres + " dbname=" + Held);
			FRemoval Removing([&]
			{ Core::RemoveDatabase(World.AsUser(), Held); });
			WaitForOneDrop(World.User, Removing.bOver);
			Other.reset();
			CHECK(Has(Removing.Wait(), "could not carry out removing a database")); // PostgreSQL: "being accessed by other users"
			CHECK(World.AllOfUser() == FStrings{Held});
			Other.emplace(GPostgres + " dbname=" + Held);
			Core::RemoveDatabase(GPostgres, Held);
			CHECK(World.AllOfUser().empty());
		});
		Run("database manager: a database is removed while a connection of its user keeps coming back, as a pool's does, and one held long by another is given up", []
		{
			if (!OnPostgres())
			{
				CHECK_ERROR("PostgreSQL", Core::RemoveDatabase("host=127.0.0.1 port=1", "x"));
				return;
			}
			FManagedWorld World;
			const std::string Held = World.Before + "pooled";
			Core::MakeDatabase(World.AsUser(), Held);
			// Another holds it (a comment is being written on it): the removal is given up after half a minute. The other lets go
			// after five, so that a removal that waits on does not wait for ever.
			Core::FPostgresConnection Super(GPostgres);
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
				return;
			}
			FManagedWorld World;
			const std::string Kept = World.Before + "kept", Half = World.Before + "half";
			// Of names the manager does not serve: one that it would not give, one that no address opens.
			const std::string Spaced = World.Before + "half one", Dotted = World.Before + "half.one";
			for (const std::string& Name : {Kept, Half, Spaced, Dotted})
			{
				Core::MakeDatabase(World.AsUser(), Name);
			}
			for (const std::string& Name : {Half, Spaced, Dotted})
			{
				MarkHalfRemoved(Name);
			}
			const std::vector<Core::FKeptDatabase> All = Core::ListDatabases(World.AsUser());
			CHECK(All.size() == 4 && std::ranges::count_if(All, [](const Core::FKeptDatabase& One)
			{ return One.bHalfRemoved && One.Size == 0; }) == 3);
			CHECK(World.Names() == FStrings{Kept}); // no server is started for one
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
			CHECK(Has(World.Do("duplicate", {{"database", Half}, {"name", World.Before + "copy"}, {"silent", true}})["error"]["message"].get<std::string>(), "there is no database called"));
			CHECK(Has(World.Do("backup", {{"database", Half}, {"files", false}})["error"]["message"].get<std::string>(), "there is no database called"));
			for (const std::string& Name : {Spaced, Dotted})
			{
				CHECK(Has(World.Do("remove", {{"database", Name}, {"name", Name}})["error"]["message"].get<std::string>(), "there is no database called"));
			}
			CHECK_EQ(World.Do("remove", {{"database", Half}, {"name", Half}})["problem"], "");
			const FStrings Left = World.AllOfUser();
			CHECK(std::set<std::string>(Left.begin(), Left.end()) == (std::set<std::string>{Kept, Spaced, Dotted, Fresh}));
			// A size that cannot be read for another reason is said as PostgreSQL said it.
			Core::FPostgresConnection Super(GPostgres);
			Super.RunStatement("REVOKE CONNECT ON DATABASE " + Super.QuotedName(Kept) + " FROM PUBLIC, " + Super.QuotedName(World.User), "taking away the right to connect");
			CHECK_ERROR("reading the size of a database", Core::ListDatabases(World.AsUser()));
			Core::RemoveDatabase(World.AsUser(), Kept);
		});
		Run("database manager: a superuser of PostgreSQL brings no backup back, and what was left half made is cleared away", []
		{
			if (!OnPostgres())
			{
				CHECK_ERROR("PostgreSQL", Core::ReachesServerComputer("host=127.0.0.1 port=1"));
				return;
			}
			FManagedWorld World(true);
			CHECK(Core::ReachesServerComputer(World.AsUser()) && Core::IsDatabaseName(World.AsUser(), "POSTGRES") && !Core::IsDatabaseName(World.AsUser(), World.Before));
			const std::string Sent = World.Ask("localhost", "POST", "/api/databases/upload", {{"size", 0}})["id"];
			CHECK(Has(World.Do("restore", {{"upload", Sent}, {"name", World.Before + "a"}, {"copy", true}, {"silent", true}})["problem"].get<std::string>(), "superuser"));
			const std::string Half = "making " + Core::Crypto::Hex(Core::Crypto::RandomBytes(8));
			Core::MakeDatabase(World.AsUser(), Half);
			WriteText(World.Own.Path / "filestore" / Half / "x", "half made");
			// Others that only begin the same are left, database and files: one leads out of the file store (on Windows to
			// "stranger ..." beside it), one is too short, one is written in capitals, as MadeUpName never writes.
			const std::string Hex = Core::Crypto::Hex(Core::Crypto::RandomBytes(8));
			std::string Capitals = Hex;
			std::ranges::transform(Capitals, Capitals.begin(), [](unsigned char Letter)
			{ return static_cast<char>(std::toupper(Letter)); });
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
				CHECK(Has(World.Do("create", Asked)["error"]["message"].get<std::string>(), "needs a login and a password"));
			}
			const auto LeftNow = [&]
			{
				const FStrings All = World.AllOfUser();
				return std::set<std::string>(All.begin(), All.end());
			};
			const FJsonDoc Short = {{"name", World.Before + "a"}, {"login", "boss"}, {"password", "short"}};
			{
				const Core::FDatabasesLock Other(World.AsUser());
				CHECK(Has(World.Do("create", Short)["problem"].get<std::string>(), "another server"));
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
			const std::string Old = "making " + Core::Crypto::Hex(Core::Crypto::RandomBytes(8)), Recent = "making " + Core::Crypto::Hex(Core::Crypto::RandomBytes(8));
			const std::string OldBackup = Core::Crypto::Hex(Core::Crypto::RandomBytes(16)), NotStrata = Core::Crypto::Hex(Core::Crypto::RandomBytes(15));
			Leave(Old, true);
			Leave(Recent, false);
			Leave(OldBackup, true);
			Leave(NotStrata, true);
			CHECK(Has(World.Do("create", Short)["problem"].get<std::string>(), "password"));
			CHECK(!FileSystem::exists(Passing / Old) && !FileSystem::exists(Passing / OldBackup));
			CHECK(FileSystem::exists(Passing / Recent) && FileSystem::exists(Passing / NotStrata));
			CHECK(LeftNow() == Strangers && !FileSystem::exists(World.Own.Path / "filestore" / Half) && FileSystem::exists(World.Own.Path / Away / "x"));
		});
		Run("database manager: a user that may start programs or reach files on PostgreSQL's computer brings no backup back either", []
		{
			if (!OnPostgres())
			{
				Skip("rights on PostgreSQL's computer are PostgreSQL's");
				return;
			}
			FManagedWorld World(false);
			Core::FPostgresConnection Connection(GPostgres);
			const Core::FSql User = Connection.QuotedName(World.User), Super = Connection.QuotedName(World.Before + "super");
			Connection.RunStatement("CREATE ROLE " + Super + " SUPERUSER NOLOGIN", "making a superuser nobody logs in as");
			CHECK(!Core::ReachesServerComputer(World.AsUser()));
			const std::vector<std::pair<Core::FSql, Core::FSql>> Rights{
				{"GRANT pg_execute_server_program TO " + User, "REVOKE pg_execute_server_program FROM " + User},
				{"GRANT pg_read_server_files TO " + User, "REVOKE pg_read_server_files FROM " + User},
				{"GRANT pg_write_server_files TO " + User, "REVOKE pg_write_server_files FROM " + User},
				{"GRANT " + Super + " TO " + User, "REVOKE " + Super + " FROM " + User},
				{"ALTER ROLE " + User + " CREATEROLE", "ALTER ROLE " + User + " NOCREATEROLE"}};
			for (const auto& [Given, Taken] : Rights)
			{
				Connection.RunStatement(Given, "giving a right");
				CHECK(Core::ReachesServerComputer(World.AsUser()));
				Connection.RunStatement(Taken, "taking it back");
				CHECK(!Core::ReachesServerComputer(World.AsUser()));
			}
			Connection.RunStatement("GRANT pg_execute_server_program TO " + User, "giving a right");
			const std::string Sent = World.Ask("localhost", "POST", "/api/databases/upload", {{"size", 0}})["id"];
			CHECK(Has(World.Do("restore", {{"upload", Sent}, {"name", World.Before + "a"}, {"copy", true}, {"silent", true}})["problem"].get<std::string>(), "start programs"));
			Connection.RunStatement("REVOKE pg_execute_server_program FROM " + User, "taking it back");
			Connection.RunStatement("DROP ROLE " + Super, "removing the superuser");
		});
	}
} // namespace

static const FArea GArea("database_manager", {}, []
{
	GateTests();
	WorkTests();
});
