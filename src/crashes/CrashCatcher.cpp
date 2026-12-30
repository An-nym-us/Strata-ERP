// Catching a crash in a process that is breaking: the handlers write into memory set aside at the start and into a file
// opened then, and take no lock and ask for no memory. The next start reads that file as a stranger's.
#include "crashes/CrashCatcher.h"
#include "basics/KeptToTheEnd.h"
#include "crashes/CrashReport.h"

#include "basics/Crypto.h"
#include "basics/OpenFile.h"
#include "basics/Secrets.h"
#include "basics/StackRoom.h"
#include "basics/Text.h"
#include "basics/WithoutThrowing.h"

#include <Strata/Sdk.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <charconv>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <exception>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iostream>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#ifdef _WIN32
#	include "basics/WindowsNames.h"
#else
#	include "basics/SystemCalls.h"

#	include <dlfcn.h>
#	include <execinfo.h>
#	include <fcntl.h>
#	include <sys/file.h>
#	include <unistd.h>
#endif

namespace Strata::Crashes
{
	namespace
	{
		constexpr size_t MostFramesCaught = 60; // RtlCaptureStackBackTrace takes fewer than 63 with the one it skips
		constexpr size_t TextRoom = size_t{64} * 1024;
		constexpr size_t MostWordBytes = 1500; // of the type and the message: ReportFromText takes 2,000
		constexpr size_t MostKept = 10;
		constexpr size_t MostTroublesKept = 100; // different ones of one run, for words may differ each time; the ten newest stay
		constexpr size_t MostReadBytes = (size_t{1024} * 1024) + 1;

#ifdef _WIN32
		using FFileHandle = HANDLE;
		const FFileHandle NoFile = INVALID_HANDLE_VALUE;
		constexpr std::string_view SystemName = "Windows";
#else
		using FFileHandle = int;
		constexpr FFileHandle NoFile = -1;
		constexpr std::string_view SystemName = "Linux";
#endif

		// Everything a crash needs, set aside before it: nothing is asked for while the process breaks.
		struct FSetAside
		{
			std::array<char, 33> Id{};
			std::array<char, 200> Release{};
			std::array<char, MostWordBytes + 1> Message{};
			std::array<char, 1040> Module{};
#ifdef _WIN32
			std::array<wchar_t, 520> WideModule{};
#endif
			std::array<void*, MostFramesCaught> Frames{};
			std::array<char, TextRoom> Text{};
		};
		FSetAside GSetAside;
		std::atomic<bool> GWritten = false;
		std::atomic<FFileHandle> GFile = NoFile;
		std::atomic<bool> GIntoLog = false;            // that file is the standard error, which is not ours to close
		constexpr std::string_view CleanEnd = "ended"; // what a file says for the moment between a clean end and its going
		std::filesystem::path& PathOfReport() noexcept
		{
			static Core::TKeptToTheEnd<std::filesystem::path> const Path;
			return *Path; // a name: the file is closed by whoever opened it
		}
		std::terminate_handler GEarlierTerminate = nullptr;

		// Puts a text where there is room for it and the zero after it, cut to that.
		constexpr void SetAside(TListView<char> To, std::string_view Text) noexcept
		{
			*std::ranges::copy(Text.substr(0, To.size() - 1), To.begin()).out = '\0';
		}

		// Writes JSON into memory given to it, without asking for more; what does not fit is left out.
		class FAppend
		{
		public:
			explicit FAppend(TListView<char> Out) noexcept
				: Begin(Out.begin()), Next(Out.begin()), End(Out.end())
			{
			}
			void Raw(std::string_view Text) noexcept
			{
				for (const char Letter : Text)
				{
					Put(Letter);
				}
			}
			// A JSON string's inside, at most `MostWordBytes` of `Text`; with `bAscii` a byte above 0x7F becomes '?', so
			// that words in the computer's own alphabet stay UTF-8.
			void Escaped(std::string_view Text, bool bAscii) noexcept
			{
				for (const char Letter : Text.substr(0, MostWordBytes))
				{
					const auto Byte = NumberCutTo<unsigned char>(Letter);
					if (Byte == '"' || Byte == '\\')
					{
						Put('\\');
					}
					Put(Byte < 0x20 || (bAscii && Byte > 0x7E) ? '?' : Letter);
				}
			}
			void Number(uint64_t Value) noexcept
			{
				std::array<char, 24> Digits{}; // std::to_chars allocates nothing and takes no lock: it may run in a broken process
				Raw(std::string_view(Digits.data(), std::to_chars(Digits.data(), std::to_address(Digits.end()), Value).ptr));
			}
			[[nodiscard]] size_t Length() const noexcept
			{
				return NumberCutTo<size_t>(Next - Begin);
			}
			// Whether all of it had room, and one letter more.
			[[nodiscard]] bool Fits() const noexcept
			{
				return Next != End;
			}

		private:
			TListView<char>::iterator Begin, Next, End;
			void Put(char Letter) noexcept
			{
				if (Next != End)
				{
					*Next = Letter;
					++Next;
				}
			}
		};

		// The stack where it is called, the innermost first, without this function.
		size_t CaptureFrames(TListView<void*> Frames) noexcept
		{
#ifdef _WIN32
			return RtlCaptureStackBackTrace(1, NumberCutTo<DWORD>(Frames.size()), Frames.data(), nullptr);
#else
			const int Count = backtrace(Frames.data(), NumberCutTo<int>(Frames.size()));
			return Count > 1 ? NumberCutTo<size_t>(Count - 1) : 0;
#endif
		}

#ifndef _WIN32
		// An app's library is loaded from this program's own memory (FLibraryFile): the name it was given there, which is its file's.
		// Any other name as it is.
		std::string_view NameInMemory(const char* Loaded, std::array<char, 256>& Room)
		{
			constexpr std::string_view Named = "/memfd:", Ending = " (deleted)";
			const ssize_t Length = readlink(Loaded, Room.data(), Room.size());
			const std::string_view Read(Room.data(), Length > 0 ? static_cast<size_t>(Length) : 0);
			if (!Read.starts_with(Named))
			{
				return Loaded;
			}
			return Read.substr(Named.size(), Read.find(Ending) - Named.size()); // to the end without it: npos is far past it
		}
#endif

		// The file name of the module an address is in, into the memory set aside, and the module's start; false when the
		// address is in none.
		// Note: GetModuleHandleExW and dladdr may take the loader's lock, which a crash inside the loader holds
		bool ModuleOf(const void* Address, uintptr_t& Base) noexcept
		{
#ifdef _WIN32
			HMODULE Module = nullptr;
			if ((GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCWSTR>(Address), &Module) == 0) ||
			    GetModuleFileNameW(Module, GSetAside.WideModule.data(), 519) == 0)
			{
				return false;
			}
			const std::wstring_view Whole = GSetAside.WideModule.data();
			const size_t Start = Whole.find_last_of(L"\\/") + 1; // all of it without a folder: npos + 1 is 0
			GSetAside.Module.fill('\0');                         // the name leaves the last place as it is, so it always ends there
			if (WideCharToMultiByte(CP_UTF8, 0, std::next(GSetAside.WideModule.data(), NumberCutTo<ptrdiff_t>(Start)), NumberCutTo<int>(Whole.size() - Start), GSetAside.Module.data(), NumberCutTo<int>(GSetAside.Module.size() - 1), nullptr, nullptr) == 0)
			{
				GSetAside.Module.front() = '\0'; // a part of a name that had no room is no name
			}
			Base = std::bit_cast<uintptr_t>(Module); // bytes: an address as a number
#else
			Dl_info Info{};
			if (!dladdr(Address, &Info) || !Info.dli_fname)
			{
				return false;
			}
			std::array<char, 256> Room{}; // a name in memory is shorter
			const std::string_view Name = NameInMemory(Info.dli_fname, Room);
			SetAside(GSetAside.Module, Name.substr(Name.rfind('/') + 1));
			Base = std::bit_cast<uintptr_t>(Info.dli_fbase); // bytes: an address as a number
#endif
			return true;
		}

		// A module's file name inside a JSON string: a name that is not UTF-8 is replaced by one plain ASCII stand-in, not
		// escaped byte by byte, because those bytes are not text in a known encoding and \u00XX would invent characters.
		// The stand-in keeps the report valid and readable. Nothing here asks for memory or takes a lock, so a broken
		// process may still call it.
		void AppendModuleName(FAppend& Out, const char* Name)
		{
			// A name longer than a word may be is cut, at the start of a letter: cut inside one, it would not be UTF-8.
			const std::string_view Cut = Core::CutAtLetter(std::string_view(Name), MostWordBytes);
			if (Core::IsUtf8(Cut))
			{
				Out.Escaped(Cut, false);
			}
			else
			{
				Out.Raw("(a name that is not UTF-8)");
			}
		}

		// One frame as the crash report file has it: the module's file name and the offset of the instruction in it.
		void AppendFrame(FAppend& Out, bool& bFirst, const char* Name, uintptr_t Offset)
		{
			Out.Raw(bFirst ? R"({"module":")" : R"(,{"module":")");
			bFirst = false;
			AppendModuleName(Out, Name);
			Out.Raw(R"(","offset":)");
			Out.Number(Offset);
			Out.Raw(R"(,"function":""})");
		}

		// The frames as the crash report file has them: only the file name of a module, never its folder. With `OnlyModule`
		// not null, one frame in that module stands in for the stack, so a test can build a report with any name.
		void AppendFrames(FAppend& Out, TListView<void* const> Frames, const char* OnlyModule = nullptr)
		{
			Out.Raw(",\"frames\":[");
			bool bFirst = true;
			if (OnlyModule != nullptr)
			{
				AppendFrame(Out, bFirst, OnlyModule, 1);
			}
			else
			{
				for (const void* const Frame : Frames)
				{
					uintptr_t Base = 0;
					if (!ModuleOf(Frame, Base))
					{
						continue;
					}
					AppendFrame(Out, bFirst, GSetAside.Module.data(), std::bit_cast<uintptr_t>(Frame) - Base); // bytes: an address as a number
				}
			}
			Out.Raw("]}");
		}

		// One crash as text, into `Text`: its length, or 0 when it does not fit.
		size_t CrashText(TListView<char> Text, const char* Id, const char* Type, const char* Message, TListView<void* const> Frames, const char* OnlyModule = nullptr)
		{
			FAppend Out(Text);
			Out.Raw(R"({"id":")");
			Out.Raw(Id);
			Out.Raw(R"(","when":)");
			Out.Number(NumberCutTo<uint64_t>(std::time(nullptr)));
			Out.Raw(R"(,"type":")");
			Out.Escaped(Type, true);
			Out.Raw(R"(","message":")");
			Out.Escaped(Message, true);
			Out.Raw(R"(","release":")");
			Out.Escaped(GSetAside.Release.data(), true);
			Out.Raw(R"(","system":")");
			Out.Raw(SystemName);
			Out.Raw("\"");
			AppendFrames(Out, Frames, OnlyModule);
			return Out.Fits() ? Out.Length() : 0;
		}

		// Without a lock and without asking for memory. A file that takes nothing has nobody to be told of.
		void WriteAtOnce(FFileHandle File, std::string_view Text) noexcept
		{
#ifdef _WIN32
			DWORD Written = 0;
			WriteFile(File, Text.data(), NumberCutTo<DWORD>(Text.size()), &Written, nullptr);
			FlushFileBuffers(File);
#else
			[[maybe_unused]] const ssize_t Written = write(File, Text.data(), Text.size());
			fsync(File);
#endif
		}

		// Writes this process's crash once, from whichever handler comes first; `First` is the innermost frame where it
		// is known (the address of a fault), or none.
		void WriteCrash(const char* Type, const char* Message, void* First) noexcept
		{
			const FFileHandle File = GFile.load();
			if (File == NoFile || GWritten.exchange(true))
			{
				return;
			}
			size_t Count = CaptureFrames(GSetAside.Frames);
			if (First != nullptr)
			{
				std::ranges::copy_backward(GSetAside.Frames.begin(), std::prev(GSetAside.Frames.end()), GSetAside.Frames.end());
				GSetAside.Frames.front() = First;
				Count = std::min(Count + 1, GSetAside.Frames.size());
			}
			size_t Length = 0;
			try
			{
				Length = CrashText(GSetAside.Text, GSetAside.Id.data(), Type, Message, Detail::ListOf<void* const>(GSetAside.Frames.data(), Count));
			}
			catch (...) // untested (never so): with no line in the log, which asks for memory: an empty file says that the process ended without a word
			{
				Length = 0;
			}
			WriteAtOnce(File, std::string_view(GSetAside.Text.data(), Length));
			if (GIntoLog)
			{
				WriteAtOnce(File, "\n");
			}
		}

		// An exception nobody caught, or another call of std::terminate: the heap still works here, so its words are read.
		[[noreturn]] void OnTerminate() noexcept
		{
			const char* Type = "std::terminate";
			if (const std::exception_ptr Caught = std::current_exception())
			{
				try
				{
					std::rethrow_exception(Caught);
				}
				catch (const std::exception& Error)
				{
					Type = Core::KindOf(Error);
					Core::WithoutThrowing("reading the words of an exception", [&Error]
					{ SetAside(GSetAside.Message, Error.what()); });
				}
				catch (...)
				{
					Type = "an exception of no known kind";
				}
			}
			WriteCrash(Type, GSetAside.Message.data(), nullptr);
			if (GEarlierTerminate != nullptr)
			{
				GEarlierTerminate();
			}
			std::abort(); // ends: an exception nobody caught has broken the program, and what is asked at such an end may not come back
		}

		const char* SignalName(int Signal) noexcept
		{
			switch (Signal)
			{
				case SIGSEGV:
					return "SIGSEGV";
				case SIGFPE:
					return "SIGFPE";
				case SIGILL:
					return "SIGILL";
				case SIGABRT:
					return "SIGABRT";
				default:
					return "a signal";
			}
		}

#ifdef _WIN32
		void OnSignal(int Signal) noexcept
		{
			WriteCrash(SignalName(Signal), "", nullptr);
		}

		const char* FaultName(DWORD Code) noexcept
		{
			switch (Code)
			{
				case EXCEPTION_ACCESS_VIOLATION:
					return "EXCEPTION_ACCESS_VIOLATION";
				case EXCEPTION_STACK_OVERFLOW:
					return "EXCEPTION_STACK_OVERFLOW";
				case EXCEPTION_INT_DIVIDE_BY_ZERO:
					return "EXCEPTION_INT_DIVIDE_BY_ZERO";
				case EXCEPTION_ILLEGAL_INSTRUCTION:
					return "EXCEPTION_ILLEGAL_INSTRUCTION";
				case 0xE06D7363: // how MSVC throws: one nobody caught reaches here before std::terminate, without its words
					return "a C++ exception nobody caught";
				default:
					return "a fault";
			}
		}

		LONG WINAPI OnFault(EXCEPTION_POINTERS* Fault) noexcept
		{
			WriteCrash(FaultName(Fault->ExceptionRecord->ExceptionCode), "", Fault->ExceptionRecord->ExceptionAddress);
			return EXCEPTION_CONTINUE_SEARCH; // the system ends the process as it would have
		}

		// Whether each of them is caught from now on.
		bool CatchFaults() noexcept
		{
			SetUnhandledExceptionFilter(OnFault);
			return std::signal(SIGABRT, OnSignal) != SIG_ERR;
		}
#else
		void OnSignal(int Signal) noexcept
		{
			WriteCrash(SignalName(Signal), "", nullptr);
		}

		// Whether each of them is caught from now on.
		bool CatchFaults() noexcept
		{
			bool bAll = true;
			for (const int Signal : {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT})
			{
				bAll = std::signal(Signal, OnSignal) != SIG_ERR && bAll;
				struct sigaction Action{}; // how it is called is changed on what stands there now: by its name in the structure, a macro that names itself, clang would not take it
				sigaction(Signal, nullptr, &Action);
				Action.sa_flags = static_cast<int>(SA_ONSTACK | SA_RESETHAND); // once written, it ends as it would have
				sigaction(Signal, &Action, nullptr);
			}
			return bAll;
		}
#endif

		// Where the files of crashes are, below the folder of the files.
		std::filesystem::path CrashesIn(const std::filesystem::path& Folder)
		{
			return Core::OfAnyLength(Folder) / "crashes";
		}

		// Makes the file of this process in `Crashes`. Its name is by chance: servers in containers share a folder and have the same process
		// number. It is held from the moment it has that name: another server that starts just then would take one that is not held for that
		// of an ended process.
		FFileHandle MakeOwnFile(const std::filesystem::path& Crashes)
		{
			const std::string Name = "crash-" + Core::Crypto::Hex(Core::Crypto::RandomBytes(16));
			PathOfReport() = Crashes / (Name + ".json");
#ifdef _WIN32
			// shared for reading alone: whoever opens it to take it finds it held while this process runs
			return CreateFileW(PathOfReport().c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
#else
			const std::filesystem::path Unheld = Crashes / (Name + ".new"); // no name that TakeEndedCrashes looks for
			const int File = Core::OpenNumbered(Unheld.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC);
			if (File != -1 && (flock(File, LOCK_EX | LOCK_NB) != 0 || std::rename(Unheld.c_str(), PathOfReport().c_str()) != 0))
			{                           // untested: a disk that holds no file for one process
				close(File);            // untested: as above
				unlink(Unheld.c_str()); // untested: as above
				return NoFile;          // untested: as above
			}
			return File;
#endif
		}

		void CloseFile(FFileHandle File) noexcept
		{
#ifdef _WIN32
			CloseHandle(File);
#else
			close(File);
#endif
		}

		// What an ended process's file says; none while its process runs.
		std::optional<std::string> ReadEndedFile(const std::filesystem::path& Path)
		{
#ifdef _WIN32
			auto* const File = CreateFileW(Path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
			if (File == INVALID_HANDLE_VALUE)
			{
				return std::nullopt; // held by its process, which still runs
			}
			std::string Text(MostReadBytes, '\0');
			DWORD Read = 0;
			const BOOL bRead = ReadFile(File, Text.data(), NumberAs<DWORD>(Text.size()), &Read, nullptr);
			CloseHandle(File);
			Text.resize((bRead != 0) ? Read : 0);
#else
			const int File = Core::OpenNumbered(Path.c_str(), O_RDONLY | O_CLOEXEC);
			if (File == -1 || flock(File, LOCK_EX | LOCK_NB) != 0)
			{
				if (File != -1)
				{
					close(File);
				}
				return std::nullopt;
			}
			std::string Text(MostReadBytes, '\0');
			const ssize_t Read = read(File, Text.data(), Text.size());
			close(File);
			Text.resize(Read > 0 ? static_cast<size_t>(Read) : 0);
#endif
			return Text;
		}

		bool IsNamed(const std::filesystem::path& Path, std::string_view Start)
		{
			const std::string Name = Core::Utf8Of(Path.filename());
			return Name.starts_with(Start) && Name.ends_with(".json");
		}

		// Keeps a report to be sent (QueuedCrashes). Under its name only once it is whole: it may be read at that moment.
		void KeepReport(const std::filesystem::path& Crashes, const FCrashReport& Report)
		{
			const std::filesystem::path Unfinished = Crashes / ("new-" + Report.Id + ".json");
			std::ofstream(Unfinished, std::ios::binary) << ReportAsText(Report);
			std::filesystem::rename(Unfinished, Crashes / ("report-" + Report.Id + ".json"));
		}

		// What the server's threads met and went on after, as it was kept in this run of the server; GTroublesLock is over it.
		constinit std::mutex GTroublesLock;
		std::vector<std::string>& TroublesKept() noexcept
		{
			static Core::TKeptToTheEnd<std::vector<std::string>> const Kept; // words: a thread may meet a trouble while the program ends
			return *Kept;
		}

		// Keeps what a thread of the server met. One that ends the process is written as any crash is; after another the server
		// goes on, and what comes again and again is kept once.
		// review: a crash of another thread at the same moment writes into the same memory for a module's name (GSetAside.Module),
		// as a crash takes no lock: a frame of one of the two reports may then have the wrong name
		void KeepTrouble(const char* Kind, const char* Words, Core::EAfterTrouble After) noexcept
		{
			if (After == Core::EAfterTrouble::Ends)
			{
				WriteCrash(Kind, Words, nullptr);
				return;
			}
			if (GIntoLog)
			{
				return; // untested: the log has it already (TellAndKeep), and there is no folder to keep it in
			}
			Core::WithoutThrowing("keeping a crash report", [Kind, Words]
			{
				const std::scoped_lock<std::mutex> Guard(GTroublesLock);
				std::vector<std::string>& Kept = TroublesKept();
				if (Kept.size() >= MostTroublesKept || std::ranges::find(Kept, Words) != Kept.end())
				{
					return;
				}
				Kept.emplace_back(Words);
				const std::filesystem::path Crashes = PathOfReport().parent_path();
				KeepReport(Crashes, ReportFromText(CrashTextHere(Kind, Words)));
				QueuedCrashes(Crashes.parent_path()); // the oldest go
			});
		}

		// Of a process whose file nothing was written into.
		FCrashReport ReportOfSilentEnd(const std::filesystem::path& File)
		{
			FCrashReport Out;
			Out.Id = Core::Crypto::Hex(Core::Crypto::RandomBytes(16));
			Out.Type = EndedSilently;
			Out.System = SystemName; // no release: it may have been another one
			std::error_code Gone;
			Out.When = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::clock_cast<std::chrono::system_clock>(std::filesystem::last_write_time(File, Gone)).time_since_epoch()).count();
			return Out;
		}

		// From now on what ends the process is written into this file.
		void CatchInto(FFileHandle File, const std::string& Release)
		{
			static const Core::TKeptToTheEnd<Core::FRoomForCrash> Room; // of the thread that starts, the program's first: room on its stack or beside it, which the system takes back
			const std::string Id = Core::Crypto::Hex(Core::Crypto::RandomBytes(16));
			SetAside(GSetAside.Id, Id);
			SetAside(GSetAside.Release, Release);
			CaptureFrames(GSetAside.Frames); // the unwinder is loaded now, not while the process breaks
			GWritten = false;
			GFile = File;
			GEarlierTerminate = std::set_terminate(OnTerminate);
			if (!CatchFaults())
			{ // untested: no system refuses the signals of a crash
				std::cerr << "warning: a crash of this server cannot be caught whole: no report may be left of it\n";
			}
			{
				const std::scoped_lock<std::mutex> Guard(GTroublesLock);
				TroublesKept().clear();
			}
			Core::KeepTroublesWith(KeepTrouble);
		}
	} // namespace

	void CatchCrashesIntoLog(const std::string& Release)
	{
#ifdef _WIN32
		auto* const Log = GetStdHandle(STD_ERROR_HANDLE);
		const bool bThere = Log != nullptr && Log != NoFile; // untested: a program without a console has none
#else
		constexpr int Log = STDERR_FILENO;
		constexpr bool bThere = true;
#endif
		if (GFile.load() == NoFile && bThere)
		{
			GIntoLog = true;
			CatchInto(Log, Release);
		}
	}

	void CatchCrashesInto(const std::filesystem::path& Folder, const std::string& Release)
	{
		if (GFile.load() != NoFile)
		{
			return;
		}
		Core::MakePrivateFolder(Core::OfAnyLength(Folder)); // it may be the first thing a new server makes
		Core::MakePrivateFolder(CrashesIn(Folder));
		const FFileHandle File = MakeOwnFile(CrashesIn(Folder));
		if (File == NoFile)
		{
			throw FError("the crash file " + Core::Utf8Of(PathOfReport()) + " cannot be made");
		}
		GIntoLog = false;
		CatchInto(File, Release);
	}

	void StopCatchingCrashes() noexcept
	{
		Core::KeepTroublesWith(nullptr);
		const FFileHandle File = GFile.exchange(NoFile);
		if (File == NoFile || GIntoLog)
		{
			return;
		}
		WriteAtOnce(File, CleanEnd); // whoever looks before it is gone finds no crash
		CloseFile(File);
		std::error_code Ignored;
		std::filesystem::remove(PathOfReport(), Ignored);
	}

	std::vector<FCrashReport> TakeEndedCrashes(const std::filesystem::path& Folder)
	{
		std::vector<FCrashReport> Out;
		std::error_code Missing;
		for (const std::filesystem::directory_entry& Entry : std::filesystem::directory_iterator(CrashesIn(Folder), Missing))
		{
			if (!IsNamed(Entry.path(), "crash-"))
			{
				continue;
			}
			const std::optional<std::string> Text = ReadEndedFile(Entry.path());
			if (!Text)
			{
				continue;
			}
			try
			{
				if (*Text != CleanEnd)
				{
					FCrashReport Report = Text->empty() ? ReportOfSilentEnd(Entry.path()) : ReportFromText(*Text);
					KeepReport(CrashesIn(Folder), Report);
					Out.push_back(std::move(Report));
				}
			}
			catch (const FError&) // damaged: what a process wrote while it broke, or somebody else's
			{
				Core::TellInLog("reading the report of a crash");
			}
			std::error_code Ignored;
			std::filesystem::remove(Entry.path(), Ignored);
		}
		QueuedCrashes(Folder);
		return Out;
	}

	std::vector<std::filesystem::path> QueuedCrashes(const std::filesystem::path& Folder)
	{
		std::vector<std::pair<std::filesystem::file_time_type, std::filesystem::path>> Found;
		std::error_code Missing;
		for (const std::filesystem::directory_entry& Entry : std::filesystem::directory_iterator(CrashesIn(Folder), Missing))
		{
			if (IsNamed(Entry.path(), "report-"))
			{
				Found.emplace_back(Entry.last_write_time(Missing), Entry.path()); // one sent and removed at this moment is no trouble
			}
		}
		std::ranges::stable_sort(Found);
		std::vector<std::filesystem::path> Out;
		size_t Left = Found.size(); // this one and those after it
		for (const auto& Each : Found)
		{
			std::error_code Ignored;
			if (Left > MostKept)
			{
				std::filesystem::remove(Each.second, Ignored);
			}
			else
			{
				Out.push_back(Each.second);
			}
			--Left;
		}
		return Out;
	}

	std::string CrashTextHere(const char* Type, const char* Message)
	{
		std::vector<void*> Frames(MostFramesCaught);
		const size_t Count = CaptureFrames(Frames);
		std::string Text(TextRoom, '\0');
		const std::string Id = Core::Crypto::Hex(Core::Crypto::RandomBytes(16));
		Text.resize(CrashText(Text, Id.c_str(), Type, Message, Detail::ListOf<void* const>(Frames.data(), Count)));
		return Text;
	}

	std::string CrashTextWithModule(const std::string& Module)
	{
		std::string Text(TextRoom, '\0');
		const std::string Id = Core::Crypto::Hex(Core::Crypto::RandomBytes(16));
		Text.resize(CrashText(Text, Id.c_str(), "test", "", {}, Module.c_str()));
		return Text;
	}

	std::string ModuleNameAt(const void* Address)
	{
		uintptr_t Base = 0;
		return ModuleOf(Address, Base) ? GSetAside.Module.data() : "";
	}
} // namespace Strata::Crashes
