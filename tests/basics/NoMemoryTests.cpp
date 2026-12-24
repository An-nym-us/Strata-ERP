// What the host does when the system gives it no more memory: the one request is refused, and the server goes on for all others.
#include "basics/Values.h"
#include "records/Environment.h"
#include "storage/Store.h"
#include "wire/ServerConnection.h"
#include "worlds/LoginWorld.h"
#include "worlds/NoMemoryLeft.h"

#include <functional>
#include <new>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	constexpr const char* WhyNotHere = "the address sanitizer ends the program when there is no memory";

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
		const FNoMemoryLeft Nothing;
		void* const Asked = ::operator new(16, std::nothrow);
		Seen.bHadNone = !Asked;
		::operator delete(Asked);
		Env.SetError(Words, ST_ERROR_ACCESS);
		Seen.Kind = Env.Abi.error;
		return Seen;
	}
} // namespace

static const FArea GArea("no memory", {}, []
{
	Run("no memory: an error is noted all the same, of its kind, and a clash is known as one", []
	{
		CHECK(Start(Storage("no_memory")));
		if (!CanBeWithoutMemory())
		{
			return Skip(WhyNotHere);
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

	Run("no memory: what an app asks for with nothing left is refused or answered, and the server goes on", []
	{
		CHECK(Start(Storage("no_memory")));
		if (!CanBeWithoutMemory())
		{
			return Skip(WhyNotHere);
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
		{ Partner.Get("no_such_field"); }},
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

	Run("no memory: JSON is cleared away, long, wide and as deep as one from outside may be", []
	{
		if (!CanBeWithoutMemory())
		{
			return Skip(WhyNotHere);
		}
		nlohmann::ordered_json Deep = nlohmann::ordered_json::array({"a text that does not fit into the text itself, so it has memory"});
		for (int Level = 1; Level < Core::DeepestJson; ++Level)
		{
			Deep = Level % 2 ? nlohmann::ordered_json{{"within", std::move(Deep)}, {"beside", {1, 2}}} : nlohmann::ordered_json::array({1, std::move(Deep), 2});
		}
		std::vector<nlohmann::ordered_json> Held;
		Held.push_back(std::move(Deep));
		Held.push_back(nlohmann::ordered_json(std::vector<int>(100'000, 7)));
		Held.push_back(nlohmann::ordered_json(std::vector<std::vector<int>>(1000, {1, 2, 3})));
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
			return Skip(WhyNotHere);
		}
		if (!CanStartThreadsWithoutMemory())
		{
			return Skip("Windows ends the program when another thread finds no memory (838): only on Linux");
		}
		Server::FServer Http;
		std::string ErrorText;
		CHECK(Http.Start("127.0.0.1", 0, ErrorText));
		const auto Ask = [&]
		{ return Server::Request("127.0.0.1", Http.Port(), "GET", "/api/session", "", With("a login nobody has")); };
		const Server::FReply Before = Ask();
		Network::FConnection Stranger(Network::FServerAddress{.Host = "127.0.0.1", .Port = Http.Port(), .Safety = Network::ESafety::None, .Patience = std::chrono::minutes(5)});
		Stranger.Write("GET /api/session HTTP/1.1\r\nHost: 127.0.0.1\r\nCookie: session_id=a login nobody has\r\nConnection: close\r\n");
		bool bEnded = false;
		{
			const FNoMemoryLeft Nothing;
			try
			{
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
	});
});
