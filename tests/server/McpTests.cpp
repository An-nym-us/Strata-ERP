// AI agents over MCP and programs over JSON-RPC, whose calls are of one shape: a read tool keeps the stored computed values the
// framework settles while it reads, as a plain read does, and work that clashes with somebody else's is done again.
#include "server/PersonsShare.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "basics/FairTurns.h"
#include "worlds/DatabaseRelay.h"
#include "worlds/LoginWorld.h"
#include "worlds/MadeAgent.h"
#include "worlds/OfTest.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	constinit TOfTest<std::function<void(st_id)>> GBeforeWrite; // what the test does just before a reading that was read is changed
} // namespace

// A reading with a value worked out on every read, by a method that works out one to keep along with it.
struct FMcpReading : TModel<FMcpReading>
{
	STRATA_MODEL_CLASS(FMcpReading)
	static constexpr auto _name = "tmcp.reading";
	static constexpr auto _description = "Reading";
	FInteger Base = Integer("base");
	FText Note = Text("note");
	FInteger Twice = Integer("twice").Compute("_compute_twice").Depends({"base"});
	FInteger Kept = Integer("kept").Compute("_compute_twice").Depends({"base"}).Store();

	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(FSuper Super, FVals Vals)
	{
		if (const std::function<void(st_id)> Before = std::exchange(*GBeforeWrite, nullptr))
		{
			std::ignore = Get("base").AsInt(); // read, so that a change of somebody else's is a clash
			Before(Id());
			*GBeforeWrite = Before;
		}
		return Super(Vals);
	}

	STRATA_METHOD("_compute_twice", ComputeTwice)
	void ComputeTwice_Implementation()
	{
		for (const FRecordset& One : *this)
		{
			One.Set("twice", One.Get("base").AsInt() * 2);
			One.Set("kept", One.Get("base").AsInt() * 20);
		}
	}
};

STRATA_STATIC_APP(AppTmcp, "tmcp", "1.0", "")
{
	App.Register<FMcpReading>();
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\n"
	                                         "reading_user,reading,model_tmcp_reading,base.group_user,1,1,0,0\n");
}

namespace
{
	// What a tool answered: its JSON when it went well.
	FJsonDoc Use(const Server::FHeaders& Key, const char* Tool, const FJsonDoc& Given)
	{
		const FRemote Out = AskAs(Key, "POST", "/api/mcp", {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"}, {"params", {{"name", Tool}, {"arguments", Given}}}});
		CHECK_EQ(Out.Status, 200);
		CHECK(Out.Body["result"]["isError"] == false);
		return FJsonDoc::parse(Out.Body["result"]["content"][0]["text"].get<std::string>());
	}

	// The kept value storage now holds, read alone in an environment of its own.
	int64_t StoredKept(st_id Id)
	{
		int64_t Out = 0;
		AsSystem([&](FEnv& Env)
		{ Out = Env["tmcp.reading"].Browse({Id}).Get("kept").AsInt(); });
		return Out;
	}

	void ServerMcpTestsEach()
	{
		Run("mcp: a read tool keeps the stored value it settled while reading", []
		{
			const FLoginWorld World(true, {"sale", "tmcp"});
			const Server::FHeaders Agent = MadeAgent(LogIn("sal", SalPw), SalPw, "tmcp");
			st_id Id = 0;
			AsSystem([&](FEnv& Env)
			{
				Id = Base::Create(Env["tmcp.reading"], Env.Vals({{"base", 1}})).Id();
				Env.Commit();
			});
			CHECK_EQ(StoredKept(Id), int64_t{20});
			PutRaw("tmcp_reading", Id, "base", FValue(int64_t{2})); // behind the back of what looks after values, so 20 stays until somebody works it out
			const FJsonDoc Got = Use(Agent, "read_records", {{"model", "tmcp.reading"}, {"ids", {Id}}, {"fields", {"twice", "kept"}}});
			CHECK_EQ(Got["records"][0]["twice"], FJsonDoc(4));
			CHECK_EQ(Got["records"][0]["kept"], FJsonDoc(40));
			CHECK_EQ(StoredKept(Id), int64_t{40});
		});

		Run("mcp: records that hold more text than an answer may are refused with what to ask instead, fewer of them are read", []
		{
			const FLoginWorld World(true, {"sale", "tmcp"});
			const Server::FHeaders Agent = MadeAgent(LogIn("sal", SalPw), SalPw, "tmcp");
			std::vector<st_id> Ids;
			AsSystem([&](FEnv& Env)
			{
				const std::string Long(size_t{1} << 20U, 'x');
				Ids = Env["tmcp.reading"].CreateMany(std::vector<FVals>(9, Env.Vals({{"note", Env.Hold(Long)}}))).Ids();
				Env.Commit();
			});
			const auto Read = [&]
			{ return AskAs(Agent, "POST", "/api/mcp", {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"}, {"params", {{"name", "read_records"}, {"arguments", {{"model", "tmcp.reading"}, {"ids", Ids}, {"fields", {"note"}}}}}}}).Body.at("result"); };
			const FJsonDoc Refused = Read();
			CHECK(Refused["isError"] == true && Has(Refused.dump(), "ask for fewer records at once"));
			Ids.resize(3);
			const FJsonDoc Got = Read();
			CHECK(Got["isError"] == false && Got.dump().size() > size_t{3} << 20U);
		});

		Run("mcp: an agent has its person's share of the server, waits when that is taken, and finds itself stopped if it was meanwhile", []
		{
			const FLoginWorld World(true, {"sale", "tmcp"});
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Agent = MadeAgent(Sal, SalPw, "tmcp");
			const FJsonDoc Ping{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "ping"}};
			CHECK_EQ(AskAs(Agent, "POST", "/api/mcp", Ping).Status, 200);
			Core::FFairTurns& Turns = Server::PersonsTurns();
			for (const bool bStopped : {false, true})
			{
				int Held = 0;
				while (Turns.Take(World.Sal, std::chrono::milliseconds::zero()) == Core::ECame::Mine)
				{
					++Held;
				}
				int Status = 0;
				std::thread Waits([&]
				{ Status = AskAs(Agent, "POST", "/api/mcp", Ping).Status; });
				CHECK(Becomes([&]
				{ return Turns.Waiting() == 1; }));
				if (bStopped)
				{
					const st_id Id = AskAs(Sal, "GET", "/api/session/agents").Body.at("agents").at(0).at("id");
					CHECK_EQ(AskAs(Sal, "POST", "/api/session/agents/stop", {{"id", Id}}).Status, 200);
				}
				for (; Held; --Held)
				{
					Turns.Leave(World.Sal);
				}
				Waits.join();
				CHECK_EQ(Status, bStopped ? 401 : 200);
				CHECK_EQ(Turns.Held(), 0);
			}
		});

		Run("clashes: a call of JSON-RPC, a batch kept as one, and an agent's tool are done three times in all, as a request is", []
		{
			const FLoginWorld World(true, {"sale", "tmcp"});
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Agent = MadeAgent(Sal, SalPw, "tmcp", true);
			const auto Give = [](st_id Id, int Value)
			{ return FJsonDoc{{"ids", {Id}}, {"values", {{"base", Value}}}}; };
			const auto Call = [&](const char* Path, const char* Method, const FJsonDoc& Params)
			{ return AskAs(std::string_view(Path) == "/api/mcp" ? Agent : Sal, "POST", Path, {{"jsonrpc", "2.0"}, {"id", 1}, {"method", Method}, {"params", Params}}).Body; };
			const auto Values = [](const std::vector<st_id>& Ids)
			{
				std::vector<int64_t> Out;
				AsSystem([&](FEnv& Env)
				{
					for (const FRecordset&& One : Env["tmcp.reading"].Browse(Ids))
					{
						Out.push_back(One.Get("base").AsInt());
					}
				});
				return Out;
			};
			// Two readings of 0. Somebody makes the second one -1, -2 ... under the first `Most` writes of it, while `Asks` is answered.
			int Tries = 0;
			std::vector<st_id> Ids;
			const auto Meets = [&](int Most, const std::function<FJsonDoc()>& Asks)
			{
				AsSystem([&](FEnv& Env)
				{
					Ids = {Base::Create(Env["tmcp.reading"], Env.Vals({{"base", 0}})).Id(), Base::Create(Env["tmcp.reading"], Env.Vals({{"base", 0}})).Id()};
					Env.Commit();
				});
				Tries = 0;
				*GBeforeWrite = [&, Most](st_id Written)
				{
					if (Written == Ids.at(1) && ++Tries <= Most)
					{
						AsSystem([&](FEnv& Other)
						{
							Base::Write(Other["tmcp.reading"].Browse({Ids.at(1)}), Other.Vals({{"base", -Tries}}));
							Other.Commit();
						});
					}
				};
				const FJsonDoc Out = Asks();
				*GBeforeWrite = nullptr;
				return Out;
			};
			const std::string Words = "Somebody else changed the same records at the same time: try again";
			const auto One = [&]
			{ return Call("/api/rpc", "tmcp.reading.write", Give(Ids.at(1), 5)); };
			CHECK(!Meets(1, One).contains("error"));
			CHECK(Tries == 2 && Values(Ids) == std::vector<int64_t>({0, 5}));
			CHECK_EQ(Meets(9, One)["error"], (FJsonDoc{{"code", -32001}, {"message", Words}}));
			CHECK(Tries == 3 && Values(Ids) == std::vector<int64_t>({0, -3}));

			// Its clash is found when the batch is kept, or, where `bLooks`, by a third call: a search by what was written needs it stored.
			bool bLooks = false;
			const auto Batch = [&]
			{
				FJsonDoc Calls = FJsonDoc::array();
				for (int At = 0; At < 2; ++At)
				{
					Calls.push_back({{"jsonrpc", "2.0"}, {"id", At}, {"method", "tmcp.reading.write"}, {"params", Give(Ids.at(static_cast<size_t>(At)), 5 + At)}});
				}
				if (bLooks)
				{
					Calls.push_back({{"jsonrpc", "2.0"}, {"id", 2}, {"method", "tmcp.reading.count"}, {"params", {{"domain", FJsonDoc::array({FJsonDoc::array({"base", "=", 6}), FJsonDoc::array({"id", "=", Ids.at(1)})})}}}});
				}
				return AskAs(Sal, "POST", "/api/rpc/atomic", Calls).Body;
			};
			for (const bool bLooksNow : {false, true})
			{
				bLooks = bLooksNow;
				const size_t Asked = bLooks ? 3 : 2;
				const FJsonDoc Kept = Meets(1, Batch);
				CHECK(Kept.size() == Asked && !Kept[0].contains("error") && !Kept[1].contains("error"));
				CHECK(!bLooks || Kept[2]["result"]["count"] == 1);
				CHECK(Tries == 2 && Values(Ids) == std::vector<int64_t>({5, 6}));
				const FJsonDoc Stopped = Meets(9, Batch);
				CHECK_EQ(Stopped.size(), Asked);
				for (const FJsonDoc& Answer : Stopped)
				{ // each of them, as nothing of the batch is kept
					CHECK_EQ(Answer["error"], (FJsonDoc{{"code", -32001}, {"message", Words}}));
				}
				CHECK(Tries == 3 && Values(Ids) == std::vector<int64_t>({0, -3}));
			}

			const auto Tool = [&]
			{
				FJsonDoc Given = Give(Ids.at(1), 5);
				Given["model"] = "tmcp.reading";
				return Call("/api/mcp", "tools/call", {{"name", "change_records"}, {"arguments", Given}})["result"];
			};
			CHECK(Meets(1, Tool)["isError"] == false);
			CHECK(Tries == 2 && Values(Ids) == std::vector<int64_t>({0, 5}));
			const FJsonDoc Told = Meets(9, Tool);
			CHECK(Told["isError"] == true && Told["content"][0]["text"] == Words);
			CHECK(Tries == 3 && Values(Ids) == std::vector<int64_t>({0, -3}));
		});

		Run("mcp: where the connection to the database breaks as an agent's change is saved it is told that nobody knows, and no refusal is written down", []
		{
			if (!OnPostgres())
			{
				Skip("in memory there is no connection that could break");
				return;
			}
			FDatabaseRelay Relay;
			const FLoginWorld World(true, {"sale", "tmcp"});
			const Server::FHeaders Agent = MadeAgent(LogIn("sal", SalPw), SalPw, "tmcp", true);
			st_id Reading = 0;
			AsSystem([&](FEnv& Env)
			{
				Reading = Base::Create(Env["tmcp.reading"], Env.Vals({{"base", 1}})).Id();
				Env.Commit();
			});
			for (const EBreak Where : {EBreak::BeforeCommit, EBreak::AfterCommit})
			{
				*GBeforeWrite = [&Relay, Where](st_id) noexcept
				{ Relay.BreakNext(Where); };
				const FJsonDoc Told = AskAs(Agent, "POST", "/api/mcp", {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"}, {"params", {{"name", "change_records"}, {"arguments", {{"model", "tmcp.reading"}, {"ids", {Reading}}, {"values", {{"base", 2}}}}}}}}).Body.at("result");
				CHECK(Told.at("isError") == true && Has(Told.dump(), "whether this was done is not known"));
			}
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Base::SearchCount(Env["res.users.agent.deed"], FDomain{{.Field = "refused", .OperatorCode = ST_EQ, .Value = true}}), int64_t{0}); });
		});
	}
} // namespace

extern const FArea ServerMcpTests;
constinit const FArea ServerMcpTests("mcp", {&AppTmcp}, ServerMcpTestsEach);
