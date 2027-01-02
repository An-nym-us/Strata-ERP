// A server takes up a change of apps that another server of the same database made: the database says which apps are
// installed and at which version, and this server's classes, tables of column kinds and menus follow it (problem 318).
#include "mounting/AppBuilds.h"
#include "Strata/Sdk.h"
#include "models/Definitions.h"
#include "mounting/AppProblems.h"
#include "mounting/AppsTurn.h"
#include "mounting/Runtime.h"
#include "mounting/StoredApps.h"

#include "records/Connections.h"
#include "records/Database.h"
#include "storage/Store.h"

#include "Strata/Host.h"

#include <chrono>
#include <cstdint>
#include <exception>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		constexpr std::chrono::seconds FollowerWaits{2}; // for the turn: others may be taking the same change up
		constexpr int LookWaits = 1000;                  // milliseconds, for a table another transaction has to itself

		// The library this server has of an app at a version, the running one or a newer one that waits; none when it has none.
		const FAppDef* LibraryAt(const FMountedApps& Apps, const std::string& Name, const std::string& Version)
		{
			const FAppDef* const Running = Apps.Find(Name);
			if ((Running != nullptr) && (Version.empty() || Running->Version == Version)) // a version the database does not know is no upgrade
			{
				return Running;
			}
			const auto Waiting = Apps.Newer().find(Name);
			return Waiting != Apps.Newer().end() && Waiting->second->Version == Version ? Waiting->second : nullptr;
		}

		// Why this server cannot run the apps as the database has them; "" when it can. `bLibrary`: for want of a library.
		// Older or other classes must not write to what the ones the database was set up with made, nor be built upon.
		std::string WhyNotFollowed(const FMountedApps& Apps, const FStoredApps& Stored, const std::set<std::string>& Want, bool& bLibrary)
		{
			std::set<std::string> OtherBuild;
			for (const std::string& Name : Want)
			{
				const std::string Version = Stored.VersionOf(Name);
				const FAppDef* const Library = LibraryAt(Apps, Name, Version);
				if (Library == nullptr)
				{
					bLibrary = true;
					const FAppDef* const Running = Apps.Find(Name);
					return "app '" + Name + "' is " + (Version.empty() ? "installed" : "at version " + Version) + " in the database, and this server has " +
					       ((Running != nullptr) ? Running->Version : "no library of it") + ": put that version's library in its apps folder, or start this server again";
				}
				const auto Noted = Stored.Builds.find(Name);
				if (Library->Version == Version && Noted != Stored.Builds.end() && Noted->second != BuildOf(*Library))
				{
					OtherBuild.insert(Name);
				}
			}
			return OtherBuild.empty() ? std::string() : OtherBuildsHere(OtherBuild) + " than another server of the database set it up with since: start this server again";
		}

		// Whether the database has the apps otherwise than this server runs them.
		bool LooksOther(const FRuntime& Runtime, const FDatabase& Database, const FStoredApps& Stored)
		{
			return OtherAppsStored(Runtime, Database, Stored) || !CompareBuilds(Runtime, Stored, Database.Installed).Other.empty();
		}

		FAppsLook LookOnce(bool& bLibrary)
		{
			FRuntime& Runtime = TheRuntime();
			const std::shared_lock<std::shared_mutex> Lock(Runtime.Mutex);
			FDatabase* const Database = Runtime.OpenDatabase();
			FAppsLook Look;
			if (Database == nullptr)
			{
				return Look;
			}
			uint64_t TablesThen = 0;
			std::unique_ptr<IStore> Reader = Database->Connections.Take(TablesThen);
			Database->Connections.Begin(Reader, TablesThen, EClassesShare::Beside); // it is not to wait for a change that goes on
			Reader->LimitLockWait(LookWaits);                                       // also not for one that has the classes alone
			try
			{
				const FStoredApps Stored = ReadStoredApps(*Reader);
				Look.bOther = LooksOther(Runtime, *Database, Stored);
				if (Look.bOther)
				{
					Look.bTurnHeld = !Reader->KeyHolder(TurnKey(*Reader)).empty();
					Look.WhyNot = WhyNotFollowed(Runtime.Apps, Stored, AppsToRun(Stored, Database->Off), bLibrary);
				}
			}
			catch (const FStoreRefusal& Refusal)
			{
				if (Refusal.Kind != "55P03") // untested (never so): nothing else refuses what only reads
				{
					throw;
				}
				Look.bOther = Look.bTurnHeld = true; // somebody changes the classes now: what they are is known in a moment
			}
			Reader->Rollback();
			// untested: left out, the connection is closed, which is only slower for the request that needs one next
			Database->Connections.GiveBack(std::move(Reader), TablesThen);
			return Look;
		}

	} // namespace

	FAppsLook LookAtStoredApps()
	{
		bool bLibrary = false;
		FAppsLook Look = LookOnce(bLibrary);
		if (bLibrary)
		{
			std::vector<std::string> Errors; // each is in the list of apps too, as a refused library
			Host::LookAgain(Errors);
			Look = LookOnce(bLibrary);
		}
		return Look;
	}

	void NoteLeftBehind(bool bLeftBehind)
	{
		FRuntime& Runtime = TheRuntime();
		const std::shared_lock<std::shared_mutex> Lock(Runtime.Mutex); // that the database is not closed meanwhile
		if (FDatabase* const Database = Runtime.OpenDatabase())
		{
			Database->bLeftBehind = bLeftBehind;
		}
	}

	bool IsLeftBehind()
	{
		FRuntime& Runtime = TheRuntime();
		const std::shared_lock<std::shared_mutex> Lock(Runtime.Mutex); // as above
		const FDatabase* const Database = Runtime.OpenDatabase();
		return (Database != nullptr) && Database->bLeftBehind;
	}

	namespace
	{

		// The newer libraries that wait here at the versions the database has take over, all of them or none when it throws.
		// Gives what each took over from.
		std::map<std::string, const FAppDef*> TakeUpgraded(FMountedApps& Apps, const FStoredApps& Stored, const std::set<std::string>& Want)
		{
			std::set<std::string> Upgraded;
			for (const std::string& Name : Want)
			{
				if (LibraryAt(Apps, Name, Stored.VersionOf(Name)) != Apps.Find(Name))
				{
					Upgraded.insert(Name);
				}
			}
			return Apps.TakeAllNewer(Upgraded);
		}

		// Works with the apps the database has, whose libraries are here.
		// review: following an upgrade takes the newer library without running its steps; the server that upgraded ran them
		void TakeUp(FRuntime& Runtime, FDatabase& Database, const FStoredApps& Stored, const std::set<std::string>& Want)
		{
			const std::map<std::string, const FAppDef*> Was = TakeUpgraded(Runtime.Apps, Stored, Want);
			try
			{
				Database.Follow(Want);
			}
			catch (...)
			{ // the classes stay as they were, and so do the libraries: the newer ones wait, and the next look tries again
				for (const auto& [Name, Older] : Was)
				{
					Runtime.Apps.PutBack(Name, Older);
				}
				Database.ForgetPlans(); // untested: the tables are others all the same, and no transaction begins with these classes
				throw;
			}
		}

	} // namespace

} // namespace Strata::Core

namespace Strata::Host
{
	using namespace Strata::Core;

	bool FollowStoredApps(std::string& ErrorText)
	{
		try
		{
			FRuntime& Runtime = TheRuntime();
			if (!LookAtStoredApps().bOther)
			{
				return true;
			}
			const std::unique_lock<std::timed_mutex> Mine(Runtime.ClassesChange, FollowerWaits);
			FDatabase* const Database = Mine.owns_lock() ? Runtime.OpenDatabase() : nullptr;
			if (Database == nullptr)
			{
				return true; // closed since; or the classes are being changed here, and the next look says whether that left anything
			}
			// In its turn: a server that changes the apps now has them half changed, and says another thing when it is done.
			const FTurnPatience Patience(FollowerWaits);
			const FAppsTurn Turn(Database->Connections);
			std::unique_lock<std::shared_mutex> const Lock(Runtime.Mutex);
			const FStoredApps Stored = ReadStoredApps(Database->Connections.LiveSchema());
			if (!LooksOther(Runtime, *Database, Stored))
			{
				return true; // untested: taken back since the look above
			}
			const std::set<std::string> Want = AppsToRun(Stored, Database->Off);
			bool bLibrary = false;
			if (const std::string WhyNot = WhyNotFollowed(Runtime.Apps, Stored, Want, bLibrary); !WhyNot.empty())
			{
				throw FError(WhyNot);
			}
			TakeUp(Runtime, *Database, Stored, Want);
			return true;
		}
		catch (const FTurnTaken&)
		{
			return true; // left to the next look
		}
		catch (const std::exception& Exception)
		{
			ErrorText = Exception.what();
			return false;
		}
	}

} // namespace Strata::Host
