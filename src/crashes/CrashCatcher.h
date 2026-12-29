// Catching a crash: what ends the process (a fault, an abort, an exception nobody caught) is written to a file opened at the
// start, into memory set aside then, without taking a lock or asking for memory. The next start takes the files of
// processes that ended, and keeps them as crash reports until they are sent. One that is empty was left by a process that could not
// even write: that is a report too. What a thread of the server met and went on
// after (Core::ForLastingThread) is kept as a report at once.
#pragma once

#include "crashes/CrashReport.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Crashes
{
	// From now on a crash of this process is written to a file of its own in `Folder`/crashes, which the process holds
	// open and locked while it runs; servers on other computers and in containers may share the folder. Once per process; `Release` names
	// the build.
	void CatchCrashesInto(const std::filesystem::path& Folder, const std::string& Release);

	// The same where no folder is kept for it: what ends the process is said in its log, on the standard error.
	void CatchCrashesIntoLog(const std::string& Release);

	// A clean end: this process's file goes, and a crash is no longer caught.
	void StopCatchingCrashes() noexcept;
	// Does that as it goes. Made first of all in main(), so that every end the program chooses itself is a clean one, a start that failed
	// among them, and none but a clean one is: whatever goes wrong until then is still caught.
	class FStopsCatchingCrashes
	{
	public:
		FStopsCatchingCrashes() = default;
		~FStopsCatchingCrashes()
		{
			StopCatchingCrashes();
		}
		FStopsCatchingCrashes(const FStopsCatchingCrashes&) = delete;
		FStopsCatchingCrashes& operator=(const FStopsCatchingCrashes&) = delete;
		FStopsCatchingCrashes(FStopsCatchingCrashes&&) = delete;
		FStopsCatchingCrashes& operator=(FStopsCatchingCrashes&&) = delete;
	};

	// The type of a report of a process that left its file empty: it was ended at once, by the system as its memory was broken, from
	// outside, or with the whole computer. Its time is when that process began: nobody knows when it ended.
	inline constexpr std::string_view EndedSilently = "an end without a word";

	// The crashes of processes that have ended, newly found: each is kept in `Folder`/crashes as a report to be sent
	// (QueuedCrashes), and its process's file goes. The file of a process that still runs is left alone; an empty one is
	// a report of EndedSilently; a damaged one goes.
	std::vector<FCrashReport> TakeEndedCrashes(const std::filesystem::path& Folder);

	// The reports kept to be sent, the oldest first: the ten newest at the most, the rest go.
	std::vector<std::filesystem::path> QueuedCrashes(const std::filesystem::path& Folder);

	// What a crash writes, in the shape ReportFromText reads, for a test to read without crashing: `Type` and `Message`
	// as given, and the frames of the stack where it is called.
	std::string CrashTextHere(const char* Type, const char* Message);

	// What a crash writes with one frame in `Module` at offset 1: for a test to build a report with a module name no file
	// on this computer has.
	std::string CrashTextWithModule(const std::string& Module);
	// The file name of the program or library an address is in, as a crash report says it; empty for an address in none.
	std::string ModuleNameAt(const void* Address);
} // namespace Strata::Crashes
