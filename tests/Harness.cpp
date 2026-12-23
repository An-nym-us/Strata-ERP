// The tests' own program: lists the tests, runs one of them or all, and says how many checks held.
#include "Harness.h"
#include "basics/ChildProcess.h"
#include "databases/DatabaseServers.h"
#include "storage/PostgresDatabases.h"

#include <cstdio>
#include <memory>
#include <new>
#include <stdexcept>

using namespace Strata;

#include <libpq-fe.h>
#ifdef _WIN32
#	define WIN32_LEAN_AND_MEAN
#	define NOMINMAX
#	include <windows.h>
#else
#	include <ctime>
#	include <unistd.h>
#endif

static int GNext = 0, GOnly = -1; // the number of the next test; the one test to run (-1: all of them)
static bool GList = false;        // only say the tests' names

// The areas by name: static objects of several files are made in no set order, names keep one.
struct FAreaTests
{
	std::vector<st_entry_fn> Apps;
	void (*Tests)() = nullptr;
};
static std::map<std::string, FAreaTests>& Areas()
{
	static std::map<std::string, FAreaTests> All;
	return All;
}
FArea::FArea(const char* Name, std::vector<st_entry_fn> Apps, void (*Tests)())
{
	if (!Areas().emplace(Name, FAreaTests{std::move(Apps), Tests}).second)
	{ // a second of the same name would take the first one's place, and its tests would never run
		std::fprintf(stderr, "two test areas are called \"%s\"\n", Name);
		std::abort();
	}
}
// Compares `Now` with tests/snapshots/<Name>.txt, line by line; with STRATA_ACCEPT set, writes it there.
void CompareSnapshot(const char* Name, const std::string& Now)
{
	const std::filesystem::path File = std::filesystem::path(STRATA_SOURCE_DIR) / "tests" / "snapshots" / (std::string(Name) + ".txt");
	const auto LinesOf = [](std::istream& In)
	{
		std::set<std::string> Out;
		for (std::string Line; std::getline(In, Line);)
		{
			Line.erase(std::remove(Line.begin(), Line.end(), '\r'), Line.end());
			Out.insert(Line);
		}
		return Out;
	};
	std::istringstream Text(Now);
	const std::set<std::string> Is = LinesOf(Text);
	CHECK(Is.size() > 50); // an empty picture agrees with an empty file
	if (!Core::EnvironmentValue("STRATA_ACCEPT").empty())
	{
		std::filesystem::create_directories(File.parent_path());
		std::ofstream(File, std::ios::binary) << Now;
		return;
	}
	std::ifstream Kept(File);
	const std::set<std::string> Was = LinesOf(Kept);
	for (const std::string& Line : Was)
	{
		if (!Is.count(Line))
		{
			Fail(Name, 0, "no longer so: " + Line);
		}
	}
	for (const std::string& Line : Is)
	{
		if (!Was.count(Line))
		{
			Fail(Name, 0, "new: " + Line);
		}
	}
}

double Worked(bool bWholeProcess)
{
#ifdef _WIN32
	FILETIME Made{}, Ended{}, Kernel{}, User{};
	const auto Seconds = [](const FILETIME& Time)
	{ return static_cast<double>((static_cast<uint64_t>(Time.dwHighDateTime) << 32) | Time.dwLowDateTime) / 1e7; };
	if (bWholeProcess)
	{
		GetProcessTimes(GetCurrentProcess(), &Made, &Ended, &Kernel, &User);
		return Seconds(Kernel) + Seconds(User);
	}
	GetThreadTimes(GetCurrentThread(), &Made, &Ended, &Kernel, &User);
	return Seconds(User);
#else
	timespec Time{};
	clock_gettime(bWholeProcess ? CLOCK_PROCESS_CPUTIME_ID : CLOCK_THREAD_CPUTIME_ID, &Time);
	return static_cast<double>(Time.tv_sec) + static_cast<double>(Time.tv_nsec) / 1e9;
#endif
}

// For tools/tests.mjs, which names the file in STRATA_TEST_WORK: writes there every two seconds how many milliseconds of
// processor time the process has had, all its threads. The runner stops a test by the work it did, and by a ceiling of the
// clock that only a test that hangs reaches (427). It ends, and is waited for, before what was made before it is taken down.
class FWorkWriter
{
public:
	explicit FWorkWriter(std::string InPath)
	{
		Writer = std::thread([this, Path = std::move(InPath)]
		{ WriteUntilStopped(Path); });
	}
	~FWorkWriter()
	{
		{
			std::lock_guard<std::mutex> Lock(Guard);
			bStop = true;
		}
		Woken.notify_all();
		Writer.join();
	}

private:
	void WriteUntilStopped(const std::string& Path)
	{
		std::unique_lock<std::mutex> Lock(Guard);
		do
		{
			std::ofstream(Core::PathFrom(Path), std::ios::trunc) << static_cast<int64_t>(Worked(true) * 1000);
		} while (!Woken.wait_for(Lock, std::chrono::seconds(2), [this]
		{ return bStop; }));
	}

	std::mutex Guard;
	std::condition_variable Woken;
	bool bStop = false;
	std::thread Writer;
};

static void SayWorkDone()
{
	const std::string Path = Core::EnvironmentValue("STRATA_TEST_WORK");
	if (!Path.empty())
	{
		static FWorkWriter Writer(Path);
	}
}
// ---- the ceiling of memory (629): a break that grows a list for ever took all of the computer's memory in minutes ----

// How a test program over its memory ends: it says so, and ends with a code of its own; tools/tests.mjs counts it as failed by
// that line, and never runs it again with more.
[[noreturn]] static void EndOverMemory() noexcept
{
	static std::atomic_flag bSaid;
	while (bSaid.test_and_set()) // the other that found it out first ends the program
	{
		std::this_thread::sleep_for(std::chrono::seconds(1));
	}
	std::fputs("\n  over its memory\n", stdout);
	std::fflush(stdout);
	std::_Exit(OverItsMemory);
}
#ifdef _WIN32
static void WatchJobMemory(HANDLE Port)
{
	DWORD Message = 0;
	ULONG_PTR Key = 0;
	LPOVERLAPPED Detail = nullptr;
	while (GetQueuedCompletionStatus(Port, &Message, &Key, &Detail, INFINITE))
	{
		if (Message == JOB_OBJECT_MSG_JOB_MEMORY_LIMIT)
		{
			EndOverMemory();
		}
	}
}
// The program and every program it starts are in a job with a ceiling on all their memory together; the job, and whatever is
// still in it, ends with the program. Windows tells the job's port when one of them asked for more than there is.
static void HoldMemoryCeiling(uint64_t Bytes)
{
	const HANDLE Job = CreateJobObjectW(nullptr, nullptr); // open until the program ends
	JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits{};
	Limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_JOB_MEMORY | JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
	Limits.JobMemoryLimit = Bytes;
	JOBOBJECT_ASSOCIATE_COMPLETION_PORT Told{nullptr, CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, 1)};
	if (!Job || !Told.CompletionPort || !SetInformationJobObject(Job, JobObjectExtendedLimitInformation, &Limits, sizeof(Limits)) ||
	    !SetInformationJobObject(Job, JobObjectAssociateCompletionPortInformation, &Told, sizeof(Told)) || !AssignProcessToJobObject(Job, GetCurrentProcess()))
	{ // untested: Windows refuses none of it to a program that may make jobs
		throw std::runtime_error("the ceiling of memory could not be set: error " + std::to_string(GetLastError()));
	}
	std::thread(WatchJobMemory, Told.CompletionPort).detach();
}
#else
// What the program holds in memory, looked at ten times a second: the sanitizers' builds reserve far more than they use, so no
// limit on reserved memory would let them run. Programs it starts are held only to their own.
static void HoldMemoryCeiling(uint64_t Bytes)
{
	std::thread([Bytes]
	{
		const uint64_t Page = static_cast<uint64_t>(sysconf(_SC_PAGESIZE));
		for (;;)
		{
			uint64_t Reserved = 0, Held = 0;
			std::ifstream("/proc/self/statm") >> Reserved >> Held;
			if (Held * Page > Bytes)
			{
				EndOverMemory();
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
		}
	}).detach();
}
#endif
// The ceiling STRATA_TEST_MEMORY (megabytes) says, from tools/tests.mjs; none when it says none. Memory that cannot be had ends
// the program as one over its memory: a test that hoped to be refused some asked for too much all the same.
static void HoldMemoryCeiling()
{
	const std::optional<int64_t> Megabytes = Core::WholeNumber(Core::EnvironmentValue("STRATA_TEST_MEMORY"));
	if (Megabytes && *Megabytes > 0)
	{
		HoldMemoryCeiling(static_cast<uint64_t>(*Megabytes) << 20);
		std::set_new_handler(EndOverMemory);
	}
}

void Skip(const char* Why)
{
	std::cout << "  skip " << GTest << ": " << Why << "\n";
}

static std::string RunLockLost();

void Run(const char* Name, const std::function<void()>& Body)
{
	const int Number = GNext++;
	if (GList)
	{
		std::cout << Name << "\n";
		return;
	}
	if (GOnly >= 0 && GOnly != Number)
	{
		return;
	}
	GTest = Name;
	int Before = GFailed;
	try
	{
		Body();
	}
	catch (const std::exception& Exception)
	{
		Fail(__FILE__, 0, std::string("unexpected error: ") + Exception.what());
	}
	if (const std::string Lost = RunLockLost(); !Lost.empty())
	{
		Fail(__FILE__, 0, Lost);
	}
	std::cout << (GFailed == Before ? "  ok   " : "  FAIL ") << Name << "\n";
}

int ThisTestNumber()
{
	return GNext - 1;
}

// The schemas this process made, dropped when it ends: a test leaves nothing in the database.
static std::vector<std::string>& Schemas()
{
	static std::vector<std::string> All;
	return All;
}
// What the names of one run begin with: its schemas in the tests' database, and the databases and PostgreSQL users some tests make
// on the whole server. Who starts this program may name the run (STRATA_TEST_RUN), to clean up after it.
static std::string NamesOf(const std::string& RunName)
{
	return "strata_test_" + RunName + "_";
}
// A run's name: letters a to z and digits only, so that it ends in a name where the next "_" is, and no run's names begin
// as another's do ("abc" and "abc_1" would). One given otherwise (STRATA_TEST_RUN, --clean) is refused. Twenty at the most,
// so that what makes a name its own always fits in one cut to 50 bytes (NameOnServer): "strata_test_", the run, "_t", the
// test (five digits), "_", the count (six), "_" make 47.
constexpr size_t LongestRunName = 20;
static bool IsRunName(const std::string& Name)
{
	return !Name.empty() && Name.size() <= LongestRunName && std::ranges::all_of(Name, [](char Letter)
	{ return (Letter >= '0' && Letter <= '9') || (Letter >= 'a' && Letter <= 'z'); });
}
// This process's run: as it was named, or by the moment it began.
static const std::string& ThisRun()
{
	static const std::string Name = []
	{
		const std::string Given = Core::EnvironmentValue("STRATA_TEST_RUN"); // a name, as main() refuses any other
		return Given.empty() ? std::to_string(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count()) : Given;
	}();
	return Name;
}
// Any number of tests work in the database at once, and --tidy only while none does: the tables of tables it writes anew are
// what they all use, and each would wait for the other (three tests that could not set up their database, 2026-12-17).
constexpr const char* WithOthers = "SELECT pg_advisory_lock_shared(325)";
constexpr const char* AloneOrNot = "SELECT pg_try_advisory_lock(325)::int";
// A run lives for as long as one of its processes holds this, in the server's own database. One whose lock is free is over,
// and what it left (a test that crashed, a check that was stopped) is cleared by the next run (403).
constexpr const char* RunLives = "SELECT pg_advisory_lock_shared(325, hashtext($1))";
constexpr const char* RunIsOver = "SELECT pg_try_advisory_lock(325, hashtext($1))::int";
constexpr const char* RunCleared = "SELECT pg_advisory_unlock(325, hashtext($1))";
// How often run $1's lock is held, in any database of the server, by this connection ($2 = 1) or by others ($2 = 0), as
// pg_locks shows a lock taken with two numbers: the first as classid, the second as objid (an oid, unsigned: hashtext's
// negative ones as 2^32 less), and objsubid 2. Asked by this program of its own lock, and of a run of 8706780d's, which took
// its lock in the tests' database, whichever that was.
constexpr const char* RunLockedBy = "SELECT count(*) FROM pg_locks WHERE locktype = 'advisory' AND classid = 325 AND objid = hashtext($1)::oid AND objsubid = 2 AND granted "
									"AND (pid = pg_backend_pid()) = ($2 = 1)";

using FConnection = std::unique_ptr<PGconn, decltype(&PQfinish)>;
// A connection to the database the tests use.
static FConnection ConnectToTestsDatabase()
{
	return FConnection(PQconnectdb(GPostgres.c_str()), &PQfinish);
}
// A connection to the server's own database, "postgres", whichever the tests use: an advisory lock is seen only in the database
// it is taken in, and the databases and users a run makes are the whole server's.
static FConnection ConnectToServersDatabase()
{
	const char* const Keywords[] = {"dbname", "dbname", nullptr};
	const char* const Values[] = {GPostgres.c_str(), "postgres", nullptr};
	return FConnection(PQconnectdbParams(Keywords, Values, 1), &PQfinish);
}
// Runs `Statement` with `Values` as $1, $2...; its first value, or nothing when it failed or gave no row.
static std::optional<std::string> FirstValueOf(PGconn* Connection, const char* Statement, std::initializer_list<const char*> Values = {})
{
	PGresult* Result = PQexecParams(Connection, Statement, static_cast<int>(Values.size()), nullptr, Values.begin(), nullptr, nullptr, 0);
	std::optional<std::string> Out;
	if (PQresultStatus(Result) == PGRES_TUPLES_OK && PQntuples(Result) > 0)
	{
		Out = PQgetvalue(Result, 0, 0);
	}
	PQclear(Result);
	return Out;
}
// Whether `Statement` said 1: as a try for a lock does when it got it.
static bool SaidOne(PGconn* Connection, const char* Statement, std::initializer_list<const char*> Values = {})
{
	return FirstValueOf(Connection, Statement, Values) == "1";
}
// Sets up a connection that holds, or waits for, a run's lock, or drops what runs left. PostgreSQL ends one whose program
// is gone in the middle of a statement (where it can tell: not on Windows), and `LockWait` is how long it waits for a lock
// before it gives up ("" for as long as it takes); `Name` is what the connection is called in pg_stat_activity.
static void SetUpForRuns(PGconn* Connection, const char* LockWait, const std::string& Name)
{
	(void)FirstValueOf(Connection, "SELECT set_config('client_connection_check_interval', '2s', false)"); // untested: refused where PostgreSQL cannot tell
	(void)FirstValueOf(Connection, "SELECT set_config('lock_timeout', $1, false), set_config('application_name', $2, false), set_config('idle_session_timeout', '0', false), "
	                               "set_config('idle_in_transaction_session_timeout', '0', false), set_config('client_min_messages', 'error', false)",
	                   {*LockWait ? LockWait : "0", Name.c_str()});
}
std::string RunLockName()
{
	return NamesOf(ThisRun()) + "lock";
}

// The connections that say, for as long as this program runs, that a test works in the database (--tidy waits for none) and
// that the run lives on the server (403). Taken with the first name a test asks for; a test fails when they cannot be (its
// names would not be its own), and when they were lost (another run may have dropped what it made).
static std::pair<FConnection, FConnection>& RunLocks()
{
	static std::pair<FConnection, FConnection> Held{FConnection(nullptr, &PQfinish), FConnection(nullptr, &PQfinish)};
	return Held;
}
static void HoldRunLock()
{
	auto& [InDatabase, OnServer] = RunLocks();
	if (OnServer)
	{
		return;
	}
	FConnection Database = ConnectToTestsDatabase(), Server = ConnectToServersDatabase();
	SetUpForRuns(Database.get(), "", RunLockName());
	SetUpForRuns(Server.get(), "", RunLockName());
	if (!FirstValueOf(Database.get(), WithOthers) || !FirstValueOf(Server.get(), RunLives, {ThisRun().c_str()}))
	{
		throw std::runtime_error(std::string("the run's locks could not be taken: ") + PQerrorMessage(Database.get()) + " " + PQerrorMessage(Server.get()));
	}
	InDatabase = std::move(Database);
	OnServer = std::move(Server);
}
// Why the run's locks are not held any more (a connection that ended), or nothing.
static std::string RunLockLost()
{
	auto& [InDatabase, OnServer] = RunLocks();
	if (!OnServer || (SaidOne(OnServer.get(), RunLockedBy, {ThisRun().c_str(), "1"}) && SaidOne(InDatabase.get(), "SELECT 1")))
	{
		return "";
	}
	return std::string("the run's lock was lost while the test ran, and what it made may have been dropped by another run: ") + PQerrorMessage(OnServer.get()) +
	       PQerrorMessage(InDatabase.get());
}

// A name no other test and no other run has, beginning as the run's names do; `Word` says what it is for.
static std::string OwnName(const std::string& Word)
{
	HoldRunLock();
	static int Made = 0;
	return NamesOf(ThisRun()) + "t" + std::to_string(GNext) + "_" + std::to_string(Made++) + "_" + Word; // "t": not a build of before the run lock's
}

std::string FreshSchema(const char* Name)
{
	// A schema's name has 56 bytes at the most, and how many the run and the count take differs: the test's own word gives way.
	Schemas().push_back(OwnName(Name).substr(0, 56));
	return "postgres[" + Schemas().back() + "]:" + GPostgres;
}

std::string NameOnServer(const std::string& Word)
{
	return OwnName(Word).substr(0, 50); // the tests add a word of their own: PostgreSQL keeps 63 bytes of a name
}

// A schema's name as PostgreSQL itself quotes it: a run's name comes from outside (STRATA_TEST_RUN), and names read back from the
// database may hold anything.
static std::string QuotedSchema(PGconn* Connection, const std::string& Schema)
{
	char* const Quoted = PQescapeIdentifier(Connection, Schema.c_str(), Schema.size());
	if (!Quoted)
	{
		throw std::runtime_error("the schema name '" + Schema + "' could not be quoted: " + PQerrorMessage(Connection));
	}
	std::string Out(Quoted);
	PQfreemem(Quoted);
	return Out;
}

// Statements that drop schema $1, one a row, as PostgreSQL quotes the names (format's %I). A schema dropped whole locks each
// of its tables, indexes, sequences and types in one transaction, over a thousand with the base app alone, and a few at once
// used up the server's room for locks ("out of shared memory", 403). One table at a time takes a few dozen at the most: what
// belongs to a table (its indexes, its own sequences, the links to it) goes with it.
constexpr const char* DropTablesOf = "SELECT format('DROP %s IF EXISTS %I.%I CASCADE', CASE c.relkind WHEN 'v' THEN 'VIEW' WHEN 'm' THEN 'MATERIALIZED VIEW' "
									 "WHEN 'S' THEN 'SEQUENCE' WHEN 'f' THEN 'FOREIGN TABLE' ELSE 'TABLE' END, n.nspname, c.relname) FROM pg_class c JOIN pg_namespace n "
									 "ON n.oid = c.relnamespace WHERE n.nspname = $1 AND c.relkind IN ('r', 'p', 'v', 'm', 'S', 'f') AND NOT c.relispartition";
constexpr const char* DropSchemaOf = "SELECT format('DROP SCHEMA IF EXISTS %I CASCADE', $1::text)";
constexpr const char* DropUserOf = "SELECT format('DROP ROLE IF EXISTS %I', $1::text)";
// What a run left, as "<kind> <name>": the names of the whole form $1 (a pattern): its databases (by their name, or their
// owner's: tests/databases make users that make databases), its users, then its schemas. Never the database the tests work in,
// whatever it is called: dropping it would end every test in it.
constexpr const char* LeftNamesOf = "SELECT Kind || ' ' || Name FROM (SELECT 1, 'database', datname::text FROM pg_database WHERE (datname ~ $1 OR datdba IN "
									"(SELECT oid FROM pg_roles WHERE rolname ~ $1)) AND datname <> current_database() UNION ALL SELECT 2, 'user', rolname::text "
									"FROM pg_roles WHERE rolname ~ $1 UNION ALL SELECT 3, 'schema', nspname::text FROM pg_namespace WHERE nspname ~ $1) "
									"AS Names(Turn, Kind, Name) ORDER BY Turn, Name";
// The runs that left names behind (schemas, databases, users), found by the form of the tests' own names, $1, whose first
// group is the run. This build's names have "_t" before the test's number (OwnName). Those of the builds before it have none,
// and a run named as their runners named it, "<time>x<process>x<count>": 8706780d's in base 36 (tests.mjs), older ones in
// digits; or one started by hand, by the microsecond. A name that somebody gave a run of those
// builds cannot be told from a person's, and is left. Only a person drops theirs (--tidy --old drop).
constexpr const char* RunsNamedLike = "SELECT DISTINCT substring(Name FROM $1) FROM (SELECT nspname::text FROM pg_namespace UNION ALL SELECT datname::text FROM pg_database "
									  "UNION ALL SELECT rolname::text FROM pg_roles) AS Names(Name) WHERE substring(Name FROM $1) IS NOT NULL";
constexpr const char* ThisBuildsRuns = "^strata_test_([0-9a-z]+)_t[0-9]+_[0-9]+_";
constexpr const char* OlderBuildsRuns = "^strata_test_([0-9a-z]{8}x[0-9a-z]+x[0-9a-z]+|[0-9]{13}x[0-9]+x[0-9]+|[0-9]{16})_[0-9]+_[0-9]+_";
// The whole form of the names run `Run` made, in this build and in those before it. A run's name has only a to z and digits
// (IsRunName, or the forms above), none of which a pattern reads otherwise.
static std::string FormOfRun(const std::string& Run)
{
	return "^strata_test_" + Run + "_t[0-9]+_[0-9]+_";
}
static std::string FormOfOlderRun(const std::string& Run)
{
	return "^strata_test_" + Run + "_[0-9]+_[0-9]+_";
}

// Throws that PostgreSQL could not be asked, with the first line of what `Connection` says why: a list of what to drop that
// could not be made is not an empty one.
[[noreturn]] static void ThrowNotAsked(PGconn* Connection)
{
	const std::string Said = PQerrorMessage(Connection);
	throw std::runtime_error("PostgreSQL could not be asked: " + Said.substr(0, Said.find('\n')));
}
// Each first value `Statement` gives, with `Value` as $1; throws when it could not be asked.
static std::vector<std::string> ValuesOf(PGconn* Connection, const char* Statement, const char* Value)
{
	const std::unique_ptr<PGresult, decltype(&PQclear)> Result(PQexecParams(Connection, Statement, 1, nullptr, &Value, nullptr, nullptr, 0), &PQclear);
	if (PQresultStatus(Result.get()) != PGRES_TUPLES_OK)
	{
		ThrowNotAsked(Connection);
	}
	std::vector<std::string> Out;
	for (int Row = 0; Row < PQntuples(Result.get()); ++Row)
	{
		Out.emplace_back(PQgetvalue(Result.get(), Row, 0));
	}
	return Out;
}

// A connection to drop with: what it drops need not be on disk before the next statement, as all of it is the tests' own.
// `LockWait` as SetUpForRuns takes it. Throws when there is none.
static FConnection ConnectToDrop(const char* LockWait)
{
	FConnection Out = ConnectToTestsDatabase();
	if (PQstatus(Out.get()) != CONNECTION_OK)
	{
		ThrowNotAsked(Out.get());
	}
	SetUpForRuns(Out.get(), LockWait, "strata tests: clearing up");
	PQclear(PQexec(Out.get(), "SET synchronous_commit = off"));
	return Out;
}
// How long a drop waits for a lock: for what this process made, until it is given; for what other runs left, two seconds, as
// one that a test which was cut off holds may never be given up (the next run tries again).
constexpr const char* UntilGiven = "";
constexpr const char* TwoSeconds = "2s";

// What PostgreSQL said of a statement that did not end as `Meant`, in one line; nothing when it did.
static std::string WhyItFailed(const PGresult* Result, ExecStatusType Meant)
{
	const char* const Said = PQresultStatus(Result) == Meant ? "" : PQresultErrorField(Result, PG_DIAG_MESSAGE_PRIMARY);
	return Said ? Said : "the server could not be asked"; // untested: a connection that is gone
}

// Runs the statements `Question` gives for `Name` one by one, each in a transaction of its own; why the first that failed did,
// or nothing.
static std::string RunEachStatement(PGconn* Connection, const char* Question, const std::string& Name)
{
	const char* Values[] = {Name.c_str()};
	PGresult* Statements = PQexecParams(Connection, Question, 1, nullptr, Values, nullptr, nullptr, 0);
	std::string Why = WhyItFailed(Statements, PGRES_TUPLES_OK);
	for (int Row = 0; PQresultStatus(Statements) == PGRES_TUPLES_OK && Row < PQntuples(Statements); ++Row)
	{
		PGresult* Done = PQexec(Connection, PQgetvalue(Statements, Row, 0));
		Why = Why.empty() ? WhyItFailed(Done, PGRES_COMMAND_OK) : Why;
		PQclear(Done);
	}
	PQclear(Statements);
	return Why;
}

static std::string DropSchemaNamed(PGconn* Connection, const std::string& Schema)
{
	const std::string Why = RunEachStatement(Connection, DropTablesOf, Schema);
	const std::string Last = RunEachStatement(Connection, DropSchemaOf, Schema);
	return Last.empty() ? "" : Why.empty() ? Last
	                                       : Why;
}

static void DropSchemas()
{
	std::string ErrorText;
	Host::Close(ErrorText); // its connections would hold the tables
	if (Schemas().empty())
	{
		return;
	}
	const FConnection Connection = ConnectToDrop(UntilGiven);
	for (const std::string& Schema : Schemas())
	{
		(void)DropSchemaNamed(Connection.get(), Schema); // untested: what stays of a test's own is dropped by the next run
	}
}

// Drops one thing that a run left, named as LeftNamesOf names it; why it stays, or nothing when it is gone.
static std::string DropLeftName(PGconn* Connection, const std::string& Left)
{
	const size_t Space = Left.find(' ');
	const std::string Kind = Left.substr(0, Space), Name = Left.substr(Space + 1);
	if (Kind == "schema")
	{
		return DropSchemaNamed(Connection, Name);
	}
	if (Kind == "user")
	{
		return RunEachStatement(Connection, DropUserOf, Name);
	}
	try
	{
		Core::RemoveDatabase(GPostgres, Name);
		return "";
	}
	catch (const std::exception& Reason)
	{ // one that somebody else holds open stays, and the user that owns it: the next run tries again
		return Reason.what();
	}
}

// Drops what a run left whose processes are gone, the names of the whole form `Form`; with `bSay`, says each that was
// dropped, and each that stayed and why. How many stayed.
static int DropRun(PGconn* Connection, const std::string& Form, bool bSay)
{
	int Stayed = 0;
	for (const std::string& Left : ValuesOf(Connection, LeftNamesOf, Form.c_str()))
	{
		const std::string Why = DropLeftName(Connection, Left);
		Stayed += Why.empty() ? 0 : 1;
		if (bSay)
		{
			std::cout << (Why.empty() ? "dropped " + Left : "kept " + Left + ": " + Why) << "\n";
		}
	}
	return Stayed;
}

// Drops what runs of this build that are over left behind: one that crashed, or whose check was stopped before it could clean
// up after it. A run is over when its lock on the server is free.
// review: what is dropped is found by the whole form of this build's names on the whole server, and a run lives exactly while
// its lock is held.
static void DropEndedRuns()
{
	const FConnection Connection = ConnectToDrop(TwoSeconds), Server = ConnectToServersDatabase();
	SetUpForRuns(Server.get(), TwoSeconds, "strata tests: clearing up");
	for (const std::string& Run : ValuesOf(Connection.get(), RunsNamedLike, ThisBuildsRuns))
	{
		if (SaidOne(Server.get(), RunIsOver, {Run.c_str()}))
		{
			(void)DropRun(Connection.get(), FormOfRun(Run), false);
			(void)FirstValueOf(Server.get(), RunCleared, {Run.c_str()});
		}
	}
}

// What builds before this one left (--tidy --old), said one by one; dropped only when asked (`bDrop`: --tidy --old drop), and
// not while a test of a build that says so works in the database. 8706780d took its run lock in the tests' database: one of
// its runs whose lock is held anywhere is left. Builds before it said nothing, and a person decides.
static void ListOrDropOlderRuns(bool bDrop)
{
	const FConnection Connection = ConnectToDrop(TwoSeconds);
	if (bDrop && !SaidOne(Connection.get(), AloneOrNot))
	{
		std::cout << "tests are working in this database: nothing was dropped\n";
		return;
	}
	for (const std::string& Run : ValuesOf(Connection.get(), RunsNamedLike, OlderBuildsRuns))
	{
		const std::string Form = FormOfOlderRun(Run);
		if (!bDrop)
		{
			for (const std::string& Left : ValuesOf(Connection.get(), LeftNamesOf, Form.c_str()))
			{
				std::cout << "would drop " << Left << "\n";
			}
			continue;
		}
		const bool bTook = SaidOne(Connection.get(), RunIsOver, {Run.c_str()});
		if (bTook && FirstValueOf(Connection.get(), RunLockedBy, {Run.c_str(), "0"}) == "0")
		{
			(void)DropRun(Connection.get(), Form, true);
		}
		else
		{
			std::cout << "kept what run " << Run << " left: a test of it is working\n";
		}
		if (bTook)
		{
			(void)FirstValueOf(Connection.get(), RunCleared, {Run.c_str()});
		}
	}
}

// What one test asks of PostgreSQL at once, with room to spare: connections, and locks, of which PostgreSQL has a room shared by
// all. The most seen in a whole run with about 17 tests at once (2026-12-20): 58 connections and 2,191 locks, 763 of them in
// one transaction (an install of several apps). Since each test holds two connections for the run's locks (2026-12-22, a
// look every two seconds, up to 19 tests at once): 87 connections, 3.7 a test on average with four or more at once, 5.1 at
// the most; 1,561 locks.
constexpr int64_t ConnectionsOfOneTest = 6, LocksOfOneTest = 300;

// Says what the server lacks for `TestsAtOnce` tests at once, before they fail on it ("too many clients", "out of shared memory":
// 403). PostgreSQL has room for max_locks_per_transaction locks for each connection it may have, which any transaction may use.
static void SayWhatServerLacks(PGconn* Connection, int64_t TestsAtOnce)
{
	PGresult* Room = PQexec(Connection, "SELECT current_setting('max_connections')::bigint, current_setting('superuser_reserved_connections')::bigint, "
	                                    "current_setting('max_prepared_transactions')::bigint, current_setting('max_locks_per_transaction')::bigint");
	if (PQresultStatus(Room) == PGRES_TUPLES_OK && PQntuples(Room) == 1)
	{
		const auto Setting = [&](int Column)
		{ return Core::WholeNumber(PQgetvalue(Room, 0, Column)).value_or(0); };
		const int64_t NeedConnections = TestsAtOnce * ConnectionsOfOneTest + Setting(1);
		const int64_t NeedLocks = (TestsAtOnce * LocksOfOneTest + Setting(0) + Setting(2) - 1) / std::max<int64_t>(1, Setting(0) + Setting(2));
		std::string Settings = Setting(0) < NeedConnections ? "max_connections to " + std::to_string(NeedConnections) : "";
		if (Setting(3) < NeedLocks)
		{
			Settings += (Settings.empty() ? "" : " and ") + std::string("max_locks_per_transaction to ") + std::to_string(NeedLocks);
		}
		if (!Settings.empty())
		{
			std::cout << "PostgreSQL has too little room for " << TestsAtOnce << " tests at once, and tests may fail on it: set " << Settings
					  << " or more (ALTER SYSTEM SET, then start it again), and add as much for each other run on the same server\n";
		}
	}
	PQclear(Room);
}

// PostgreSQL's own tables of tables and columns, which every test's schema adds to and takes from. Their files keep the room
// the dropped schemas had: past a few hundred megabytes every CREATE TABLE took seconds and tests ran past their limit (325).
// They are written anew (--tidy), once before a run, and only when they have grown: it locks them for a moment, and gives up
// one that it waits for. Before that, what runs that are over left is dropped, and what the server lacks for the tests to come
// is said.
static void TidyCatalog(int64_t TestsAtOnce)
{
	DropEndedRuns();
	const FConnection Connection = ConnectToTestsDatabase();
	SetUpForRuns(Connection.get(), TwoSeconds, "strata tests: tidying");
	SayWhatServerLacks(Connection.get(), TestsAtOnce);
	const std::optional<std::string> Size = FirstValueOf(Connection.get(), "SELECT pg_total_relation_size('pg_catalog.pg_attribute') > 256 * 1024 * 1024");
	if (Size != "t" || !SaidOne(Connection.get(), AloneOrNot))
	{
		return;
	}
	for (const char* Table : {"pg_attribute", "pg_depend", "pg_class", "pg_constraint", "pg_index", "pg_trigger", "pg_type", "pg_attrdef", "pg_sequence"})
	{ // a user that may not do so is told no, and the tests run as they would have
		PQclear(PQexec(Connection.get(), ("VACUUM FULL pg_catalog." + std::string(Table)).c_str()));
	}
}

void DropConnections(const std::string& Storage)
{
	const size_t From = Storage.find('['), To = Storage.find(']');
	if (Storage.rfind("postgres[", 0) != 0 || To == std::string::npos)
	{
		return;
	}
	const std::string Named = "strata:" + Storage.substr(From + 1, To - From - 1);
	const char* Values[] = {Named.c_str()};
	PGconn* Connection = PQconnectdb(GPostgres.c_str());
	PQclear(PQexecParams(Connection, "SELECT pg_terminate_backend(pid) FROM pg_stat_activity WHERE application_name = $1", 1, nullptr, Values, nullptr, nullptr, 0));
	for (int Tries = 0; Tries < 200; ++Tries) // they end a moment after they are told to
	{
		PGresult* Left = PQexecParams(Connection, "SELECT 1 FROM pg_stat_activity WHERE application_name = $1", 1, nullptr, Values, nullptr, nullptr, 0);
		const int Count = PQntuples(Left);
		PQclear(Left);
		if (!Count)
		{
			break;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	PQfinish(Connection);
}

int HowManyWaitForALock(const std::string& Storage)
{
	const size_t From = Storage.find('['), To = Storage.find(']');
	if (Storage.rfind("postgres[", 0) != 0 || To == std::string::npos)
	{
		return 0;
	}
	const std::string Named = "strata:" + Storage.substr(From + 1, To - From - 1);
	const char* Values[] = {Named.c_str()};
	PGconn* Connection = PQconnectdb(GPostgres.c_str());
	PGresult* Waiting = PQexecParams(Connection, "SELECT 1 FROM pg_stat_activity WHERE application_name = $1 AND wait_event_type = 'Lock'", 1, nullptr, Values, nullptr, nullptr, 0);
	const int WaitingCount = PQntuples(Waiting);
	PQclear(Waiting);
	PQfinish(Connection);
	return WaitingCount;
}

bool SomeoneWaitsForALock(const std::string& Storage)
{
	return HowManyWaitForALock(Storage) > 0;
}

// What PostgreSQL itself says of a table, one text a line, in storage written the way FreshSchema writes it; empty
// for any other storage. `Question` has the schema as $1 and the table as $2.
static FStrings AskOfTable(const std::string& Storage, const std::string& Table, const char* Question)
{
	FStrings Out;
	const size_t Close = Storage.find("]:");
	if (Storage.rfind("postgres[", 0) != 0 || Close == std::string::npos)
	{
		return Out;
	}
	const std::string Schema = Storage.substr(9, Close - 9), Conninfo = Storage.substr(Close + 2);
	PGconn* Connection = PQconnectdb(Conninfo.c_str());
	if (PQstatus(Connection) == CONNECTION_OK)
	{
		const char* Params[] = {Schema.c_str(), Table.c_str()};
		PGresult* Result = PQexecParams(Connection, Question, 2, nullptr, Params, nullptr, nullptr, 0);
		for (int Row = 0; PQresultStatus(Result) == PGRES_TUPLES_OK && Row < PQntuples(Result); ++Row)
		{
			Out.emplace_back(PQgetvalue(Result, Row, 0));
		}
		PQclear(Result);
	}
	PQfinish(Connection);
	return Out;
}

// The columns a table really has, by name: the table, not what Strata says of it.
FStrings StoredColumns(const std::string& Storage, const std::string& Table)
{
	return AskOfTable(Storage, Table, "SELECT column_name FROM information_schema.columns WHERE table_schema = $1 AND table_name = $2 ORDER BY column_name");
}

// The indexes a table really has, as the statements that would make them.
FStrings StoredIndexes(const std::string& Storage, const std::string& Table)
{
	return AskOfTable(Storage, Table, "SELECT indexdef FROM pg_indexes WHERE schemaname = $1 AND tablename = $2 ORDER BY indexname");
}

// The names of the btree indexes a table really has over one column, as its index definitions say.
FStrings StoredIndexNames(const std::string& Storage, const std::string& Table, const std::string& Column)
{
	FStrings Out;
	for (const std::string& Definition : StoredIndexes(Storage, Table))
	{
		if (Definition.find("USING btree (" + Column + ")") == std::string::npos)
		{
			continue;
		}
		const size_t Start = Definition.find("INDEX ") + 6;
		Out.push_back(Definition.substr(Start, Definition.find(" ON ", Start) - Start));
	}
	return Out;
}

// The unique and check rules a table really has, by name.
FStrings StoredRules(const std::string& Storage, const std::string& Table)
{
	return AskOfTable(Storage, Table,
	                  "SELECT c.conname FROM pg_constraint c JOIN pg_class t ON t.oid = c.conrelid JOIN pg_namespace n ON n.oid = t.relnamespace WHERE n.nspname::text = $1 "
	                  "AND t.relname::text = $2 AND c.contype IN ('u', 'c') ORDER BY c.conname");
}

// Runs a statement in storage written the way FreshSchema writes it, as somebody with a database program would.
void RunByHand(const std::string& Storage, const std::string& Statement)
{
	const size_t From = Storage.find('[') + 1;
	const std::string Schema = Storage.substr(From, Storage.find(']') - From);
	PGconn* Connection = PQconnectdb(GPostgres.c_str());
	PGresult* Done = PQexec(Connection, ("SET search_path TO " + QuotedSchema(Connection, Schema) + "; " + Statement).c_str());
	CHECK(PQresultStatus(Done) == PGRES_COMMAND_OK);
	PQclear(Done);
	PQfinish(Connection);
}

// This program as one that another starts (tests/databases): it prints the words it got, then what it reads, and ends when there is
// nothing more to read; with the last word "stay" it does not end by itself.
static int SayWords(const FStrings& Words)
{
	for (const std::string& Word : Words)
	{
		std::cout << "word " << Word << "\n";
	}
	std::cout << "found " << Core::EnvironmentValue("STRATA_TEST_WORD") << "\n";
	const bool bLeaves = !Words.empty() && Words.back() == "leave"; // with the first line it hears, and not well
	std::string Line;
	while (std::getline(std::cin, Line))
	{
		std::cout << "heard " << Line << std::endl;
		if (bLeaves)
		{
			return 7;
		}
	}
	while (!Words.empty() && Words.back() == "stay")
	{
		std::this_thread::sleep_for(std::chrono::seconds(1));
	}
	std::cout << "the end"; // without a line end
	return 0;
}

// This program as a database's server behind a front door (tests/databases): it reads the door's secret, says it is ready
// on `Port` among lines that only look so and point to `Elsewhere`, and ends when nothing more comes.
static int StandBehindDoor(const std::string& Port, const std::string& Elsewhere)
{
	std::string Secret;
	std::getline(std::cin, Secret);
	const int Real = std::stoi(Port), Other = std::stoi(Elsewhere);
	std::cout << Databases::ReadyLine << Other << "\n";                    // as a line written before had it
	std::cout << Databases::ReadyLineFor("a guess", Other) << "\n";        // without the secret
	std::cout << Databases::ReadyLineFor(Secret, Real) << " more" << "\n"; // with something after it
	std::cout << Databases::ReadyLineFor(Secret, 0) << "\n";               // no port
	std::cout << Databases::ReadyLineFor(Secret, Real) << std::endl;
	std::cout << Databases::ReadyLineFor(Secret, Other) << std::endl; // a run does not move
	std::string Line;
	while (std::getline(std::cin, Line))
	{
	}
	return 0;
}

// A program that ends on an exception nobody took, on a thread of a test's own for one, says which it was.
static void SayWhyItEnds() noexcept
{
	try
	{
		if (const std::exception_ptr Reason = std::current_exception())
		{
			std::rethrow_exception(Reason);
		}
		std::cout << "  ended by itself, with no exception\n";
	}
	catch (const std::exception& Reason)
	{
		std::cout << "  ended by an exception nobody took: " << Reason.what() << "\n";
	}
	std::cout.flush();
	std::abort();
}

// The ways this program runs as a child of its own tests; what it ends with, or nothing when it is not one.
static std::optional<int> RunAsChild(int argc, char** argv)
{
	if (argc > 1 && std::string(argv[1]) == "--say-words")
	{
		const FStrings Words = Core::WordsOfThisProgram(argc, argv);
		return SayWords(FStrings(Words.begin() + 2, Words.end()));
	}
	if (argc == 4 && std::string(argv[1]) == "--behind-door")
	{
		return StandBehindDoor(argv[2], argv[3]);
	}
	if (argc == 4 && std::string(argv[1]) == "--crash")
	{
		return CrashOnPurpose(argv[2], argv[3]);
	}
	return std::nullopt;
}

// Clears what a run left (--clean <run>, from tools/tests.mjs and the browser walk), or what runs left (--tidy [tests at once]),
// or says what builds before this one left (--tidy --old) and drops it (--tidy --old drop); what the program ends with: 1 when
// something that was to be dropped stayed.
static int ClearUp(const std::vector<std::string>& Words, size_t At)
{
	const std::string& Arg = Words[At];
	const std::string Next = At + 1 < Words.size() ? Words[At + 1] : "";
	const auto Old = std::ranges::find(Words, "--old");
	const std::string AfterOld = Old != Words.end() && Old + 1 != Words.end() ? *(Old + 1) : "";
	if ((Arg == "--clean" && !IsRunName(Next)) || (!AfterOld.empty() && AfterOld != "drop"))
	{
		std::cout << "--clean takes a run's name, the letters a to z and digits, and --old only the word drop: '" << (AfterOld.empty() ? Next : AfterOld) << "' is neither\n";
		return 2;
	}
	if (GPostgres.empty())
	{
		return 0;
	}
	try
	{
		if (Arg == "--clean")
		{
			return DropRun(ConnectToDrop(TwoSeconds).get(), FormOfRun(Next), true) ? 1 : 0;
		}
		if (Old != Words.end())
		{
			ListOrDropOlderRuns(AfterOld == "drop");
		}
		else
		{
			TidyCatalog(Core::WholeNumber(Next).value_or(0)); // how many tests will run at once
		}
		return 0;
	}
	catch (const std::exception& Problem)
	{
		std::cout << "nothing was cleared: " << Problem.what() << "\n";
		return 1;
	}
}

// This program as the holder of a run's locks (--hold-run, the run in STRATA_TEST_RUN), for another that makes names as the
// tests do (tools/journeys/screens.mjs): it holds them, says "held", and lets go when nothing more comes to it.
static int HoldRunFor()
{
	if (Core::EnvironmentValue("STRATA_TEST_RUN").empty())
	{
		std::cout << "--hold-run holds the run STRATA_TEST_RUN names, and it names none\n";
		return 2;
	}
	if (!GPostgres.empty())
	{
		HoldRunLock();
	}
	std::cout << "held" << std::endl;
	std::string Line;
	while (std::getline(std::cin, Line))
	{
	}
	return 0;
}

// Reads the program's words: the apps' folder, the one test to run, whether only to say them. What it ends with when it only
// clears up or holds a run, or when it is started wrongly; nothing when it is to run tests.
static std::optional<int> ReadWords(int argc, char** argv, std::string& AppsDir)
{
	if (const std::string Given = Core::EnvironmentValue("STRATA_TEST_RUN"); !Given.empty() && !IsRunName(Given))
	{
		std::cout << "STRATA_TEST_RUN may hold only the letters a to z and digits, " << LongestRunName << " at the most: '" << Given << "' does not\n";
		return 2;
	}
	const std::vector<std::string> Words(argv + 1, argv + argc);
	for (size_t Index = 0; Index < Words.size(); ++Index)
	{
		const std::string& Arg = Words[Index];
		const std::string Next = Index + 1 < Words.size() ? Words[Index + 1] : "";
		if (Arg == "--tidy" || (Arg == "--clean" && !Next.empty()))
		{
			return ClearUp(Words, Index);
		}
		if (Arg == "--hold-run")
		{
			return HoldRunFor();
		}
		if (Arg == "--apps" && !Next.empty())
		{
			AppsDir = Words[++Index];
		}
		else if (Arg == "--only" && !Next.empty())
		{
			GOnly = std::stoi(Words[++Index]);
		}
		GList = GList || Arg == "--list";
	}
	return std::nullopt;
}

// Mounts the apps of `AppsDir` and registers those built in, every area's first: a test may install another area's.
static void MountApps(const std::string& AppsDir)
{
	FStrings Errors;
	GMounted = Host::MountDir(AppsDir, Errors);
	for (const std::string& Problem : Errors)
	{
		std::cout << "  FAIL mount: " << Problem << "\n";
		++GFailed;
	}
	for (const auto& [Name, Area] : Areas())
	{
		for (st_entry_fn Entry : Area.Apps)
		{
			std::string ErrorText;
			if (!Host::RegisterStatic(Entry, ErrorText))
			{
				std::cout << "  FAIL register: " << ErrorText << "\n";
				++GFailed;
			}
		}
	}
}

int main(int argc, char** argv)
{
	Core::KeepRunningWhenReadersLeave();
	if (const std::optional<int> Ended = RunAsChild(argc, argv))
	{
		return *Ended;
	}
	std::set_terminate(SayWhyItEnds);
	std::cout << std::unitbuf; // so a crash does not swallow what was printed before it
	std::string AppsDir = STRATA_APPS_DIR;
	GPostgres = Core::EnvironmentValue("STRATA_TEST_POSTGRES"); // libpq connection settings
	if (const std::optional<int> Ended = ReadWords(argc, argv, AppsDir))
	{
		return *Ended;
	}
	HoldMemoryCeiling();
	SayWorkDone();
	MountApps(AppsDir);
	for (const auto& [Name, Area] : Areas())
	{
		Area.Tests();
	}
	if (GList)
	{
		return 0;
	}
	DropSchemas();
	std::cout << "\n"
			  << GChecks << " checks, " << GFailed << " failed\n";
	// One that ends otherwise after its summary than it says (STRATA_TEST_END_AFTER_SUMMARY, tests/basics): as a sanitizer's
	// report at the end of a program ends it with 1, a crash in what ends after main() with a code of its own.
	return static_cast<int>(Core::WholeNumber(Core::EnvironmentValue("STRATA_TEST_END_AFTER_SUMMARY")).value_or(GFailed ? 1 : 0));
}
