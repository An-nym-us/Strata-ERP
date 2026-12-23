// Many databases behind one front door: which address opens which, what passes between the two servers, and the real thing with
// two databases and a server process for each.
#include "databases/DatabasesWorld.h"
#include "databases/DatabaseNames.h"
#include "databases/DatabaseWork.h"
#include "databases/FrontDoor.h"
#include "server/HttpEdge.h"
#include "storage/PostgresDatabases.h"

#include "worlds/PretendMail.h"

using namespace Strata;

namespace
{
	const std::string Local = "127.0.0.1";

	std::string HeaderOf(const Server::FHeaders& In, const std::string& Name)
	{
		for (const auto& [Key, Value] : In)
		{
			if (Key == Name)
			{
				return Value;
			}
		}
		return "";
	}

	// Two databases on the tests' PostgreSQL, whose names no other run has, and a front door to them.
	struct FTwoDatabases
	{
		std::string Before = NameOnServer("");
		std::filesystem::path Files = OwnTempPath("front_files");
		std::vector<std::string> Names = {Before + "acme", Before + "bolt"};
		std::shared_ptr<Databases::FDatabaseServers> Servers;
		Server::FServer Door;

		FTwoDatabases()
		{
			for (const std::string& Name : Names)
			{
				Core::MakeDatabase(GPostgres, Name);
			}
			Databases::FServersSetup Setup;
			Setup.Program = StrataProgram();
			Setup.PatienceSeconds = 600; // however busy the computer is
			Setup.Words = [this](const std::string& Name)
			{ return WordsFor("serve", Name, Files); };
			Servers = std::make_shared<Databases::FDatabaseServers>(Setup, [this]
			{ return Names; });
			Door.AnswerWith(Databases::AnswersOfDatabases(Before + "%d", Servers));
			std::string ErrorText;
			CHECK(Door.Start(Local, 0, ErrorText));
		}
		~FTwoDatabases()
		{
			Door.Stop();
			const std::vector<std::string> Made = {Before + "acme", Before + "bolt"};
			Names.clear();
			Servers->Refresh();
			for (const std::string& Name : Made)
			{
				Core::RemoveDatabase(GPostgres, Name);
			}
			std::error_code Ignored;
			std::filesystem::remove_all(Files, Ignored);
		}
		FTwoDatabases(const FTwoDatabases&) = delete;
		FTwoDatabases& operator=(const FTwoDatabases&) = delete;

		Server::FReply Ask(const std::string& Company, const std::string& Method, const std::string& Path, const std::string& Body = "", Server::FHeaders Who = {}, const std::string& Kind = "application/json")
		{
			Who.emplace_back("Host", Company + ".localhost:" + std::to_string(Door.Port()));
			return Server::Request(Local, Door.Port(), Method, Path, Body, Who, Kind);
		}
		// Logs the administrator in for the first time, and gives what says who they are from then on.
		Server::FHeaders Enter(const std::string& Company)
		{
			const Server::FReply In = Ask(Company, "POST", "/api/session/login", R"({"login": "admin", "password": "admin"})");
			CHECK_EQ(In.Status, 200);
			const Server::FReply Chosen = Ask(Company, "POST", "/api/session/password", FJsonDoc{{"old", "admin"}, {"new", "Of " + Company + " alone 73"}}.dump(), {{"Cookie", "session_id=" + CookieSet(In, "session_id")}});
			CHECK_EQ(Chosen.Status, 200);
			return {{"Cookie", "session_id=" + CookieSet(Chosen, "session_id")}};
		}
	};

	void NameTests()
	{
		Run("databases: the address of each, as it looks from where one is", []
		{
			const auto Address = [](const char* Filter, const char* Name, const char* Host)
			{ return Databases::AddressOf(Filter, Name, Host); };
			CHECK_EQ(Address("%d", "Acme", "localhost"), std::string("acme.localhost"));
			CHECK_EQ(Address("%d", "acme", "127.0.0.1"), std::string("acme.localhost"));
			CHECK_EQ(Address("%d", "acme", "bolt.localhost"), std::string("acme.localhost"));
			CHECK_EQ(Address("^%d$", "acme", "example.com"), std::string("acme.example.com"));
			CHECK_EQ(Address("%d", "acme", "manage.example.com"), std::string("acme.example.com"));
			CHECK_EQ(Address("%d", "acme", "server"), std::string("acme.server"));
			CHECK_EQ(Address("erp_%d_2", "erp_acme_2", "localhost"), std::string("acme.localhost"));
			CHECK_EQ(Address("%h", "acme.com", "localhost"), std::string("acme.com"));
			CHECK_EQ(Address("only", "only", "any.where"), std::string("any.where"));
			CHECK_EQ(Address("%d", "a.b", "localhost"), std::string());
			CHECK_EQ(Address("%d-%h", "a-b", "localhost"), std::string()); // which part is which cannot be told
			for (const auto& [Filter, Name] : {std::pair<std::string, std::string>{"%d", "acme"}, {"erp_%d_2", "erp_acme_2"}, {"%h", "acme"}})
			{ // what it gives opens the database again
				CHECK_EQ(Databases::NameByAddress(Filter, Databases::AddressOf(Filter, Name, "localhost")), Name);
			}
		});
		Run("databases: what one may be called", []
		{
			for (const std::string& Good : {std::string("a"), std::string("Acme-2.b_c"), std::string("0"), std::string(63, 'x'), std::string("a.b-")})
			{
				CHECK_EQ(Databases::WhyNoName(Good), std::string());
			}
			for (const std::string& Bad : {std::string(), std::string(64, 'x'), std::string("-a"), std::string(".a"), std::string("_a"), std::string("a b"), std::string("a'b"), std::string("a\"b"), std::string("a/b"), std::string("café"), std::string("a\nb"), std::string("acme.")})
			{
				CHECK(Has(Databases::WhyNoName(Bad), "1 to 63 letters"));
			}
			// Windows takes these for devices, not folders (problem 359); elsewhere they are names like any other.
			for (const char* Device : {"con", "NUL", "com1"})
			{
#ifdef _WIN32
				CHECK(Has(Databases::WhyNoName(Device), "the name of a device"));
#else
				CHECK_EQ(Databases::WhyNoName(Device), std::string());
#endif
			}
			CHECK_EQ(Databases::WhyNoName("console"), std::string());
			// The files of any name are one folder of the file store; Windows would make "acme." and "acme " the folder of "acme".
			Server::FServerSettings Options;
			Options.DataFolder = "data";
			CHECK(Databases::FilesOf(Options, "making 0a") == std::filesystem::path("data") / "filestore" / "making 0a");
			for (const char* Elsewhere : {"", ".", "..", "a/b", "a\\b", "c:x", "acme.", "acme "})
			{
				CHECK_ERROR("cannot name a folder", Databases::FilesOf(Options, Elsewhere));
			}
		});
		Run("databases: the address says which, as Odoo's dbfilter does", []
		{
			const auto Name = [](const char* Filter, const char* Host)
			{ return Databases::NameByAddress(Filter, Host); };
			CHECK_EQ(Name("%d", "acme.example.com"), std::string("acme"));
			CHECK_EQ(Name("^%d$", "acme.example.com"), std::string("acme"));
			CHECK_EQ(Name("%d", "www.acme.example.com"), std::string("acme"));
			CHECK_EQ(Name("%d", "acme"), std::string("acme"));
			CHECK_EQ(Name("%h", "acme.example.com"), std::string("acme.example.com"));
			CHECK_EQ(Name("%h", "www.acme.com"), std::string("www.acme.com"));
			CHECK_EQ(Name("erp_%d_2", "acme.example.com"), std::string("erp_acme_2"));
			CHECK_EQ(Name("only", "anything.at.all"), std::string("only"));
			CHECK_EQ(Name("%d", ""), std::string());
			CHECK_EQ(Name("%d", ".example.com"), std::string());
			CHECK_EQ(Name("%x", "acme"), std::string()); // no such sign
			CHECK_EQ(Name("%d", "a'b.example.com"), std::string());
			CHECK(Databases::IsSameName("Acme", "aCME") && !Databases::IsSameName("acme", "acme2"));
		});
		Run("databases: one that no address opens is left alone", []
		{
			const auto Can = [](const char* Filter, const char* Name)
			{ return Databases::CanBeOpened(Filter, Name); };
			CHECK(Can("%d", "acme") && Can("^%h$", "acme") && Can("only", "Only") && Can("erp_%d", "ERP_acme") && Can("%d_erp", "acme_erp") && Can("a%d-%hz", "axz"));
			CHECK(!Can("%d_erp", "acme_erq") && Can("%d_%h", "a.b_c")); // several signs: the dot is not asked about
			CHECK(!Can("only", "other") && !Can("erp_%d", "acme") && !Can("erp_%d", "erp_") && !Can("%d_erp", "acme") && !Can("^only$", "only2"));
			CHECK(!Can("%d", "acme.old") && Can("%h", "acme.old")); // the first part of an address has no dot
		});
	}

	// Answers that say what came in, for the edge by itself.
	class FEcho : public Server::IAnswers
	{
	public:
		bool IsThere(const Server::FHeaders& In) override
		{
			return HeaderOf(In, Server::HostName) != "nobody.localhost";
		}
		bool IsKnown(const std::string&, const Server::FHeaders& In) override
		{
			return HeaderOf(In, "Cookie") == "known";
		}
		Server::FReply Answer(const std::string& Method, const std::string& Path, const std::string& Body, const Server::FHeaders& In) override
		{
			if (Path == "/file")
			{
				Server::FReply File;
				File.Size = 5;
				File.Read = [](uint64_t At, size_t Most)
				{ return std::string("bytes").substr(static_cast<size_t>(At), Most); };
				File.Headers = {{"Content-Type", "text/plain"}, {"Cache-Control", "private"}};
				return File;
			}
			FJsonDoc Out = {{"method", Method}, {"path", Path}, {"size", Body.size()}};
			for (const auto& [Name, Value] : In)
			{
				Out["in"][Name] = Value;
			}
			Server::FReply Said;
			Said.Status = 200;
			Said.Body = Out.dump();
			return Said;
		}
	};

	void EdgeTests()
	{
		Run("front door: a server behind one answers nobody who does not know its secret, and believes whoever does", []
		{
			Server::FServer Behind;
			std::string ErrorText;
			Behind.AnswerWith(std::make_shared<FEcho>());
			Behind.StandBehind("the secret");
			CHECK(Behind.Start(Local, 0, ErrorText));
			const auto Ask = [&](const std::string& Method, const std::string& Path, const Server::FHeaders& In, const std::string& Body = "")
			{ return Server::Request(Local, Behind.Port(), Method, Path, Body, In); };
			const Server::FHeaders Said = {{Server::RemoteAddress, "203.0.113.7"}, {Server::EncryptedConnection, "1"}, {Server::HostName, "acme.example.com"}, {Server::PageAddress, "https://acme.example.com"}, {Server::QueryString, "a=%26"}};
			for (const char* Wrong : {"", "the secre", "the secrets"})
			{
				Server::FHeaders In = Said;
				In.emplace_back(Server::Behind::Secret, Wrong);
				CHECK_EQ(Ask("GET", "/x", In).Status, 403);
				CHECK_EQ(Ask("POST", "/x", In, "{}").Status, 403);
			}
			CHECK_EQ(Ask("GET", "/x", Said).Status, 403);
			Server::FHeaders In = Said;
			In.emplace_back(Server::Behind::Secret, "the secret");
			const FJsonDoc Got = FJsonDoc::parse(Ask("GET", "/x", In).Body);
			for (const auto& [Name, Value] : Said)
			{
				CHECK_EQ(Got["in"][Name], Value);
			}
			CHECK(!Got["in"].contains(Server::Behind::Secret));
			const FJsonDoc Passed = FJsonDoc::parse(Ask("GET", "/x%3Fy?mine", In).Body); // the path the front door wrote; its query string
			CHECK(Passed["path"] == "/x?y" && Passed["in"][Server::QueryString] == "a=%26");
			// Whether somebody is known, and a file in pieces.
			In.emplace_back(Server::Behind::AsksWhether, "1");
			CHECK_EQ(Ask("GET", "/x", In).Status, 401);
			In.emplace_back("Cookie", "known");
			CHECK_EQ(Ask("GET", "/x", In).Status, 204);
			std::erase_if(In, [](const auto& One)
			{ return One.first == Server::Behind::AsksWhether; });
			const Server::FReply Length = Ask("GET", "/file", In);
			CHECK(Length.Status == 200 && Length.Body.empty() && Length.Header(Server::Behind::FileSize) == "5" && Length.Header("Cache-Control") == "private" && Length.Header("Content-Type") == "text/plain");
			for (const auto& [At, Bytes] : std::map<std::string, std::string>{{"0", "bytes"}, {"3", "es"}, {"5", ""}, {"99", ""}})
			{
				Server::FHeaders Piece = In;
				Piece.emplace_back(Server::Behind::FileAt, At);
				CHECK_EQ(Ask("GET", "/file", Piece).Body, Bytes);
			}
		});
		Run("front door: what a request says of itself is not believed; an address with nothing at it says so", []
		{
			Server::FServer Door;
			std::string ErrorText;
			Door.AnswerWith(std::make_shared<FEcho>());
			CHECK(Door.Start(Local, 0, ErrorText));
			const std::string Port = ":" + std::to_string(Door.Port());
			const auto Ask = [&](const std::string& Host, Server::FHeaders In = {}, const std::string& Body = "")
			{
				In.emplace_back("Host", Host);
				return Server::Request(Local, Door.Port(), Body.empty() ? "GET" : "POST", "/x", Body, In);
			};
			const FJsonDoc Got = FJsonDoc::parse(Ask("Acme.localhost" + Port, {{Server::RemoteAddress, "203.0.113.7"}, {Server::EncryptedConnection, "1"}, {Server::HostName, "other.localhost"}, {Server::PageAddress, "https://x"}, {Server::QueryString, "forged"}, {Server::Behind::Secret, "x"}}).Body);
			CHECK_EQ(Got["in"][Server::RemoteAddress], Local);
			CHECK_EQ(Got["in"][Server::EncryptedConnection], "");
			CHECK_EQ(Got["in"][Server::HostName], "acme.localhost");
			CHECK_EQ(Got["in"][Server::PageAddress], "");
			CHECK_EQ(Got["in"][Server::QueryString], "");
			const FJsonDoc Queried = FJsonDoc::parse(Server::Request(Local, Door.Port(), "GET", "/x%3Fy?a=%26&b", "", {{"Host", "acme.localhost" + Port}}).Body);
			CHECK(Queried["path"] == "/x?y" && Queried["in"][Server::QueryString] == "a=%26&b"); // the query string as it was sent
			const Server::FReply Spaced = Server::Request(Local, Door.Port(), "GET", "/x%20y%09z%7F", "", {{"Host", "acme.localhost" + Port}});
			CHECK(Spaced.Status == 200 && FJsonDoc::parse(Spaced.Body)["path"] == "/x y\tz\x7f");               // what a request line may not hold, passed on all the same
			CHECK_EQ(Ask("nobody.localhost" + Port, {{"Origin", "http://acme.localhost" + Port}}).Status, 403); // refused first, and so for every address
			const Server::FReply Nothing = Ask("nobody.localhost" + Port);
			CHECK(Nothing.Status == 404 && Has(Nothing.Body, "there is nothing here"));
			CHECK_EQ(Ask("acme.example.com").Status, 403);
			CHECK_EQ(Ask("evil-localhost").Status, 403);
			// A page may ask the address it came from, and not its neighbour's.
			CHECK_EQ(Ask("acme.localhost" + Port, {{"Origin", "http://acme.localhost" + Port}}).Status, 200);
			CHECK_EQ(Ask("acme.localhost" + Port, {{"Origin", "http://bolt.localhost" + Port}}).Status, 403);
			// A large body is only read from somebody who is known.
			const std::string Large(size_t(70) * 1024, ' ');
			CHECK_EQ(Ask("acme.localhost" + Port, {}, Large).Status, 413);
			CHECK_EQ(FJsonDoc::parse(Ask("acme.localhost" + Port, {{"Cookie", "known"}}, Large).Body)["size"], Large.size());
		});
	}

	void ServerTests()
	{
		Run("front door: a server that does not open says so at once, and is left alone for a moment", []
		{
			std::atomic<int> Starts = 0;
			Databases::FServersSetup Setup;
			Setup.Program = Core::OwnProgram();
			Setup.PatienceSeconds = 600;
			Setup.Words = [&](const std::string&)
			{
				++Starts;
				return std::vector<std::string>{"--clean", "a run that never was"}; // ends without a word
			};
			Databases::FDatabaseServer Server(Setup, "broken");
			for (int Time = 0; Time < 2; ++Time)
			{
				const Server::FReply Got = Server.Ask("GET", "/api", "", {});
				CHECK(Got.Status == 503 && Has(Got.Body, "cannot be opened") && Got.Header("Retry-After") == "5");
			}
			CHECK_EQ(Starts.load(), 1);
		});
		Run("front door: a database paused is reached by nobody and its server stops; resumed, it is started again", []
		{
			std::atomic<int> Starts = 0;
			Databases::FServersSetup Setup;
			Setup.Program = Core::OwnProgram();
			Setup.PatienceSeconds = 1;
			Setup.Words = [&](const std::string&)
			{ ++Starts; return std::vector<std::string>{"--say-words"}; };
			Databases::FDatabaseServer Server(Setup, "paused");
			Server.KeepRunning();
			CHECK_EQ(Starts.load(), 1);
			Server.Pause("this database is being copied");
			const Server::FReply Got = Server.Ask("GET", "/api", "", {});
			CHECK(Got.Status == 503 && Has(Got.Body, "being copied") && Got.Header("Retry-After") == "5");
			CHECK_EQ(Starts.load(), 1);
			Server.Resume();
			CHECK_EQ(Starts.load(), 2);
			CHECK(Has(Server.Ask("GET", "/api", "", {}).Body, "still being opened"));
		});
		Run("front door: databases are looked for when one is asked for that nobody knows, and one gone is let go of", []
		{
			std::atomic<int> Starts = 0, Looks = 0;
			FStrings There = {"acme"};
			Databases::FServersSetup Setup;
			Setup.Program = Core::OwnProgram();
			Setup.PatienceSeconds = 1;
			Setup.Words = [&](const std::string&)
			{ ++Starts; return std::vector<std::string>{"--say-words"}; };
			Databases::FDatabaseServers Servers(Setup, [&]
			{ ++Looks; return There; });
			CHECK(Servers.Of("ACME") != nullptr);
			CHECK(Looks == 1 && Starts == 1); // started before anybody asks it something
			const auto Before = std::chrono::steady_clock::now();
			CHECK(Servers.Of("bolt") == nullptr && Servers.Of("bolt") == nullptr);
			if (std::chrono::steady_clock::now() - Before < std::chrono::seconds(4)) // however busy the computer is
			{
				CHECK_EQ(Looks.load(), 1);
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(5100));
			CHECK(Servers.Of("") == nullptr && Looks == 1); // no name, nothing to look for
			There = {"bolt"};
			CHECK(Servers.Of("bolt") != nullptr && Looks == 2 && Starts == 2);
			CHECK(Servers.Names() == FStrings{"bolt"} && Servers.Of("acme") == nullptr);
			CHECK_EQ(std::string(Servers.StateOf("acme")), "broken");
			CHECK_ERROR("there is no database called acme", Databases::FDatabaseServers::FPause(Servers, "acme", "x"));
			{
				const Databases::FDatabaseServers::FPause Pause(Servers, "bolt", "this database is being copied");
				CHECK(Has(Servers.Of("bolt")->Ask("GET", "/api", "", {}).Body, "being copied"));
			}
			CHECK(Has(Servers.Of("bolt")->Ask("GET", "/api", "", {}).Body, "still being opened"));
			{
				Databases::FDatabaseServers::FPause Pause(Servers, "bolt", "this database is being removed");
				Pause.StayPaused();
			}
			CHECK(Has(Servers.Of("bolt")->Ask("GET", "/api", "", {}).Body, "being removed"));
		});
		Run("front door: only the ready line made with the run's secret says where its server is, and only once", []
		{
			const auto Answering = [](const std::string& Says)
			{
				return [Says](Pretend::FTalk& Talk)
				{
					std::string Line;
					while (Talk.ReadLine(Line) && !Line.empty())
					{
					}
					Talk.Write("HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: " + std::to_string(Says.size()) + "\r\nConnection: close\r\n\r\n" + Says);
				};
			};
			const Pretend::FListener Real(false, Answering("the real one")), Other(false, Answering("somebody else"));
			Databases::FServersSetup Setup;
			Setup.Program = Core::OwnProgram();
			Setup.PatienceSeconds = 600;
			Setup.Words = [&](const std::string&)
			{ return std::vector<std::string>{"--behind-door", std::to_string(Real.Port), std::to_string(Other.Port)}; };
			Databases::FDatabaseServer Server(Setup, "door");
			for (int Time = 0; Time < 3; ++Time)
			{
				CHECK_EQ(Server.Ask("GET", "/api", "", {}).Body, std::string("the real one"));
			}
		});
		Run("front door: one that takes long is waited for, and then said to be opening", []
		{
			Databases::FServersSetup Setup;
			Setup.Program = Core::OwnProgram();
			Setup.PatienceSeconds = 1;
			Setup.Words = [](const std::string&)
			{ return std::vector<std::string>{"--say-words"}; };
			Databases::FDatabaseServer Server(Setup, "slow");
			const Server::FReply Got = Server.Ask("GET", "/api", "", {});
			CHECK(Got.Status == 503 && Has(Got.Body, "still being opened"));
		});
		Run("front door: each address opens a Strata of its own, with its own people, records and files", []
		{
			if (!OnPostgres())
			{
				CHECK_ERROR("PostgreSQL", Core::ListDatabases("host=127.0.0.1 port=1 dbname=none")); // where nobody answers
				return;
			}
			FTwoDatabases World;
			const Server::FHeaders AtAcme = World.Enter("acme"), AtBolt = World.Enter("bolt");
			const Server::FReply Made = World.Ask("acme", "POST", "/api/models/res.partner/create", R"({"values": {"name": "Only at acme"}})", AtAcme);
			CHECK_EQ(Made.Status, 200);
			CHECK_EQ(Made.Header("Cache-Control"), std::string("no-store"));
			const std::string Find = R"({"domain": [["name", "=", "Only at acme"]]})";
			CHECK_EQ(FJsonDoc::parse(World.Ask("acme", "POST", "/api/models/res.partner/count", Find, AtAcme).Body)["count"], 1);
			CHECK_EQ(FJsonDoc::parse(World.Ask("ACME", "POST", "/api/models/res.partner/count", Find, AtAcme).Body)["count"], 1);
			CHECK_EQ(FJsonDoc::parse(World.Ask("bolt", "POST", "/api/models/res.partner/count", Find, AtBolt).Body)["count"], 0);
			// A login of one is a stranger to the other.
			CHECK_EQ(World.Ask("bolt", "GET", "/api/session", "", AtAcme).Status, 401);
			CHECK_EQ(World.Ask("bolt", "POST", "/api/session/login", R"({"login": "admin", "password": "Of acme alone 73"})").Status, 401);
			CHECK_EQ(World.Ask("nobody", "GET", "/api/session", "", AtAcme).Status, 404);
			// What the front door passes on is the path that was asked for: a '?' of it is no query string behind it either.
			CHECK_EQ(World.Ask("acme", "GET", "/api/session?x", "", AtAcme).Status, 200);
			CHECK_EQ(World.Ask("acme", "GET", "/api/session%3Fx", "", AtAcme).Status, 404);
			// A file larger than the pieces it goes through the door in, whole and in part.
			std::string Bytes;
			for (int Index = 0; Index < 2'500'000; ++Index)
			{
				Bytes += static_cast<char>(Index * 7 % 251);
			}
			const int64_t Id = FJsonDoc::parse(World.Ask("acme", "POST", "/api/files", FJsonDoc{{"name", "noise.bin"}, {"size", Bytes.size()}}.dump(), AtAcme).Body)["id"];
			const std::string Place = "/api/files/" + std::to_string(Id);
			CHECK_EQ(World.Ask("acme", "POST", Place + "/0", Bytes, {}, "application/octet-stream").Status, 413);
			CHECK_EQ(World.Ask("acme", "POST", Place + "/0", Bytes, AtAcme, "application/octet-stream").Status, 200);
			const Server::FReply Down = World.Ask("acme", "GET", Place + "/content", "", AtAcme);
			CHECK(Down.Status == 200 && Down.Body == Bytes && Down.Header(Server::Behind::FileSize).empty());
			Server::FHeaders Part = AtAcme;
			Part.emplace_back("Range", "bytes=1500000-1500009");
			const Server::FReply Some = World.Ask("acme", "GET", Place + "/content", "", Part);
			CHECK(Some.Status == 206 && Some.Body == Bytes.substr(1500000, 10));
			CHECK(World.Ask("bolt", "GET", Place + "/content", "", AtBolt).Status == 404);
			// One that is removed has nothing at its address any more, and the other goes on.
			World.Names.pop_back();
			World.Servers->Refresh();
			CHECK_EQ(World.Ask("bolt", "GET", "/api/session", "", AtBolt).Status, 404);
			CHECK_EQ(World.Ask("acme", "GET", "/api/session", "", AtAcme).Status, 200);
			CHECK_EQ(FJsonDoc(World.Servers->Names()), FJsonDoc(World.Names));
		});

		Run("front door: the certificate given on a database's Settings screen is read from outside it, the latest one, and nothing where there is none", []
		{
			if (!OnPostgres())
			{
				CHECK_ERROR("PostgreSQL", Core::GivenCertificateIn("host=127.0.0.1 port=1 dbname=none"));
				return;
			}
			const std::string Schema = "given_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
			const std::string Where = "postgres[" + Schema + "]:" + GPostgres;
			RunByHand(Where, "CREATE SCHEMA " + Schema);
			CHECK(!Core::GivenCertificateIn(GPostgres, Schema)); // not Strata's
			RunByHand(Where, "CREATE TABLE ir_certificate (id serial PRIMARY KEY, certificate text, sealed_key text)");
			CHECK(!Core::GivenCertificateIn(GPostgres, Schema)); // none given
			RunByHand(Where, "INSERT INTO ir_certificate (certificate, sealed_key) VALUES ('older', 'sealed older'), ('newer', 'sealed newer')");
			const auto Found = Core::GivenCertificateIn(GPostgres, Schema);
			CHECK(Found && Found->first == "newer" && Found->second == "sealed newer");
			RunByHand(Where, "DROP SCHEMA " + Schema + " CASCADE");
		});
	}
} // namespace

static const FArea GArea("databases", {}, []
{
	NameTests();
	EdgeTests();
	ServerTests();
});
