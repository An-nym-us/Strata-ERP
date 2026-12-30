// The strata program started on a database of a test as one more server of it, with a folder of apps of its own: run to its
// end, or watched while it runs and ended halfway.
#pragma once

#include "Harness.h"
#include "Strata/Host.h"
#include "basics/ChildProcess.h"
#include "basics/Text.h"
#include "databases/DatabasesWorld.h"

#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

// Storage that a test can open again: on PostgreSQL a schema of its own, in memory a store kept under a name.
inline std::string Reopenable(const char* Name)
{
	return OnPostgres() ? FreshSchema(Name) : "memory:" + std::string(Name);
}
// The database closed and opened again, as a server that starts again does: "" when it opened.
inline std::string Reopen(const std::string& Storage)
{
	std::string Why;
	Strata::Host::Close(Why);
	return Strata::Host::Open(Storage, Why) ? std::string() : "refused: " + Why;
}

// A folder of apps for the strata program, which this program does not mount: each app's library under its name.
struct FServerApps
{
	std::filesystem::path Path = OwnTempPath("start"), Files = OwnTempPath("startfiles");
	FServerApps() noexcept(false)
	{
		std::filesystem::create_directories(Path);
		std::filesystem::create_directories(Files);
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
		std::filesystem::copy_file(std::filesystem::path(STRATA_FIXTURES_DIR) / (Fixture + STRATA_LIB_EXT), Path / (App + STRATA_LIB_EXT), std::filesystem::copy_options::overwrite_existing);
	}
	// What a server of the database with these apps is started with, as one more computer starts it: it opens the
	// database and ends (strata prepare-database, told nothing).
	[[nodiscard]] FStrings Words(const std::string& Storage, const FStrings& More) const
	{
		FStrings Out = {"prepare-database", Strata::Core::Utf8Of(Path), "--apps-trust-folder", "--allow-unsafe-start", "--db", Storage, "--jobs", "0", "--data-dir", Strata::Core::Utf8Of(Files), "--secrets", Strata::Core::Utf8Of(Files)};
		Out.insert(Out.end(), More.begin(), More.end());
		return Out;
	}
	// Such a server, run to its end: what it ended with, and what it said.
	[[nodiscard]] Strata::Core::FProgramResult Start(const std::string& Storage, const FStrings& More = {}) const
	{
		return Strata::Core::RunToEnd(StrataProgram(), Words(Storage, More), {}, "{}", []() noexcept
		{ return true; });
	}
};

// All a server that ran to its end said.
inline std::string Said(const Strata::Core::FProgramResult& Result)
{
	std::string Out;
	for (const std::string& Line : Result.Lines)
	{
		Out += Line + "\n";
	}
	return Out;
}

// One such server while it runs: what it said so far is read as it says it.
class FRunningServer
{
public:
	FRunningServer(const FServerApps& Apps, const std::string& Storage, const FStrings& More = {})
	{
		Child = std::make_unique<Strata::Core::FChildProcess>(StrataProgram(), Apps.Words(Storage, More), [this](const std::string& Line)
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
	std::unique_ptr<Strata::Core::FChildProcess> Child{}; // after what it writes to: it may say something until it is gone
};
