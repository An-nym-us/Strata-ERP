// Programs started by this one (ChildProcess.h), as Windows does it and as Linux does.
#include "basics/ChildProcess.h"
#include "Strata/Sdk.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "basics/WithoutThrowing.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <iterator>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#	include "basics/WindowsNames.h"
#	include <corecrt_wstring.h>
#	include <cwchar>
#	include <shellapi.h>
#else
#	include <cerrno>
#	include <csignal>
#	include <fcntl.h>
#	include <spawn.h>
#	include <sys/wait.h>
#	include <unistd.h>
extern char** environ;
#endif

namespace Strata::Core
{

	namespace
	{

#ifdef _WIN32
		using FRawHandle = HANDLE;
		void CloseRaw(FRawHandle Open) noexcept
		{
			CloseHandle(Open);
		}
#else
		using FRawHandle = int;
		void CloseRaw(FRawHandle Open) noexcept
		{
			close(Open);
		}
#endif

		// Something of the system's that is closed when this goes.
		class FHandle
		{
		public:
			FHandle() = default;
			explicit FHandle(FRawHandle InRaw) noexcept
				: Raw(InRaw), bOpen(true)
			{
			}
			FHandle(FHandle&& Other) noexcept
				: Raw(Other.Raw), bOpen(std::exchange(Other.bOpen, false))
			{
			}
			FHandle& operator=(FHandle&& Other) noexcept
			{
				if (this != &Other) // untested (always so): nothing here moves one into itself
				{
					Close();
					Raw = Other.Raw;
					bOpen = std::exchange(Other.bOpen, false);
				}
				return *this;
			}
			~FHandle()
			{
				Close(); // untested (always so): a handle kept open is only lost
			}
			FHandle(const FHandle&) = delete;
			FHandle& operator=(const FHandle&) = delete;

			void Close() noexcept
			{
				if (std::exchange(bOpen, false))
				{
					CloseRaw(Raw);
				}
			}
			[[nodiscard]] bool IsOpen() const noexcept
			{
				return bOpen;
			}
			[[nodiscard]] FRawHandle Get() const noexcept
			{
				return Raw;
			}

		private:
			FRawHandle Raw = {};
			bool bOpen = false;
		};

		struct FPipe
		{
			FHandle Reads, Writes;

			FPipe(FHandle&& InReads, FHandle&& InWrites) noexcept
				: Reads(std::move(InReads)), Writes(std::move(InWrites))
			{
			}
			FPipe(const FPipe&) = delete;
			FPipe& operator=(const FPipe&) = delete;
			FPipe(FPipe&&) = delete;
			FPipe& operator=(FPipe&&) = delete;
			~FPipe() = default;
		};

#ifdef _WIN32
		FPipe MakePipe()
		{
			SECURITY_ATTRIBUTES Inherited{.nLength = sizeof(SECURITY_ATTRIBUTES), .lpSecurityDescriptor = nullptr, .bInheritHandle = TRUE};
			HANDLE Reads = nullptr;
			HANDLE Writes = nullptr;
			if (CreatePipe(&Reads, &Writes, &Inherited, 0) == 0)
			{
				throw FError("no pipe could be made to a program"); // untested: only a system at its end comes here
			}
			FHandle Reading(Reads);
			FHandle Writing(Writes);
			return {std::move(Reading), std::move(Writing)};
		}
		size_t ReadSome(FRawHandle From, std::array<char, 4096>& Into) noexcept
		{
			DWORD Got = 0;
			return (ReadFile(From, Into.data(), NumberCutTo<DWORD>(Into.size()), &Got, nullptr) != 0) ? Got : 0;
		}
		// Writes it all, as far as anybody still reads.
		void WriteAll(FRawHandle To, std::string_view Text) noexcept
		{
			constexpr size_t MostAtOnce = size_t{1} << 30U; // Windows takes a number of 32 bits
			DWORD Done = 0;
			while (!Text.empty() && (WriteFile(To, Text.data(), NumberCutTo<DWORD>(std::min(Text.size(), MostAtOnce)), &Done, nullptr) != 0))
			{
				Text.remove_prefix(Done);
			}
		}

		// One word of a command line so that the program gets it back as it was (the rules of CommandLineToArgvW).
		std::wstring QuotedWord(const std::wstring& Word)
		{
			std::wstring Out = L"\"";
			size_t Slashes = 0;
			for (const wchar_t Letter : Word)
			{
				if (Letter == L'"')
				{
					Out.append(Slashes + 1, L'\\'); // each backslash before a quote is written twice, and one more keeps the quote
				}
				Slashes = Letter == L'\\' ? Slashes + 1 : 0;
				Out += Letter;
			}
			Out.append(Slashes, L'\\');
			return Out + L"\"";
		}

		// The folders of the system's own programs, as PATH names them.
		std::string SystemPath()
		{
			std::wstring Folder(MAX_PATH, L'\0');
			Folder.resize(GetSystemDirectoryW(Folder.data(), NumberAs<UINT>(Folder.size())));
			return Utf8Of(Folder);
		}

		// This program's environment, or of it what a bare start keeps, with those in place of its own, as CreateProcess takes it:
		// each ends with a zero, all with another.
		std::wstring EnvironmentWith(const FEnvironment& Given, ESurroundings Surroundings)
		{
			std::wstring Out;
			const std::unique_ptr<wchar_t, decltype(&FreeEnvironmentStringsW)> Own(GetEnvironmentStringsW(), &FreeEnvironmentStringsW);
			if (!Own)
			{
				throw std::bad_alloc(); // untested: Windows had no memory for a copy
			}
			std::ptrdiff_t Read = 0;
			for (std::wstring_view Entry = Own.get(); !Entry.empty(); Entry = std::next(Own.get(), Read))
			{
				Read += std::ssize(Entry) + 1;
				const bool bReplaced = std::ranges::any_of(Given, [&](const auto& New)
				{
					const std::wstring Name = WideTextOf(New.first) + L"=";
					return _wcsicmp(std::wstring(Entry.substr(0, Name.size())).c_str(), Name.c_str()) == 0;
				});
				const bool bLeftOut = Surroundings == ESurroundings::Bare && !IsKeptBare(Utf8Of(std::wstring(Entry.substr(0, Entry.find(L'=', 1))))); // from 1: Windows keeps some of its own that begin with =
				if (!bReplaced && !bLeftOut)
				{
					Out.append(Entry).push_back(L'\0');
				}
			}
			for (const auto& [Name, Value] : Given)
			{
				std::string Entry = Name;
				Entry.append("=").append(Value);
				Out.append(WideTextOf(Entry)).push_back(L'\0');
			}
			Out.push_back(L'\0'); // untested (always so): the block's end, without which Windows reads on into what follows
			return Out;
		}
#else
		// The folders of the system's own programs, as PATH names them.
		std::string SystemPath()
		{
			return "/usr/bin:/bin";
		}

		FPipe MakePipe()
		{
			std::array<int, 2> Ends{};
			if (pipe2(Ends.data(), O_CLOEXEC) != 0)
			{
				throw FError("no pipe could be made to a program"); // untested: only a system at its end comes here
			}
			FHandle Reading(Ends.front());
			FHandle Writing(Ends.back());
			return {std::move(Reading), std::move(Writing)};
		}
		size_t ReadSome(FRawHandle From, std::array<char, 4096>& Into) noexcept
		{
			ssize_t Got = -1;
			do
			{
				Got = read(From, Into.data(), Into.size());
			} while (Got < 0 && errno == EINTR); // untested (never so): a signal in the middle of it
			return Got > 0 ? NumberCutTo<size_t>(Got) : 0;
		}
		// Writes it all, as far as anybody still reads.
		void WriteAll(FRawHandle To, std::string_view Text) noexcept
		{
			while (!Text.empty())
			{
				const ssize_t Done = write(To, Text.data(), Text.size());
				if (Done < 0)
				{
					return;
				}
				Text.remove_prefix(NumberCutTo<size_t>(Done));
			}
		}
#endif

	} // namespace

	struct FChildProcess::FImpl
	{
		FImpl() = default;
		FImpl(const FImpl&) = delete;
		FImpl& operator=(const FImpl&) = delete;
		FImpl(FImpl&&) = delete;
		FImpl& operator=(FImpl&&) = delete;
		~FImpl() = default;

		std::mutex Mutex{}; // of `ToIt`
		FHandle ToIt{};
		FHandle FromIt{};
		std::thread Reader{};
#ifdef _WIN32
		FHandle Process;
		FHandle Job; // ends whatever is in it when this program is gone, however it went
#else
		pid_t Process = 0;
		mutable std::mutex Waiting{};
		mutable bool bEnded = false;
		mutable int Status = 0;
#endif

		[[nodiscard]] bool IsRunning() const noexcept
		{
#ifdef _WIN32
			return WaitForSingleObject(Process.Get(), 0) == WAIT_TIMEOUT;
#else
			const std::lock_guard<std::mutex> Lock(Waiting);
			bEnded = bEnded || waitpid(Process, &Status, WNOHANG) != 0;
			return !bEnded;
#endif
		}
		// Asked once it runs no more.
		[[nodiscard]] int Code() const noexcept
		{
#ifdef _WIN32
			DWORD Out = 1;
			GetExitCodeProcess(Process.Get(), &Out);
			return NumberCutTo<int>(Out);
#else
			const std::lock_guard<std::mutex> Lock(Waiting);
			return WIFEXITED(Status) ? WEXITSTATUS(Status) : 1; // one that was ended by a signal did not go well
#endif
		}
		void End() const noexcept
		{
#ifdef _WIN32
			TerminateProcess(Process.Get(), 1);
			WaitForSingleObject(Process.Get(), INFINITE);
#else
			const std::lock_guard<std::mutex> Lock(Waiting);
			if (!bEnded)
			{
				kill(Process, SIGKILL);
				waitpid(Process, &Status, 0);
				bEnded = true;
			}
#endif
		}
		void Start(const std::filesystem::path& Program, const std::vector<std::string>& Words, const FEnvironment& Environment, ESurroundings Surroundings, const FHandle& Reads, const FHandle& Writes);
		void TellLines(const std::function<void(const std::string&)>& OnLine) const;
	};

#ifdef _WIN32
	void FChildProcess::FImpl::Start(const std::filesystem::path& Program, const std::vector<std::string>& Words, const FEnvironment& Environment, ESurroundings Surroundings, const FHandle& Reads, const FHandle& Writes)
	{
		std::wstring Line = QuotedWord(Program.wstring());
		for (const std::string& Word : Words)
		{
			Line += L" " + QuotedWord(WideTextOf(Word));
		}
		std::wstring Around = EnvironmentWith(Environment, Surroundings);
		// It gets the three it talks through and nothing else that happens to be open here.
		std::array<HANDLE, 2> Given{{Reads.Get(), Writes.Get()}};
		SIZE_T Size = 0;
		InitializeProcThreadAttributeList(nullptr, 1, 0, &Size);
		std::vector<std::byte> Room(Size);
		STARTUPINFOEXW How{};
		How.StartupInfo.cb = sizeof(How);
		How.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
		How.StartupInfo.hStdInput = Reads.Get();
		How.StartupInfo.hStdOutput = Writes.Get();
		How.StartupInfo.hStdError = Writes.Get();
		void* const Start = Room.data(); // Windows alone knows what is in it
		How.lpAttributeList = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(Start);
		if ((How.lpAttributeList == nullptr) || (InitializeProcThreadAttributeList(How.lpAttributeList, 1, 0, &Size) == 0))
		{ // untested (always so): Windows told no size for a list of one, or would not make it there
			throw FError("a program could not be started: " + Utf8Of(Program));
		}
		PROCESS_INFORMATION Made{};
		// bytes: a list of handles, which Windows reads one by one
		const bool bStarted = (UpdateProcThreadAttribute(How.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &Given, sizeof(Given), nullptr, nullptr) != 0) &&
		                      (CreateProcessW(Program.c_str(), Line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_NEW_PROCESS_GROUP | EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT, Around.data(), nullptr, &How.StartupInfo, &Made) != 0);
		DeleteProcThreadAttributeList(How.lpAttributeList); // untested (always so): frees memory only
		if (!bStarted)
		{
			throw FError("a program could not be started: " + Utf8Of(Program));
		}
		Process = FHandle(Made.hProcess);
		const FHandle Thread(Made.hThread);
		// untested: it ends with this program when this one is killed, which a test would have to do to itself
		Job = FHandle(CreateJobObjectW(nullptr, nullptr));
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits{};
		Limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
		SetInformationJobObject(Job.Get(), JobObjectExtendedLimitInformation, &Limits, sizeof(Limits)); // bytes: Windows reads its own structure by its members
		AssignProcessToJobObject(Job.Get(), Process.Get());
		ResumeThread(Thread.Get());
	}
#else
	void FChildProcess::FImpl::Start(const std::filesystem::path& Program, const std::vector<std::string>& Words, const FEnvironment& Environment, ESurroundings Surroundings, const FHandle& Reads, const FHandle& Writes)
	{
		KeepRunningWhenReadersLeave(); // a program that is gone is no reason to end
		std::vector<std::string> Held{Program.string()};
		Held.insert(Held.end(), Words.begin(), Words.end());
		std::vector<char*> Given;
		for (std::string& Word : Held)
		{
			Given.push_back(Word.data());
		}
		Given.push_back(nullptr);
		std::vector<std::string> Entries;
		for (char** One = environ; *One; One = std::next(One))
		{
			const std::string Entry = *One;
			const std::string Name = Entry.substr(0, Entry.find('='));
			if (!Environment.contains(Name) && (Surroundings == ESurroundings::Own || IsKeptBare(Name)))
			{
				Entries.push_back(Entry);
			}
		}
		for (const auto& [Name, Value] : Environment)
		{
			Entries.push_back(Name + "=" + Value);
		}
		std::vector<char*> Around;
		for (std::string& Entry : Entries)
		{
			Around.push_back(Entry.data());
		}
		Around.push_back(nullptr);
		posix_spawn_file_actions_t Actions;
		posix_spawn_file_actions_init(&Actions);
		posix_spawn_file_actions_adddup2(&Actions, Reads.Get(), 0);
		posix_spawn_file_actions_adddup2(&Actions, Writes.Get(), 1);
		posix_spawn_file_actions_adddup2(&Actions, Writes.Get(), 2);
		// It gets the three it talks through and nothing else that happens to be open here: a connection, another database's file (468).
		posix_spawn_file_actions_addclosefrom_np(&Actions, 3);
		posix_spawnattr_t How;
		posix_spawnattr_init(&How);
		posix_spawnattr_setpgroup(&How, 0); // Ctrl+C is for this program, which then tells the others
		posix_spawnattr_setflags(&How, POSIX_SPAWN_SETPGROUP);
		const int Wrong = posix_spawn(&Process, Program.c_str(), &Actions, &How, Given.data(), Around.data());
		posix_spawnattr_destroy(&How);
		posix_spawn_file_actions_destroy(&Actions);
		if (Wrong)
		{
			bEnded = true;
			throw FError("a program could not be started: " + Utf8Of(Program));
		}
	}
#endif

	// What a program says in one line is held up to this many bytes; the rest of the line is not kept (S49).
	constexpr size_t MostLineBytes = size_t{64} * 1024;

	namespace
	{
		// A line as it is told: one that was cut ends where a letter begins, so that it stays UTF-8 if it was.
		std::string AsTold(std::string Line)
		{
			for (int Bytes = 0; Line.size() == MostLineBytes && Bytes < 3 && !Core::IsUtf8(Line); ++Bytes)
			{
				Line.pop_back();
			}
			return Line;
		}
	} // namespace

	void FChildProcess::FImpl::TellLines(const std::function<void(const std::string&)>& OnLine) const
	{
		std::array<char, 4096> Piece{};
		std::string Line;
		// One line that nobody could be told ends no reading: a program whose words nobody takes stands still once the pipe is full.
		const auto Tell = [&OnLine](std::string Said) noexcept
		{
			WithoutThrowing("telling what another program says", [&]
			{ OnLine(AsTold(std::move(Said))); });
		};
		while (const size_t Size = ReadSome(FromIt.Get(), Piece))
		{
			for (const char Letter : std::string_view(Piece.data(), Size))
			{
				if (Letter == '\n')
				{
					Tell(std::exchange(Line, {}));
				}
				else if (Letter != '\r' && Line.size() < MostLineBytes)
				{
					Line += Letter;
				}
			}
		}
		if (!Line.empty())
		{
			Tell(std::move(Line));
		}
	}

	// review: whether what is kept for PostgreSQL's programs can hold a secret or change what they do, or where a backup goes
	bool IsKeptBare(std::string Name)
	{
#ifdef _WIN32
		static constexpr std::array<std::string_view, 7> OfSystem{{"systemroot", "systemdrive", "windir", "temp", "tmp", "appdata", "userprofile"}};
		constexpr std::string_view Libpq = "pg";
		constexpr std::string_view Password = "pgpassword";
		Name = Lower(Name); // Windows takes a name in small or capital letters
#else
		static constexpr std::array<std::string_view, 6> OfSystem{{"HOME", "LANG", "LC_ALL", "LC_CTYPE", "LC_MESSAGES", "TZ"}};
		constexpr std::string_view Libpq = "PG", Password = "PGPASSWORD";
#endif
		return std::ranges::find(OfSystem, Name) != OfSystem.end() || (Name.starts_with(Libpq) && Name != Password);
	}

	FChildProcess::FChildProcess(const std::filesystem::path& Program, const std::vector<std::string>& Words, std::function<void(const std::string&)> OnLine, const FEnvironment& Environment, ESurroundings Surroundings)
		: Impl(std::make_unique<FImpl>())
	{
		FPipe In = MakePipe();
		FPipe Out = MakePipe();
		FEnvironment Given = Environment;
		if (Surroundings == ESurroundings::Bare)
		{
			Given.try_emplace("PATH", SystemPath());
		}
		Impl->Start(Program, Words, Given, Surroundings, In.Reads, Out.Writes);
		Impl->ToIt = std::move(In.Writes);
		Impl->FromIt = std::move(Out.Reads);
		Out.Writes.Close(); // only the program holds it now: when that is gone, the reading ends; untested (always so): Stop() ends it too
		Impl->Reader = std::thread(ForThread("reading what another program says", [this, Tell = std::move(OnLine)]
		{ Impl->TellLines(Tell); }));
	}

	FChildProcess::~FChildProcess()
	{
		WithoutThrowing("stopping another program", [this]
		{ Stop(10); });
		// review: Stop ends the program but not what it started, which may hold the output open: whether this can wait for ever
		WithoutThrowing("reading the last another program said", [this]
		{ Impl->Reader.join(); });
	}

	void FChildProcess::WriteLine(const std::string& Text)
	{
		const std::scoped_lock<std::mutex> Lock(Impl->Mutex);
		if (Impl->ToIt.IsOpen()) // untested (always so): writing to one that is closed fails quietly as well
		{
			WriteAll(Impl->ToIt.Get(), Text + "\n");
		}
	}

	bool FChildProcess::IsRunning() const noexcept
	{
		return Impl->IsRunning();
	}

	std::optional<int> FChildProcess::EndedWith() const noexcept
	{
		return Impl->IsRunning() ? std::nullopt : std::optional(Impl->Code());
	}

	void FChildProcess::Stop(int Seconds)
	{
		{
			const std::scoped_lock<std::mutex> Lock(Impl->Mutex);
			Impl->ToIt.Close();
		}
		const auto Until = std::chrono::steady_clock::now() + std::chrono::seconds(Seconds);
		while (Impl->IsRunning() && std::chrono::steady_clock::now() < Until)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(10)); // untested (always so): only spares the processor
		}
		if (Impl->IsRunning()) // untested (always so): ending one that ended does nothing
		{
			Impl->End();
		}
	}

	FProgramResult RunToEnd(const std::filesystem::path& Program, const std::vector<std::string>& Words, const FEnvironment& Environment, const std::string& Given, const std::function<bool()>& MayGoOn, ESurroundings Surroundings)
	{
		constexpr size_t MostLines = 100;
		FProgramResult Result;
		{ // its last lines have all been read once it is gone
			FChildProcess Child(Program, Words, [&Result](const std::string& Line)
			{
				Result.Lines.push_back(Line);
				if (Result.Lines.size() > MostLines)
				{
					Result.Lines.erase(Result.Lines.begin());
				}
			}, Environment, Surroundings);
			Child.WriteLine(Given);
			std::optional<int> Code = Child.EndedWith();
			while (!Code)
			{
				if (!MayGoOn())
				{
					throw FError("it was stopped before it was done");
				}
				std::this_thread::sleep_for(std::chrono::milliseconds(20)); // untested (always so): only spares the processor
				Code = Child.EndedWith();
			}
			Result.Code = *Code;
		}
		return Result;
	}

	std::filesystem::path ProgramIn(const std::string& Name, const std::string& Folder)
	{
		if (!PathFrom(Folder).is_absolute())
		{
			throw FError("there are no backups on this server yet: they need PostgreSQL's " + Name + ", which is started from one folder only. Whoever runs the server has to name it as a whole path with pg_path in strata.conf");
		}
		const std::filesystem::path Path = PathFrom(Folder) / PathFrom(Name + Utf8Of(OwnProgram().extension()));
		if (std::error_code Ignored; !std::filesystem::is_regular_file(Path, Ignored))
		{
			throw FError(Name + " is not in " + Folder + ", which pg_path names");
		}
		return Path;
	}

	FProgramResult RunPostgresProgram(const std::string& Name, const std::string& Folder, const std::vector<std::string>& Words, const FEnvironment& Environment, const std::function<bool()>& MayGoOn)
	{
		return RunToEnd(ProgramIn(Name, Folder), Words, Environment, "", MayGoOn, ESurroundings::Bare);
	}

	void KeepRunningWhenReadersLeave() noexcept
	{
#ifndef _WIN32
		// untested (always so): Linux alone has the signal; there the mailbox and certificate tests die of it without this line
		signal(SIGPIPE, SIG_IGN);
#endif
	}

	std::vector<std::string> WordsOfThisProgram([[maybe_unused]] int Count, [[maybe_unused]] const char* const* Words)
	{
#ifdef _WIN32
		int Found = 0;
		const std::unique_ptr<LPWSTR, decltype(&LocalFree)> Wide(CommandLineToArgvW(GetCommandLineW(), &Found), &LocalFree);
		std::vector<std::string> Out;
		for (const wchar_t* const Word : Detail::ListOf(Wide.get(), Wide ? NumberAs<size_t>(Found) : 0))
		{
			Out.push_back(Utf8Of(Word));
		}
		return Out;
#else
		const TListView<const char* const> All = Detail::ListOf(Words, NumberAs<size_t>(Count));
		return {All.begin(), All.end()};
#endif
	}

	std::filesystem::path OwnProgram()
	{
#ifdef _WIN32
		std::wstring Path(32768, L'\0'); // as long as a path of Windows can be
		Path.resize(GetModuleFileNameW(nullptr, Path.data(), NumberAs<DWORD>(Path.size())));
		return Path;
#else
		return std::filesystem::read_symlink("/proc/self/exe");
#endif
	}

} // namespace Strata::Core
