// A server takes up a change of apps that another server of the same database made: the database says which apps are
// installed and at which version, and this server's classes, tables of column kinds and menus follow it (problem 318).
#include "mounting/AppProblems.h"
#include "mounting/Runtime.h"
#include "mounting/StoredApps.h"

#include "Strata/Host.h"

#include <map>
#include <mutex>

namespace Strata::Host
{
	using namespace Strata::Core;

	namespace
	{

		// The apps the database says this server should run: those installed, less those its admin switched off.
		std::set<std::string> AppsToRun(const FStoredApps& Stored, const std::set<std::string>& Off)
		{
			std::set<std::string> Want{"base"};
			for (const std::string& Name : Stored.Installed)
			{
				if (!Off.count(Name))
				{
					Want.insert(Name);
				}
			}
			return Want;
		}

		// An app another server upgraded: the newer library waiting here takes over, and what it took over from is put
		// in `Was` at once (so that a throw half way through leaves nothing unnoted). Throws when this server has none at
		// the version the database was set up with: an older one must not write to what the newer one made.
		bool TakeUpgraded(FMountedApps& Apps, const FStoredApps& Stored, const std::set<std::string>& Want, std::map<std::string, const FAppDef*>& Was)
		{
			bool bTook = false;
			for (const std::string& Name : Want)
			{
				const auto Version = Stored.Versions.find(Name);
				const std::string StoredVersion = Version == Stored.Versions.end() ? std::string() : Version->second;
				const FAppDef* const Running = Apps.Find(Name);
				if (StoredVersion.empty() || !Running || Running->Version == StoredVersion) // none here: Rebuild says so
				{
					continue;
				}
				const auto Waiting = Apps.Newer().find(Name);
				if (Waiting == Apps.Newer().end() || Waiting->second->Version != StoredVersion)
				{
					throw FError("app '" + Name + "' is at version " + StoredVersion + " in the database, and this server has " + Running->Version +
					             ": put that version's library in its apps folder, or start this server again");
				}
				Was[Name] = Apps.TakeNewer(Name);
				bTook = true;
			}
			return bTook;
		}

	} // namespace

	bool FollowStoredApps(std::string& ErrorText)
	{
		try
		{
			FRuntime& Runtime = TheRuntime();
			std::unique_lock Lock(Runtime.Mutex);
			FDatabase* const Database = Runtime.OpenDatabase();
			if (!Database)
			{
				return true;
			}
			const FStoredApps Stored = ReadStoredApps(Database->Connections.LiveSchema());
			const std::set<std::string> Want = AppsToRun(Stored, Database->Off);
			std::vector<std::string> Errors;
			Runtime.Libraries.LookAgain(Errors); // a newer library put beside this server for the upgrade
			// review: following an upgrade takes the newer library without running its steps; the server that upgraded ran them
			std::map<std::string, const FAppDef*> Was;
			try
			{
				if (!TakeUpgraded(Runtime.Apps, Stored, Want, Was) && Want == Database->Installed)
				{
					return true;
				}
				Database->Rebuild(Want);
			}
			catch (...)
			{ // the classes stay as they were, and so do the libraries: the newer ones wait, and the next look tries again
				for (const auto& [Name, Older] : Was)
				{
					Runtime.Apps.PutBack(Name, Older);
				}
				throw;
			}
			// untested: only a column of a table that went, read again through a connection kept from before, shows it
			Database->Connections.NoteTablesGone(); // its connections may hold the kinds of columns of tables that went
			return true;
		}
		catch (const std::exception& Exception)
		{
			ErrorText = Exception.what();
			return false;
		}
	}

} // namespace Strata::Host
