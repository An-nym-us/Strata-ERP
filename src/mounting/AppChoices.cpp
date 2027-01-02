// What an administrator is told about the apps of a database, and the choices made from it: switch an app off or on, or run
// it though its library does not match.
#include "basics/Text.h"
#include "Strata/Host.h"
#include "Strata/Sdk.h"
#include "models/Definitions.h"
#include "mounting/AppLibraries.h"
#include "mounting/AppProblems.h"
#include "mounting/Runtime.h"
#include "mounting/StoredApps.h"
#include "storage/Store.h"

#include <exception>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <string>
#include <vector>

namespace Strata::Host
{
	using namespace Strata::Core;

	namespace
	{

		// The installed apps that need `Name` (`bNeededBy`), or that `Name` needs, followed through.
		std::set<std::string> LinkedApps(const FMountedApps& Apps, const std::set<std::string>& Installed, const std::string& Name, bool bNeededBy)
		{
			std::set<std::string> Found{Name};
			for (bool bMore = true; bMore;)
			{
				bMore = false;
				for (const std::string& Other : Installed)
				{
					const FAppDef* const App = Apps.Find(Other);
					if ((App == nullptr) || Other == "base")
					{
						continue;
					}
					for (const std::string& NeededApp : App->Depends)
					{
						const bool bLinked = bNeededBy ? (Found.contains(NeededApp)) && (!Found.contains(Other)) : (Found.contains(Other)) && (!Found.contains(NeededApp)) && NeededApp != "base";
						if (bLinked)
						{
							Found.insert(bNeededBy ? Other : NeededApp);
							bMore = true;
						}
					}
				}
			}
			return Found;
		}

		// What is kept when the admin runs this app anyway: what is wrong with its library now. Throws FError when nothing is, or
		// when it cannot run at all.
		std::string WhatIsAccepted(const FRuntime& Runtime, const std::string& Name)
		{
			const FAppLibraries::FWeak* const Weak = Runtime.Libraries.FindWeak(Name);
			const FAppDef* const App = Runtime.Apps.Find((Weak != nullptr) ? Weak->App : Name);
			if (App == nullptr)
			{
				if (Weak == nullptr)
				{
					throw FError("app '" + Name + "' is not mounted: there is nothing to run");
				}
				return WeakChoice(Weak->Missing);
			}
			std::vector<FAppProblem> Found;
			const std::string Key = BuildProblems(Runtime.Apps, *App, {}, Found);
			for (const FAppProblem& Each : Found)
			{
				if (Each.Kind == FAppProblem::Error)
				{
					throw FError(Each.Text + ". A real break cannot be run anyway");
				}
			}
			if (Key.empty())
			{
				throw FError("app '" + Name + "' was built against what is mounted now: there is nothing to accept");
			}
			return AnywayChoice(Key);
		}

		// The choices about the apps of a database once this one is made.
		std::map<std::string, std::string> ChoicesWith(const FRuntime& Runtime, const FStoredApps& Stored, const std::string& App, const std::string& Choice)
		{
			std::map<std::string, std::string> Next = Stored.Choices;
			if (Choice == "off")
			{
				for (const std::string& Name : LinkedApps(Runtime.Apps, Stored.Installed, App, true))
				{
					Next[Name] = "off";
				}
			}
			else if (Choice == "on")
			{
				for (const std::string& Name : LinkedApps(Runtime.Apps, Stored.Installed, App, false))
				{
					if ((Next.contains(Name)) && Next[Name] == "off")
					{
						Next.erase(Name);
					}
				}
			}
			else if (Choice == "run anyway")
			{
				Next[App] = WhatIsAccepted(Runtime, App);
			}
			else
			{
				throw FError(R"(the choices are "off", "on" and "run anyway")");
			}
			return Next;
		}

		// The apps whose choice is another one now, with it: "" where there is none any more.
		std::map<std::string, std::string> ChangedChoices(const std::map<std::string, std::string>& Was, const std::map<std::string, std::string>& Now)
		{
			std::map<std::string, std::string> Changed;
			for (const auto& [App, Choice] : Was)
			{
				if (!Now.contains(App))
				{
					Changed[App] = "";
				}
			}
			for (const auto& [App, Choice] : Now)
			{
				const auto Before = Was.find(App);
				if (Before == Was.end() || Before->second != Choice)
				{
					Changed[App] = Choice;
				}
			}
			return Changed;
		}

	} // namespace

	bool CheckApps(const std::string& Storage, std::vector<FAppProblem>& Out, std::string& ErrorText)
	{
		try
		{
			FRuntime& Runtime = TheRuntime();
			const std::scoped_lock<std::timed_mutex> Mine(Runtime.ClassesChange); // it may mount what the database accepts
			std::unique_lock<std::shared_mutex> const Lock(Runtime.Mutex);
			if (!Storage.empty() && (Runtime.OpenDatabase() != nullptr))
			{
				throw FError("a database is open: check that one with no storage named, or close it first");
			}
			// "": the open database; with none open this is refused, as every other call is.
			FStoredApps Stored = ReadStoredApps(Storage.empty() ? Runtime.OwningDatabase().Connections.LiveSchema() : *MakeStore(Storage));
			Runtime.Libraries.MountAccepted(Stored);
			std::set<std::string> Off;
			Out = StartProblems(Runtime, Stored, Off);
			AddClassProblems(Stored, Off, Out);
			return true;
		}
		catch (const std::exception& Exception)
		{
			ErrorText = Exception.what();
			return false;
		}
	}

	std::vector<FAppProblem> CheckMountedApps()
	{
		FRuntime& Runtime = TheRuntime();
		std::unique_lock<std::shared_mutex> const Lock(Runtime.Mutex);
		FStoredApps Stored;
		for (const FAppDef* App : Runtime.Apps.Mounted())
		{
			Stored.Installed.insert(App->Name); // every mounted app, as if all were installed
		}
		std::set<std::string> Off;
		std::vector<FAppProblem> Out = StartProblems(Runtime, Stored, Off);
		AddClassProblems(Stored, Off, Out);
		for (const auto& [File, Refusal] : Runtime.Libraries.Refused())
		{
			if (Runtime.Apps.Find(Refusal.App) == nullptr) // stale or refused: installed, it would keep the database shut
			{
				Out.push_back(Problem(FAppProblem::Error, Refusal.App, "library '" + File + "' was not mounted: " + Refusal.Path + ": " + Refusal.Why));
			}
		}
		return Out;
	}

	bool ChooseForApp(const std::string& Storage, const std::string& App, const std::string& Choice, std::vector<std::string>& Changed, std::string& ErrorText)
	{
		try
		{
			FRuntime& Runtime = TheRuntime();
			std::unique_lock<std::shared_mutex> const Lock(Runtime.Mutex);
			if (Runtime.OpenDatabase() != nullptr)
			{
				throw FError("close the database first: a choice is read when it is opened");
			}
			if (Storage.empty())
			{
				throw FError("name the database the choice is kept in");
			}
			const std::unique_ptr<IStore> Store = MakeStore(Storage);
			const FStoredApps Stored = ReadStoredApps(*Store);
			const FAppLibraries::FWeak* const Weak = Runtime.Libraries.FindWeak(App);
			const std::string AppName = (Weak != nullptr) ? Weak->App : App;
			if (AppName == "base" || (!Stored.Installed.contains(AppName)))
			{
				throw FError(AppName == "base" ? "the base app always runs" : "app '" + AppName + "' is not installed in this database");
			}
			const std::map<std::string, std::string> Differ = ChangedChoices(Stored.Choices, ChoicesWith(Runtime, Stored, AppName, Choice));
			for (const auto& [Name, Value] : Differ)
			{
				Changed.push_back(Name);
			}
			KeepChoices(*Store, Differ);
			return true;
		}
		catch (const std::exception& Exception)
		{
			ErrorText = Exception.what();
			return false;
		}
	}

	bool RunWeak(const std::string& Name, std::string& ErrorText)
	{
		try
		{
			FRuntime& Runtime = TheRuntime();
			const std::scoped_lock<std::timed_mutex> Mine(Runtime.ClassesChange);
			std::unique_lock<std::shared_mutex> const Lock(Runtime.Mutex);
			const FAppLibraries::FWeak* const Weak = Runtime.Libraries.FindWeak(Name);
			if ((Weak == nullptr) || Weak->bRuns)
			{
				throw FError("there is no library '" + Name + "' that was refused for the protections it was built without");
			}
			// The choice is stored first: a library that runs without it would be gone at the next
			// start, and with it whatever was installed from it meanwhile.
			const std::string App = Weak->App;
			const std::string Path = Weak->Path;
			const std::string Choice = WeakChoice(Weak->Missing);
			const std::string File = Utf8Of(PathFrom(Path).stem());
			KeepChoices(Runtime.OwningDatabase().Connections.LiveSchema(), {{App, Choice}});
			if (std::string WithPath; !Runtime.Libraries.Mount(Path, WithPath, true))
			{ // its file went away, or it is not the one that was looked at, or not allowed any more
				KeepChoices(Runtime.OwningDatabase().Connections.LiveSchema(), {{App, std::string()}});
				std::cerr << "strata server: not mounted: " << WithPath << "\n";
				ErrorText = "'" + Name + "' is not taken: " + Runtime.Libraries.Refused().at(File).Why; // without its path, which is not the asker's business
				return false;
			}
			return true;
		}
		catch (const std::exception& Exception)
		{
			ErrorText = Exception.what();
			return false;
		}
	}

} // namespace Strata::Host
