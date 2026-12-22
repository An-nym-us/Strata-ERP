// What every test file shares: the checks (CHECK, CHECK_EQ, CHECK_ERROR, CHECK_ACCESS), starting a
// database, asking the server as someone, and the list of areas. Each test runs alone in a process
// of its own (tools/tests.mjs), so it starts with nothing installed and sets up what it needs.
#pragma once

#include <contacts/Contacts.h>
#include <sale/Sale.h>
#include <Strata/Base.h>
#include <Strata/BaseModels.h>
#include <Strata/Model.h>
#include <Strata/Host.h>
#include <Strata/Sdk.h>
#include <Strata/Server.h>

#include <login/Auth.h>
#include <access/Access.h>
#include <settings/Settings.h>
#include <basics/Text.h>
#include <basics/Texts.h>
#include <mounting/Apps.h>
#include <mounting/Runtime.h>
#include <models/Tables.h>
#include <views/Views.h>
#include <basics/Crypto.h>
#include <json.hpp>

#include <filesystem>
#include <fstream>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

// ---- checks and tests ----------------------------------------------------------

inline int GChecks = 0, GFailed = 0;
inline std::string GTest;                 // the test that runs
inline std::string GPostgres;             // libpq connection settings; empty: records are kept in memory
inline std::vector<std::string> GMounted; // the app libraries mounted from disk

// One area's tests: a function that calls Run() for each, and the apps compiled into the area's
// file, which every test may install. Made once per area, at file level.
struct FArea
{
	FArea(const char* Name, std::vector<st_entry_fn> Apps, void (*Tests)());
};
// How many seconds this thread's own code has run (with `bWholeProcess`: all of the process's threads, the system's work for
// them too), other programs' turns left out: a limit on it holds however busy the computer is.
double Worked(bool bWholeProcess = false);
// What a test program over its memory (STRATA_TEST_MEMORY) ends with.
inline constexpr int OverItsMemory = 86;
// Whether the address sanitizer is in the build, and what a limit in seconds is multiplied by: the sanitizers look at every access to memory, and are
// there to find wrong ones, not to say how fast the code is.
#if defined(__SANITIZE_ADDRESS__)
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
// Says why a test does nothing here (it needs PostgreSQL, say); a test that checks nothing fails otherwise.
void Skip(const char* Why);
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

// Arms crash catching into `Folder` and ends as `Kind` says: "fault", "abort", "exception" or "clean" (tests/crashes).
int CrashOnPurpose(const std::string& Kind, const std::string& Folder);

// Runs one test; `Name` says in a sentence what holds. Only the test this process was started for runs.
void Run(const char* Name, const std::function<void()>& Body);

inline void Fail(const char* File, int Line, const std::string& What)
{
	++GFailed;
	std::cout << "  FAIL " << GTest << " (" << File << ":" << Line << "): " << What << "\n";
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
	for (st_id Id : Ids)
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
#define CHECK(Condition)                          \
	do                                            \
	{                                             \
		++GChecks;                                \
		if (!(Condition))                         \
			Fail(__FILE__, __LINE__, #Condition); \
	} while (0)
// A value as a test keeps it: a text that is only looked at is copied, since what it looks at may be gone after the line.
template <typename TValue>
auto HeldForCheck(TValue&& Value)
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
#define CHECK_EQ(Actual, Expected)                                                                                             \
	do                                                                                                                         \
	{                                                                                                                          \
		++GChecks;                                                                                                             \
		auto ActualValue = HeldForCheck(Actual);                                                                               \
		decltype(ActualValue) ExpectedValue((Expected));                                                                       \
		if (!(ActualValue == ExpectedValue))                                                                                   \
			Fail(__FILE__, __LINE__, std::string(#Actual) + " is " + Show(ActualValue) + ", expected " + Show(ExpectedValue)); \
	} while (0)
// The call must fail with an error whose message contains `Part`.
#define CHECK_ERROR(Part, ...)                                                                    \
	do                                                                                            \
	{                                                                                             \
		++GChecks;                                                                                \
		try                                                                                       \
		{                                                                                         \
			__VA_ARGS__;                                                                          \
			Fail(__FILE__, __LINE__, "expected an error containing '" + std::string(Part) + "'"); \
		}                                                                                         \
		catch (const Strata::FError& Caught)                                                      \
		{                                                                                         \
			if (std::string(Caught.what()).find(Part) == std::string::npos)                       \
				Fail(__FILE__, __LINE__, std::string("wrong error: ") + Caught.what());           \
		}                                                                                         \
	} while (0)

// The call must be refused as Odoo's AccessError (an FAccessError), with a message containing `Part`.
#define CHECK_ACCESS(Part, ...)                                                                             \
	do                                                                                                      \
	{                                                                                                       \
		++GChecks;                                                                                          \
		try                                                                                                 \
		{                                                                                                   \
			__VA_ARGS__;                                                                                    \
			Fail(__FILE__, __LINE__, "expected an access error containing '" + std::string(Part) + "'");    \
		}                                                                                                   \
		catch (const FAccessError& Caught)                                                                  \
		{                                                                                                   \
			if (std::string(Caught.what()).find(Part) == std::string::npos)                                 \
				Fail(__FILE__, __LINE__, std::string("wrong access error: ") + Caught.what());              \
		}                                                                                                   \
		catch (const Strata::FError& Caught)                                                                \
		{                                                                                                   \
			Fail(__FILE__, __LINE__, std::string("refused, but not as an access error: ") + Caught.what()); \
		}                                                                                                   \
	} while (0)

// ---- databases -----------------------------------------------------------------

using FStrings = std::vector<std::string>;
inline bool Install(const FStrings& Apps, std::string* Why = nullptr)
{
	std::string ErrorText;
	bool bOk = Strata::Host::Install(Apps, ErrorText);
	if (Why)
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
inline std::string GOpened; // the storage Start() opened last, for RunByHand
inline bool Start(const std::string& Storage)
{
	GOpened = Storage;
	std::string ErrorText;
	Strata::Host::Close(ErrorText); // it may not be open yet
	ErrorText.clear();
	if (!Strata::Host::Open(Storage, ErrorText))
	{
		std::cout << "    open: " << ErrorText << "\n";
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
// What the connections that hold this run's locks are called in PostgreSQL (application_name): a test that ends them fails.
std::string RunLockName();
// The number of the test that runs now, as --only takes it.
int ThisTestNumber();
// Ends every connection the program has to storage written the way FreshSchema writes it, as a
// PostgreSQL that restarts does; nothing for any other storage.
void DropConnections(const std::string& Storage);
// How many connections of the program to storage written the way FreshSchema writes it are waiting for a lock that another
// holds, as PostgreSQL says: a test that needs one transaction to wait for another asks this, not the clock.
int HowManyWaitForALock(const std::string& Storage);
// Whether at least one of them is.
bool SomeoneWaitsForALock(const std::string& Storage);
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
// Where a test keeps its records: in memory, or on PostgreSQL in a schema of its own.
inline std::string Storage(const char* Name)
{
	return GPostgres.empty() ? std::string("memory") : FreshSchema(Name);
}
inline bool OnPostgres()
{
	return !GPostgres.empty();
}
// Switches multi-company on or off, as the Settings role would (off in a new database).
inline void MultiCompany(bool bOn)
{
	auto Handle = Strata::Host::NewEnv();
	Strata::FEnv Env(Handle.get());
	Env.SetSetting("group_multi_company", bOn);
	Env.Commit();
}
// A test's first line: a database of its own with these apps installed, or the test ends here.
inline void Begin(const FStrings& Apps)
{
	std::string Why;
	if (!Start(Storage("own")) || !Install(Apps, &Why))
	{
		throw Strata::FError("the test's database could not be set up: " + Why);
	}
}
FStrings StoredColumns(const std::string& Storage, const std::string& Table);
FStrings StoredIndexes(const std::string& Storage, const std::string& Table);
// The names of the btree indexes a table really has over one column.
FStrings StoredIndexNames(const std::string& Storage, const std::string& Table, const std::string& Column);
// The unique and check rules a table really has, by name.
FStrings StoredRules(const std::string& Storage, const std::string& Table);
void RunByHand(const std::string& Storage, const std::string& Statement);

inline FStrings NamesOf(Strata::FRecordset Records)
{
	FStrings Out;
	for (Strata::FRecordset Record : Records)
	{
		Out.emplace_back(Record.Get("name").AsStr());
	}
	return Out;
}

template <typename T>
std::vector<T> Sorted(std::vector<T> Items)
{
	std::sort(Items.begin(), Items.end());
	return Items;
}
inline std::vector<st_id> Sorted(std::initializer_list<st_id> Ids)
{
	return Sorted(std::vector<st_id>(Ids));
}

// ---- the server, asked in this process ------------------------------------------

using FJsonDoc = nlohmann::json;

struct FRemote
{
	int Status;
	FJsonDoc Body;
	std::string Error() const
	{
		return Body.is_object() && Body.contains("error") ? Body["error"].value("message", std::string()) : std::string();
	}
};
inline FJsonDoc ParseJson(const char* Text)
{
	return FJsonDoc::parse(Text);
}
inline FJsonDoc IdList(std::initializer_list<st_id> Ids)
{
	FJsonDoc Out = FJsonDoc::array();
	for (st_id Id : Ids)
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
		if (Key == "Set-Cookie" && Value.rfind(Name + "=", 0) == 0)
		{
			return Value.substr(Name.size() + 1, Value.find(';') - Name.size() - 1);
		}
	}
	return {};
}
// A login answered with an error raised inside it (422), or one the server could not give (5xx): no test expects either, a
// refused login is 401, 403 or 429. Said with its body, which the test's own check does not show (ROADMAP 422).
inline Strata::Server::FReply SayWhatBrokeLogin(Strata::Server::FReply Reply)
{
	if (Reply.Status >= 500 || Reply.Status == 422)
	{
		std::cout << "  FAIL a login was answered " << Reply.Status << ": " << Reply.Body << "\n";
	}
	return Reply;
}
// Logs in and gives the headers a request of that user carries. Empty when the login is refused.
inline Strata::Server::FHeaders LogIn(const std::string& Login, const std::string& Password)
{
	const Strata::Server::FReply Reply = SayWhatBrokeLogin(Strata::Server::Handle("POST", "/api/session/login", FJsonDoc{{"login", Login}, {"password", Password}}.dump()));
	const std::string Token = CookieSet(Reply, "session_id");
	return Token.empty() ? Strata::Server::FHeaders{} : Strata::Server::FHeaders{{"Cookie", "session_id=" + Token}};
}
// The tests' own requests are the administrator's, logged in once per database: the system
// gives admin a password of the tests' and takes the "must change it" mark off.
inline const char* AdminPassword = "the tests' own admin password";
inline Strata::Server::FHeaders GAdmin;
inline Strata::Server::FReply Asked(const std::string& Method, const std::string& Path, const std::string& Body)
{
	Strata::Server::FReply Reply = Strata::Server::Handle(Method, Path, Body, GAdmin);
	if (Reply.Status == 401 && Reply.Body.find("login_required") != std::string::npos)
	{ // a new database since the last request: log in again
		{
			auto Handle = Strata::Host::NewEnv();
			Strata::FEnv Env(Handle.get());
			Strata::Base::Write(Env.Ref("base.user_admin"), Env.Vals({{"password", AdminPassword}, {"must_change_password", false}}));
			Env.Commit();
		}
		GAdmin = LogIn("admin", AdminPassword);
		Reply = Strata::Server::Handle(Method, Path, Body, GAdmin);
	}
	return Reply;
}
// The headers of the administrator's session, for requests sent over the network.
inline Strata::Server::FHeaders AdminHeaders(const Strata::Server::FHeaders& More = {})
{
	Asked("GET", "/api", "");
	Strata::Server::FHeaders All = GAdmin;
	All.insert(All.end(), More.begin(), More.end());
	return All;
}
// A request answered in this process, without the network.
inline FRemote Remote(const char* Method, const std::string& Path, const FJsonDoc& Body = nullptr)
{
	const Strata::Server::FReply Reply = Asked(Method, Path, Body.is_null() ? std::string() : Body.dump());
	return FRemote{Reply.Status, Reply.Body.empty() ? FJsonDoc() : FJsonDoc::parse(Reply.Body)};
}
inline FRemote Post(const std::string& Path, const FJsonDoc& Body = FJsonDoc::object())
{
	return Remote("POST", Path, Body);
}
inline FRemote Get(const std::string& Path)
{
	return Remote("GET", Path);
}
inline bool Has(const std::string& Text, std::string_view Part)
{
	return Text.find(Part) != std::string::npos;
}

// The request must be refused with this status and a message containing `Part`.
#define REFUSED(Path, Body, Code, Part) Refused(__LINE__, Path, Body, Code, Part)
inline void Refused(int Line, const std::string& Path, const char* Body, int Code, const char* Part)
{
	const Strata::Server::FReply Reply = Asked("POST", Path, Body);
	const FRemote Remote{Reply.Status, FJsonDoc::parse(Reply.Body)};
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
	return FRemote{Reply.Status, Reply.Body.empty() ? FJsonDoc() : FJsonDoc::parse(Reply.Body, nullptr, false)};
}
inline std::string CodeOf(const FRemote& Answer)
{
	return Answer.Body.is_object() && Answer.Body.contains("error") ? Answer.Body["error"].value("code", std::string()) : std::string();
}
// JSON with each '#' replaced by the next id.
inline FJsonDoc ParseJsonWithIds(const char* Text, std::initializer_list<st_id> Ids)
{
	std::string Out;
	auto Next = Ids.begin();
	for (const char* At = Text; *At; ++At)
	{
		if (*At == '#' && Next != Ids.end())
		{
			Out += std::to_string(*Next++);
		}
		else
		{
			Out += *At;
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
			for (size_t At; (At = Text.find('@')) != std::string::npos;)
			{
				Text.replace(At, 1, Name);
			}
			return Text;
		};
		const FRemote Got = AskAs(Who, Method, With(Path), Body.empty() ? FJsonDoc(nullptr) : ParseJsonWithIds(With(Body).c_str(), Ids));
		std::string Said = Got.Body.dump();
		const auto InWord = [&](size_t At)
		{ return At < Said.size() && (std::isalnum(static_cast<unsigned char>(Said[At])) || Said[At] == '_'); };
		for (size_t At = 0; (At = Said.find(Name, At)) != std::string::npos; ++At)
		{ // the name itself, not a longer one it is part of ("key" in "apikeys")
			if (!InWord(At - 1) && !InWord(At + Name.size()))
			{
				Said.replace(At, Name.size(), "@");
			}
		}
		return std::to_string(Got.Status) + " " + Said;
	};
	const std::string Kept = Told(Real), Missing = Told(Made);
	CHECK_EQ(Kept, Missing);
	return std::stoi(Kept);
}
