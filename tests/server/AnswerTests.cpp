// What the server answers to the rarer requests: while the apps are being changed, records put in
// order, columns of a board that are archived, words that are none of its own.
#include "worlds/LoginWorld.h"

#include <server/Gate.h>
#include <server/ServerReply.h>

#include <atomic>
#include <condition_variable>
#include <optional>
#include <thread>

using namespace Strata;

static TMethod<int64_t()> Hold{"hold"};

// A call that stays at work until the test lets it go.
static std::atomic<bool> GHeld{false}, GLetGo{false};

STRATA_STATIC_APP(AppTanswer, "tanswer", "1.0", "sale")
{
	App.Model("t.held").Field("name", Char()).Method(Hold, [](TCall<int64_t()>&)
	{
		GHeld = true;
		Becomes([]
		{ return GLetGo.load(); });
		return int64_t(1);
	});
	// The order is the first field there is; what stands above all others comes first whatever its number.
	App.Model("t.row")
		.Order("grade desc, sequence, id")
		.Field("sequence", Integer())
		.Field("grade", Integer())
		.Field("name", Char())
		.Field("secret_order", Integer().Groups("base.group_system"))
		.Field("column_id", Many2one("t.column"))
		.Field("word_id", Many2one("t.word"))
		.Field("kept_id", Many2one("t.kept"))
		.Field("day", Date());
	App.Model("t.column").Field("fold", Boolean()).Field("name", Char()).Field("active", Boolean().Default(true)).Field("color", Integer());
	App.Model("t.word").Field("color", Char()).Field("name", Char()).Field("fold", Integer());                                // a colour that is a word, a fold that is a number
	App.Model("t.kept").Field("name", Char()).Field("fold", Boolean().Groups("base.group_system")).Field("color", Integer()); // a fold not everyone may know
	// Its first field is kept for a role, and has a value to begin with.
	App.Model("t.form").Field("inner", Char().Default("not for all").Groups("base.group_system")).Field("name", Char().Default("for all"));
}

// People who may do everything with these.
struct FAnswerWorld : FLoginWorld
{
	FAnswerWorld()
		: FLoginWorld(true, {"sale", "tanswer"})
	{
		AsSystem([](FEnv& Env)
		{
			for (const char* Model : {"held", "row", "column", "word", "kept", "form"})
			{
				Base::Create(Env["ir.model.access"], Env.Vals({{"name", Model}, {"model_id", FValue::Ref(Env.Ref("tanswer.model_t_" + std::string(Model)).Id())}, {"group_id", FValue::Ref(Env.Ref("base.group_user").Id())}, {"perm_read", true}, {"perm_write", true}, {"perm_create", true}, {"perm_unlink", true}}));
			}
			Env.Commit();
		});
	}
};

static const FArea GArea("answers", {&AppTanswer}, []
{
	Run("apps: changing them waits for the work going on, what comes meanwhile waits for the change, a second change too", []
	{
		const FAnswerWorld World;
		const Server::FHeaders Root = LogIn("admin", AdminPw);
		Server::SetGatePatience(240'000); // far more than the waiting below takes, also on a computer that has much else to do
		GHeld = false;
		GLetGo = false;
		std::atomic<int> Held{0}, Changed{0}, Second{0}, Later{0};
		std::thread Long([&]
		{ Held = AskAs(Root, "POST", "/api/models/t.held/call/hold", FJsonDoc::object()).Status; });
		CHECK(Becomes([]
		{ return GHeld.load(); }));
		std::thread Change([&]
		{ Changed = AskAs(Root, "POST", "/api/apps/look", FJsonDoc::object()).Status; });
		CHECK(Becomes([]
		{ return Server::IsChangeWaiting(); }));
		std::thread Next([&]
		{ Second = AskAs(Root, "POST", "/api/apps/nothing/install", FJsonDoc::object()).Status; });
		std::thread Meanwhile([&]
		{ Later = AskAs(Root, "POST", "/api/models/t.held/count", FJsonDoc::object()).Status; });
		std::this_thread::sleep_for(std::chrono::milliseconds(300));
		const int Early = Changed + Second + Later;
		GLetGo = true;
		const auto From = std::chrono::steady_clock::now();
		Long.join();
		Change.join();
		Next.join();
		Meanwhile.join();
		CHECK(std::chrono::steady_clock::now() - From < std::chrono::seconds(120)); // told, not found out when the patience ended
		CHECK_EQ(Held.load(), 200);
		CHECK_EQ(Later.load(), 200);
		CHECK(Early == 0 && Changed == 200 && Second == 422); // there is no such app
		CHECK(!Server::IsChangeWaiting());

		// One whose patience ends says so and lets everybody in again.
		Server::SetGatePatience(1500);
		GHeld = false;
		GLetGo = false;
		std::thread Again([&]
		{ Held = AskAs(Root, "POST", "/api/models/t.held/call/hold", FJsonDoc::object()).Status; });
		CHECK(Becomes([]
		{ return GHeld.load(); }));
		const FRemote Busy = AskAs(Root, "POST", "/api/apps/look", FJsonDoc::object());
		CHECK(Busy.Status == 503 && Has(Busy.Error(), "the server is busy with work that takes long, or somebody else is changing the apps"));
		CHECK_EQ(AskAs(Root, "POST", "/api/models/t.held/count", FJsonDoc::object()).Status, 200);
		GLetGo = true;
		Again.join();
		Server::SetGatePatience(Server::GatePatience);
		CHECK_EQ(AskAs(Root, "POST", "/api/apps/look", FJsonDoc::object()).Status, 200);
	});

	Run("apps: a login that sits out its delay does not keep them from being changed, and counts as at work afterwards", []
	{
		FLoginWorld World(true, {"sale"});
		const Server::FHeaders Root = LogIn("admin", AdminPw);
		Server::SetGatePatience(1500);
		int Meanwhile = 0;
		Core::Auth::Slowdown().SetClock([&]
		{ return World.Time; },
		                                [&](double Wait)
		{
			World.Time += Wait;
			std::thread([&]
			{ Meanwhile = AskAs(Root, "POST", "/api/apps/look", FJsonDoc::object()).Status; })
				.join();
		});
		for (int Tries = 0; Tries < 8; ++Tries)
		{
			AskAs({}, "POST", "/api/session/login", {{"login", "sal"}, {"password", "wrong"}});
		}
		CHECK_EQ(Meanwhile, 200);
		CHECK_EQ(AskAs(Root, "POST", "/api/apps/look", FJsonDoc::object()).Status, 200); // the count of those inside is right
		// Code that checks a password without being a request is in nobody's way, neither while it waits nor afterwards.
		Meanwhile = 0;
		for (int Tries = 0; Tries < 8; ++Tries)
		{
			try
			{
				Core::Auth::NewKey({World.Sal, ""}, "wrong", "mine", 0);
			}
			catch (const std::exception&)
			{ // wrong, as it should be
			}
		}
		CHECK_EQ(Meanwhile, 200);
		CHECK_EQ(AskAs(Root, "POST", "/api/apps/look", FJsonDoc::object()).Status, 200);
		Server::SetGatePatience(Server::GatePatience);
		// A path without an app is none of these.
		for (const char* Path : {"/api/apps/install", "/api/apps/upgrade", "/api/apps/uninstall", "/api/apps/run_anyway", "/api/apps/nonsense"})
		{
			const FRemote Got = AskAs(Root, "POST", Path, FJsonDoc::object());
			CHECK(Got.Status == 404 && Has(Got.Error(), "under /api/apps there are look,"));
		}
	});

	Run("apps: a change waits for another to end, and the work it kept waiting comes in the moment it ends or gives up", []
	{
		using FClock = std::chrono::steady_clock;
		const auto Within = [](const std::atomic<bool>& bDone, int Milliseconds)
		{
			const FClock::time_point Until = FClock::now() + std::chrono::milliseconds(Milliseconds);
			while (!bDone && FClock::now() < Until)
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(10));
			}
			return bDone.load();
		};
		const auto Refused = [] // a change on a thread of its own: whether it was told the server is busy
		{
			bool bRefused = false;
			std::thread([&]
			{
				try
				{
					const Server::FAlone Change;
				}
				catch (const Server::FProblem& Problem)
				{
					bRefused = Problem.Status == 503;
				}
			}).join();
			return bRefused;
		};
		Server::SetGatePatience(300);
		std::optional<Server::FAlone> First(std::in_place);
		const FClock::time_point From = FClock::now();
		CHECK(Refused());
		CHECK(FClock::now() - From < std::chrono::seconds(25)); // after the patience it was given, not the usual half a minute (315: room for a busy computer)
		std::atomic<bool> bIn{false};
		std::thread Waiting([&]
		{
			const Server::FInside Inside;
			bIn = true;
		});
		CHECK(!Within(bIn, 200));
		First.reset();
		CHECK(Within(bIn, 10000));
		{ // whoever leaves tells those that wait as well: no thread is left behind whatever happened above
			const Server::FInside Nudge;
		}
		Waiting.join();

		// A change that gives up lets in at once what came meanwhile, not only when the work it waited for is over.
		Server::SetGatePatience(3000); // room for the steps below to be taken before it gives up, however slowly
		std::optional<Server::FInside> Working(std::in_place);
		bool bGaveUp = false;
		std::thread Change([&]
		{ bGaveUp = Refused(); });
		CHECK(Becomes([]
		{ return Server::IsChangeWaiting(); }));
		std::atomic<bool> bLater{false};
		std::thread Later([&]
		{
			const Server::FInside Inside;
			bLater = true;
		});
		CHECK(!Within(bLater, 300));
		Change.join();
		CHECK(bGaveUp && Within(bLater, 10000));
		Working.reset();
		Later.join();
		Server::SetGatePatience(Server::GatePatience);
	});

	Run("records: put in order, only what has to move is written", []
	{
		const FAnswerWorld World;
		const Server::FHeaders Sal = LogIn("sal", SalPw);
		std::vector<st_id> Rows;
		const auto Set = [&](const std::vector<std::pair<int64_t, int64_t>>& Grades)
		{
			Rows.clear();
			AsSystem([&](FEnv& Env)
			{
				for (const auto& [Grade, Number] : Grades)
				{
					Rows.push_back(Base::Create(Env["t.row"], Env.Vals({{"grade", Grade}, {"sequence", Number}, {"name", "r"}})).Id());
				}
				Env.Commit();
			});
		};
		// The numbers after `Ids` (places in Rows) are put in that order, and which of them Sal has written.
		const auto Put = [&](const std::vector<size_t>& Ids)
		{
			FJsonDoc List = FJsonDoc::array();
			for (const size_t At : Ids)
			{
				List.push_back(Rows[At]);
			}
			CHECK_EQ(AskAs(Sal, "POST", "/api/models/t.row/resequence", {{"ids", List}}).Status, 200);
			std::string Out;
			AsSystem([&](FEnv& Env)
			{
				for (const size_t At : Ids)
				{
					const FRecordset Row = Env["t.row"].Browse({Rows[At]});
					Out += std::to_string(Row.Get("sequence").AsInt()) + (Row.Get("write_uid").AsInt() == World.Sal ? "* " : " ");
				}
			});
			return Out;
		};
		Set({{0, 5}, {0, 5}, {0, 5}});
		CHECK_EQ(Put({0, 1, 2}), std::string("5 5 5 "));
		Set({{0, 1}, {0, 5}, {0, 9}});
		CHECK_EQ(Put({0, 1, 2}), std::string("1 5 9 "));
		Set({{0, 5}, {0, 5}});
		CHECK_EQ(Put({1, 0}), std::string("4* 5 "));
		Set({{0, 5}, {0, 7}});
		CHECK_EQ(Put({1, 0}), std::string("4* 5 "));
		Set({{0, 1}, {3, 8}}); // the second stands above by its grade: no number changes that, and none is needed
		CHECK_EQ(Put({0, 1}), std::string("1 8 "));
		Set({{0, 5}, {0, 7}, {0, 6}}); // the second goes above the third and is level with the first then, which stands above it already
		CHECK_EQ(Put({0, 1, 2}), std::string("5 5* 6 "));
		// A number somebody may not see keeps no order for them.
		const FRemote Secret = AskAs(Sal, "POST", "/api/models/t.row/resequence", {{"ids", {Rows[0]}}, {"field", "secret_order"}});
		CHECK(Secret.Status == 400 && Has(Secret.Error(), "keeps no order in a whole number field 'secret_order'"));
	});

	Run("boards: columns that are archived, folded, or by something that is no link", []
	{
		const FAnswerWorld World;
		const Server::FHeaders Root = LogIn("admin", AdminPw), Sal = LogIn("sal", SalPw);
		st_id Open = 0, Gone = 0, Word = 0, Kept = 0;
		AsSystem([&](FEnv& Env)
		{
			Open = Base::Create(Env["t.column"], Env.Vals({{"name", "Open"}, {"fold", true}})).Id();
			Gone = Base::Create(Env["t.column"], Env.Vals({{"name", "Gone"}, {"active", false}})).Id();
			Word = Base::Create(Env["t.word"], Env.Vals({{"name", "Word"}, {"fold", 1}})).Id();
			Kept = Base::Create(Env["t.kept"], Env.Vals({{"name", "Kept"}, {"fold", true}})).Id();
			for (const st_id Column : {Open, Gone})
			{
				Base::Create(Env["t.row"], Env.Vals({{"column_id", FValue::Ref(Column)}, {"word_id", FValue::Ref(Word)}, {"kept_id", FValue::Ref(Kept)}, {"day", "2026-03-04"}}));
			}
			Env.Commit();
		});
		const auto Columns = [&](const Server::FHeaders& Who, const char* By)
		{
			const FRemote Got = AskAs(Who, "POST", "/api/models/t.row/read_group", {{"groupby", {By}}, {"expand", true}});
			CHECK_EQ(Got.Status, 200);
			return Got.Body;
		};
		const FJsonDoc Both = Columns(Sal, "column_id");
		CHECK(Both["groups"].size() == 2 && Both["groups"][0][0][0] == Open && Both["groups"][1][0][0] == Gone); // records in an archived column are not hidden
		CHECK_EQ(Both["folded"], FJsonDoc::array({Open}));
		CHECK(Columns(Sal, "word_id")["folded"].empty() && Columns(Sal, "word_id")["groups"].size() == 1);
		CHECK(Columns(Sal, "kept_id")["folded"].empty());
		CHECK_EQ(Columns(Root, "kept_id")["folded"], FJsonDoc::array({Kept}));
		CHECK(Columns(Sal, "day:month")["folded"].empty() && Columns(Sal, "day:month")["groups"].size() == 1);
		CHECK(Columns(Sal, "create_uid")["folded"].empty()); // by a link to what has no fold

		const FJsonDoc Fields = AskAs(Sal, "POST", "/api/models/t.row/fields_get", FJsonDoc::object()).Body["fields"];
		std::string Colored;
		for (const FJsonDoc& Field : Fields)
		{
			Colored += Field.contains("colored") ? Field["name"].get<std::string>() + " " : "";
		}
		CHECK_EQ(Colored, std::string("column_id kept_id "));
		const FJsonDoc Form = AskAs(Sal, "POST", "/api/models/t.form/default_get", FJsonDoc::object()).Body["values"];
		CHECK(Form["name"] == "for all" && !Form.contains("inner"));
		CHECK_EQ(AskAs(Root, "POST", "/api/models/t.form/default_get", FJsonDoc::object()).Body["values"]["inner"], "not for all");
	});

	Run("server: a request that asks for something in words that are none is told which", []
	{
		const FAnswerWorld World;
		const Server::FHeaders Root = LogIn("admin", AdminPw);
		const auto Refused = [&](const std::string& Path, const FJsonDoc& In, int Status, const char* Says)
		{
			const FRemote Got = AskAs(Root, "POST", Path, In);
			CHECK_EQ(Got.Status, Status);
			CHECK_EQ(Has(Got.Error(), Says) ? "" : Got.Error(), std::string());
		};
		Refused("/api/models/t.column/create", ParseJson(R"({"values": {"color": {"a": 1}}})"), 400, "expects a whole number");
		Refused("/api/models/t.column/search", {{"order", 5}}, 400, "\"order\" is text, like");
		Refused("/api/models/t.column/count", {{"limit", uint64_t(UINT32_MAX) + 1}}, 400, "\"limit\" is the number to stop counting at");
		CHECK_EQ(AskAs(Root, "POST", "/api/models/t.column/count", {{"limit", UINT32_MAX}}).Status, 200);
		Refused("/api/models/t.column/nonsense", FJsonDoc::object(), 404, "there is no 'nonsense'");
		Refused("/api/models/t.column/read", {{"ids", FJsonDoc::array()}, {"fields", {5}}}, 400, "\"fields\" is a list of field names");
		CHECK_EQ(AskAs(Root, "POST", "/api/menus", {{"context", {{"lang", 5}}}}).Status, 200);                                                       // a language that is no text is none
		CHECK_EQ(AskAs(LogIn("sal", SalPw), "POST", "/api/rpc", {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "apps"}}).Body["error"]["code"], -32601); // only for whoever may change them
		Refused("/api/models/t.column/read_group", {{"groupby", "name"}}, 400, "\"groupby\" is a list of texts, like");
		Refused("/api/models/t.column/read_group", {{"groupby", FJsonDoc::array()}, {"aggregates", {5}}}, 400, "\"aggregates\" is a list of texts");
		Refused("/api/menus/read", {{"data", "YSxi"}}, 404, "there is no 'menus' under /api");
		Refused("/api/models/t.column/write", {{"each", 3}}, 400, "\"each\" is a list of records and what changes on them");
		for (const char* Wrong : {R"([3])", R"([{"id": 1}])", R"([{"id": "1", "values": {}}])", R"([{"id": 1, "values": {}, "more": 1}])", R"([{"id": 1, "valuez": {}}])"})
		{
			Refused("/api/models/t.column/write", {{"each", ParseJson(Wrong)}}, 400, "each of \"each\" is a record and what changes on it");
		}
		// What is exported are the records in sight, unless the archived ones are asked for.
		AsSystem([&](FEnv& Env)
		{
			Base::Create(Env["t.column"], Env.Vals({{"name", "Here"}}));
			Base::Create(Env["t.column"], Env.Vals({{"name", "Away"}, {"active", false}}));
			Env.Commit();
		});
		const auto Rows = [&](const FJsonDoc& More)
		{
			FJsonDoc In = {{"fields", {"name"}}, {"format", "csv"}};
			In.update(More);
			const FRemote Got = AskAs(Root, "POST", "/api/models/t.column/export", In);
			CHECK_EQ(Got.Status, 200);
			return Got.Body.value("rows", -1);
		};
		CHECK_EQ(Rows({{"active_test", true}}), 1);
		CHECK_EQ(Rows(FJsonDoc::object()), 1);
		CHECK_EQ(Rows({{"active_test", false}}), 2);
		// A value that cannot be one is said of its row; the others are told of too.
		const FRemote Import = AskAs(Root, "POST", "/api/models/t.column/import", {{"fields", {"name"}}, {"rows", ParseJson(R"([["good"], ["a\u0000b"]])")}});
		CHECK(Import.Status == 200 && Import.Body["created"] == 1 && Import.Body["failed"] == FJsonDoc::array({1}) && Has(Import.Body["problems"][0]["message"].get<std::string>(), "takes UTF-8 text without zero bytes"));
		std::string ErrorText;
		Server::FServer Http;
		CHECK(Http.Start("127.0.0.1", 0, ErrorText));
		const auto Sized = [&](size_t Megabytes) // somebody logged in: what others may send is less (RemoteTests.cpp)
		{ return Server::Request("127.0.0.1", Http.Port(), "POST", "/api/models/t.column/search", "{}" + std::string(Megabytes * 1024 * 1024 - 2, ' '), Root).Status; };
		CHECK_EQ(Sized(33), 413);
		CHECK_EQ(Sized(32), 200);
	});

	Run("clashes: a request that clashed with somebody else's work is done again, three times at the most, and then told to try again", []
	{
		const std::string Clash = "Somebody else changed the same records at the same time: try again";
		// The work clashes `Clashes` times, found while it changes records or when its changes are kept, and then answers.
		const auto Tries = [&](int Clashes, bool bWhenKept, const std::string& Words, Server::FReply& Got)
		{
			int Done = 0;
			Got = Server::AnswerOrProblem("the work", [&]() -> Server::FReply
			{
				if (++Done > Clashes)
				{
					return Server::Reply(FJsonDoc{{"done", Done}});
				}
				if (bWhenKept)
				{
					throw Server::FProblem{409, Words};
				}
				throw FError(Words);
			});
			return Done;
		};
		Server::FReply Got;
		for (const bool bWhenKept : {false, true})
		{
			CHECK(Tries(0, bWhenKept, Clash, Got) == 1 && Got.Status == 200);
			CHECK(Tries(1, bWhenKept, Clash, Got) == 2 && Got.Status == 200);
			CHECK(Tries(2, bWhenKept, Clash, Got) == 3 && Got.Status == 200 && ParseJson(Got.Body.c_str())["done"] == 3);
			CHECK(Tries(3, bWhenKept, Clash, Got) == 3 && Got.Status == 409 && ParseJson(Got.Body.c_str())["error"]["message"] == Clash); // never a fourth time
			CHECK(Tries(9, bWhenKept, Clash, Got) == 3 && Got.Status == 409);
			CHECK(Tries(1, bWhenKept, "the name is taken", Got) == 1 && Got.Status == (bWhenKept ? 409 : 422)); // any other refusal is answered at once
		}
		CHECK_EQ(ParseJson(Got.Body.c_str())["error"]["message"].get<std::string>(), "the name is taken");
		for (const bool bWhenKept : {false, true})
		{
			Tries(3, bWhenKept, Clash, Got);
			CHECK_EQ(ParseJson(Got.Body.c_str())["error"]["name"].get<std::string>(), "Clash");
		}
		CHECK(!ParseJson(Got.Body.c_str())["error"].contains("details")); // nothing more to say: no details at all
	});
});
