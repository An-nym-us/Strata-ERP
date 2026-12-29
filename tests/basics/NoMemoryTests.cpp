// What the host does when the system gives it no more memory: the one request is refused, and the server goes on for all others.
#include "basics/MemoryByName.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "basics/Values.h"
#include "basics/WithoutThrowing.h"
#include "json.hpp"
#include "records/Environment.h"
#include "server/Acme.h"
#include "server/AcmeRenewal.h"
#include "storage/Store.h"
#include "wire/OutgoingRule.h"
#include "wire/ServerConnection.h"
#include "wire/SocketParts.h"
#include "worlds/LoginWorld.h"
#include "worlds/NoMemoryLeft.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <new>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#	include <WinSock2.h>
#endif

using namespace Strata;

// A class nobody has used before the test does.
struct FNamedLate : TModel<FNamedLate>
{
	STRATA_MODEL_CLASS(FNamedLate)
	FChar Name = Char("name");
};

namespace
{
	constexpr const char* WhyNotHere = "the address sanitizer ends the program when there is no memory";
	constexpr const char* WantsNoSanitizer = "a build without the address sanitizer";

	// What is seen without memory, checked once there is some again.
	struct FSeen
	{
		bool bHadNone = false;
		uint32_t Kind = 0;
	};
	// Notes an error with nothing left to note it in. Host functions that may throw nothing do it for an app: an exception let
	// go here ends the whole server.
	FSeen NoteWithout(Core::FEnv& Env, const std::string& Words)
	{
		FSeen Seen;
		for (int Round = 0; Round < 5 && !Seen.bHadNone; ++Round) // the system may get some back meanwhile, from a thread that ends
		{
			const FNoMemoryLeft Nothing;
			if (void* const Asked = NewBytesOrNone(16, std::nothrow))
			{
				DeleteBytes(Asked);
				continue;
			}
			Seen.bHadNone = true;
			Env.SetError(Words, ST_ERROR_ACCESS);
			Seen.Kind = Env.Abi.error;
		}
		return Seen;
	}
	// Connects to an address of the older kind (IPv4) with nothing but the system's own calls, which want no memory of the program's.
	Network::FSocketHandle ConnectedTo(const Network::FFoundAddress& Address)
	{
		const Network::FSocketHandle Made = socket(Address.Family, Address.SocketType, Address.Protocol);
		if (Made != Network::NoSocket && connect(Made, &Address.Raw(), sizeof(sockaddr)) != 0)
		{
			Network::CloseSocket(Made);
			return Network::NoSocket;
		}
		return Made;
	}

	// An exception whose class nobody has asked the name of.
	class FNamedNever final : public std::exception
	{
	};

	void BasicsNoMemoryTestsEach()
	{
		Run("no memory: an error is noted all the same, of its kind, and a clash is known as one", []
		{
			CHECK(Start(Storage("no_memory")));
			if (!CanBeWithoutMemory())
			{
				Skip(WhyNotHere, WantsNoSanitizer);
				return;
			}
			const auto Handle = Host::NewEnv();
			Core::FEnv& Env = *Core::Owner(Handle.get());
			const FSeen Other = NoteWithout(Env, "words longer than what a text holds in itself, so that they need memory");
			CHECK(Other.bHadNone && Other.Kind == ST_ERROR_ACCESS && !Env.HasClashed());
			CHECK_EQ(Env.Error, "out of memory");
			const FSeen Clash = NoteWithout(Env, std::string(Core::RefusalWords("40001")));
			CHECK(Clash.bHadNone && Env.HasClashed());
			Env.SetError("there is some again");
			CHECK_EQ(Env.Error, "there is some again");
			Env.Abi.error = 0;
		});

		Run("no memory: the class of an exception is not asked for in vain, which ended the server", []
		{
			if (!CanBeWithoutMemory())
			{
				Skip(WhyNotHere, WantsNoSanitizer);
				return;
			}
			const FNamedNever Why;
			bool bSaid = false;
			{
				const FNoMemoryLeft Nothing;
				const char* const Kind = Core::KindOf(Why); // Windows has none to give now
				bSaid = Kind && *Kind;
			}
			CHECK(bSaid);
			CHECK(Has(Core::KindOf(Why), "FNamedNever"));
		});

		Run("no memory: while there is none, no size of piece is given, not one byte, and after it every one is", []
		{
			if (!CanBeWithoutMemory())
			{
				Skip(WhyNotHere, WantsNoSanitizer);
				return;
			}
			const auto Given = []
			{
				int Count = 0;
				for (const size_t Size : {size_t{1}, size_t{8}, size_t{9}, size_t{16}, size_t{24}, size_t{100}, size_t{1000}, size_t{5000}, size_t{1} << 20U})
				{
					void* const Room = NewBytesOrNone(Size, std::nothrow); // by its name: clang leaves out a `new` whose piece nobody uses, and counts it as given
					Count += Room != nullptr ? 1 : 0;
					DeleteBytes(Room);
				}
				return Count;
			};
			std::vector<std::unique_ptr<uint8_t>> Small(1000);
			for (std::unique_ptr<uint8_t>& One : Small)
			{
				One = std::make_unique<uint8_t>(uint8_t{1});
			}
			int Without = 9;
			for (size_t Round = 0; Round < 5 && Without > 0; ++Round) // the system may get some back meanwhile, from a thread that ends
			{
				for (size_t At = Round; At < Small.size(); At += 10) // small pieces lie free between others, as in any program that ran a while
				{
					Small.at(At).reset();
				}
				const FNoMemoryLeft Nothing;
				Without = Given();
			}
			CHECK_EQ(Without, 0);
			CHECK_EQ(Given(), 9);
		});

		Run("no memory: what an app asks for with nothing left is refused or answered, and the server goes on", []
		{
			CHECK(Start(Storage("no_memory")));
			if (!CanBeWithoutMemory())
			{
				Skip(WhyNotHere, WantsNoSanitizer);
				return;
			}
			const std::string Long(1000, 'x');
			const std::vector<std::pair<const char*, std::function<void(const FRecordset&, const FVals&)>>> Ways = {
				{"make", [](const FRecordset& Partner, const FVals& Vals)
			{ Base::Create(Partner, Vals); }},
				{"write", [](const FRecordset& Partner, const FVals& Vals)
			{ Base::Write(Partner, Vals); }},
				{"delete", [](const FRecordset& Partner, const FVals&)
			{ Base::Unlink(Partner); }},
				{"search", [](const FRecordset& Partner, const FVals&)
			{ Base::Search(Partner, FDomain()); }},
				{"count", [](const FRecordset& Partner, const FVals&)
			{ Base::SearchCount(Partner, FDomain()); }},
				{"name", [](const FRecordset& Partner, const FVals&)
			{ Base::DisplayName(Partner); }},
				{"set one field", [&](const FRecordset& Partner, const FVals&)
			{ Partner.Set("name", std::string_view(Long)); }},
				{"ask for what is not there", [](const FRecordset& Partner, const FVals&)
			{ std::ignore = Partner.Get("no_such_field"); }},
				{"call what is not there", [](const FRecordset& Partner, const FVals&)
			{ Partner.CallDynamic("no_such_method"); }},
				{"change the context", [](const FRecordset& Partner, const FVals&)
			{ const FContextScope Scope = Partner.Env().WithContext({{"lang", "en_US"}}); }}};
			for (const auto& [Name, Way] : Ways)
			{
				bool bRefused = false;
				{
					const auto Handle = Host::NewEnv();
					const FEnv Env(Handle.get());
					const FVals Vals = Env.Vals({{"name", "Another"}});
					const FRecordset Partner = Base::Create(Env["res.partner"], Env.Vals({{"name", "One"}}));
					Env.Commit();
					const FNoMemoryLeft Nothing;
					try
					{
						Way(Partner, Vals);
					}
					catch (const std::exception&)
					{
						bRefused = true;
					}
				}
				const auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				const FRecordset Next = Base::Create(Env["res.partner"], Env.Vals({{"name", Name}}));
				CHECK_EQ(std::string(Next.Get("name").AsStr()), Name);
				CHECK(bRefused || std::string_view(Name) != "make");
			}
		});

		Run("no memory: a model class whose fields could not be named is named at its next use", []
		{
			if (!CanBeWithoutMemory())
			{
				Skip(WhyNotHere, WantsNoSanitizer);
				return;
			}
			Detail::ClassesOfLibrary(); // where the classes are kept: made before, so that it is the class itself that finds no memory
			bool bRefused = false;
			{
				const FNoMemoryLeft Nothing;
				try
				{
					static_cast<void>(FNamedLate::Prototype());
				}
				catch (const std::exception&)
				{
					bRefused = true;
				}
			}
			CHECK(bRefused && !FNamedLate::LevelInfo().Proto);
			static_cast<void>(FNamedLate::Prototype());
			CHECK(FNamedLate::LevelInfo().Proto && FNamedLate::LevelInfo().Fields.size() == 1);
		});

		Run("no memory: JSON is cleared away, long, wide and as deep as one from outside may be", []
		{
			if (!CanBeWithoutMemory())
			{
				Skip(WhyNotHere, WantsNoSanitizer);
				return;
			}
			nlohmann::ordered_json Deep = nlohmann::ordered_json::array({"a text that does not fit into the text itself, so it has memory"});
			for (int Level = 1; Level < Core::DeepestJson; ++Level)
			{
				Deep = Level % 2 != 0 ? nlohmann::ordered_json{{"within", std::move(Deep)}, {"beside", {1, 2}}} : nlohmann::ordered_json::array({1, std::move(Deep), 2});
			}
			std::vector<nlohmann::ordered_json> Held;
			Held.push_back(std::move(Deep));
			Held.emplace_back(std::vector<int>(100'000, 7));
			Held.emplace_back(std::vector<std::vector<int>>(1000, {1, 2, 3}));
			size_t Left = 0;
			{
				const FNoMemoryLeft Nothing;
				Held.clear(); // a destructor that asks for memory it does not get ends the program here
				Left = Held.size();
			}
			CHECK_EQ(Left, size_t{0});
			CHECK_EQ(nlohmann::ordered_json::array({1, "two"}).dump(), "[1,\"two\"]");
		});

		Run("no memory: a stranger's request that comes when there is none ends with its connection, and the next one is answered as ever", []
		{
			CHECK(Start(Storage("no_memory")));
			if (!CanBeWithoutMemory())
			{
				Skip(WhyNotHere, WantsNoSanitizer);
				return;
			}
			if (!CanStartThreadsWithoutMemory())
			{
				Skip("Windows ends the program when another thread finds no memory (838)", "Linux");
				return;
			}
			const std::filesystem::path Client = OwnTempPath("no_memory_client");
			std::filesystem::create_directories(Client);
			std::ofstream(Client / "index.html") << "<html></html>";
			Server::FServer Http;
			std::string ErrorText;
			CHECK(Http.ServeClient(Client.string(), ErrorText));
			CHECK(Http.Start("127.0.0.1", 0, ErrorText));
			const auto Ask = [&]
			{ return Server::Request("127.0.0.1", Http.Port(), "GET", "/api/session", "", With("a login nobody has")); };
			const Server::FReply Before = Ask();
			Network::FConnection Stranger(Network::FServerAddress{.Host = "127.0.0.1", .Port = Http.Port(), .Safety = Network::ESafety::None, .Patience = std::chrono::minutes(5), .Rule = Network::OperatorsOwnRule()});
			Stranger.Write("GET /api/session HTTP/1.1\r\nHost: 127.0.0.1\r\nCookie: session_id=a login nobody has\r\nConnection: close\r\n");
			// Connections kept for the next request, which comes when there is no memory: the library looks after these itself (836).
			const std::string Next = "GET /index.html HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n";
			std::vector<std::unique_ptr<Network::FConnection>> Kept;
			for (int Index = 0; Index < 4; ++Index)
			{
				Kept.push_back(std::make_unique<Network::FConnection>(Network::FServerAddress{.Host = "127.0.0.1", .Port = Http.Port(), .Safety = Network::ESafety::None, .Patience = std::chrono::minutes(5), .Rule = Network::OperatorsOwnRule()}));
				Kept.back()->Write(Next);
				CHECK(Has(Kept.back()->ReadLine(), " 200 "));
			}
			bool bEnded = false;
			{
				const FNoMemoryLeft Nothing;
				try
				{
					for (const auto& One : Kept)
					{
						One->TryWrite(Next);
					}
					Stranger.Write("\r\n");
					for (int Round = 0; Round < 20 && !bEnded; ++Round) // looking at a connection may itself want memory, and say nothing came
					{
						std::this_thread::sleep_for(std::chrono::milliseconds(50));
						bEnded = Stranger.Wait(std::chrono::milliseconds(50));
					}
				}
				catch (const std::exception&)
				{
					bEnded = true; // the server broke it off
				}
			}
			CHECK(bEnded || Stranger.Wait(std::chrono::minutes(5)));
			const Server::FReply After = Ask();
			CHECK(Before.Status != 0 && After.Status == Before.Status);
			CHECK_EQ(After.Body, Before.Body);
			Http.Stop();
			std::error_code Ignored;
			std::filesystem::remove_all(Client, Ignored);
		});

		Run("no memory: strangers who connect to where the certificate authority asks are let go of, and it goes on for the next (836)", []
		{
			if (!CanBeWithoutMemory())
			{
				Skip(WhyNotHere, WantsNoSanitizer);
				return;
			}
			if (!CanStartThreadsWithoutMemory())
			{
				Skip("Windows ends the program when another thread finds no memory (838)", "Linux");
				return;
			}
			Server::Acme::FAcmePlace Place;
			Place.Names = {"erp.example.com"};
			Place.ChallengePort = 0;
			Server::FChallengeServer Answers;
			std::string ErrorText;
			CHECK(Answers.Start("127.0.0.1", Place, 443, ErrorText));
			const auto Ask = [&]
			{ return Server::Request("127.0.0.1", Answers.Port(), "GET", "/", "", {{"Host", "erp.example.com"}}, "").Status; };
			CHECK_EQ(Ask(), 301);
			const Network::FFoundAddress Where = Network::AllowedAddressesOf("127.0.0.1", Answers.Port(), Network::OperatorsOwnRule()).at(0);
			std::array<Network::FSocketHandle, 4> Strangers{};
			{
				const FNoMemoryLeft Nothing;
				std::ranges::generate(Strangers, [&]
				{ return ConnectedTo(Where); });
				std::this_thread::sleep_for(std::chrono::seconds(1)); // it finds them meanwhile; an exception let go there ends the program
			}
			for (const Network::FSocketHandle One : Strangers)
			{
				CHECK(One != Network::NoSocket);
				Network::CloseSocket(One);
			}
			CHECK_EQ(Ask(), 301);
		});
	}
} // namespace

extern const FArea BasicsNoMemoryTests;
constinit const FArea BasicsNoMemoryTests("no memory", {}, BasicsNoMemoryTestsEach);
