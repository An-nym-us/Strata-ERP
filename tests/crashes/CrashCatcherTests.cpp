// Catching crashes for real: this program is started again to fault, abort or let an exception go, and the report it left
// is read as the next start reads it; a report kept goes to a pretended Sentry without the words of its error.
#include "Harness.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "crashes/CrashReport.h"
#include "worlds/PretendMail.h"

#include <basics/ChildProcess.h>
#include <basics/OpenFile.h>
#include <basics/Secrets.h>
#include <basics/Text.h>
#include <basics/WithoutThrowing.h>
#include <crashes/CrashCatcher.h>
#include <server/CrashSending.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <ios>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#	include "basics/WindowsNames.h"
#	include <stdlib.h>
#else
#	include <csignal>
#	include <sys/mman.h>
#endif

using namespace Strata;

namespace
{
	// Memory that is there and may be neither read nor written: the first touch is a fault, as with any stray pointer.
	volatile int* PageNobodyMayTouch()
	{
#ifdef _WIN32
		void* const Page = VirtualAlloc(nullptr, sizeof(int), MEM_RESERVE | MEM_COMMIT, PAGE_NOACCESS);
		const bool bGiven = Page != nullptr;
#else
		void* const Page = mmap(nullptr, sizeof(int), PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
		const bool bGiven = Page != MAP_FAILED;
#endif
		if (!bGiven)
		{
			throw FError("the system gave no page to fault on");
		}
		return static_cast<volatile int*>(Page);
	}

	// Ends this process as the system does when its memory is broken, or as somebody from outside: no code of ours runs any more.
	[[noreturn]] void EndWithoutAWord() noexcept
	{
#ifdef _WIN32
		__fastfail(FAST_FAIL_FATAL_APP_EXIT);
#else
		static_cast<void>(std::raise(SIGKILL));
		std::abort(); // never reached: nobody outlives that signal
#endif
	}

	// Goes on until the stack is used up: `Left` never says that it is enough, which the compiler cannot know.
	int UseUpTheStack(const std::atomic<int>& Left)
	{
		volatile char const Room[1000] = {};
		return Left > 0 ? UseUpTheStack(Left) + Room[0] : 0;
	}

	[[noreturn]] void MeetTrouble(const char* Words)
	{
		throw FError(Words);
	}
} // namespace

int CrashOnPurpose(const std::string& Kind, const std::string& Folder)
{
#ifdef _WIN32
	_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
	Core::KeepNewFilesPrivate(); // as the server does; on Windows no window waits for somebody to close it
	if (Folder == "none")
	{
		Crashes::CatchCrashesIntoLog("test");
	}
	else
	{
		Crashes::CatchCrashesInto(Core::PathFrom(Folder), "test");
	}
	const std::atomic<int> Always = 1;
	if (Kind == "silent")
	{
		EndWithoutAWord();
	}
	else if (Kind == "overflow")
	{
		return UseUpTheStack(Always);
	}
	else if (Kind == "overflow of a thread")
	{
		std::thread(Core::ForThread("using up its stack", [&Always]
		{ static_cast<void>(UseUpTheStack(Always)); }))
			.join();
	}
	else if (Kind == "fault")
	{
		*PageNobodyMayTouch() = 1;
	}
	else if (Kind == "abort")
	{
		std::abort();
	}
	else if (Kind == "exception")
	{
		throw FError("no partner Ana Smith"); // on Windows only the thread that armed it tells an exception's words
	}
	else if (Kind == "vital") // a thread without which the server is of no use
	{
		std::thread(Core::ForVitalThread("answering", std::bind_front(MeetTrouble, "no partner Ana Smith")))
			.join();
	}
	Crashes::StopCatchingCrashes(); // "clean"
	return 0;
}

namespace
{
	std::filesystem::path FreshFolder(const std::string& Name)
	{
		const std::filesystem::path Folder = OwnTempPath(Name);
		std::filesystem::remove_all(Folder);
		std::filesystem::create_directories(Folder / "crashes");
		return Folder;
	}

	size_t FilesIn(const std::filesystem::path& Folder, const std::string& Start)
	{
		size_t Count = 0;
		for (const auto& Entry : std::filesystem::directory_iterator(Folder / "crashes"))
		{
			Count += Core::Utf8Of(Entry.path().filename()).starts_with(Start) ? size_t{1} : size_t{0};
		}
		return Count;
	}

	// Keeps a report to be sent, as a crash of an earlier start would have left it.
	std::filesystem::path KeepReport(const std::filesystem::path& Folder, const char* Message)
	{
		const Crashes::FCrashReport Report = Crashes::ReportFromText(Crashes::CrashTextHere("Strata::FError", Message));
		const std::filesystem::path Path = Folder / "crashes" / ("report-" + Report.Id + ".json");
		std::ofstream(Path, std::ios::binary) << Crashes::ReportAsText(Report);
		return Path;
	}

	std::string OwnModule()
	{
		return Core::Utf8Of(Core::OwnProgram().filename());
	}

	void CatchingTests()
	{
		Run("crashes: a fault, an abort and an exception nobody caught each leave a report the next start takes; a clean end leaves none", []
		{
			for (const std::string Kind : {"fault", "abort", "exception", "clean"})
			{
				if (Kind == "fault" && bAddressSanitized)
				{ // the address sanitizer takes a fault itself and ends the program with its own report; the other builds see it
					continue;
				}
				const std::filesystem::path Folder = FreshFolder("crashes-" + Kind);
				const Core::FProgramResult Ended = Core::RunToEnd(Core::OwnProgram(), {"--crash", Kind, Core::Utf8Of(Folder)}, {}, "", []() noexcept
				{ return true; });
				CHECK_EQ(Ended.Code != 0, Kind != "clean");
				const std::vector<Crashes::FCrashReport> Found = Crashes::TakeEndedCrashes(Folder);
				CHECK_EQ(FilesIn(Folder, "crash-"), size_t{0});
				if (Kind == "clean")
				{
					CHECK(Found.empty());
					continue;
				}
				CHECK_EQ(Found.size(), size_t{1});
				if (Found.empty())
				{
					continue;
				}
				const Crashes::FCrashReport& Report = Found.front();
#ifdef _WIN32
				// Windows tells an exception nobody caught as a fault of its own, before std::terminate, and without its words
				const std::string OfOthers = Kind == "exception" ? "a C++ exception nobody caught" : "EXCEPTION_ACCESS_VIOLATION";
				CHECK_EQ(Report.Message, std::string());
#else
				const std::string OfOthers = Kind == "exception" ? "FError" : "SIGSEGV";
				CHECK_EQ(Report.Message, std::string(Kind == "exception" ? "no partner Ana Smith" : ""));
#endif
				CHECK(Has(Report.Type, Kind == "abort" ? "SIGABRT" : OfOthers));
				CHECK_EQ(Report.Release, std::string("test"));
				CHECK(std::ranges::any_of(Report.Frames, [](const Crashes::FCrashFrame& Frame)
				{ return Frame.Module == OwnModule() && Frame.Offset > 0; }));
				CHECK(std::ranges::all_of(Report.Frames, [](const Crashes::FCrashFrame& Frame) noexcept
				{ return !Has(Frame.Module, "/") && !Has(Frame.Module, "\\"); }));
				CHECK_EQ(Crashes::QueuedCrashes(Folder).size(), size_t{1});
				CHECK(Crashes::TakeEndedCrashes(Folder).empty()); // taken once
			}
		});

		Run("crashes: a stack that is used up leaves a report, of the first thread and of any other", []
		{
			if (bAddressSanitized)
			{
				Skip("the address sanitizer takes the fault itself, as above", "a build without the address sanitizer");
				return;
			}
#ifdef _WIN32
			constexpr const char* Expected = "EXCEPTION_STACK_OVERFLOW";
#else
			constexpr const char* Expected = "SIGSEGV";
#endif
			for (const std::string Kind : {"overflow", "overflow of a thread"})
			{
				const std::filesystem::path Folder = FreshFolder("crashes-overflow");
				const Core::FProgramResult Ended = Core::RunToEnd(Core::OwnProgram(), {"--crash", Kind, Core::Utf8Of(Folder)}, {}, "", []() noexcept
				{ return true; });
				CHECK(Ended.Code != 0);
				const std::vector<Crashes::FCrashReport> Found = Crashes::TakeEndedCrashes(Folder);
				CHECK(Found.size() == 1 && Has(Found.front().Type, Expected));
			}
		});

		Run("crashes: a process that was ended at once is a report too, of when it began and of nothing else", []
		{
			const std::filesystem::path Folder = FreshFolder("crashes-silent");
			const int64_t Before = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
			const Core::FProgramResult Ended = Core::RunToEnd(Core::OwnProgram(), {"--crash", "silent", Core::Utf8Of(Folder)}, {}, "", []() noexcept
			{ return true; });
			CHECK(Ended.Code != 0);
			const std::vector<Crashes::FCrashReport> Found = Crashes::TakeEndedCrashes(Folder);
			CHECK_EQ(Found.size(), size_t(1));
			if (Found.size() == 1)
			{
				const Crashes::FCrashReport& Report = Found.front();
				CHECK(Report.Type == Crashes::EndedSilently && Report.Message.empty() && Report.Release.empty() && Report.Frames.empty() && !Report.System.empty());
				CHECK(Report.When >= Before - 2 && Report.When <= Before + 3600); // a disk may count time in steps
				CHECK(!Has(Crashes::EnvelopeOf(Report), "\"release\""));
			}
			CHECK(FilesIn(Folder, "crash-") == 0 && Crashes::QueuedCrashes(Folder).size() == 1);
			CHECK(Crashes::TakeEndedCrashes(Folder).empty());
		});

		Run("crashes: where no folder is kept, what ended the server stands in its log", []
		{
			const Core::FProgramResult Ended = Core::RunToEnd(Core::OwnProgram(), {"--crash", "abort", "none"}, {}, "", []() noexcept
			{ return true; });
			CHECK(Ended.Code != 0);
			CHECK_EQ(std::ranges::count_if(Ended.Lines, [](const std::string& Line) noexcept
			{ return Has(Line, "\"type\":\"SIGABRT\"") && Has(Line, "\"release\":\"test\""); }),
			         1);
			CHECK_EQ(Core::RunToEnd(Core::OwnProgram(), {"--crash", "clean", "none"}, {}, "", []() noexcept
			{ return true; })
			             .Code,
			         0);
		});

		Run("crashes: a trouble in a thread the server is of no use without ends it with an error, and the report says which and what", []
		{
			const std::filesystem::path Folder = FreshFolder("crashes-vital");
			const Core::FProgramResult Ended = Core::RunToEnd(Core::OwnProgram(), {"--crash", "vital", Core::Utf8Of(Folder)}, {}, "", []() noexcept
			{ return true; });
			CHECK(Ended.Code != 0);
			const std::vector<Crashes::FCrashReport> Found = Crashes::TakeEndedCrashes(Folder);
			CHECK(Found.size() == 1 && Has(Found.front().Type, "FError") && Found.front().Message == "answering: no partner Ana Smith");
		});

		Run("crashes: what a lasting thread met is kept as a report at once, the same thing once, and nothing after a clean end", []
		{
			const std::filesystem::path Folder = FreshFolder("crashes-lasting");
			const auto MeetOften = [](const char* Words, int Times)
			{
				Core::ForLastingThread("planning", std::bind_front(MeetTrouble, Words), [Times, Rests = 0](std::chrono::milliseconds) mutable
				{ return ++Rests >= Times; })();
			};
			Crashes::CatchCrashesInto(Folder, "test");
			MeetOften("no partner Ana Smith", 3);
			const std::vector<std::filesystem::path> Kept = Crashes::QueuedCrashes(Folder);
			CHECK_EQ(Kept.size(), size_t{1});
			if (!Kept.empty())
			{
				std::ostringstream Text;
				Text << std::ifstream(Kept.front(), std::ios::binary).rdbuf();
				const Crashes::FCrashReport Report = Crashes::ReportFromText(Text.str());
				CHECK(Has(Report.Type, "FError") && Report.Message == "planning: no partner Ana Smith" && Report.Release == "test" && !Report.Frames.empty());
			}
			for (int At = 0; At < 12; ++At)
			{
				MeetOften(("trouble " + std::to_string(At)).c_str(), 1);
			}
			CHECK(FilesIn(Folder, "report-") == 10 && FilesIn(Folder, "new-") == 0); // the oldest went
			CHECK_EQ(FilesIn(Folder, "crash-"), size_t{1});                          // this process goes on, and a crash of it would still be caught
			Crashes::StopCatchingCrashes();
			MeetOften("after the end", 1);
			CHECK_EQ(FilesIn(Folder, "report-"), size_t{10});
		});

		Run("crashes: a server whose files are in a folder with a long path has its crash file there too, and the next one finds what it left", []
		{
			const std::filesystem::path Around = FreshFolder("crashes-long");
			const std::filesystem::path Folder = LongFolderIn(Around);
			const std::filesystem::path Asked = Core::OfAnyLength(Folder);
			Crashes::CatchCrashesInto(Folder, "test");
			CHECK_EQ(FilesIn(Asked, "crash-"), size_t{1});
			Core::ForLastingThread("planning", std::bind_front(MeetTrouble, "no partner"), [](std::chrono::milliseconds) noexcept
			{ return true; })();
			CHECK_EQ(Crashes::QueuedCrashes(Folder).size(), size_t{1});
			Crashes::StopCatchingCrashes();
			CHECK_EQ(FilesIn(Asked, "crash-"), size_t{0});
			std::ofstream(Asked / "crashes" / "crash-1.json") << "{\"id\": ";
			CHECK(Crashes::TakeEndedCrashes(Folder).empty());
			CHECK_EQ(FilesIn(Asked, "crash-"), size_t{0}); // it was damaged, and went
			DropFolder(Asked);
		});

		Run("crashes: the file of a server that still runs is left alone, a damaged one goes, one of a clean end too, and ten reports are kept at most", []
		{
			const std::filesystem::path Folder = FreshFolder("crashes-kept");
			Crashes::CatchCrashesInto(Folder, "test");
			CHECK(Crashes::TakeEndedCrashes(Folder).empty());
			CHECK_EQ(FilesIn(Folder, "crash-"), size_t{1}); // this process's own, which it holds
			Crashes::StopCatchingCrashes();
			CHECK_EQ(FilesIn(Folder, "crash-"), size_t{0});
			std::ofstream(Folder / "crashes" / "crash-1.json") << "{\"id\": ";
			std::ofstream(Folder / "crashes" / "crash-2.json") << "ended"; // it was stopped as it should be, and its file did not go
			std::ofstream(Folder / "crashes" / "notes.txt") << "somebody else's";
			CHECK(Crashes::TakeEndedCrashes(Folder).empty());
			CHECK_EQ(FilesIn(Folder, "crash-"), size_t{0});
			CHECK_EQ(FilesIn(Folder, "notes"), size_t{1});
			std::vector<std::filesystem::path> Kept;
			for (int At = 0; At < 12; At++)
			{
				Kept.push_back(KeepReport(Folder, "x"));
				std::filesystem::last_write_time(Kept.back(), std::filesystem::file_time_type::clock::now() - std::chrono::hours(24 - At)); // the oldest first
			}
			const std::vector<std::filesystem::path> Queued = Crashes::QueuedCrashes(Folder);
			CHECK(Queued == std::vector<std::filesystem::path>(Kept.begin() + 2, Kept.end()));
			CHECK(!std::filesystem::exists(Kept.at(0)) && !std::filesystem::exists(Kept.at(1)));
		});

		Run("crashes: servers that share a folder have a file each, though their process numbers are the same as in containers (894)", []
		{
			const std::filesystem::path Folder = FreshFolder("crashes-shared");
			Crashes::CatchCrashesInto(Folder, "test");
			CHECK_EQ(FilesIn(Folder, ""), size_t{1}); // nothing is left of how it was made
			const std::filesystem::path First = std::filesystem::directory_iterator(Folder / "crashes")->path();
			Crashes::StopCatchingCrashes();
			CHECK_EQ(FilesIn(Folder, ""), size_t{0});
			std::ofstream(First) << Crashes::CrashTextHere("of the other server", "");
			Crashes::CatchCrashesInto(Folder, "test"); // the same process, and so the same number
			CHECK_EQ(FilesIn(Folder, "crash-"), size_t{2});
			const std::vector<Crashes::FCrashReport> Found = Crashes::TakeEndedCrashes(Folder);
			CHECK(Found.size() == 1 && Found.front().Type == "of the other server");
			CHECK_EQ(FilesIn(Folder, "crash-"), size_t{1});
			Crashes::StopCatchingCrashes();
			DropFolder(Folder);
		});

		Run("crashes: a module name that is not UTF-8 becomes a plain stand-in and the report reads back", []
		{
			const std::string BadModule = "lib\xFF.so";
			const std::string Text = Crashes::CrashTextWithModule(BadModule);
			CHECK(Core::IsUtf8(Text));
			const Crashes::FCrashReport Report = Crashes::ReportFromText(Text);
			CHECK_EQ(Report.Frames.size(), size_t{1});
			if (!Report.Frames.empty())
			{
				CHECK_EQ(Report.Frames.front().Module, std::string("(a name that is not UTF-8)"));
				CHECK_EQ(Report.Frames.front().Offset, uint64_t{1});
			}
			const std::string GoodModule = "lib\xC3\xA9.so";
			const Crashes::FCrashReport Kept = Crashes::ReportFromText(Crashes::CrashTextWithModule(GoodModule));
			CHECK_EQ(Kept.Frames.size(), size_t{1});
			if (!Kept.Frames.empty())
			{
				CHECK_EQ(Kept.Frames.front().Module, GoodModule);
			}
			// A long name is cut where a letter begins, never inside one: 1,500 bytes are kept at most, and "é" is two.
			const Crashes::FCrashReport Long = Crashes::ReportFromText(Crashes::CrashTextWithModule(std::string(1499, 'x') + "\xC3\xA9z"));
			CHECK(Long.Frames.size() == 1 && Long.Frames.front().Module == std::string(1499, 'x'));
			const Crashes::FCrashReport Empty = Crashes::ReportFromText(Crashes::CrashTextWithModule(""));
			CHECK_EQ(Empty.Frames.size(), size_t{1});
			if (!Empty.Frames.empty())
			{
				CHECK(Empty.Frames.front().Module.empty());
			}
		});
	}

	void SendingTests()
	{
		Run("crashes: a kept report goes to Sentry without the words of its error, and stays when Sentry does not take it", []
		{
			std::mutex Lock;
			std::vector<std::string> Got;
			std::atomic<int> Status = 200;
			const Pretend::FListener Sentry(true, [&](Pretend::FTalk& Talk)
			{
				std::string Line;
				std::string Heard;
				size_t Length = 0;
				while (Talk.ReadLine(Line) && !Line.empty())
				{
					Heard += Line + "\n";
					Length = Core::Lower(Line).starts_with("content-length:") ? std::stoul(Line.substr(15)) : Length;
				}
				Heard += Talk.ReadBytes(Length);
				Talk.Write("HTTP/1.1 " + std::to_string(Status.load()) + " X\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
				const std::scoped_lock<std::mutex> Guard(Lock);
				Got.push_back(Heard);
			});
			const std::filesystem::path Folder = FreshFolder("crashes-sent");
			const std::filesystem::path Trusted = OwnTempPath("sentry.pem");
			std::ofstream(Trusted, std::ios::binary) << Sentry.Certificate;
			const Server::FSentrySetting Setting{.Address = "https://publickey@127.0.0.1:" + std::to_string(Sentry.Port) + "/42", .TrustedFile = Core::Utf8Of(Trusted)};
			const std::filesystem::path First = KeepReport(Folder, "no partner Ana Smith");
			std::ofstream(Folder / "crashes" / "report-damaged.json") << "[]";
			std::filesystem::last_write_time(Folder / "crashes" / "report-damaged.json", std::filesystem::last_write_time(First) - std::chrono::hours(1)); // it comes first
			Status = 500;
			Server::SendKeptCrashes(Setting, Folder);
			CHECK(std::filesystem::exists(First) && !std::filesystem::exists(Folder / "crashes" / "report-damaged.json"));
			Server::SendKeptCrashes({.Address = "https://publickey@127.0.0.1:1/42", .TrustedFile = Core::Utf8Of(Trusted)}, Folder); // nobody there
			CHECK(std::filesystem::exists(First));
			{
				const Server::FCrashSender Off(Server::FSentrySetting{}, Folder); // sends nothing, and ends all the same
			}
			CHECK(std::filesystem::exists(First));
			Status = 299; // the last of the answers that say it was taken
			{             // a server without a files folder leaves what lies where it runs alone
				const std::filesystem::path Before = std::filesystem::current_path();
				std::filesystem::current_path(Folder);
				{
					const Server::FCrashSender Nowhere(Setting, {});
				}
				std::filesystem::current_path(Before);
			}
			CHECK(std::filesystem::exists(First));
			{
				const Server::FCrashSender Sender(Setting, Folder);
			}
			CHECK(!std::filesystem::exists(First));
			const std::scoped_lock<std::mutex> Guard(Lock);
			CHECK_EQ(Got.size(), size_t{2});
			for (const std::string& One : Got)
			{
				CHECK(One.starts_with("POST /api/42/envelope/ HTTP/1.1\n"));
				CHECK(Has(One, "X-Sentry-Auth: Sentry sentry_version=7, sentry_client=strata/1.0, sentry_key=publickey\n"));
				CHECK(Has(One, "\"type\":\"Strata::FError\"") && !Has(One, "Ana") && !Has(One, "Smith"));
			}
			std::filesystem::remove(Trusted);
		});
	}

	void CrashesCrashCatcherTestsEach()
	{
		CatchingTests();
		SendingTests();
	}
} // namespace

extern const FArea CrashesCrashCatcherTests;
constinit const FArea CrashesCrashCatcherTests("crash catching", {}, CrashesCrashCatcherTestsEach);
