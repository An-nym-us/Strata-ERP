// Starting on a database whose apps were set up with another build (problem 356): an app whose build is another is brought to
// this server's as the database opens, its new screens and menus with it, and the server's log says so; nothing is done when
// nothing changed; a database with no build noted only gets this one noted; a failure stops the start and takes the upgrade
// back but for new columns and rules; servers that start at once take turns, so it is done once, and say while they wait; and
// what an app needs is brought up to date before it. Installing, upgrading and removing take the same turn. An upgrade, by hand
// or at start, takes the apps that inherit the upgraded one along, and all go back when one fails. On PostgreSQL the strata
// program itself is started, as servers are, and one is ended halfway.
#include "databases/DatabasesWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "mounting/AppsFolder.h"
#include "mounting/Runtime.h"
#include "storage/PostgresQuery.h"
#include "worlds/OfTest.h"

#include "basics/AppsChanged.h"
#include "basics/ChildProcess.h"
#include "mounting/AppBuilds.h"
#include "mounting/AppsTurn.h"
#include "mounting/StoredApps.h"
#include "records/Connections.h"
#include "server/Gate.h"
#include "server/ServerJobs.h"
#include "storage/PostgresConnection.h"
#include "storage/Store.h"

#include <libpq-fe.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <shared_mutex>
#include <streambuf>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	namespace FileSystem = std::filesystem;
	using FColumnTexts = std::vector<std::pair<std::string, std::string>>;

	// The rows of a table whose columns hold these texts, as the store has them.
	std::vector<st_id> RowsWith(Core::IStore& Store, const std::string& Table, const FColumnTexts& Columns)
	{
		std::vector<Core::FStoreTerm> Terms;
		for (const auto& [Column, Text] : Columns)
		{
			Core::FStoreTerm& Term = Terms.emplace_back();
			Term.Column = Column;
			Term.OperatorCode = ST_EQ;
			Term.Value = Core::FVal::OfStr(Text);
		}
		return Store.Search(Table, Terms, {});
	}

	// What a column of a row holds, as the store has it: the first row whose columns hold these texts; "" when there is none.
	std::string TextOf(const std::string& Storage, const std::string& Table, const FColumnTexts& Columns, const std::string& Column)
	{
		const std::unique_ptr<Core::IStore> Store = Core::MakeStore(Storage);
		const std::vector<st_id> Ids = RowsWith(*Store, Table, Columns);
		return Ids.empty() ? std::string() : Store->Read(Table, {Ids.front()}, {Column}).at(0).at(0).Text();
	}
	std::string Parameter(const std::string& Storage, const std::string& Key)
	{
		return TextOf(Storage, "ir_config_parameter", {{"key", Key}}, "value");
	}
	// Whether the record an app's data files give this external id is there.
	bool HasRecord(const std::string& Storage, const std::string& Id)
	{
		const size_t Dot = Id.find('.');
		return !TextOf(Storage, "ir_model_data", {{"module", Id.substr(0, Dot)}, {"name", Id.substr(Dot + 1)}}, "res_id").empty();
	}

	// The build the database has noted of an app; "" when none.
	std::string BuildNoted(const std::string& Storage, const std::string& App)
	{
		const std::map<std::string, std::string> Builds = Core::MakeStore(Storage)->LoadAppBuilds();
		const auto Found = Builds.find(App);
		return Found == Builds.end() ? std::string() : Found->second;
	}
	// Notes a build of an app, as another server would: "" takes it away, as a database from before these notes has none.
	void NoteBuild(const std::string& Storage, const std::string& App, const std::string& Build)
	{
		const std::unique_ptr<Core::IStore> Store = Core::MakeStore(Storage);
		Store->Begin();
		Store->KeepAppBuild(App, Build);
		Store->Commit();
	}

	// Leaves in the database what a server with another build of the app would have left: that build, and none of these
	// records of its data files.
	void SetUpByOtherBuild(const std::string& Storage, const std::string& App, const std::string& Build, const FStrings& Without)
	{
		const std::unique_ptr<Core::IStore> Store = Core::MakeStore(Storage);
		Store->Begin();
		Store->KeepAppBuild(App, Build);
		for (const std::string& Id : Without)
		{
			const size_t Dot = Id.find('.');
			const std::vector<st_id> Data = RowsWith(*Store, "ir_model_data", {{"module", Id.substr(0, Dot)}, {"name", Id.substr(Dot + 1)}});
			const std::vector<Core::FVal> Row = Store->Read("ir_model_data", Data, {"model", "res_id"}).at(0);
			std::string Table = Row.at(0).Text();
			std::ranges::replace(Table, '.', '_');
			Store->Remove(Table, {NumberAs<st_id>(Row.at(1).IntValue)});
			Store->Remove("ir_model_data", Data);
		}
		Store->Commit();
	}

	// What this program writes to its log (std::cerr) while it lives, which the test reads as another thread writes it.
	class FServerLog final : public std::streambuf
	{
	public:
		FServerLog() noexcept(false)
		{
			std::cerr.rdbuf(this);
		}
		~FServerLog() override
		{
			TakeDown("giving the log back", [this]
			{ std::cerr.rdbuf(Was); });
		}
		FServerLog(const FServerLog&) = delete;
		FServerLog& operator=(const FServerLog&) = delete;
		FServerLog(FServerLog&&) = delete;
		FServerLog& operator=(FServerLog&&) = delete;
		std::string Text() const
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			return Written;
		}

	protected:
		std::streamsize xsputn(const char* Bytes, std::streamsize Count) override
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			Written.append(Bytes, NumberAs<size_t>(Count));
			return Count;
		}
		int_type overflow(int_type Byte) override
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			Written += traits_type::eq_int_type(Byte, traits_type::eof()) ? std::string() : std::string(1, traits_type::to_char_type(Byte));
			return traits_type::not_eof(Byte);
		}

	private:
		std::streambuf* Was = std::cerr.rdbuf(); // where the log went before
		mutable std::mutex Mutex{};
		std::string Written{};
	};

	// Storage that a test can open again: on PostgreSQL a schema of its own, in memory a store kept under a name.
	std::string Reopenable(const char* Name)
	{
		return OnPostgres() ? FreshSchema(Name) : "memory:" + std::string(Name);
	}
	// The database closed and opened again, as a server that starts again does: "" when it opened.
	std::string Reopen(const std::string& Storage)
	{
		std::string Why;
		Host::Close(Why);
		return Host::Open(Storage, Why) ? std::string() : "refused: " + Why;
	}
	void Look()
	{
		FStrings Errors;
		Host::LookAgain(Errors);
	}

	// Whether PostgreSQL answers a question about the test database, with one value, with some row.
	bool PostgresSays(const char* Question, const std::string& Value) noexcept
	{
		PGconn* Connection = PQconnectdb(Program().Postgres.c_str());
		const std::array<const char*, 1> Values{{Value.c_str()}};
		PGresult* Answer = PQexecParams(Connection, Question, 1, nullptr, Values.data(), nullptr, nullptr, 0);
		const bool bSays = PQresultStatus(Answer) == PGRES_TUPLES_OK && PQntuples(Answer) > 0;
		PQclear(Answer);
		PQfinish(Connection);
		return bSays;
	}

	// What a schema's name is in pg_stat_activity: its connections are named after it.
	std::string ConnectionsNamed(const std::string& Storage)
	{
		const size_t From = Storage.find('[') + 1;
		return "strata:" + Storage.substr(From, Storage.find(']') - From);
	}

	// Runs `Work` while another server holds the turn to change the apps: it waits, says so in the log, and is done once the
	// turn is free. Gives what Work gave.
	// `Meanwhile` is done while it waits.
	bool WaitsForTheTurn(
		const std::string& Storage, const std::function<bool()>& Work, const std::function<void()>& Meanwhile = []() noexcept {})
	{
		const FServerLog Log;
		Core::FConnections Pool(Core::MakeStore(Storage));
		std::optional<Core::FAppsTurn> Held(std::in_place, Pool); // another server, changing the apps
		std::atomic<bool> bDone = false;
		std::atomic<bool> bWorked = false;
		std::thread Server([&]
		{
			bWorked = Work();
			bDone = true;
		});
		CHECK(Becomes([&]
		{ return bDone || Has(Log.Text(), "s for the turn to change the apps of the database, held by "); }));
		CHECK(!bDone);
		// It waits holding no transaction between its tries, so no lock of the database either; only the holder has one open.
		CHECK(!SomeoneWaitsForALock(Storage));
		CHECK(!OnPostgres() || !PostgresSays("SELECT 1 FROM pg_stat_activity WHERE application_name = $1 AND state <> 'idle' AND xact_start < now() - interval '1 second' HAVING count(*) > 1",
		                                     ConnectionsNamed(Storage)));
		CHECK(Has(Log.Text(), OnPostgres() ? "held by " + ConnectionsNamed(Storage) + " (process " : "held by another server"));
		std::this_thread::sleep_for(std::chrono::milliseconds(500)); // it tries again meanwhile, and says no more for a while
		const std::string Said = Log.Text();
		CHECK_EQ(Said.find("for the turn"), Said.rfind("for the turn"));
		Meanwhile();
		Held.reset();
		Server.join();
		return bDone && bWorked;
	}

	// A folder of apps for the strata program, which this program does not mount: each app's library under its name.
	struct FServerApps
	{
		FileSystem::path Path = OwnTempPath("start"), Files = OwnTempPath("startfiles");
		FServerApps() noexcept(false)
		{
			FileSystem::create_directories(Path);
			FileSystem::create_directories(Files);
		}
		~FServerApps()
		{
			DropFolder(Path);
			DropFolder(Files);
		}
		FServerApps(const FServerApps&) = delete;
		FServerApps& operator=(const FServerApps&) = delete;
		FServerApps(FServerApps&&) = delete;
		FServerApps& operator=(FServerApps&&) = delete;
		// The library of a fixture takes the place of the app's.
		void Put(const std::string& Fixture, const std::string& App) const
		{
			FileSystem::copy_file(FileSystem::path(STRATA_FIXTURES_DIR) / (Fixture + STRATA_LIB_EXT), Path / (App + STRATA_LIB_EXT), FileSystem::copy_options::overwrite_existing);
		}
		// What a server of the database with these apps is started with, as one more computer starts it: it opens the
		// database and ends (strata prepare-database, told nothing).
		[[nodiscard]] FStrings Words(const std::string& Storage, const FStrings& More) const
		{
			FStrings Out = {"prepare-database", Core::Utf8Of(Path), "--apps-trust-folder", "--allow-unsafe-start", "--db", Storage, "--jobs", "0", "--data-dir", Core::Utf8Of(Files), "--secrets", Core::Utf8Of(Files)};
			Out.insert(Out.end(), More.begin(), More.end());
			return Out;
		}
		// Such a server, run to its end: what it ended with, and what it said.
		[[nodiscard]] Core::FProgramResult Start(const std::string& Storage, const FStrings& More = {}) const
		{
			return Core::RunToEnd(StrataProgram(), Words(Storage, More), {}, "{}", []() noexcept
			{ return true; });
		}
	};

	// One such server while it runs: what it said so far is read as it says it.
	class FRunningServer
	{
	public:
		FRunningServer(const FServerApps& Apps, const std::string& Storage, const FStrings& More = {})
		{
			Child = std::make_unique<Core::FChildProcess>(StrataProgram(), Apps.Words(Storage, More), [this](const std::string& Line)
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				Lines += Line + "\n";
			});
			Child->WriteLine("{}");
		}
		FRunningServer(const FRunningServer&) = delete;
		FRunningServer& operator=(const FRunningServer&) = delete;
		FRunningServer(FRunningServer&&) = delete;
		FRunningServer& operator=(FRunningServer&&) = delete;
		~FRunningServer() = default;
		std::string Said() const
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			return Lines;
		}
		// Whether it says this, waiting for it while it runs.
		bool Says(const std::string& Part) const
		{
			return Becomes([&]
			{ return Has(Said(), Part) || !Child->IsRunning(); }) &&
			       Has(Said(), Part);
		}
		// What it ended with, once it ended by itself.
		std::optional<int> Ended() const
		{
			Becomes([&]() noexcept
			{ return Child->EndedWith().has_value(); });
			return Child->EndedWith();
		}
		bool HasEnded() const noexcept
		{
			return !Child->IsRunning();
		}
		void Kill()
		{
			Child->Stop(0);
		}

	private:
		mutable std::mutex Mutex{};
		std::string Lines{};
		std::unique_ptr<Core::FChildProcess> Child{}; // after what it writes to: it may say something until it is gone
	};

	// Whether a connection of the database holds a name of IStore::LockKey: none does between two pieces of work. Asked of
	// PostgreSQL alone.
	bool HoldsAName(const std::string& Storage)
	{
		return OnPostgres() && PostgresSays("SELECT 1 FROM pg_locks l JOIN pg_stat_activity a ON a.pid = l.pid WHERE l.locktype = 'advisory' AND l.granted AND a.application_name = $1",
		                                    ConnectionsNamed(Storage));
	}

	std::string Said(const Core::FProgramResult& Result)
	{
		std::string Out;
		for (const std::string& Line : Result.Lines)
		{
			Out += Line + "\n";
		}
		return Out;
	}

	// An app of one model with something of every kind it can declare, for its build to be told apart from another.
	Core::FAppDef Declared()
	{
		using Core::FVal;
		using Core::MakePermanentName;
		Core::FAppDef App;
		App.Name = "tbuilt";
		App.Data.push_back({.Name = "views/one.xml", .Bytes = "<odoo/>"});
		Core::FModelDef& Model = App.Models.emplace_back();
		Model.Name = MakePermanentName("t.built");
		Model.Inherit = {MakePermanentName("t.parent")};
		const st_name Whole = MakePermanentName("t.whole");
		const st_name WholeId = MakePermanentName("whole_id");
		const st_name Description = MakePermanentName("description");
		Model.Delegates = {{Whole, WholeId}};
		Model.Attributes = {{Description, FVal::OfStr("Built")}};
		Core::FFieldDef& Field = Model.Fields.emplace_back();
		Field.Name = MakePermanentName("name");
		Field.Type = ST_F_CHAR;
		const st_name Size = MakePermanentName("size");
		Field.Attributes = {{Size, FVal::OfInt(5)}};
		const Core::FConstraintDef::FCondition Named{.Field = MakePermanentName("name"), .OperatorCode = ST_IN, .Value = FVal::OfStr("x"), .Ids = {1, 2}};
		Model.Constraints.push_back({.Kind = ST_C_CHECK, .Name = MakePermanentName("named"), .Fields = {MakePermanentName("name")}, .Check = {Named}, .Message = "Not that name"});
		Model.RecordRules.push_back({.Key = MakePermanentName("own"), .TextKey = "Built,own", .Sentence = "Their own", .Domain = {Named}, .Perms = ST_PERM_READ, .Flags = 1});
		Model.RuleSwitches.push_back({.Rule = "own", .Role = "base.group_user", .Mode = 1});
		return App;
	}
	Core::FModelDef& ModelOf(Core::FAppDef& App) noexcept
	{
		return App.Models.front();
	}
	Core::FVal Kind(uint32_t Type, int64_t Number) noexcept
	{
		Core::FVal Value;
		Value.Type = Type;
		Value.IntValue = Number;
		return Value;
	}
	Core::FVal Fraction(double Number) noexcept
	{
		Core::FVal Value;
		Value.Type = ST_FLOAT;
		Value.FloatValue = Number;
		return Value;
	}
	Core::FVal Bytes(std::string Text) noexcept
	{
		Core::FVal Value = Core::FVal::OfStr(std::move(Text));
		Value.Type = ST_BYTES;
		return Value;
	}
	Core::FConstraintDef::FCondition& CheckOf(Core::FAppDef& App) noexcept
	{
		return ModelOf(App).Constraints.front().Check.front();
	}

	// Each a change to one thing the app declares: every one gives another build.
	using FChange = std::pair<const char*, void (*)(Core::FAppDef&)>;
	auto EveryChange()
	{
		return std::to_array<FChange>({
			{"the model's name", [](Core::FAppDef& App)
		{ ModelOf(App).Name = Core::MakePermanentName("t.other"); }},
			{"whether it extends one", [](Core::FAppDef& App) noexcept
		{ ModelOf(App).bExtends = true; }},
			{"a model it inherits", [](Core::FAppDef& App)
		{ ModelOf(App).Inherit = {Core::MakePermanentName("t.other")}; }},
			{"the model it delegates to", [](Core::FAppDef& App)
		{ ModelOf(App).Delegates.at(0).first = Core::MakePermanentName("t.other"); }},
			{"the field it delegates through", [](Core::FAppDef& App)
		{ ModelOf(App).Delegates.at(0).second = Core::MakePermanentName("other_id"); }},
			{"a model attribute's key", [](Core::FAppDef& App)
		{ ModelOf(App).Attributes.at(0).first = Core::MakePermanentName("order"); }},
			{"a model attribute's text", [](Core::FAppDef& App)
		{ ModelOf(App).Attributes.at(0).second = Core::FVal::OfStr("Other"); }},
			{"a value's kind", [](Core::FAppDef& App)
		{ ModelOf(App).Fields.at(0).Attributes.at(0).second = Kind(ST_BOOL, 5); }},
			{"a value's number", [](Core::FAppDef& App)
		{ ModelOf(App).Fields.at(0).Attributes.at(0).second = Core::FVal::OfInt(6); }},
			{"a value's fraction", [](Core::FAppDef& App)
		{ ModelOf(App).Attributes.at(0).second = Fraction(0.25); }},
			{"a value's bytes", [](Core::FAppDef& App)
		{ ModelOf(App).Attributes.at(0).second = Bytes("ab"); }},
			{"a field's name", [](Core::FAppDef& App)
		{ ModelOf(App).Fields.at(0).Name = Core::MakePermanentName("title"); }},
			{"a field's type", [](Core::FAppDef& App)
		{ ModelOf(App).Fields.at(0).Type = ST_F_TEXT; }},
			{"a field attribute's key", [](Core::FAppDef& App)
		{ ModelOf(App).Fields.at(0).Attributes.at(0).first = Core::MakePermanentName("index"); }},
			{"a rule's kind", [](Core::FAppDef& App)
		{ ModelOf(App).Constraints.at(0).Kind = ST_C_UNIQUE; }},
			{"a rule's name", [](Core::FAppDef& App)
		{ ModelOf(App).Constraints.at(0).Name = Core::MakePermanentName("titled"); }},
			{"a rule's field", [](Core::FAppDef& App)
		{ ModelOf(App).Constraints.at(0).Fields = {Core::MakePermanentName("title")}; }},
			{"a rule's message", [](Core::FAppDef& App)
		{ ModelOf(App).Constraints.at(0).Message = "Not that one"; }},
			{"a condition's field", [](Core::FAppDef& App)
		{ CheckOf(App).Field = Core::MakePermanentName("title"); }},
			{"a condition's operator", [](Core::FAppDef& App) noexcept
		{ CheckOf(App).OperatorCode = ST_NOT_IN; }},
			{"a condition's value", [](Core::FAppDef& App)
		{ CheckOf(App).Value = Core::FVal::OfStr("y"); }},
			{"a condition's ids", [](Core::FAppDef& App)
		{ CheckOf(App).Ids = {1, 3}; }},
			{"a record rule's key", [](Core::FAppDef& App)
		{ ModelOf(App).RecordRules.at(0).Key = Core::MakePermanentName("theirs"); }},
			{"what a record rule's sentence is translated under", [](Core::FAppDef& App)
		{ ModelOf(App).RecordRules.at(0).TextKey = "Built,theirs"; }},
			{"a record rule's sentence", [](Core::FAppDef& App)
		{ ModelOf(App).RecordRules.at(0).Sentence = "Theirs"; }},
			{"a record rule's conditions", [](Core::FAppDef& App)
		{ ModelOf(App).RecordRules.at(0).Domain.clear(); }},
			{"what a record rule is for", [](Core::FAppDef& App)
		{ ModelOf(App).RecordRules.at(0).Perms = ST_PERM_ALL; }},
			{"a record rule's flags", [](Core::FAppDef& App)
		{ ModelOf(App).RecordRules.at(0).Flags = 2; }},
			{"the rule a switch is for", [](Core::FAppDef& App)
		{ ModelOf(App).RuleSwitches.at(0).Rule = "theirs"; }},
			{"the role a switch is for", [](Core::FAppDef& App)
		{ ModelOf(App).RuleSwitches.at(0).Role = "base.group_system"; }},
			{"how a switch works", [](Core::FAppDef& App)
		{ ModelOf(App).RuleSwitches.at(0).Mode = 2; }},
			{"what it says it is for", [](Core::FAppDef& App)
		{ App.Summary = "Something else"; }},
			{"a data file's name", [](Core::FAppDef& App)
		{ App.Data.at(0).Name = "views/two.xml"; }},
			{"a data file's bytes", [](Core::FAppDef& App)
		{ App.Data.at(0).Bytes = "<odoo></odoo>"; }},
		});
	}

	// What a look for another server's change of apps says is wrong with it; "" when nothing is.
	std::string ProblemsOfLook(bool bSoonAgain = false)
	{
		std::string Problems;
		CHECK_EQ(Server::FollowOtherServers(Problems), bSoonAgain);
		return Problems;
	}
	// Leaves in the database what a server leaves that installs an app, or removes it: the app's own row.
	void SetState(const std::string& Storage, const std::string& App, const char* State)
	{
		const std::unique_ptr<Core::IStore> Store = Core::MakeStore(Storage);
		Store->Update("ir_module_module", RowsWith(*Store, "ir_module_module", {{"name", App}}), {{"state", Core::FVal::OfStr(State)}});
	}

	// The apps below load a data file that says so here, in the order they are loaded, and keeps a record of it.
	constinit TOfTest<FStrings> GLoaded;
	constinit TOfTest<std::string> GFailsToLoad; // the one of them whose file cannot be loaded now
	constexpr TMethod<void()> NoteLoad{"note_load"};
	void LoadedNow(const FEnv& Env, const std::string& App)
	{
		GLoaded->push_back(App);
		Base::Create(Env[App + ".loaded"], Env.Vals({{"name", App}}));
		if (App == *GFailsToLoad)
		{
			throw FError("this file fails on purpose");
		}
	}
	// The apps that `Work` loaded, in their order; or why it was refused.
	std::string LoadedBy(const std::function<std::string()>& Work)
	{
		GLoaded->clear();
		const std::string Why = Work();
		std::string Out = Why.empty() ? "" : "refused: " + Why;
		for (const std::string& App : *GLoaded)
		{
			Out += (Out.empty() ? "" : " ") + App;
		}
		return Out;
	}
	std::string LoadedByUpgrade(const char* App)
	{
		return LoadedBy([&]
		{
			std::string Why;
			return Host::Upgrade({App}, Why) ? std::string() : Why;
		});
	}
	// How often each of these apps was loaded for good: what was taken back does not count.
	std::string TimesLoaded(const std::string& Storage, const FStrings& Apps)
	{
		const std::unique_ptr<Core::IStore> Store = Core::MakeStore(Storage);
		std::string Out;
		for (const std::string& App : Apps)
		{
			Out += (Out.empty() ? "" : " ") + std::to_string(RowsWith(*Store, App + "_loaded", {{"name", App}}).size());
		}
		return Out;
	}
	// The list of shifting's things as a browser gets it: whether it shows the name, and after it what the leaf adds.
	bool ListHasBothParts()
	{
		const std::string Arch = Post("/api/models/shifting.thing/get_views", ParseJson(R"({"views": [[false, "list"]]})")).Body.at("views").at("list").at("arch").get<std::string>();
		const size_t Name = Arch.find("name=\"name\"");
		const size_t Leaves = Arch.find("name=\"leaves\"");
		return Name != std::string::npos && Leaves != std::string::npos && Name < Leaves;
	}

} // namespace

#define NOTING_APP(Entry, Name, Depends)                                                                                            \
	STRATA_STATIC_APP(Entry, Name, "1.0", Depends)                                                                                  \
	{                                                                                                                               \
		App.Model(Name ".loaded").Field("name", Char()).Method(NoteLoad, [](TCall<void()>& Self) { LoadedNow(Self.Env(), Name); }); \
		App.Data("data/noted.xml", "<odoo><function model=\"" Name ".loaded\" name=\"note_load\"/></odoo>");                        \
	}
// Each inherits the one before, and their names sort the other way round; one that inherits none; and one that inherits an
// app of a library through another.
NOTING_APP(AppTzfirst, "tzfirst", "")
NOTING_APP(AppTysecond, "tysecond", "tzfirst")
NOTING_APP(AppTxthird, "txthird", "tysecond")
NOTING_APP(AppTwaside, "twaside", "")
NOTING_APP(AppTvtwig, "tvtwig", "shiftleaf")

namespace
{
	void MountingStartUpgradeTestsEach()
	{
		Run("apps: upgrading an app takes along every app that inherits it, straight or through another, the inherited one first, and base takes them all", []
		{
			const std::string Storage = Reopenable("alonghand");
			CHECK(Start(Storage) && Install({"txthird", "twaside"}));
			const FStrings All = {"tzfirst", "tysecond", "txthird", "twaside"};
			CHECK_EQ(LoadedByUpgrade("txthird"), "txthird"); // none inherits it
			CHECK_EQ(LoadedByUpgrade("tysecond"), "tysecond txthird");
			CHECK_EQ(LoadedBy([]
			{ return Post("/api/apps/tzfirst/upgrade").Error(); }),
			         "tzfirst tysecond txthird"); // as the Apps screen asks for it
			CHECK_EQ(LoadedByUpgrade("twaside"), "twaside");
			CHECK_EQ(LoadedByUpgrade("base"), "twaside tzfirst tysecond txthird");
			const std::string Times = "3 4 5 3"; // the install too
			CHECK_EQ(TimesLoaded(Storage, All), Times);
			// One that fails in the middle: what was done before it is taken back, and what comes after it is not begun.
			*GFailsToLoad = "tysecond";
			const std::string Refused = LoadedByUpgrade("tzfirst");
			CHECK(Has(Refused, "refused: app 'tysecond', data/noted.xml") && Has(Refused, "this file fails on purpose tzfirst tysecond") && !Has(Refused, "txthird"));
			CHECK_EQ(TimesLoaded(Storage, All), Times);
			GFailsToLoad->clear();
			std::string Why;
			CHECK(Host::Uninstall("txthird", Why)); // one that is not installed is not taken along
			CHECK_EQ(LoadedByUpgrade("tzfirst"), "tzfirst tysecond");
		});

		Run("apps: a newer version takes along the apps that inherit it with no newer version of their own, which leave what it put in its new fields; when one fails the version before goes on", []
		{
			const std::string Storage = Reopenable("alongnewer");
			const FFolder Folder;
			Folder.Put("shifting-1.0");
			Folder.Put("shiftleaf-1.0");
			Look();
			std::string Why;
			CHECK(Host::RegisterStatic(&AppTvtwig, Why));
			CHECK(Start(Storage) && Install({"tvtwig"}));
			{
				const Host::FEnvPtr Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				Base::Create(Env["shifting.thing"], Env.Vals({{"name", "one"}}));
				Env.Commit();
			}
			const std::string LeafBuild = BuildNoted(Storage, "shiftleaf");
			SetUpByOtherBuild(Storage, "shiftleaf", LeafBuild, {"shiftleaf.menu_leaf"}); // gone, until its files are loaded again
			Folder.Put("shifting-1.1");
			Look();
			*GFailsToLoad = "tvtwig";
			CHECK(Has(LoadedByUpgrade("shifting"), "this file fails on purpose"));
			CHECK_EQ(Core::TheRuntime().Apps.Find("shifting")->Version, "1.0");
			CHECK_EQ(TextOf(Storage, "ir_module_module", {{"name", "shifting"}}, "latest_version"), "1.0");
			CHECK(!HasRecord(Storage, "shifting.menu_notes") && !HasRecord(Storage, "shiftleaf.menu_leaf") && ListHasBothParts());
			GFailsToLoad->clear();
			CHECK_EQ(LoadedByUpgrade("shifting"), "tvtwig");
			CHECK_EQ(TextOf(Storage, "ir_module_module", {{"name", "shifting"}}, "latest_version"), "1.1");
			CHECK(HasRecord(Storage, "shifting.menu_notes") && HasRecord(Storage, "shiftleaf.menu_leaf") && ListHasBothParts());
			// The leaf has a part in the same model: its turn fills no default and works out nothing where the thing's turn did.
			CHECK_EQ(TextOf(Storage, "shifting_thing", {{"name", "one"}}, "mood"), "shifted");
			CHECK_EQ(TextOf(Storage, "shifting_thing", {{"name", "one"}}, "title"), "given");
		});

		Run("apps: a newer version may change a view and what hangs on it in another of its files", []
		{
			const std::string Storage = Reopenable("alongcalled");
			const FFolder Folder;
			Folder.Put("shifting-1.0");
			Look();
			CHECK(Start(Storage) && Install({"shifting"}));
			Folder.Put("shifting-1.3");
			Look();
			CHECK_EQ(Post("/api/apps/shifting/upgrade").Error(), "");
			const std::string Arch = Post("/api/models/shifting.thing/get_views", ParseJson(R"({"views": [[false, "list"]]})")).Body.at("views").at("list").at("arch").get<std::string>();
			CHECK(Has(Arch, "name=\"note\"") && Has(Arch, "Called"));
		});

		Run("apps: a newer version whose view another app's part no longer fits is refused, and both apps, their fields and the view stay as they were", []
		{
			const std::string Storage = Reopenable("alongview");
			const FFolder Folder;
			Folder.Put("shifting-1.0");
			Folder.Put("shiftleaf-1.0");
			Look();
			CHECK(Start(Storage) && Install({"shiftleaf"}) && ListHasBothParts());
			const std::string Build = BuildNoted(Storage, "shifting");
			const std::string LeafBuild = BuildNoted(Storage, "shiftleaf");
			Folder.Put("shifting-1.3");
			Look();
			const FRemote Refused = Post("/api/apps/shifting/upgrade");
			CHECK_EQ(Refused.Status, 422);
			CHECK(Has(Refused.Error(), "shifting.thing.list.leaves"));
			CHECK(ListHasBothParts() && !HasRecord(Storage, "shifting.menu_notes"));
			CHECK(BuildNoted(Storage, "shifting") == Build && BuildNoted(Storage, "shiftleaf") == LeafBuild);
			CHECK_EQ(TextOf(Storage, "ir_module_module", {{"name", "shifting"}}, "latest_version"), "1.0");
			CHECK_EQ(Core::TheRuntime().Apps.Find("shifting")->Version, "1.0");
			// Both go on: the leaf's field is there, the new version's is not.
			CHECK_EQ(Post("/api/models/shifting.thing/create", ParseJson(R"({"values": {"name": "after", "leaves": 3}})")).Status, 200);
			CHECK(Post("/api/models/shifting.thing/create", ParseJson(R"({"values": {"name": "after", "note": "new"}})")).Status >= 400);
		});

		Run("apps at start: an app brought up to date takes along every app that inherits it, after it, and all go back when one fails", []
		{
			const std::string Storage = Reopenable("alongstart");
			const FStrings All = {"tzfirst", "tysecond", "txthird", "twaside"};
			CHECK(Start(Storage) && Install({"txthird", "twaside"}));
			const std::string Own = BuildNoted(Storage, "tzfirst");
			const std::string Third = BuildNoted(Storage, "txthird");
			const std::string Other(Core::BuildDigits, 'a');
			std::string Why;
			CHECK(Host::Close(Why));
			NoteBuild(Storage, "tzfirst", Other);
			NoteBuild(Storage, "txthird", ""); // a database from before the notes has none: set up again, it gets it noted
			const std::string Once = "1 1 1 1";
			const std::string Twice = "2 2 2 1";
			*GFailsToLoad = "tysecond";
			const std::string Refused = LoadedBy([&]
			{ return Reopen(Storage); });
			CHECK(Has(Refused, "app 'tzfirst' could not be brought up to date as the database opened") && Has(Refused, "app 'tysecond', data/noted.xml"));
			CHECK_EQ(*GLoaded, (FStrings{"tzfirst", "tysecond"}));
			CHECK_EQ(TimesLoaded(Storage, All), Once);
			CHECK(BuildNoted(Storage, "tzfirst") == Other && BuildNoted(Storage, "txthird").empty());
			GFailsToLoad->clear();
			{
				const FServerLog Log;
				CHECK_EQ(LoadedBy([&]
				{ return Reopen(Storage); }),
				         "tzfirst tysecond txthird");
				CHECK_EQ(Log.Text(), "strata: app 'tzfirst' is brought from build " + Other + " of version 1.0 to this server's build " + Own +
				                         " as the database opens\nstrata: set up again as well, as what they inherit is brought up to date: apps 'txthird', 'tysecond'\n");
			}
			CHECK_EQ(TimesLoaded(Storage, All), Twice);
			CHECK(BuildNoted(Storage, "tzfirst") == Own && BuildNoted(Storage, "txthird") == Third);
			CHECK_EQ(LoadedBy([&]
			{ return Reopen(Storage); }),
			         ""); // nothing changed since
			// An app that is new to the database is set up as such, not as one that was there and is taken along.
			CHECK(Host::Uninstall("txthird", Why) && Host::Close(Why));
			Core::MakeStore(Storage)->SaveApps({"base", "tzfirst", "tysecond", "txthird", "twaside"});
			NoteBuild(Storage, "tzfirst", Other);
			const FServerLog Log;
			CHECK_EQ(LoadedBy([&]
			{ return Reopen(Storage); }),
			         "tzfirst tysecond txthird");
			CHECK(Has(Log.Text(), "is brought up to date: app 'tysecond'\n"));
		});

		Run("apps at start: a build is told by every part of what the app declares, by nothing of where its code is, and a file of text by its lines whatever ends them", []
		{
			const Core::FAppDef Before = Declared();
			const std::string Build = Core::BuildOf(Before);
			CHECK_EQ(Build.size(), Core::BuildDigits);
			CHECK_EQ(Core::BuildOf(Declared()), Build);
			for (const auto& [What, Change] : EveryChange())
			{
				Core::FAppDef After = Declared();
				RequirePointed(Change)(After);
				if (Core::BuildOf(After) == Build)
				{
					Fail(__FILE__, __LINE__, std::string("a change of ") + What + " gives the same build");
				}
			}
			Core::FAppDef Ending = Declared();
			Core::FAppDef Moved = Declared(); // where one text ends and the next begins counts
			Ending.Data.at(0) = {.Name = "views/a", .Bytes = "bc"};
			Moved.Data.at(0) = {.Name = "views/ab", .Bytes = "c"};
			CHECK(Core::BuildOf(Ending) != Core::BuildOf(Moved));
			Core::FAppDef Coded = Declared();
			ModelOf(Coded).Methods.push_back({.Method = 1, .FunctionPointer = &Coded, .Thunk = nullptr}); // where code is changes every time a library is loaded
			CHECK_EQ(Core::BuildOf(Coded), Build);
			const auto WithData = [](const std::string& Bytes) // the files of an app are views of bytes it keeps
			{
				Core::FAppDef App = Declared();
				App.Data.at(0).Bytes = Bytes;
				return Core::BuildOf(App);
			};
			CHECK_EQ(WithData("<odoo>\r\n<data/>\r\n</odoo>\r\n"), WithData("<odoo>\n<data/>\n</odoo>\n")); // as Windows and Linux check it out
			CHECK(WithData("a\rb") != WithData("ab"));                                                      // a CR alone stays
			CHECK(WithData("a\r") != WithData("a"));                                                        // and one at the end
			CHECK(WithData(std::string("\0a\r\nb", 5)) != WithData(std::string("\0a\nb", 4)));              // a picture's bytes stay
		});

		Run("apps at start: the database's build of an app at this version is told apart from this server's, or found not noted", []
		{
			const FFolder Folder;
			Folder.Put("shifting-1.0");
			Look();
			const std::string Own = Core::BuildOf(*Core::TheRuntime().Apps.Find("shifting"));
			const std::string Other(Core::BuildDigits, 'a');
			const auto Compared = [](const char* Version, const std::string& Build)
			{
				Core::FStoredApps Stored;
				Stored.Versions["shifting"] = Version;
				if (!Build.empty())
				{
					Stored.Builds["shifting"] = Build;
				}
				const Core::FBuildsNoted Noted = Core::CompareBuilds(Core::TheRuntime(), Stored, {"shifting", "ghost"});
				return std::string(Noted.Other.contains("shifting") ? "other" : "") + (Noted.Unnoted.contains("shifting") ? "unnoted" : "");
			};
			CHECK_EQ(Compared("1.0", Own), "");
			CHECK_EQ(Compared("1.0", Other), "other");
			CHECK_EQ(Compared("1.0", ""), "unnoted");
			CHECK_EQ(Compared("0.9", Other), ""); // of another version: set up as such
			CHECK_EQ(Compared("", ""), "");       // new to the database
		});

		Run("apps at start: the build noted of an app is kept with the transaction, and taken back with it", []
		{
			const std::string Storage = Reopenable("shiftkept");
			CHECK(Start(Storage));
			const std::unique_ptr<Core::IStore> Store = Core::MakeStore(Storage);
			const std::string A(Core::BuildDigits, 'a');
			const std::string B(Core::BuildDigits, 'b');
			const std::string C(Core::BuildDigits, 'c');
			Store->KeepAppBuild("tkept", A); // without a transaction: kept at once, and no later one takes it back
			Store->Begin();
			Store->Rollback();
			CHECK_EQ(BuildNoted(Storage, "tkept"), A);
			Store->Begin();
			Store->KeepAppBuild("tkept", B);
			Store->Commit();
			Store->Begin();
			Store->Rollback();
			CHECK_EQ(BuildNoted(Storage, "tkept"), B);
			Store->Begin();
			Store->KeepAppBuild("tkept", C);
			Store->KeepAppBuild("tkept", "");
			Store->KeepAppBuild("tother", A);
			Store->Rollback();
			CHECK_EQ(BuildNoted(Storage, "tkept"), B);
			CHECK_EQ(BuildNoted(Storage, "tother"), "");
			Store->Begin();
			Store->KeepAppBuild("tkept", "");
			Store->Commit();
			CHECK_EQ(BuildNoted(Storage, "tkept"), "");
		});

		Run("apps at start: nothing is brought up to date when nothing changed", []
		{
			const std::string Storage = Reopenable("shiftsame");
			const FFolder Folder;
			Folder.Put("shifting-1.0");
			Look();
			CHECK(Start(Storage) && Install({"shifting"}));
			const std::string Build = BuildNoted(Storage, "shifting");
			CHECK_EQ(Build, Core::BuildOf(*Core::TheRuntime().Apps.Find("shifting")));
			const FServerLog Log;
			CHECK_EQ(Reopen(Storage), "");
			CHECK_EQ(Parameter(Storage, "shifting.loads"), "1");
			CHECK_EQ(BuildNoted(Storage, "shifting"), Build);
			CHECK(!Has(Log.Text(), "shifting"));
		});

		Run("apps at start: an app set up with another build is brought to this one as the database opens, with its screens and menus, and the log says so", []
		{
			const std::string Storage = Reopenable("shiftnew");
			const FFolder Folder;
			Folder.Put("shifting-1.0b");
			Look();
			CHECK(Start(Storage) && Install({"shifting"}));
			const std::string Own = BuildNoted(Storage, "shifting");
			const std::string Other(Core::BuildDigits, 'a');
			std::string Why;
			CHECK(Host::Close(Why));
			SetUpByOtherBuild(Storage, "shifting", Other, {"shifting.thing_form", "shifting.menu_notes"});
			CHECK(!HasRecord(Storage, "shifting.thing_form") && !HasRecord(Storage, "shifting.menu_notes"));
			const FServerLog Log;
			CHECK_EQ(Reopen(Storage), "");
			CHECK_EQ(Log.Text(), "strata: app 'shifting' is brought from build " + Other + " of version 1.0 to this server's build " + Own + " as the database opens\n");
			CHECK(HasRecord(Storage, "shifting.thing_form") && HasRecord(Storage, "shifting.menu_notes"));
			CHECK_EQ(Parameter(Storage, "shifting.loads"), "2");
			CHECK_EQ(BuildNoted(Storage, "shifting"), Own);
			const Host::FEnvPtr Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			CHECK(Has(std::string(Env.Ref("shifting.thing_form").Get("arch").AsStr()), "note")); // the field it brought is on the screen
			const FRecordset Thing = Base::Create(Env["shifting.thing"], Env.Vals({{"name", "one"}, {"note", "noted"}}));
			CHECK_EQ(std::string(Thing.Get("note").AsStr()), "noted");
		});

		Run("apps at start: a database with no build noted of an app only notes this one, and says Upgrade brings the app up to date", []
		{
			const std::string Storage = Reopenable("shiftunnoted");
			const FFolder Folder;
			Folder.Put("shifting-1.0");
			Look();
			CHECK(Start(Storage) && Install({"shifting"}));
			const std::string Own = BuildNoted(Storage, "shifting");
			NoteBuild(Storage, "shifting", ""); // as every database made before the builds were noted
			CHECK_EQ(BuildNoted(Storage, "shifting"), "");
			{
				const FServerLog Log;
				CHECK_EQ(Reopen(Storage), "");
				CHECK_EQ(Log.Text(), "strata: the database noted no build of app 'shifting' yet: this server's is noted, and nothing is set up again; "
				                     "press Upgrade in Apps to bring the screens, menus and data up to date with this build\n");
			}
			CHECK_EQ(BuildNoted(Storage, "shifting"), Own);
			CHECK_EQ(Parameter(Storage, "shifting.loads"), "1");
			NoteBuild(Storage, "shifting", "");
			std::string Why;
			CHECK(Host::Upgrade({"shifting"}, Why)); // what the log says to do
			CHECK_EQ(Parameter(Storage, "shifting.loads"), "2");
			CHECK_EQ(BuildNoted(Storage, "shifting"), Own);
		});

		Run("apps at start: an upgrade that fails stops the start, names the apps, and is taken back", []
		{
			const std::string Storage = Reopenable("shiftfail");
			const FFolder Folder;
			Folder.Put("shifting-1.0");
			Folder.Put("shiftleaf-1.0");
			Look();
			CHECK(Start(Storage) && Install({"shiftleaf"}));
			const std::string Build = BuildNoted(Storage, "shifting");
			std::string Why;
			CHECK(Host::Close(Why));
			Folder.Put("shifting-1.2"); // its data files name a menu there is none of
			Folder.Put("shiftleaf-1.1");
			Look();
			const FServerLog Log;
			const std::string Refused = Reopen(Storage);
			CHECK(Has(Refused, "refused: apps 'shifting', 'shiftleaf' could not be brought up to date as the database opened, and the upgrade was taken back "
			                   "but for the new tables, columns and rules of the database, which stay until a server sets the apps up again: app 'shifting', views/broken.xml"));
			CHECK_EQ(Log.Text(), "strata: app 'shifting' is brought from version 1.0 to 1.2 as the database opens\nstrata: app 'shiftleaf' is brought from version 1.0 to 1.1 as the database opens\n");
			CHECK_ERROR("no database is open", Host::Installed());
			CHECK_EQ(TextOf(Storage, "ir_module_module", {{"name", "shifting"}}, "latest_version"), "1.0");
			CHECK_EQ(TextOf(Storage, "ir_module_module", {{"name", "shiftleaf"}}, "latest_version"), "1.0");
			CHECK_EQ(BuildNoted(Storage, "shifting"), Build);
			CHECK_EQ(Parameter(Storage, "shifting.loads"), "1");
			CHECK(!HasRecord(Storage, "shifting.menu_notes"));
		});

		Run("apps at start: what an app needs is brought up to date before it", []
		{
			const std::string Storage = Reopenable("shiftneeds");
			const FFolder Folder;
			Folder.Put("shifting-1.0");
			Folder.Put("shiftleaf-1.0");
			Look();
			CHECK(Start(Storage) && Install({"shiftleaf"}));
			std::string Why;
			CHECK(Host::Close(Why));
			Folder.Put("shiftleaf-1.1"); // its new menu is under one that the new version of shifting brings
			Folder.Put("shifting-1.1");
			Look();
			CHECK_EQ(Reopen(Storage), "");
			CHECK(HasRecord(Storage, "shifting.menu_notes") && HasRecord(Storage, "shiftleaf.menu_leaf_notes"));
			CHECK_EQ(BuildNoted(Storage, "shifting"), Core::BuildOf(*Core::TheRuntime().Apps.Find("shifting")));
			CHECK_EQ(BuildNoted(Storage, "shiftleaf"), Core::BuildOf(*Core::TheRuntime().Apps.Find("shiftleaf")));
		});

		Run("apps at start: an app installed again notes the build it is set up with", []
		{
			const std::string Storage = Reopenable("shiftagain");
			const FFolder Folder;
			Folder.Put("shifting-1.0");
			Look();
			CHECK(Start(Storage) && Install({"shifting"}));
			const std::string Own = BuildNoted(Storage, "shifting");
			std::string Why;
			CHECK(Host::Uninstall("shifting", Why));
			NoteBuild(Storage, "shifting", std::string(Core::BuildDigits, 'c')); // as if another build had been there before
			CHECK(Install({"shifting"}));
			CHECK_EQ(BuildNoted(Storage, "shifting"), Own);
		});

		Run("apps at start: a server that looks for another's change of apps waits for no request when nothing changed", []
		{
			const std::string Storage = Reopenable("shiftlook");
			CHECK(Start(Storage));
			std::shared_lock<std::shared_mutex> Request(Core::TheRuntime().Mutex); // a request at work
			std::atomic<bool> bLooked = false;
			std::atomic<bool> bFollowed = false;
			std::thread Planner([&]
			{
				std::string Why;
				bFollowed = Host::FollowStoredApps(Why);
				bLooked = true;
			});
			CHECK(Becomes([&]() noexcept
			{ return bLooked.load(); }));
			Request.unlock();
			Planner.join();
			CHECK(bFollowed);
		});

		Run("apps at start: a server that cannot take a change up as it is shuts its gate for none, says why once, and is left behind until it can (531)", []
		{
			const std::string Storage = Reopenable("shiftcannot");
			const FFolder Folder;
			Folder.Put("shifting-1.0");
			Look();
			CHECK(Start(Storage) && Install({"shifting"}));
			const std::string Own = BuildNoted(Storage, "shifting");
			Server::SetGatePatience(300); // whoever asks for the gate is refused, as a request is inside
			{
				const Server::FInside Request(Server::Gate());
				CHECK_EQ(ProblemsOfLook(), "");
				CHECK(!Core::IsLeftBehind());
				NoteBuild(Storage, "shifting", std::string(Core::BuildDigits, 'a'));
				CHECK_EQ(ProblemsOfLook(), "nobody is answered from the database until this server can take up the change of apps that another server made: app 'shifting' of this server is another build than another server of the database "
				                           "set it up with since: start this server again");
				CHECK_EQ(ProblemsOfLook(), "");
				CHECK(Core::IsLeftBehind());
				NoteBuild(Storage, "shifting", Own);
				CHECK_EQ(ProblemsOfLook(), "");
				CHECK(!Core::IsLeftBehind()); // the database is as this server has it again
				Core::MakeStore(Storage)->SaveApps({"base", "shifting", "ghost"});
				CHECK(Has(ProblemsOfLook(), "app 'ghost' is installed in the database, and this server has no library of it: put that version's library in its apps folder"));
				CHECK_EQ(ProblemsOfLook(), "");
				NoteBuild(Storage, "shifting", std::string(Core::BuildDigits, 'a'));
				Core::MakeStore(Storage)->SaveApps({"base", "shifting"});
				CHECK(Has(ProblemsOfLook(), "another build")); // another reason than the last is said
				NoteBuild(Storage, "shifting", Own);
				CHECK_EQ(ProblemsOfLook(), "");
				CHECK(!Core::IsLeftBehind());
				Core::MakeStore(Storage)->SaveApps({"base"});
				SetState(Storage, "shifting", "uninstalled");
				const FServerLog Log;
				Server::TryJob([](std::string& Problems)                                // as the server's planner does
				{ CHECK(Server::FollowOtherServers(Problems)); });                      // to be looked at again soon
				CHECK(Has(Log.Text(), "the server is busy with work that takes long")); // what can be taken up waits for the requests
				CHECK(Core::IsLeftBehind());                                            // and nobody new is let in meanwhile
			}
			CHECK_EQ(ProblemsOfLook(), "");
			CHECK(!Core::IsLeftBehind());
			CHECK_EQ(Host::Installed(), (FStrings{"base"}));
			Server::SetGatePatience(Server::GatePatience);
		});

		Run("apps at start: a change that cannot be taken up leaves a server behind also while another goes on changing the apps (907)", []
		{
			const std::string Storage = Reopenable("shiftbehind");
			const FFolder Folder;
			Folder.Put("shifting-1.0");
			Look();
			CHECK(Start(Storage) && Install({"shifting"}));
			{
				Core::FConnections Pool(Core::MakeStore(Storage));
				const Core::FAppsTurn Held(Pool);
				CHECK_EQ(ProblemsOfLook(), ""); // nothing is changed yet: it goes on
				CHECK(!Core::IsLeftBehind());
				Core::MakeStore(Storage)->SaveApps({"base", "shifting", "ghost"});
				CHECK(Has(ProblemsOfLook(OnPostgres()), "app 'ghost' is installed in the database, and this server has no library of it")); // said, and looked at again soon
				CHECK(Core::IsLeftBehind());
				CHECK_EQ(ProblemsOfLook(OnPostgres()), "");
				CHECK(Core::IsLeftBehind());
			}
			CHECK_EQ(ProblemsOfLook(), ""); // the turn has ended, and the change is there still
			CHECK(Core::IsLeftBehind());
			Core::MakeStore(Storage)->SaveApps({"base", "shifting"});
			CHECK_EQ(ProblemsOfLook(), "");
			CHECK(!Core::IsLeftBehind());
			// One whose library came into the folder meanwhile is found there, also while the turn is held.
			Folder.Put("shiftleaf-1.0");
			{
				Core::FConnections Pool(Core::MakeStore(Storage));
				const Core::FAppsTurn Held(Pool);
				Core::MakeStore(Storage)->SaveApps({"base", "shifting", "shiftleaf"});
				CHECK_EQ(ProblemsOfLook(OnPostgres()), "");
				CHECK(!Core::IsLeftBehind());
				Core::MakeStore(Storage)->SaveApps({"base", "shifting"});
			}
		});

		Run("apps at start: a server takes up another's change of apps in its turn, and never writes the list of apps", []
		{
			const std::string Storage = Reopenable("shiftfollow");
			const FFolder Folder;
			Folder.Put("shifting-1.0");
			Folder.Put("shiftleaf-1.0");
			Look();
			CHECK(Start(Storage) && Install({"shiftleaf"}));
			std::string Why;
			CHECK(Host::Close(Why));
			for (const char* App : {"shifting", "shiftleaf"})
			{
				SetState(Storage, App, "uninstalled");
			}
			Core::MakeStore(Storage)->SaveApps({"base"});
			CHECK_EQ(Reopen(Storage), "");
			// Another server has saved the list, and holds the turn until the rest is saved too.
			const FStrings List = {"base", "shifting"};
			Core::MakeStore(Storage)->SaveApps({List.begin(), List.end()});
			for (const char* App : {"shifting", "shiftleaf"})
			{
				SetState(Storage, App, "installed");
			}
			{
				Core::FConnections Pool(Core::MakeStore(Storage));
				const Core::FAppsTurn Held(Pool);
				CHECK_EQ(ProblemsOfLook(OnPostgres()), ""); // memory does not tell who holds it: it is tried for, and left
				CHECK(!Core::IsLeftBehind());
				Core::NoteLeftBehind(true); // one that was left behind stays so while another has the turn: nothing is taken up yet
				CHECK_EQ(ProblemsOfLook(OnPostgres()), "");
				CHECK(Core::IsLeftBehind());
				CHECK(Host::FollowStoredApps(Why));
				CHECK_EQ(Host::Installed(), (FStrings{"base"}));
			}
			CHECK_EQ(ProblemsOfLook(), "");
			CHECK(!Core::IsLeftBehind());
			CHECK_EQ(Host::Installed(), (FStrings{"base", "shifting", "shiftleaf"}));
			CHECK_EQ(Core::MakeStore(Storage)->LoadApps(), List); // as the other server left it, whatever this one runs
		});

		Run("apps at start: an app may add a field to what the server reads of its apps as it takes its turn", []
		{
			const std::string Storage = Reopenable("shiftparam");
			const FFolder Folder;
			Folder.Put("shifting-1.0p");
			Look();
			CHECK(Start(Storage));
			CHECK(Install({"shifting"}));
			std::string Why;
			CHECK(Host::Uninstall("shifting", Why));
		});

		Run("apps at start: the other servers are told of a change of apps once the database has it", []
		{
			const std::string Storage = Reopenable("shifttold");
			const FFolder Folder;
			Folder.Put("shifting-1.0");
			Look();
			CHECK(Start(Storage));
			FStrings Seen; // what the database said of the app each time the others were told
			Core::AppsChanged::TellOthersBy([&]
			{
				const FColumnTexts Row = {{"name", "shifting"}};
				Seen.push_back(TextOf(Storage, "ir_module_module", Row, "state") + " " + TextOf(Storage, "ir_module_module", Row, "latest_version"));
			});
			CHECK(Install({"shifting"}));
			std::string Why;
			CHECK(Host::Upgrade({"shifting"}, Why)); // with the same library
			Folder.Put("shifting-1.1");
			Look();
			CHECK(Host::Upgrade({"shifting"}, Why)); // with a newer one
			CHECK(Host::Uninstall("shifting", Why));
			CHECK_EQ(Reopen(Storage), "");
			Core::AppsChanged::TellOthersBy(nullptr);
			CHECK_EQ(Seen, (FStrings{"installed 1.0", "installed 1.0", "installed 1.1", "uninstalled 1.1", "uninstalled 1.1"}));
		});

		Run("apps at start: a database that cannot open while nothing is brought up to date says only why", []
		{
			const std::string Storage = Reopenable("shiftshut");
			CHECK(Start(Storage));
			std::string Why;
			CHECK(Host::Close(Why));
			{
				const std::unique_ptr<Core::IStore> Store = Core::MakeStore(Storage);
				Store->Begin();
				Store->Remove("ir_module_module", RowsWith(*Store, "ir_module_module", {{"name", "base"}})); // as if it was cut short
				Store->Remove("res_users", {1});
				Store->Commit();
			}
			CHECK_EQ(Reopen(Storage), "refused: the database has users but not the system user (id 1, base.user_root), whom everything the system does names; "
			                          "it cannot be opened until res_users has it back");
		});

		Run("apps at start: a database opens in its turn: a server that holds it is waited for, without a transaction, and said in the log", []
		{
			const std::string Storage = Reopenable("shiftturn");
			CHECK(Start(Storage));
			std::string Why;
			CHECK(Host::Close(Why));
			CHECK(WaitsForTheTurn(Storage, [&]
			{
				std::string Refused;
				return Host::Open(Storage, Refused);
			}));
			// Open, it holds the turn no more: the connection it held it with ended its transaction as it went to work for requests.
			CHECK(!HoldsAName(Storage));
			Core::FConnections Pool(Core::MakeStore(Storage));
			const Core::FAppsTurn Free(Pool); // nobody holds it
		});

		Run("apps at start: installing, upgrading and removing an app take the turn, and are refused once another server changed the apps or their builds", []
		{
			const std::string Storage = Reopenable("shiftothers");
			const FFolder Folder;
			Folder.Put("shifting-1.0");
			Folder.Put("shiftleaf-1.0");
			Look();
			CHECK(Start(Storage));
			std::string Why;
			CHECK(WaitsForTheTurn(Storage, []
			{ return Install({"shiftleaf"}); }));
			CHECK(WaitsForTheTurn(Storage, [&]
			{ return Host::Upgrade({"shifting"}, Why); }));
			CHECK(WaitsForTheTurn(Storage, [&]
			{ return Host::Uninstall("shiftleaf", Why); }));
			const std::set<std::string> Here = {"base", "shifting"};
			CHECK(Host::Installed() == FStrings(Here.begin(), Here.end()));
			Core::MakeStore(Storage)->SaveApps({"base", "shifting", "shiftleaf"}); // another server installed it
			CHECK(!Host::Upgrade({"shifting"}, Why) && Why == "another server of this database changed its apps a moment ago: this server takes that up within half a minute, try again then");
			CHECK(!Install({"shiftleaf"}, &Why) && Has(Why, "another server of this database changed its apps"));
			CHECK(!Host::Uninstall("shifting", Why) && Has(Why, "another server of this database changed its apps"));
			Core::MakeStore(Storage)->SaveApps(Here);
			const auto SetVersion = [&](const char* Version)
			{
				const std::unique_ptr<Core::IStore> Store = Core::MakeStore(Storage);
				Store->Update("ir_module_module", RowsWith(*Store, "ir_module_module", {{"name", "shifting"}}), {{"latest_version", Core::FVal::OfStr(Version)}});
			};
			SetVersion("1.1"); // another server upgraded it
			CHECK(!Host::Upgrade({"shifting"}, Why) && Has(Why, "another server of this database changed its apps"));
			SetVersion("1.0");
			NoteBuild(Storage, "shifting", std::string(Core::BuildDigits, 'a')); // another server brought it to its build
			const std::string Refused = "app 'shifting' of this server is another build than another server set the database up with: start this server again first, which brings it to this build";
			CHECK(!Host::Upgrade({"shifting"}, Why) && Why == Refused);
			CHECK(!Install({"shiftleaf"}, &Why) && Why == Refused);
			CHECK(!Host::Uninstall("shifting", Why) && Why == Refused);
			CHECK(!Host::FollowStoredApps(Why) && Why == "app 'shifting' of this server is another build than another server of the database set it up with since: start this server again");
			Core::MakeStore(Storage)->SaveApps({"base", "shifting", "shiftleaf"});
			CHECK(!Host::FollowStoredApps(Why));
			CHECK(Host::Installed() == FStrings(Here.begin(), Here.end())); // nothing is built on the classes of another build
			Core::MakeStore(Storage)->SaveApps(Here);
			CHECK_EQ(Reopen(Storage), ""); // started again, it brings the app to its build
			CHECK(Host::Upgrade({"shifting"}, Why));
		});

		Run("apps at start: servers that open their databases at once prepare each schema in turn, with no time limit, and hold nothing after", []
		{
			if (!OnPostgres())
			{
				Skip("a database is prepared on PostgreSQL alone");
				return;
			}
			const std::string Storage = FreshSchema("shiftprepare");
			const std::string Key = "strata: preparing the schema " + ConnectionsNamed(Storage).substr(7);
			const std::string Limited = Storage + " options='-c lock_timeout=1000 -c statement_timeout=1000'";
			// Another server, preparing this database: the lock is of the bare name, not one of LockKey, whose names are a schema's
			// own, as the schema may not be there yet.
			Core::FPostgresConnection Holder(Program().Postgres);
			const auto Prepare = [&]
			{
				Holder.RunStatement("BEGIN", "preparing beside");
				Core::FParams Named;
				Named.Add(Core::FVal::OfStr(Key));
				Holder.RunPrepared("SELECT pg_advisory_xact_lock(hashtextextended($1::text, 0))", Named, "preparing beside");
			};
			Prepare();
			std::unique_ptr<Core::IStore> Opened;
			std::unique_ptr<Core::IStore> Beside;
			std::atomic<bool> bPrepared = false;
			std::thread Server([&]
			{
				Opened = Core::MakeStore(Limited);
				bPrepared = true;
			});
			CHECK(Becomes([&]
			{ return bPrepared || SomeoneWaitsForALock(Storage); })); // one that does not wait is seen at once
			Beside = Core::MakeStore(FreshSchema("shiftprepareb"));   // another schema waits for nobody
			std::this_thread::sleep_for(std::chrono::seconds(3));     // three times either limit
			CHECK(!bPrepared && SomeoneWaitsForALock(Storage));
			Holder.RunStatement("ROLLBACK", "preparing beside");
			Server.join();
			CHECK(bPrepared && !HoldsAName(Storage));
			// Another connection of a database that is open prepares nothing, and waits for no one who does
			Prepare();
			std::unique_ptr<Core::IStore> Further;
			std::atomic<bool> bConnected = false;
			std::thread Request([&]
			{
				Further = Opened->Connect();
				bConnected = true;
			});
			CHECK(Becomes([&]
			{ return bConnected || SomeoneWaitsForALock(Storage); }));
			CHECK(bConnected);
			Holder.RunStatement("ROLLBACK", "preparing beside");
			Request.join();
			CHECK(!HoldsAName(Storage));
		});

		Run("apps at start: no time limit of the database ends the turn of a server at work, nor another's wait for it", []
		{
			if (!OnPostgres())
			{
				Skip("the limits are PostgreSQL's");
				return;
			}
			const std::string Storage = FreshSchema("shiftlimits") + " options='-c lock_timeout=1000 -c statement_timeout=1000 -c idle_in_transaction_session_timeout=1000'";
			Core::FConnections First(Core::MakeStore(Storage));
			Core::FConnections Second(Core::MakeStore(Storage));
			std::optional<Core::FAppsTurn> Held(std::in_place, First);
			std::atomic<bool> bTook = false;
			std::string Failed;
			std::thread Waiter([&]
			{
				try
				{
					const Core::FAppsTurn Turn(Second);
				}
				catch (const std::exception& Problem)
				{
					Failed = Problem.what();
				}
				bTook = true;
			});
			std::this_thread::sleep_for(std::chrono::seconds(3)); // three times every limit: each would have ended something
			CHECK(!bTook && HoldsAName(Storage));
			Held.reset();
			Waiter.join();
			CHECK_EQ(Failed, "");
		});

		Run("apps at start: no time limit of the database ends the work done in the turn, whichever part of it takes long", []
		{
			if (!OnPostgres())
			{
				Skip("the limits are PostgreSQL's");
				return;
			}
			const std::string Storage = FreshSchema("shiftlong") + " options='-c lock_timeout=2000 -c statement_timeout=2000 -c idle_in_transaction_session_timeout=2000'";
			const FFolder Folder;
			Folder.Put("shifting-1.0s"); // each part of it takes longer than every limit
			Look();
			CHECK(Start(Storage));
			CHECK(Install({"shifting"}));
			std::string Why;
			CHECK(Host::Upgrade({"shifting"}, Why));
			CHECK(Host::Uninstall("shifting", Why));
			CHECK_EQ(Why, "");
		});

		Run("apps at start: a connection the database dropped while a server waited for its turn is made again", []
		{
			if (!OnPostgres())
			{
				Skip("only a database of its own drops a connection");
				return;
			}
			const std::string Storage = Reopenable("shiftdropped");
			CHECK(Start(Storage));
			std::string Why;
			CHECK(Host::Close(Why));
			const auto OpenAgain = [&]
			{
				std::string Refused;
				return Host::Open(Storage, Refused);
			};
			// The one it asks for the turn with is left: ended just as it asks, it would tell of itself (its last word is ROLLBACK).
			CHECK(WaitsForTheTurn(Storage, OpenAgain, [&]
			{ CHECK(PostgresSays("SELECT pg_terminate_backend(pid) FROM pg_stat_activity WHERE application_name = $1 AND state = 'idle' AND query <> 'ROLLBACK'", ConnectionsNamed(Storage))); }));
		});

		Run("apps at start: a renamed field loses nothing when its app's build is taken back and forward again", []
		{
			if (!OnPostgres())
			{
				Skip("a program keeps nothing in memory for the next one; the store's part is tested on both (StoreTests)");
				return;
			}
			const std::string Storage = FreshSchema("shiftrename");
			const FServerApps Apps;
			const auto StartWith = [&](const char* Build)
			{
				Apps.Put(Build, "shifting");
				return Apps.Start(Storage).Code;
			};
			const auto Rows = [&]
			{ return Core::MakeStore(Storage); };
			Apps.Put("shifting-1.0", "shifting");
			CHECK_EQ(Apps.Start(Storage, {"-i", "shifting"}).Code, 0);
			const st_id One = Rows()->Insert("shifting_thing", {{"name", Core::FVal::OfStr("one")}}, {});
			CHECK_EQ(StartWith("shifting-1.0r"), 0); // the same version, where the name is called label
			CHECK_EQ(TextOf(Storage, "shifting_thing", {{"label", "one"}}, "label"), "one");
			Rows()->Update("shifting_thing", {One}, {{"label", Core::FVal::OfStr("two")}});
			CHECK_EQ(StartWith("shifting-1.0"), 0); // a commit is taken back
			CHECK_EQ(TextOf(Storage, "shifting_thing", {{"name", "two"}}, "name"), "two");
			Rows()->Update("shifting_thing", {One}, {{"name", Core::FVal::OfStr("three")}});
			Rows()->Insert("shifting_thing", {{"name", Core::FVal::OfStr("new")}}, {});
			CHECK_EQ(StartWith("shifting-1.0r"), 0);
			CHECK_EQ(TextOf(Storage, "shifting_thing", {{"label", "three"}}, "label"), "three");
			CHECK_EQ(TextOf(Storage, "shifting_thing", {{"label", "new"}}, "label"), "new");
			const FStrings Columns = StoredColumns(Storage, "shifting_thing");
			CHECK(std::ranges::find(Columns, "name") == Columns.end());
			CHECK(StoredTriggers(Storage, "shifting_thing").empty());
		});

		Run("apps at start: a renamed field's old column that cannot be taken away yet stops nothing, and goes with the next start", []
		{
			if (!OnPostgres())
			{
				Skip("in memory nobody holds a table");
				return;
			}
			const std::string Storage = FreshSchema("shiftheld");
			const FFolder Folder;
			Folder.Put("shifting-1.0r");
			Folder.Put("grown-1.0");
			Look();
			CHECK(Start(Storage) && Install({"shifting", "grown"}));
			const std::unique_ptr<Core::IStore> Other = Core::MakeStore(Storage);
			const auto HasOld = [&]
			{
				const FStrings Columns = StoredColumns(Storage, "shifting_thing");
				return std::ranges::find(Columns, "name") != Columns.end();
			};
			const st_id One = Other->Insert("shifting_thing", {{"label", Core::FVal::OfStr("new")}}, {});
			// As a server leaves it that was ended between the change and taking the old column away.
			Other->EnsureTable("shifting_thing", {Core::FColumnSpec{.Name = "name", .Type = ST_F_CHAR, .bRequired = false, .Digits = -1, .Formerly = {}}});
			Other->Update("shifting_thing", {One}, {{"name", Core::FVal::OfStr("stale")}});
			Other->NoteMovesDone({{.Table = "shifting_thing", .From = "name", .To = "label"}});
			Other->Update("shifting_thing", {One}, {{"label", Core::FVal::OfStr("new")}});
			Other->Begin();
			Other->Read("shifting_thing", {One}, {"label"}); // another server reads the table, and takes its time
			{
				const FServerLog Log;
				CHECK_EQ(Reopen(Storage), "");
				CHECK(Has(Log.Text(), "the column a renamed field had before could not be taken away, and goes with the next change of apps or start: "));
			}
			CHECK_EQ(Other->Read("shifting_thing", {One}, {"label"}).at(0).at(0).Text(), "new");
			Other->Rollback();
			CHECK(HasOld());
			Core::KeepChoices(*Other, {{"grown", "off"}}); // the old one might be a field of the switched-off app
			CHECK_EQ(Reopen(Storage), "");
			CHECK(HasOld());
			Core::KeepChoices(*Other, {{"grown", ""}});
			CHECK_EQ(Reopen(Storage), "");
			CHECK(!HasOld());
			CHECK_EQ(TextOf(Storage, "shifting_thing", {{"label", "new"}}, "label"), "new");
		});

		Run("apps at start: a server told to install what another installed since it opened the database takes that up, and starts", []
		{
			if (!OnPostgres())
			{
				Skip("servers share a database only on PostgreSQL");
				return;
			}
			const std::string Storage = FreshSchema("shifttwice");
			const FServerApps Apps;
			Apps.Put("shifting-1.0", "shifting");
			CHECK_EQ(Apps.Start(Storage, {"-i", "shifting"}).Code, 0);
			const std::unique_ptr<Core::IStore> Other = Core::MakeStore(Storage);
			const auto Leave = [&](bool bInstalled)
			{
				SetState(Storage, "shifting", bInstalled ? "installed" : "uninstalled");
				Core::MakeStore(Storage)->SaveApps(bInstalled ? std::set<std::string>{"base", "shifting"} : std::set<std::string>{"base"});
			};
			Leave(false);
			// The other server takes the turn between the opening and the installing of this one. Should it come too late on a
			// busy computer, the server installs the app itself, and starts as well.
			const std::string Key = Core::TurnKey(*Other);
			const auto Takes = [&]
			{
				Other->Begin();
				const bool bTook = Other->TakeKeyIfFree(Key);
				if (!bTook)
				{
					Other->Rollback();
				}
				return bTook;
			};
			FRunningServer Server(Apps, Storage, {"-i", "shifting"});
			CHECK(Becomes([&]
			{
				const bool bFree = Takes();
				if (bFree)
				{
					Other->Rollback();
				}
				return !bFree || Server.HasEnded();
			}));
			while (!Takes())
			{
			}
			Leave(true);
			Other->Rollback(); // the turn is over
			CHECK(Server.Ended() == 0);
			CHECK(!Has(Server.Said(), "install failed"));
			CHECK_EQ(Core::MakeStore(Storage)->LoadApps(), (FStrings{"base", "shifting"}));
		});

		Run("apps at start: servers started with a new build of an app at its version bring it up to date, once", []
		{
			if (!OnPostgres())
			{
				Skip("servers share a database only on PostgreSQL");
				return;
			}
			const std::string Storage = FreshSchema("shiftreal");
			const FServerApps Apps;
			Apps.Put("shifting-1.0", "shifting");
			Apps.Put("shiftleaf-1.0", "shiftleaf");
			CHECK_EQ(Apps.Start(Storage, {"-i", "shiftleaf"}).Code, 0);
			CHECK(!HasRecord(Storage, "shifting.thing_form") && !HasRecord(Storage, "shifting.menu_notes"));
			Apps.Put("shifting-1.0b", "shifting");   // the same version, with a field, its screen and a menu more
			Apps.Put("shiftleaf-1.0b", "shiftleaf"); // with a menu under that menu
			std::string BothSaid;
			{
				Core::FConnections Pool(Core::MakeStore(Storage));
				std::optional<Core::FAppsTurn> Held(std::in_place, Pool); // so that both wait, and start at once
				FRunningServer const One(Apps, Storage);
				FRunningServer const Two(Apps, Storage);
				CHECK(One.Says("for the turn to change the apps of the database, held by " + ConnectionsNamed(Storage)) &&
				      Two.Says("for the turn to change the apps of the database, held by "));
				Held.reset();
				CHECK(One.Ended() == 0 && Two.Ended() == 0);
				BothSaid = One.Said() + Two.Said();
			}
			CHECK(HasRecord(Storage, "shifting.thing_form") && HasRecord(Storage, "shifting.menu_notes") && HasRecord(Storage, "shiftleaf.menu_leaf_notes"));
			const FStrings Columns = StoredColumns(Storage, "shifting_thing");
			CHECK(std::ranges::find(Columns, "note") != Columns.end());
			CHECK_EQ(Parameter(Storage, "shifting.loads"), "2"); // installed, and brought up to date once
			const size_t Told = BothSaid.find("app 'shifting' is brought from build ");
			CHECK(Told != std::string::npos && BothSaid.find("app 'shifting' is brought from build ", Told + 1) == std::string::npos);
			CHECK(Has(BothSaid, "app 'shiftleaf' is brought from build "));
			const Core::FProgramResult Again = Apps.Start(Storage); // nothing changed since
			CHECK(Again.Code == 0 && !Has(Said(Again), "brought"));
			CHECK_EQ(Parameter(Storage, "shifting.loads"), "2");
		});

		Run("apps: strata on the command line upgrades an app with those that inherit it", []
		{
			if (!OnPostgres())
			{
				Skip("a program keeps nothing in memory for the next one");
				return;
			}
			const std::string Storage = FreshSchema("alongline");
			const FServerApps Apps;
			Apps.Put("shifting-1.0", "shifting");
			Apps.Put("shiftleaf-1.0", "shiftleaf");
			CHECK_EQ(Apps.Start(Storage, {"-i", "shiftleaf"}).Code, 0);
			SetUpByOtherBuild(Storage, "shiftleaf", BuildNoted(Storage, "shiftleaf"), {"shiftleaf.menu_leaf"}); // gone, until its files are loaded again
			CHECK_EQ(Apps.Start(Storage).Code, 0);
			CHECK(!HasRecord(Storage, "shiftleaf.menu_leaf")); // a start changes nothing where no build changed
			CHECK_EQ(Apps.Start(Storage, {"--upgrade", "shifting"}).Code, 0);
			CHECK(HasRecord(Storage, "shiftleaf.menu_leaf"));
		});

		Run("apps at start: an upgrade that fails or is ended halfway leaves the database as it was, and the earlier build is brought back as well", []
		{
			if (!OnPostgres())
			{
				Skip("servers share a database only on PostgreSQL");
				return;
			}
			const std::string Storage = FreshSchema("shiftbroken");
			const FServerApps Apps;
			const FServerApps Others;
			Apps.Put("shifting-1.0", "shifting");
			CHECK_EQ(Apps.Start(Storage, {"-i", "shifting"}).Code, 0);
			const std::string Build = BuildNoted(Storage, "shifting");
			const auto HasRule = [&]
			{
				const FStrings Rules = StoredRules(Storage, "shifting_thing");
				return std::ranges::any_of(Rules, [](const std::string& Rule) noexcept
				{ return Has(Rule, "noted"); });
			};
			CHECK(!HasRule());
			Apps.Put("shifting-1.0c", "shifting"); // the same version, with a data file that names a menu there is none of
			const Core::FProgramResult Failed = Apps.Start(Storage);
			CHECK(Failed.Code == 1 && Has(Said(Failed), "app 'shifting' could not be brought up to date as the database opened, and the upgrade was taken back but for"));
			CHECK(Has(Said(Failed), "menu_nowhere"));
			CHECK_EQ(BuildNoted(Storage, "shifting"), Build);
			CHECK_EQ(Parameter(Storage, "shifting.loads"), "1");
			CHECK(!HasRecord(Storage, "shifting.menu_notes"));
			const FStrings Columns = StoredColumns(Storage, "shifting_thing");
			CHECK(std::ranges::find(Columns, "note") != Columns.end() && HasRule()); // what stays, as the README says
			Apps.Put("shifting-1.0", "shifting");
			CHECK_EQ(Apps.Start(Storage).Code, 0);
			CHECK(!HasRule() && Parameter(Storage, "shifting.loads") == "1"); // a server of the build the database has sets its rules again
			Apps.Put("shifting-1.0d", "shifting");                            // one more menu, whose loading waits until the server is ended
			Others.Put("shifting-1.0b", "shifting");
			{
				FRunningServer Ended(Apps, Storage);
				CHECK(Ended.Says("shifting: the upgrade waits here"));
				FRunningServer const Then(Others, Storage);
				CHECK(Then.Says("held by " + ConnectionsNamed(Storage) + " (process "));
				Ended.Kill();
				CHECK(Then.Ended() == 0 && Has(Then.Said(), "app 'shifting' is brought from build " + Build + " of version 1.0 to this server's build "));
			}
			CHECK_EQ(Parameter(Storage, "shifting.loads"), "2"); // what the ended one did was taken back
			CHECK(HasRecord(Storage, "shifting.menu_notes") && HasRule() && BuildNoted(Storage, "shifting") != Build);
			Apps.Put("shifting-1.0", "shifting"); // taken back to the build before: not refused, and said
			const Core::FProgramResult Back = Apps.Start(Storage);
			CHECK_EQ(Back.Code, 0);
			CHECK(Has(Said(Back), "to this server's build " + Build + " as the database opens"));
			CHECK(Has(Said(Back), "('shifting.menu_notes') is deleted, as the app's data files no longer have it"));
			CHECK(Has(Said(Back), "('shifting.thing_form') is deleted, as the app's data files no longer have it"));
			CHECK(!HasRecord(Storage, "shifting.menu_notes") && !HasRule() && BuildNoted(Storage, "shifting") == Build);
			CHECK_EQ(Parameter(Storage, "shifting.loads"), "3");
		});
	}
} // namespace

extern const FArea MountingStartUpgradeTests;
constinit const FArea MountingStartUpgradeTests("start upgrade", {&AppTzfirst, &AppTysecond, &AppTxthird, &AppTwaside}, MountingStartUpgradeTestsEach);
