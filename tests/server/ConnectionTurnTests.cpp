// Turns at the database's connections (db_maxconn, problem 392): many requests at once on a small bound all get their
// answers, none holds two connections at a time, and one that waits in vain is told so. And everybody's share of the server
// (problem 376): whoever asks for more than theirs waits for their own requests, and nobody else does.
#include "login/AuthParts.h"
#include "Harness.h"
#include "OutgoingRule.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "basics/FairTurns.h"
#include "login/Auth.h"
#include "mounting/Runtime.h"
#include "records/Connections.h"
#include "records/Files.h"
#include "server/Gate.h"
#include "server/HttpEdge.h"
#include "server/PersonsShare.h"
#include "server/ServerReply.h"
#include "server/Session.h"
#include "server/SessionParts.h"
#include "storage/Store.h"
#include "wire/ServerConnection.h"
#include "worlds/LoginWorld.h"
#include "worlds/SharePatience.h"
#include <atomic>
#include <memory>
#include <optional>
#include <thread>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

using namespace Strata;

namespace
{
	constexpr int Unhurried = 36'000'000; // ten hours: a turn that does not come fails the test, however late it is given up

	// Knows whoever asks so many times, and not after; whose number it is, it never says.
	struct FLeavesMeanwhile : Server::IAnswers
	{
		FLeavesMeanwhile() = default;
		FLeavesMeanwhile(const FLeavesMeanwhile&) = delete;
		FLeavesMeanwhile& operator=(const FLeavesMeanwhile&) = delete;
		FLeavesMeanwhile(FLeavesMeanwhile&&) = delete;
		FLeavesMeanwhile& operator=(FLeavesMeanwhile&&) = delete;
		~FLeavesMeanwhile() override = default;

		bool IsThere(const Server::FHeaders& /*In*/) noexcept override
		{
			return true;
		}
		bool IsKnown(const std::string& /*Path*/, const Server::FHeaders& /*In*/) noexcept override
		{
			return ++Asked <= KnownFor;
		}
		std::optional<Server::FReply> RefuseForm(const std::string& /*Path*/, const Server::FHeaders& /*In*/, uint64_t /*Length*/) noexcept override
		{
			return std::nullopt;
		}
		int64_t WhoSends(const std::string& /*Path*/, const Server::FHeaders& /*In*/) noexcept override
		{
			return 0;
		}
		Server::FReply Answer(const std::string& /*Method*/, const std::string& /*Path*/, const std::string& /*Body*/, const Server::FHeaders& /*In*/) noexcept override
		{
			return {};
		}
		std::atomic<int> Asked{0}, KnownFor{0};
	};

	// Sets how many may work at once and how long one waits, and puts both back.
	struct FTurnBound
	{
		FTurnBound(int Most, int PatienceMs) noexcept
		{
			Core::GMostConnections = Most;
			Core::GTurnPatienceMs = PatienceMs;
		}
		~FTurnBound()
		{
			Core::GMostConnections = 64;
			Core::GTurnPatienceMs = 60000;
		}
		FTurnBound(const FTurnBound&) = delete;
		FTurnBound& operator=(const FTurnBound&) = delete;
		FTurnBound(FTurnBound&&) = delete;
		FTurnBound& operator=(FTurnBound&&) = delete;
	};

	Core::FConnections& ConnectionsOfTheDatabase()
	{
		return Core::TheRuntime().OwningDatabase().Connections;
	}

	// Requests of a person that are being worked on: as many as they may have at once, for as long as this lives.
	struct FShareTaken
	{
		explicit FShareTaken(st_id InPerson)
			: Person(InPerson)
		{
			while (Server::PersonsTurns().Take(Person, std::chrono::milliseconds::zero()) == Core::ECame::Mine)
			{
				++Count;
			}
		}
		~FShareTaken()
		{
			TakeDown("giving the turns back", [this]
			{
				while (Count > 0)
				{
					EndOne();
				}
			});
		}
		FShareTaken(const FShareTaken&) = delete;
		FShareTaken& operator=(const FShareTaken&) = delete;
		FShareTaken(FShareTaken&&) = delete;
		FShareTaken& operator=(FShareTaken&&) = delete;
		void EndOne()
		{
			--Count;
			Server::PersonsTurns().Leave(Person);
		}
		const st_id Person;
		int Count = 0;
	};

	// Made once somebody waits for their share: a request on a thread of its own, whose answer comes with End().
	struct FWaitingRequest
	{
		FWaitingRequest(const Server::FHeaders& Who, const std::string& Method, const std::string& Path, const std::string& Body)
		{
			Thread = std::thread([this, Sent = Server::FHeaders(Who), Verb = std::string(Method), Place = std::string(Path), Text = std::string(Body)]
			{
				Answer = Server::Handle(Verb, Place, Text, Sent);
				bAnswered = true;
			});
			CHECK(Becomes([]
			{ return Server::PersonsTurns().Waiting() == 1; }));
		}
		~FWaitingRequest()
		{
			TakeDown("waiting for the request", [this]
			{ End(); });
		}
		FWaitingRequest(const FWaitingRequest&) = delete;
		FWaitingRequest& operator=(const FWaitingRequest&) = delete;
		FWaitingRequest(FWaitingRequest&&) = delete;
		FWaitingRequest& operator=(FWaitingRequest&&) = delete;
		const Server::FReply& End()
		{
			if (Thread.joinable())
			{
				Thread.join();
			}
			return Answer;
		}
		Server::FReply Answer{};
		std::atomic<bool> bAnswered{false};
		std::thread Thread{};
	};

	void ConnectionTurnTests()
	{
		Run("turns: with room for two at once, sixteen requests at once all get their answers, and none holds two connections at a time", [&]
		{
			FLoginWorld const World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const FTurnBound Bound(2, Unhurried); // a turn always comes: each request ends without anybody's help
			Core::MostTurnsOnOneThreadSince();
			std::atomic<int> Answered{0};
			std::vector<std::thread> Threads;
			Threads.reserve(16);
			for (int Index = 0; Index < 16; ++Index)
			{
				Threads.emplace_back([&]
				{
					// The session is checked on every one: what froze three servers under 500 users held its connection
					// while the user's own environment waited for another.
					const bool bSession = AskAs(Sal, "GET", "/api/session").Status == 200;
					const bool bSearch = On(Sal, "sale.order", "search").Status == 200;
					Answered += bSession && bSearch;
				});
			}
			for (std::thread& Thread : Threads)
			{
				Thread.join();
			}
			CHECK_EQ(Answered.load(), 16);
			CHECK_EQ(Core::MostTurnsOnOneThreadSince(), 1);
			CHECK_EQ(ConnectionsOfTheDatabase().TurnsHeld(), 0);
		});

		Run("turns: with room for one, the next waits until it is free; one that waits in vain is answered 503, and a thread that holds one is never kept waiting", [&]
		{
			FLoginWorld const World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const FTurnBound Bound(1, Unhurried);
			Core::FConnections& Connections = ConnectionsOfTheDatabase();
			Core::FConnectionTurn Held = Connections.TakeTurn();
			{ // the same thread takes a second without waiting: waiting there, it would wait for itself
				const Core::FConnectionTurn Second = Connections.TakeTurn();
				CHECK_EQ(Connections.TurnsHeld(), 2);
			}
			CHECK_EQ(Connections.TurnsHeld(), 1);
			std::atomic<bool> bGot{false};
			std::thread Next([&]
			{
				const Core::FConnectionTurn Mine = Connections.TakeTurn();
				bGot = true;
			});
			Becomes([&]
			{ return Connections.WaitingForTurn() == 1; });
			CHECK(!bGot);
			Held.Leave();
			Next.join();
			CHECK(bGot.load());
			CHECK_EQ(Connections.TurnsHeld(), 0);
			CHECK_EQ(Connections.WaitingForTurn(), 0);

			// Nothing can free the one held here, however long a request waits: it is told so, and nothing was done.
			Held = Connections.TakeTurn();
			Core::GTurnPatienceMs = 20;
			Server::FReply Refused;
			std::thread Waiting([&]
			{ Refused = Server::Handle("POST", "/api/models/res.partner/create", FJsonDoc{{"values", {{"name", "Never made"}}}}.dump(), Sal); });
			Waiting.join();
			CHECK_EQ(Refused.Status, 503);
			CHECK(Has(Refused.Body, "no connection to the database came free in time"));
			Held.Leave();
			Core::GTurnPatienceMs = Unhurried;
			AsSystem([&](FEnv& Env)
			{ CHECK(Base::Search(Env["res.partner"], FDomain{{"name", ST_EQ, "Never made"}}).IsEmpty()); });

			// No bound: another thread has its turn at once, however many are held.
			Core::GMostConnections = 0;
			Held = Connections.TakeTurn();
			std::thread Unbound([&]
			{
				const Core::FConnectionTurn Mine = Connections.TakeTurn();
				CHECK_EQ(Connections.TurnsHeld(), 2);
			});
			Unbound.join();
			// One turn put in the place of another: the one before is over.
			Held = Connections.TakeTurn();
			CHECK_EQ(Connections.TurnsHeld(), 1);
		});
	}

	void ShareTests()
	{
		Run("turns: a person's share is a quarter of what the server does at once, and one at the least", []
		{
			const auto ShareWith = [](int Connections) noexcept
			{
				const FTurnBound Bound(Connections, Unhurried);
				return Server::PersonsShare();
			};
			CHECK_EQ(ShareWith(8), 2);
			CHECK_EQ(ShareWith(1), 1);
			CHECK_EQ(ShareWith(0), Server::AnsweringThreads() / 4); // no bound but the threads
			CHECK_EQ(ShareWith(100'000), Server::AnsweringThreads() / 4);
		});

		Run("turns: a person whose share is taken waits for their own requests, outside the gate, while everybody else is answered", []
		{
			const FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const FSharePatience Patient(Unhurried);
			FShareTaken Taken(World.Sal);
			CHECK_EQ(Taken.Count, Server::PersonsShare());
			FWaitingRequest One(Sal, "POST", "/api/models/sale.order/search", "{}");
			CHECK_EQ(On(Eva, "res.users", "search").Status, 200);
			CHECK_EQ(AskAs(Sal, "GET", "/api/session").Status, 200); // who they are is said all the same
			CHECK(Server::Gate().Alone());                           // a change of the apps waits for nobody who only waits
			Server::Gate().Open();
			CHECK(!One.bAnswered);
			Taken.EndOne();
			CHECK_EQ(One.End().Status, 200);
			CHECK_EQ(JsonOf(One.Answer).at("ids").size(), size_t{1});
			CHECK_EQ(Server::PersonsTurns().Held(), Taken.Count); // given back with the answer
		});

		Run("turns: a login that ends while its request waits is a stranger's, and one that waited in vain or finds no room did nothing", []
		{
			const FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const std::string Make = FJsonDoc{{"values", {{"name", "Never made"}}}}.dump();
			FShareTaken Taken(World.Sal);
			{
				const FSharePatience Patient(Unhurried);
				FWaitingRequest One(Sal, "POST", "/api/models/res.partner/create", Make);
				CHECK_EQ(AskAs(Sal, "POST", "/api/session/logout").Status, 200);
				Taken.EndOne();
				CHECK_EQ(One.End().Status, 401);
			}
			const Server::FHeaders Again = LogIn("sal", SalPw);
			const FShareTaken Rest(World.Sal);
			{
				const FSharePatience Short(20);
				const Server::FReply Refused = Server::Handle("POST", "/api/models/res.partner/create", Make, Again);
				CHECK(Refused.Status == 503 && Has(Refused.Body, "many of your requests are being worked on already") && Refused.Header("Retry-After") == "5");
			}
			const FSharePatience Patient(Unhurried); // with no room to wait it is refused at once
			std::vector<std::thread> Crowd;
			std::atomic<int> Came{0};
			Crowd.reserve(Server::MostWaitingEach);
			for (int Index = 0; Index < Server::MostWaitingEach; ++Index)
			{
				Crowd.emplace_back([&]
				{ Came += Server::PersonsTurns().Take(World.Sal, std::chrono::hours(10)) == Core::ECame::Mine; });
			}
			CHECK(Becomes([]
			{ return Server::PersonsTurns().Waiting() == Server::MostWaitingEach; }));
			CHECK_EQ(Server::Handle("POST", "/api/models/res.partner/create", Make, Again).Status, 503);
			CHECK(AskAs(Again, "POST", "/api/live", {{"questions", FJsonDoc(FJsonDoc::value_t::array)}}).Body.at("later") == true); // a screen that only looks never waits
			for (int Index = 0; Index < Server::MostWaitingEach; ++Index)
			{ // each turn given back lets the next one in
				const int Before = Came;
				Server::PersonsTurns().Leave(World.Sal);
				CHECK(Becomes([&]() noexcept
				{ return Came == Before + 1; }));
			}
			for (std::thread& Thread : Crowd)
			{
				Thread.join();
			}
			CHECK_EQ(Server::PersonsTurns().Waiting(), 0);
			AsSystem([&](FEnv& Env)
			{ CHECK(Base::Search(Env["res.partner"], FDomain{{"name", ST_EQ, "Never made"}}).IsEmpty()); });
		});

		Run("turns: one person who asks for whole tables many times at once gets them all, a few at a time, and another is answered meanwhile", []
		{
			const FLoginWorld World;
			// Fewer under Microsoft's sanitizer, where each takes a minute: a request is given up after ten (ServerClient.cpp).
			constexpr int Asks = bAddressSanitized ? 10 : 24;
			AsSystem([&](FEnv& Env)
			{
				Env["res.partner"].CreateMany(std::vector<FVals>(1'500, Env.Vals({{"name", "Crowd"}})));
				Env.Commit();
			});
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const FTurnBound Bound(8, Unhurried);
			const FSharePatience Patient(Unhurried);
			Server::FServer Http;
			std::string ErrorText;
			CHECK(Http.Start("127.0.0.1", 0, ErrorText));
			std::atomic<int> Whole{0};
			std::atomic<int> Under{0};
			std::atomic<bool> bTooMany{false};
			std::vector<std::thread> Threads;
			Threads.reserve(Asks);
			for (int Index = 0; Index < Asks; ++Index)
			{
				Threads.emplace_back([&]
				{
					const Server::FReply Got = Server::Request("127.0.0.1", Http.Port(), "POST", "/api/models/res.partner/search_read", R"({"limit": 0, "domain": [["name", "=", "Crowd"]]})", Sal);
					Whole += Got.Status == 200 && JsonOf(Got).at("records").size() == 1'500;
					++Under;
				});
			}
			for (bool bFirst = true; bFirst || Under < Asks; bFirst = false)
			{ // for as long as they are at it, and once at the least
				CHECK_EQ(Server::Request("127.0.0.1", Http.Port(), "POST", "/api/models/res.users/search", "{}", Eva).Status, 200);
				bTooMany = bTooMany || Server::PersonsTurns().Held() > 2 + 1; // two of the one person's, and one of the other's
			}
			for (std::thread& Thread : Threads)
			{
				Thread.join();
			}
			CHECK_EQ(Whole.load(), Asks);
			CHECK(!bTooMany);
		});

		Run("turns: a turn may outlive the thread that took it, and another gives it back; nothing is left of either", []
		{
			const FLoginWorld World;
			const FTurnBound Bound(1, 1);
			Core::FConnections& Connections = ConnectionsOfTheDatabase();
			CHECK_EQ(Core::ThreadsWithTurns(), size_t{0});
			Core::FConnectionTurn Taken;
			Core::FConnectionTurn Second;
			std::thread([&]
			{
				Taken = Connections.TakeTurn();
				Second = Connections.TakeTurn(); // it holds one already, so it is not kept waiting
			}).join();
			CHECK(Connections.TurnsHeld() == 2 && Core::ThreadsWithTurns() == 1);
			const auto GetsNone = [&Connections]
			{ CHECK_ERROR(Core::NoTurnCame, static_cast<void>(Connections.TakeTurn())); };
			GetsNone();
			std::thread(GetsNone).join();                  // a new thread is not taken for the one that ended
			CHECK_EQ(Core::ThreadsWithTurns(), size_t{1}); // whoever waited in vain is counted no more
			std::thread([&]() noexcept
			{ Taken.Leave(); })
				.join();
			CHECK(Connections.TurnsHeld() == 1 && Core::ThreadsWithTurns() == 1);
			Taken.Leave(); // twice is once
			Second.Leave();
			CHECK(Connections.TurnsHeld() == 0 && Core::ThreadsWithTurns() == 0);
			static_cast<void>(Connections.TakeTurn());
		});

		Run("turns: a thread that runs jobs waits for a connection as long as it takes, and only while it does", []
		{
			const FLoginWorld World;
			const FTurnBound Bound(1, 1);
			Core::FConnections& Connections = ConnectionsOfTheDatabase();
			Core::FConnectionTurn Held = Connections.TakeTurn();
			std::atomic<bool> bGot{false};
			std::atomic<bool> bGaveUp{false};
			std::thread([&]
			{
				{
					const Core::FWithoutHurry Patient;
				}
				try
				{
					const Core::FConnectionTurn Mine = Connections.TakeTurn(); // as patient as a request again
				}
				catch (const FError&)
				{
					bGaveUp = true;
				}
			}).join();
			CHECK(bGaveUp);
			std::thread Job([&]
			{
				const Core::FWithoutHurry Patient;
				{
					const Core::FWithoutHurry Within; // what ends within it changes nothing
				}
				try
				{
					const Core::FConnectionTurn Mine = Connections.TakeTurn();
					bGot = true;
				}
				catch (const FError&)
				{
					bGot = false;
				}
			});
			CHECK(Becomes([&]
			{ return Connections.WaitingForTurn() == 1; }));
			std::this_thread::sleep_for(std::chrono::milliseconds(100)); // a hundred times what a request waits here: nothing comes of it
			CHECK_EQ(Connections.WaitingForTurn(), 1);
			Held.Leave();
			Job.join();
			CHECK(bGot);
		});

		Run("turns: what looks after the files by the hour waits for a connection as long as it takes", []
		{
			const FLoginWorld World;
			const FKeptFiles Files;
			Core::SetFileStore(Core::OpenDatabaseFiles(Files.Folder.string()));
			Server::FServer Server; // not started: the hour's work is all it does
			const FTurnBound Bound(1, 1);
			Core::FConnections& Connections = ConnectionsOfTheDatabase();
			Core::FConnectionTurn Held = Connections.TakeTurn();
			Server.DoHourlyWork();
			CHECK(Becomes([&]
			{ return Connections.WaitingForTurn() == 1; }));
			std::this_thread::sleep_for(std::chrono::milliseconds(100)); // a hundred times what a request waits here
			CHECK_EQ(Connections.WaitingForTurn(), 1);
			Held.Leave();
			CHECK(Becomes([&]
			{ return Connections.WaitingForTurn() == 0; }));
		});
	}

	// The routes about one's own login, which are counted by themselves.
	void SessionShareTests()
	{
		Run("turns: of one person only a few requests about their own login are worked on at a time; others, and logins, are answered", []
		{
			const FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			Core::FFairTurns& Turns = Server::SessionTurns();
			for (int Index = 0; Index < Server::MostSessionOfOne - 1; ++Index)
			{
				Turns.TakeAnyway(World.Sal);
			}
			CHECK_EQ(AskAs(Sal, "GET", "/api/session").Status, 200);
			CHECK_EQ(Turns.Held(), Server::MostSessionOfOne - 1); // given back
			Turns.TakeAnyway(World.Sal);
			{
				const FSharePatience Short(20);
				const Server::FReply Refused = Server::Handle("GET", "/api/session", "", Sal);
				CHECK(Refused.Status == 503 && Refused.Header("Retry-After") == "1");
				CHECK_EQ(AskAs(Eva, "GET", "/api/session").Status, 200);
				CHECK(!LogIn("sal", SalPw).empty());
				CHECK_EQ(On(Sal, "res.partner", "search").Status, 200);
			}
			const FSharePatience Patient(Unhurried);
			std::atomic<int> Status{0};
			std::thread Next([&]
			{ Status = Server::Handle("GET", "/api/session", "", Sal).Status; });
			CHECK(Becomes([&]
			{ return Turns.Waiting() == 1; }));
			CHECK(Server::Gate().Alone()); // it waits outside
			Server::Gate().Open();
			CHECK_EQ(AskAs(Sal, "POST", "/api/session/logout").Status, 200); // counted by its login, not by its person
			Turns.Leave(World.Sal);
			Next.join();
			CHECK_EQ(Status.load(), 401); // its login ended while it waited
			for (int Index = 0; Index < Server::MostSessionOfOne - 1; ++Index)
			{
				Turns.Leave(World.Sal);
			}
			CHECK_EQ(Turns.Held(), 0);
		});

		Run("turns: a request that ends a login does not wait for long for one that has its user's row", []
		{
			const FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			AsSystem([&](FEnv& Env)
			{
				if (!OnPostgres())
				{ // memory has no such limit, nor connections that run out
					return;
				}
				Core::Auth::LockUser(Env, World.Sal);
				Core::Auth::GLongestWaitForUser = 50;
				Server::FReply Refused;
				std::thread([&]
				{ Refused = Server::Handle("POST", "/api/session/logout", "{}", Sal); })
					.join();
				Core::Auth::GLongestWaitForUser = 10'000;
				CHECK(Refused.Status == 422 && Has(Refused.Body, Core::RefusalWords("55P03")));
			});
			CHECK_EQ(AskAs(Sal, "GET", "/api/session").Status, 200);
			CHECK_EQ(AskAs(Sal, "POST", "/api/session/logout").Status, 200);
			CHECK_EQ(AskAs(Sal, "GET", "/api/session").Status, 401);
		});

		Run("turns: once a login is made its answer waits for a connection as long as it takes, and is never 'come again'", []
		{
			const FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			Core::Auth::FLogin Made;
			Made.Who = Server::Session::Identify(Sal, false);
			Made.Token = "a token";
			CHECK_EQ(Made.Who.Uid, World.Sal);
			const FTurnBound Bound(1, 1);
			Core::FConnections& Connections = ConnectionsOfTheDatabase();
			Core::FConnectionTurn Held = Connections.TakeTurn();
			std::atomic<int> Status{0};
			std::thread Next([&]
			{ Status = Server::AnswerOrProblem("a login", [&]
			  { return Server::Session::LetIn(Made, Server::Session::FAsked(Server::FJson(), Sal)); })
				           .Status; });
			CHECK(Becomes([&]
			{ return Connections.WaitingForTurn() == 1; }));
			std::this_thread::sleep_for(std::chrono::milliseconds(100)); // a hundred times what a request waits here
			Held.Leave();
			Next.join();
			CHECK_EQ(Status.load(), 200);
		});
	}

	// Large bodies: how many of one person are read at a time, and how fast they have to arrive.
	void LargeBodyTests()
	{
		Run("turns: of one person eight large bodies are read at a time; one more waits, or is told to come again, while others and small ones are read", []
		{
			const FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			std::string ErrorText;
			Server::FServer Server;
			CHECK(Server.Start("127.0.0.1", 0, ErrorText));
			const auto Send = [&](const Server::FHeaders& Who, size_t Spaces)
			{ return Server::Request("127.0.0.1", Server.Port(), "POST", "/api/models/res.partner/search", "{}" + std::string(Spaces, ' '), Who); };
			constexpr size_t Large = 70'000;
			Core::FFairTurns& Reading = Server::ReadingTurns();
			for (int Index = 0; Index < Server::MostReadOfOne - 1; ++Index)
			{
				Reading.TakeAnyway(World.Sal);
			}
			CHECK_EQ(Send(Sal, Large).Status, 200); // the eighth
			CHECK(Becomes([&]
			{ return Reading.Held() == Server::MostReadOfOne - 1; })); // given back
			Reading.TakeAnyway(World.Sal);
			{
				const FSharePatience Short(20);
				const Server::FReply Refused = Send(Sal, Large);
				CHECK(Refused.Status == 503 && Has(Refused.Body, "many requests of yours are arriving already") && Refused.Header("Retry-After") == "5");
				CHECK_EQ(Send(LogIn("sal", SalPw), Large).Status, 503); // another login of the same person
				CHECK_EQ(Send(Eva, Large).Status, 200);
				CHECK_EQ(Send(Sal, 0).Status, 200);
			}
			const FSharePatience Patient(Unhurried);
			std::atomic<int> Status{0};
			std::thread Next([&]
			{ Status = Send(Sal, Large).Status; });
			CHECK(Becomes([&]
			{ return Reading.Waiting() == 1; }));
			Reading.Leave(World.Sal);
			Next.join();
			CHECK_EQ(Status.load(), 200);
			for (int Index = 0; Index < Server::MostReadOfOne - 1; ++Index)
			{
				Reading.Leave(World.Sal);
			}
			CHECK(Becomes([&]
			{ return Reading.Held() == 0; }));
			Server.Stop();
		});

		Run("turns: a large body is not read when its sender's login ends between the questions who sends it; a visitor nobody counts is let in (905)", []
		{
			const auto Answers = std::make_shared<FLeavesMeanwhile>();
			std::string ErrorText;
			Server::FServer Server;
			Server.AnswerWith(Answers);
			CHECK(Server.Start("127.0.0.1", 0, ErrorText));
			// The head alone: what is read of a body would be waited for.
			const auto SaidToHead = [&]
			{
				Network::FConnection Sends(Network::FServerAddress{.Host = "127.0.0.1", .Port = Server.Port(), .Safety = Network::ESafety::None, .Patience = std::chrono::minutes(5), .Rule = Network::OperatorsOwnRule()});
				Sends.Write("POST /api/x HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\nContent-Length: 70000\r\nConnection: close\r\n\r\n");
				return Sends.ReadLine();
			};
			Answers->KnownFor = 1;
			CHECK(Has(SaidToHead(), " 413 "));
			CHECK_EQ(Answers->Asked.load(), 2);
			Answers->KnownFor = 2; // as whoever has a pass of the database manager's: known each time, and no person's number
			Answers->Asked = 0;
			CHECK_EQ(Server::Request("127.0.0.1", Server.Port(), "POST", "/api/x", "{}" + std::string(70'000, ' '), {}).Status, 200);
			CHECK_EQ(Server::ReadingTurns().Held(), 0);
			Server.Stop();
		});

		Run("turns: no more large bodies of one person wait than are read, and the rest are told at once", []
		{
			constexpr int64_t Somebody = 77;
			const FSharePatience Patient(Unhurried);
			std::vector<std::shared_ptr<void>> Held;
			for (int Index = 0; Index < Server::MostReadOfOne; ++Index)
			{
				Held.push_back(Server::TakeTurn(Server::ReadingTurns(), Somebody));
				CHECK(Held.back() != nullptr);
			}
			std::atomic<int> Came{0};
			std::vector<std::thread> Crowd;
			Crowd.reserve(Server::MostReadOfOne);
			for (int Index = 0; Index < Server::MostReadOfOne; ++Index)
			{
				Crowd.emplace_back([&]
				{ Came += Server::TakeTurn(Server::ReadingTurns(), Somebody) != nullptr; });
			}
			CHECK(Becomes([]
			{ return Server::ReadingTurns().Waiting() == Server::MostReadOfOne; }));
			CHECK(Server::TakeTurn(Server::ReadingTurns(), Somebody) == nullptr);
			Held.clear();
			for (std::thread& One : Crowd)
			{
				One.join();
			}
			CHECK_EQ(Came.load(), Server::MostReadOfOne);
			CHECK_EQ(Server::ReadingTurns().Held(), 0);
		});

		Run("turns: a large body goes on for as long as enough of it arrives in each minute, however long that takes", []
		{
			using FPace = Server::FBodyPace;
			const FPace::FClock::time_point Start{};
			const auto Second = std::chrono::seconds(1);
			FPace Slow(Start); // two kilobytes a second, for ten hours
			bool bGoesOn = true;
			for (int At = 1; At <= 36'000; ++At)
			{
				bGoesOn = bGoesOn && Slow.MayGoOn(2048, Start + At * Second);
			}
			CHECK(bGoesOn);
			FPace Least(Start);
			CHECK(Least.MayGoOn(FPace::LeastBytes - 1, Start + 59 * Second) && Least.MayGoOn(1, Start + 60 * Second));
			CHECK(Least.MayGoOn(0, Start + 119 * Second) && !Least.MayGoOn(FPace::LeastBytes - 1, Start + 120 * Second)); // what came before does not count again
			FPace Drip(Start);
			CHECK(Drip.MayGoOn(1, Start + 59 * Second) && !Drip.MayGoOn(1, Start + 60 * Second));
		});

		Run("turns: a large body that arrives too slowly is answered 408, and nothing is done", []
		{
			const FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			std::string ErrorText;
			Server::FServer Server;
			CHECK(Server.Start("127.0.0.1", 0, ErrorText));
			const std::string Body = FJsonDoc{{"values", {{"name", "Too slow by far"}}}}.dump() + std::string(70'000, ' ');
			const auto Send = [&]
			{ return Server::Request("127.0.0.1", Server.Port(), "POST", "/api/models/res.partner/create", Body, Sal); };
			Server::SetLargeBodyStretch(std::chrono::milliseconds(0)); // each piece is a minute late, however busy the computer is
			const Server::FReply Late = Send();
			Server::SetLargeBodyStretch(Server::FBodyPace::Stretch);
			CHECK(Late.Status == 408 && Has(Late.Body, "took too long to arrive"));
			const auto Made = []
			{
				int64_t Count = 0;
				AsSystem([&](FEnv& Env)
				{ Count = Base::SearchCount(Env["res.partner"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "Too slow by far"}}); });
				return Count;
			};
			CHECK_EQ(Made(), int64_t{0});
			CHECK_EQ(Send().Status, 200);
			CHECK_EQ(Made(), int64_t{1});
			CHECK(Becomes([]
			{ return Server::ReadingTurns().Held() == 0; }));
			Server.Stop();
		});

		Run("turns: a server behind a front door says whose a login is, for the door to count by", []
		{
			const FLoginWorld World;
			std::string ErrorText;
			Server::FServer Behind;
			Behind.StandBehind("the secret");
			CHECK(Behind.Start("127.0.0.1", 0, ErrorText));
			const auto Whose = [&](Server::FHeaders Who)
			{
				Who.emplace_back(Server::Behind::Secret, "the secret");
				Who.emplace_back(Server::Behind::AsksWhether, "1");
				const Server::FReply Said = Server::Request("127.0.0.1", Behind.Port(), "GET", "/api/session", "", Who);
				return std::to_string(Said.Status) + " " + Said.Header(Server::Behind::Sender);
			};
			CHECK_EQ(Whose(LogIn("sal", SalPw)), "204 " + std::to_string(World.Sal));
			CHECK_EQ(Whose(LogIn("sal", SalPw)), "204 " + std::to_string(World.Sal));
			CHECK_EQ(Whose({}), std::string("401 0"));
			Behind.Stop();
		});
	}

	void ServerConnectionTurnTestsEach()
	{
		ConnectionTurnTests();
		ShareTests();
		SessionShareTests();
		LargeBodyTests();
	}
} // namespace

extern const FArea ServerConnectionTurnTests;
constinit const FArea ServerConnectionTurnTests("turns", {}, ServerConnectionTurnTestsEach);
