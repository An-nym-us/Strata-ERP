// What the program that embeds Strata asks about apps: to mount their libraries, and which apps there are.
#include "mounting/AppOrder.h"
#include "Strata/Sdk.h"
#include "models/Definitions.h"
#include "mounting/MountedApps.h"
#include "mounting/Runtime.h"
#include "records/Database.h"

#include "Strata/Host.h"

#include <mutex>
#include <shared_mutex>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Host
{

	using namespace Strata::Core;

	// Whoever changes which apps are mounted has ClassesChange too: who makes classes then reads them without Mutex (Runtime.h).
	bool LoadApp(const std::string& Path, std::string& ErrorText)
	{
		const std::scoped_lock<std::timed_mutex> Mine(TheRuntime().ClassesChange);
		std::unique_lock<std::shared_mutex> const Lock(TheRuntime().Mutex);
		return TheRuntime().Libraries.Mount(Path, ErrorText);
	}

	std::vector<std::string> MountDir(const std::string& FolderPath, std::vector<std::string>& Errors)
	{
		const std::scoped_lock<std::timed_mutex> Mine(TheRuntime().ClassesChange);
		std::unique_lock<std::shared_mutex> const Lock(TheRuntime().Mutex);
		return TheRuntime().Libraries.MountFolder(FolderPath, Errors);
	}

	std::vector<std::string> LookAgain(std::vector<std::string>& Errors)
	{
		const std::scoped_lock<std::timed_mutex> Mine(TheRuntime().ClassesChange);
		std::unique_lock<std::shared_mutex> const Lock(TheRuntime().Mutex);
		return TheRuntime().Libraries.LookAgain(Errors);
	}

	void LoadOnlyListed(const std::string& ListFile)
	{
		std::unique_lock<std::shared_mutex> const Lock(TheRuntime().Mutex);
		TheRuntime().Libraries.LoadOnlyListedIn(ListFile);
	}

	void ReadAppsNoMore()
	{
		std::unique_lock<std::shared_mutex> const Lock(TheRuntime().Mutex);
		TheRuntime().Libraries.ReadNoMore();
	}

	bool LooksForNewApps()
	{
		std::shared_lock<std::shared_mutex> const Lock(TheRuntime().Mutex);
		return TheRuntime().Libraries.LooksAgain();
	}

	bool RegisterStatic(st_entry_fn Entry, std::string& ErrorText)
	{
		const std::scoped_lock<std::timed_mutex> Mine(TheRuntime().ClassesChange);
		std::unique_lock<std::shared_mutex> const Lock(TheRuntime().Mutex);
		const bool bTaken = TheRuntime().RegisterEntry(Entry, BuiltIn, ErrorText);
		std::vector<std::string> None;
		std::vector<std::string> Errors;
		TheRuntime().Libraries.CheckCallers(None, Errors);
		return bTaken;
	}

	std::vector<FAppInfo> Apps()
	{
		FRuntime& Runtime = TheRuntime();
		std::shared_lock<std::shared_mutex> const Lock(Runtime.Mutex);
		const FDatabase* const Database = Runtime.OpenDatabase();
		std::vector<FAppInfo> Out;
		for (const FAppDef* App : Runtime.Apps.Mounted())
		{
			FAppInfo Info{.Name = App->Name, .Version = App->Version, .Summary = App->Summary, .Path = App->Path, .Depends = App->Depends, .Needs = {}, .After = App->After, .Interface = App->Interface, .Newer = {}, .State = {}};
			for (const FAppDef::FNeed& Need : App->Needs)
			{
				Info.Needs.push_back(Need.App + (Need.Min.empty() ? "" : " " + Need.Min) + (Need.Built.empty() ? "" : " @" + Need.Built) +
				                     (Need.Interface.empty() ? "" : ":" + Need.Interface));
			}
			const auto Newer = Runtime.Apps.Newer().find(App->Name);
			Info.Newer = Newer == Runtime.Apps.Newer().end() ? "" : Newer->second->Version;
			Info.State = "uninstalled";
			if ((Database != nullptr) && (Database->Off.contains(App->Name)))
			{
				Info.State = "off";
			}
			else if ((Database != nullptr) && (Database->Installed.contains(App->Name)))
			{
				Info.State = "installed";
			}
			Out.push_back(std::move(Info));
		}
		return Out;
	}

	std::vector<FRefused> Refused()
	{
		FRuntime& Runtime = TheRuntime();
		std::shared_lock<std::shared_mutex> const Lock(Runtime.Mutex);
		std::vector<FRefused> Out;
		for (const auto& [File, Refusal] : Runtime.Libraries.Refused())
		{
			Out.push_back({.Name = File, .Why = Refusal.Why, .bWeak = Runtime.Libraries.FindWeak(File) != nullptr, .bUnlisted = Refusal.bUnlisted});
		}
		return Out;
	}

	std::vector<std::string> Installed()
	{
		FRuntime& Runtime = TheRuntime();
		std::unique_lock<std::shared_mutex> const Lock(Runtime.Mutex);
		const FDatabase& Database = Runtime.OwningDatabase();
		std::vector<std::string> Out;
		for (const FAppDef* App : SetUpOrder(Runtime, Database.Installed))
		{
			Out.push_back(App->Name);
		}
		return Out;
	}

} // namespace Strata::Host
