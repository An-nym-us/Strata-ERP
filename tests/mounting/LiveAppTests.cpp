// Changing the apps of a server that runs: a library put into its folder, installed, upgraded to a
// newer file, removed; one built without protections; and people working meanwhile.
#include "Strata/Sdk.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "basics/AppHandles.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "fixtures/CaughtKind.h"
#include "mounting/AppsFolder.h"
#include "mounting/MountedApps.h"
#include "storage/PostgresQuery.h"
#include "worlds/HeardLog.h"
#include "worlds/LoginWorld.h"
#include "worlds/OtherServer.h"

#include "models/ModelClass.h"
#include "models/Registry.h"
#include "mounting/AppBuilds.h"
#include "mounting/AppsTurn.h"
#include "mounting/DeclaredDigest.h"
#include "mounting/OpenDefinition.h"
#include "mounting/Runtime.h"
#include "records/Connections.h"
#include "records/Database.h"
#include "records/Environment.h"
#include "server/Gate.h"
#include "server/ServerAppRoutes.h"
#include "server/ServerJobs.h"
#include "server/ServerReply.h"
#include "storage/PostgresConnection.h"
#include "storage/Store.h"
#include <models/Definitions.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <mutex>
#include <optional>
#include <set>
#include <shared_mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	namespace FileSystem = std::filesystem;

	// An app whose hooks fail when a test says so.
	int GFails = 0;     // the hook (st_hook) that fails now
	int GLosesTurn = 0; // the one in which the database closes the connection that holds the turn to change the apps
	void LoseTurn(Core::IStore& Store)
	{
		const std::string Holder = Store.KeyHolder(Core::TurnKey(Store));
		const std::string Before = "(process ";
		Core::FParams Process;
		Process.Add(Core::FVal::OfInt(std::stoll(Holder.substr(Holder.find(Before) + Before.size()))));
		Core::FPostgresConnection(Program().Postgres).RunPrepared("SELECT pg_terminate_backend($1::bigint::int, 60000)", Process, "ending a connection");
	}
	void Hook(FEnv Env, int Kind)
	{
		Base::Create(Env["ir.config_parameter"], Env.Vals({{"key", "hooked." + std::to_string(Kind)}, {"value", "ran"}}));
		if (GFails == Kind)
		{
			throw FError("this hook fails on purpose");
		}
		if (GLosesTurn == Kind)
		{
			LoseTurn(Core::Owner(Env.Raw())->Store());
		}
	}
	int64_t HookRan(int Kind)
	{
		const Host::FEnvPtr Handle = Host::NewEnv();
		const FEnv Env(Handle.get());
		return Base::SearchCount(Env["ir.config_parameter"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "hooked." + std::to_string(Kind)}});
	}

	FJsonDoc AppIn(const FJsonDoc& Answer, const std::string& Name)
	{
		for (const FJsonDoc& App : Answer["apps"])
		{
			if (App["name"] == Name)
			{
				return App;
			}
		}
		return FJsonDoc::object();
	}
} // namespace

STRATA_STATIC_APP(AppThooked, "thooked", "1.0", "")
{
	App.Model("t.hooked").Field("name", Char());
	App.OnInstall([](FEnv Env)
	{ Hook(Env, ST_HOOK_INSTALL); });
	App.OnUninstall([](FEnv Env)
	{ Hook(Env, ST_HOOK_UNINSTALL); });
}

namespace
{
	// A service of each scope, which count how many of them are made and freed.
	template <int Scope>
	struct TServed
	{
		static inline int Made = 0, Freed = 0;
		int Value = 0;
		TServed() noexcept
		{
			++Made;
		}
		~TServed()
		{
			++Freed;
		}
		TServed(const TServed&) = delete;
		TServed& operator=(const TServed&) = delete;
		TServed(TServed&&) = delete;
		TServed& operator=(TServed&&) = delete;
	};
} // namespace
using FOfRequest = TServed<ST_SCOPE_REQUEST>;
using FOfDatabase = TServed<ST_SCOPE_DATABASE>;
using FOfProcess = TServed<ST_SCOPE_PROCESS>;
STRATA_STATIC_APP(AppTserved, "tserved", "1.0", "")
{
	App.Service<FOfRequest>("t.request", ST_SCOPE_REQUEST).Service<FOfDatabase>("t.database").Service<FOfProcess>("t.process", ST_SCOPE_PROCESS);
}

// A currency of an app's own, for a company to use.
STRATA_STATIC_APP(AppTcoin, "tcoin", "1.0", "")
{
	App.Model("t.coined").Field("name", Char()).Field("worth", Integer().Default(1));
	App.Data("data/coin.xml", R"(<odoo><record id="coin" model="res.currency"><field name="name">TCN</field><field name="symbol">t</field></record></odoo>)");
	App.Data("views/coined.xml", R"(<odoo><record id="coined_form" model="ir.ui.view"><field name="name">t.coined.form</field><field name="model">t.coined</field><field name="arch" type="xml"><form><field name="name" help="100 %(of it"/></form></field></record></odoo>)");
}

// An app that adds a column to another's table and keeps links to its records.
STRATA_STATIC_APP(AppTadds, "tadds", "1.0", "")
{
	App.Model("t.added").Field("name", Char()).Field("partner_ids", Many2many("res.partner").Relation("t_added_partner_rel", "added_id", "partner_id"));
	App.Extend("res.partner").Field("t_rating", Integer()).Field("t_level", Char().Default("new")).Field("t_score", Integer().Default(7));
}

// An app that only wants a column of another's table to be found faster.
STRATA_STATIC_APP(AppTindex, "tindex", "1.0", "")
{
	App.Extend("res.partner").Field("phone", Char().Index());
}

// Two models whose tables and indexed columns give one index name: tclash_order + line_code and
// tclash_order_line + code (tclash_order_line_code_idx).
STRATA_STATIC_APP(AppTclash, "tclash", "1.0", "")
{
	App.Model("tclash.order").Field("line_code", Char().Index());
	App.Model("tclash.order.line").Field("code", Char().Index());
}

// Two models whose unique rules give one name: trclash_order + line_code and trclash_order_line + code.
STRATA_STATIC_APP(AppTrclash, "trclash", "1.0", "")
{
	App.Model("trclash.order").Field("line_code", Char()).Unique("line_code", {"line_code"}, "trclash: an order's line code is taken");
	App.Model("trclash.order.line").Field("code", Char()).Unique("code", {"code"}, "trclash: a line's code is taken");
}

// A relation table whose index gives the name of a model's own index: trelclash_order + line_code and its
// trelclash_order_line + code.
STRATA_STATIC_APP(AppTrelclash, "trelclash", "1.0", "")
{
	App.Model("trelclash.order").Field("line_code", Char().Index());
	App.Model("trelclash.tag").Field("name", Char()).Field("order_ids", Many2many("trelclash.order").Relation("trelclash_order_line", "tag_id", "code"));
}

// The fixture "grown" at its next major version, and an app that was built against the one before.
STRATA_EMPTY_APP(AppNextGrown, "grown", "2.0", "")
STRATA_EMPTY_APP(AppTbuilt, "tbuilt", "1.0", "grown @1.0:00000000000000aa")

// An app that shows who works in a company another way: those who have it as their own.
STRATA_STATIC_APP(AppTstaff, "tstaff", "1.0", "")
{
	App.Extend("res.company").Field("user_ids", One2many("res.users", "company_id"));
}

// An app that keeps the list of apps from being written while a test says so.
struct FKeepModule : TModel<FKeepModule>
{
	STRATA_MODEL_CLASS(FKeepModule)
	static constexpr auto _inherit = "ir.module.module";

	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(FSuper Super, FVals Vals)
	{
		if (GFails == -1)
		{
			throw FError("not written down, on purpose");
		}
		return Super(Vals);
	}
};

struct FKeepCurrency : TModel<FKeepCurrency>
{
	STRATA_MODEL_CLASS(FKeepCurrency)
	static constexpr auto _inherit = "res.currency";

	STRATA_METHOD("unlink", OnUnlink)
	bool OnUnlink_Implementation(FSuper Super)
	{
		if (GFails == -2)
		{
			throw std::runtime_error("a bug, on purpose");
		}
		return Super();
	}
};

STRATA_STATIC_APP(AppTkeepOut, "tkeepout", "1.0", "")
{
	App.Register<FKeepModule, FKeepCurrency>();
}

namespace
{
	// An app that counts how often it is told that the apps are set up (FApp::OnReady).
	int GTimesReady = 0;
} // namespace
STRATA_STATIC_APP(AppTready, "tready", "1.0", "")
{
	App.OnReady([](FEnv) noexcept
	{ ++GTimesReady; });
}

// An app with a page for anybody.
STRATA_STATIC_APP(AppTroutes, "troutes", "1.0", "")
{
	App.Route("/troutes", ST_ROUTE_PUBLIC, [](FEnv, const FRouteRequest&, FRouteReply& Reply)
	{
		Reply.Status = 200;
		Reply.Body = "{}";
	});
}

namespace
{
	FStrings Look()
	{
		FStrings Errors;
		return Host::LookAgain(Errors);
	}
	FRemote Create(const char* Model, const std::string& Values)
	{
		return Post(std::string("/api/models/") + Model + "/create", FJsonDoc{{"values", FJsonDoc::parse(Values)}});
	}
	FJsonDoc Thing(const char* Field)
	{
		return Post("/api/models/grown.thing/search", FJsonDoc{{"fields", {Field}}}).Body.at("records").at(0).at(Field);
	}
	std::string Grow(const FFolder& Folder, const char* File)
	{
		std::string Why;
		Folder.Put(File);
		Look();
		return Host::Upgrade({"grown"}, Why) ? std::string() : Why;
	}
	// The version of an app that runs, and the one that waits: "1.0 < 1.1".
	std::string VersionOf(const std::string& Name)
	{
		for (const Host::FAppInfo& App : Host::Apps())
		{
			if (App.Name == Name)
			{
				return App.Version + (App.Newer.empty() ? "" : " < " + App.Newer);
			}
		}
		return {};
	}

	void UpgradeTests()
	{
		Run("apps: a change of apps that another server of the database made is taken up: taken away, installed, upgraded (318)", [&]
		{
			const FFolder Folder;
			Folder.Put("grown-1.0");
			Look();
			Begin({"grown"});
			// What another server of the same database leaves in it: the list of apps, and the app's own row.
			const auto OtherServerLeaves = [](bool bInstalled, const char* Version, const char* Also = nullptr)
			{
				Core::IStore& Store = Core::TheRuntime().OwningDatabase().Connections.LiveSchema(); // in memory there is no other way in
				std::vector<std::string> Apps = Store.LoadApps();
				std::erase(Apps, "grown");
				std::erase(Apps, "ghost");
				std::set<std::string> Now(Apps.begin(), Apps.end());
				if (bInstalled)
				{
					Now.insert("grown");
				}
				if (Also)
				{
					Now.insert(Also);
				}
				Store.SaveApps(Now);
				Store.KeepAppBuild("grown", ""); // as from before these notes: every version here is another build
				Core::FStoreTerm Grown;
				Grown.Column = "name";
				Grown.OperatorCode = ST_EQ;
				Grown.Value = Core::FVal::OfStr("grown");
				Store.Update("ir_module_module", Store.Search("ir_module_module", {Grown}, {}),
				             Core::FRow{{"state", Core::FVal::OfStr(bInstalled ? "installed" : "uninstalled")}, {"latest_version", Core::FVal::OfStr(Version)}});
			};
			const auto Follow = []
			{
				std::string Problems;
				Server::FollowOtherServers(Problems);
				return Problems.empty() ? std::string() : "refused: " + Problems;
			};
			const auto Reads = [](const char* Field)
			{ return Post("/api/models/grown.thing/search", FJsonDoc{{"fields", {Field}}}).Status == 200; };
			const auto Runs = [&]
			{ return Reads("name"); };
			const auto Installed = [](const char* App)
			{
				const std::vector<std::string> Apps = Host::Installed();
				return std::ranges::find(Apps, App) != Apps.end();
			};
			CHECK(Follow().empty() && Runs()); // nothing changed, nothing done

			// A change is taken up behind the shut gate once the requests at work have ended, and a look that finds none
			// waits for none (479).
			std::optional<Server::FInside> Request(std::in_place, Server::Gate());
			Server::SetGatePatience(1500);
			CHECK(Follow().empty());
			OtherServerLeaves(false, "1.0");
			Server::SetGatePatience(240'000); // far more than the waiting below takes, also on a computer that has much else to do
			std::atomic<bool> bFollowed = false;
			std::string Followed;
			std::thread Planner([&]
			{
				Followed = Follow();
				bFollowed = true;
			});
			CHECK(Becomes([]
			{ return Server::IsChangeWaiting(); }));
			CHECK(!bFollowed && Installed("grown"));
			Request.reset();
			Planner.join();
			Server::SetGatePatience(Server::GatePatience);
			CHECK(Followed.empty() && !Runs());
			CHECK(!Installed("grown"));

			OtherServerLeaves(true, "1.0");
			CHECK(Follow().empty() && Runs());
			CHECK(Installed("grown"));

			OtherServerLeaves(true, ""); // a version the database does not know is no upgrade
			CHECK(Follow().empty() && VersionOf("grown") == "1.0");
			OtherServerLeaves(true, "1.0", "ghost"); // installed there, with no library here
			CHECK(Has(Follow(), "app 'ghost' is installed in the database, and this server has no library of it"));
			// Its classes and rules are not the database's: nobody is answered, a stranger neither, and none is told why (531).
			for (const char* Path : {"/api/models/grown.thing/search", "/api/session", "/api/apps/look", "/open/x", "/elsewhere", "/api/mcp"})
			{
				const FRemote Refused = Post(Path);
				CHECK_EQ(Path + std::string(" ") + std::to_string(Refused.Status), Path + std::string(" 503"));
				CHECK(Refused.Body["error"].value("name", "") == "busy" && !Has(Refused.Body.dump(), "ghost"));
			}
			CHECK(Follow().empty() && !Runs()); // said once, and still so
			OtherServerLeaves(true, "1.0");
			CHECK(Follow().empty() && Runs()); // the database is as this server has it: it goes on by itself

			// Upgraded elsewhere: the newer library put beside this server takes over, with its new fields; one at another
			// version than the database's is refused, and so is none.
			Folder.Put("grown-1.1");
			OtherServerLeaves(true, "1.1", "ghost"); // and one of the two is still not here: the newer library waits
			CHECK(Has(Follow(), "app 'ghost'") && VersionOf("grown") == "1.0 < 1.1" && !Runs());
			OtherServerLeaves(true, "1.1");
			// Its upgrade made the columns: whoever follows makes none.
			Core::TheRuntime().OwningDatabase().Connections.LiveSchema().EnsureTable("grown_thing", {Core::FColumnSpec{.Name = "pieces", .Type = ST_F_INT, .bRequired = false, .Digits = -1, .Formerly = {}}, Core::FColumnSpec{.Name = "mood", .Type = ST_F_CHAR, .bRequired = false, .Digits = -1, .Formerly = {}}});
			CHECK(!Runs()); // until it has looked again
			CHECK(Follow().empty());
			CHECK_EQ(VersionOf("grown"), std::string("1.1"));
			CHECK(Reads("pieces"));
			// Nor is one taken that this server's list of allowed libraries does not name, or that is another build than the one the
			// database was set up with.
			const FileSystem::path List = OwnTempPath("allowed");
			std::ofstream(List) << ""; // it names none
			Host::LoadOnlyListed(Core::Utf8Of(List));
			Folder.Put("grown-1.2");
			OtherServerLeaves(true, "1.2");
			CHECK(Has(Follow(), "app 'grown' is at version 1.2 in the database, and this server has 1.1") && VersionOf("grown") == "1.1");
			Host::LoadOnlyListed("");
			FileSystem::remove(List);
			Core::TheRuntime().OwningDatabase().Connections.LiveSchema().KeepAppBuild("grown", std::string(Core::BuildDigits, 'a'));
			CHECK(Has(Follow(), "app 'grown' of this server is another build than another server of the database set it up with since") && VersionOf("grown") == "1.1 < 1.2");
			OtherServerLeaves(true, "9.0");
			CHECK(Has(Follow(), "app 'grown' is at version 9.0 in the database, and this server has 1.1"));
			CHECK(!Runs() && VersionOf("grown") == "1.1 < 1.2");
			OtherServerLeaves(true, "1.1");
			std::string Why;
			CHECK(Host::Close(Why));
			CHECK(Follow().empty()); // no database open: nothing to take up
			Core::NoteLeftBehind(true);
			CHECK(!Core::IsLeftBehind()); // nor is a server behind a database it has not open
		});

		Run("apps: another server's change of the classes is seen by their number alone, and what this one changes it knows itself", [&]
		{
			const FFolder Folder;
			Folder.Put("grown-1.0");
			Look();
			Begin({"grown"});
			const auto Database = []() -> Core::FDatabase&
			{ return Core::TheRuntime().OwningDatabase(); };
			const auto Stored = [&]
			{ return Database().Connections.LiveSchema().ClassesNumberNow(); };
			const auto Known = [&]
			{ return Database().ModelRegistry->NumberInDatabase(); };
			std::string Why;
			const int64_t First = Stored();
			CHECK_EQ(Known(), First);
			CHECK(!Core::LookAtStoredApps().bOther);

			// Another server changed what an app declares: the apps are the same, and so are their versions and builds.
			Core::IStore& Other = Database().Connections.LiveSchema();
			Other.Begin();
			const int64_t Second = Other.NewClassesNumber("");
			Other.Commit();
			CHECK(Core::LookAtStoredApps().bOther);
			const uint64_t Before = Database().ModelRegistry->SerialNumber();
			CHECK(Host::FollowStoredApps(Why) && Why.empty());
			CHECK_EQ(Known(), Second);
			CHECK_EQ(Stored(), Second); // whoever follows changes nothing itself
			CHECK(Database().ModelRegistry->SerialNumber() != Before);
			CHECK(!Core::LookAtStoredApps().bOther);

			CHECK(Host::Uninstall("grown", Why));
			const int64_t Third = Stored();
			CHECK(Third != Second);
			CHECK_EQ(Known(), Third);
			CHECK(!Core::LookAtStoredApps().bOther);
		});

		Run("apps: requests are answered while a library turns up, and wait for the list of apps while it is written (479)", [&]
		{
			const FFolder Folder;
			Begin({"troutes"});
			CHECK(Server::AnswersAppRoute("/troutes") && !Server::AnswersAppRoute("/nobodys"));
			// What the thread sanitizer reads: the apps are gone through for strangers' requests as libraries are added to them.
			std::atomic<bool> bDone = false;
			std::atomic<int> Asked = 0;
			std::atomic<int> Wrong = 0;
			std::vector<std::thread> Strangers;
			Strangers.reserve(3);
			for (int One = 0; One < 3; ++One)
			{
				Strangers.emplace_back([&]
				{
					while (!bDone)
					{
						Wrong += Server::Handle("GET", "/troutes", "", {}).Status == 404;
						++Asked;
					}
				});
			}
			for (const char* File : {"grown-1.0", "leaf-1.0", "grown-1.1", "leaf-1.1"})
			{
				const int Before = Asked;
				CHECK(Becomes([&]() noexcept
				{ return Asked > Before + 3; })); // they are at it
				Folder.Put(File);
				Look();
			}
			bDone = true;
			for (std::thread& One : Strangers)
			{
				One.join();
			}
			CHECK_EQ(VersionOf("grown"), std::string("1.1"));
			CHECK_EQ(Wrong.load(), 0);
			// The same seen without the sanitizer: while somebody writes the list nobody reads it, however long one waits.
			std::unique_lock<std::shared_mutex> Writing(Core::TheRuntime().Mutex);
			std::atomic<bool> bRead = false;
			std::thread Reader([&]
			{ bRead = Server::AnswersAppRoute("/troutes"); });
			std::this_thread::sleep_for(std::chrono::milliseconds(300));
			CHECK(!bRead);
			Writing.unlock();
			Reader.join();
			CHECK(bRead);
		});

		Run("apps: a server that serves waits some seconds for another that changes the apps, says so, and has changed nothing", [&]
		{
			FLoginWorld const World;
			const Server::FHeaders Root = LogIn("admin", AdminPw);
			const auto Upgrade = [&]
			{ return AskAs(Root, "POST", "/api/apps/base/upgrade", FJsonDoc::object()); };
			Core::FConnections& Connections = Core::TheRuntime().OwningDatabase().Connections;
			std::optional<Core::FAppsTurn> Held(std::in_place, Connections); // on a connection of its own, as another server's
			const FRemote Refused = Upgrade();
			CHECK(Refused.Status == 422 && Has(Refused.Error(), "another server of this database is changing its apps now, so nothing was done here: try again in a moment"));
			{
				const Core::FTurnPatience None(std::chrono::milliseconds(0));
				CHECK_ERROR("is changing its apps now", std::ignore = Core::FAppsTurn{Connections});
			}
			std::thread Other([&]
			{
				std::this_thread::sleep_for(std::chrono::seconds(1));
				Held.reset();
			});
			{ // the patience of a thread ends with what asked for it
				const Core::FAppsTurn Waited(Connections);
			}
			Other.join();
			CHECK_EQ(Upgrade().Status, 200);
		});

		Run("apps: an upgrade loses no value: not when it fails, and not before its steps have read it", [&]
		{
			const FFolder Folder;
			Folder.Put("grown-1.0");
			Look();
			Begin({"grown"});
			CHECK_EQ(Create("grown.thing", R"({"name": "one", "note": "typed by hand", "guess": 9})").Status, 200);
			CHECK_EQ(Create("grown.first", R"({"rest": 1})").Status, 200);
			CHECK_EQ(Grow(Folder, "grown-1.1"), std::string());
			CHECK_EQ(Thing("loud"), "one!");                                                                                           // a new stored field is worked out for the records there are
			CHECK_EQ(Thing("pieces"), 5);                                                                                              // a new field's default too
			CHECK_EQ(Thing("mood"), "calm");                                                                                           // it would have kept what an older name held, but nothing was called so
			CHECK(Post("/api/models/grown.first/search", FJsonDoc{{"fields", {"one"}}}).Body.at("records").at(0).at("one").is_null()); // empty before, under its older name
			CHECK_EQ(Thing("title"), "one");
			CHECK_EQ(Thing("estimate"), 9); // somebody's own, under the older name
			CHECK_EQ(Host::Translate("fr", "Grown", "Thing", "Grown thing"), std::string("Chose grandie"));
			CHECK(Has(Grow(Folder, "grown-1.2"), "this step fails on purpose"));
			CHECK_EQ(Thing("note"), "typed by hand");
			CHECK_EQ(Host::Translate("fr", "Grown", "Thing", "Grown thing"), std::string("Chose grandie")); // the version that goes on keeps its texts
			CHECK_EQ(Grow(Folder, "grown-1.3"), std::string());
			CHECK_EQ(Thing("kept"), "typed by hand");
			CHECK_EQ(Thing("note"), "worked out");
			CHECK_EQ(Thing("title"), "one of 7"); // worked out of more than before, by a method of the same name
			AsSystem([](FEnv& Env)                // set up as a new app once, however often it was upgraded
			{ CHECK_EQ(std::string(Base::Search(Env["ir.config_parameter"], FDomain{{"key", ST_EQ, "grown.installed"}}).Get("value").AsStr()), std::string("1")); });
		});

		Run("apps: a renamed field keeps what it held, also when the upgrade that renames it fails once", [&]
		{
			const FFolder Folder;
			Folder.Put("grown-1.0");
			Look();
			Begin({"grown"});
			const st_id One = Create("grown.thing", R"({"name": "one", "word": "typed by hand"})").Body.at("id");
			const st_id Two = Create("grown.thing", R"({"name": "two"})").Body.at("id");
			CHECK(Has(Grow(Folder, "grown-1.2"), "this step fails on purpose"));
			CHECK_EQ(Thing("word"), "typed by hand");
			CHECK_EQ(Post("/api/models/grown.thing/write", FJsonDoc{{"ids", {One}}, {"values", {{"word", "typed again"}}}}).Status, 200); // the older version goes on
			CHECK_EQ(Grow(Folder, "grown-1.3"), std::string());
			const FJsonDoc Kept = Post("/api/models/grown.thing/read", FJsonDoc{{"ids", {One, Two}}, {"fields", {"saying"}}}).Body.at("records");
			CHECK_EQ(Kept[0]["saying"], "typed again");
			CHECK(Kept[1]["saying"].is_null()); // it was there before, empty: the default is for new fields
			AsSystem([&](FEnv& Env) {           // the old column is gone, and what is saved from now on goes to the new one
				const auto IsThere = [&](const char* Column)
				{
					try
					{
						return !Core::Owner(Env.Raw())->Store().Read("grown_thing", {One}, {Column}).at(0).at(0).IsNull();
					}
					catch (const std::exception&)
					{
						return false; // PostgreSQL knows no such column
					}
				};
				CHECK(IsThere("saying") && !IsThere("word"));
				Env.Rollback();
				// As a crash between the change and taking the old column away leaves them: both there, the old one stale (F4).
				Core::IStore& Store = Core::Owner(Env.Raw())->Store();
				Store.EnsureTable("grown_thing", {Core::FColumnSpec{.Name = "word", .Type = ST_F_CHAR, .bRequired = false, .Digits = -1, .Formerly = {}}});
				Base::Write(Env["grown.thing"].Browse({One}), Env.Vals({{"saying", "new"}}));
				Store.Update("grown_thing", {One}, {{"word", Core::FVal::OfStr("stale")}});
				Store.NoteMovesDone({{.Table = "grown_thing", .From = "word", .To = "saying"}});
				Env.Commit();
				std::string Why;
				CHECK(Host::Upgrade({"grown"}, Why));
			});
			CHECK_EQ(Thing("saying"), "new");
		});

		Run("apps: the files, the counter and what is written about a renamed field go on under its new name, and are found by the old one until its column is gone", [&]
		{
			const FFolder Folder;
			Folder.Put("grown-1.0");
			FLoginWorld const World;
			Look();
			CHECK(Install({"grown"}));
			const Server::FHeaders Root = LogIn("admin", AdminPw);
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const auto NewFile = [](FEnv& Env)
			{ return Base::Create(Env["ir.attachment"], Env.Vals({{"name", "a paper"}, {"ready", true}})).Id(); };
			const auto Finds = [](const Server::FHeaders& Who, st_id File)
			{ return AskAs(Who, "GET", "/api/files/" + std::to_string(File)).Status == 200; };
			const auto NamedIn = [](st_id File)
			{
				std::string Name;
				AsSystem([&](FEnv& Env)
				{ Name = Env["ir.attachment"].Browse({File}).Get("res_field").AsStr(); });
				return Name;
			};
			const auto NextOf = [](const char* Field)
			{
				int64_t Number = 0;
				AsSystem([&](FEnv& Env)
				{ Number = Base::Search(Env["grown.thing"], FDomain()).TakeNumberBeside(Field); });
				return Number;
			};
			// Saves the partner with this file in this field.
			st_id Partner = 0;
			const auto Save = [&](const char* Field, st_id File)
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Env["res.partner"].Browse({Partner}), Env.Vals({{Field, FValue::Ref(File)}}));
					Env.Commit();
				});
			};
			st_id Paper = 0;
			st_id Other = 0;
			st_id Second = 0;
			st_id Remark = 0;
			AsSystem([&](FEnv& Env)
			{
				Paper = NewFile(Env);
				Other = NewFile(Env);
				Second = NewFile(Env);
				Partner = Base::Create(Env["res.partner"], Env.Vals({{"name", "Papers"}, {"grown_paper", FValue::Ref(Paper)}, {"grown_other", FValue::Ref(Other)}})).Id();
				Base::Create(Env["grown.thing"], Env.Vals({{"name", "one"}, {"next", 10}}));
				Remark = Base::Create(Env["grown.remark"], Env.Vals({{"partner_id", FValue::Ref(Partner)}, {"about", "grown_paper"}})).Id();
				Base::Create(Env["grown.remark"], Env.Vals({{"partner_id", FValue::Ref(Partner)}, {"about", "grown_other"}}));
				Base::Create(Env["grown.remark"], Env.Vals({{"partner_id", FValue::Ref(Partner)}}));
				Env.Commit();
			});
			// How many remarks somebody sees: one is about a field for some only, one about a field for all, one about none.
			const auto Remarks = [](const Server::FHeaders& Who)
			{ return On(Who, "grown.remark", "search", FJsonDoc{{"fields", {"about"}}}).Body.at("records").size(); };
			CHECK(Remarks(Root) == 3 && Remarks(Sal) == 2);
			PutRaw("grown_remark", Remark, "about", "grown_scan"); // as a server of the later build calls it
			// Nobody is shown every field of a contact, and nothing here says which of them this is: it is told to none.
			CHECK(Remarks(Root) == 2 && Remarks(Sal) == 2);
			PutRaw("grown_remark", Remark, "about", "grown_paper");
			CHECK_EQ(NextOf("next"), 10);
			CHECK_EQ(NextOf("next"), 11);
			CHECK(Finds(Root, Paper) && !Finds(Sal, Paper) && Finds(Sal, Other)); // the field is for some only
			const auto NoteMove = [&](const char* From, const char* To)
			{
				AsSystem([&](FEnv& Env)
				{
					Core::Owner(Env.Raw())->Store().NoteMovesDone({{.Table = "res_partner", .From = From, .To = To}});
					Env.Commit();
				});
				PutRaw("ir_attachment", Paper, "res_field", To);
			};
			PutRaw("ir_attachment", Paper, "res_field", "grown_scan"); // a name nothing leads to
			CHECK(!Finds(Root, Paper));
			NoteMove("grown_paper", "grown_scan"); // as a server of this build finds it once another has made the change
			CHECK(Finds(Root, Paper) && !Finds(Sal, Paper));
			NoteMove("grown_scan", "grown_paper");

			CHECK(Has(Grow(Folder, "grown-1.2"), "this step fails on purpose"));
			CHECK(NamedIn(Paper) == "grown_paper" && Finds(Root, Paper));
			CHECK_EQ(NextOf("next"), 12);
			CHECK_EQ(Grow(Folder, "grown-1.3"), std::string());
			CHECK(NamedIn(Paper) == "grown_scan" && NamedIn(Other) == "grown_other");
			CHECK(Finds(Root, Paper) && !Finds(Sal, Paper) && Finds(Sal, Other));
			CHECK_EQ(NextOf("following"), 13);
			CHECK_EQ(On(Root, "grown.remark", "read", FJsonDoc{{"ids", {Remark}}, {"fields", {"about"}}}).Body.at("records").at(0).at("about"), "grown_scan");
			CHECK(Remarks(Root) == 3 && Remarks(Sal) == 2);
			PutRaw("grown_remark", Remark, "about", "grown_paper"); // as a server of the build before writes it
			CHECK(Remarks(Root) == 3 && Remarks(Sal) == 2);

			// What a server that still runs the build before writes: seen by the same people, kept with the record, and let go.
			PutRaw("ir_attachment", Paper, "res_field", "grown_paper");
			CHECK(Finds(Root, Paper) && !Finds(Sal, Paper));
			Save("grown_scan", Paper);
			CHECK(Finds(Root, Paper) && Finds(Sal, Other));
			Save("grown_scan", Second);
			CHECK(!Finds(Root, Paper) && NamedIn(Second) == "grown_scan" && Finds(Sal, Other));

			// Its last ones are renamed as the column goes, here one that was left behind.
			PutRaw("ir_attachment", Second, "res_field", "grown_paper");
			Core::FDatabase& Database = Core::TheRuntime().OwningDatabase();
			Core::IStore& Store = Database.Connections.LiveSchema();
			Store.EnsureTable("res_partner", {Core::FColumnSpec{.Name = "grown_paper", .Type = ST_F_MANY2ONE, .bRequired = false, .Digits = -1, .Formerly = {}}});
			Store.Begin();
			Store.NoteMovesDone({{.Table = "res_partner", .From = "grown_paper", .To = "grown_scan"}});
			Store.Commit();
			Core::FColumnWork Columns;
			Database.Rebuild(std::set<std::string>(Database.Installed), Columns);
			CHECK_EQ(NamedIn(Second), "grown_paper");
			Database.FinishMoves(Columns.Moved, true);
			CHECK_EQ(NamedIn(Second), "grown_scan");
			CHECK_EQ(NamedIn(Other), "grown_other");

			// The app goes, and with its fields all their files.
			PutRaw("ir_attachment", Second, "res_field", "grown_paper");
			std::string Why;
			CHECK(Host::Uninstall("grown", Why));
			AsSystem([&](FEnv& Env)
			{ CHECK(Env["ir.attachment"].Browse({Second, Other}).Exists().IsEmpty()); });
		});

		Run("apps: a change of apps whose turn was lost on the way is taken back, as another server may have begun", [&]
		{
			if (!OnPostgres())
			{
				Skip("only a database of its own closes a connection");
				return;
			}
			const char* const Lost = "the database closed the connection that kept other servers from changing the apps meanwhile, so nothing was changed: try again";
			const auto IsInstalled = []
			{
				const std::vector<std::string> Apps = Host::Installed();
				return std::ranges::find(Apps, "thooked") != Apps.end();
			};
			Begin({});
			std::string Why;
			GLosesTurn = ST_HOOK_INSTALL;
			CHECK(!Host::Install({"thooked"}, Why) && Has(Why, Lost));
			CHECK(!IsInstalled() && HookRan(ST_HOOK_INSTALL) == 0);
			GLosesTurn = 0;
			CHECK(Host::Install({"thooked"}, Why) && IsInstalled());
			GLosesTurn = ST_HOOK_UNINSTALL;
			CHECK(!Host::Uninstall("thooked", Why) && Has(Why, Lost));
			CHECK(IsInstalled() && HookRan(ST_HOOK_UNINSTALL) == 0);
			GLosesTurn = 0;
			CHECK(Host::Uninstall("thooked", Why) && !IsInstalled());
		});

		Run("apps: an error of each of the five kinds is caught as its class by the app that threw it, by one it came to through the host, and by the host", [&]
		{
			constexpr TMethod<std::string_view(std::string_view)> Refuses{"t_refuses"};
			const auto Ask = [&](const std::string& Whose, uint32_t Kind)
			{
				const Host::FEnvPtr Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				return std::string(Refuses(Env["grown.refusal"], Whose + " " + std::to_string(Kind)));
			};
			const auto AskAll = [&]
			{
				for (const uint32_t Kind : {uint32_t{ST_ERROR_REFUSAL}, uint32_t{ST_ERROR_ACCESS}, uint32_t{ST_ERROR_FAULT}, uint32_t{ST_ERROR_INVALID}, uint32_t{ST_ERROR_MISSING}})
				{
					const std::string ForOthers = std::to_string(Kind) + " refused in the app, for whoever called it";
					CHECK_EQ(Ask("own", Kind), std::to_string(Kind) + " refused in the app, in words too long for a text to hold in itself");
					CHECK_EQ(Ask("passed", Kind), ForOthers);
					CHECK_EQ(Caught([&]
					{ Ask("throws", Kind); }),
					         ForOthers);
				}
				CHECK_EQ(Ask("host", 0), std::to_string(uint32_t{ST_ERROR_MISSING}) + " record grown.thing(999999) does not exist");
			};
			const FFolder Folder;
			Folder.Put("grown-1.0");
			Look();
			Begin({"grown"});
			AskAll();
			std::string Why;
			CHECK(Host::Uninstall("grown", Why) && Install({"grown"}));
			AskAll();
			CHECK_EQ(Grow(Folder, "grown-1.1"), std::string()); // another library, with classes of its own
			AskAll();
		});

		Run("apps: an upgrade over several versions runs their steps the oldest first, in whatever order the app declares them", [&]
		{
			const FFolder Folder;
			Folder.Put("grown-1.0");
			Look();
			Begin({"grown"});
			CHECK_EQ(Create("grown.thing", R"({"name": "one", "note": "typed by hand"})").Status, 200);
			CHECK_EQ(Grow(Folder, "grown-1.3"), std::string());
			CHECK_EQ(Thing("kept"), "typed by hand");
		});

		Run("apps: a newer version found when the server starts is taken, and its new stored fields are worked out", [&]
		{
			const std::string Storage = Program().Postgres.empty() ? std::string("memory:grown") : FreshSchema("Grown Up"); // capitals and a space: kept as they are
			std::string Why;
			const FFolder Folder;
			Folder.Put("grown-1.0");
			Look();
			Host::Close(Why);
			CHECK(Host::Open(Storage, Why) && Install({"grown", "tcoin"}));
			{
				const Host::FEnvPtr Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				Base::Create(Env["grown.thing"], Env.Vals({{"name", "one"}}));
				Base::Create(Env["grown.heir"], Env.Vals({{"name", "heir"}}));
				Base::Create(Env["t.coined"], Env.Vals({{"name", "worthless"}, {"worth", FValue()}}));
				Env.Commit();
			}
			CHECK(Host::Close(Why));
			Folder.Put("grown-1.1");
			CHECK_EQ(Look(), (FStrings{"grown"}));
			CHECK(Host::Open(Storage, Why));
			{
				const Host::FEnvPtr Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				const FRecordset One = Base::Search(Env["grown.thing"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "one"}});
				CHECK(One.Get("loud").AsStr() == "one!" && One.Get("size").AsInt() == 7);
				CHECK_EQ(One.Get("pieces").AsInt(), int64_t{5});
				CHECK(Base::Search(Env["grown.heir"], FDomain()).Get("pieces").AsInt() == 5); // kept on the record it belongs to
				CHECK(Base::Search(Env["t.coined"], FDomain()).Get("worth").IsNull());        // emptied by hand in an app that is no newer
			}
			CHECK(Host::Close(Why));
		});

		Run("apps: new stored fields of a table larger than what may be held in memory are worked out a batch at a time", [&]
		{
			constexpr size_t Many = 20500; // two whole batches and a part of one
			const std::string Long(1000, 'x');
			const FFolder Folder;
			Folder.Put("grown-1.0");
			Look();
			Begin({"grown"});
			{
				const Host::FEnvPtr Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				std::vector<FVals> Things;
				Things.reserve(Many);
				for (size_t Index = 0; Index < Many; ++Index)
				{
					Things.push_back(Env.Vals({{"name", Long + std::to_string(Index)}}));
				}
				Env["grown.thing"].CreateMany(Things);
				Base::Create(Env["grown.heir"], Env.Vals({{"name", "heir"}}));
				Env.Commit();
			}
			Host::SetMemoryLimit(45); // all of them in one go take more, a batch does not
			const std::string Told = Grow(Folder, "grown-1.1");
			Host::SetMemoryLimit(0);
			CHECK_EQ(Told, std::string());
			const Host::FEnvPtr Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			for (const size_t Index : {size_t{0}, size_t{9999}, size_t{10000}, size_t{19999}, size_t{20000}, Many - 1})
			{
				const std::string Name = Long + std::to_string(Index);
				const FRecordset One = Base::Search(Env["grown.thing"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = Name}});
				CHECK_EQ(std::string(One.Get("loud").AsStr()), Name + "!");
				CHECK_EQ(std::string(One.Get("title").AsStr()), Name);
			}
			CHECK_EQ(Base::SearchCount(Env["grown.thing"], FDomain{{.Field = "loud", .OperatorCode = ST_EQ, .Value = FValue()}}), int64_t{0});
			CHECK(Base::Search(Env["grown.heir"], FDomain()).Get("heard").AsStr() == "heir!?");                                                                        // after what it is worked out from
			CHECK_EQ(Base::SearchCount(Env["grown.thing"], FDomain{{.Field = "pieces", .OperatorCode = ST_EQ, .Value = int64_t{5}}}), static_cast<int64_t>(Many) + 1); // a default as well, also of the one the heir was made with
		});

		Run("apps: after an upgrade the new version's service and rules are used, and an app that left leaves none", [&]
		{
			const FFolder Folder;
			Folder.Put("grown-1.0");
			Look();
			Begin({"contacts", "grown"});
			const auto Served = []
			{ return Post("/api/models/grown.thing/call/t_served", FJsonDoc::object()).Body.at("result"); };
			CHECK_EQ(Served(), 1);
			CHECK(Has(Create("grown.thing", R"({"name": "first"})").Error(), "That name is not allowed in this version"));
			const FRemote Second = Create("grown.thing", R"({"name": "second"})");
			CHECK_EQ(Second.Status, 200);
			const std::string Told = Grow(Folder, "grown-1.1");
			CHECK(Has(Told, "grown_thing_named")); // a record that breaks the new rule stops the upgrade
			CHECK_EQ(Served(), 1);
			CHECK(Has(Create("grown.thing", R"({"name": "first"})").Error(), "That name is not allowed in this version"));
			CHECK_EQ(Post("/api/models/grown.thing/write", FJsonDoc{{"ids", {Second.Body["id"]}}, {"values", {{"name", "third"}}}}).Status, 200);
			std::string Why;
			CHECK(Host::Upgrade({"grown"}, Why));
			CHECK_EQ(Served(), 2);
			CHECK_EQ(Create("grown.thing", R"({"name": "first"})").Status, 200);
			CHECK(Has(Create("grown.thing", R"({"name": "second"})").Error(), "That name is not allowed in this version"));

			CHECK(Has(Create("res.partner", R"({"name": "Grown out"})").Error(), "Not that name while grown is installed"));
			CHECK(Host::Uninstall("grown", Why));
			CHECK_EQ(Create("res.partner", R"({"name": "Grown out"})").Status, 200);
		});

		Run("apps: a version that declares a method differently waits for the server to start again, and then is the one that runs", [&]
		{
			const FFolder Folder;
			Folder.Put("grown-1.0");
			Look();
			Begin({"grown"});
			Folder.Put("grown-1.4");
			FStrings Errors;
			CHECK_EQ(Host::LookAgain(Errors), FStrings{});
			CHECK(Errors.size() == 1 && Has(Errors.at(0), "Version 1.0 goes on; a version that declares a method differently is taken when the server starts again"));
			CHECK_EQ(Post("/api/models/grown.thing/call/t_step", FJsonDoc::object()).Body.at("result"), 1);
			CHECK_EQ(Core::MethodFind(Core::MakePermanentName("t_fresh")), 0U); // a corrected build may declare what was new in it otherwise
		});
		Run("apps: a refused library takes back the methods it declared and none another thread declared meanwhile; a number is given once", []
		{
			using namespace Core;
			const st_name Mine = MakePermanentName("t_declared_by_the_refused");
			const st_name Theirs = MakePermanentName("t_declared_meanwhile");
			uint32_t MineId = 0;
			uint32_t TheirsId = 0;
			{
				FMethodsDeclaredHere Declared;
				MineId = MethodId(Mine, 7);
				CHECK(DeclareMethod(MineId));
				std::thread([&]
				{
					TheirsId = MethodId(Theirs, 8);
					CHECK(DeclareMethod(TheirsId));
				}).join();
				Declared.TakeBack();
			}
			CHECK(MineId != 0 && TheirsId == MineId + 1);
			CHECK_EQ(MethodFind(Mine), 0U);
			CHECK(MethodFind(Theirs) == TheirsId && MethodSig(TheirsId) == 8 && IsSameName(MethodName(TheirsId), Theirs));
			const uint32_t Again = MethodId(Mine, 9);
			CHECK(Again > TheirsId && DeclareMethod(Again) && MethodFind(Mine) == Again && MethodSig(Again) == 9);
			CHECK(!DeclareMethod(MineId)); // the name means another method now
		});
		Run("apps: a method a refused library took back is declared again under the number its key kept", []
		{
			using namespace Core;
			static constexpr TMethod<void()> Kept{"t_declared_twice"};
			const uint32_t First = Kept.Numbers().Method;
			{
				FMethodsDeclaredHere Declared;
				const TMethod<void()> New{"t_declared_and_refused"};
				const uint32_t Number = New.Numbers().Method;
				CHECK(DeclareMethod(Number)); // still there
				Declared.TakeBack();
				CHECK_EQ(MethodFind(New.Numbers().Name), 0U);
				CHECK(DeclareMethod(Number));
				CHECK(MethodFind(New.Numbers().Name) == Number && MethodSig(Number) == Detail::Signature<void>());
				Declared.TakeBack(); // noted once more
				CHECK_EQ(MethodId(New.Numbers().Name, Detail::Signature<void>()), Number);
			}
			CHECK(DeclareMethod(First) && MethodFind(Kept.Numbers().Name) == First);
			CHECK(!DeclareMethod(0) && !DeclareMethod(MethodCount() + 1));
		});
		Run("apps: what an app gives that cannot be kept refuses it, and nothing is thrown back into its library", []
		{
			Core::FAppDef App;
			App.Name = "tthrown";
			const Core::FOpenDefinition Open(App, Core::FOpenDefinition::EAsked::Code);
			const st_host_api& Api = Core::FRuntime::AppApi();
			auto* const Raw = Core::AppSide<st_appdef>(&App);
			st_modeldef* const Model = Api.def_model(Raw, Core::MakePermanentName("t.thrown"), 0);
			Api.def_constraint(Model, ST_C_UNIQUE, Core::MakePermanentName("too_long"), nullptr, 0, nullptr, "x", UINT64_MAX); // a length no text has
			CHECK(Has(App.Error, "a definition it gave could not be kept: "));
			const std::string First = App.Error;
			Api.def_data(Raw, "data/x.xml", UINT64_MAX, "", 0);
			CHECK_EQ(App.Error, First); // the first reason is the one said
			CHECK(App.Models.size() == 1 && App.Models.at(0).Constraints.empty() && App.Data.empty());
			// A rule of no kind there is, and a unique one among some records only: refused, each with its reason.
			const st_name Field = Core::MakePermanentName("name");
			const st_term Some{.field = Field, .op = ST_EQ, .value = Detail::NoValue()};
			const st_domain Among{.terms = &Some, .n = 1, .limit = 0, .offset = 0, .norder = 0, .order = nullptr};
			for (const auto& [Kind, Over, Reason] : {std::tuple<uint32_t, const st_domain*, const char*>{0U, nullptr, "a rule of a kind there is none of"},
			                                         {ST_C_UNIQUE_KEY + 1U, nullptr, "a rule of a kind there is none of"},
			                                         {ST_C_UNIQUE, &Among, "not among some"},
			                                         {ST_C_UNIQUE_KEY, &Among, "not among some"}})
			{
				Core::FAppDef Other;
				Other.Name = "tkinds";
				const Core::FOpenDefinition Inner(Other, Core::FOpenDefinition::EAsked::Code);
				st_modeldef* const Declared = Api.def_model(Core::AppSide<st_appdef>(&Other), Core::MakePermanentName("t.kinds"), 0);
				Api.def_constraint(Declared, Kind, Core::MakePermanentName("k"), &Field, 1, Over, "", 0);
				CHECK(Has(Other.Error, Reason));
				CHECK(Other.Models.size() == 1 && Other.Models.at(0).Constraints.empty());
			}
			// The kinds there are, an index among some records too, are kept.
			Core::FAppDef Kept;
			Kept.Name = "tkept";
			const Core::FOpenDefinition Last(Kept, Core::FOpenDefinition::EAsked::Code);
			st_modeldef* const KeptModel = Api.def_model(Core::AppSide<st_appdef>(&Kept), Core::MakePermanentName("t.kept"), 0);
			for (const uint32_t Kind : {uint32_t{ST_C_UNIQUE}, uint32_t{ST_C_UNIQUE_KEY}, uint32_t{ST_C_INDEX}})
			{
				Api.def_constraint(KeptModel, Kind, Core::MakePermanentName("k"), &Field, 1, Kind == ST_C_INDEX ? &Among : nullptr, "", 0);
			}
			CHECK(Kept.Error.empty() && Kept.Models.size() == 1 && Kept.Models.at(0).Constraints.size() == 3);
		});
		Run("apps: memory asked of the host that it cannot give is none, never a few bytes, and nothing is thrown into the app", []
		{
			Begin({});
			const Host::FEnvPtr Handle = Host::NewEnv();
			const st_host_api& Api = Core::FRuntime::AppApi();
			for (const uint64_t Bytes : {UINT64_MAX, UINT64_MAX - 6, uint64_t{1} << 62U})
			{
				CHECK(Api.alloc(Handle.get(), Bytes) == nullptr);
			}
			char* const Taken = static_cast<char*>(Api.alloc(Handle.get(), 16));
			CHECK(Taken != nullptr);
			if (Taken)
			{
				std::fill_n(Taken, 16, char{1});
			}
			// Under a memory limit: what fits is given, what goes past it is not, even by a number near the largest.
			Host::SetMemoryLimit(1);
			CHECK(Api.alloc(Handle.get(), 1024) != nullptr);
			CHECK(Api.alloc(Handle.get(), (uint64_t{1} << 20U) + 1) == nullptr);
			CHECK(Api.alloc(Handle.get(), UINT64_MAX - 6) == nullptr);
			Host::SetMemoryLimit(0);
			CHECK(Api.alloc(Handle.get(), (uint64_t{1} << 20U) + 1) != nullptr);
		});
		Run("apps: a record or a field an app names by a place that is not there is refused, and nothing beyond it is read (273)", []
		{
			Begin({});
			const Host::FEnvPtr Handle = Host::NewEnv();
			st_env* const Env = Handle.get();
			const st_host_api& Api = Core::FRuntime::AppApi();
			st_cache* const Partners = Api.env_cache(Env, Core::MakePermanentName("res.partner"));
			const std::array<st_id, 1> Ids{{FEnv(Env).Ref("base.main_partner").Id()}};
			const st_rs One = Api.browse(Env, Partners, Ids.data(), 1);
			const uint32_t Row = Detail::ListOf(One.rows, One.n).at(0);
			const auto Fields = NumberAs<uint32_t>(Core::CacheOf(Partners)->ModelClass->Fields.size());
			const auto Rows = NumberAs<uint32_t>(Core::CacheOf(Partners)->Ids.size());
			const auto Refused = [&](int Done)
			{
				const st_str Why = Api.get_error(Env);
				const bool bSaid = Strata::HasPart(std::string_view(Why.ptr, Why.len), "an app named a record or a field that is not there");
				Api.clear_error(Env);
				return Done == 0 && bSaid;
			};
			st_value Out = Detail::NoValue();
			CHECK(Api.cell_get(Env, Partners, Row, 0, &Out) == 1);
			CHECK(Refused(Api.cell_get(Env, Partners, Rows, 0, &Out)));
			CHECK(Refused(Api.cell_get(Env, Partners, Row, Fields, &Out)));
			CHECK(Api.ensure_loaded(Env, Partners, Fields - 1) == 1);
			CHECK(Refused(Api.ensure_loaded(Env, Partners, Fields)));
			CHECK(Refused(Api.value_before(Env, Partners, Rows, 0, &Out)));
			CHECK(Refused(Api.value_before(Env, Partners, Row, Fields, &Out)));
			CHECK(Refused(Api.made_now(Env, Partners, Rows)));
			// Of no model at all: refused with what is wrong, never followed.
			const auto RefusedFor = [&](int Done, std::string_view Words)
			{
				const st_str Why = Api.get_error(Env);
				const bool bSaid = Strata::HasPart(std::string_view(Why.ptr, Why.len), Words);
				Api.clear_error(Env);
				return Done == 0 && bSaid;
			};
			CHECK(Refused(Api.made_now(Env, nullptr, 0)));
			CHECK(RefusedFor(Api.check_access(Env, st_rs{}, ST_PERM_READ), "an access check needs records of a model"));
			CHECK(Refused(Api.value_before(Env, nullptr, 0, 0, &Out)));
			CHECK(RefusedFor(NumberAs<int>(Api.browse(Env, nullptr, Ids.data(), 1).n), "records of no model"));
			// Where a link leads (for none of its records): a place that is not there, a field that is not a link.
			const auto NameSlot = NumberAs<uint32_t>(Core::CacheOf(Partners)->ModelClass->Find(Core::MakePermanentName("name")));
			CHECK(Refused(Api.linked_cache(Env, Partners, Fields) != nullptr));
			CHECK(RefusedFor(Api.linked_cache(Env, Partners, NameSlot) != nullptr, "does not lead to the records of one model"));
			CHECK(Api.rel_get(Env, Partners, Rows, 0).n == 0 && Refused(0));
			CHECK(Api.rel_get(Env, Partners, Row, Fields).n == 0 && Refused(0));
			CHECK(Refused(Api.cell_set(Env, Partners, Rows, 0, st_value{})));
			CHECK(Refused(Api.cell_set(Env, Partners, Row, Fields, st_value{})));
			// Recordsets: every row is looked at, the last too.
			const std::array<uint32_t, 2> Wrong{{Row, Rows}};
			const st_rs Bad{.cache = Partners, .rows = Wrong.data(), .n = 2, .reserved = 0};
			const st_id* Allowed = nullptr;
			uint32_t AllowedCount = 0;
			CHECK(Api.check_access(Env, One, ST_PERM_READ) == 1);
			CHECK(Refused(Api.check_access(Env, Bad, ST_PERM_READ)));
			CHECK(Refused(Api.check_access(Env, st_rs{Partners, nullptr, 1, 0}, ST_PERM_READ)));
			CHECK(Refused(Api.user_may(Env, 1, st_rs{nullptr, &Row, 1, 0}, ST_PERM_READ, &Allowed, &AllowedCount)));
			CHECK(Refused(Api.user_may(Env, 1, Bad, ST_PERM_READ, &Allowed, &AllowedCount)));
			int64_t Before = 0;
			CHECK(Refused(Api.increment(Env, st_rs{Partners, &Rows, 1, 0}, Core::MakePermanentName("color"), 1, &Before)));
			int bAdded = 0;
			CHECK(Refused(Api.increment_down_to(Env, st_rs{Partners, &Rows, 1, 0}, Core::MakePermanentName("color"), -1, 0, &Before, &bAdded)));
			CHECK(Refused(Api.lock_records(Env, Bad)));
			constexpr std::array<double, 2> Amounts{{1, 1}};
			CHECK(Refused(Api.add_to(Env, Bad, Core::MakePermanentName("color"), Amounts.data(), 2)));
			// A count with no amounts, a name of a length with no name, a field or a kind of asking that does not fit: refused
			// with what was wrong, not read from nowhere.
			const FRecordset Company = FEnv(Env)["res.company"].Browse({1});
			CHECK(RefusedFor(Api.add_to(Env, Company.Raw(), Core::MakePermanentName("paper_width"), nullptr, 1), "amount"));
			CHECK(RefusedFor(Api.lock_key(Env, nullptr, 4), "lock_key takes a name of 1 to 1000 bytes"));
			int64_t Number = 0;
			CHECK(RefusedFor(Api.number_beside(Env, Company.Raw(), Core::MakePermanentName("paper_width"), 1, 0, &Number), "a stored whole-number field")); // a decimal
			CHECK(RefusedFor(Api.number_beside(Env, Company.Raw(), Core::MakePermanentName("sequence"), 1, 4, &Number), "and 0, 1, 2 or 3"));
			CHECK(RefusedFor(Api.number_beside(Env, Company.Raw(), Core::MakePermanentName("sequence"), 1, -1, &Number), "and 0, 1, 2 or 3"));
			const FRecordset Records(Env, Bad);
			CHECK_ERROR("not there", Base::Write(Records, FEnv(Env).Vals({{"comment", "x"}})));
			CHECK_ERROR("not there", Base::Unlink(Records));
			CHECK_ERROR("not there", Base::DisplayName(Records));
			CHECK(Base::DisplayName(FRecordset(Env, One)) == Base::DisplayName(FEnv(Env).Ref("base.main_partner")));
		});
	}

	void InstallTests()
	{
		Run("apps: an install gives up on a table somebody else holds, instead of waiting with everybody for it", [&]
		{
			Begin({});
			std::string Why;
			{
				const Host::FEnvPtr Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				Base::Create(Env["res.partner"], Env.Vals({{"name", "Not saved yet"}}));
				Base::SearchCount(Env["res.partner"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "Not saved yet"}}); // what was written goes to the database
				const bool bInstalled = Host::Install({"tindex"}, Why);
				CHECK(bInstalled == Program().Postgres.empty() && (bInstalled || Has(Why, "an open environment is using that table")));
			}
			CHECK(Host::Install({"tindex"}, Why));
		});
		Run("apps: a bug met while an app's records are deleted stops the uninstall, and nothing is lost", [&]
		{
			Begin({"tcoin", "tkeepout"});
			std::string Why;
			GFails = -2;
			CHECK(!Host::Uninstall("tcoin", Why) && Has(Why, "a bug, on purpose"));
			GFails = 0;
			CHECK_EQ(Post("/api/models/res.currency/count", ParseJson(R"({"domain": [["name", "=", "TCN"]]})")).Body.at("count"), 1);
			CHECK(Host::Uninstall("tcoin", Why));
		});
		Run("apps: of two versions that declare a method differently, the newest is read and the older is not", [&]
		{
			const FFolder Folder;
			Folder.Put("grown-1.0");
			Folder.Put("grown-1.4");
			CHECK_EQ(Look(), (FStrings{"grown"}));
			Begin({"grown"});
			CHECK_EQ(Post("/api/models/grown.thing/call/t_step", FJsonDoc::object()).Body.at("result"), true);
		});

		Run("apps: an app is upgraded with those that need it and those its new version needs", [&]
		{
			const FFolder Folder;
			std::string Why;
			Folder.Put("grown-1.0");
			Folder.Put("leaf-1.0");
			Look();
			Begin({"contacts", "leaf"});
			Folder.Put("grown-1.1");
			Folder.Put("leaf-1.1");
			Look();
			CHECK_EQ(VersionOf("leaf"), "1.0 < 1.1");
			CHECK(Host::Upgrade({"contacts"}, Why)); // it has to do with neither
			CHECK_EQ(VersionOf("leaf"), "1.0 < 1.1");
			CHECK(Host::Upgrade({"grown"}, Why));
			CHECK(VersionOf("leaf") == "1.1" && VersionOf("grown") == "1.1");
			const std::vector<Host::FAppInfo> There = Host::Apps();
			CHECK_EQ(std::ranges::count_if(There, [](const Host::FAppInfo& App)
			{ return App.Name == "grown"; }),
			         1); // not once for each version
		});
		Run("apps: the lost library of a switched-off app is taken when it is back; a newer one waits for that app, and for none that is not installed", [&]
		{
			const std::string Storage = Program().Postgres.empty() ? std::string("memory:comesback") : FreshSchema("comesback");
			const FFolder Folder;
			std::string Why;
			CHECK(Start(Storage) && Host::Close(Why));
			Core::MakeStore(Storage)->SaveApps(std::set<std::string>{"base", "grown"});
			FStrings Changed;
			CHECK(Host::ChooseForApp(Storage, "grown", "off", Changed, Why));
			CHECK(Start(Storage));
			Folder.Put("grown-1.0");
			CHECK_EQ(Look(), (FStrings{"grown"}));
			CHECK_EQ(VersionOf("grown"), "1.0");
			Folder.Put("grown-1.1");
			Look();
			CHECK_EQ(VersionOf("grown"), "1.0 < 1.1");
			Folder.Put("leaf-1.0");
			Look();
			CHECK_EQ(VersionOf("leaf"), "1.0");
			Folder.Put("leaf-1.1");
			Look();
			CHECK_EQ(VersionOf("leaf"), "1.1");
		});
		Run("apps: what a new version needs is upgraded first", [&]
		{
			const FFolder Folder;
			std::string Why;
			Folder.Put("grown-1.0");
			Folder.Put("leaf-1.0");
			Look();
			Begin({"contacts", "leaf"});
			Folder.Put("grown-1.1");
			Folder.Put("leaf-1.1");
			Look();
			CHECK(Host::Upgrade({"leaf"}, Why));
			for (const Host::FAppInfo& App : Host::Apps())
			{
				CHECK(App.Newer.empty());
			}
		});

		Run("apps: every installed app is told when an install or a newer version has changed the apps", [&]
		{
			const FFolder Folder;
			std::string Why;
			CHECK(Host::RegisterStatic(&AppTready, Why));
			Folder.Put("grown-1.0");
			Look();
			Begin({"tready"});
			CHECK_EQ(GTimesReady, 1);
			CHECK(Install({"grown"}));
			CHECK_EQ(GTimesReady, 2);
			CHECK_EQ(Grow(Folder, "grown-1.1"), std::string());
			CHECK_EQ(GTimesReady, 3);
		});

		Run("apps: a hook that fails leaves the app as it was: not installed, or still there", [&]
		{
			Begin({});
			const FStrings Before = Host::Installed();
			std::string Why;
			GFails = ST_HOOK_INSTALL;
			CHECK(!Install({"thooked"}, &Why) && Has(Why, "app 'thooked': this hook fails on purpose"));
			CHECK_EQ(Host::Installed(), Before);
			CHECK_EQ(HookRan(ST_HOOK_INSTALL), 0);
			GFails = 0;
			CHECK(Install({"thooked"}));
			CHECK_EQ(HookRan(ST_HOOK_INSTALL), 1);
			GFails = ST_HOOK_UNINSTALL;
			CHECK(!Host::Uninstall("thooked", Why) && Has(Why, "app 'thooked': this hook fails on purpose"));
			CHECK_EQ(Create("t.hooked", R"({"name": "still there"})").Status, 200);
			CHECK_EQ(HookRan(ST_HOOK_UNINSTALL), 0);
			// What its hook did is undone as well when the removal fails after it.
			CHECK(Install({"tkeepout"}));
			GFails = -1; // the last thing done: the app is written down as removed
			CHECK(!Host::Uninstall("thooked", Why) && Has(Why, "not written down"));
			CHECK_EQ(Create("t.hooked", R"({"name": "and still"})").Status, 200);
			CHECK_EQ(HookRan(ST_HOOK_UNINSTALL), 0);
			GFails = 0;
			CHECK(Host::Uninstall("tkeepout", Why));
			CHECK(Host::Uninstall("thooked", Why));
			CHECK_EQ(HookRan(ST_HOOK_UNINSTALL), 1);
			CHECK_EQ(Host::Installed(), Before);
		});

		Run("apps: a new major version is refused while an app is installed that was built against the one before", [&]
		{
			const FFolder Folder;
			std::string Why;
			Folder.Put("grown-1.0");
			Look();
			CHECK(Host::RegisterStatic(&AppTbuilt, Why));
			Begin({"tbuilt"}); // grown comes along
			CHECK(Host::RegisterStatic(&AppNextGrown, Why));
			CHECK_EQ(VersionOf("grown"), "1.0 < 2.0");
			CHECK(!Host::Upgrade({"grown"}, Why) && Has(Why, "app 'tbuilt' was built against grown 1.0") && Has(Why, "grown 2.0 is mounted: a new major version"));
			CHECK_EQ(VersionOf("grown"), "1.0 < 2.0");
			CHECK_EQ(Create("grown.thing", R"({"name": "one"})").Status, 200); // the version there was goes on
		});

		Run("apps: an app may make the users of a company a list of another kind, for which the company's table has no column", []
		{
			Begin({"tstaff"}); // changes of what rights are worked out from are noted by column: this one has none to name
			AsSystem([](FEnv& Env)
			{
				const std::vector<st_id> Staff = Env.Ref("base.main_company").Related("user_ids").Ids();
				CHECK(std::ranges::find(Staff, Env.Ref("base.user_admin").Id()) != Staff.end());
			});
		});

		Run("apps: an uninstall that fails gives back every table, column and link; one that does not leaves none", [&]
		{
			const std::string Storage = Program().Postgres.empty() ? std::string("memory") : FreshSchema("givesback");
			CHECK(Start(Storage));
			CHECK(Install({"tadds", "tkeepout"}));
			st_id Person = 0;
			AsSystem([&](FEnv& Env)
			{
				Person = Base::Create(Env["res.partner"], Env.Vals({{"name", "Rated"}, {"t_rating", 5}})).Id();
				Base::Create(Env["t.added"], Env.Vals({{"name", "one"}, {"partner_ids", FValue::Ids({Person})}}));
				Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "made by hand"}, {"model", "t.added"}, {"arch", "<form><field name=\"name\"/></form>"}}));
				Env.Commit();
			});
			const auto Views = [](FEnv& Env)
			{ return Base::SearchCount(Env["ir.ui.view"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "made by hand"}}); };
			std::string Why;
			GFails = -1;
			CHECK(!Host::Uninstall("tadds", Why) && Has(Why, "not written down"));
			GFails = 0;
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Env["res.partner"].Browse({Person}).Get("t_rating").AsInt(), 5);
				const FRecordset Added = Base::Search(Env["t.added"], FDomain{});
				CHECK(Added.Num() == 1 && NamesOf(Added.Related("partner_ids")) == (FStrings{"Rated"}));
				CHECK_EQ(Views(Env), 1);
			});
			CHECK(Host::Uninstall("tadds", Why));
			if (!Program().Postgres.empty())
			{
				const FStrings Columns = StoredColumns(Storage, "res_partner");
				CHECK(std::ranges::find(Columns, "name") != Columns.end() && std::ranges::find(Columns, "t_rating") == Columns.end());
				CHECK(StoredColumns(Storage, "t_added").empty() && StoredColumns(Storage, "t_added_partner_rel").empty());
				const FStrings Indexes = StoredIndexes(Storage, "res_partner");
				const auto Counted = [&](std::string_view Ending)
				{ return std::ranges::count_if(Indexes, [&](const std::string& One) noexcept
				  { return One.ends_with(Ending); }); };
				CHECK(Counted("USING btree (name)") == 1 && Counted("USING gin (name gin_trgm_ops)") == 1); // the text index needs PostgreSQL's pg_trgm, which comes with it
				CHECK(Counted("USING btree (email)") == 0 && Counted("USING gin (email gin_trgm_ops)") == 1);
				CHECK(Counted("USING btree (create_uid)") == 0 && Counted("USING btree (write_uid)") == 0); // who made a record and changed it is looked after without an index and a check that every new row would pay for
			}
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Views(Env), 0);
				CHECK_EQ(Env["res.partner"].Browse({Person}).Get("name").AsStr(), std::string_view("Rated"));
			});
			CHECK(Install({"tadds"})); // it starts afresh, and the same numbers mean other records
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Rated = Env["res.partner"].Browse({Person});
				CHECK_EQ(Rated.Get("t_rating").AsInt(), 0);
				CHECK(Rated.Get("t_level").AsStr() == "new" && Rated.Get("t_score").AsInt() == 7); // what was there before gets the defaults
				CHECK(Base::Search(Env["t.added"], FDomain{}).IsEmpty());
				CHECK(Base::Create(Env["t.added"], Env.Vals({{"name", "two"}})).Related("partner_ids").IsEmpty());
			});
			// An app with models that only others build on, which keep no records themselves.
			CHECK(Install({"mail"}));
			std::vector<Host::FDeletedRecords> Deleted;
			CHECK(Host::WhatUninstallDeletes("mail", Deleted, Why) && !Deleted.empty());
			CHECK(Host::Uninstall("mail", Why));
		});

		Run("apps: two indexes whose names would be one both exist, each on its own table, and a second start adds none", [&]
		{
			const std::string Storage = Program().Postgres.empty() ? std::string("memory:indexclash") : FreshSchema("indexclash");
			CHECK(Start(Storage) && Install({"tclash"}));
			FStrings Order = StoredIndexNames(Storage, "tclash_order", "line_code");
			FStrings Line = StoredIndexNames(Storage, "tclash_order_line", "code");
			if (!Program().Postgres.empty())
			{
				CHECK(Order.size() == 1 && Line.size() == 1);
				const std::string Base = "tclash_order_line_code_idx";
				CHECK(Order.at(0) != Line.at(0));
				CHECK((Order.at(0) == Base) != (Line.at(0) == Base)); // one keeps Odoo's name
				const std::string Other = Order.at(0) == Base ? Line.at(0) : Order.at(0);
				CHECK(Other.starts_with(Base + "_"));
			}
			CHECK(Start(Storage));
			if (!Program().Postgres.empty())
			{
				CHECK_EQ(StoredIndexNames(Storage, "tclash_order", "line_code"), Order);
				CHECK_EQ(StoredIndexNames(Storage, "tclash_order_line", "code"), Line);
			}
		});

		Run("apps: two unique rules whose names would be one both hold, and a second start keeps both", [&]
		{
			const std::string Storage = Program().Postgres.empty() ? std::string("memory:ruleclash") : FreshSchema("ruleclash");
			CHECK(Start(Storage) && Install({"trclash"}));
			const auto Put = [&](const char* Model, const char* Field)
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				Base::Create(Env[Model], Env.Vals({{Field, "same"}}));
				Env.Commit();
			};
			const auto Refused = [&](const char* Model, const char* Field, const char* Message)
			{
				auto Handle = Host::NewEnv();
				FEnv Env(Handle.get());
				CHECK_ERROR(Message, Env.Atomic([&]
				{ Base::Create(Env[Model], Env.Vals({{Field, "same"}})); }));
			};
			Put("trclash.order", "line_code");
			Put("trclash.order.line", "code"); // the same code on another table is no duplicate
			Refused("trclash.order", "line_code", "trclash: an order's line code is taken");
			Refused("trclash.order.line", "code", "trclash: a line's code is taken");
			FStrings Order;
			FStrings Line;
			if (!Program().Postgres.empty())
			{
				Order = StoredIndexNames(Storage, "trclash_order", "line_code");
				Line = StoredIndexNames(Storage, "trclash_order_line", "code");
				CHECK(Order.size() == 1 && Line.size() == 1);
				CHECK(Order.at(0) != Line.at(0));
				const std::string Base = "trclash_order_line_code";
				CHECK((Order.at(0) == Base) != (Line.at(0) == Base));
				const std::string Other = Order.at(0) == Base ? Line.at(0) : Order.at(0);
				CHECK(Other.starts_with(Base + "_"));
			}
			CHECK(Start(Storage));
			if (!Program().Postgres.empty())
			{
				CHECK_EQ(StoredIndexNames(Storage, "trclash_order", "line_code"), Order);
				CHECK_EQ(StoredIndexNames(Storage, "trclash_order_line", "code"), Line);
			}
			Refused("trclash.order", "line_code", "trclash: an order's line code is taken");
			Refused("trclash.order.line", "code", "trclash: a line's code is taken");
		});

		Run("apps: a relation table's index takes another name when a model's index already has it", [&]
		{
			const std::string Storage = Program().Postgres.empty() ? std::string("memory:relclash") : FreshSchema("relclash");
			CHECK(Start(Storage) && Install({"trelclash"}));
			if (!Program().Postgres.empty())
			{
				const FStrings Order = StoredIndexNames(Storage, "trelclash_order", "line_code");
				const FStrings Link = StoredIndexNames(Storage, "trelclash_order_line", "code");
				CHECK(Order.size() == 1 && Link.size() == 1);
				const std::string Base = "trelclash_order_line_code_idx";
				CHECK(Order.at(0) != Link.at(0));
				CHECK((Order.at(0) == Base) != (Link.at(0) == Base));
				const std::string Other = Order.at(0) == Base ? Link.at(0) : Order.at(0);
				CHECK(Other.starts_with(Base + "_"));
				CHECK(Start(Storage));
				CHECK_EQ(StoredIndexNames(Storage, "trelclash_order", "line_code"), Order);
				CHECK_EQ(StoredIndexNames(Storage, "trelclash_order_line", "code"), Link);
			}
		});

		Run("apps: a service is kept for the request, the database or the program, and freed with it", [&]
		{
			const int Requests = FOfRequest::Freed;
			const int Databases = FOfDatabase::Freed;
			const int Processes = FOfProcess::Freed;
			Begin({"tserved"});
			{
				const Host::FEnvPtr One = Host::NewEnv();
				const Host::FEnvPtr Two = Host::NewEnv();
				const FEnv First(One.get());
				const FEnv Second(Two.get());
				First.Service<FOfRequest>("t.request").Value = 1;
				First.Service<FOfDatabase>("t.database").Value = 2;
				First.Service<FOfProcess>("t.process").Value = 3;
				CHECK_EQ(First.Service<FOfRequest>("t.request").Value, 1);
				CHECK_EQ(Second.Service<FOfRequest>("t.request").Value, 0);
				CHECK_EQ(Second.Service<FOfDatabase>("t.database").Value, 2);
				CHECK_EQ(Second.Service<FOfProcess>("t.process").Value, 3);
				CHECK_EQ(FOfRequest::Freed, Requests);
			}
			CHECK_EQ(FOfRequest::Freed, Requests + 2);
			CHECK_EQ(FOfDatabase::Freed, Databases);
			Begin({"tserved"}); // another database: the first one's service went with it
			CHECK_EQ(FOfDatabase::Freed, Databases + 1);
			CHECK_EQ(FOfProcess::Freed, Processes);
			Host::FEnvPtr Later = Host::NewEnv();
			CHECK_EQ(FEnv(Later.get()).Service<FOfDatabase>("t.database").Value, 0);
			CHECK_EQ(FEnv(Later.get()).Service<FOfProcess>("t.process").Value, 3);
			CHECK_EQ(FOfProcess::Made, 1);
			// An app that leaves takes its database-wide service along: when it comes back it starts with a new one.
			FEnv(Later.get()).Service<FOfDatabase>("t.database").Value = 5;
			const int Freed = FOfDatabase::Freed;
			std::string Why;
			CHECK(Install({"tcoin"})); // another app's coming leaves it as it is
			{
				const Host::FEnvPtr Meanwhile = Host::NewEnv();
				CHECK(FOfDatabase::Freed == Freed && FEnv(Meanwhile.get()).Service<FOfDatabase>("t.database").Value == 5);
			}
			CHECK(Host::Uninstall("tserved", Why));
			// One still open from before goes on with the one it had, and only its end frees it (270).
			CHECK(FOfDatabase::Freed == Freed && FEnv(Later.get()).Service<FOfDatabase>("t.database").Value == 5);
			Later.reset();
			CHECK_EQ(FOfDatabase::Freed, Freed + 1);
			CHECK(Install({"tserved"}));
			const Host::FEnvPtr Again = Host::NewEnv();
			CHECK_EQ(FEnv(Again.get()).Service<FOfDatabase>("t.database").Value, 0);
		});

		Run("apps: one that cannot be removed goes on as it was, and a record of its own that is in use stays", [&]
		{
			Begin({"tcoin", "tkeepout"});
			AsSystem([](FEnv& Env)
			{ CHECK(Has(std::string(Base::GetView(Env["t.coined"], 0, "form").Get("arch").AsStr()), "100 %(of it")); }); // the beginning of %(a record)d and no end
			AsSystem([](FEnv& Env)
			{
				Base::Create(Env["res.company"], Env.Vals({{"name", "Coin Works"}, {"currency_id", FValue::Ref(Env.Ref("tcoin.coin").Id())}}));
				Env.Commit();
			});
			const FStrings Before = Host::Installed();
			std::string Why;
			GFails = -1; // the last thing done: the app is written down as removed
			CHECK(!Host::Uninstall("tcoin", Why) && Has(Why, "not written down"));
			GFails = 0;
			CHECK_EQ(Host::Installed(), Before);
			CHECK_EQ(Create("t.coined", R"({"name": "still there"})").Status, 200);
			CHECK(Host::Uninstall("tcoin", Why));
			CHECK_EQ(Create("t.coined", R"({"name": "gone"})").Status, 404);
			AsSystem([](FEnv& Env)
			{ CHECK_EQ(Base::SearchCount(Env["res.currency"], FDomain{{"name", ST_EQ, "TCN"}}), 1); });
		});

		Run("apps: a file that is no library is refused as one, whatever it begins with, and other files are left alone", [&]
		{
			const FFolder Folder;
			std::ifstream In(FileSystem::path(STRATA_FIXTURES_DIR) / (std::string("weak") + STRATA_LIB_EXT), std::ios::binary);
			const std::string Whole((std::istreambuf_iterator<char>(In)), std::istreambuf_iterator<char>());
			const auto Put = [&](const std::string& Name, const std::string& Bytes)
			{ std::ofstream(Folder.Path / Name, std::ios::binary) << Bytes; };
			const auto Lib = [&](const char* Name, const std::string& Bytes)
			{ Put(std::string(Name) + STRATA_LIB_EXT, Bytes); };
			Put("readme.txt", "not for the server");
			Lib("empty-x1", "");
			Lib("text-", "hello");
			Lib("plain-1.0", std::string(4096, '\0'));
#ifdef _WIN32
			// The library the server would refuse for its missing protections, spoiled in each of the three
			// places that say what it is: now it is refused for being no library.
			const auto Spoiled = [&](size_t At)
			{
				std::string Out = Whole;
				Out.at(At) = 'x';
				return Out;
			};
			const size_t Header = NumberCutTo<unsigned char>(Whole.at(0x3C)) + (NumberAs<size_t>(NumberCutTo<unsigned char>(Whole.at(0x3D))) * 256);
			Lib("mark-1.0", Spoiled(0));
			Lib("sign-1.0", Spoiled(Header));
			Lib("kind-x1", Spoiled(Header + 24));
#endif
			FStrings Errors;
			CHECK_EQ(Host::LookAgain(Errors), FStrings{});
			CHECK_EQ(Errors.size(), Host::Refused().size());
			for (const Host::FRefused& One : Host::Refused())
			{
				CHECK(Has(One.Why, "the system could not load it") && !One.bWeak);
				CHECK(One.Name != "readme");
			}
#ifdef _WIN32
			CHECK_EQ(Errors.size(), 6U);
#endif
			// Each is said for the app its file is named after: without what follows the last '-', where that is a version.
			std::set<std::string> Named;
			for (const Host::FAppProblem& One : Host::CheckMountedApps())
			{
				Named.insert(One.App);
			}
			CHECK(Named.contains("plain") && Named.contains("text-") && Named.contains("empty-x1"));
			// The folder a second time is the same folder: nothing is read, and said, twice.
			FStrings Twice;
			FStrings Thrice;
			Host::MountDir(Folder.Path.string(), Twice);
			Host::LookAgain(Thrice);
			CHECK_EQ(Thrice.size(), Errors.size());
		});

		Run("storage: a kind there is not is refused, and says which there are", [&]
		{
			std::string Why;
			Host::Close(Why); // one may be open
			for (const char* Kind : {"", "memory:", "sqlite:x", "post"})
			{
				Why.clear();
				CHECK(!Host::Open(Kind, Why) && Has(Why, "unknown kind of storage"));
			}
		});

		Run("apps: a library may have any letters in its name, and a damaged one is refused until it is gone", [&]
		{
			const FFolder Folder;
			FLoginWorld const World;
			const Server::FHeaders Root = LogIn("admin", AdminPw);
			const auto Seen = [&]
			{ return AskAs(Root, "POST", "/api/apps/look", FJsonDoc::object()).Body; };
			Folder.Put("leaf-1.0", u8"f\u00e9\u65e5-1.0");
			Folder.Put("grown-1.0");
			FStrings const Found = Seen()["found"].get<FStrings>();
			CHECK_EQ(Found, (FStrings{"grown", "leaf"}));

			const FileSystem::path Half = Folder.Path / (std::string("half-2.0") + STRATA_LIB_EXT);
			{
				std::ifstream Whole(FileSystem::path(STRATA_FIXTURES_DIR) / (std::string("weak") + STRATA_LIB_EXT), std::ios::binary);
				std::string Bytes(4096, '\0');
				Whole.read(Bytes.data(), NumberAs<std::streamsize>(Bytes.size()));
				std::ofstream(Half, std::ios::binary) << Bytes;
			}
			CHECK_EQ(AppIn(Seen(), "half-2.0")["state"], "refused");
			CHECK(FileSystem::remove(Half));
			CHECK_EQ(AppIn(Seen(), "half-2.0"), FJsonDoc::object());
		});

		Run("apps: a library put into the folder is installed, upgraded and removed while the server runs", []
		{
			const FFolder Folder;
			FLoginWorld const World;
			const Server::FHeaders Root = LogIn("admin", AdminPw);
			const auto Change = [&](const std::string& What)
			{ return AskAs(Root, "POST", "/api/apps/" + What, FJsonDoc::object()); };
			CHECK_EQ(Change("look").Body.at("found"), FJsonDoc::array());
			Folder.Put("grown-1.0");
			FRemote Got = Change("look");
			CHECK_EQ(Got.Body["found"], ParseJson(R"(["grown"])"));
			CHECK_EQ(AppIn(Got.Body, "grown")["state"], "uninstalled");
			CHECK_EQ(Change("look").Body.at("found"), FJsonDoc::array()); // it is read once
			CHECK_EQ(AskAs(Root, "POST", "/api/models/grown.thing/create", ParseJson(R"({"values": {"name": "one"}})")).Status, 404);

			CHECK_EQ(AppIn(Change("grown/install").Body, "grown")["state"], "installed");
			CHECK_EQ(AskAs(Root, "POST", "/api/models/grown.thing/create", ParseJson(R"({"values": {"name": "one"}})")).Status, 200);
			CHECK_EQ(AskAs(Root, "POST", "/api/models/grown.thing/call/t_step", FJsonDoc::object()).Body.at("result"), 1);

			// A newer version waits until the app is upgraded; the old one answers until then.
			Folder.Put("grown-1.1");
			Got = Change("look");
			CHECK_EQ(Got.Body["found"], ParseJson(R"(["grown"])"));
			CHECK(AppIn(Got.Body, "grown")["version"] == "1.0" && AppIn(Got.Body, "grown")["newer"] == "1.1");
			CHECK_EQ(AskAs(Root, "POST", "/api/models/grown.thing/call/t_step", FJsonDoc::object()).Body.at("result"), 1);
			Got = Change("grown/upgrade");
			CHECK(AppIn(Got.Body, "grown")["version"] == "1.1" && AppIn(Got.Body, "grown")["newer"] == FJsonDoc(""));
			CHECK_EQ(AskAs(Root, "POST", "/api/models/grown.thing/call/t_step", FJsonDoc::object()).Body.at("result"), 2);
			CHECK_EQ(AskAs(Root, "POST", "/api/models/grown.thing/search", ParseJson(R"({"fields": ["name", "size"]})")).Body.at("records").at(0).at("size"), 7);

			// An upgrade that fails leaves the version that ran, and its records, as they were.
			Folder.Put("grown-1.2");
			Change("look");
			Got = Change("grown/upgrade");
			CHECK_EQ(Got.Status, 422);
			CHECK(Has(Got.Error(), "the step to version 1.2: this step fails on purpose"));
			CHECK_EQ(AskAs(Root, "POST", "/api/models/grown.thing/call/t_step", FJsonDoc::object()).Body.at("result"), 2);
			CHECK_EQ(AppIn(AskAs(Root, "POST", "/api/apps/look", FJsonDoc::object()).Body, "grown").at("newer"), "1.2");

			// Removed, its models are gone; nothing runs on the older version any more, so the newest is the one there is.
			// First it is asked what goes, and the app is named once more: it is for good.
			CHECK_EQ(Change("grown/what_goes").Body.at("records"), ParseJson(R"([{"model": "grown.thing", "description": "grown.thing", "count": 1}])"));
			CHECK_EQ(AskAs(Root, "POST", "/api/models/grown.thing/count", FJsonDoc::object()).Body.at("count"), 1);
			CHECK(Change("grown/look").Status == 404 && Change("what_goes").Status == 404);
			CHECK_EQ(Change("loyalty/install").Status, 200);
			CHECK_EQ(Change("loyalty/what_goes").Body, ParseJson(R"({"records": []})")); // it keeps none yet
			CHECK_EQ(AskAs(Root, "POST", "/api/models/sale.order/create", ParseJson(R"({"values": {"name": "S-what", "partner_id": 1, "line_ids": [[0, 0, {"name": "a", "price": 1}], [0, 0, {"name": "b", "price": 2}], [0, 0, {"name": "c", "price": 3}], [0, 0, {"name": "d", "price": 3}], [0, 0, {"name": "e", "price": 3}]]}})")).Status, 200);
			CHECK_EQ(AskAs(Root, "POST", "/api/apps/thide/uninstall", ParseJson(R"({"confirm": "thide"})")).Status, 200); // it needs sale
			for (int Number = 0; Number < 9; ++Number)
			{ // more orders than lines, whichever of the two is looked at first
				CHECK_EQ(AskAs(Root, "POST", "/api/models/sale.order/create", ParseJson(R"({"values": {"name": "S-none", "partner_id": 1}})")).Status, 200);
			}
			const FJsonDoc Goes = Change("sale/what_goes").Body.at("records");
			CHECK(Goes.size() >= 2 && Goes[0]["count"] >= 10);
			for (size_t Index = 0; Index < Goes.size(); ++Index)
			{ // the most first, and none of which there is nothing
				CHECK(Goes[Index]["count"] > 0 && (Index == 0 || Goes[Index]["count"] <= Goes[Index - 1]["count"]));
			}
			const auto Uninstall = [&](const std::string& App, const char* Body)
			{ return AskAs(Root, "POST", "/api/apps/" + App + "/uninstall", ParseJson(Body)); };
			for (const char* Body : {"{}", R"({"confirm": true})", R"({"confirm": "leaf"})", R"(["grown"])"})
			{
				Got = Uninstall("grown", Body);
				CHECK(Got.Status == 422 && Has(Got.Error(), "deletes all its records for good: confirm it with its name"));
			}
			CHECK_EQ(AskAs(Root, "POST", "/api/models/grown.thing/count", FJsonDoc::object()).Body.at("count"), 1);
			const Server::FHeaders Sal = LogIn("sal", SalPw); // who does not administer is told of none of it
			CHECK(AskAs(Sal, "POST", "/api/apps/grown/what_goes", FJsonDoc::object()).Status == 404 && AskAs(Sal, "POST", "/api/apps/grown/uninstall", ParseJson(R"({"confirm": "grown"})")).Status == 404);
			Got = Uninstall("grown", R"({"confirm": "grown"})");
			CHECK(AppIn(Got.Body, "grown")["state"] == "uninstalled" && AppIn(Got.Body, "grown")["version"] == "1.2" && AppIn(Got.Body, "grown")["newer"] == FJsonDoc(""));
			CHECK_EQ(AskAs(Root, "POST", "/api/models/grown.thing/search", FJsonDoc::object()).Status, 404);
			CHECK(Has(Uninstall("grown", R"({"confirm": "grown"})").Error(), "is not installed") && Has(Change("grown/what_goes").Error(), "is not installed"));
			CHECK_EQ(Change("nowhere/install").Status, 422);
			CHECK(Has(Uninstall("base", R"({"confirm": "base"})").Error(), "the base app cannot be removed") && Change("base/what_goes").Status == 422);
			// Back again, it starts afresh: what it kept went with it.
			CHECK_EQ(AppIn(Change("grown/install").Body, "grown")["state"], Change("grown/install").Status == 200 ? "installed" : "uninstalled");
		});

		Run("apps: of several versions in the folder the newest is mounted, whichever is read first", []
		{
			const FFolder Folder;
			Folder.Put("grown-1.1");
			FStrings Errors;
			CHECK_EQ(Host::LookAgain(Errors), (FStrings{"grown"}));
			CHECK_EQ(Errors, FStrings{});
			for (const FileSystem::path& Again : {Folder.Path, Folder.Path / ".", Folder.Path / "", Folder.Path / "x" / ".."})
			{ // the same folder named again, or another way, is not read again
				CHECK_EQ(Host::MountDir(Again.string(), Errors), FStrings{});
			}
			CHECK(Errors.empty() && Host::Refused().empty());
			Folder.Put("grown-1.0");
			CHECK_EQ(Host::LookAgain(Errors), FStrings{});
			CHECK(Errors.empty() && Host::Refused().empty()); // an older file beside a newer one is nothing to worry about
			std::ofstream(Folder.Path / (std::string("grown-1.0") + STRATA_LIB_EXT), std::ios::binary) << "no library any more";
			CHECK_EQ(Host::LookAgain(Errors), FStrings{});
			CHECK(Errors.empty()); // it was read once, and is not read again
			Folder.Put("grown-1.1", u8"again");
			CHECK_EQ(Host::LookAgain(Errors), FStrings{});
			CHECK(Errors.size() == 1 && Has(Errors.at(0), "an app named 'grown' is already mounted"));
			const std::vector<Host::FAppProblem> Problems = Host::CheckMountedApps();
			CHECK(std::ranges::none_of(Problems, [](const Host::FAppProblem& One)
			{ return One.App == "grown"; })); // the app is there: a second file of it would keep no database shut
			Errors.clear();
			Folder.Put("grown-1.2");
			CHECK_EQ(Host::LookAgain(Errors), (FStrings{"grown"}));
			for (const Host::FAppInfo& App : Host::Apps())
			{
				CHECK(App.Name != "grown" || (App.Version == "1.2" && App.Newer.empty())); // not installed: nothing waits
			}
		});

		Run("apps: one that others need stays, and the answer says who needs it", []
		{
			FLoginWorld const World;
			const Server::FHeaders Root = LogIn("admin", AdminPw);
			const FRemote Got = AskAs(Root, "POST", "/api/apps/contacts/uninstall", ParseJson(R"({"confirm": "contacts"})"));
			CHECK_EQ(Got.Status, 422);
			CHECK(Has(Got.Error(), "app 'contacts' is still needed by 'sale'"));
			CHECK(Has(AppIn(AskAs(Root, "POST", "/api/apps/look", FJsonDoc::object()).Body, "contacts").at("needed_by").dump(), "\"sale\""));
		});

		Run("apps: only administrators change them, and for anyone else the path is not there", []
		{
			FLoginWorld const World;
			const Server::FHeaders Root = LogIn("admin", AdminPw);
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const FStrings Before = Host::Installed();
			for (const char* Path : {"/api/apps/look", "/api/apps/sale/install", "/api/apps/contacts/uninstall", "/api/apps/contacts/nonsense"})
			{
				const FRemote Got = AskAs(Sal, "POST", Path, FJsonDoc::object());
				CHECK_EQ(Got.Status, 404);
				CHECK_EQ(Got.Error(), AskAs(Sal, "POST", std::string(Path).replace(5, 4, "appz"), FJsonDoc::object()).Error().replace(13, 4, "apps"));
				CHECK_EQ(AskAs({}, "POST", Path, FJsonDoc::object()).Status, 401);
			}
			CHECK_EQ(Host::Installed(), Before);
			CHECK_EQ(AskAs(Root, "GET", "/api/apps/look").Status, 405);
			CHECK_EQ(AskAs(Root, "POST", "/api/apps/contacts/nonsense", FJsonDoc::object()).Status, 404);
			CHECK_EQ(AskAs(Root, "POST", "/api/apps/look/look/look", FJsonDoc::object()).Status, 404);
		});

		Run("apps: people go on working while one is installed and removed", []
		{
			FLoginWorld const World;
			const Server::FHeaders Root = LogIn("admin", AdminPw);
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			std::atomic<bool> bStop{false};
			std::atomic<int> Answered{0};
			std::atomic<int> Refused{0};
			std::vector<std::thread> People;
			People.reserve(4);
			for (int Each = 0; Each < 4; ++Each)
			{
				People.emplace_back([&]
				{
					while (!bStop)
					{
						const FRemote Made = AskAs(Root, "POST", "/api/models/res.partner/create", ParseJson(R"({"values": {"name": "Somebody"}})"));
						const FRemote Seen = AskAs(Sal, "POST", "/api/models/res.partner/search", ParseJson(R"({"limit": 5, "fields": ["name"]})"));
						Refused += (Made.Status != 200) + (Seen.Status != 200);
						Answered += 2;
					}
				});
			}
			for (int Round = 0; Round < 3; ++Round)
			{
				// Each round meets people at work: on a busy computer the threads may not even have begun.
				for (const int Before = Answered; Answered - Before < 8;)
				{
					std::this_thread::yield();
				}
				CHECK_EQ(AskAs(Root, "POST", "/api/apps/loyalty/install", FJsonDoc::object()).Status, 200);
				CHECK_EQ(AskAs(Root, "POST", "/api/apps/loyalty/uninstall", ParseJson(R"({"confirm": "loyalty"})")).Status, 200);
			}
			bStop = true;
			for (std::thread& Person : People)
			{
				Person.join();
			}
			CHECK_EQ(Refused.load(), 0);
			CHECK(Answered.load() >= 24);
		});

		Run("apps: a library refused for its protections can be accepted while its file is there, and nothing is said of the apps that run", [&]
		{
			const FFolder Folder;
			Begin({"sale"});
			const auto Said = []
			{
				FStrings Out;
				std::vector<Host::FAppProblem> Problems;
				std::string ErrorText;
				CHECK(Host::CheckApps("", Problems, ErrorText));
				for (const Host::FAppProblem& One : Problems)
				{
					Out.push_back(One.Text);
				}
				return Out;
			};
			CHECK_EQ(Said(), FStrings{}); // they have every protection: nobody had to accept them
			// Its file is not in a folder that is looked through, but it is there.
			std::string Why;
			CHECK(!Host::LoadApp(STRATA_FIXTURES_DIR "/weak" STRATA_LIB_EXT, Why));
			Look();
			const std::vector<Host::FRefused> Kept = Host::Refused();
			CHECK(Kept.size() == 1 && Kept.at(0).Name == "weak" && Kept.at(0).bWeak);
			// One whose file went away is forgotten.
			Folder.Put("weak", u8"lost");
			Look();
			CHECK_EQ(Host::Refused().size(), size_t{2});
			CHECK(FileSystem::remove(Folder.Path / (std::string("lost") + STRATA_LIB_EXT)));
			Look();
			CHECK(!Host::RunWeak("lost", Why) && Has(Why, "there is no library 'lost' that was refused"));
			// One that was refused under the name of an app that runs says nothing of that app.
			Folder.Put("weak", u8"contacts");
			Look();
			CHECK_EQ(Host::Refused().size(), size_t{2});
			CHECK_EQ(Said(), FStrings{});
		});

		Run("apps: an upgrade that runs out of memory while the newer versions take over leaves every app at its older one", [&]
		{
			const FFolder Folder;
			FStrings Errors;
			std::string ErrorText;
			Folder.Put("grown-1.0");
			Folder.Put("leaf-1.0");
			Host::LookAgain(Errors);
			CHECK(Host::Open(Storage("no_memory"), ErrorText) && Host::Install({"leaf"}, ErrorText));
			Folder.Put("grown-1.1");
			Folder.Put("leaf-1.1");
			Host::LookAgain(Errors);
			const auto Versions = []
			{
				std::string Out;
				for (const Host::FAppInfo& App : Host::Apps())
				{
					Out += App.Name == "grown" || App.Name == "leaf" ? App.Name + " " + App.Version + " < " + App.Newer + "; " : "";
				}
				return Out;
			};
			const std::string Before = Versions();
			CHECK(Has(Before, "grown 1.0 < 1.1; ") && Has(Before, "leaf 1.0 < 1.1; "));
			for (const int After : {0, 1})
			{
				Core::FMountedApps::RunOutOfMemoryOnceForTests(After);
				CHECK(!Host::Upgrade({"grown", "leaf"}, ErrorText));
				CHECK_EQ(Versions(), Before);
			}
			CHECK(Host::Upgrade({"grown", "leaf"}, ErrorText));
			CHECK(Has(Versions(), "grown 1.1 < ; ") && Has(Versions(), "leaf 1.1 < ; "));
			CHECK(Host::Close(ErrorText));
		});

		Run("apps: a library built without the protections runs only when the administrator says so, for what it lacks today", []
		{
			const FFolder Folder;
			Folder.Put("weak");
			FLoginWorld const World;
			const Server::FHeaders Root = LogIn("admin", AdminPw);
			FRemote const Got = AskAs(Root, "POST", "/api/apps/look", FJsonDoc::object());
			const FJsonDoc Weak = AppIn(Got.Body, "weak");
			CHECK(Weak["state"] == "refused" && Weak["weak"] == true);
			CHECK(Has(Weak["why"].get<std::string>(), std::string("it was built without protections this server has (") + FirstLackedByWeak));
			CHECK(!Has(Got.Body.dump(), Folder.Path.filename().string())); // the server's folder is not the screen's business
			CHECK_EQ(AskAs(Root, "POST", "/api/apps/weak/install", FJsonDoc::object()).Status, 422);
			CHECK(Has(AskAs(Root, "POST", "/api/apps/nothing/run_anyway", FJsonDoc::object()).Body.dump(), "there is no library 'nothing' that was refused"));
			{ // chosen when its file is gone already
				const FileSystem::path File = Folder.Path / (std::string("weak") + STRATA_LIB_EXT);
				FileSystem::rename(File, Folder.Path / "aside");
				std::string Gone;
				CHECK(!Host::RunWeak("weak", Gone) && Has(Gone, "could not load it"));
				FileSystem::rename(Folder.Path / "aside", File);
				AskAs(Root, "POST", "/api/apps/look", FJsonDoc::object());
			}
			{ // chosen when the list has it no more: the answer is no, without where the file is, and the choice is not kept
				const std::string List = Core::Utf8Of(Folder.Path / "allowed");
				std::ofstream(Folder.Path / "allowed") << "# nothing\n";
				Host::LoadOnlyListed(List);
				const FRemote Refused = AskAs(Root, "POST", "/api/apps/weak/run_anyway", FJsonDoc::object());
				CHECK(Refused.Status == 422 && Has(Refused.Body.dump(), "'weak' is not taken: it is not on the list"));
				CHECK(!Has(Refused.Body.dump(), Folder.Path.filename().string()));
				AsSystem([](FEnv& Env)
				{ CHECK(Base::Search(Env["ir.config_parameter"], FDomain{{"key", ST_EQ, "strata.apps.weak"}}).IsEmpty()); });
				CHECK(AppIn(AskAs(Root, "POST", "/api/apps/look", FJsonDoc::object()).Body, "weak").at("weak") == false); // nor is it offered again
				Host::ReadAppsNoMore();
				CHECK(Has(AskAs(Root, "POST", "/api/apps/look", FJsonDoc::object()).Body.dump(), "looks for apps when it starts, and only then"));
				Host::LoadOnlyListed("");
				CHECK(AppIn(AskAs(Root, "POST", "/api/apps/look", FJsonDoc::object()).Body, "weak").at("weak") == true);
			}
			CHECK_EQ(AppIn(AskAs(Root, "POST", "/api/apps/weak/run_anyway", FJsonDoc::object()).Body, "weak").at("state"), "uninstalled");
			AsSystem([](FEnv& Env)
			{ CHECK_EQ(Base::Search(Env["ir.config_parameter"], FDomain{{"key", ST_EQ, "strata.apps.weak"}}).Get("value").AsStr().substr(0, 31), ("run without: " + std::string(FirstLackedByWeak)).substr(0, 31)); });
			CHECK(Host::Refused().empty()); // it is mounted now, and refused no more
			CHECK_EQ(AppIn(AskAs(Root, "POST", "/api/apps/weak/install", FJsonDoc::object()).Body, "weak").at("state"), "installed");
			FStrings Again;
			Host::MountDir(Folder.Path.string(), Again); // its folder mounted once more: nothing in it is read again, and it is not refused
			CHECK(Again.empty() && Host::Refused().empty());
			FileSystem::rename(Folder.Path / (std::string("weak") + STRATA_LIB_EXT), Folder.Path / "aside"); // it runs on without its file, and what was accepted is still said
			CHECK_EQ(AskAs(Root, "POST", "/api/apps/look", FJsonDoc::object()).Body.at("found"), FJsonDoc::array());
			std::vector<Host::FAppProblem> Problems;
			std::string ErrorText;
			CHECK(Host::CheckApps("", Problems, ErrorText));
			CHECK(std::ranges::any_of(Problems, [](const Host::FAppProblem& One)
			{ return One.App == "weak" && One.Kind == Host::FAppProblem::Note && Has(One.Text, std::string("runs anyway, as the admin chose, though it was built without ") + FirstLackedByWeak); }));
			CHECK(Has(AskAs(Root, "POST", "/api/apps/weak/run_anyway", FJsonDoc::object()).Body.dump(), "there is no library 'weak' that was refused")); // nothing is left to accept
			CHECK_EQ(AskAs(Root, "POST", "/api/apps/contacts/run_anyway", FJsonDoc::object()).Status, 422);
		});
	}

	// The status an answer has, and how long whoever asked is told to wait: "503 1", "200 ".
	std::string StatusAndWait(const Server::FReply& Reply)
	{
		std::string Wait;
		for (const auto& [Name, Value] : Reply.Headers)
		{
			Wait = (Name == "Retry-After") ? Value : Wait;
		}
		return std::to_string(Reply.Status) + " " + Wait;
	}
	// Reads a partner in an environment of its own, as any work of a request does.
	void ReadOnce()
	{
		const Host::FEnvPtr Handle = Host::NewEnv();
		const FEnv Env(Handle.get());
		static_cast<void>(Base::Search(Env["res.partner"], FDomain().Limit(1)));
	}

	void OtherClassesTests()
	{
		Run("other classes: a request that meets those another server made follows, and is answered with them; where that is not possible it is to come again", []
		{
			const FFolder Folder;
			Folder.Put("grown-1.0");
			Look();
			Begin({"grown"});
			const Server::FHeaders Who = AdminHeaders();
			const auto Ask = [&Who]
			{ return Server::Handle("POST", "/api/models/grown.thing/search", "{}", Who); };
			const auto Serial = []
			{ return Core::TheRuntime().OwningDatabase().ModelRegistry->SerialNumber(); };
			CHECK_EQ(StatusAndWait(Ask()), "200 ");
			const int64_t Second = ChangeClassesElsewhere();
			CHECK_EQ(StatusAndWait(Ask()), "200 ");
			CHECK_EQ(ClassesNumberHere(), Second);

			// Many at once: each is answered, and one of them alone followed.
			const uint64_t Before = Serial();
			const int64_t Third = ChangeClassesElsewhere();
			std::array<Server::FReply, 4> Replies;
			{
				std::vector<std::jthread> Askers;
				Askers.reserve(Replies.size());
				for (Server::FReply& Reply : Replies)
				{
					Askers.emplace_back([&Ask, &Reply]
					{ Reply = Ask(); });
				}
			}
			CHECK(std::ranges::all_of(Replies, [](const Server::FReply& Reply) noexcept
			{ return Reply.Status == 200; }));
			CHECK_EQ(ClassesNumberHere(), Third);
			CHECK_EQ(Serial(), Before + 1);

			// What is declared there is not what is declared here: nobody is answered with either, and the operator alone is told why.
			const std::string Own = Core::FingerprintOf(Core::TheRuntime().OwningDatabase().Given);
			ChangeClassesElsewhere("of something else");
			{
				const FHeardLog Log;
				for (int Times = 0; Times < 2; ++Times)
				{
					const Server::FReply Reply = Ask();
					CHECK(StatusAndWait(Reply).size() > std::string("503 ").size() && StatusAndWait(Reply).starts_with("503 "));
					CHECK(!Has(Reply.Body, "declared") && !Has(Reply.Body, "are others here"));
				}
				CHECK(Has(Log.Text(), "the models and fields made in this database are others here"));
			}
			CHECK(Core::IsLeftBehind() && ClassesNumberHere() == Third);
			const int64_t Last = ChangeClassesElsewhere(Own);
			std::string Problems;
			Server::FollowOtherServers(Problems);
			CHECK_EQ(Problems, "");
			CHECK_EQ(StatusAndWait(Ask()), "200 ");
			CHECK_EQ(ClassesNumberHere(), Last);
		});

		Run("other classes: work that met them is done once more when nothing of it was saved, and never when something was", []
		{
			Begin({});
			const auto Made = []
			{
				uint32_t Out = 0;
				AsSystem([&Out](FEnv& Env)
				{ Out = Base::Search(Env["res.partner"], FDomain{{"name", ST_EQ, "Made once"}}).Num(); });
				return Out;
			};
			int Times = 0;
			const auto Answer = [&Times](bool bSaves)
			{
				Times = 0;
				return Server::AnswerOrProblem("the work", [&Times, bSaves]
				{
					if (++Times == 1)
					{
						if (bSaves)
						{
							AsSystem([](FEnv& Env)
							{
								Base::Create(Env["res.partner"], Env.Vals({{"name", "Made once"}}));
								Env.Commit();
							});
						}
						ChangeClassesElsewhere();
					}
					ReadOnce();
					return Server::Reply(FJsonDoc{{"times", Times}});
				});
			};
			CHECK_EQ(StatusAndWait(Answer(false)), "200 ");
			CHECK_EQ(Times, 2);
			const Server::FReply Half = Answer(true);
			CHECK_EQ(StatusAndWait(Half), "409 ");
			CHECK_EQ(JsonOf(Half)["error"]["name"].get<std::string>(), "SavedInPart");
			CHECK_EQ(Times, 1);
			Server::TakeUpClasses();
			CHECK_EQ(Made(), 1U);
		});

		Run("other classes: a server follows while every connection is taken, and a broken rule has the same name after it", []
		{
			Begin({"trclash"});
			const auto RuleNames = []
			{
				FStrings Out;
				for (const char* Model : {"trclash.order", "trclash.order.line"})
				{
					const Core::FModelClass* const Class = Core::TheRuntime().OwningDatabase().ModelRegistry->Get(Core::FindPermanentName(Model));
					for (const Core::FModelClass::FRule& Rule : Class->Rules)
					{
						Out.push_back(Rule.Store.Name);
					}
				}
				return Out;
			};
			const FStrings Named = RuleNames();
			CHECK(Named.size() == 2 && Named.at(0) != Named.at(1));
			const int64_t Second = ChangeClassesElsewhere();
			{
				const int Patience = Core::GTurnPatienceMs;
				Core::GMostConnections = 1;
				Core::GTurnPatienceMs = 20; // whoever waits for one is refused at once: nothing frees the one held here
				const Core::FConnectionTurn Held = Core::TheRuntime().OwningDatabase().Connections.TakeTurn();
				std::string Problem;
				std::jthread([&Problem]
				{
					try
					{
						Server::TakeUpClasses();
					}
					catch (const std::exception& Exception)
					{
						Problem = Exception.what();
					}
				})
					.join();
				Core::GMostConnections = 64;
				Core::GTurnPatienceMs = Patience;
				CHECK_EQ(Problem, "");
			}
			CHECK_EQ(ClassesNumberHere(), Second);
			CHECK_EQ(RuleNames(), Named);
		});
	}

	void MountingLiveAppTestsEach()
	{
		UpgradeTests();
		OtherClassesTests();
		InstallTests();
	}
} // namespace

extern const FArea MountingLiveAppTests;
constinit const FArea MountingLiveAppTests("live apps", {&AppTroutes, &AppThooked, &AppTserved, &AppTcoin, &AppTadds, &AppTindex, &AppTclash, &AppTrclash, &AppTrelclash, &AppTstaff, &AppTkeepOut}, MountingLiveAppTestsEach);
