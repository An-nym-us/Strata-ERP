// The `strata` command: scaffold an app, list mounted apps, check how they fit together, describe the models, serve them.
#include "commands/Commands.h"
#include "Strata/Host.h"
#include "Strata/Sdk.h"
#include "server/ServerSettings.h"

#include "basics/ChildProcess.h"
#include "basics/Secrets.h"
#include "basics/Text.h"
#include "basics/Version.h"
#include "basics/WithoutThrowing.h"
#include "crashes/CrashCatcher.h"
#include "mounting/LibraryFile.h"

#include <algorithm>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;
using namespace Strata::Commands;

namespace
{

	int ListApps(const FArguments& Args)
	{
		std::vector<std::string> Left;
		Server::FServerSettings Settings = ReadSettings(Args, Left);
		TakeAppsFolder(Left, Settings);
		if (!Left.empty() || Settings.AppsFolders.empty())
		{
			return Usage();
		}
		bool bAll = false;
		if (!MountTyped(Args, Settings, bAll))
		{
			return 1;
		}
		for (const Host::FAppInfo& Info : Host::Apps())
		{
			std::cout << Info.Name << " " << Info.Version;
			std::string Links;
			for (const std::string& Need : Info.Needs)
			{
				Links += (Links.empty() ? "needs " : ", needs ") + Need.substr(0, Need.find(" @")); // what it was built against is for `strata apps check`
			}
			for (const std::string& Other : Info.After)
			{
				Links += (Links.empty() ? "after " : ", after ") + Other;
			}
			if (!Links.empty())
			{
				std::cout << "  (" << Links << ")";
			}
			if (!Info.Summary.empty())
			{
				std::cout << "  - " << Info.Summary;
			}
			std::cout << "\n";
		}
		return bAll ? 0 : 1;
	}

	int DescribeModels(const FArguments& Args)
	{
		std::vector<std::string> Apps;
		Server::FServerSettings Settings = ReadSettings(Args, Apps);
		if (Apps.size() < 2)
		{
			return Usage();
		}
		TakeAppsFolder(Apps, Settings);
		if (bool bAll = false; !MountTyped(Args, Settings, bAll))
		{
			return 1;
		}
		std::string ErrorText;
		if (!Host::Open("memory", ErrorText) || !Host::Install(Apps, ErrorText))
		{
			std::cerr << "install failed: " << ErrorText << "\n";
			return 1;
		}
		std::cout << Host::Describe();
		return 0;
	}

	// strata config: a settings file to begin with. One that is there is never written over.
	int WriteSettingsFile(const FArguments& Args)
	{
		const std::string File = Args.empty() ? "strata.conf" : Args.front();
		if (Args.size() > 1)
		{
			return Usage();
		}
		if (FileSystem::exists(Core::PathFrom(File)))
		{
			std::cerr << File << " is there already, and left as it is\n";
			return 1;
		}
		if (!WriteFile(Core::PathFrom(File), Server::NewSettingsFile()))
		{
			std::cerr << File << " could not be written\n";
			return 1;
		}
		std::cout << File << " is written. Fill in the database, then: strata serve -c " << File << "\n";
		return 0;
	}

	// Those that take the words after their name as they are.
	constexpr auto CommandsByName = FixedMap<std::string_view, int (*)(const FArguments&)>({{"new", NewApp}, {"list", ListApps}, {"describe", DescribeModels}, {"master-password", SetMasterPassword}, {"prepare-database", PrepareDatabase}, {"config", WriteSettingsFile}, {"serve", Serve}, {"gather", GatherTexts}, {"views", TakeBackViews}, {"passwd", ChangePassword}});

	// Does what the command line asks for; what it gives is what the program ends with.
	int RunCommand(const std::string& CommandName, const FArguments& Args)
	{
		if (CommandName == "--version" || CommandName == "version")
		{
			std::cout << "strata " << Core::StrataVersion << " (apps built for interface " << STRATA_ABI_OLDEST << " to " << STRATA_ABI_VERSION << ")\n";
			return 0;
		}
		if (CommandName == "apps")
		{
			return !Args.empty() && Args.front() == "allow" ? AllowApps({Args.begin() + 1, Args.end()}) : CheckApps(Args);
		}
		if (const auto Command = CommandsByName.find(CommandName); Command != CommandsByName.end())
		{
			return Command->second(Args);
		}
		return Usage();
	}

} // namespace

int main(int argc, const char* const* argv)
{
	const Crashes::FStopsCatchingCrashes LastOfAll;
	try
	{
		Core::LoadLibrariesFromOwnFolders(); // untested: nothing it is told by a command loads one by its bare name today
		Core::KeepRunningWhenReadersLeave();
		Core::KeepNewFilesPrivate();
		const std::vector<std::string> Words = Core::WordsOfThisProgram(argc, argv);
		const std::string CommandName = Words.size() > 1 ? Words.at(1) : "";
		const std::vector<std::string> Args(Words.begin() + static_cast<ptrdiff_t>(std::min<size_t>(Words.size(), 2)), Words.end());
		const Host::FProgramRun Run;
		return RunCommand(CommandName, Args);
	}
	catch (const std::exception& Exception)
	{
		Core::WithoutThrowing("saying why the command failed", [&Exception]
		{ std::cerr << "error: " << Exception.what() << "\n"; });
		return 1;
	}
}
