// A browser that goes away while the front door waits for its answer (src/databases/AskerWatch.h, 646).
#include "databases/AskerWatch.h"
#include "Harness.h"
#include "OutgoingRule.h"
#include "Strata/Server.h"
#include "basics/ChildProcess.h"
#include "databases/DatabaseServers.h"
#include "server/Certificate.h"
#include "server/HttpEdge.h"
#include "server/ServerReply.h"
#include "wire/ServerConnection.h"
#include "worlds/PretendMail.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	// A front door with one database behind it.
	struct FPassedOn : Server::IAnswers
	{
		explicit FPassedOn(Databases::FDatabaseServer& InBehind) noexcept
			: Behind(InBehind)
		{
		}
		FPassedOn(const FPassedOn&) = delete;
		FPassedOn& operator=(const FPassedOn&) = delete;
		FPassedOn(FPassedOn&&) = delete;
		FPassedOn& operator=(FPassedOn&&) = delete;
		~FPassedOn() override = default;
		bool IsThere(const Server::FHeaders& /*In*/) noexcept override
		{
			return true;
		}
		bool IsKnown(const std::string& /*Path*/, const Server::FHeaders& /*In*/) noexcept override
		{
			return true;
		}
		std::optional<Server::FReply> RefuseForm(const std::string& /*Path*/, const Server::FHeaders& /*In*/, uint64_t /*Length*/) noexcept override
		{
			return std::nullopt;
		}
		int64_t WhoSends(const std::string& /*Path*/, const Server::FHeaders& /*In*/) noexcept override
		{
			return 0;
		}
		Server::FReply Answer(const std::string& Method, const std::string& Path, const std::string& Body, const Server::FHeaders& In) override
		{
			return Behind.Ask(Method, Path, Body, In);
		}
		Databases::FDatabaseServer& Behind;
	};

	// Answers that wait, each at the one path, until whoever asked has gone.
	struct FWaitsUntilGone : Server::IAnswers
	{
		FWaitsUntilGone() = default;
		FWaitsUntilGone(const FWaitsUntilGone&) = delete;
		FWaitsUntilGone& operator=(const FWaitsUntilGone&) = delete;
		FWaitsUntilGone(FWaitsUntilGone&&) = delete;
		FWaitsUntilGone& operator=(FWaitsUntilGone&&) = delete;
		~FWaitsUntilGone() override = default;

		bool IsThere(const Server::FHeaders& /*In*/) noexcept override
		{
			return true;
		}
		bool IsKnown(const std::string& Path, const Server::FHeaders& /*In*/) override
		{
			return WaitAt("/known", Path);
		}
		int64_t WhoSends(const std::string& Path, const Server::FHeaders& /*unused*/) override
		{
			return WaitAt("/whose", Path) ? 1 : 0;
		}
		std::optional<Server::FReply> RefuseForm(const std::string& /*Path*/, const Server::FHeaders& /*In*/, uint64_t /*Length*/) noexcept override
		{
			return std::nullopt;
		}
		Server::FReply Answer(const std::string& /*Method*/, const std::string& Path, const std::string& /*Body*/, const Server::FHeaders& /*In*/) override
		{
			WaitAt("/", Path);
			return Server::Problem(404, "nothing");
		}
		std::atomic<int> SeenToGo{0};

	private:
		bool WaitAt(const std::string& Here, const std::string& Path)
		{
			SeenToGo += Here == Path && Becomes(Server::HasAskerGone) ? 1 : 0;
			return true;
		}
	};

	void DatabasesAskerWatchTestsEach()
	{
		Run("asker watch: each asker is looked after until its watch ends, and what is waited for is broken off once it has gone", []
		{
			Databases::FAskerWatches Watches;
			std::atomic<int> Looks{0};
			std::atomic<int> Broken{0};
			std::atomic<int> OtherLooks{0};
			std::atomic<bool> bGone{false};
			const auto Never = []
			{ CHECK(false); };
			Databases::FAskerWatch One(Watches, {.HasGone = [&]() noexcept
			{
				++Looks;
				return bGone.load();
			},
			                                     .GiveUp = [&]() noexcept
			{ ++Broken; }});
			CHECK(Becomes([&]() noexcept
			{ return Looks >= 2; }));
			CHECK_EQ(Broken.load(), 0);
			bGone = true;
			CHECK(Becomes([&]() noexcept
			{ return Broken >= 2; })); // again, as the first may have come before there was a connection to close
			CHECK(One.End());
			const int Then = Looks;
			Databases::FAskerWatch Other(Watches, {.HasGone = [&]() noexcept
			{
				++OtherLooks;
				return false;
			},
			                                       .GiveUp = Never});
			CHECK(Becomes([&]() noexcept
			{ return OtherLooks >= 2; }));
			CHECK_EQ(Looks.load(), Then); // not looked at any more: its connection is written to by now
			CHECK(!Other.End() && One.End());
			Databases::FAskerWatch Nobody(Watches, {.HasGone = nullptr, .GiveUp = Never}); // a request that came over no network
			CHECK(!Nobody.End());
		});

		Run("asker watch: a request behind the front door ends when its browser goes away, encrypted or not; one still waited for is answered", []
		{
			std::atomic<int> Asked{0};
			std::atomic<int> Broken{0};
			const Pretend::FListener Real(false, [&](Pretend::FTalk& Talk)
			{
				std::string First;
				std::string Line;
				Talk.ReadLine(First);
				while (Talk.ReadLine(Line) && !Line.empty())
				{
				}
				if (First.starts_with("POST"))
				{
					Talk.ReadBytes(2); // its "{}": closed with it unread, the connection is reset, and an answer not read yet is lost
				}
				if (Has(First, "/leaves"))
				{
					++Asked;
					Broken += Talk.ReadLine(Line) ? 0 : 1; // nothing more comes: it returns when the connection is closed
					return;
				}
				std::this_thread::sleep_for(std::chrono::milliseconds(600)); // looked after twice meanwhile, and still there
				Talk.Write("HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: 4\r\nConnection: close\r\n\r\nhere");
			}, "127.0.0.1", {}, true);
			Databases::FServersSetup Setup;
			Setup.Program = Core::OwnProgram();
			Setup.PatienceSeconds = 600;
			Setup.Words = [&](const std::string&)
			{ return std::vector<std::string>{"--behind-door", std::to_string(Real.Port), std::to_string(Real.Port)}; };
			Databases::FDatabaseServer Behind(Setup, "door", std::make_shared<Databases::FAskerWatches>());
			const Core::FCertificate Own = Core::MakeCertificate({"127.0.0.1"});
			Server::FServer Open;
			Server::FServer Encrypted;
			std::string ErrorText;
			CHECK(Encrypted.Encrypt(Own.Certificate, Own.Key, ErrorText));
			for (Server::FServer& Door : {std::ref(Open), std::ref(Encrypted)})
			{
				Door.AnswerWith(std::make_shared<FPassedOn>(Behind));
				CHECK(Door.Start("127.0.0.1", 0, ErrorText));
			}
			for (const auto& [bEncrypted, bPost] : {std::pair(false, false), std::pair(false, true), std::pair(true, false), std::pair(true, true)})
			{
				const Server::FServer& Door = bEncrypted ? Encrypted : Open;
				const std::string Certificate = bEncrypted ? Own.Certificate : std::string();
				const int Before = Asked;
				const int BrokenBefore = Broken;
				std::optional<Network::FConnection> Browser(std::in_place, Network::FServerAddress{.Host = "127.0.0.1", .Port = Door.Port(), .Safety = bEncrypted ? Network::ESafety::Tls : Network::ESafety::None, .Certificate = Certificate, .Rule = Network::OperatorsOwnRule()});
				Browser->Write(std::string(bPost ? "POST" : "GET") + " /leaves HTTP/1.1\r\nHost: 127.0.0.1\r\n" + (bPost ? "Content-Type: application/json\r\nContent-Length: 2\r\n\r\n{}" : "\r\n"));
				CHECK(Becomes([&]() noexcept
				{ return Asked == Before + 1; }));
				Browser.reset(); // it is closed
				CHECK(Becomes([&]() noexcept
				{ return Broken == BrokenBefore + 1; }));
				const Server::FReply Stays = Server::Request("127.0.0.1", Door.Port(), bPost ? "POST" : "GET", "/stays", bPost ? "{}" : "", {}, "application/json", Certificate);
				CHECK_EQ(std::to_string(Stays.Status) + " " + Stays.Body + (bEncrypted ? " encrypted" : "") + (bPost ? " POST" : ""), std::string("200 here") + (bEncrypted ? " encrypted" : "") + (bPost ? " POST" : ""));
			}
			Open.Stop();
			Encrypted.Stop();
		});

		Run("asker watch: whoever goes while it is asked who they are, or what the front page is, is seen to go", []
		{
			const auto Answers = std::make_shared<FWaitsUntilGone>();
			Server::FServer Door;
			std::string ErrorText;
			Door.AnswerWith(Answers);
			CHECK(Door.Start("127.0.0.1", 0, ErrorText));
			int Seen = 0;
			for (const char* First : {"POST /known", "POST /whose", "GET /"})
			{
				Pretend::SentAsWritten(Door.Port(), {std::string(First) + " HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\n" + (std::string_view(First).starts_with('P') ? "Content-Length: 100000\r\n" : "") + "\r\n"}, {}, true);
				++Seen;
				CHECK(Becomes([&]() noexcept
				{ return Answers->SeenToGo >= Seen; })); // the front page is asked for twice: for an app's page, then for a file
			}
			Door.Stop();
		});
	}
} // namespace

extern const FArea DatabasesAskerWatchTests;
constinit const FArea DatabasesAskerWatchTests("asker watch", {}, DatabasesAskerWatchTestsEach);
