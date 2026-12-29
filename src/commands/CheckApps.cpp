// strata apps check: what is wrong between the apps, their libraries and the database, and what to do about it per app.
#include "commands/Commands.h"
#include "Strata/Host.h"
#include "server/ServerSettings.h"

#include "basics/ChildProcess.h"
#include "basics/Text.h"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Commands
{

	namespace
	{

		// The cmake a build folder was made with, by the whole path the folder itself keeps; empty when it is no such folder. It is
		// looked for nowhere else, not in the folder one happens to work in nor in PATH (468).
		FileSystem::path CMakeOf(const FileSystem::path& BuildDir)
		{
			constexpr std::string_view Named = "CMAKE_COMMAND:INTERNAL=";
			std::ifstream In(BuildDir / "CMakeCache.txt");
			for (std::string Line; std::getline(In, Line);)
			{
				if (Line.starts_with(Named))
				{
					const FileSystem::path Found = Core::PathFrom(std::string(Core::Trimmed(std::string_view(Line).substr(Named.size()))));
					return Found.is_absolute() ? Found : FileSystem::path();
				}
			}
			return {};
		}

		// Builds one app's library again with CMake, started without a shell. It gets the environment of whoever types this: the
		// compiler is found through it.
		bool Rebuild(const std::string& App, const FileSystem::path& BuildDir)
		{
			const bool bName = !App.empty() && std::ranges::all_of(App, [](char Character) noexcept
			{ return (Character >= 'a' && Character <= 'z') || (Character >= '0' && Character <= '9') || Character == '_'; });
			const FileSystem::path CMake = CMakeOf(BuildDir);
			const std::string FolderPath = Core::Utf8Of(BuildDir);
			if (!bName || CMake.empty())
			{
				std::cerr << "cannot rebuild '" << App << "': " << (bName ? FolderPath + " is not a CMake build folder (give --build-dir)" : "that is not an app name") << "\n";
				return false;
			}
			std::cout << "rebuilding " << App << ": " << Core::Utf8Of(CMake) << " --build " << FolderPath << " --target app_" << App << "\n"
					  << std::flush;
			const Core::FProgramResult Result = Core::RunToEnd(CMake, {"--build", FolderPath, "--target", "app_" + App}, {}, "", []() noexcept
			{ return true; });
			for (const std::string& Line : Result.Lines)
			{
				std::cout << Line << "\n";
			}
			if (Result.Code != 0)
			{
				std::cerr << "the rebuild of '" << App << "' failed; on Windows, run it from a Visual Studio developer prompt\n";
			}
			return Result.Code == 0;
		}

		// What `strata apps check` was asked for.
		struct FCheckOptions
		{
			Server::FServerSettings Settings{};
			FileSystem::path BuildDir{};
			std::vector<std::string> Rebuilds{};
			std::vector<std::pair<std::string, std::string>> Choices{}; // (app, choice), in the order given
		};

		// Reads the words after `check`: options with a value each. False when they are wrong.
		bool ReadOptions(const FArguments& Args, FCheckOptions& Options)
		{
			std::vector<std::string> Left;
			Options.Settings = ReadSettings({Args.begin() + 1, Args.end()}, Left);
			TakeAppsFolder(Left, Options.Settings);
			if (Options.Settings.AppsFolders.empty() || Left.size() % 2 != 0)
			{
				return false;
			}
			Options.BuildDir = Core::PathFrom(Options.Settings.AppsFolders.front()).parent_path();
			for (size_t Index = 0; Index < Left.size(); Index += 2)
			{
				const std::string& Flag = Left.at(Index);
				const std::string& Value = Left.at(Index + 1);
				std::vector<std::string> Names;
				AddNames(Names, Value);
				if (Flag == "--build-dir")
				{
					Options.BuildDir = Core::PathFrom(Value);
				}
				else if (Flag == "--rebuild")
				{
					Options.Rebuilds.insert(Options.Rebuilds.end(), Names.begin(), Names.end());
				}
				else if (Flag == "--run-anyway" || Flag == "--off" || Flag == "--on")
				{
					for (const std::string& Name : Names)
					{
						Options.Choices.emplace_back(Name, Flag == "--run-anyway" ? "run anyway" : Flag.substr(2));
					}
				}
				else
				{
					return false;
				}
			}
			Options.BuildDir = FileSystem::current_path() / Options.BuildDir; // "apps" is in no folder that is written: in the current one
			return true;
		}

		// What was done with an app, for what was chosen.
		const char* DoneByChoice(std::string_view Choice) noexcept
		{
			if (Choice == "off")
			{
				return "switched off:";
			}
			return Choice == "on" ? "switched on:" : "runs anyway:";
		}

		// Does what the admin chose for each app; true when all of it could be done.
		bool MakeChoices(const FCheckOptions& Options)
		{
			bool bOk = true;
			for (const auto& [App, Choice] : Options.Choices)
			{
				std::string ErrorText;
				std::vector<std::string> Changed;
				if (!Host::ChooseForApp(Options.Settings.Storage, App, Choice, Changed, ErrorText))
				{
					std::cerr << "'" << Choice << "' for " << App << ": " << ErrorText << "\n";
					bOk = false;
					continue;
				}
				std::cout << DoneByChoice(Choice);
				for (const std::string& Name : Changed)
				{
					std::cout << " " << Name;
				}
				std::cout << (Changed.empty() ? " nothing changed" : "") << "\n";
			}
			return bOk;
		}

		// Where only names decide the order: shown for the mounted apps that are not broken, installed together.
		void SayWhereNamesDecide(const std::vector<Host::FAppProblem>& Problems)
		{
			std::set<std::string> Broken;
			for (const Host::FAppProblem& Found : Problems)
			{
				if (Found.Kind == Host::FAppProblem::Error)
				{
					Broken.insert(Found.App);
				}
			}
			std::vector<std::string> Together;
			for (const Host::FAppInfo& Info : Host::Apps())
			{
				if (Info.Name != "base" && (!Broken.contains(Info.Name)))
				{
					Together.push_back(Info.Name);
				}
			}
			std::string ErrorText;
			if (!Host::Open("memory", ErrorText) || !Host::Install(Together, ErrorText))
			{
				std::cout << "the order of the apps could not be looked at: " << ErrorText << "\n";
				return;
			}
			const std::vector<std::string> ByName = Host::NameDecided();
			std::cout << "\nwhere only their names decide the order of the mounted apps (\"after\" in app.json decides it instead):\n";
			for (const std::string& Spot : ByName)
			{
				std::cout << "  " << Spot << "\n";
			}
			std::cout << (ByName.empty() ? "  nowhere\n" : "");
		}

	} // namespace

	int CheckApps(const FArguments& Args)
	{
		FCheckOptions Options;
		if (Args.empty() || Args.front() != "check" || !ReadOptions(Args, Options))
		{
			return Usage();
		}
		if (!Options.Rebuilds.empty() && !MayRebuild(Options.Settings, Options.BuildDir, CMakeOf(Options.BuildDir)))
		{
			return 1;
		}
		bool bOk = true;
		for (const std::string& App : Options.Rebuilds) // before mounting: a mounted library cannot be written over
		{
			bOk = Rebuild(App, Options.BuildDir) && bOk;
		}
		bool bAll = false;
		if (!MountTyped(Args, Options.Settings, bAll))
		{
			return 1;
		}
		bOk = bAll && bOk;
		bOk = MakeChoices(Options) && bOk;
		const bool bMountedOnly = Options.Settings.Storage.empty();
		std::string ErrorText;
		std::vector<Host::FAppProblem> Problems = bMountedOnly ? Host::CheckMountedApps() : std::vector<Host::FAppProblem>();
		if (!bMountedOnly && !Host::CheckApps(Options.Settings.Storage, Problems, ErrorText))
		{
			std::cerr << "could not read the database: " << ErrorText << "\n"; // the storage text may hold a password: it is not repeated
			return 1;
		}
		std::cout << (bMountedOnly ? "every mounted app, as if all were installed:\n" : "the apps of the database:\n");
		bOk = SayProblems(Problems, Options.Settings) && bOk;
		if (Problems.empty() && bOk)
		{
			std::cout << "no problems\n";
		}
		SayWhereNamesDecide(Problems);
		return bOk ? 0 : 1;
	}

} // namespace Strata::Commands
