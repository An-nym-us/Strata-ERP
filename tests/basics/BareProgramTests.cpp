// Programs that are started with little around them (src/basics/ChildProcess.h): from one folder, without this program's passwords
// and keys, and without what it has open (468). This test program itself plays the other (Harness.cpp, --say-words).
#include "Harness.h"
#include "basics/ChildProcess.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "worlds/OwnWord.h"

#include <algorithm>
#include <filesystem>
#include <vector>

using namespace Strata;

namespace
{
	const auto GoOn = []() noexcept
	{ return true; };

	void BasicsBareProgramTestsEach()
	{
		Run("bare programs: one started bare finds the system's settings, libpq's and what it is given, and no key or password of this one", []
		{
			const FOwnWord Key("REDISCLI_AUTH", "secret");
			const FOwnWord Password("PGPASSWORD", "secret");
			const FOwnWord Other("STRATA_TEST_WORD", "mine");
			const FOwnWord Mode("PGSSLMODE", "require");
			const FOwnWord Path("PGHOST", "elsewhere");
#ifdef _WIN32
			const std::filesystem::path Folder = Core::PathFrom(Core::EnvironmentValue("SystemRoot")) / "System32";
			const std::filesystem::path Lists = Folder / "cmd.exe";
			const std::string Typed = "set & exit"; // its words would come in quotes, which it does not take for its own
			const std::string Kept = "SystemRoot=" + Core::EnvironmentValue("SystemRoot");
			const std::string Systems = "PATH=" + Core::Utf8Of(Folder);
#else
			const FOwnWord Zone("TZ", "UTC");
			const std::filesystem::path Lists = "/usr/bin/env";
			const std::string Typed;
			const std::string Kept = "TZ=UTC", Systems = "PATH=/usr/bin:/bin";
#endif
			const auto Lines = [&](const Core::FEnvironment& Given, Core::ESurroundings Surroundings)
			{
				std::vector<std::string> Out = Core::RunToEnd(Lists, {}, Given, Typed, GoOn, Surroundings).Lines;
				std::ranges::transform(Out, Out.begin(), Core::Lower);
				return Out;
			};
			const auto Finds = [](const std::vector<std::string>& In, const std::string& Line)
			{ return std::ranges::count(In, Core::Lower(Line)) == 1; };
			const std::vector<std::string> Bare = Lines({{"PGHOST", "given"}}, Core::ESurroundings::Bare);
			CHECK(Finds(Bare, Kept) && Finds(Bare, Systems) && Finds(Bare, "PGSSLMODE=require") && Finds(Bare, "PGHOST=given"));
			CHECK(!std::ranges::any_of(Bare, [](const std::string& Line) noexcept
			{ return Has(Line, "secret") || Has(Line, "mine") || Has(Line, "elsewhere"); }));
			const std::vector<std::string> Own = Lines({}, Core::ESurroundings::Own);
			CHECK(Finds(Own, "REDISCLI_AUTH=secret") && Finds(Own, "STRATA_TEST_WORD=mine") && !Finds(Own, Systems));
			CHECK(Finds(Lines({{"PATH", "given"}}, Core::ESurroundings::Bare), "PATH=given"));
		});
		Run("bare programs: of the environment only names that say no secret are kept", []
		{
			for (const char* Name : {"PGHOST", "PGSSLROOTCERT", "PGPASSFILE"})
			{
				CHECK(Core::IsKeptBare(Name));
			}
			for (const char* Name : {"", "PGPASSWORD", "AWS_SECRET_ACCESS_KEY", "REDISCLI_AUTH", "STRATA_DATABASE", "PATH", "XPGHOST", "LD_PRELOAD"})
			{
				CHECK(!Core::IsKeptBare(Name));
			}
#ifdef _WIN32
			CHECK(Core::IsKeptBare("pgHost") && !Core::IsKeptBare("PgPassword") && Core::IsKeptBare("SYSTEMROOT") && Core::IsKeptBare("Temp"));
#else
			CHECK(Core::IsKeptBare("HOME") && Core::IsKeptBare("LC_ALL") && !Core::IsKeptBare("home"));
#endif
		});
		Run("bare programs: PostgreSQL's are started from the one folder named whole, never from PATH or the folder this one works in", []
		{
			const std::filesystem::path Own = Core::OwnProgram();
			const std::filesystem::path Before = std::filesystem::current_path();
			const std::string Name = Core::Utf8Of(Own.stem());
			const std::string Folder = Core::Utf8Of(Own.parent_path());
			CHECK(Core::ProgramIn(Name, Folder) == Own);
			std::filesystem::current_path(Own.parent_path());
			for (const char* Part : {"", ".", "apps/.."})
			{
				CHECK_ERROR("name it as a whole path with pg_path", Core::ProgramIn(Name, Part));
			}
			std::filesystem::current_path(Before);
			CHECK_ERROR("is not in " + Folder, Core::ProgramIn("no such program", Folder));
			CHECK_ERROR("is not in " + Folder, Core::ProgramIn("apps/..", Folder)); // a folder is no program
			const FOwnWord Word("STRATA_TEST_WORD", "mine");
			const Core::FProgramResult Result = Core::RunPostgresProgram(Name, Folder, {"--say-words", "leave"}, {}, GoOn);
			CHECK(Result.Code == 7 && std::ranges::count(Result.Lines, std::string("found ")) == 1);
			CHECK_ERROR("name it as a whole path with pg_path", Core::RunPostgresProgram(Name, "", {"--say-words", "leave"}, {}, GoOn));
		});
#ifndef _WIN32
		Run("bare programs: a started program has none of the files this one has open", []
		{
			const std::filesystem::path File = OwnTempPath("open here");
			const std::unique_ptr<std::FILE, int (*)(std::FILE*)> Open(std::fopen(File.c_str(), "w"), &std::fclose);
			const Core::FProgramResult Result = Core::RunToEnd("/bin/ls", {"-l", "/proc/self/fd"}, {}, "", GoOn);
			CHECK(Result.Code == 0 && !std::ranges::any_of(Result.Lines, [&](const std::string& Line) noexcept
			{ return Has(Line, "open here"); }));
			std::filesystem::remove(File);
		});
#endif
	}
} // namespace

extern const FArea BasicsBareProgramTests;
constinit const FArea BasicsBareProgramTests("bare programs", {}, BasicsBareProgramTestsEach);
