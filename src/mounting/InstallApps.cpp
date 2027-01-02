// Installing apps and upgrading them while requests run: each request goes on with the classes it began with, and the next
// one gets the new ones.
#include "basics/AppsChanged.h"
#include "Strata/Sdk.h"
#include "models/Definitions.h"
#include "mounting/AppOrder.h"
#include "mounting/AppProblems.h"
#include "mounting/Apps.h"
#include "mounting/AppsTurn.h"
#include "mounting/DeclareHooks.h"
#include "mounting/Runtime.h"
#include "storage/Store.h"

#include "Strata/Host.h"

#include <algorithm>
#include <cstddef>
#include <exception>
#include <format>
#include <iterator>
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
		// What went wrong, for whoever installs: a rule that records already there break is named, as the app declares it.
		std::string SaidToInstaller(const std::exception& Exception)
		{
			const auto* const Refusal = dynamic_cast<const FStoreRefusal*>(&Exception);
			return (Refusal != nullptr) && !Refusal->Rule.empty() ? std::string(Exception.what()) + " (the rule '" + Refusal->Rule + "')" : Exception.what();
		}

		// The apps to set up when `Name` joins those of `Want`: with it whatever it needs. Throws FError.
		void AddWithNeeds(const FMountedApps& Apps, const FDatabase& Database, const std::string& Name, std::set<std::string>& Want)
		{
			const FAppDef* const App = Apps.Find(Name);
			if (App == nullptr)
			{
				throw FError("app '" + Name + "' is not mounted");
			}
			if (Database.Off.contains(Name))
			{
				throw FError("app '" + Name + "' is switched off: bring it back with strata apps check --on " + Name);
			}
			Want.insert(Name);
			for (const std::string& NeededApp : App->Depends)
			{
				if (Apps.Find(NeededApp) == nullptr)
				{
					throw FError(std::format("app '{}' depends on '{}', which is not mounted", Name, NeededApp));
				}
				if (!Want.contains(NeededApp))
				{
					AddWithNeeds(Apps, Database, NeededApp, Want);
				}
			}
		}

		// A library built against another major version of an app it needs is not set up. Throws FError.
		void RefuseBreaks(const FMountedApps& Apps, const std::set<std::string>& Names)
		{
			std::vector<FAppProblem> Built;
			for (const std::string& Name : Names)
			{
				BuildProblems(Apps, *Apps.Find(Name), {}, Built);
			}
			for (const FAppProblem& Found : Built)
			{
				if (Found.Kind == FAppProblem::Error)
				{
					throw FError(Found.Text);
				}
			}
		}

		// The apps of `Want` that are not in `Before`.
		std::set<std::string> JoiningApps(const std::set<std::string>& Want, const std::set<std::string>& Before)
		{
			std::set<std::string> Out;
			std::ranges::set_difference(Want, Before, std::inserter(Out, Out.end()));
			return Out;
		}
	} // namespace

	bool Install(const std::vector<std::string>& Names, std::string& ErrorText)
	{
		try
		{
			FRuntime& Runtime = TheRuntime();
			const std::scoped_lock<std::timed_mutex> Mine(Runtime.ClassesChange);
			FDatabase& Database = Runtime.OwningDatabase();
			const FAppsTurn Turn(Database.Connections); // another server of the database does not change its apps meanwhile
			std::unique_lock<std::shared_mutex> const Lock(Runtime.Mutex);
			RefuseIfOthersChanged(Runtime, Database);
			std::set<std::string> Want = Database.Installed;
			const std::set<std::string> Before = Database.Installed;
			const FGiven Given = Database.Given;
			const std::shared_ptr<FRegistry> ClassesBefore = Database.ModelRegistry;
			for (const std::string& Name : Names)
			{
				AddWithNeeds(Runtime.Apps, Database, Name, Want);
			}
			FSync What;
			What.Fresh = JoiningApps(Want, Before);
			RefuseBreaks(Runtime.Apps, What.Fresh);
			What.Before = ClassesBefore.get();
			What.bReady = true;
			FColumnWork Columns;
			try
			{
				Database.Rebuild(Want, Columns);
				SyncApps(Database, Turn, SetUpOrder(Runtime, Want), What, Columns); // the new apps' data files and hooks
			}
			catch (...)
			{
				Database.GoBack(Before, Given, *ClassesBefore, Columns.Moved); // the app does not stay half installed
				throw;
			}
			AskAfterSetUp(Database, Turn, SetUpOrder(Runtime, Want));
			AppsChanged::Tell(); // the others look once what changed is in the database (571)
			return true;
		}
		catch (const std::exception& Exception)
		{
			ErrorText = SaidToInstaller(Exception);
			return false;
		}
	}

	namespace
	{
		// The apps to upgrade with these: the installed ones that inherit one of them, whether a newer version of them waits or
		// not, and of those with a newer version waiting the ones the new versions need, with what inherits those.
		std::set<std::string> WithTakenAlong(const FMountedApps& Apps, const std::set<std::string>& Installed, const std::vector<std::string>& Names)
		{
			std::set<std::string> Out = WithInheriting(Apps, std::set<std::string>(Names.begin(), Names.end()), Installed);
			const auto Needs = [&](const std::string& App, const std::string& Other)
			{
				const auto Waits = Apps.Newer().find(App);
				const FAppDef& Definition = *(Waits == Apps.Newer().end() ? Apps.Find(App) : Waits->second);
				return std::ranges::find(Definition.Depends, Other) != Definition.Depends.end();
			};
			for (size_t Had = 0; Had != Out.size();)
			{
				Had = Out.size();
				for (const auto& [App, Newer] : Apps.Newer())
				{
					if ((Installed.contains(App)) && std::ranges::any_of(Out, [&](const std::string& Other) // untested (without "Installed): a newer version waits for an app that is installed or switched off, and a switched-off one keeps its library until it is switched on
					{ return Needs(Other, App); }))
					{
						Out.insert(App);
					}
				}
				Out = WithInheriting(Apps, Out, Installed);
			}
			return Out;
		}

		// The apps in `Was` have a newer library now: the database gets their new classes, and then their steps and data.
		// `Columns` gets what was begun with columns, also when this throws.
		void SetUpNewer(const FRuntime& Runtime, FDatabase& Database, const FAppsTurn& Turn, const std::map<std::string, const FAppDef*>& Was, FSync What, FColumnWork& Columns)
		{
			const std::set<std::string> Before = Database.Installed;
			std::set<std::string> Want = Before;
			for (const auto& [Name, Older] : Was)
			{
				AddWithNeeds(Runtime.Apps, Database, Name, Want);
			}
			RefuseBreaks(Runtime.Apps, Want);       // the apps that were built against the older version, too
			What.Fresh = JoiningApps(Want, Before); // installed along: what the new version has come to need
			What.bReady = true;
			Database.Rebuild(Want, Columns);
			SyncApps(Database, Turn, SetUpOrder(Runtime, Want), What, Columns);
		}
	} // namespace

	bool Upgrade(const std::vector<std::string>& Names, std::string& ErrorText)
	{
		try
		{
			FRuntime& Runtime = TheRuntime();
			const std::scoped_lock<std::timed_mutex> Mine(Runtime.ClassesChange);
			FDatabase& Database = Runtime.OwningDatabase();
			const FAppsTurn Turn(Database.Connections); // as in Install
			std::unique_lock<std::shared_mutex> const Lock(Runtime.Mutex);
			RefuseIfOthersChanged(Runtime, Database);
			for (const std::string& Name : Names)
			{
				if (!Database.Installed.contains(Name))
				{
					throw FError("app '" + Name + "' is not installed");
				}
			}
			const std::set<std::string> Before = Database.Installed;
			FSync What;
			What.Upgrade = WithTakenAlong(Runtime.Apps, Before, Names);
			const std::map<std::string, const FAppDef*> Was = Runtime.Apps.TakeAllNewer(What.Upgrade);
			if (Was.empty()) // untested (never so): the same is then done the longer way
			{                // the same libraries: no field is new, so no column is filled with its default (F44)
				const std::shared_ptr<FRegistry> Same = Database.ModelRegistry;
				What.Before = Same.get();
				What.bBeforeIsNow = true;
				SyncApps(Database, Turn, SetUpOrder(Runtime, Before), What, {});
				AskAfterSetUp(Database, Turn, SetUpOrder(Runtime, Before));
				AppsChanged::Tell(); // the others look once what changed is in the database (571)
				return true;
			}
			const std::shared_ptr<FRegistry> ClassesBefore = Database.ModelRegistry;
			const FGiven Given = Database.Given;
			What.Before = ClassesBefore.get();
			FColumnWork Columns;
			try
			{
				SetUpNewer(Runtime, Database, Turn, Was, What, Columns);
			}
			catch (...)
			{ // the older libraries go on; the newer ones still wait
				for (const auto& [Name, Older] : Was)
				{
					Runtime.Apps.PutBack(Name, Older);
				}
				Database.GoBack(Before, Given, *ClassesBefore, Columns.Moved);
				throw;
			}
			AskAfterSetUp(Database, Turn, SetUpOrder(Runtime, Database.Installed));
			AppsChanged::Tell(); // the others look once what changed is in the database (571)
			return true;
		}
		catch (const std::exception& Exception)
		{
			ErrorText = SaidToInstaller(Exception);
			return false;
		}
	}

} // namespace Strata::Host
