// A program started by this one and gone with it: text can be written to it, and the lines it prints are read as they come.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Strata::Core
{

	// What a program finds in its environment beside, or in place of, what this one has in its own. Passwords go this way: the
	// words a program is started with can be read by everybody on the computer.
	using FEnvironment = std::map<std::string, std::string>;
	// What a started program finds around it beside what it is given.
	enum class ESurroundings : uint8_t
	{
		Own,  // all this program has in its own environment
		Bare, // only what the system and libpq need of it (IsKeptBare), and a PATH of the system's folders: no key or password this program was started with
	};
	// Whether a program started bare still finds this one of this program's own: where the system is and keeps temporary files,
	// whose folders it works in and in which language, and libpq's settings (PG...) but for a password, which goes in a file.
	bool IsKeptBare(std::string Name);

	class FChildProcess
	{
	public:
		// Starts `Program` with these words after its name, no shell between. `OnLine` is told each line it prints, on either of its
		// outputs, from a thread of its own. Throws an FError when it cannot be started.
		FChildProcess(const std::filesystem::path& Program, const std::vector<std::string>& Words, std::function<void(const std::string&)> OnLine, const FEnvironment& Environment = {},
		              ESurroundings Surroundings = ESurroundings::Own);
		// Stops it: Stop(), with ten seconds' patience.
		~FChildProcess();
		FChildProcess(const FChildProcess&) = delete;
		FChildProcess& operator=(const FChildProcess&) = delete;
		FChildProcess(FChildProcess&&) = delete;
		FChildProcess& operator=(FChildProcess&&) = delete;

		// Writes a line to what it reads from. One that is gone reads nothing: that is no error here.
		void WriteLine(const std::string& Text);
		[[nodiscard]] bool IsRunning() const noexcept;
		// What it ended with, 0 when all went well; none while it runs.
		[[nodiscard]] std::optional<int> EndedWith() const noexcept;
		// Closes what it reads from, which a program made for this takes as the word to end, and waits. One that has not
		// ended after so many seconds is ended.
		void Stop(int Seconds);

	private:
		struct FImpl;
		std::unique_ptr<FImpl> Impl;
	};

	struct FProgramResult
	{
		int Code = 0;                     // what it ended with: 0 when all went well
		std::vector<std::string> Lines{}; // the last it printed, two hundred at the most
	};
	// Runs a program to its end; `Given` is a line it reads. `MayGoOn` is asked while it runs: it is ended when that says no,
	// and this throws.
	FProgramResult RunToEnd(const std::filesystem::path& Program, const std::vector<std::string>& Words, const FEnvironment& Environment, const std::string& Given, const std::function<bool()>& MayGoOn,
	                        ESurroundings Surroundings = ESurroundings::Own);
	// Where a program of this name is in `Folder`, named whole. It is looked for nowhere else: not where PATH says, to which
	// others may have added a folder of theirs, nor from the folder this program works in (468). Throws when it is not there.
	std::filesystem::path ProgramIn(const std::string& Name, const std::string& Folder);
	// Runs one of PostgreSQL's programs (pg_dump, pg_restore) to its end, as RunToEnd does: the one in `Folder` (ProgramIn), with
	// a bare environment beside `Environment`, so that it holds none of this program's keys and passwords (468).
	FProgramResult RunPostgresProgram(const std::string& Name, const std::string& Folder, const std::vector<std::string>& Words, const FEnvironment& Environment, const std::function<bool()>& MayGoOn);

	// Called first in main(): writing to a connection or a program that is gone is an error to handle, not, as Linux has it
	// by default, the end of this whole program (SIGPIPE). On Windows there is nothing to do.
	void KeepRunningWhenReadersLeave() noexcept;
	// The words this program was started with, its own name first, in UTF-8: what main() gets on Windows is in an alphabet of the
	// computer's country.
	std::vector<std::string> WordsOfThisProgram(int Count, const char* const* Words);
	// This program's own file.
	std::filesystem::path OwnProgram();

} // namespace Strata::Core
