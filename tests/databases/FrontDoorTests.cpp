// Many databases behind one front door: which address opens which, what passes between the two servers, and the real thing with
// two databases and a server process for each.
#include "access/PublicDemo.h"
#include "Harness.h"
#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "basics/ChildProcess.h"
#include "basics/LongText.h"
#include "databases/AskerWatch.h"
#include "databases/DatabaseNames.h"
#include "databases/DatabaseServers.h"
#include "databases/DatabaseWork.h"
#include "databases/DatabasesWorld.h"
#include "databases/FrontDoor.h"
#include "databases/KnownSenders.h"
#include "server/HttpEdge.h"
#include "server/PersonsShare.h"
#include "server/ServerReply.h"
#include "server/ServerSettings.h"
#include "storage/PostgresDatabases.h"

#include "worlds/FixedText.h"
#include "worlds/PretendMail.h"
#include "worlds/SharePatience.h"
#include "worlds/TestDatabase.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	constexpr FFixedText Local = "127.0.0.1";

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
		int ShareMb = 0; // what each server is told it may hold when there are more or fewer of them; 0: no limit
		std::shared_ptr<Databases::FDatabaseServers> Servers{};
		Server::FServer Door{};

		FTwoDatabases() noexcept(false)
		{
			for (const std::string& Name : Names)
			{
				Core::MakeDatabase(Program().Postgres, Name);
			}
			Databases::FServersSetup Setup;
			Setup.Program = StrataProgram();
			Setup.PatienceSeconds = 600; // however busy the computer is
			Setup.Words = [this](const std::string& Name)
			{ return WordsFor("serve", Name, Files); };
			Setup.ShareMemory = [this](size_t) noexcept
			{ return ShareMb; };
			Servers = std::make_shared<Databases::FDatabaseServers>(Setup, [this]
			{ return Names; });
			Door.AnswerWith(Databases::AnswersOfDatabases(Before + "%d", Servers));
			std::string ErrorText;
			CHECK(Door.Start(Local, 0, ErrorText));
		}
		~FTwoDatabases()
		{
			TakeDown("ending the front door and its databases", [this]
			{
				Door.Stop();
				const std::vector<std::string> Made = {Before + "acme", Before + "bolt"};
				Names.clear();
				Servers->Refresh();
				for (const std::string& Name : Made)
				{
					RemoveTestDatabase(Name);
				}
			});
			DropFolder(Files);
		}
		FTwoDatabases(const FTwoDatabases&) = delete;
		FTwoDatabases& operator=(const FTwoDatabases&) = delete;
		FTwoDatabases(FTwoDatabases&&) = delete;
		FTwoDatabases& operator=(FTwoDatabases&&) = delete;

		[[nodiscard]] Server::FReply Ask(const std::string& Company, const std::string& Method, const std::string& Path, const std::string& Body = "", Server::FHeaders Who = {}, const std::string& Kind = "application/json") const
		{
			Who.emplace_back("Host", Company + ".localhost:" + std::to_string(Door.Port()));
			return Server::Request(Local, Door.Port(), Method, Path, Body, Who, Kind);
		}
		// Gives the administrator a password at the console, as nobody logs in with the one they were made with, and logs them
		// in; gives what says who they are from then on.
		[[nodiscard]] Server::FHeaders Enter(const std::string& Company) const
		{
			const std::string Own = "Of " + Company + " alone 73";
			CHECK_EQ(Ask(Company, "POST", "/api/session/login", R"({"login": "admin", "password": "admin"})").Status, 403);
			FStrings Words = WordsFor("passwd", Before + Company, Files);
			Words.emplace_back("admin");
			CHECK_EQ(Core::RunToEnd(StrataProgram(), Words, {}, Own, []() noexcept
			{ return true; })
			             .Code,
			         0);
			const Server::FReply In = Ask(Company, "POST", "/api/session/login", FJsonDoc{{"login", "admin"}, {"password", Own}}.dump());
			CHECK_EQ(In.Status, 200);
			return {{"Cookie", "session_id=" + CookieSet(In, "session_id")}};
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

	void KnownSenderTests()
	{
		Run("front door: a login it was told is somebody's is known for a while, and a full memory forgets", []
		{
			using FKnown = Databases::FKnownSenders;
			FKnown Known;
			const FKnown::FMoment Start = FKnown::FMoment{} + std::chrono::hours(1);
			CHECK_EQ(Known.PersonOf(1, Start), 0);
			Known.Remember(1, 7, Start);
			CHECK(Known.PersonOf(1, Start + FKnown::For - std::chrono::milliseconds(1)) == 7 && Known.PersonOf(1, Start + FKnown::For) == 0 && Known.PersonOf(2, Start) == 0);
			const auto Later = Start + std::chrono::seconds(1);
			for (int64_t Login = 2; Login <= NumberAs<int64_t>(FKnown::MostKnown); ++Login)
			{
				Known.Remember(Login, 8, Later);
			}
			CHECK(Known.PersonOf(1, Later) == 7 && Known.PersonOf(2, Later) == 8);
			Known.Remember(0, 9, Start + FKnown::For); // the first is over and goes: the others stay
			CHECK(Known.PersonOf(0, Later) == 9 && Known.PersonOf(2, Later) == 8 && Known.PersonOf(1, Later) == 0);
			Known.Remember(-1, 9, Later); // nobody is over: each is asked for once more
			CHECK(Known.PersonOf(-1, Later) == 9 && Known.PersonOf(2, Later) == 0);
		});
	}

	// Answers that say what came in, for the edge by itself.
	class FEcho : public Server::IAnswers
	{
	public:
		FEcho() = default;
		FEcho(const FEcho&) = delete;
		FEcho& operator=(const FEcho&) = delete;
		FEcho(FEcho&&) = delete;
		FEcho& operator=(FEcho&&) = delete;
		~FEcho() override = default;
		bool IsThere(const Server::FHeaders& In) override
		{
			return HeaderOf(In, Server::HostName) != "nobody.localhost";
		}
		bool IsKnown(const std::string& /*Path*/, const Server::FHeaders& In) override
		{
			return HeaderOf(In, "Cookie") == "known";
		}
		std::optional<Server::FReply> RefuseForm(const std::string& Path, const Server::FHeaders& In, uint64_t Length) override
		{
			return Path == "/form" && Length <= 100000 ? std::nullopt : std::optional(Server::Problem(415, "no form of " + std::to_string(Length) + " bytes of " + HeaderOf(In, Server::BodyKind)));
		}
		int64_t WhoSends(const std::string& /*Path*/, const Server::FHeaders& /*In*/) noexcept override
		{
			return 0;
		}
		Server::FReply Answer(const std::string& Method, const std::string& Path, const std::string& Body, const Server::FHeaders& In) override
		{
			Server::FReply Said;
			if (Path == "/file")
			{
				Said.Size = 5;
				Said.Read = [](uint64_t At, size_t Most)
				{ return std::string("bytes").substr(NumberAs<size_t>(At), Most); };
				Said.Headers = {{"Content-Type", "text/plain"}, {"Cache-Control", "private"}};
				return Said;
			}
			FJsonDoc Out = {{"method", Method}, {"path", Path}, {"size", Body.size()}};
			for (const auto& [Name, Value] : In)
			{
				Out["in"][std::string_view(Name)] = Value;
			}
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
			const FJsonDoc Got = JsonOf(Ask("GET", "/x", In));
			for (const auto& [Name, Value] : Said)
			{
				CHECK_EQ(Got["in"][Name], Value);
			}
			CHECK(!Got["in"].contains(Server::Behind::Secret));
			const FJsonDoc Passed = JsonOf(Ask("GET", "/x%3Fy?mine", In)); // the path the front door wrote; its query string
			CHECK(Passed["path"] == "/x?y" && Passed["in"][Server::QueryString] == "a=%26");
			// Whether somebody is known, and a file in pieces.
			In.emplace_back(Server::Behind::AsksWhether, "1");
			CHECK_EQ(Ask("GET", "/x", In).Status, 401);
			In.emplace_back("Cookie", "known");
			CHECK_EQ(Ask("GET", "/x", In).Status, 204);
			std::erase_if(In, [](const auto& One)
			{ return One.first == Server::Behind::AsksWhether; });
			// Whether a form is read, asked before any of it is.
			In.emplace_back(Server::BodyKind, "a kind");
			for (const auto& [Length, Status] : {std::pair{"100000", 204}, {"100001", 415}})
			{
				Server::FHeaders Asks = In;
				Asks.emplace_back(Server::Behind::AsksForm, Length);
				const Server::FReply Whether = Ask("GET", "/form", Asks);
				CHECK(Whether.Status == Status && Whether.Body.empty() == (Status == 204) && (Status == 204 || Has(Whether.Body, "no form of 100001 bytes of a kind")));
			}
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
			// What the echo said; anything else is told in words, as a connection that failed is.
			const auto Echoed = [](const Server::FReply& Reply)
			{
				CHECK_EQ(Reply.Status == 200 ? "" : std::to_string(Reply.Status) + " " + Reply.Body, std::string());
				return JsonOf(Reply);
			};
			const FJsonDoc Got = Echoed(Ask("Acme.localhost" + Port, {{Server::RemoteAddress, "203.0.113.7"}, {Server::EncryptedConnection, "1"}, {Server::HostName, "other.localhost"}, {Server::PageAddress, "https://x"}, {Server::QueryString, "forged"}, {Server::Behind::Secret, "x"}}));
			CHECK_EQ(Got["in"][Server::RemoteAddress], Local);
			CHECK_EQ(Got["in"][Server::EncryptedConnection], "");
			CHECK_EQ(Got["in"][Server::HostName], "acme.localhost");
			CHECK_EQ(Got["in"][Server::PageAddress], "");
			CHECK_EQ(Got["in"][Server::QueryString], "");
			const FJsonDoc Queried = Echoed(Server::Request(Local, Door.Port(), "GET", "/x%3Fy?a=%26&b", "", {{"Host", "acme.localhost" + Port}}));
			CHECK(Queried["path"] == "/x?y" && Queried["in"][Server::QueryString] == "a=%26&b"); // the query string as it was sent
			const Server::FReply Spaced = Server::Request(Local, Door.Port(), "GET", "/x%20y%09z%7F", "", {{"Host", "acme.localhost" + Port}});
			CHECK(Echoed(Spaced)["path"] == "/x y\tz\x7f");                                                     // what a request line may not hold, passed on all the same
			CHECK_EQ(Ask("nobody.localhost" + Port, {{"Origin", "http://acme.localhost" + Port}}).Status, 403); // refused first, and so for every address
			const Server::FReply Nothing = Ask("nobody.localhost" + Port);
			CHECK(Nothing.Status == 404 && Has(Nothing.Body, "there is nothing here"));
			CHECK_EQ(Ask("acme.example.com").Status, 403);
			CHECK_EQ(Ask("evil-localhost").Status, 403);
			// A page may ask the address it came from, and not its neighbour's.
			CHECK_EQ(Ask("acme.localhost" + Port, {{"Origin", "http://acme.localhost" + Port}}).Status, 200);
			CHECK_EQ(Ask("acme.localhost" + Port, {{"Origin", "http://bolt.localhost" + Port}}).Status, 403);
			// A large body is only read from somebody who is known.
			const std::string Large(size_t{70} * 1024, ' ');
			CHECK_EQ(Ask("acme.localhost" + Port, {}, Large).Status, 413);
			CHECK_EQ(Echoed(Ask("acme.localhost" + Port, {{"Cookie", "known"}}, Large)).at("size"), Large.size());
			// A form is read when whoever answers takes it, from a page of this server alone.
			const auto Send = [&](const std::string& Path, const std::string& Body, const std::string& Page, const std::string& Kind = "application/x-www-form-urlencoded")
			{ return Server::Request(Local, Door.Port(), "POST", Path, Body, {{"Host", "acme.localhost" + Port}, {"Origin", Page}, {Server::BodyKind, "forged"}}, Kind); };
			const std::string Own = "http://acme.localhost" + Port;
			const FJsonDoc Form = Echoed(Send("/form", Large, Own));
			CHECK(Form["size"] == Large.size() && Form["in"][Server::BodyKind] == "application/x-www-form-urlencoded");
			const std::string InParts = "multipart/form-data; boundary=cut";
			const FJsonDoc Parts = Echoed(Send("/form", Large, Own, InParts)); // passed on as it came, to be read by whoever answers
			CHECK(Parts["size"] == Large.size() && Parts["in"][Server::BodyKind] == InParts);
			CHECK(Send("/form", "a=1", "http://bolt.localhost" + Port).Status == 403 && Send("/x", "a=1", Own).Status == 415);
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
			Databases::FDatabaseServer Server(Setup, "broken", std::make_shared<Databases::FAskerWatches>());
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
			Databases::FDatabaseServer Server(Setup, "paused", std::make_shared<Databases::FAskerWatches>());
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
		Run("front door: the databases share the memory anew when one comes or goes, and those at work are told before another starts (897)", []
		{
			std::set<std::string> Started; // which, as one that stops may be started more than once
			FStrings There = {"acme"};
			std::vector<std::pair<int, int>> Shared; // among how many, and how many had been started by then
			std::weak_ptr<Databases::FDatabaseServer> Going;
			bool bGone = false; // whether the one that goes had stopped before the memory was shared anew
			Databases::FServersSetup Setup;
			Setup.Program = Core::OwnProgram();
			Setup.Words = [&](const std::string& Name)
			{ Started.insert(Name); return std::vector<std::string>{"--say-words"}; };
			Setup.ShareMemory = [&](size_t Databases)
			{
				Shared.emplace_back(NumberAs<int>(Databases), NumberAs<int>(Started.size()));
				bGone = Going.expired();
				return 100;
			};
			Databases::FDatabaseServers Servers(Setup, [&]
			{ return There; });
			for (const FStrings& Now : {FStrings{"acme"}, FStrings{"acme"}, FStrings{"acme", "bolt"}, FStrings{"bolt"}})
			{
				There = Now;
				Servers.Refresh();
				Going = Servers.Of("acme"); // there until the last round
			}
			CHECK(bGone);
			CHECK(Shared == (std::vector<std::pair<int, int>>{{1, 0}, {2, 1}, {1, 2}}));
			constexpr int Most = 1024 * 1024;
			CHECK(Databases::MemoryIn(Databases::MemoryLineFor(0)) == 0 && Databases::MemoryIn(Databases::MemoryLineFor(Most)) == Most);
			for (const std::string& Line : {Databases::MemoryLineFor(-1), Databases::MemoryLineFor(Most + 1), std::string("memory "), std::string("memory x"), std::string("7")})
			{
				CHECK(!Databases::MemoryIn(Line));
			}
		});
		Run("front door: databases are looked for when one is asked for that nobody knows, and one gone is let go of", []
		{
			std::atomic<int> Starts = 0;
			std::atomic<int> Looks = 0;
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
			CHECK_ERROR("there is no database called acme", std::ignore = Databases::FDatabaseServers::FPause(Servers, "acme", "x"));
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
		Run("front door: one database's people have a share of the door, and one sender theirs of that; the others go on", []
		{
			Databases::FServersSetup Setup;
			Setup.Program = Core::OwnProgram();
			Setup.PatienceSeconds = 1;
			Setup.Words = [](const std::string&)
			{ return std::vector<std::string>{"--say-words"}; };
			const auto Servers = std::make_shared<Databases::FDatabaseServers>(Setup, []
			{ return FStrings{"acme", "bolt"}; });
			// Each database says this of itself, when it is asked.
			const Databases::FDatabaseServers::FPause Acme(*Servers, "acme", "this database is being copied");
			const Databases::FDatabaseServers::FPause Bolt(*Servers, "bolt", "this database is being copied");
			const std::shared_ptr<Server::IAnswers> Door = Databases::AnswersOfDatabases("%d", Servers);
			const auto Says = [&](const std::string& Company, const std::string& Key, const std::string& Address = "203.0.113.7")
			{
				const Server::FReply Got = Door->Answer("GET", "/api", "", {{Server::HostName, Company + ".localhost"}, {"Authorization", Key}, {Server::RemoteAddress, Address}});
				CHECK(Got.Status == 503 && Got.Header("Retry-After") == "5");
				if (Has(Got.Body, "being copied"))
				{
					return std::string("asked");
				}
				if (Has(Got.Body, "asked of this database"))
				{
					return std::string("database");
				}
				return Has(Got.Body, "being sent to you already") ? "sender" : Got.Body;
			};
			// Why it cannot be said now who somebody is.
			const auto WhoSends = [&](const std::string& Company)
			{
				try
				{
					return std::to_string(Door->WhoSends("/api", {{Server::HostName, Company + ".localhost"}}));
				}
				catch (const Server::FProblem& Problem)
				{
					return std::to_string(Problem.Status()) + " " + Problem.what();
				}
			};
			const FSharePatience Short(20);
			CHECK_EQ(Databases::DatabasesShare(), (Server::AnsweringThreads() + 128) / 4);
			{
				FTurnsTaken OfAcme(Databases::DoorTurns(), {1, Databases::HolderNamed("acme")}, Databases::DatabasesShare());
				CHECK_EQ(Says("acme", "one"), std::string("database"));
				CHECK(Has(WhoSends("acme"), "asked of this database") && Has(WhoSends("bolt"), "being copied"));
				CHECK_EQ(Says("bolt", "one"), std::string("asked"));
				OfAcme.EndOne();
				CHECK_EQ(Says("acme", "one"), std::string("asked"));
			}
			CHECK_EQ(Databases::DoorTurns().Held(), 0); // a short answer gives its turn back
			struct FNetwork
			{
				std::string Holder, Address, Same, Other;
			};
			for (const FNetwork& One : {FNetwork{.Holder = "acme 203.0.113.7", .Address = "203.0.113.7", .Same = "::ffff:203.0.113.7", .Other = "203.0.113.8"}, {.Holder = "acme 2001:db8::/64", .Address = "2001:db8::1", .Same = "2001:db8::ffff:2", .Other = "2001:db8:0:1::1"}})
			{
				const FTurnsTaken OfSender(Server::SendingTurns(), Databases::HolderNamed(One.Holder), Server::MostSentToOne + Server::PersonsShare());
				for (const char* Key : {"", "Bearer x", "Bearer y"}) // a key nobody has makes nobody somebody else
				{
					CHECK_EQ(Says("acme", Key, One.Address), std::string("sender"));
					CHECK_EQ(Says("acme", Key, One.Same), std::string("sender"));
					CHECK_EQ(Says("acme", Key, One.Other), std::string("asked"));
					CHECK_EQ(Says("bolt", Key, One.Address), std::string("asked"));
				}
			}
			CHECK_EQ(Server::SendingTurns().Held(), 0);
			const int Half = Databases::DatabasesShare() / 2;
			for (const auto& [Holder, Address, Same, Other] : {FNetwork{.Holder = "acme customer 203.0.113.7", .Address = "203.0.113.7", .Same = "::ffff:203.0.113.7", .Other = "203.0.113.8"}, {.Holder = "acme customer 2001:db8:5::/48", .Address = "2001:db8:5::1", .Same = "2001:db8:5:1::1", .Other = "2001:db8:6::1"}})
			{ // half of a database's, which one with many networks has once
				FTurnsTaken OfSender(Databases::DoorTurns(), {Databases::HolderNamed(Holder), Databases::HolderNamed("acme")}, Half);
				CHECK(Says("acme", "", Address) == "database" && Says("acme", "", Same) == "database" && Says("acme", "", Other) == "asked" && Says("bolt", "", Address) == "asked");
				OfSender.EndOne();
				CHECK_EQ(Says("acme", "", Address), std::string("asked"));
			}
			{ // two senders who take what they get leave some for a third
				const FTurnsTaken One(Databases::DoorTurns(), {1, Databases::HolderNamed("acme")}, Half);
				std::vector<Server::FHeldTurn> Others;
				while (Server::FHeldTurn Turn = Server::TakeTurn(Databases::DoorTurns(), {2, Databases::HolderNamed("acme")}, Server::EWhenFull::GoWithout))
				{
					Others.push_back(std::move(Turn));
				}
				CHECK_EQ(Half + static_cast<int>(Others.size()), Databases::DatabasesShare() - (Databases::DatabasesShare() / 4));
				CHECK_EQ(Says("acme", ""), std::string("asked"));
			}
			CHECK_EQ(Databases::DoorTurns().Holders(), size_t{0});
		});
		Run("front door: whoever waits for their own earlier requests holds nothing of the database's meanwhile, and another sender of it is answered", []
		{
			Databases::FServersSetup Setup;
			Setup.Program = Core::OwnProgram();
			Setup.PatienceSeconds = 1;
			Setup.Words = [](const std::string&)
			{ return std::vector<std::string>{"--say-words"}; };
			const auto Servers = std::make_shared<Databases::FDatabaseServers>(Setup, []
			{ return FStrings{"acme"}; });
			const Databases::FDatabaseServers::FPause Acme(*Servers, "acme", "this database is being copied");
			const std::shared_ptr<Server::IAnswers> Door = Databases::AnswersOfDatabases("%d", Servers);
			const auto IsAsked = [&](const std::string& Address)
			{ return Has(Door->Answer("GET", "/api", "", {{Server::HostName, "acme.localhost"}, {Server::RemoteAddress, Address}}).Body, "being copied"); };
			const FSharePatience Patient(36'000'000); // ten hours: only what is awaited ends it
			std::vector<std::thread> Waiting;
			std::atomic<int> Asked{0};
			{
				const FTurnsTaken OfSender(Server::SendingTurns(), Databases::HolderNamed("acme 203.0.113.7"), Server::MostSentToOne + Server::PersonsShare());
				constexpr int MostWait = 16;
				for (int Index = 0; Index < MostWait; ++Index)
				{
					Waiting.emplace_back([&]
					{ Asked += IsAsked("203.0.113.7") ? 1 : 0; });
				}
				CHECK(Becomes([&]
				{ return Server::SendingTurns().Waiting() == MostWait; }));
				CHECK_EQ(Databases::DoorTurns().Held(), 0);
				CHECK(!IsAsked("203.0.113.7")); // no more of one sender wait: it is refused at once
				CHECK(IsAsked("203.0.113.8"));
			}
			for (std::thread& One : Waiting)
			{
				One.join();
			}
			CHECK_EQ(Asked.load(), static_cast<int>(Waiting.size()));
			CHECK(Server::SendingTurns().Held() == 0 && Databases::DoorTurns().Held() == 0);
		});
		Run("front door: only the ready line made with the run's secret says where its server is, and only once", []
		{
			const auto Answering = [](const std::string& Says)
			{
				return [Body = std::string(Says)](Pretend::FTalk& Talk)
				{
					std::string Line;
					while (Talk.ReadLine(Line) && !Line.empty())
					{
					}
					Talk.Write("HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: " + std::to_string(Body.size()) + "\r\nConnection: close\r\n\r\n" + Body);
				};
			};
			const Pretend::FListener Real(false, Answering("the real one"));
			const Pretend::FListener Other(false, Answering("somebody else"));
			Databases::FServersSetup Setup;
			Setup.Program = Core::OwnProgram();
			Setup.PatienceSeconds = 600;
			Setup.Words = [&](const std::string&)
			{ return std::vector<std::string>{"--behind-door", std::to_string(Real.Port), std::to_string(Other.Port)}; };
			Databases::FDatabaseServer Server(Setup, "door", std::make_shared<Databases::FAskerWatches>());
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
			Databases::FDatabaseServer Server(Setup, "slow", std::make_shared<Databases::FAskerWatches>());
			const Server::FReply Got = Server.Ask("GET", "/api", "", {});
			CHECK(Got.Status == 503 && Has(Got.Body, "still being opened"));
		});
		Run("front door: each address opens a Strata of its own, with its own people, records and files", []
		{
			if (!OnPostgres())
			{
				CHECK_ERROR("PostgreSQL", Core::ListDatabases("host=127.0.0.1 port=1 dbname=none")); // where nobody answers
				Skip("databases are PostgreSQL's");
				return;
			}
			FTwoDatabases World;
			const Server::FHeaders AtAcme = World.Enter("acme");
			const Server::FHeaders AtBolt = World.Enter("bolt");
			const Server::FReply Made = World.Ask("acme", "POST", "/api/models/res.partner/create", R"({"values": {"name": "Only at acme"}})", AtAcme);
			CHECK_EQ(Made.Status, 200);
			CHECK_EQ(Made.Header("Cache-Control"), std::string("no-store"));
			const std::string Find = R"({"domain": [["name", "=", "Only at acme"]]})";
			CHECK_EQ(JsonOf(World.Ask("acme", "POST", "/api/models/res.partner/count", Find, AtAcme)).at("count"), 1);
			CHECK_EQ(JsonOf(World.Ask("ACME", "POST", "/api/models/res.partner/count", Find, AtAcme)).at("count"), 1);
			CHECK_EQ(JsonOf(World.Ask("bolt", "POST", "/api/models/res.partner/count", Find, AtBolt)).at("count"), 0);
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
				Bytes += NumberCutTo<char>(Index * 7 % 251);
			}
			const int64_t Id = JsonOf(World.Ask("acme", "POST", "/api/files", FJsonDoc{{"name", "noise.bin"}, {"size", Bytes.size()}}.dump(), AtAcme)).at("id");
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
			// An answer longer than the front door holds in memory comes through it whole, with the headers it had.
			const FJsonDoc Fields{{"limit", 0}, {"order", "id"}};
			const FJsonDoc Once = JsonOf(World.Ask("acme", "POST", "/api/models/ir.model.data/search_read", Fields.dump(), AtAcme));
			CHECK(!Once.at("records").empty());
			FJsonDoc Calls = FJsonDoc::array();
			for (size_t Length = 0; Length < size_t{6} * 1024 * 1024; Length += Once.dump().size())
			{
				Calls.push_back({{"jsonrpc", "2.0"}, {"id", Calls.size()}, {"method", "ir.model.data.search_read"}, {"params", Fields}});
			}
			const Server::FReply Long = World.Ask("acme", "POST", "/api/rpc", Calls.dump(), AtAcme);
			CHECK(Long.Status == 200 && Long.Header("Cache-Control") == "no-store" && Long.Header("Content-Type") == "application/json");
			const FJsonDoc Answers = FJsonDoc::parse(Long.Body, nullptr, false);
			CHECK_EQ(Answers.size(), Calls.size());
			CHECK(std::ranges::all_of(Answers, [&](const FJsonDoc& One)
			{ return One.at("result") == Once; }));
			// Where the door has no room for an answer, what was asked is done all the same: nobody is told to send it again.
			Core::FLongText::SetMostInMemory(1);
			Core::FLongText::SetMostOnDisk(1);
			const Server::FReply NoRoom = World.Ask("acme", "POST", "/api/models/res.partner/create", R"({"values": {"name": "Made without room"}})", AtAcme);
			Core::FLongText::SetMostInMemory(0);
			Core::FLongText::SetMostOnDisk(0);
			CHECK(NoRoom.Status == 507 && Has(NoRoom.Body, "What was changed is kept") && !Has(NoRoom.Body, "try again") && NoRoom.Header("Retry-After").empty());
			CHECK_EQ(JsonOf(World.Ask("acme", "POST", "/api/models/res.partner/count", R"({"domain": [["name", "=", "Made without room"]]})", AtAcme)).at("count"), 1);
			// One that is still read counts at the door until it is sent. A person is somebody else in each database.
			const std::shared_ptr<Server::IAnswers> Behind = Databases::AnswersOfDatabases(World.Before + "%d", World.Servers);
			const auto At = [&](const std::string& Company, Server::FHeaders Who)
			{
				Who.emplace_back(Server::HostName, Company + ".localhost");
				return Who;
			};
			CHECK(Becomes([]
			{ return Databases::DoorTurns().Held() == 0; }));
			{
				const Server::FReply Unread = Behind->Answer("GET", Place + "/content", "", At("acme", AtAcme));
				CHECK(Unread.Status == 200 && Unread.Read && Databases::DoorTurns().Held() == 1 && Server::SendingTurns().Held() == 1);
			}
			CHECK(Databases::DoorTurns().Held() == 0 && Server::SendingTurns().Held() == 0);
			const int64_t OfAcme = Behind->WhoSends("/api/session", At("acme", AtAcme));
			const int64_t OfBolt = Behind->WhoSends("/api/session", At("bolt", AtBolt));
			CHECK(OfAcme && OfBolt && OfAcme != OfBolt && OfAcme == Behind->WhoSends("/api/session", At("acme", AtAcme)));
			const auto LookFrom = [&](const std::string& Address, Server::FHeaders Who)
			{
				Who.emplace_back(Server::RemoteAddress, Address);
				return Behind->Answer("GET", "/api/session", "", At("acme", Who)).Status;
			};
			const auto Look = [&](const Server::FHeaders& Who)
			{ return LookFrom("203.0.113.7", Who); };
			{ // whoever is known goes by their own turns, whatever their network has; a login that is nobody's here does not
				const FSharePatience Short(20);
				const FTurnsTaken OfNetwork(Server::SendingTurns(), Databases::HolderNamed(World.Before + "acme 203.0.113.7"), Server::MostSentToOne + Server::PersonsShare());
				CHECK(Look(AtAcme) == 200 && Look({}) == 503 && Look({{"Cookie", "session_id=made-up"}}) == 503 && Look(AtBolt) == 503);
				const FTurnsTaken OfPerson(Server::SendingTurns(), OfAcme, Server::MostSentToOne + Server::PersonsShare());
				CHECK_EQ(Look(AtAcme), 503);
			}
			{ // a login the door does not know yet is asked about in its network's turns, which are given back before the person's are waited for
				const FSharePatience Patient(36'000'000);
				const std::shared_ptr<Server::IAnswers> New = Databases::AnswersOfDatabases(World.Before + "%d", World.Servers);
				const int Each = Server::MostSentToOne + Server::PersonsShare();
				std::atomic<int> Status{0};
				std::thread Next;
				{
					const FTurnsTaken OfPerson(Server::SendingTurns(), OfAcme, Each);
					Next = std::thread([&]
					{ Status = New->Answer("GET", "/api/session", "", At("acme", AtAcme)).Status; });
					CHECK(Becomes([]
					{ return Server::SendingTurns().Waiting() == 1; }));
					CHECK(Databases::DoorTurns().Held() == 0 && Server::SendingTurns().Held() == Each);
				}
				Next.join();
				CHECK_EQ(Status.load(), 200);
			}
			{ // the same of a database's turns; in a public demo, where all have one login, a visitor is where they come from
				const FSharePatience Short(20);
				const int64_t OfDatabase = Databases::HolderNamed(World.Before + "acme");
				const int Half = Databases::DatabasesShare() / 2;
				{
					const FTurnsTaken OfPerson(Databases::DoorTurns(), {OfAcme, OfDatabase}, Half);
					CHECK(Look(AtAcme) == 503 && Look({}) == 401);
				}
				const FTurnsTaken OfVisitor(Databases::DoorTurns(), {Databases::HolderNamed(World.Before + "acme customer 203.0.113.7"), OfDatabase}, Half);
				CHECK_EQ(Look(AtAcme), 200);
				Core::GPublicDemo = true;
				const int Same = Look(AtAcme);
				const int Other = LookFrom("203.0.113.8", AtAcme);
				Core::GPublicDemo = false;
				CHECK(Same == 503 && Other == 200);
			}
			CHECK(!Behind->WhoSends("/api/session", At("acme", AtBolt)) && !Behind->WhoSends("/api/session", At("nobody", AtAcme)));
			// One that is removed has nothing at its address any more, and the other goes on.
			World.Names.pop_back();
			World.Servers->Refresh();
			CHECK_EQ(World.Ask("bolt", "GET", "/api/session", "", AtBolt).Status, 404);
			CHECK_EQ(World.Ask("acme", "GET", "/api/session", "", AtAcme).Status, 200);
			CHECK_EQ(FJsonDoc(World.Servers->Names()), FJsonDoc(World.Names));
			// When one comes, the one at work holds less from then on, without being started again (897).
			World.ShareMb = 1;
			World.Names.push_back(World.Before + "bolt");
			World.Servers->Refresh();
			CHECK(Becomes([&]
			{ return Has(World.Ask("acme", "POST", "/api/rpc", Calls.dump(), AtAcme).Body, "for everybody together"); }));
			World.ShareMb = 0;
			World.Names.pop_back();
			World.Servers->Refresh();
			CHECK(Becomes([&]
			{ return World.Ask("acme", "POST", "/api/rpc", Calls.dump(), AtAcme).Body == Long.Body; }));
		});

		Run("front door: the certificate given on a database's Settings screen is read from outside it, the latest one, and nothing where there is none", []
		{
			if (!OnPostgres())
			{
				CHECK_ERROR("PostgreSQL", Core::GivenCertificateIn("host=127.0.0.1 port=1 dbname=none"));
				Skip("databases are PostgreSQL's");
				return;
			}
			const std::string Where = FreshSchema("given"); // cleared after the test, however it ends
			const std::string Schema = Where.substr(9, Where.find(']') - 9);
			RunByHand(Where, "CREATE SCHEMA " + Schema);
			CHECK(!Core::GivenCertificateIn(Program().Postgres, Schema)); // not Strata's
			RunByHand(Where, "CREATE TABLE ir_certificate (id serial PRIMARY KEY, certificate text, sealed_key text)");
			CHECK(!Core::GivenCertificateIn(Program().Postgres, Schema)); // none given
			RunByHand(Where, "INSERT INTO ir_certificate (certificate, sealed_key) VALUES ('older', 'sealed older'), ('newer', 'sealed newer')");
			const auto Found = Core::GivenCertificateIn(Program().Postgres, Schema);
			CHECK(Found && Found->first == "newer" && Found->second == "sealed newer");
		});
	}

	void DatabasesFrontDoorTestsEach()
	{
		NameTests();
		KnownSenderTests();
		EdgeTests();
		ServerTests();
	}
} // namespace

extern const FArea DatabasesFrontDoorTests;
constinit const FArea DatabasesFrontDoorTests("databases", {}, DatabasesFrontDoorTestsEach);
