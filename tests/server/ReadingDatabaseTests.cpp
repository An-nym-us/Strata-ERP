// Databases that are only read from, beside the one that takes all writing (db_read_hosts): which requests are asked there, and
// that each is answered as the main one would, whatever goes wrong there. Most of these tests need no second database: the tests'
// own PostgreSQL is asked once more, by connections of their own that refuse every change.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "access/Access.h"
#include "access/AccessPlan.h"
#include "basics/Crypto.h"
#include "basics/Secrets.h"
#include "basics/WorkMeasure.h"
#include "live/ChangeLog.h"
#include "live/Presence.h"
#include "mounting/Runtime.h"
#include "records/Connections.h"
#include "records/Environment.h"
#include "server/ServerActions.h"
#include "server/ServerLive.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"
#include "server/Session.h"
#include "storage/PostgresConnection.h"
#include "storage/PostgresQuery.h"
#include "storage/PostgresReach.h"
#include "storage/Store.h"
#include "worlds/LoginWorld.h"
#include "worlds/MadeAgent.h"
#include "worlds/OfTest.h"
#include "worlds/PretendMail.h"
#include "worlds/TestDatabase.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	constinit TOfTest<std::function<void(const FEnv&)>> GWhileWorkedOut; // what the test does while "told" of a note is worked out
} // namespace

// A note with a value worked out on every read, which an app may do anything in.
struct FReadNote : TModel<FReadNote>
{
	STRATA_MODEL_CLASS(FReadNote)
	static constexpr auto _name = "tread.note";
	static constexpr auto _description = "Note";
	FChar Name = Char("name");
	FInteger Sequence = Integer("sequence");
	FInteger Size = Integer("size");
	FInteger Told = Integer("told").Compute("_compute_told").Depends({"size"});

	STRATA_METHOD("_compute_told", ComputeTold)
	void ComputeTold_Implementation()
	{
		for (const FRecordset& One : *this)
		{
			One.Set("told", One.Get("size").AsInt() * 2);
		}
		if (*GWhileWorkedOut)
		{
			(*GWhileWorkedOut)(Env());
		}
	}

	// A button that keeps what it did by itself, and then fails.
	STRATA_METHOD("keep_and_fail", KeepAndFail)
	[[noreturn]] void KeepAndFail_Implementation()
	{
		Set("name", "Kept");
		Env().Commit();
		throw FError("after it");
	}
};

STRATA_STATIC_APP(AppTread, "tread", "1.0", "")
{
	App.Register<FReadNote>();
	App.Model("tread.visit").Field("name", Char());
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\n"
	                                         "note_user,note,model_tread_note,base.group_user,1,1,1,1\n"
	                                         "visit_user,visit,model_tread_visit,base.group_user,1,1,1,1\n");
}

namespace
{
	constexpr int Unhurried = 36'000'000; // ten hours, in milliseconds: nothing in a test waits for that to pass

	Core::FConnections& MainOnes()
	{
		return Core::TheRuntime().OwningDatabase().Connections;
	}

	// The database the test started is read from as well, by connections of their own, for as long as this is there.
	struct FReadFrom
	{
		std::string Connecting{}, Schema{};
		std::string More{}; // libpq's settings that count before the tests' own; read each time one connects
		int64_t Before = Server::TimesDoneOnMain();

		// The clock by which what was saved a moment ago may be missing there stands still: only Later() moves it on. In memory the
		// store itself is read from, which tells what is asked where and nothing else.
		explicit FReadFrom(std::string InMore = "") noexcept(false)
			: More(std::move(InMore))
		{
			CHECK(!OnPostgres() || Core::ParsePostgres(Program().Opened, Connecting, Schema));
			StandsAt = (std::chrono::steady_clock::now() + MovedOn.load()).time_since_epoch();
			Live::SetClock([]() noexcept
			{ return Live::FMoment(StandsAt.load()); });
			MainOnes().ReadFrom([this]
			{ return OnPostgres() ? Core::MakePostgresReader(Connecting + More, Schema) : MainOnes().Schema().Connect(); });
			Later();
		}
		~FReadFrom()
		{
			TakeDown("reading from the main one alone", []
			{
				MainOnes().ReadFrom(Throwing<std::unique_ptr<Core::IStore>>(FError("the test is over")));
				Core::GReadersRestMs = 10'000;
				Live::SetClock(nullptr);
			});
		}
		// So much time passes; without a number, so much that nothing saved before may be missing any more.
		static void Later(std::chrono::seconds Passed = Live::MayBeMissing + std::chrono::seconds(1)) noexcept
		{
			MovedOn = MovedOn.load() + Passed;
			StandsAt = StandsAt.load() + Passed;
		}
		FReadFrom(const FReadFrom&) = delete;
		FReadFrom& operator=(const FReadFrom&) = delete;
		FReadFrom(FReadFrom&&) = delete;
		FReadFrom& operator=(FReadFrom&&) = delete;

		static Core::FConnections& Readers()
		{
			return MainOnes().For(true);
		}
		// How many connections to read from were taken since the last time, one for each request that went there.
		static size_t Taken()
		{
			return Readers().TakeTimesSince().size();
		}
		// How many requests were done once more on the main one since the last time.
		[[nodiscard]] int64_t DoneAgain() noexcept
		{
			const int64_t Now = Server::TimesDoneOnMain();
			return Now - std::exchange(Before, Now);
		}
		// What they are called in pg_stat_activity, where a name has 63 bytes at the most.
		[[nodiscard]] std::string Name() const
		{
			return ("strata-read:" + Schema).substr(0, 63);
		}
		// Ends them on the server, as a computer that goes away does.
		void Drop() const
		{
			Core::FPostgresConnection Connection(Program().Postgres);
			Connection.RunStatement("SELECT pg_catalog.pg_terminate_backend(pid) FROM pg_catalog.pg_stat_activity WHERE application_name = " + Connection.QuotedText(Name()), "ending connections");
		}

	private:
		using FPassed = std::chrono::steady_clock::duration;
		static inline std::atomic<FPassed> MovedOn{FPassed::zero()}; // by all tests so far: the clock never goes back
		static inline std::atomic<FPassed> StandsAt{FPassed::zero()};
	};

	bool HasNoPostgres()
	{
		if (!OnPostgres())
		{
			Skip("in memory there is no other database to read from");
		}
		return !OnPostgres();
	}

	// Another database of the same server that is a copy of the test's own as it was when it was made: one that PostgreSQL keeps the
	// same and that has not heard of what was saved since.
	struct FCopiedDatabase
	{
		const std::string Name = NameOnServer("copy");

		FCopiedDatabase() = default;
		~FCopiedDatabase()
		{
			TakeDown("removing a copied database", [this]
			{ RemoveTestDatabase(Name); });
		}
		FCopiedDatabase(const FCopiedDatabase&) = delete;
		FCopiedDatabase& operator=(const FCopiedDatabase&) = delete;
		FCopiedDatabase(FCopiedDatabase&&) = delete;
		FCopiedDatabase& operator=(FCopiedDatabase&&) = delete;

		// Makes it the same as the test's own again.
		void CatchUp() const
		{
			Core::FPostgresConnection Inside(Program().Postgres);
			const std::string Own = PQgetvalue(Inside.RunPrepared("SELECT current_database()", Core::FParams(), "asking for a name").get(), 0, 0);
			Core::FPostgresConnection Server(Program().Postgres + " dbname=postgres");
			Server.RunStatement("DROP DATABASE IF EXISTS " + Server.QuotedName(Name) + " WITH (FORCE)", "removing a copy");
			CHECK(Becomes([&]
			{
				Server.RunStatement("SELECT pg_catalog.pg_terminate_backend(pid) FROM pg_catalog.pg_stat_activity WHERE datname = " + Server.QuotedText(Own), "ending connections");
				return Server.RunStatementUnless("CREATE DATABASE " + Server.QuotedName(Name) + " TEMPLATE " + Server.QuotedName(Own), "55006", "copying a database");
			}));
		}
	};

	// One of the settings the tests reach their PostgreSQL with.
	std::string PartOfPostgres(const std::string& Name, const std::string& Otherwise)
	{
		const std::string Text = " " + Program().Postgres + " ";
		const size_t At = Text.find(" " + Name + "=");
		const size_t From = At + Name.size() + 2;
		return At == std::string::npos ? Otherwise : Text.substr(From, Text.find(' ', From) - From);
	}
	// Two addresses to read from: a port of this computer, and the tests' PostgreSQL.
	std::string OrElse(int Port)
	{
		return " host=127.0.0.1," + PartOfPostgres("host", "localhost") + " port=" + std::to_string(Port) + "," + PartOfPostgres("port", "5432");
	}
	std::string Only(int Port)
	{
		return " host=127.0.0.1 port=" + std::to_string(Port);
	}

	// A salesperson, the administrator, and three notes of sizes 1, 2 and 3.
	struct FNoteWorld
	{
		const FLoginWorld World{true, {"sale", "tread"}};
		const Server::FHeaders Admin = LogIn("admin", AdminPw);
		std::vector<st_id> Notes{};

		FNoteWorld() noexcept(false)
		{
			AsSystem([this](FEnv& Env)
			{
				for (const int Size : {1, 2, 3})
				{
					Notes.push_back(Base::Create(Env["tread.note"], Env.Vals({{"name", "Note"}, {"size", Size}})).Id());
				}
				Env.Commit();
			});
		}
		FNoteWorld(const FNoteWorld&) = delete;
		FNoteWorld& operator=(const FNoteWorld&) = delete;
		FNoteWorld(FNoteWorld&&) = delete;
		FNoteWorld& operator=(FNoteWorld&&) = delete;
		~FNoteWorld() = default;
		// What "told" of the second note is answered as: 4 when all is well.
		[[nodiscard]] FJsonDoc Told() const
		{
			const FRemote Got = On(Admin, "tread.note", "read", {{"ids", {Notes.at(1)}}, {"fields", {"told"}}});
			return Got.Status == 200 ? Got.Body.at("records").at(0).at("told") : Got.Body;
		}
		[[nodiscard]] Core::Auth::FWho AsSal() const
		{
			return Server::Session::Identify(LogIn("sal", SalPw), false);
		}
	};
	int64_t Visits()
	{
		int64_t Count = 0;
		AsSystem([&](FEnv& Env)
		{ Count = Base::SearchCount(Env["tread.visit"], FDomain()); });
		return Count;
	}
	void MakeVisit(const FEnv& Env)
	{
		Base::Create(Env["tread.visit"], Env.Vals({{"name", "Seen"}}));
	}

	// Each action there is, with what a request for it says; the eight that are asked where is only read stand first.
	struct FAsked
	{
		const char* Action;
		FJsonDoc Body;
		bool bReads;
	};
	std::vector<FAsked> EveryAction(const FNoteWorld& World)
	{
		const FJsonDoc None = FJsonDoc::object();
		const st_id Id = World.Notes.at(0);
		const FJsonDoc Ids{{"ids", {Id}}};
		const FJsonDoc Values{{"values", {{"name", "New"}}}};
		return {{"count", None, true},
		        {"exists", Ids, true},
		        {"linked_counts", {{"id", Id}, {"links", FJsonDoc::array()}}, true},
		        {"name_search", {{"name", "Note"}}, true},
		        {"read", {{"ids", {Id}}, {"fields", {"name", "told"}}}, true},
		        {"read_group", {{"groupby", {"name"}}, {"aggregates", {"size:sum"}}}, true},
		        {"search", None, true},
		        {"search_read", {{"fields", {"name", "told"}}}, true},
		        // A browser keeps what they answer, under a mark the main one gave it.
		        {"fields_get", None, false},
		        {"get_views", {{"views", FJsonDoc::array({FJsonDoc::array({false, "list"}), FJsonDoc::array({false, "form"})})}}, false},
		        {"check_save", Values, false},
		        {"copy", Ids, false},
		        {"create", Values, false},
		        {"default_get", None, false},
		        {"export", {{"ids", {Id}}, {"fields", {"name"}}}, false},
		        {"import", {{"fields", {"name"}}, {"rows", FJsonDoc::array({FJsonDoc::array({"Brought"})})}}, false},
		        {"new_id", None, false},
		        {"onchange", {{"values", {{"name", "New"}}}, {"field", "name"}}, false},
		        {"print", Ids, false},
		        {"resequence", Ids, false},
		        {"run_action", {{"action", 1}, {"ids", {Id}}}, false},
		        {"write", {{"ids", {Id}}, {"values", {{"name", "Other"}}}}, false},
		        {"unlink", Ids, false}};
	}

	FJsonDoc Call(const std::string& Method, const FJsonDoc& Params)
	{
		return {{"jsonrpc", "2.0"}, {"id", 1}, {"method", Method}, {"params", Params}};
	}

	// Which requests go where.
	void WhereTests()
	{
		Run("connections: the eight actions that only read records are asked of the database that is read from, and no other, by a path and by JSON-RPC", []
		{
			if (HasNoPostgres())
			{
				return;
			}
			const FNoteWorld World;
			FReadFrom Reading;
			CHECK_EQ(EveryAction(World).size(), Server::BuiltIn().size());
			for (const FAsked& One : EveryAction(World))
			{
				const size_t Expected = One.bReads ? 1 : 0;
				const std::string Method = std::string("tread.note.") + One.Action;
				CHECK(!One.bReads || On(World.Admin, "tread.note", One.Action, One.Body).Status == 200);
				CHECK(One.bReads || On(World.Admin, "tread.note", One.Action, One.Body).Status < 500);
				CHECK_EQ(std::string(One.Action) + " " + std::to_string(Reading.Taken()), std::string(One.Action) + " " + std::to_string(Expected));
				const FJsonDoc Answer = AskAs(World.Admin, "POST", "/api/rpc", Call(Method, One.Body)).Body;
				CHECK(!One.bReads || Answer.contains("result"));
				CHECK_EQ(Method + " " + std::to_string(Reading.Taken()), Method + " " + std::to_string(Expected));
				AskAs(World.Admin, "POST", "/api/rpc/atomic", FJsonDoc::array({Call(Method, One.Body)}));
				CHECK_EQ(Reading.Taken(), size_t{0}); // several in one transaction: the main one's, whatever they ask
			}
			CHECK_EQ(Reading.DoneAgain(), int64_t{0});
			// Of calls that each have a transaction of their own, each counts by itself; the last comes after this person saved something.
			FReadFrom::Later();
			const FJsonDoc Batch = AskAs(World.Admin, "POST", "/api/rpc", FJsonDoc::array({Call("tread.note.search", FJsonDoc::object()), Call("tread.note.create", {{"values", {{"name", "One more"}}}}), Call("tread.note.count", FJsonDoc::object())})).Body;
			CHECK(Batch.at(0).contains("result") && Batch.at(1).contains("result") && Batch.at(2).contains("result"));
			CHECK_EQ(Reading.Taken(), size_t{1});
			CHECK_EQ(Reading.DoneAgain(), int64_t{0});
			FReadFrom::Later();
			// What is no action of a model is the main one's too, and so is a way of asking that is refused.
			CHECK_EQ(AskAs(World.Admin, "GET", "/api/models/tread.note/read").Status, 405);
			CHECK_EQ(On(World.Admin, "tread.note", "nothing").Status, 404);
			CHECK_EQ(AskAs(World.Admin, "GET", "/api/models/tread.note").Status, 200);
			CHECK_EQ(On(World.Admin, "tread.note", "call/search").Status < 500, true);
			CHECK(AskAs(World.Admin, "POST", "/api/rpc", Call("search", FJsonDoc::object())).Body.contains("error"));
			CHECK_EQ(Reading.Taken(), size_t{0});
		});

		Run("connections: a live screen's question is asked of the database that is read from the first time, and of the main one again; a method's is the main one's", []
		{
			if (HasNoPostgres())
			{
				return;
			}
			const FNoteWorld World;
			FReadFrom Reading;
			const auto Follow = [&](const std::string& Action, FJsonDoc Body)
			{
				Body["live"] = true;
				return On(World.Admin, "tread.note", Action, Body);
			};
			CHECK_EQ(Follow("count", FJsonDoc::object()).Status, 200);
			CHECK_EQ(Reading.DoneAgain(), int64_t{1}); // the first question there ever is makes the secret its notes are sealed with
			Reading.Taken();
			for (const FAsked& One : EveryAction(World))
			{
				if (!Server::CanBeLive(One.Action))
				{
					continue;
				}
				const FRemote First = Follow(One.Action, One.Body);
				CHECK(First.Status == 200 && First.Body.contains("live"));
				CHECK_EQ(Reading.Taken(), size_t{1});
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Env["tread.note"].Browse(World.Notes), Env.Vals({{"size", NextNumber() + 100}}));
					Base::Create(Env["tread.note"], Env.Vals({{"name", "Note"}}));
					Env.Commit();
				});
				const FJsonDoc Question{{"model", "tread.note"}, {"action", One.Action}, {"body", One.Body}, {"basis", First.Body.at("live")}};
				const FRemote Again = AskAs(World.Admin, "POST", "/api/live", {{"questions", FJsonDoc::array({Question})}});
				CHECK(Again.Status == 200 && Again.Body.at("answers").at(0).contains("basis"));
				CHECK_EQ(std::string(One.Action) + " again " + std::to_string(Reading.Taken()), std::string(One.Action) + " again 0"); // the main one's, which has the change
				CHECK_EQ(Reading.DoneAgain(), int64_t{0});
			}
			CHECK(Follow("call/name_get", {{"ids", {World.Notes.at(0)}}}).Status < 500);
			CHECK_EQ(Reading.Taken(), size_t{0});
		});

		Run("connections: an agent's tools are all asked of the main database, so that it reads what it saved", []
		{
			if (HasNoPostgres())
			{
				return;
			}
			const FNoteWorld World;
			const Server::FHeaders Agent = MadeAgent(LogIn("sal", SalPw), SalPw, "tread", true);
			FReadFrom Reading;
			const auto Use = [&](const char* Tool, const FJsonDoc& Given)
			{
				const FJsonDoc Out = AskAs(Agent, "POST", "/api/mcp", Call("tools/call", {{"name", Tool}, {"arguments", Given}})).Body;
				CHECK_EQ(std::string(Tool) + " " + std::to_string(Reading.Taken()), std::string(Tool) + " 0");
				return Out.at("result").at("isError") == false;
			};
			const FJsonDoc Model{{"model", "tread.note"}};
			const auto Of = [&](const FJsonDoc& More)
			{
				FJsonDoc Out = Model;
				Out.update(More);
				return Out;
			};
			CHECK(Use("search_records", Of({{"fields", {"name", "told"}}})));
			CHECK(Use("read_records", Of({{"ids", World.Notes}, {"fields", {"name", "told"}}})));
			CHECK(Use("total_records", Of({{"groupby", {"name"}}, {"aggregates", {"size:sum"}}})));
			CHECK(Use("list_models", FJsonDoc::object()));
			CHECK(Use("describe_model", Model));
			CHECK(Use("create_record", Of({{"values", {{"name", "An agent's"}}}})));
			CHECK(Use("change_records", Of({{"ids", {World.Notes.at(0)}}, {"values", {{"name", "Changed"}}}})));
			CHECK(!Use("read_records", Model)); // refused before anything is asked
			CHECK_EQ(Reading.DoneAgain(), int64_t{0});
		});

		Run("connections: without the setting there are no others: the eight actions are the main one's, which takes what they save", []
		{
			const FNoteWorld World;
			CHECK(!MainOnes().HasReaders() && &MainOnes().For(true) == &MainOnes());
			*GWhileWorkedOut = MakeVisit;
			const int64_t Before = Server::TimesDoneOnMain();
			CHECK_EQ(World.Told(), FJsonDoc(4));
			*GWhileWorkedOut = nullptr;
			CHECK_EQ(Visits(), int64_t{1});
			CHECK_EQ(Server::TimesDoneOnMain(), Before);
			if (OnPostgres())
			{
				Core::FParams Name;
				Name.Add(Core::FVal::OfStr(("strata-read:" + Program().Opened.substr(9, Program().Opened.find(']') - 9)).substr(0, 63)));
				CHECK_EQ(std::string(PQgetvalue(Core::FPostgresConnection(Program().Postgres).RunPrepared("SELECT count(*) FROM pg_catalog.pg_stat_activity WHERE application_name = $1", Name, "counting connections").get(), 0, 0)), std::string("0"));
			}
		});

		Run("connections: those to read from have a bound of their own", []
		{
			if (HasNoPostgres())
			{
				return;
			}
			const FNoteWorld World;
			const FReadFrom Reading;
			const Core::Auth::FWho Who = World.AsSal();
			Core::GMostConnections = 1;
			Core::GTurnPatienceMs = Unhurried;
			{
				const Core::FConnectionTurn Held = MainOnes().TakeTurn();
				bool bDone = false;
				const auto Work = [&](const Server::FRequest& /*ClientRequest*/)
				{ bDone = FReadFrom::Readers().TurnsHeld() == 1; };
				std::thread Another([&]
				{ Server::WorkInRequest(Who, true, Work); });
				Another.join();
				CHECK(bDone);
				CHECK_EQ(FReadFrom::Readers().TurnsHeld(), 0);
			}
			Core::GMostConnections = 64;
			Core::GTurnPatienceMs = 60000;
		});

		Run("connections: where all those to read from are taken the main one is asked after a moment, also for work that has no hurry", []
		{
			const FNoteWorld World;
			FReadFrom Reading;
			const Core::Auth::FWho Who = World.AsSal();
			Core::GMostConnections = 1;
			Core::GTurnPatienceMs = Unhurried;
			for (const bool bHurries : {true, false})
			{
				Core::FConnectionTurn Held = FReadFrom::Readers().TakeTurn();
				std::atomic<int> Done = 0;
				std::thread Another([&]
				{
					std::optional<Core::FWithoutHurry> Patient;
					if (!bHurries)
					{
						Patient.emplace();
					}
					Server::WorkInRequest(Who, true, [&Done](const Server::FRequest& /*ClientRequest*/) noexcept
					{ ++Done; });
				});
				const bool bCame = Becomes([&]() noexcept
				{ return Done > 0; });
				Held.Leave(); // or it would wait for it to the end
				Another.join();
				CHECK(bCame);
				CHECK_EQ(Done.load(), 1);
				CHECK_EQ(Reading.DoneAgain(), int64_t{1});
			}
			Core::GMostConnections = 64;
			Core::GTurnPatienceMs = 60000;
		});
	}

	// Whatever is refused there is done once more, whole, on the main one.
	void RefusedTests()
	{
		Run("connections: what an app saves while it reads is refused where is only read, and saved once on the main one", []
		{
			if (HasNoPostgres())
			{
				return;
			}
			const FNoteWorld World;
			FReadFrom Reading;
			*GWhileWorkedOut = MakeVisit;
			CHECK_EQ(World.Told(), FJsonDoc(4));
			CHECK_EQ(Reading.Taken(), size_t{1});
			CHECK_EQ(Reading.DoneAgain(), int64_t{1});
			CHECK_EQ(Visits(), int64_t{1});
			FReadFrom::Later(); // whoever saved something is not asked there at first
			// An app that goes on as if it had not been refused is not believed.
			*GWhileWorkedOut = [](const FEnv& Env)
			{
				try
				{
					Env.Atomic([&]
					{ MakeVisit(Env); });
				}
				catch (const FError&)
				{
					CHECK(true); // as methods of apps do
				}
			};
			CHECK_EQ(World.Told(), FJsonDoc(4));
			CHECK_EQ(Reading.DoneAgain(), int64_t{1});
			CHECK_EQ(Visits(), int64_t{2});
			// Nor is one that saves by itself, or takes back what was refused and goes on.
			const Core::Auth::FWho Who = World.AsSal();
			for (const bool bTakesBack : {false, true})
			{
				Server::WorkInRequest(Who, true, [bTakesBack](Server::FRequest& ClientRequest)
				{
					const FEnv Env(ClientRequest.Env()->Raw());
					try
					{
						MakeVisit(Env);
						Env.Commit();
					}
					catch (const FError&)
					{
						if (bTakesBack)
						{
							Env.Rollback();
						}
					}
					ClientRequest.KeepChanges();
				});
				CHECK_EQ(Reading.DoneAgain(), int64_t{1});
				FReadFrom::Later();
			}
			CHECK_EQ(Visits(), int64_t{4});
			// One that only reads may save as often as it likes.
			Server::WorkInRequest(Who, true, [](Server::FRequest& ClientRequest)
			{
				const FEnv Env(ClientRequest.Env()->Raw());
				CHECK_EQ(Base::SearchCount(Env["tread.visit"], FDomain()), int64_t{4});
				Env.Commit();
				Env.Commit();
				CHECK_EQ(Base::SearchCount(Env["tread.visit"], FDomain()), int64_t{4});
				ClientRequest.KeepChanges();
			});
			CHECK_EQ(Reading.DoneAgain(), int64_t{0});
			// A name kept there would be kept from nobody.
			*GWhileWorkedOut = [](const FEnv& Env)
			{ Env.LockKey("a name of the test's"); };
			CHECK_EQ(World.Told(), FJsonDoc(4));
			CHECK_EQ(Reading.DoneAgain(), int64_t{1});
			*GWhileWorkedOut = nullptr;
			CHECK_EQ(World.Told(), FJsonDoc(4));
			CHECK_EQ(Reading.DoneAgain(), int64_t{0});
		});

		Run("connections: a store that only reads refuses names, counters and every change, and what was refused cannot be kept", []
		{
			if (HasNoPostgres())
			{
				return;
			}
			const FNoteWorld World;
			std::string Connecting;
			std::string Schema;
			CHECK(Core::ParsePostgres(Program().Opened, Connecting, Schema));
			const std::unique_ptr<Core::IStore> Store = Core::MakePostgresReader(Connecting, Schema);
			const auto IsRefused = [&](Core::IStore& On, const std::string& Why, const std::function<void(Core::IStore&)>& Work)
			{
				On.Begin();
				CHECK_ERROR(Why, Work(On));
				CHECK_ERROR("the changes were not saved", On.Commit());
				CHECK(On.Reusable());
			};
			const Core::FCounter Counter{.Table = "tread_note", .Column = "sequence", .Id = World.Notes.at(0)};
			const std::unique_ptr<Core::IStore> Further = Store->Connect();
			for (Core::IStore* const Pointed : {Store.get(), Further.get()})
			{
				Core::IStore& One = RequirePointed(Pointed);
				const std::string OnlyMain = "only the main database can carry out";
				IsRefused(One, OnlyMain, [](Core::IStore& On)
				{ On.LockKey("a name"); });
				IsRefused(One, OnlyMain, [](Core::IStore& On)
				{ static_cast<void>(On.TakeKeyIfFree("a name")); });
				IsRefused(One, OnlyMain, [&](Core::IStore& On)
				{ static_cast<void>(On.CounterTaken(Counter)); });
				IsRefused(One, OnlyMain, [](Core::IStore& On)
				{ static_cast<void>(On.KeptSecret("a secret nobody asked for yet")); });
				IsRefused(One, OnlyMain, [&](Core::IStore& On)
				{ static_cast<void>(On.TakeFromCounter(Counter)); });
				IsRefused(One, "could not carry out", [&](Core::IStore& On)
				{ On.Update("tread_note", {World.Notes.at(0)}, {{"name", Core::FVal::OfStr("Other")}}); });
				One.Begin();
				One.Commit();
			}
		});

		Run("connections: whoever may not is refused the same way, whichever database was asked", []
		{
			if (HasNoPostgres())
			{
				return;
			}
			const FNoteWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const auto Refusals = [&]
			{
				FStrings Out;
				const auto Refuse = [&Out](const Server::FHeaders& Who, const char* Model, const char* Action, const FJsonDoc& Body)
				{
					const FRemote Got = On(Who, Model, Action, Body);
					CHECK(Got.Status >= 400 && Got.Status < 500);
					Out.push_back(std::to_string(Got.Status) + " " + Got.Body.dump());
				};
				Refuse(Sal, "sale.order", "read", {{"ids", {World.World.Other}}});
				Refuse(Sal, "sale.order", "read", {{"ids", {World.World.Own}}, {"fields", {"nothing_of_the_kind"}}});
				Refuse(Nia, "sale.order", "search", FJsonDoc::object());
				Refuse(Sal, "ir.rule", "search_read", FJsonDoc::object());
				Refuse(Sal, "no.such.model", "count", FJsonDoc::object());
				return Out;
			};
			const FStrings Before = Refusals();
			FReadFrom Reading;
			CHECK_EQ(Refusals(), Before);
			CHECK_EQ(Reading.DoneAgain(), static_cast<int64_t>(Before.size()));
		});

		Run("connections: work is done once more from its beginning, and what it had counted of an answer is taken back", []
		{
			if (HasNoPostgres())
			{
				return;
			}
			const FNoteWorld World;
			const Core::Auth::FWho Who = World.AsSal();
			FReadFrom Reading;
			const Core::FWorkMeasure Measure;
			Core::FWorkMeasure::CountAnswer(7);
			std::vector<size_t> Counted;
			std::vector<bool> bReader;
			Server::WorkInRequest(Who, true, [&](Server::FRequest& ClientRequest)
			{
				Counted.push_back(Core::FWorkMeasure::Answer());
				bReader.push_back(FReadFrom::Readers().TurnsHeld() == 1);
				Core::FWorkMeasure::CountAnswer(100);
				if (Counted.size() == 1)
				{
					throw std::runtime_error("no error of Strata's");
				}
				ClientRequest.KeepChanges();
			});
			CHECK(Counted == std::vector<size_t>({7, 7}));
			CHECK_EQ(Core::FWorkMeasure::Answer(), size_t{107});
			CHECK(bReader == std::vector<bool>({true, false}));
			CHECK_EQ(Reading.DoneAgain(), int64_t{1});
			CHECK_EQ(MainOnes().TurnsHeld() + FReadFrom::Readers().TurnsHeld(), 0);
			// What the main one refuses too is refused.
			CHECK_ERROR("always", Server::WorkInRequest(Who, true, Throwing(FError("always"))));
			CHECK_EQ(Reading.DoneAgain(), int64_t{1});
		});
	}

	// Work the server itself stopped is not begun again.
	void StoppedTests()
	{
		Run("connections: work the server stopped is not done again", []
		{
			if (HasNoPostgres())
			{
				return;
			}
			const FNoteWorld World;
			const Core::Auth::FWho Who = World.AsSal();
			FReadFrom Reading;
			int Times = 0;
			const auto Refuse = [&](const auto& Error)
			{
				Server::WorkInRequest(Who, true, [&](Server::FRequest&)
				{
					++Times;
					throw Error;
				});
			};
			CHECK_THROWS(Server::FProblem, "nobody waits for it", Refuse(Server::FProblem(503, "nobody waits for it", "busy")));
			CHECK_EQ(Times, 1);
			const std::string TookTooLong(Core::RefusalWords("57014"));
			CHECK_ERROR(TookTooLong, Refuse(FError(TookTooLong)));
			CHECK_EQ(Times, 2);
			CHECK_EQ(Reading.DoneAgain(), int64_t{0});
			CHECK_THROWS(Server::FProblem, "a wish", Refuse(Server::FProblem(400, "a wish", "wrong")));
			CHECK_EQ(Times, 4);
			CHECK_EQ(Reading.DoneAgain(), int64_t{1});
			{ // the whole request's time is up, and the app lost the error that said so
				const Core::FWorkMeasure Measure(std::chrono::seconds(2));
				const auto Work = [](const Server::FRequest& /*ClientRequest*/)
				{
					try
					{
						while (true)
						{
							Core::FWorkMeasure::CheckTime();
							std::this_thread::sleep_for(std::chrono::milliseconds(5));
						}
					}
					catch (const FError&)
					{
						throw FError("something else");
					}
				};
				CHECK_ERROR("limit_time_request", Server::WorkInRequest(Who, true, Work));
			}
			CHECK_EQ(Reading.DoneAgain(), int64_t{0});
		});

		Run("connections: a statement that took all the time a request has is not asked again of the main one", []
		{
			if (HasNoPostgres())
			{
				return;
			}
			const FNoteWorld World;
			FReadFrom Reading;
			CHECK_EQ(World.Told(), FJsonDoc(4));
			// Whoever reads the visits sleeps for ten minutes.
			RunByHand(Program().Opened, "ALTER TABLE tread_visit RENAME TO put_away; CREATE VIEW tread_visit AS SELECT p.* FROM put_away p WHERE (SELECT true FROM pg_catalog.pg_sleep(600))");
			Server::GRequestSeconds = 1;
			const FRemote Stopped = On(World.Admin, "tread.visit", "search");
			Server::GRequestSeconds = 3600;
			RunByHand(Program().Opened, "DROP VIEW tread_visit; ALTER TABLE put_away RENAME TO tread_visit");
			CHECK(Stopped.Status >= 400 && Has(Stopped.Body.dump(), Core::RefusalWords("57014")));
			CHECK_EQ(Reading.DoneAgain(), int64_t{0});
			CHECK_EQ(World.Told(), FJsonDoc(4));
			CHECK_EQ(Reading.DoneAgain(), int64_t{0});
		});

		Run("connections: a table that is kept from everybody where is only read, as while a change of it arrives there, is asked of the main one", []
		{
			if (HasNoPostgres())
			{
				return;
			}
			const FOwnDatabase Own;
			const FNoteWorld World;
			const FCopiedDatabase Copy;
			Copy.CatchUp();
			FReadFrom Reading(" dbname=" + Copy.Name);
			CHECK_EQ(World.Told(), FJsonDoc(4));
			CHECK_EQ(Reading.DoneAgain(), int64_t{0});
			Core::FPostgresConnection Holds(Reading.Connecting + Reading.More, Reading.Schema, false);
			Holds.Begin();
			Holds.RunStatement("LOCK TABLE tread_note IN ACCESS EXCLUSIVE MODE", "keeping a table");
			Server::GRequestSeconds = 60; // all of it is not waited for
			CHECK_EQ(World.Told(), FJsonDoc(4));
			Server::GRequestSeconds = 3600;
			CHECK_EQ(Reading.DoneAgain(), int64_t{1});
			Holds.RunStatement("ROLLBACK", "letting go of a table");
			CHECK_EQ(World.Told(), FJsonDoc(4));
			CHECK_EQ(Reading.DoneAgain(), int64_t{0});
			// The one that every transaction reads, and every new connection too: that it says nothing for so long helps nobody here.
			Holds.Begin();
			Holds.RunStatement("LOCK TABLE strata_change IN ACCESS EXCLUSIVE MODE", "keeping a table");
			Core::GiveUpReadingAfter(100'000);
			Core::GWholeRequestSeconds = 60; // the main one is not asked any more after it
			CHECK_EQ(World.Told(), FJsonDoc(4));
			Core::GWholeRequestSeconds = 0;
			Core::GiveUpReadingAfter(30'000);
			CHECK_EQ(Reading.DoneAgain(), int64_t{1});
			Holds.RunStatement("ROLLBACK", "letting go of a table");
		});
	}

	// A PostgreSQL that lets everybody in and answers whatever it is asked with nothing found, until it is to say nothing more, as one
	// does that hangs on a computer that lives.
	class FPretendPostgres
	{
	public:
		enum class ESays : uint8_t
		{
			All,
			OneRow, // the first row of its next answer, and nothing after it
			Nothing // nor anything to whoever comes in from now on, but that they are in
		};
		std::atomic<ESays> Says = ESays::All;
		std::atomic<int64_t> Classes = 1;  // which classes it says it is worked with (strata_classes): all it ever finds
		std::atomic<bool> bPauses = false; // in the middle of each answer
		std::atomic<bool> bInVain = false; // somebody still waited a minute after it had said its last

		FPretendPostgres() noexcept(false)
		{
			Listener = std::make_unique<Pretend::FListener>(false, [this](Pretend::FTalk& Talk)
			{ Serve(Talk); }, "127.0.0.1", std::nullopt, true);
		}
		FPretendPostgres(const FPretendPostgres&) = delete;
		FPretendPostgres& operator=(const FPretendPostgres&) = delete;
		FPretendPostgres(FPretendPostgres&&) = delete;
		FPretendPostgres& operator=(FPretendPostgres&&) = delete;
		~FPretendPostgres()
		{
			Core::GiveUpReadingAfter(30'000); // as it is without a test
		}
		[[nodiscard]] std::string Settings() const
		{
			return "host=127.0.0.1 port=" + std::to_string(Listener->Port) + " user=strata dbname=strata sslmode=disable gssencmode=disable";
		}
		// Whether it fell silent to this many; waited for, as whoever asks may give up before it has read the question.
		[[nodiscard]] bool FellSilentTo(int Many) const
		{
			return Becomes([this, Many]() noexcept
			{ return SilentTo == Many; });
		}
		// Whether it was told this many times that nobody waits any more.
		[[nodiscard]] bool WasStopped(int Times) const
		{
			return Becomes([this, Times]() noexcept
			{ return Stopped == Times; });
		}
		// A store that reads from it. On a busy computer it may not let somebody in within the two seconds there are for that: then
		// once more.
		[[nodiscard]] std::unique_ptr<Core::IStore> Reader() const
		{
			for (int Tries = 0;; ++Tries)
			{
				try
				{
					return Core::MakePostgresReader(Settings(), "");
				}
				catch (const Core::FNoConnection&)
				{
					if (Tries == 100)
					{
						throw;
					}
				}
			}
		}

	private:
		// Numbers go in four bytes, the highest first, or in two.
		static std::string Four(size_t Number)
		{
			std::string Out;
			for (const unsigned Shift : {24U, 16U, 8U, 0U})
			{
				Out += NumberCutTo<char>((Number >> Shift) & 0xFFU);
			}
			return Out;
		}
		static std::string Two(size_t Number)
		{
			return Four(Number).substr(2);
		}
		static std::string Message(char Kind, const std::string& Body)
		{
			return Kind + Four(Body.size() + 4) + Body;
		}
		// What follows a number that says how long it is, itself included.
		static std::string Counted(Pretend::FTalk& Talk)
		{
			size_t Size = 0;
			for (const char Byte : Talk.ReadBytes(4))
			{
				Size = (Size * 256) + NumberCutTo<uint8_t>(Byte);
			}
			return Size > 4 ? Talk.ReadBytes(Size - 4) : std::string();
		}
		void Serve(Pretend::FTalk& Talk)
		{
			const std::string Column = "a" + std::string(1, '\0') + Four(0) + Two(0) + Four(25) + Two(0xFFFF) + Four(0xFFFF'FFFF) + Two(0); // a text
			const std::string Columns = Message('T', Two(1) + Column);
			std::map<std::string, std::string> Prepared; // by the name of each, what it asks
			std::string Asks;                            // what was prepared or bound last
			const std::string Row = Message('D', Two(1) + Four(1) + "x");
			const std::string Done = Message('C', std::string("SELECT 0") + '\0');
			bool bWithin = false;                          // a transaction is open
			if (Counted(Talk).starts_with(Four(80877102))) // the number that says: stop what that connection is at
			{
				++Stopped;
				return;
			}
			Talk.Write(Message('R', Four(0)) + Message('K', Four(1) + Four(2)) + Message('Z', "I")); // with what it is stopped by
			std::string Answer;
			for (std::string Kind = Talk.ReadBytes(1); Kind.size() == 1 && Kind != "X"; Kind = Talk.ReadBytes(1))
			{
				const std::string Asked = Counted(Talk);
				if (Kind == "P")
				{
					const size_t NameEnds = Asked.find('\0');
					Asks = Asked.substr(NameEnds + 1);
					Prepared[Asked.substr(0, NameEnds)] = Asks;
				}
				else if (Kind == "B")
				{
					const size_t PortalEnds = Asked.find('\0');
					Asks = Prepared[Asked.substr(PortalEnds + 1, Asked.find('\0', PortalEnds + 1) - PortalEnds - 1)];
				}
				if (const std::string& Runs = Kind == "E" ? Asks : Asked; Kind == "Q" || Kind == "E")
				{
					bWithin = Runs.starts_with("BEGIN") || (bWithin && !Runs.starts_with("ROLLBACK") && !Runs.starts_with("COMMIT"));
				}
				const bool bBegins = Asks.starts_with("SELECT (SELECT number FROM strata_classes)"); // and nothing was changed
				const std::string Number = std::to_string(Classes);
				const std::string Begun = Message('D', Two(2) + Four(Number.size()) + Number + Four(0xFFFF'FFFF)) + Done;
				const bool bCounts = Asks.starts_with("SELECT string_agg("); // one row whatever there is, as every such question has
				const std::string None = Message('D', Two(1) + Four(0xFFFF'FFFF)) + Done;
				const std::string Found = bBegins ? Begun : bCounts ? None
				                                                    : (Says == ESays::OneRow ? Row : Done);
				const std::map<std::string, std::string> Parts{{"Q", Columns + Done}, {"P", Message('1', "")}, {"B", Message('2', "")}, {"D", bBegins ? Message('T', Two(2) + Column + Column) : Columns}, {"E", Found}};
				const auto Part = Parts.find(Kind);
				Answer += Part == Parts.end() ? "" : Part->second;
				if (Kind != "Q" && Kind != "S") // more belongs to it
				{
					continue;
				}
				if (Says == ESays::Nothing || (Says == ESays::OneRow && Answer.ends_with(Row)))
				{
					if (Says == ESays::OneRow)
					{
						Talk.Write(Answer);
					}
					++SilentTo;
					bInVain = bInVain || !Talk.Wait(60'000);
					return;
				}
				Answer += Message('Z', bWithin ? "T" : "I");
				if (bPauses)
				{
					Talk.Write(Answer.substr(0, 3));
					std::this_thread::sleep_for(std::chrono::milliseconds(120)); // longer than it is waited at a time
					Answer.erase(0, 3);
				}
				Talk.Write(Answer);
				Answer.clear();
			}
		}
		std::atomic<int> SilentTo = 0;
		std::atomic<int> Stopped = 0;
		std::unique_ptr<Pretend::FListener> Listener; // the last, so that it stops first
	};

	// One that answers no more, without going away.
	void SilentTests()
	{
		Run("connections: a store that only reads waits for an answer that comes late, gives up one that does not come, and is asked nothing more", []
		{
			FPretendPostgres Hanging;
			Core::GiveUpReadingAfter(Unhurried);
			Hanging.bPauses = true;
			{
				const std::unique_ptr<Core::IStore> Store = Hanging.Reader();
				Store->Begin();
				CHECK(Store->Alive());
				Store->Rollback();
				CHECK(Store->Reusable());
				Store->Begin();
				Hanging.Says = FPretendPostgres::ESays::Nothing;
				Core::GiveUpReadingAfter(20);
				CHECK(!Store->Alive());
				Core::GiveUpReadingAfter(Unhurried); // were anything waited for after this, it would be to the end
				Store->Rollback();
				CHECK(!Store->Reusable() && !Store->Alive());
				CHECK_ERROR("the connection to the database was lost", Store->Begin());
				CHECK(Hanging.FellSilentTo(1));
			}
			Core::GiveUpReadingAfter(20);
			CHECK_ERROR("the connection to the database was lost", static_cast<void>(Hanging.Reader())); // silent from the first question on
			CHECK(Hanging.FellSilentTo(2));
			CHECK(!Hanging.bInVain);
		});

		Run("connections: an answer that stops in the middle is given up, and what came of it is no answer", []
		{
			FPretendPostgres Hanging;
			Core::GiveUpReadingAfter(Unhurried);
			{
				Core::FPostgresConnection Reader(Hanging.Settings(), "", false, true);
				Reader.Begin();
				Hanging.Says = FPretendPostgres::ESays::OneRow;
				int Rows = 0;
				const auto Take = [&Rows](const PGresult* Piece) noexcept
				{
					Rows += PQntuples(Piece);
					Core::GiveUpReadingAfter(20);
				};
				CHECK_ERROR("the connection to the database was lost", Reader.RunInPieces("SELECT a", Core::FParams(), "reading", Take, Core::OneByOne));
				CHECK_EQ(Rows, 1);
				CHECK(!Reader.IsIdle());
			}
			CHECK(!Hanging.bInVain);
		});

		Run("connections: when the PostgreSQL to read from says nothing more the main one answers, and where a new connection is silent too they are let alone for a while", []
		{
			const FNoteWorld World;
			const Core::Auth::FWho Who = World.AsSal();
			FPretendPostgres Hanging;
			AsSystem([&Hanging](FEnv& Env)
			{ Hanging.Classes = Core::Owner(Env.Raw())->Store().ClassesNumber(); });
			FReadFrom Reading;
			MainOnes().ReadFrom([&Hanging]
			{ return Hanging.Reader(); });
			Core::GReadersRestMs = Unhurried;
			Core::GiveUpReadingAfter(Unhurried);
			int Times = 0;
			int64_t Found = 0;
			// Counts the notes; `bGoesSilent`: once its transaction is open nothing more is said where it is asked first.
			const auto Count = [&](bool bGoesSilent)
			{
				Times = 0;
				Server::WorkInRequest(Who, true, [&](const Server::FRequest& ClientRequest)
				{
					static_cast<void>(ClientRequest.Env()->Store());
					if (++Times == 1 && bGoesSilent)
					{
						Hanging.Says = FPretendPostgres::ESays::Nothing;
						Core::GiveUpReadingAfter(20);
					}
					Found = Times == 1 && !bGoesSilent ? 0 : Base::SearchCount(FEnv(ClientRequest.Env()->Raw())["tread.note"], FDomain());
				});
			};
			Count(false);
			CHECK_EQ(Reading.DoneAgain(), int64_t{0});
			CHECK_EQ(FReadFrom::Readers().WaitingNow(), size_t{1});
			Count(true);
			CHECK_EQ(Times, 2);
			CHECK_EQ(Found, int64_t{3});
			CHECK_EQ(Reading.DoneAgain(), int64_t{1});
			CHECK_EQ(FReadFrom::Readers().WaitingNow(), size_t{0}); // it is not kept
			CHECK(MainOnes().HasReaders());
			CHECK(Hanging.FellSilentTo(1));
			CHECK(Hanging.WasStopped(1)); // it does not go on working for nobody
			// One that waits for a request and is silent when it comes, and then the one opened in its place.
			Hanging.Says = FPretendPostgres::ESays::All;
			Core::GiveUpReadingAfter(Unhurried);
			Count(false);
			CHECK_EQ(FReadFrom::Readers().WaitingNow(), size_t{1});
			Hanging.Says = FPretendPostgres::ESays::Nothing;
			Core::GiveUpReadingAfter(20);
			Count(true);
			CHECK_EQ(Times, 1); // by the main one alone
			CHECK_EQ(Found, int64_t{3});
			CHECK_EQ(Reading.DoneAgain(), int64_t{1});
			CHECK(Hanging.FellSilentTo(3));
			CHECK(!MainOnes().HasReaders());
			Count(true);
			CHECK_EQ(Reading.DoneAgain(), int64_t{0}); // not tried
			CHECK(!Hanging.bInVain);
		});
	}

	// Addresses that do not answer, or stop answering.
	void AddressTests()
	{
		Run("connections: where no address to read from answers the main one does, and they are let alone for a while, then asked again", []
		{
			if (HasNoPostgres())
			{
				return;
			}
			const FNoteWorld World;
			const Pretend::FNobody Nobody;
			FReadFrom Reading(Only(Nobody.Port));
			Core::GReadersRestMs = Unhurried;
			CHECK(MainOnes().HasReaders());
			CHECK_EQ(World.Told(), FJsonDoc(4));
			CHECK_EQ(Reading.DoneAgain(), int64_t{1});
			CHECK(!MainOnes().HasReaders());
			CHECK_EQ(World.Told(), FJsonDoc(4)); // not tried
			CHECK_EQ(Reading.DoneAgain(), int64_t{0});

			FReadFrom Shorter(Only(Nobody.Port));
			Core::GReadersRestMs = 20;
			CHECK_EQ(World.Told(), FJsonDoc(4));
			CHECK_EQ(Shorter.DoneAgain(), int64_t{1});
			CHECK(Becomes([]
			{ return MainOnes().HasReaders(); }));
			Shorter.More.clear(); // it answers again
			Shorter.Taken();
			CHECK_EQ(World.Told(), FJsonDoc(4));
			CHECK_EQ(Shorter.DoneAgain(), int64_t{0});
			CHECK_EQ(Shorter.Taken(), size_t{1});
		});

		Run("connections: an address that is silent is waited for once, and not by the next request", []
		{
			if (HasNoPostgres())
			{
				return;
			}
			const FNoteWorld World;
			std::atomic<int> Came{0};
			const Pretend::FListener Silent(false, [&Came](Pretend::FTalk& Talk)
			{
				++Came;
				std::string Line;
				Talk.ReadLine(Line); // until the other end has gone
			});
			FReadFrom Reading(Only(Silent.Port));
			Core::GReadersRestMs = Unhurried;
			CHECK_EQ(World.Told(), FJsonDoc(4));
			CHECK_EQ(Reading.DoneAgain(), int64_t{1});
			const int First = Came;
			CHECK(First > 0);
			CHECK_EQ(World.Told(), FJsonDoc(4));
			CHECK_EQ(Reading.DoneAgain(), int64_t{0});
			CHECK_EQ(Came.load(), First);
			Reading.More = OrElse(Silent.Port); // of two, one answers: whichever is asked first, the request is answered there
			FReadFrom Two(OrElse(Silent.Port));
			CHECK_EQ(World.Told(), FJsonDoc(4));
			CHECK_EQ(Two.DoneAgain(), int64_t{0});
			CHECK_EQ(Two.Taken(), size_t{1});
		});

		Run("connections: of several addresses one that refuses is passed over, and one is enough", []
		{
			if (HasNoPostgres())
			{
				return;
			}
			const FNoteWorld World;
			const Pretend::FNobody Nobody;
			FReadFrom Reading(OrElse(Nobody.Port));
			for (int Nth = 0; Nth < 12; ++Nth)
			{
				CHECK_EQ(World.Told(), FJsonDoc(4));
				CHECK_EQ(FReadFrom::Readers().WaitingNow(), size_t{1});
				FReadFrom::Readers().NoteTablesGone(); // the next one connects anew
			}
			CHECK_EQ(Reading.DoneAgain(), int64_t{0});
			CHECK_EQ(Reading.Taken(), size_t{12});
		});

		Run("connections: one that is cut in the middle of a request, or while it waits for one, is never seen in an answer", []
		{
			if (HasNoPostgres())
			{
				return;
			}
			const FNoteWorld World;
			FReadFrom Reading;
			bool bCut = false;
			*GWhileWorkedOut = [&](const FEnv& Env)
			{
				if (!std::exchange(bCut, true))
				{
					Reading.Drop();
				}
				CHECK(Base::SearchCount(Env["tread.visit"], FDomain()) == 0);
			};
			CHECK_EQ(World.Told(), FJsonDoc(4));
			CHECK(bCut);
			CHECK_EQ(Reading.DoneAgain(), int64_t{1});
			CHECK_EQ(FReadFrom::Readers().WaitingNow(), size_t{0}); // it is not kept
			CHECK_EQ(World.Told(), FJsonDoc(4));
			CHECK_EQ(FReadFrom::Readers().WaitingNow(), size_t{1});
			Reading.Drop();
			CHECK_EQ(World.Told(), FJsonDoc(4));
			CHECK_EQ(Reading.DoneAgain(), int64_t{0}); // nothing was asked of it yet: another was opened
		});
	}

	// Tables that change while connections to read from wait.
	void TableTests()
	{
		Run("connections: when tables go or come those to read from are let go too, and one that remembers a table as it was is done with", []
		{
			if (HasNoPostgres())
			{
				return;
			}
			const FNoteWorld World;
			FReadFrom Reading;
			const auto Names = [&]
			{ return On(World.Admin, "tread.note", "search_read", {{"fields", {"name", "told"}}}).Body.at("records").at(0).at("name"); };
			CHECK_EQ(Names(), FJsonDoc("Note"));
			CHECK_EQ(FReadFrom::Readers().WaitingNow(), size_t{1});
			MainOnes().NoteTablesGone();
			CHECK_EQ(FReadFrom::Readers().WaitingNow(), size_t{0});
			CHECK_EQ(Names(), FJsonDoc("Note"));
			DropConnections(Program().Opened);
			CHECK(FReadFrom::Readers().WaitingNow() == 1);
			AsSystem([](FEnv& Env)
			{ static_cast<void>(Core::Owner(Env.Raw())->OwningDatabase->Connections.LiveSchema()); }); // the main one was started again
			CHECK_EQ(FReadFrom::Readers().WaitingNow(), size_t{0});
			CHECK_EQ(Names(), FJsonDoc("Note"));
			CHECK_EQ(Reading.DoneAgain(), int64_t{0});

			// The change comes to the other database only after its connections were let go: one of them met the table as it was.
			RunByHand(Program().Opened, "ALTER TABLE tread_note ALTER COLUMN name TYPE varchar");
			DropConnections(Program().Opened); // the main one's know it anew
			CHECK_EQ(Names(), FJsonDoc("Note"));
			CHECK_EQ(Reading.DoneAgain(), int64_t{1});
			CHECK_EQ(Names(), FJsonDoc("Note"));
			CHECK_EQ(Reading.DoneAgain(), int64_t{0});
		});

		Run("connections: an app that comes or goes while one to read from waits is seen by the next request there", []
		{
			if (HasNoPostgres())
			{
				return;
			}
			const FLoginWorld World;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			FReadFrom Reading;
			CHECK_EQ(On(Admin, "res.partner", "count").Status, 200);
			for (int Times = 0; Times < 2; ++Times)
			{
				CHECK_EQ(On(Admin, "tread.note", "count").Status, 404);
				CHECK_EQ(Reading.DoneAgain(), int64_t{1});
				CHECK(Install({"tread"}));
				CHECK_EQ(On(Admin, "tread.note", "search_read", {{"fields", {"name", "told"}}}).Body.at("records").size(), size_t{0});
				CHECK_EQ(Reading.DoneAgain(), int64_t{0});
				std::string Why;
				CHECK(Host::Uninstall("tread", Why));
			}
		});
	}

	void KeptCopyTests()
	{
		Run("connections: who may do what is asked of the database a request goes to: a right taken away is gone at once on the main one, and on another as soon as that has the change", []
		{
			if (HasNoPostgres())
			{
				return;
			}
			const FOwnDatabase Own;
			const FNoteWorld World;
			const Core::Auth::FWho Who = World.AsSal();
			const FCopiedDatabase Copy;
			Copy.CatchUp();
			FReadFrom Reading(" dbname=" + Copy.Name);
			// Whether sal may look for orders, as the one database or the other has it.
			const auto MayAt = [&](bool bOnlyReads)
			{
				bool bMay = false;
				Server::WorkInRequest(Who, bOnlyReads, [&bMay](Server::FRequest& ClientRequest)
				{ bMay = Core::IsOperationAllowed(ClientRequest.Env(), ClientRequest.Env()->ModelRegistry->Get(Core::MakePermanentName("sale.order")), ST_PERM_READ); });
				return bMay;
			};
			// How many copies of sal's rights are made while the two are asked in turn so many times.
			const auto MadeInTurn = [&](int Times)
			{
				std::set<std::shared_ptr<const Core::FAccessPlan>> Made; // kept, so that none has the place of another
				const auto& Access = Core::TheRuntime().OwningDatabase().Access;
				Made.insert(Access.PlanOf(World.World.Sal));
				for (int Nth = 0; Nth < Times; ++Nth)
				{
					MayAt(Nth % 2 == 1);
					Made.insert(Access.PlanOf(World.World.Sal));
				}
				return Made.size() - 1;
			};
			CHECK(MayAt(true) && MayAt(false));
			CHECK_EQ(MadeInTurn(6), size_t{0}); // while both say the same, one copy is right for both
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.World.Sal}), Env.Vals({{"group_ids", FValue::Ids({Env.Ref("base.group_user").Id()})}}));
				Env.Commit();
			});
			CHECK(!MayAt(false));
			CHECK(MayAt(true)); // it has not heard of it
			CHECK(!MayAt(false));
			CHECK_EQ(MadeInTurn(6), size_t{5}); // one at every turn from one to the other: the first of the six asks the one asked last
			Copy.CatchUp();
			CHECK(!MayAt(true) && !MayAt(false));
			CHECK_EQ(MadeInTurn(6), size_t{0});
			CHECK_EQ(Reading.DoneAgain(), int64_t{0});
		});

		Run("connections: rights that were read while another server changed them are given to nobody else", []
		{
			if (HasNoPostgres())
			{
				return;
			}
			const FLoginWorld World;
			const auto Shared = [&]
			{ return Core::TheRuntime().OwningDatabase().Access.PlanOf(World.Sal); };
			const auto ChangeElsewhere = []
			{ RunByHand(Program().Opened, "DELETE FROM ir_model_access WHERE false"); }; // it is noted also where no row goes
			// Sal's rights are worked out in a transaction; `Meanwhile`: between its beginning and that.
			const auto WorkOut = [&](const std::function<void()>& Meanwhile)
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
				Core::FEnv& Env = RequirePointed(Core::Owner(Handle.get()));
				static_cast<void>(Env.Store());
				Meanwhile();
				CHECK(Core::IsOperationAllowed(&Env, Env.ModelRegistry->Get(Core::MakePermanentName("sale.order")), ST_PERM_READ));
			};
			WorkOut([]() noexcept {});
			const std::shared_ptr<const Core::FAccessPlan> Before = Shared();
			CHECK(Before != nullptr);
			ChangeElsewhere(); // those are out of date
			WorkOut(ChangeElsewhere);
			CHECK(Shared() == Before);
			WorkOut([]() noexcept {});
			CHECK(Shared() != Before);
		});
	}

	// A question a screen of the administrator's asked, with the note its answer came with.
	struct FScreen
	{
		Server::FHeaders Who;
		std::string Model;
		FJsonDoc Answer{};
		std::string Note{};

		FScreen(Server::FHeaders InWho, std::string InModel)
			: Who(std::move(InWho)), Model(std::move(InModel))
		{
			FJsonDoc Asked = Body();
			Asked["live"] = true;
			Answer = On(Who, Model, "search_read", Asked).Body;
			Note = Answer.value("live", "");
		}
		static FJsonDoc Body()
		{
			return {{"fields", {"name"}}};
		}
		// Looks whether it is different now: what came of the question.
		FJsonDoc Look()
		{
			const FJsonDoc Question{{"model", Model}, {"action", "search_read"}, {"body", Body()}, {"basis", Note}};
			FJsonDoc Got = AskAs(Who, "POST", "/api/live", {{"questions", FJsonDoc::array({Question})}}).Body.at("answers").at(0);
			Note = Got.value("basis", "");
			return Got;
		}
		// Looks again, and says whether the question was asked again for it, rather than its note only moved on.
		bool IsAskedAgain()
		{
			const int64_t Made = MadeAt();
			std::this_thread::sleep_for(std::chrono::milliseconds(5)); // an answer made now has another moment
			Look();
			return MadeAt() != Made;
		}
		[[nodiscard]] int64_t MadeAt() const
		{
			std::string Key;
			AsSystem([&](FEnv& Env)
			{ Key = Core::Crypto::SealBytes(Core::Owner(Env.Raw())->Store().KeptSecret("live screens"), "the notes of open screens"); });
			return FJsonDoc::parse(Core::OpenWith(Key, "live, 2", Note)).at(4).get<int64_t>();
		}
	};
	void RenameNote(st_id Note, const char* Name)
	{
		AsSystem([&](FEnv& Env)
		{
			Base::Write(Env["tread.note"].Browse({Note}), Env.Vals({{"name", Name}}));
			Env.Commit();
		});
	}

	// Another server of the same database, for as long as this is there: its change log, which has not heard of what was saved at the
	// first, and hears only what is done at it.
	struct FSecondServer
	{
		Live::FChangeLog Log{10};

		FSecondServer() noexcept(false)
		{
			Log.KeepSavers();
			Live::SetChanges(&Log);
		}
		~FSecondServer()
		{
			Live::SetChanges(nullptr);
		}
		FSecondServer(const FSecondServer&) = delete;
		FSecondServer& operator=(const FSecondServer&) = delete;
		FSecondServer(FSecondServer&&) = delete;
		FSecondServer& operator=(FSecondServer&&) = delete;
	};

	constexpr const char* JustSaved = "strata_just_saved";

	// Whether what only reads, asked with these headers, goes to the database that is only read from.
	bool IsAskedThere(const Server::FHeaders& Asker)
	{
		FReadFrom::Taken();
		CHECK_EQ(On(Asker, "tread.note", "count").Status, 200);
		return FReadFrom::Taken() == 1;
	}
	// The headers a browser sends once it has this cookie as well.
	Server::FHeaders WithCookie(const Server::FHeaders& Browser, const std::string& Cookie)
	{
		return {{"Cookie", Browser.at(0).second + "; " + Cookie}};
	}

	// What a browser says of what it saved a moment ago, at whichever server.
	void SavedCookieTests()
	{
		Run("connections: the answer to what a browser changed brings a cookie that says so for ten seconds, and the answer to what it only asked does not", []
		{
			const FNoteWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const auto Says = [](const Server::FHeaders& Who, const std::string& Path, const FJsonDoc& Body)
			{
				const Server::FReply Reply = Server::Handle("POST", Path, Body.dump(), Who);
				return std::to_string(Reply.Status) + CookieSet(Reply, JustSaved);
			};
			const std::string Notes = "/api/models/tread.note/";
			const FJsonDoc First{{"ids", {World.Notes.at(0)}}};
			for (const char* Action : {"search", "search_read", "count"})
			{
				CHECK_EQ(Says(Sal, Notes + Action, FJsonDoc::object()), "200");
			}
			CHECK_EQ(Says(Sal, Notes + "check_save", {{"values", {{"name", "Not kept"}}}}), "200");
			CHECK_EQ(Says(Sal, Notes + "create", {{"values", {{"name", "New"}}}}), "2001");
			CHECK_EQ(Says(Sal, Notes + "search", FJsonDoc::object()), "200"); // the request before it is not this one
			// Sent again, as the first answer was lost, and the cookie with it.
			const FJsonDoc Once{{"values", {{"name", "Once"}}}, {"save_id", On(Sal, "tread.note", "new_id").Body.at("id")}};
			CHECK_EQ(Says(Sal, Notes + "create", Once), "2001");
			CHECK_EQ(Says(Sal, Notes + "create", Once), "2001");
			const FJsonDoc Read{{"ids", {World.Notes.at(0)}}, {"fields", {"name"}}, {"stamps", true}};
			const FJsonDoc Again{{"ids", {World.Notes.at(0)}}, {"values", {{"name", "Once"}}}, {"stamps", On(Sal, "tread.note", "read", Read).Body.at("stamps")}};
			CHECK_EQ(Says(Sal, Notes + "write", Again), "2001");
			CHECK_EQ(Says(Sal, Notes + "write", Again), "4091"); // out of date: it does nothing, and what is read next is to have the first
			CHECK_EQ(Says(Sal, Notes + "write", {{"ids", {World.Notes.at(0)}}, {"values", {{"name", "Saved"}}}}), "2001");
			// As where a database is only read from: the log hears of what an app keeps by itself.
			Live::Changes().KeepSavers();
			CHECK_EQ(Says(Sal, Notes + "call/keep_and_fail", First).substr(3), "1"); // refused in the end, and kept all the same
			CHECK_EQ(Says(Sal, Notes + "unlink", First), "2001");
			CHECK_EQ(Says(Sal, Notes + "create", {{"values", {{"nothing", "New"}}}}), "400"); // refused: nothing was changed
			CHECK_EQ(Says(Sal, "/api/models/sale.order/call/confirm", {{"ids", {World.World.Own}}}), "2001");
			CHECK_EQ(Says(Sal, "/api/rpc", Call("tread.note.create", {{"values", {{"name", "New"}}}})), "2001");
			CHECK_EQ(Says(Sal, "/api/session", FJsonDoc::object()), "200");
			CHECK_EQ(Says(Sal, "/api/session/companies", {{"ids", {World.World.Company}}}), "2001");
			CHECK_EQ(Says(Sal, "/api/session/companies", {{"ids", FJsonDoc::array()}}), "422");
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			for (const char* Of : {"apikeys", "logins", "passkeys", "twofactor", "agents"})
			{
				CHECK_EQ(Says(Eva, std::string("/api/session/") + Of + "/of", {{"id", World.World.Sal}}), "200");
			}
			CHECK_EQ(Says(World.Admin, "/api/apps/look", FJsonDoc::object()), "2001");
			CHECK_EQ(Says(Sal, "/api/apps/look", FJsonDoc::object()), "404");
			// A program with a key keeps no cookies, and is sent none.
			const FRemote Key = AskAs(Sal, "POST", "/api/session/apikeys", {{"name", "script"}, {"password", SalPw}});
			const Server::FHeaders ByKey{{"Authorization", "Bearer " + Key.Text("key")}};
			CHECK_EQ(Says(ByKey, Notes + "create", {{"values", {{"name", "New"}}}}), "200");
			// The session's own attributes, for so long as what was saved may be missing elsewhere. It is the last header:
			// the cookie of a session that is renewed comes before it.
			const std::string Create = FJsonDoc{{"values", {{"name", "New"}}}}.dump();
			CHECK_EQ(Server::Handle("POST", Notes + "create", Create, Sal).Headers.back().second, "strata_just_saved=1; Path=/api; Max-Age=10; HttpOnly; SameSite=Strict");
			const Server::FHeaders Encrypted{{"Cookie", "__Host-" + Sal.at(0).second}, {"Encrypted-Connection", "1"}};
			CHECK_EQ(Server::Handle("POST", Notes + "create", Create, Encrypted).Headers.back().second, "__Host-strata_just_saved=1; Path=/; Max-Age=10; HttpOnly; SameSite=Strict; Secure");
		});

		Run("connections: what a browser saved at one server it reads from the main database at another as well, and a cookie that is made up does no more", []
		{
			const FNoteWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const FReadFrom Reading;
			const Server::FReply Saved = Server::Handle("POST", "/api/models/tread.note/write", FJsonDoc{{"ids", {World.Notes.at(0)}}, {"values", {{"name", "Saved"}}}}.dump(), Sal);
			const Server::FHeaders Browser = WithCookie(Sal, std::string(JustSaved) + "=" + CookieSet(Saved, JustSaved));
			{
				const FSecondServer Second;
				CHECK(IsAskedThere(Sal)); // it has not heard of it
				CHECK(!IsAskedThere(Browser));
				CHECK(!Second.Log.HasJustSaved(World.World.Sal));
				CHECK_EQ(AskAs(Sal, "POST", "/api/session/companies", {{"ids", {World.World.Company}}}).Status, 200);
				CHECK(Second.Log.HasJustSaved(World.World.Sal));
				CHECK(!IsAskedThere(Sal)); // what is changed of a login is theirs too
			}
			CHECK(!IsAskedThere(Sal)); // the first server knows it by itself
			FReadFrom::Later();
			CHECK(IsAskedThere(Sal));
			for (const char* MadeUp : {"=1", "=anything at all"})
			{
				const Server::FHeaders Sly = WithCookie(LogIn("nia", NiaPw), JustSaved + std::string(MadeUp));
				FReadFrom::Taken();
				CHECK_EQ(On(Sly, "sale.order", "search").Status, On(LogIn("nia", NiaPw), "sale.order", "search").Status); // it lets nobody see more
				CHECK(!IsAskedThere(WithCookie(World.Admin, JustSaved + std::string(MadeUp))));
			}
			CHECK(IsAskedThere(WithCookie(World.Admin, std::string(JustSaved) + "=")));
			CHECK_EQ(AskAs({{"Cookie", std::string(JustSaved) + "=1"}}, "POST", "/api/models/tread.note/count", FJsonDoc::object()).Status, 401);
		});
	}

	// What was saved a moment ago, which another database may not have yet.
	void JustSavedTests()
	{
		Run("connections: whoever saved something is answered by the main one for ten seconds, and nobody else is", []
		{
			const FNoteWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders ByKey{{"Authorization", "Bearer " + AskAs(Sal, "POST", "/api/session/apikeys", {{"name", "script"}, {"password", SalPw}}).Text("key")}};
			const Core::Auth::FWho Who = World.AsSal();
			const FReadFrom Reading;
			FReadFrom::Later(Live::MayBeMissing);
			CHECK(!IsAskedThere(ByKey)); // it keeps no cookie that would say what it saved at another server
			CHECK(IsAskedThere(Sal));
			CHECK_EQ(On(Sal, "tread.note", "write", {{"ids", {World.Notes.at(0)}}, {"values", {{"name", "Saved"}}}}).Status, 200);
			CHECK(!IsAskedThere(Sal));
			CHECK(IsAskedThere(World.Admin));
			FReadFrom::Later(Live::MayBeMissing - std::chrono::seconds(1));
			CHECK(!IsAskedThere(Sal));
			FReadFrom::Later(std::chrono::seconds(1));
			CHECK(IsAskedThere(Sal));
			CHECK_EQ(On(Sal, "tread.note", "check_save", {{"values", {{"name", "Not kept"}}}}).Status, 200);
			CHECK(IsAskedThere(Sal)); // nothing was saved
			// What an app kept by itself stays kept, whatever becomes of the request.
			CHECK_ERROR("after it", Server::WorkInRequest(Who, false, [](const Server::FRequest& ClientRequest)
			{
				const FEnv Env(ClientRequest.Env()->Raw());
				MakeVisit(Env);
				Env.Commit();
				throw FError("after it");
			}));
			CHECK(!IsAskedThere(Sal));
		});

		Run("connections: a screen answered where a change made just before may be missing asks once more, and one where nothing changed does not", []
		{
			const FNoteWorld World;
			const FReadFrom Reading;
			CHECK(!FScreen(World.Admin, "tread.note").Note.empty()); // the first one there is makes the secret the notes are sealed with
			FReadFrom::Taken();
			FScreen Quiet(World.Admin, "tread.note");
			CHECK_EQ(FReadFrom::Taken(), size_t{1});
			CHECK(!Quiet.IsAskedAgain());
			RenameNote(World.Notes.at(0), "Newer");
			FScreen Opened(World.Admin, "tread.note");
			CHECK_EQ(FReadFrom::Taken(), size_t{1});
			CHECK(Opened.IsAskedAgain());
			CHECK_EQ(FReadFrom::Taken(), size_t{0}); // the main one was asked
			CHECK(!Opened.IsAskedAgain());           // once
			FReadFrom::Later();
			FScreen Afterwards(World.Admin, "tread.note");
			CHECK(!Afterwards.IsAskedAgain()); // whatever changed is there by now
			AsSystem([](FEnv& Env)
			{
				Env.SetSetting("group_company_branches", true);
				Env.Commit();
			});
			FScreen Switched(World.Admin, "tread.note");
			CHECK(Switched.IsAskedAgain()); // a setting may decide who sees what
			CHECK(!Switched.IsAskedAgain());
		});

		Run("connections: what another database has not heard of yet is shown at once to who saved it, and to an open screen when it looks again", []
		{
			if (HasNoPostgres())
			{
				return;
			}
			const FOwnDatabase Own;
			const FNoteWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			CHECK(!FScreen(World.Admin, "tread.note").Note.empty());
			const FCopiedDatabase Copy;
			Copy.CatchUp();
			FReadFrom Reading(" dbname=" + Copy.Name);
			const auto NameFor = [&](const Server::FHeaders& Who)
			{ return On(Who, "tread.note", "read", {{"ids", {World.Notes.at(0)}}, {"fields", {"name"}}}).Body.at("records").at(0).at("name"); };
			CHECK_EQ(On(Sal, "tread.note", "write", {{"ids", {World.Notes.at(0)}}, {"values", {{"name", "Saved"}}}}).Status, 200);
			CHECK_EQ(NameFor(Sal), FJsonDoc("Saved"));
			CHECK_EQ(NameFor(World.Admin), FJsonDoc("Note"));
			FScreen Opened(World.Admin, "tread.note");
			CHECK(!Has(Opened.Answer.dump(), "Saved"));
			CHECK(Has(Opened.Look().dump(), "Saved"));
			CHECK(!Opened.Look().contains("answer"));
			FReadFrom::Later();
			CHECK_EQ(NameFor(Sal), FJsonDoc("Note")); // the time is over
			CHECK_EQ(Reading.DoneAgain(), int64_t{0});
		});

		Run("connections: a screen answered by rights that were taken away just before is gone when it looks again", []
		{
			if (HasNoPostgres())
			{
				return;
			}
			const FOwnDatabase Own;
			const FNoteWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			CHECK(!FScreen(World.Admin, "tread.note").Note.empty());
			const FCopiedDatabase Copy;
			Copy.CatchUp();
			const FReadFrom Reading(" dbname=" + Copy.Name);
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.World.Sal}), Env.Vals({{"group_ids", FValue::Ids({Env.Ref("base.group_user").Id()})}}));
				Env.Commit();
			});
			FScreen Orders(Sal, "sale.order");
			CHECK(!Orders.Note.empty()); // the other database has not heard of it
			CHECK(Orders.Look().contains("gone"));
		});
	}

	void ServerReadingDatabaseTestsEach()
	{
		JustSavedTests();
		SavedCookieTests();
		WhereTests();
		RefusedTests();
		StoppedTests();
		AddressTests();
		SilentTests();
		TableTests();
		KeptCopyTests();
	}
} // namespace

extern const FArea ServerReadingDatabaseTests;
constinit const FArea ServerReadingDatabaseTests("connections to read from", {&AppTread}, ServerReadingDatabaseTestsEach);
