// Opening a database where its storage is, closing it, and the environments that work in it.
#include "Strata/Sdk.h"
#include "basics/AppsChanged.h"
#include "basics/OutsideText.h"
#include "mounting/AppBuilds.h"
#include "mounting/AppOrder.h"
#include "mounting/AppProblems.h"
#include "mounting/AppVersions.h"
#include "mounting/Apps.h"
#include "mounting/AppsTurn.h"
#include "mounting/DeclareHooks.h"
#include "mounting/Runtime.h"
#include "mounting/StoredApps.h"
#include "records/CurrentClasses.h"
#include "records/Environment.h"
#include "records/SavedWork.h"
#include "storage/PostgresReach.h"
#include <base/models/ir_notice.h>

#include <Strata/Base.h>

#include "Strata/Host.h"
#include "basics/MemoryLimits.h"
#include "basics/WorkMeasure.h"
#include "storage/Store.h"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <format>
#include <iostream>
#include <memory>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{

	std::unique_ptr<IStore> MakeStore(const std::string& Storage)
	{
		std::string Conninfo;
		std::string Schema;
		if (Storage == "memory")
		{
			return MakeMemoryStore();
		}
		if (Storage.starts_with("memory:") && Storage.size() > 7)
		{
			return MakeMemoryStore(Storage.substr(7));
		}
		if (ParsePostgres(Storage, Conninfo, Schema))
		{
			return MakePostgresStore(Conninfo, Schema);
		}
		throw FError(R"(unknown kind of storage (use "memory" or "postgres:<connection settings>"))");
	}

} // namespace Strata::Core

namespace Strata::Host
{

	using namespace Strata::Core;

	void FEnvDeleter::operator()(st_env* Env) const noexcept
	{
		const std::unique_ptr<Core::FEnv> Ending(Owner(Env)); // deleted as this returns
	}

	const st_host_api* Api()
	{
		TheRuntime(); // which fills them
		return &FRuntime::AppApi();
	}

	namespace
	{
		// The apps of `Want` that a start brings up to date by themselves, each said in the log: those of a newer version than the
		// database has, and those it has at this version from another build.
		std::set<std::string> MovedOn(const FRuntime& Runtime, const FStoredApps& Stored, const std::set<std::string>& Want, const std::set<std::string>& OtherBuild)
		{
			std::set<std::string> Out;
			for (const std::string& Name : Want)
			{
				const std::string Version = Stored.VersionOf(Name);
				const std::string Now = Runtime.Apps.Find(Name)->Version; // every app of Want is mounted, or the database was refused
				if (!Version.empty() && CompareVersions(Version, Now) < 0)
				{
					WriteToServerLog(std::format("app '{}' is brought from version {} to {} as the database opens", Name, Version, Now));
					Out.insert(Name);
				}
				else if (OtherBuild.contains(Name))
				{
					WriteToServerLog(std::format("app '{}' is brought from build {} of version {} to this server's build {} as the database opens", Name, Stored.Builds.at(Name), Now,
					                             BuildOf(*Runtime.Apps.Find(Name))));
					Out.insert(Name);
				}
			}
			return Out;
		}

		// The apps of `Want` that the database has at this version and that inherit one of `Upgraded`, which are said in the log:
		// they are set up again after it, as when it is upgraded by hand.
		std::set<std::string> TakenAlong(const FRuntime& Runtime, const FStoredApps& Stored, const std::set<std::string>& Want, const std::set<std::string>& Upgraded)
		{
			std::set<std::string> Out;
			for (const std::string& Name : WithInheriting(Runtime.Apps, Upgraded, Want))
			{
				if ((!Upgraded.contains(Name)) && !Stored.VersionOf(Name).empty()) // one with no version is new to the database, and set up as such
				{
					Out.insert(Name);
				}
			}
			if (!Out.empty())
			{
				WriteToServerLog("set up again as well, as what they inherit is brought up to date: " + AppsNamed(Out));
			}
			return Out;
		}

		// A database just opened with the apps `Want`, of which it had `Had` the last time: apps new to it get their data, and
		// apps whose version moved on, or whose build is another, are upgraded, with those that inherit them. Of the others, those
		// it has no build noted of only get it noted.
		void SyncOpened(const FRuntime& Runtime, FDatabase& Database, const FAppsTurn& Turn, const std::set<std::string>& Want, const FStoredApps& Stored, const std::set<std::string>& Had, const FColumnWork& Columns)
		{
			FSync What;
			for (const std::string& Name : Want)
			{
				// untested (without "!Had.empty()"; without "Name != "base""): in a new database every app is set up as new anyway, and base is in every list
				if (!Had.empty() && Name != "base" && (!Had.contains(Name)))
				{
					What.Fresh.insert(Name); // installed along: an installed app has come to need it
				}
			}
			const FBuildsNoted Builds = CompareBuilds(Runtime, Stored, Want);
			const std::set<std::string> Upgraded = MovedOn(Runtime, Stored, Want, Builds.Other);
			What.Again = Builds.Other;
			What.BuildUnnoted = Builds.Unnoted;
			for (const std::string& Name : TakenAlong(Runtime, Stored, Want, Upgraded))
			{
				What.Again.insert(Name);
				What.BuildUnnoted.erase(Name); // it gets it noted as it is set up
			}
			try
			{
				SyncApps(Database, Turn, SetUpOrder(Runtime, Want), What, Columns);
			}
			catch (const std::exception& Problem)
			{
				if (Upgraded.empty())
				{
					throw;
				}
				throw FError(AppsNamed(Upgraded) + " could not be brought up to date as the database opened, and the upgrade was taken back but for the new tables, " +
				             "columns and rules of the database, which stay until a server sets the apps up again: " + Problem.what());
			}
			if (Had.empty() || !What.Fresh.empty() || !What.Again.empty() || !Upgraded.empty()) // untested (always so): asked once more, and nothing is found to do
			{
				AskAfterSetUp(Database, Turn, SetUpOrder(Runtime, Want));
			}
			if (!What.BuildUnnoted.empty())
			{
				WriteToServerLog("the database noted no build of " + AppsNamed(What.BuildUnnoted) + " yet: this server's is noted, and nothing is set up again; " +
				                 "press Upgrade in Apps to bring the screens, menus and data up to date with this build");
			}
		}

		// Throws an FError with every problem that keeps the database shut.
		void RefuseErrors(const std::vector<FAppProblem>& Problems)
		{
			std::string Refused;
			for (const FAppProblem& Found : Problems)
			{
				Refused += Found.Kind == FAppProblem::Error ? "\n  " + Found.Text : "";
			}
			if (!Refused.empty())
			{
				throw FError("the database was not opened, because of its apps:" + Refused);
			}
		}
	} // namespace

	bool Open(const std::string& Storage, std::string& ErrorText)
	{
		try
		{
			FRuntime& Runtime = TheRuntime();
			const std::scoped_lock<std::timed_mutex> Mine(Runtime.ClassesChange);
			if (Runtime.OpenDatabase() != nullptr)
			{
				throw FError("the database is already open");
			}
			auto Fresh = std::make_unique<FDatabase>(MakeStore(Storage));
			// Another server of the database that brings its apps up to date is waited for, and what it did is read after it.
			FAppsTurn Turn(Fresh->Connections);
			std::unique_lock<std::shared_mutex> const Lock(Runtime.Mutex);
			// What it had installed last time, checked against the libraries mounted now: every problem is said at once.
			// The connection may have waited for hours for its turn, and been dropped meanwhile.
			FStoredApps Stored = ReadStoredApps(Fresh->Connections.LiveSchema());
			Runtime.Libraries.MountAccepted(Stored);
			const std::set<std::string> Had = Stored.Installed;
			RefuseErrors(StartProblems(Runtime, Stored, Fresh->Off));
			const std::set<std::string> Want = AppsToRun(Stored, Fresh->Off);
			FColumnWork Columns;
			Fresh->Rebuild(Want, Columns);
			Runtime.UseDatabase(std::move(Fresh));
			try
			{
				SyncOpened(Runtime, *Runtime.OpenDatabase(), Turn, Want, Stored, Had, Columns);
				AppsChanged::Tell(); // the others look once what changed is in the database (571)
				// untested: left out, the turn ends as its connection closes, and the first request opens one of its own: only slower
				Turn.GiveBack(Runtime.OpenDatabase()->Connections); // its connection serves the first request
			}
			catch (...)
			{
				Runtime.UseDatabase(nullptr); // before the turn ends: its connection is not given to a database that is gone
				throw;
			}
			return true;
		}
		catch (const std::exception& Exception)
		{
			ErrorText = Exception.what();
			// untested: what a PgBouncer says, which the tests do not run
			if (Strata::HasPart(ErrorText, "query_wait_timeout"))
			{
				// untested: as above
				ErrorText += " (a PgBouncer pool of one connection cannot hold the turn to change the apps and do that work beside it: give the database at least two)";
			}
			return false;
		}
	}

	bool Close(std::string& ErrorText)
	{
		FRuntime& Runtime = TheRuntime();
		const std::scoped_lock<std::timed_mutex> Mine(Runtime.ClassesChange);
		std::unique_lock<std::shared_mutex> const Lock(Runtime.Mutex);
		if (Runtime.OpenDatabase() == nullptr)
		{
			ErrorText = "the database is not open";
			return false;
		}
		if (Runtime.OpenDatabase()->HasOpenEnvironments())
		{
			ErrorText = "the database still has open environments";
			return false;
		}
		Runtime.UseDatabase(nullptr);
		return true;
	}

	namespace
	{
		// Many threads may open environments at once; each environment is then used by one thread at a time.
		FEnvPtr NewEnvFor(const FPrincipal& Who)
		{
			FRuntime& Runtime = TheRuntime();
			std::unique_ptr<Core::FEnv> Made;
			{
				std::shared_lock<std::shared_mutex> const Lock(Runtime.Mutex);
				Made = std::make_unique<Core::FEnv>(&Runtime.OwningDatabase()); // refused while none is open
			}
			Made->SetWho(Who);
			return FEnvPtr(&Made.release()->Abi);
		}
	} // namespace

	FEnvPtr NewEnv()
	{
		return NewEnvFor(FPrincipal{});
	}

	FEnvPtr NewEnvAs(st_id Uid)
	{
		if (Uid < 2)
		{
			throw FError("an environment for user " + std::to_string(Uid) + " is refused: user 1 is the system, which never logs in (use NewEnv), and 0 is no one");
		}
		return NewEnvFor(FPrincipal{.Uid = Uid, .bSystem = false});
	}

	void SetMemoryLimit(size_t Megabytes) noexcept
	{
		GMemoryLimit.store(Megabytes * 1024 * 1024);
	}

	void NoteForOperator(std::string_view Kind, std::string_view Key, std::string_view Text)
	{
		try
		{
			const FWorkMeasure Own;   // not a part of the work it tells of, which may have used up all it may
			const FBesideWork Beside; // nor of what is done again, or is not, as a part of it was saved
			FEnvPtr const Handle = NewEnv();
			Owner(Handle.get())->Transaction.GoOnWithAnyClasses(); // a notice is kept whoever changed the apps: it may be about that
			const Strata::FEnv Env(Handle.get());
			Base::NoteForOperator(Env, Kind, Key, Text);
			Env.Commit();
		}
		catch (const std::exception& Exception)
		{ // untested: the database went away, which is likely what the notice was about
			std::cerr << "strata: a notice for the operator could not be written down: " << ForLog(Exception) << "\n";
		}
	}

	namespace
	{
		int64_t DeleteForgotten(int64_t OlderThanSeconds)
		{
			FEnvPtr const Handle = NewEnv();
			const Strata::FEnv Env(Handle.get());
			std::vector<std::string> Names;
			for (const auto& Model : Owner(Handle.get())->ModelRegistry->AllModels())
			{
				if (Model->bTransient && !Model->bAbstract && Model->CreateDateSlot >= 0)
				{
					Names.push_back(Model->NameText);
				}
			}
			int64_t Gone = 0;
			const FDatetimeValue Before = Now().AddSeconds(-static_cast<double>(OlderThanSeconds));
			for (const std::string& Name : Names)
			{
				Env[Name].ForEachBatch(FDomain{{.Field = "create_date", .OperatorCode = ST_LT, .Value = FValue(Before)}}.WithArchived(), 1000, [&Gone](const FRecordset& Old)
				{
					Gone += Old.Num();
					Base::Unlink(Old);
				});
			}
			Env.Commit();
			return Gone;
		}
	} // namespace

	int64_t Vacuum(int64_t OlderThanSeconds)
	{
		int64_t Gone = 0;
		AskWithCurrentClasses([&]
		{ Gone = DeleteForgotten(OlderThanSeconds); });
		return Gone;
	}

} // namespace Strata::Host
