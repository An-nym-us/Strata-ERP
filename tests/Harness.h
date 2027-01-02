// What every test file shares: the checks (CHECK, CHECK_EQ, CHECK_ERROR, CHECK_ACCESS), starting a
// database, asking the server as someone, and the list of areas. Each test runs alone in a process
// of its own (tools/tests.mjs), so it starts with nothing installed and sets up what it needs.
#pragma once

#include <Strata/TextPatterns.h>

#include <Strata/Base.h>
#include <Strata/BaseModels.h>
#include <Strata/Host.h>
#include <Strata/Model.h>
#include <Strata/Sdk.h>
#include <Strata/Server.h>
#include <contacts/Contacts.h>
#include <sale/Sale.h>

#include <access/Access.h>
#include <basics/Crypto.h>
#include <basics/Text.h>
#include <basics/Texts.h>
#include <basics/WithoutThrowing.h>
#include <json.hpp>
#include <login/Auth.h>
#include <models/Tables.h>
#include <mounting/Apps.h>
#include <mounting/Runtime.h>
#include <settings/Settings.h>
#include <views/Views.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "worlds/FixedText.h"
#include "worlds/OfTest.h"

// ---- checks and tests ----------------------------------------------------------

extern int GChecks, GFailed;

// What this program keeps from test to test: main() makes it, and it ends with main().
struct FTestProgram
{
	std::string Test{};                 // the one that runs
	std::string Postgres{};             // libpq connection settings; empty: records are kept in memory
	std::string Opened{};               // the storage Start() opened last, for RunByHand
	std::vector<std::string> Mounted{}; // the app libraries mounted from disk
	Strata::Server::FHeaders AsAdmin{}; // the tests' own requests are the administrator's, logged in once per database
};
FTestProgram& Program() noexcept;

// One area's tests: a function that calls Run() for each, and the apps compiled into the area's
// file, which every test may install. Each file of tests has one, called after its folder and itself: tests/apps/SaleTests.cpp
// has AppsSaleTests, and does not build without it (CMakeLists.txt, EveryArea).
class FArea
{
	Strata::TFixedList<st_entry_fn, 96> Entries; // one more than fits does not build

public:
	const char* Name;
	void (*Tests)();

	constexpr FArea(const char* InName, const Strata::TFixedList<st_entry_fn, 96>& InApps, void (*InTests)()) noexcept
		: Entries(InApps), Name(InName), Tests(InTests)
	{
	}
	[[nodiscard]] constexpr std::span<const st_entry_fn> Apps() const
	{
		return Entries.All();
	}
};
// The areas of all the files, in a file the build writes.
Strata::TListView<const FArea* const> EveryArea() noexcept;
// How many seconds this thread's own code has run (with `bWholeProcess`: all of the process's threads, the system's work for
// them too), other programs' turns left out: a limit on it holds however busy the computer is.
double Worked(bool bWholeProcess = false);
// The most memory this process has held so far, in megabytes: whether some work took more than it may.
double PeakMegabytes() noexcept;
// What a test program over its memory (STRATA_TEST_MEMORY) ends with.
inline constexpr int OverItsMemory = 86;
// Whether the address sanitizer is in the build, and what a limit in seconds is multiplied by: the sanitizers look at every access to memory, and are
// there to find wrong ones, not to say how fast the code is.
#ifdef __SANITIZE_ADDRESS__
inline constexpr bool bAddressSanitized = true;
#elif defined(__has_feature)
#	if __has_feature(address_sanitizer)
inline constexpr bool bAddressSanitized = true;
#	else
inline constexpr bool bAddressSanitized = false;
#	endif
#else
inline constexpr bool bAddressSanitized = false;
#endif
inline constexpr double Slower = bAddressSanitized ? 10 : 1;
// What the library made without protections ("weak") lacks first of what this program has. On Linux a program with the address
// sanitizer has no control-flow guard itself, as the sanitizer's own part is built without, so it misses none in a library.
#ifdef _WIN32
inline constexpr bool bGuardsCalls = true;
#else
inline constexpr bool bGuardsCalls = !bAddressSanitized;
#endif
inline constexpr const char* FirstLackedByWeak = bGuardsCalls ? "control-flow guard" : "a table of calls nothing can write to";
// Says why a test does nothing here, or stops half-way, and what it is for want of: tools/tests.mjs counts and lists every one,
// so that nobody takes it for a pass (621). A test that checks nothing and does not say so fails, and so does one that says it
// is for want of what this run has.
inline constexpr const char* WantsPostgres = "PostgreSQL";
inline constexpr const char* WantsMemory = "records in memory";
void Skip(const char* Why, const char* Wants = WantsPostgres);
// Whether what an app writes to std::cerr goes through this program's. Apps the cross round builds for debugging bring a C++
// library of their own, with a std::cerr of its own: their lines reach the log, but not FHeardLog. It says so when they do not.
bool HearsApps();
// Whether something comes true that another thread or program does in its own time: asked again for five minutes at the
// most. A busy computer may take long; only a fault takes that long, so the wait costs nothing when all is well (315).
inline bool Becomes(const std::function<bool()>& IsSo)
{
	const auto Until = std::chrono::steady_clock::now() + std::chrono::minutes(5);
	while (!IsSo()) // a yes is kept: asked once more, what was so for a moment may not be
	{
		if (std::chrono::steady_clock::now() >= Until)
		{
			return false;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	return true;
}

// Arms crash catching into `Folder` ("none": into the log) and ends as `Kind` says: "fault", "abort", "exception", "silent",
// "overflow", "overflow of a thread", "vital" or "clean" (tests/crashes).
int CrashOnPurpose(const std::string& Kind, const std::string& Folder);
// Makes a program's run, ends it and goes on a little, for tests/basics/FixedTests.cpp, which starts this program again to do it.
int EndRunOnPurpose();

// A number that nothing else in this program was given.
int NextNumber() noexcept;

// Runs one test; `Name` says in a sentence what holds. Only the test this process was started for runs.
void Run(const char* Name, const std::function<void()>& Body);

inline void Fail(const char* File, int Line, const std::string& What)
{
	++GFailed;
	std::cout << "  FAIL " << Program().Test << " (" << File << ":" << Line << "): " << What << "\n";
}
// Takes down what a test made, in a destructor, which may throw nothing: what goes wrong fails the test and does not end the program.
template <typename WorkType>
void TakeDown(const char* What, const WorkType& Work) noexcept
{
	Strata::Core::WithoutThrowing(What, [What, &Work]
	{
		try
		{
			Work();
		}
		catch (const std::exception& Problem)
		{
			Fail(__FILE__, __LINE__, std::string(What) + ": " + Problem.what());
		}
	});
}
// Removes a folder a test made, or as much of it as can be: what is loaded stays on Windows.
inline void DropFolder(const std::filesystem::path& Folder) noexcept
{
	TakeDown("removing a folder", [&Folder]
	{
		std::error_code Ignored;
		std::filesystem::remove_all(Folder, Ignored);
	});
}
// What the test goes on with, which has to be there: without it the test fails and ends here.
template <typename TValue>
TValue MustBeThere(std::optional<TValue> Given)
{
	if (!Given)
	{
		throw std::runtime_error("what the test goes on with is not there");
	}
	return std::move(*Given);
}
// A question of a request that says nothing, blanks and all so many bytes long.
inline std::string BlankQuestion(size_t Bytes)
{
	std::string Out(Bytes, ' ');
	Out.replace(0, 2, "{}");
	return Out;
}
template <class T>
inline std::string Show(const T& Value)
{
	std::ostringstream Out;
	Out << Value;
	return Out.str();
}
inline std::string Show(const std::vector<st_id>& Ids)
{
	std::string Text = "[";
	for (const st_id Id : Ids)
	{
		Text += (Text.size() > 1 ? ", " : "") + std::to_string(Id);
	}
	return Text + "]";
}
inline std::string Show(const std::vector<std::string>& List)
{
	std::string Text = "[";
	for (const auto& Item : List)
	{
		Text += (Text.size() > 1 ? ", " : "") + Item;
	}
	return Text + "]";
}
inline std::string Show(const std::vector<std::vector<std::string>>& Rows)
{
	std::string Text;
	for (const auto& Row : Rows)
	{
		Text += Show(Row) + " ";
	}
	return Text;
}
template <typename ConditionType>
void CheckHolds(const ConditionType& Condition, const char* File, int Line, const char* What)
{
	++GChecks;
	if (!Condition)
	{
		Fail(File, Line, What);
	}
}
#define CHECK(Condition) CheckHolds((Condition), __FILE__, __LINE__, #Condition)

// A value as a test keeps it: a text that is only looked at is copied, since what it looks at may be gone after the line.
template <typename TValue>
auto HeldForCheck(TValue&& Value) noexcept(std::is_nothrow_constructible_v<std::decay_t<TValue>, TValue> && !std::is_same_v<std::decay_t<TValue>, std::string_view>)
{
	if constexpr (std::is_same_v<std::decay_t<TValue>, std::string_view>)
	{
		return std::string(Value);
	}
	else
	{
		return std::decay_t<TValue>(std::forward<TValue>(Value));
	}
}
// Whether they are the very same: a number with a fraction to its last bit.
template <typename TActual, typename TExpected>
bool IsSame(const TActual& Actual, const TExpected& Expected) noexcept(noexcept(Strata::Detail::IsExactly(Actual, Expected)))
{
	return Strata::Detail::IsExactly(Actual, Expected);
}
// Where a value is checked, and what it is in the code.
struct FCheckedPlace
{
	const char* File;
	int Line;
	const char* What;
};
// A value that was worked out, and where; what it is compared with is made of the same kind.
template <typename TValue>
class TComparedValue
{
public:
	TComparedValue(TValue InActual, const FCheckedPlace& InPlace) noexcept(std::is_nothrow_move_constructible_v<TValue>)
		: Actual(std::move(InActual)), Place(InPlace)
	{
	}
	void Is(const TValue& Expected) const
	{
		++GChecks;
		if (!IsSame(Actual, Expected))
		{
			Fail(Place.File, Place.Line, std::string(Place.What) + " is " + Show(Actual) + ", expected " + Show(Expected));
		}
	}
	template <typename TOther>
		requires(!std::is_convertible_v<const TOther&, TValue>)
	void Is(const TOther& Expected) const
	{
		Is(TValue(Expected));
	}

private:
	TValue Actual;
	FCheckedPlace Place;
};
template <typename TValue>
TComparedValue(TValue, FCheckedPlace) -> TComparedValue<TValue>; // the kind is left to be told by the value
#define CHECK_EQ(ActualValue, ExpectedValue) TComparedValue(HeldForCheck(ActualValue), {__FILE__, __LINE__, #ActualValue}).Is(ExpectedValue)

// Whether an error is of this kind, or of one made from it.
template <typename ErrorType>
bool IsOfKind(const Strata::FError& Caught) noexcept
{
	if constexpr (std::is_same_v<ErrorType, Strata::FError>)
	{
		return true;
	}
	else
	{
		return dynamic_cast<const ErrorType*>(&Caught) != nullptr;
	}
}
// Work that must be refused with this kind of error and a message that contains `Part`. `Kind`: the error, in words.
template <typename ErrorType, typename WorkType>
void CheckRefused(const std::string& Kind, const std::string& Part, const char* File, int Line, const WorkType& Work)
{
	++GChecks;
	try
	{
		Work();
		Fail(File, Line, "expected " + Kind + " containing '" + Part + "'");
	}
	catch (const Strata::FError& Caught)
	{
		if (!IsOfKind<ErrorType>(Caught))
		{
			Fail(File, Line, "refused, but not as " + Kind + ": " + Caught.what());
		}
		else if (std::string(Caught.what()).find(Part) == std::string::npos)
		{
			Fail(File, Line, std::string("wrong words: ") + Caught.what());
		}
	}
}
// The same of an error of the library's own kinds, which are no FError.
template <typename ErrorType, typename WorkType>
void CheckThrows(const std::string& Kind, const std::string& Part, const char* File, int Line, const WorkType& Work)
{
	++GChecks;
	try
	{
		Work();
		Fail(File, Line, "expected a " + Kind + " containing '" + Part + "'");
	}
	catch (const ErrorType& Caught)
	{
		if (std::string(Caught.what()).find(Part) == std::string::npos)
		{
			Fail(File, Line, std::string("wrong words: ") + Caught.what());
		}
	}
}
#define CHECK_THROWS(Kind, Part, ...) CheckThrows<Kind>(#Kind, Part, __FILE__, __LINE__, [&]() -> decltype(auto) { return __VA_ARGS__; })
// The call must fail with an error whose message contains `Part`.
#define CHECK_ERROR(Part, ...) CheckRefused<Strata::FError>("an error", Part, __FILE__, __LINE__, [&]() -> decltype(auto) { return __VA_ARGS__; })
// An app that declares nothing but its files, which cannot fail: STRATA_DATA_APP(AppTshelf, "tshelf", "1.0", "base") { App.Data(...); }
#define STRATA_DATA_APP(Ident, Name, Version, Depends)                                                                  \
	namespace                                                                                                           \
	{                                                                                                                   \
		struct F##Ident##Made                                                                                           \
		{                                                                                                               \
			static void Define(::Strata::FApp& App) noexcept;                                                           \
		};                                                                                                              \
		const st_app_info* STRATA_CALL Ident() noexcept                                                                 \
		{                                                                                                               \
			static const st_app_info Info = ::Strata::Detail::MakeInfo(                                                 \
				Name, Version, Depends, "", &::Strata::Detail::TDefineTramp<&F##Ident##Made::Define>::FunctionPointer); \
			return &Info;                                                                                               \
		}                                                                                                               \
	}                                                                                                                   \
	void F##Ident##Made::Define([[maybe_unused]] ::Strata::FApp& App) noexcept
// One that has a name, a version and what it needs, and declares nothing at all.
#define STRATA_EMPTY_APP(Ident, Name, Version, Depends) \
	STRATA_DATA_APP(Ident, Name, Version, Depends)      \
	{                                                   \
	}

// The call must be refused as Odoo's AccessError (an FAccessError), with a message containing `Part`.
#define CHECK_ACCESS(Part, ...) CheckRefused<Strata::FAccessError>("an access error", Part, __FILE__, __LINE__, [&]() -> decltype(auto) { return __VA_ARGS__; })

// What only throws, for a function to be given; a lambda that does so has no place to say it before C++23, and clang asks for that.
template <class ReturnType, class ErrorType>
struct TThrowing
{
	explicit TThrowing(ErrorType InError) noexcept(std::is_nothrow_move_constructible_v<ErrorType>)
		: Error(std::move(InError))
	{
	}
	template <class... ArgumentTypes>
	[[noreturn]] ReturnType operator()(ArgumentTypes&&... /*Given*/) const
	{
		throw ErrorType(Error);
	}

private:
	ErrorType Error;
};
template <class ReturnType = void, class ErrorType>
TThrowing<ReturnType, ErrorType> Throwing(ErrorType Error) noexcept(std::is_nothrow_move_constructible_v<ErrorType>)
{
	return TThrowing<ReturnType, ErrorType>(std::move(Error));
}

// ---- databases -----------------------------------------------------------------

using FStrings = std::vector<std::string>;
inline bool Install(const FStrings& Apps, std::string* Why = nullptr)
{
	std::string ErrorText;
	const bool bOk = Strata::Host::Install(Apps, ErrorText);
	if (Why != nullptr)
	{
		*Why = ErrorText;
	}
	else if (!bOk)
	{
		std::cout << "    install: " << ErrorText << "\n";
	}
	return bOk;
}

// Starts the database over on the given storage, with nothing installed.
inline bool Start(const std::string& Storage, std::string* Why = nullptr)
{
	Program().Opened = Storage;
	std::string ErrorText;
	Strata::Host::Close(ErrorText); // it may not be open yet
	ErrorText.clear();
	if (!Strata::Host::Open(Storage, ErrorText))
	{
		std::cout << "    open: " << ErrorText << "\n";
		if (Why != nullptr)
		{
			*Why = ErrorText;
		}
		return false;
	}
	return true;
}

// An empty in-memory database with just these apps.
inline bool Fresh(const FStrings& Apps, std::string* Why = nullptr)
{
	return Start("memory") && Install(Apps, Why);
}

// Storage in a schema no test and no earlier run has used: named by this process and a count.
std::string FreshSchema(const char* Name);
// A name for a database or a PostgreSQL user that no other test and no other run has, beginning as the run's schemas do: what
// a run that was cut off left on the server is cleared after it (tools/tests.mjs). At most 50 bytes: `Word` gives way. A
// database's files are in a folder of its name: on Windows a path has 260 letters at most, so it is best kept short.
std::string NameOnServer(const std::string& Word);
// On PostgreSQL the storages opened while one lives are in a database of the test's own, gone after it; nothing in memory. For
// a test that asks how large the whole database is, as every request of a public demo may: PostgreSQL looks at each of its files
// for that, and beside tests that make tables all the time it comes to no end. It stands before the test's world.
class FOwnDatabase
{
public:
	FOwnDatabase() noexcept(false);
	~FOwnDatabase();
	FOwnDatabase(const FOwnDatabase&) = delete;
	FOwnDatabase& operator=(const FOwnDatabase&) = delete;
	FOwnDatabase(FOwnDatabase&&) = delete;
	FOwnDatabase& operator=(FOwnDatabase&&) = delete;

private:
	std::string OfAllTests; // the settings the other tests go on with
	std::string Name{};
};
// What the connections that hold this run's locks are called in PostgreSQL (application_name): a test that ends them fails.
std::string RunLockName();
// The number of the test that runs now, as --only takes it.
int ThisTestNumber() noexcept;
// Ends every connection the program has to storage written the way FreshSchema writes it, as a
// PostgreSQL that restarts does; nothing for any other storage.
void DropConnections(const std::string& Storage);
// How many transactions wait now for a row or a name that another keeps: in storage written the way FreshSchema writes it as
// PostgreSQL says, in memory as the memory stores count. A test that needs one transaction to wait for another asks this until
// it is so (Becomes), never the clock. By default of the storage the test started.
int HowManyWaitForALock(const std::string& Storage = Program().Opened);
// Whether at least one of them does.
bool SomeoneWaitsForALock(const std::string& Storage = Program().Opened);
// How many connections to storage written the way FreshSchema writes it stand still in a transaction; 0 for any other storage.
std::optional<int64_t> HowManyStandStill(const std::string& Storage = Program().Opened);
// How many names (IStore::LockKey) the connections to storage written the way FreshSchema writes it keep now, as PostgreSQL
// says; 0 for any other storage.
std::optional<int64_t> NamesKept(const std::string& Storage = Program().Opened);
// Compares a text with the one kept in tests/snapshots/<Name>.txt, line by line: lines that are new or gone fail the test.
// Run to accept what is there now, it is written instead.
void CompareSnapshot(const char* Name, const std::string& Now);
// One text of an app in French, for this test process only: Strata ships English only (the owner, 2026-12-15),
// and these tests watch that the language of the work is followed. `Context` is the text's key as `strata gather` writes it.
inline void AddFrench(const std::string& Context, const std::string& Source, const std::string& Text)
{
	Strata::Core::Translations().Add("fr", "msgctxt \"" + Context + "\"\nmsgid \"" + Source + "\"\nmsgstr \"" + Text + "\"\n");
}

// A path under the system's temporary folder that no other run of the tests uses at the same time.
inline std::filesystem::path OwnTempPath(const std::string& Name)
{
	return std::filesystem::temp_directory_path() / ("strata_" + Name + "_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
}
// A folder below `In` whose path is as long as Windows lets a folder's be: 247 letters, so that what lies in it is past the 259 it opens
// without being asked in a way of its own (Core::OfAnyLength).
inline std::filesystem::path LongFolderIn(const std::filesystem::path& In)
{
	const size_t Taken = std::filesystem::absolute(In).native().size();
	return In / std::string(Taken < 200 ? 240 - Taken : 40, 'l');
}
// Where a test keeps its records: in memory, or on PostgreSQL in a schema of its own.
inline std::string Storage(const char* Name)
{
	return Program().Postgres.empty() ? std::string("memory") : FreshSchema(Name);
}
inline bool OnPostgres() noexcept
{
	return !Program().Postgres.empty();
}
// Work on a thread of its own beside the test. When a statement of the test fails while the work still waits for something the test
// holds, that is let go of (`LetGo`) and the work's end is waited for, so that the test says what failed: a plain thread would end
// the program without a word (684).
class FBeside
{
public:
	FBeside(std::function<void()> Work, std::function<void()> InLetGo)
		: LetGo(std::move(InLetGo)), Thread(std::move(Work))
	{
	}
	FBeside(const FBeside&) = delete;
	FBeside& operator=(const FBeside&) = delete;
	FBeside(FBeside&&) = delete;
	FBeside& operator=(FBeside&&) = delete;
	~FBeside()
	{
		if (Thread.joinable())
		{
			Strata::Core::WithoutThrowing("letting go of what the work beside a test waits for", LetGo);
		}
	}
	void Join()
	{
		Thread.join();
	}

private:
	std::function<void()> LetGo;
	std::jthread Thread; // last: it is waited for before the rest goes
};
// Two pieces of work of the same moment, on PostgreSQL: the first is done and not saved yet while the second runs, on another
// thread, to its end or until it waits for the first. Gives what the second was refused with, or nothing.
inline std::string InTheSameMoment(const std::function<void(const Strata::FEnv&)>& First, const std::function<void(const Strata::FEnv&)>& Second)
{
	const auto Handle = Strata::Host::NewEnv();
	const Strata::FEnv Env(Handle.get());
	First(Env);
	std::string Refused;
	std::atomic<bool> bOver = false;
	std::thread Beside([&]
	{
		try
		{
			const auto Own = Strata::Host::NewEnv();
			const Strata::FEnv OwnEnv(Own.get());
			Second(OwnEnv);
			OwnEnv.Commit();
		}
		catch (const std::exception& Problem)
		{
			Refused = Problem.what();
		}
		bOver = true;
	});
	const bool bMet = Becomes([&]
	{ return bOver || SomeoneWaitsForALock(Program().Opened); });
	Env.Commit();
	Beside.join();
	return bMet ? Refused : "the second neither ended nor waited";
}
// Switches multi-company on or off, as the Settings role would (off in a new database).
inline void MultiCompany(bool bOn)
{
	auto Handle = Strata::Host::NewEnv();
	const Strata::FEnv Env(Handle.get());
	Env.SetSetting("group_multi_company", bOn);
	Env.Commit();
}
// A test's first line: a database of its own with these apps installed, or the test ends here.
inline void Begin(const FStrings& Apps)
{
	std::string Why;
	if (!Start(Storage("own"), &Why) || !Install(Apps, &Why))
	{
		throw Strata::FError("the test's database could not be set up: " + Why);
	}
}
FStrings StoredColumns(const std::string& Storage, const std::string& Table);
FStrings StoredTriggers(const std::string& Storage, const std::string& Table);
FStrings LocksHeld(const std::string& Storage, const std::string& Table);
FStrings StoredIndexes(const std::string& Storage, const std::string& Table);
// The names of the btree indexes a table really has over one column.
FStrings StoredIndexNames(const std::string& Storage, const std::string& Table, const std::string& Column);
// The unique and check rules a table really has, by name.
FStrings StoredRules(const std::string& Storage, const std::string& Table);
void RunByHand(const std::string& Storage, const std::string& Statement, const std::string& Connecting = Program().Postgres);

inline FStrings NamesOf(const Strata::FRecordset& Records)
{
	FStrings Out;
	for (const Strata::FRecordset&& Record : Records)
	{
		Out.emplace_back(Record.Get("name").AsStr());
	}
	return Out;
}

template <typename T>
std::vector<T> Sorted(std::vector<T> Items)
{
	std::ranges::stable_sort(Items);
	return Items;
}
inline std::vector<st_id> Sorted(std::initializer_list<st_id> Ids)
{
	return Sorted(std::vector<st_id>(Ids));
}

// ---- the server, asked in this process ------------------------------------------

using FJsonDoc = nlohmann::json;

// The text an object has under `Key`, empty where it has none.
std::string TextUnder(const FJsonDoc& Object, const char* Key);
// What the error of an answer says under `Key` ("message", "code"); nothing where there is no error, or it does not say.
std::string PartOfError(const FJsonDoc& Answer, const char* Key);

struct FRemote
{
	int Status = 0;
	FJsonDoc Body{};
	[[nodiscard]] std::string Error() const
	{
		return PartOfError(Body, "message");
	}
	[[nodiscard]] std::string Text(const char* Key) const
	{
		return TextUnder(Body, Key);
	}
};
inline FJsonDoc ParseJson(const char* Text)
{
	return FJsonDoc::parse(Text);
}
// Keeps the last answer of the server: said where a test asks it for what it has not (Run), as the answer to a refused request has
// none of what the test wanted.
void KeepLastAnswer(const std::string& Asked, int Status, const std::string& Body);
// The JSON of an answer that came another way than by Remote or AskAs.
template <typename AnswerType>
FJsonDoc JsonOf(const AnswerType& Answer)
{
	KeepLastAnswer("answered", Answer.Status, Answer.Body);
	return FJsonDoc::parse(Answer.Body);
}
inline FJsonDoc IdList(std::initializer_list<st_id> Ids)
{
	FJsonDoc Out = FJsonDoc::array();
	for (st_id const Id : Ids)
	{
		Out.push_back(Id);
	}
	return Out;
}
// The value of a cookie an answer sets; empty when it sets none of that name.
inline std::string CookieSet(const Strata::Server::FReply& Reply, const std::string& Name)
{
	for (const auto& [Key, Value] : Reply.Headers)
	{
		if (Key == "Set-Cookie" && Value.starts_with(Name + "="))
		{
			return Value.substr(Name.size() + 1, Value.find(';') - Name.size() - 1);
		}
	}
	return {};
}
// Keeps a login of the running test that was refused: said when the test fails (Run), as one that lost its login shows
// only that later requests were nobody's.
void KeepRefusedLogin(const std::string& Login, const Strata::Server::FReply& Reply);
// What there is to a login that was refused, looked at anew: whether the user is found, and how often of three times the
// password kept is this one. A right password is refused once in thousands of logins (ROADMAP 422): this tells where.
std::string WhyLoginRefused(const std::string& Login, const std::string& Password);
// Sends a login and gives the answer, which the test looks at itself; one that let nobody in is said when the test fails.
inline Strata::Server::FReply AskToLogIn(const std::string& Login, const std::string& Password, const Strata::Server::FHeaders& Headers = {})
{
	Strata::Server::FReply Reply = Strata::Server::Handle("POST", "/api/session/login", FJsonDoc{{"login", Login}, {"password", Password}}.dump(), Headers);
	if (Reply.Status != 200)
	{
		KeepRefusedLogin(Login, Reply);
	}
	return Reply;
}
// Logs in and gives the headers a request of that user carries. Empty when the login is refused: with what is printed, and
// shown (tools/tests.mjs) where the test fails. An error raised inside the login (422) and one the server could not give (5xx) are
// no refusal, which is 401, 403 or 429: they fail the test, as nobody who has the headers alone could tell them apart (581).
inline Strata::Server::FHeaders LogIn(const std::string& Login, const std::string& Password)
{
	const Strata::Server::FReply Reply = AskToLogIn(Login, Password);
	if (Reply.Status >= 500 || Reply.Status == 422)
	{
		Fail(__FILE__, __LINE__, "the login of " + Login + " was answered " + std::to_string(Reply.Status) + ": " + Reply.Body);
	}
	const std::string Token = CookieSet(Reply, "session_id");
	if (Token.empty())
	{
		std::cout << "  beside: the login of " << Login << " was answered " << Reply.Status << ": " << Reply.Body << "; " << WhyLoginRefused(Login, Password) << "\n";
	}
	return Token.empty() ? Strata::Server::FHeaders{} : Strata::Server::FHeaders{{"Cookie", "session_id=" + Token}};
}
// The same for a world whose tests all lean on it: a refused login ends the test there, in words, not where something is missing later.
inline Strata::Server::FHeaders MustLogIn(const std::string& Login, const std::string& Password)
{
	const Strata::Server::FHeaders Who = LogIn(Login, Password);
	if (Who.empty())
	{
		throw std::runtime_error("the login of " + Login + " was refused, so there is nothing to try");
	}
	return Who;
}
// The system gives admin a password of the tests' and takes the "must change it" mark off.
inline constexpr const char* AdminPassword = "the tests' own admin password";
inline Strata::Server::FReply Asked(const std::string& Method, const std::string& Path, const std::string& Body)
{
	Strata::Server::FReply Reply = Strata::Server::Handle(Method, Path, Body, Program().AsAdmin);
	if (Reply.Status == 401 && Strata::HasPart(Reply.Body, "login_required"))
	{ // a new database since the last request: log in again
		{
			auto Handle = Strata::Host::NewEnv();
			const Strata::FEnv Env(Handle.get());
			Strata::Base::Write(Env.Ref("base.user_admin"), Env.Vals({{"password", AdminPassword}, {"must_change_password", false}}));
			Env.Commit();
		}
		Program().AsAdmin = LogIn("admin", AdminPassword);
		Reply = Strata::Server::Handle(Method, Path, Body, Program().AsAdmin);
	}
	return Reply;
}
// The headers of the administrator's session, for requests sent over the network.
inline Strata::Server::FHeaders AdminHeaders(const Strata::Server::FHeaders& More = {})
{
	Asked("GET", "/api", "");
	Strata::Server::FHeaders All = Program().AsAdmin;
	All.insert(All.end(), More.begin(), More.end());
	return All;
}
// What an answer says: its body, or, of one too long to be held, what is read of it while it is sent.
inline std::string TextOfReply(const Strata::Server::FReply& Reply)
{
	std::string Out = Reply.Body;
	while (Reply.Read && Out.size() < Reply.Size)
	{
		Out += Reply.Read(Out.size(), size_t{1} << 20U);
	}
	return Out;
}
// A request answered in this process, without the network.
inline FRemote Remote(const char* Method, const std::string& Path, const FJsonDoc& Body = nullptr)
{
	const Strata::Server::FReply Reply = Asked(Method, Path, Body.is_null() ? std::string() : Body.dump());
	const std::string Text = TextOfReply(Reply);
	KeepLastAnswer(Method + (" " + Path), Reply.Status, Text);
	return FRemote{.Status = Reply.Status, .Body = Text.empty() ? FJsonDoc() : FJsonDoc::parse(Text)};
}
inline FRemote Post(const std::string& Path, const FJsonDoc& Body = FJsonDoc::object())
{
	return Remote("POST", Path, Body);
}
inline FRemote Get(const std::string& Path)
{
	return Remote("GET", Path);
}
// Whether a value of an answer is a text without anything in it. (Its own empty() is of lists and objects.)
inline bool IsBlank(const FJsonDoc& Value)
{
	return Value.is_string() && Value.get_ref<const std::string&>().empty();
}
inline bool Has(const std::string& Text, std::string_view Part) noexcept
{
	return Text.find(Part) != std::string::npos;
}

// The request must be refused with this status and a message containing `Part`.
#define REFUSED(Path, Body, Code, Part) Refused(__LINE__, Path, Body, Code, Part)
inline void Refused(int Line, const std::string& Path, const char* Body, int Code, const char* Part)
{
	const Strata::Server::FReply Reply = Asked("POST", Path, Body);
	const FRemote Remote{.Status = Reply.Status, .Body = FJsonDoc::parse(Reply.Body)};
	++GChecks;
	if (Remote.Status != Code || !Has(Remote.Error(), Part))
	{
		Fail(__FILE__, Line, std::string(Body) + " answered " + std::to_string(Remote.Status) + ": " + Remote.Error());
	}
}

// A request as someone (the headers LogIn() gave), or as no one.
inline FRemote AskAs(const Strata::Server::FHeaders& Who, const char* Method, const std::string& Path, const FJsonDoc& Body = nullptr)
{
	const Strata::Server::FReply Reply = Strata::Server::Handle(Method, Path, Body.is_null() ? std::string() : Body.dump(), Who);
	const std::string Text = TextOfReply(Reply);
	KeepLastAnswer(Method + (" " + Path), Reply.Status, Text);
	return FRemote{.Status = Reply.Status, .Body = Text.empty() ? FJsonDoc() : FJsonDoc::parse(Text, nullptr, false)};
}
inline std::string CodeOf(const FRemote& Answer)
{
	return PartOfError(Answer.Body, "code");
}
// JSON with each '#' replaced by the next id.
inline FJsonDoc ParseJsonWithIds(const char* Text, std::initializer_list<st_id> Ids)
{
	std::string Out;
	const Strata::TListView<const st_id> Known = Strata::Detail::ListOf(Ids.begin(), Ids.size());
	size_t Next = 0;
	for (const char Letter : std::string_view(Text))
	{
		if (Letter == '#' && Next < Known.size())
		{
			Out += std::to_string(Known.at(Next));
			++Next;
		}
		else
		{
			Out += Letter;
		}
	}
	return FJsonDoc::parse(Out);
}

// Asks the same thing twice, once naming `Real` and once naming `Made` where the path or the body
// has '@' ('#' in the body takes the next of `Ids`), and checks that the two answers are one, word
// for word, the name itself aside: what is kept from someone is answered as what does not exist.
// Gives the status both answers had.
inline int SameAnswer(const Strata::Server::FHeaders& Who, const char* Method, const std::string& Path, const std::string& Body, const std::string& Real, const std::string& Made,
                      std::initializer_list<st_id> Ids = {})
{
	const auto Told = [&](const std::string& Name)
	{
		const auto With = [&](std::string Text)
		{
			for (size_t At = 0; (At = Text.find('@')) != std::string::npos;)
			{
				Text.replace(At, 1, Name);
			}
			return Text;
		};
		const FRemote Got = AskAs(Who, Method, With(Path), Body.empty() ? FJsonDoc(nullptr) : ParseJsonWithIds(With(Body).c_str(), Ids));
		std::string Said = Got.Body.dump();
		const auto InWord = [&](size_t At)
		{ return At < Said.size() && (std::isalnum(static_cast<unsigned char>(Said.at(At))) || Said.at(At) == '_'); };
		for (size_t At = 0; (At = Said.find(Name, At)) != std::string::npos; ++At)
		{ // the name itself, not a longer one it is part of ("key" in "apikeys")
			if (!InWord(At - 1) && !InWord(At + Name.size()))
			{
				Said.replace(At, Name.size(), "@");
			}
		}
		return std::to_string(Got.Status) + " " + Said;
	};
	const std::string Kept = Told(Real);
	const std::string Missing = Told(Made);
	CHECK_EQ(Kept, Missing);
	return std::stoi(Kept);
}
