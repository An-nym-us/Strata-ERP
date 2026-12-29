// The web client's own files, which anybody may ask for: sent like every long answer, at a pace and in a turn (522, 586).
#include "Harness.h"
#include "OutgoingRule.h"
#include "Strata/Server.h"
#include "basics/FairTurns.h"
#include "server/HttpEdge.h"
#include "server/PersonsShare.h"
#include "wire/ServerConnection.h"
#include "worlds/FixedText.h"
#include "worlds/PretendMail.h"
#include "worlds/SharePatience.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <ios>
#include <optional>
#include <string>
#include <thread>
#include <utility>

using namespace Strata;

namespace
{
	constexpr FFixedText Local = "127.0.0.1";

	// A server with a client of three files: its page, a small script and one far larger than what a connection takes in at once.
	struct FClientWorld
	{
		static constexpr size_t Size = size_t{32} << 20U;
		const std::filesystem::path Folder = OwnTempPath("client_files");
		Server::FServer Http{};

		FClientWorld() noexcept(false)
		{
			std::filesystem::create_directories(Folder / "assets");
			std::ofstream(Folder / "index.html", std::ios::binary) << "<html></html>";
			std::ofstream(Folder / "assets" / "small.js", std::ios::binary) << "small();";
			std::ofstream(Folder / "assets" / "large.js", std::ios::binary) << "first" << std::string(Size - 9, 'x') << "last";
			std::string ErrorText;
			CHECK(Http.ServeClient(Folder.string(), ErrorText));
			CHECK(Http.Start(Local, 0, ErrorText));
		}
		~FClientWorld()
		{
			TakeDown("ending the server", [this]
			{ Http.Stop(); });
			DropFolder(Folder);
		}
		FClientWorld(const FClientWorld&) = delete;
		FClientWorld& operator=(const FClientWorld&) = delete;
		FClientWorld(FClientWorld&&) = delete;
		FClientWorld& operator=(FClientWorld&&) = delete;

		[[nodiscard]] Server::FReply Get(const std::string& Path, const Server::FHeaders& In = {}) const
		{
			return Server::Request(Local, Http.Port(), "GET", Path, "", In);
		}
		// How many bytes of a file arrive, whatever was said of its length.
		[[nodiscard]] size_t Arrives(const std::string& Path) const
		{
			const std::string Got = Pretend::SentAsWritten(Http.Port(), {"GET " + Path + " HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n"});
			const size_t Head = Got.find("\r\n\r\n");
			CHECK(Head != std::string::npos);
			return Got.size() - Head - 4;
		}
	};

	Core::FTurnHolder Stranger(const std::string& Address)
	{
		return Server::StrangerOf({{Server::RemoteAddress, Address}});
	}

	void ServerClientFileTestsEach()
	{
		Run("client files: a large one comes whole or in part with the page's rules, for as long as its reader takes enough of it", []
		{
			const FClientWorld World;
			const Server::FReply Whole = World.Get("/assets/large.js");
			CHECK(Whole.Status == 200 && Whole.Body.size() == FClientWorld::Size && Whole.Body.starts_with("firstx") && Whole.Body.ends_with("xlast"));
			CHECK(!Whole.Header("Content-Security-Policy").empty() && Whole.Header("Cache-Control").empty() && !Whole.Header("ETag").empty());
			const Server::FReply Part = World.Get("/assets/large.js", {{"Range", "bytes=" + std::to_string(FClientWorld::Size - 5) + "-"}});
			CHECK(Part.Status == 206 && Part.Body == "xlast");
			CHECK_EQ(World.Get("/assets/large.js", {{"If-None-Match", Whole.Header("ETag")}}).Status, 304);
			Server::SetLargeBodyStretch(std::chrono::milliseconds(0)); // each piece took its reader a minute, however busy the computer is
			CHECK(World.Arrives("/assets/large.js") < FClientWorld::Size / 2);
			CHECK_EQ(World.Arrives("/assets/small.js"), size_t{8});
			Server::SetLargeBodyStretch(Server::FBodyPace::Stretch);
			CHECK_EQ(World.Arrives("/assets/large.js"), FClientWorld::Size);
		});

		Run("client files: a network that is being sent as many as it may waits, or is told to come again, while small ones and others go on", []
		{
			const FClientWorld World;
			Core::FFairTurns& Sending = Server::SendingTurns();
			const int Most = Server::MostSentToOne + Server::PersonsShare();
			{
				const FSharePatience Short(20);
				FTurnsTaken Theirs(Sending, Stranger(Local), Most);
				const Server::FReply Refused = World.Get("/assets/large.js");
				CHECK(Refused.Status == 503 && Has(Refused.Body, Server::TooManySent) && Refused.Header("Retry-After") == "5");
				CHECK(Refused.Header("ETag").empty() && Refused.Header("Last-Modified").empty() && Refused.Header("Cache-Control") == "no-store");
				CHECK_EQ(World.Get("/assets/small.js").Body, std::string("small();"));
				Theirs.EndOne();
				CHECK_EQ(World.Get("/assets/large.js").Status, 200);
			}
			const FTurnsTaken Others(Sending, Stranger("203.0.113.7"), Most);
			CHECK_EQ(World.Get("/assets/large.js").Status, 200);
		});

		Run("client files: a large one waits for its network's others and then comes, and is given up when its browser goes away meanwhile", []
		{
			const FClientWorld World;
			const FSharePatience Patient(36'000'000); // ten hours: only what is awaited ends it
			Core::FFairTurns& Sending = Server::SendingTurns();
			FTurnsTaken Theirs(Sending, Stranger(Local), Server::MostSentToOne + Server::PersonsShare());
			const auto OneWaits = [&]
			{ return Becomes([&]
			  { return Sending.Waiting() == 1; }); };
			std::atomic<int> Status{0};
			std::thread Next([&]
			{ Status = World.Get("/assets/large.js").Status; });
			CHECK(OneWaits());
			Theirs.EndOne();
			Next.join();
			CHECK_EQ(Status.load(), 200);
			CHECK(Becomes([&]
			{ return Sending.Held() == Server::MostSentToOne + Server::PersonsShare() - 1; }));
			const FTurnsTaken Again(Sending, Stranger(Local), 1);
			std::optional<Network::FConnection> Browser(std::in_place, Network::FServerAddress{.Host = Local, .Port = World.Http.Port(), .Safety = Network::ESafety::None, .Rule = Network::OperatorsOwnRule()});
			Browser->Write("GET /assets/large.js HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
			CHECK(OneWaits());
			Browser.reset();
			CHECK(Becomes([&]
			{ return Sending.Waiting() == 0; }));
		});

		Run("client files: a large one counts as its network's until the last of it is sent, and one broken off no more", []
		{
			const FClientWorld World;
			Core::FFairTurns& Sending = Server::SendingTurns();
			for (const bool bBreaksOff : {false, true})
			{
				std::optional<Network::FConnection> Browser(std::in_place, Network::FServerAddress{.Host = Local, .Port = World.Http.Port(), .Safety = Network::ESafety::None, .Patience = std::chrono::minutes(5), .Rule = Network::OperatorsOwnRule()});
				Browser->Write("GET /assets/large.js HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n");
				CHECK(Has(Browser->ReadLine(), "200")); // the first of it is here, and most of it is still the server's: no connection holds so much
				CHECK_EQ(Sending.Held(), 1);
				while (!bBreaksOff && !Browser->ReadLine().empty())
				{
				}
				CHECK(bBreaksOff || Browser->ReadBytes(FClientWorld::Size).ends_with("xlast"));
				Browser.reset();
				CHECK(Becomes([&]
				{ return Sending.Held() == 0; }));
			}
		});

		Run("client files: strangers are counted by their network, however many addresses one of them has", []
		{
			CHECK(Stranger("2001:db8:1:2::1") == Stranger("2001:db8:1:2:ffff::9"));
			CHECK(Stranger("2001:db8:1:2::1") != Stranger("2001:db8:1:3::1") && Stranger("2001:db8:1:2::1").Group == Stranger("2001:db8:1:3::1").Group && Stranger("2001:db8:1::1").Group != Stranger("2001:db8:2::1").Group);
			CHECK(Stranger("203.0.113.7") != Stranger("203.0.113.8") && Stranger("203.0.113.7").Group != Stranger("203.0.113.8").Group && Stranger("203.0.113.7").Number < 0);
		});
	}
} // namespace

extern const FArea ServerClientFileTests;
constinit const FArea ServerClientFileTests("client files", {}, ServerClientFileTestsEach);
