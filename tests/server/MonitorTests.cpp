// What a server tells the monitor hub (src/server/MonitorReport.h): requests counted under their kind and never a record,
// a file or a value; the report and how it starts over; a whole server sending it with its key.
#include "login/AuthParts.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "worlds/LoginWorld.h"
#include "worlds/PretendMail.h"

#include <server/MonitorReport.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using namespace Strata;

namespace
{
	// Where reports of a server called `Name` go; behind the front door, for `Database`.
	Server::FMonitorPlace PlaceOf(const std::string& Name, const std::string& Database = "")
	{
		Server::FMonitorPlace Place;
		Place.Name = Name;
		Place.Database = Database;
		return Place;
	}

	FJsonDoc TakeReport(const std::optional<Server::FMonitorFacts>& Facts = std::nullopt)
	{
		return ParseJson(Server::MonitorReport(PlaceOf("erp-1"), std::chrono::system_clock::now(), ".", Server::TakeRequestCounts(), Facts).c_str());
	}

	// Notes one request as answered, as the web server does after it.
	void Answered(const std::string& Method, const std::string& Path, int Status)
	{
		Server::NoteRequestBegun();
		Server::NoteRequestAnswered(Method, Path, Status);
	}

	void CountingTests()
	{
		Run("monitor: an address is https, or http to this computer, and nothing but a path", []
		{
			const auto Origin = [](const std::string& Address)
			{ return Server::SplitMonitorAddress(Address).Origin; };
			CHECK_EQ(Origin("HTTPS://Monitor.Example.com:8790/Report"), std::string("https://monitor.example.com:8790"));
			CHECK_EQ(Server::SplitMonitorAddress("https://monitor.example.com:8790/Report").Path, std::string("/Report"));
			CHECK_EQ(Server::SplitMonitorAddress("https://monitor.example.com").Path, std::string("/"));
			CHECK_EQ(Origin("http://[::1]:8790/report"), std::string("http://[::1]:8790"));
			CHECK_EQ(Origin("http://localhost/report"), std::string("http://localhost"));
			for (const std::string Wrong : {"http://monitor.example.com/report", "http://localhost.example.com/", "https://a@monitor.example.com/", "https://monitor.example.com/?key=1", "https://monitor.example.com/a#b", "https://monitor.example.com:/", "https://monitor.example.com:123456/", " https://monitor.example.com/", ""})
			{
				CHECK_EQ(Origin(Wrong), std::string());
			}
		});

		Run("monitor: a request is counted under its kind, never under a record, a file or a value", []
		{
			CHECK_EQ(Server::RouteOf("POST", "/api/models/res.partner/search_read"), std::string("POST /api/models/res.partner/search_read"));
			CHECK_EQ(Server::RouteOf("POST", "/api/models/res.partner/search_read/12"), std::string("POST /api/models/res.partner/search_read"));
			CHECK_EQ(Server::RouteOf("POST", "/api/session/login"), std::string("POST /api/session/login"));
			CHECK_EQ(Server::RouteOf("GET", "/api/files/1234/payslip-of-ana.pdf"), std::string("GET /api/files"));
			CHECK_EQ(Server::RouteOf("GET", "/api/models/res.partner/Ana Smith"), std::string("GET /api/models"));
			CHECK_EQ(Server::RouteOf("GET", "/assets/index-3f2a.js"), std::string("GET /assets"));
			CHECK_EQ(Server::RouteOf("GET", "/a/32"), std::string("GET /a"));
			CHECK_EQ(Server::RouteOf("GET", "/api/models?x"), std::string("GET /api")); // a '?' the path holds (sent as %3F) is no plain word
			CHECK_EQ(Server::RouteOf("GET", "/api/files/payslip.pdf"), std::string("GET /api/files"));
			CHECK_EQ(Server::RouteOf("GET", "/api/models/Res.Partner/read"), std::string("GET /api/models"));
			CHECK_EQ(Server::RouteOf("GET", "/api/models/res..partner/read"), std::string("GET /api/models"));
			for (const std::string& Model : FStrings{"a", "a.1", "a_9.b_", "a1._b", std::string(64, 'a')})
			{
				CHECK_EQ(Server::RouteOf("GET", "/api/models/" + Model + "/_read"), "GET /api/models/" + Model + "/_read");
			}
			for (const std::string Other : {"_a", "1a", ".a", "a.", "a.b.", "a-b", "a b"})
			{
				CHECK_EQ(Server::RouteOf("GET", "/api/models/" + Other + "/read"), std::string("GET /api/models"));
			}
			for (const std::string& Word : FStrings{"read1", "read.x", "Read", std::string(65, 'a')})
			{
				CHECK_EQ(Server::RouteOf("GET", "/api/models/res.partner/" + Word), std::string("GET /api/models"));
			}
			CHECK_EQ(Server::RouteOf("GET", "/" + std::string(30, 'a')), "GET /" + std::string(30, 'a'));
			CHECK_EQ(Server::RouteOf("GET", "/ana.smith@example.com"), std::string("GET /"));
			CHECK_EQ(Server::RouteOf("GET", "/"), std::string("GET /"));
			CHECK_EQ(Server::RouteOf("GET", ""), std::string("GET /"));
			CHECK_EQ(Server::RouteOf("BREW", "/pot"), std::string("OTHER /pot"));
			CHECK_EQ(Server::RouteOf("GET", "/" + std::string(31, 'a')), std::string("GET /"));
			CHECK_EQ(Server::RouteOf("POST", "/api/models/" + std::string(65, 'a') + "/read"), std::string("POST /api/models"));
		});

		Run("monitor: a report says how many were answered, how they went and how fast by route, and starts over", []
		{
			TakeReport(); // what other tests of this process counted
			for (int At = 0; At < 20; At++)
			{
				const int Refused = At < 19 ? 404 : 500;
				Answered("POST", "/api/models/res.partner/read", At < 17 ? 200 : Refused);
			}
			Answered("GET", "/", 304);
			const FJsonDoc Report = TakeReport();
			CHECK_EQ(Report["format"], 1);
			CHECK_EQ(Report["server"], "erp-1");
			CHECK_EQ(Report["requests"]["count"], 21);
			CHECK_EQ(Report["requests"]["errors_4xx"], 2);
			CHECK_EQ(Report["requests"]["errors_5xx"], 1);
			const FJsonDoc& Busiest = Report["requests"]["by_route"][0];
			CHECK_EQ(Busiest["route"], "POST /api/models/res.partner/read");
			CHECK_EQ(Busiest["count"], 20);
			CHECK(Busiest["p50_ms"].get<double>() <= Busiest["p95_ms"].get<double>() && Busiest["p95_ms"].get<double>() <= Busiest["p99_ms"].get<double>());
			CHECK_EQ(Report["requests"]["by_route"][1]["route"], "GET /");
			const FJsonDoc& Host = Report["host"];
			CHECK(Host["memory_total_bytes"].get<double>() > 0 && Host["memory_used_bytes"].get<double>() <= Host["memory_total_bytes"].get<double>());
			CHECK(Host["disk_total_bytes"].get<double>() > 0 && Host["disk_free_bytes"].get<double>() <= Host["disk_total_bytes"].get<double>());
			CHECK(Host["cpu_percent"].get<double>() >= 0 && Host["cpu_percent"].get<double>() <= 100);
			const double Tenths = Host["cpu_percent"].get<double>() * 10;
			CHECK(std::abs(Tenths - std::round(Tenths)) < 1e-6); // one decimal, as a person reads it
			const FJsonDoc Next = TakeReport();
			CHECK_EQ(Next["requests"]["count"], 0);
			CHECK_EQ(Next["requests"]["by_route"].size(), size_t{0});
			const auto ReportedNameOf = [](const Server::FMonitorPlace& Place)
			{ return ParseJson(Server::MonitorReport(Place, std::chrono::system_clock::now(), ".", {}).c_str())["server"].get<std::string>(); };
			CHECK_EQ(ReportedNameOf(PlaceOf("erp 1/x")), "erp-1-x"); // as the hub takes names
			// Behind the front door, each database's server under the name of the server, and never two under one name.
			CHECK_EQ(ReportedNameOf(PlaceOf("erp-1", "acme ltd")), "erp-1.acme-ltd");
			CHECK_EQ(ReportedNameOf(PlaceOf(std::string(64, 'e'), "acme")), std::string(59, 'e') + ".acme");
			CHECK_EQ(ReportedNameOf(PlaceOf("erp", std::string(70, 'd'))), "e." + std::string(62, 'd'));
			CHECK_EQ(ReportedNameOf(PlaceOf(std::string(64, 'e'))).size(), size_t{64});
			CHECK(!TakeReport().contains("sessions_open") && !TakeReport().contains("jobs") && !TakeReport().contains("database")); // none was read
		});

		Run("monitor: what the database says goes in the report: logins open, jobs, and connections when there are any", []
		{
			Server::FMonitorFacts Facts;
			Facts.SessionsOpen = 3;
			Facts.JobsWaiting = 4;
			Facts.JobsRunning = 1;
			Facts.JobsFailed = 2;
			const FJsonDoc InMemory = TakeReport(Facts);
			const FJsonDoc Jobs = {{"queued", 4}, {"running", 1}, {"failed", 2}};
			CHECK(InMemory["sessions_open"] == 3 && InMemory["jobs"] == Jobs);
			CHECK(!InMemory.contains("database")); // storage kept in memory has no connections to tell of
			Facts.ConnectionsOpen = 5;
			Facts.ConnectionsWaiting = 2;
			Facts.TakeTimes.assign(19, 1.0F);
			Facts.TakeTimes.push_back(40.0F); // the slowest of 20 is past the 95th
			Facts.TakeTimes.push_back(90.0F);
			CHECK_EQ(TakeReport(Facts)["database"], (FJsonDoc{{"pool_in_use", 3}, {"pool_size", 5}, {"wait_ms_p95", 40.0}}));
			Facts.ConnectionsWaiting = 9; // more given back than were counted open, as between two looks
			CHECK_EQ(TakeReport(Facts)["database"]["pool_in_use"], 0);
		});

		Run("monitor: the database is read as it is: open logins only, jobs by state, and PostgreSQL's connections", []
		{
			const FLoginWorld World;
			const Server::FMonitorFacts Before = MustBeThere(Server::ReadMonitorFacts());
			LogIn("sal", SalPw);
			AsSystem([](FEnv& Env)
			{
				const auto Job = [&](const char* State)
				{ Base::Create(Env["ir.job"], Env.Vals({{"name", "counted"}, {"state", State}, {"model_name", "res.partner"}, {"method_name", "read"}, {"nextcall", Now().AddSeconds(86400)}})); };
				Job("waiting");
				Job("running");
				Job("failed");
				Job("failed");
				Job("done");
				Env.Commit();
			});
			const Server::FMonitorFacts After = MustBeThere(Server::ReadMonitorFacts());
			CHECK_EQ(After.SessionsOpen, Before.SessionsOpen + 1);
			CHECK(After.JobsWaiting == Before.JobsWaiting + 1 && After.JobsRunning == Before.JobsRunning + 1 && After.JobsFailed == Before.JobsFailed + 2);
			AsSystem([](FEnv& Env) { // a login that ended is no longer open
				Core::Auth::ChangeKeyRows(Base::Search(Env["res.users.session"], FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = "session"}}), Env.Vals({{"expires", Now().AddSeconds(-1)}}));
				Env.Commit();
			});
			const Server::FMonitorFacts Ended = MustBeThere(Server::ReadMonitorFacts());
			CHECK_EQ(Ended.SessionsOpen, 0);
			CHECK(OnPostgres() ? Ended.ConnectionsOpen > Ended.ConnectionsWaiting && !After.TakeTimes.empty() : Ended.ConnectionsOpen == 0);
			CHECK(MustBeThere(Server::ReadMonitorFacts()).TakeTimes.size() <= 2); // forgotten once read: only the two reads since took one
		});

		Run("monitor: of many kinds of request the first 500 are told apart, then they are other, and the 50 busiest are sent", []
		{
			TakeReport();
			for (int Kind = 0; Kind < 501; Kind++)
			{
				const int Busy = Kind < 49 ? 1 : 0;
				for (int Times = 0; Times <= (Kind == 500 ? 2 : Busy); Times++)
				{
					Answered("POST", "/api/models/m" + std::to_string(Kind) + "/read", 200);
				}
			}
			Answered("POST", "/api/models/m0/read", 200); // a kind already counted is counted
			const FJsonDoc Routes = TakeReport()["requests"]["by_route"];
			CHECK_EQ(Routes.size(), size_t{50});
			CHECK_EQ(Routes[0]["route"], "POST /api/models/m0/read");
			CHECK_EQ(Routes[0]["count"], 3);
			CHECK_EQ(Routes[1]["route"], "other");
			CHECK_EQ(Routes[1]["count"], 3);
			CHECK_EQ(Routes[49]["route"], "POST /api/models/m9/read"); // by count, then by name
		});

		Run("monitor: what the hub did not take is told with what came since, in no more kinds and times than otherwise", []
		{
			Server::TakeRequestCounts();
			Answered("GET", "/one", 404);
			Answered("GET", "/two", 500);
			const Server::FRequestCounts Untold = Server::TakeRequestCounts();
			Answered("GET", "/one", 200);
			Server::PutRequestCountsBack(Untold);
			const Server::FRequestCounts Both = Server::TakeRequestCounts();
			CHECK(Both.Count == 3 && Both.Errors4xx == 1 && Both.Errors5xx == 1);
			CHECK(Both.Routes.at("GET /one").Count == 2 && Both.Routes.at("GET /one").Milliseconds.size() == 2);
			CHECK(Both.Routes.size() == 2 && Both.Routes.at("GET /two").Count == 1);

			Server::FRequestCounts Full;
			Full.Count = 500;
			for (int Kind = 0; Kind < 499; Kind++)
			{
				Full.Routes["kind " + std::to_string(Kind)].Count = 1;
			}
			Full.Routes["GET /one"] = {.Count = 5000, .Milliseconds = std::vector<float>(4095, 7.0F)};
			Answered("GET", "/one", 200);
			Answered("GET", "/one", 200);
			Answered("GET", "/three", 200);
			Server::PutRequestCountsBack(Full);
			const Server::FRequestCounts Kept = Server::TakeRequestCounts();
			CHECK_EQ(Kept.Count, 503);
			CHECK(Kept.Routes.at("GET /one").Count == 5002 && Kept.Routes.at("GET /one").Milliseconds.size() == 4096);
			CHECK(Kept.Routes.size() == 501 && Kept.Routes.at("other").Count == 1 && !Kept.Routes.contains("GET /three"));
		});
	}

	void SendingTests()
	{
		Run("monitor: a whole server counts what it answers, and the hub is sent it encrypted, with this server's key", []
		{
			const FLoginWorld World(true, {"sale"});
			std::mutex Lock;
			std::vector<std::string> Got; // what the hub was sent: the request line, headers and body of each report
			const Pretend::FListener Hub(true, [&](Pretend::FTalk& Talk)
			{
				std::string Line;
				std::string Heard; // the listener encrypted the connection already
				size_t Length = 0;
				while (Talk.ReadLine(Line) && !Line.empty())
				{
					Heard += Line + "\n";
					if (Core::Lower(Line).starts_with("content-length:"))
					{
						Length = std::stoul(Line.substr(15));
					}
				}
				Heard += Talk.ReadBytes(Length);
				Talk.Write("HTTP/1.1 204 No Content\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
				const std::scoped_lock<std::mutex> Guard(Lock);
				Got.push_back(Heard);
			});
			const std::filesystem::path Trusted = OwnTempPath("monitor_hub.pem");
			std::ofstream(Trusted, std::ios::binary) << Hub.Certificate;
			std::string ErrorText;
			Server::FServer Http;
			CHECK(Http.Start("127.0.0.1", 0, ErrorText));
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			TakeReport();
			CHECK_EQ(Server::Request("127.0.0.1", Http.Port(), "POST", "/api/models/res.partner/search_read", R"({"domain": [["name", "=", "Secret Name"]], "fields": ["name"]})", Sal).Status, 200);
			CHECK_EQ(Server::Request("127.0.0.1", Http.Port(), "GET", "/api/files/999999/secret-file.pdf", "", Sal).Status, 404);
			{
				const Server::FMonitorSender Sender({.Address = "https://127.0.0.1:" + std::to_string(Hub.Port) + "/report", .Key = std::string(40, 'k'), .Name = "erp-1", .TrustedFile = Core::Utf8Of(Trusted)}, ".", Server::ReadMonitorFacts, std::chrono::milliseconds(50));
				CHECK(Becomes([&]() noexcept
				{
					const std::scoped_lock<std::mutex> Guard(Lock);
					return std::ranges::any_of(Got, [](const std::string& One) noexcept
					{ return Has(One, "/api/files\""); });
				}));
			}
			std::filesystem::remove(Trusted);
			const std::scoped_lock<std::mutex> Guard(Lock);
			std::string All;
			for (const std::string& One : Got)
			{
				CHECK(One.starts_with("POST /report HTTP/1.1\n"));
				CHECK(Has(One, "Authorization: Bearer " + std::string(40, 'k') + "\n"));
				CHECK(Has(One, "Content-Type: application/json\n"));
				const std::string Sent = One.substr(std::min(One.find(R"("sent_at":")"), One.size())); // with thousandths: reports come a second apart
				CHECK(Sent.size() > 35 && Sent.at(21) == 'T' && Sent.at(30) == '.' && Sent.substr(34, 2) == "Z\"");
				CHECK(Has(One, R"("server":"erp-1")") && Has(One, R"("sessions_open":)") && Has(One, R"("jobs":{"queued":)") && Has(One, R"("database":)") == OnPostgres());
				All += One;
			}
			CHECK(Has(All, "\"POST /api/models/res.partner/search_read\""));
			bool bTimed = false; // from when it was first heard: a request takes some time
			for (const std::string& One : Got)
			{
				for (const FJsonDoc& Route : ParseJson(One.substr(std::min(One.find('{'), One.size())).c_str()).value("requests", FJsonDoc::object()).value("by_route", FJsonDoc::array()))
				{
					bTimed = bTimed || (Route.value("route", "") == "POST /api/models/res.partner/search_read" && Route.value("p50_ms", 0.0) > 0);
				}
			}
			CHECK(bTimed);
			CHECK(!Has(All, "Secret") && !Has(All, "secret") && !Has(All, "/999999")); // a share of the processor may well hold 999999
		});

		Run("monitor: each reason why the hub takes no report is said once, and what it refused is told again when it does", []
		{
			std::mutex Lock;
			std::vector<int> Counts;                                            // of each report the hub heard
			const std::vector<int> Answers{0, 403, 429, 403, 0, 204, 204, 403}; // in turn; 0: none, the connection ends. Then 204
			const Pretend::FListener Hub(false, [&](Pretend::FTalk& Talk)
			{
				std::string Line;
				size_t Length = 0;
				while (Talk.ReadLine(Line) && !Line.empty())
				{
					Length = Core::Lower(Line).starts_with("content-length:") ? std::stoul(Line.substr(15)) : Length;
				}
				const FJsonDoc Report = ParseJson(Talk.ReadBytes(Length).c_str());
				const std::scoped_lock<std::mutex> Guard(Lock);
				const int Answer = Counts.size() < Answers.size() ? Answers.at(Counts.size()) : 204;
				Counts.push_back(Report["requests"]["count"].get<int>());
				if (Counts.size() == 2)
				{
					Answered("GET", "/", 200); // after the first was lost and while the second is not answered
				}
				if (Answer)
				{
					Talk.Write("HTTP/1.1 " + std::to_string(Answer) + " Said\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
				}
			});
			Server::TakeRequestCounts();
			Answered("GET", "/", 200);
			std::ostringstream const Said;
			std::streambuf* const Usual = std::cerr.rdbuf(Said.rdbuf());
			{
				const Server::FMonitorSender Sender({.Address = "http://127.0.0.1:" + std::to_string(Hub.Port) + "/report", .Key = std::string(40, 'k'), .Name = "erp-1", .TrustedFile = ""}, ".", {}, std::chrono::milliseconds(20));
				CHECK(Becomes([&]
				{
					const std::scoped_lock<std::mutex> Guard(Lock);
					return Counts.size() > Answers.size() + 1;
				}));
			}
			std::cerr.rdbuf(Usual);
			std::vector<int> Told;
			{
				const std::scoped_lock<std::mutex> Guard(Lock);
				Told.assign(Counts.begin(), Counts.begin() + 9);
			}
			CHECK(Told == (std::vector<int>{1, 0, 1, 1, 1, 0, 0, 0, 0}));
			const std::string Hubs = "The monitor hub at http://127.0.0.1:" + std::to_string(Hub.Port);
			const std::string None = Hubs + " takes no report: ";
			const std::string Again = Hubs + " takes reports again\n";
			CHECK_EQ(Said.str(), None + "Failed to read connection\n" + None + "it answers 403\n" + None + "it answers 429\n" + Again + None + "it answers 403\n" + Again);
		});

		Run("monitor: counts wait for a hub that is not there", []
		{
			int Port = 0;
			{
				const Pretend::FListener Gone(false, [](Pretend::FTalk&) noexcept {});
				Port = Gone.Port;
			}
			Server::TakeRequestCounts();
			Answered("GET", "/", 200);
			std::atomic<int> Tried = 0;
			std::ostringstream const Said;
			std::streambuf* const Usual = std::cerr.rdbuf(Said.rdbuf());
			{
				const Server::FMonitorSender Sender({.Address = "http://127.0.0.1:" + std::to_string(Port) + "/report", .Key = std::string(40, 'k'), .Name = "erp-1", .TrustedFile = ""}, ".", [&]() noexcept
				{ Tried++; return std::optional<Server::FMonitorFacts>(); }, std::chrono::milliseconds(20));
				CHECK(Becomes([&]() noexcept
				{ return Tried > 2; }));
			}
			std::cerr.rdbuf(Usual);
			CHECK_EQ(Server::TakeRequestCounts().Count, 1);
			CHECK_EQ(Said.str(), "The monitor hub at http://127.0.0.1:" + std::to_string(Port) + " takes no report: Could not establish connection\n");
		});

		Run("monitor: a hub that answers without end or too much holds nothing up", []
		{
			std::atomic<bool> bOver = false;
			std::atomic<int> Came = 0;
			const Pretend::FListener Endless(false, [&](Pretend::FTalk& Talk)
			{
				Came++;
				Talk.Write("HTTP/1.1 403 Said\r\n\r\n"); // no length: the answer ends with the connection
				while (!bOver)
				{
					Talk.Write("x");
					std::this_thread::sleep_for(std::chrono::milliseconds(100));
				}
			}, "127.0.0.1", {}, true);
			{
				const Server::FMonitorSender Sender({.Address = "http://127.0.0.1:" + std::to_string(Endless.Port) + "/report", .Key = std::string(40, 'k'), .Name = "erp-1", .TrustedFile = ""}, ".", {}, std::chrono::milliseconds(20), std::chrono::milliseconds(200));
				CHECK(Becomes([&]() noexcept
				{ return Came > 1; }));
				bOver = true;
			}

			std::atomic<int> Answers = 0;
			const Pretend::FListener Long(false, [&](Pretend::FTalk& Talk)
			{
				std::string Line;
				size_t Length = 0;
				while (Talk.ReadLine(Line) && !Line.empty())
				{
					Length = Core::Lower(Line).starts_with("content-length:") ? std::stoul(Line.substr(15)) : Length;
				}
				Talk.ReadBytes(Length);
				const std::string Answer(Answers++ == 0 ? 16 * 1024 : (16 * 1024) + 1, 'x');
				Talk.Write("HTTP/1.1 403 Said\r\nContent-Length: " + std::to_string(Answer.size()) + "\r\nConnection: close\r\n\r\n" + Answer);
			});
			std::ostringstream const Said;
			std::streambuf* const Usual = std::cerr.rdbuf(Said.rdbuf());
			{
				const Server::FMonitorSender Sender({.Address = "http://127.0.0.1:" + std::to_string(Long.Port) + "/report", .Key = std::string(40, 'k'), .Name = "erp-1", .TrustedFile = ""}, ".", {}, std::chrono::milliseconds(20));
				CHECK(Becomes([&]() noexcept
				{ return Answers > 2; }));
			}
			std::cerr.rdbuf(Usual);
			const std::string None = "The monitor hub at http://127.0.0.1:" + std::to_string(Long.Port) + " takes no report: ";
			CHECK_EQ(Said.str(), None + "it answers 403\n" + None + "Exceeded maximum payload size\n");
		});

		Run("monitor: a hub whose certificate is nobody's that is trusted is sent nothing", []
		{
			std::atomic<int> Reached = 0;
			const Pretend::FListener Hub(true, [&](Pretend::FTalk& Talk)
			{
				std::string Line; // the sender gives up while the listener encrypts: what follows would carry the key
				Reached += Talk.ReadLine(Line) && !Line.empty() ? 1 : 0;
			});
			{
				const Server::FMonitorSender Sender({.Address = "https://127.0.0.1:" + std::to_string(Hub.Port) + "/report", .Key = std::string(40, 'k'), .Name = "erp-1", .TrustedFile = ""}, ".", {}, std::chrono::milliseconds(50));
				std::this_thread::sleep_for(std::chrono::milliseconds(400)); // untested (always so): it is said that nothing came, after a while
			}
			CHECK_EQ(Reached.load(), 0);
		});
	}

	void ServerMonitorTestsEach()
	{
		CountingTests();
		SendingTests();
	}
} // namespace

extern const FArea ServerMonitorTests;
constinit const FArea ServerMonitorTests("monitor", {}, ServerMonitorTestsEach);
