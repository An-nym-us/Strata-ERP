// The turn to change a database's apps (AppsTurn.h), and the checks of what the database says once a server holds it.
#include "mounting/AppsTurn.h"
#include "Strata/Sdk.h"
#include "basics/WithoutThrowing.h"
#include "models/Registry.h"
#include "mounting/AppBuilds.h"
#include "mounting/AppVersions.h"
#include "mounting/Runtime.h"
#include "mounting/StoredApps.h"
#include "records/Connections.h"
#include "records/Database.h"
#include "records/Environment.h"
#include "records/SavedWork.h"
#include "storage/PostgresConnection.h"
#include "storage/Store.h"

#include <chrono>
#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <utility>

namespace Strata::Core
{

	const char* FTurnTaken::what() const noexcept
	{
		return FError::what();
	}

	namespace
	{

		using FClock = std::chrono::steady_clock;

		constexpr auto TriedAgainAfter = std::chrono::milliseconds(200); // between two tries for the turn
		constexpr auto FirstSaidAfter = std::chrono::seconds(3);         // of waiting, before the log says so
		constexpr auto SaidAgainAfter = std::chrono::seconds(60);

		// "held by strata:acme (process 4242, connected since ...)", as far as the database tells.
		std::string HeldBy(IStore& Store, const std::string& Key)
		{
			const std::string Holder = Store.KeyHolder(Key);
			return Holder.empty() ? "held by another server" : "held by " + Holder;
		}

		// How long this thread waits for the turn, in the clock's own unit: the most a coarser one holds is too much for it.
		thread_local FClock::duration GPatience = FClock::duration::max();

	} // namespace

	FTurnPatience::FTurnPatience(std::chrono::milliseconds AtMost) noexcept
	{
		GPatience = AtMost;
	}

	FTurnPatience::~FTurnPatience()
	{
		GPatience = FClock::duration::max();
	}

	// Every database and schema has a turn of its own.
	std::string TurnKey(IStore& Store)
	{
		return "strata: the apps of " + Store.Fingerprint();
	}

	// review: a waiting server holds no connection of the database between tries; the one that holds the turn holds one, and
	// works on another, so a PgBouncer pool of one connection stops it until PgBouncer's query_wait_timeout (README)
	FAppsTurn::FAppsTurn(FConnections& Connections)
		: Holder(Connections.Take(TablesThen))
	{
		Connections.Begin(Holder, TablesThen, EClassesShare::Beside); // a connection the database server dropped meanwhile is made again
		const std::string Key = TurnKey(*Holder);
		const FClock::time_point Began = FClock::now();
		FClock::time_point SayAt = Began + FirstSaidAfter;
		while (!Holder->TakeKeyIfFree(Key))
		{
			Holder->Rollback();                     // the connection is free until the next try
			if (FClock::now() - Began >= GPatience) // untested (>= as >): a moment later does not matter
			{
				Connections.GiveBack(std::move(Holder), TablesThen); // untested: left out, it is closed, which is only slower for the next request
				throw FTurnTaken("another server of this database is changing its apps now, so nothing was done here: try again in a moment");
			}
			if (FClock::now() >= SayAt) // untested (>= as >): a moment later does not matter
			{
				const auto Waited = std::chrono::duration_cast<std::chrono::seconds>(FClock::now() - Began).count();
				WriteToServerLog("waiting " + std::to_string(Waited) + " s for the turn to change the apps of the database, " + HeldBy(*Holder, Key));
				SayAt = FClock::now() + SaidAgainAfter;
			}
			// untested: without the pause it only asks the database more often
			std::this_thread::sleep_for(TriedAgainAfter);
			Connections.Begin(Holder, TablesThen, EClassesShare::Beside);
		}
		Holder->LiftTimeLimits(); // the work takes as long as it takes, and the turn lasts as long
	}

	FAppsTurn::~FAppsTurn() = default; // a connection not given back is closed, and its turn with it

	void FAppsTurn::GiveBack(FConnections& Connections)
	{
		Holder->Rollback(); // nothing was written in it: it only held the turn
		// untested: left out, the connection is closed with this, which is only slower for the request that needs one next
		Connections.GiveBack(std::move(Holder), TablesThen);
	}

	// review: between this and the commit that follows, the turn can still be lost for a moment
	void FAppsTurn::RequireHeld() const
	{
		bool bHeld = false;
		try
		{
			bHeld = Holder->TakeKeyIfFree(TurnKey(*Holder)); // taken once more by the transaction that has it
		}
		catch (const FError&)
		{
			TellInLog("asking whether this server still has the turn to change the apps");
		}
		if (!bHeld)
		{
			throw FError("the database closed the connection that kept other servers from changing the apps meanwhile, so nothing was changed: try again");
		}
	}

	bool OtherAppsStored(const FRuntime& Runtime, const FDatabase& Database, const FStoredApps& Stored)
	{
		// The number says every change made by a server that knows of it; the rest is for one of an older build, or made by hand.
		bool bOther = Stored.ClassesNumber != RequirePointed(Database.ModelRegistry.get()).NumberInDatabase() || AppsToRun(Stored, Database.Off) != Database.Installed;
		for (const std::string& Name : Database.Installed)
		{
			// Newer in the database: another server upgraded it (older: this server is to upgrade it). Every app installed
			// here is mounted.
			bOther = bOther || CompareVersions(Stored.VersionOf(Name), Runtime.Apps.Find(Name)->Version) > 0;
		}
		return bOther;
	}

	void RefuseIfOthersChanged(const FRuntime& Runtime, FDatabase& Database)
	{
		// Not on the connection that holds the turn: its transaction would keep the tables it reads from being changed by the
		// very work the turn is for (an app may add a field to them).
		const FStoredApps Stored = ReadStoredApps(Database.Connections.LiveSchema());
		if (OtherAppsStored(Runtime, Database, Stored))
		{
			throw FError("another server of this database changed its apps a moment ago: this server takes that up within half a minute, try again then");
		}
		const std::set<std::string> Other = CompareBuilds(Runtime, Stored, Database.Installed).Other;
		if (!Other.empty())
		{
			throw FError(OtherBuildsHere(Other) + " than another server set the database up with: start this server again first, which brings it to this build");
		}
	}

	namespace
	{
		// Longer than PostgreSQL takes to find out that whoever sent a transaction is gone (the keepalives of FPostgresConnection).
		constexpr int LongestWaitForTheLost = 20000;

		// Whether the change that got `Number` was saved, where the connection broke before it said so. False also when nobody
		// answers that: the classes of before then stay, and no transaction begins with them should it have been saved.
		// review: the number is only read once the lost transaction has ended: writing the row it wrote waits for that
		bool WasSavedAfterAll(FConnections& Connections, int64_t Number) noexcept
		{
			bool bSaved = false; // untested (from here on): no test breaks a connection while a commit is under way
			WithoutThrowing("asking whether a change of apps was saved, as the connection broke", [&]
			{
				const FConnectionTurn Beyond = Connections.TakeTurn(true);
				uint64_t TablesThen = 0;
				std::unique_ptr<IStore> Asked = Connections.Take(TablesThen);
				Connections.Begin(Asked, TablesThen, EClassesShare::Beside);
				Asked->LimitLockWait(LongestWaitForTheLost);
				Asked->NewClassesNumber(""); // taken back at once
				Asked->Rollback();
				bSaved = Asked->ClassesNumberNow() == Number; });
			return bSaved;
		}
	} // namespace

	void SaveChangeOfApps(const FAppsTurn& Turn, FEnv& Env, FRegistry& Classes, int64_t Number)
	{
		Turn.RequireHeld();
		const int64_t Before = Classes.NumberInDatabase();
		Classes.NoteNumberInDatabase(Number);
		try
		{
			Env.Commit();
		}
		catch (const std::exception& Problem)
		{
			const auto* const Said = dynamic_cast<const FError*>(&Problem);
			FDatabase& Database = RequirePointed(Env.OwningDatabase);
			if (Said == nullptr || !IsConnectionLost(*Said) || Number == Before || !WasSavedAfterAll(Database.Connections, Number)) // untested (but for the first two): as above
			{
				Classes.NoteNumberInDatabase(Before);
				throw;
			}
			Database.ForgetPlans(); // untested (from here on): as above
			WriteToServerLog("the connection broke as a change of apps was saved: the database has it, and this server goes on with it");
		}
		if (Number != Before)
		{
			FWholeWork::NoteSaved(); // also where not one record says it
		}
	}

	void WriteToServerLog(const std::string& Line)
	{
		std::cerr << "strata: " + Line + "\n"
				  << std::flush; // one piece, so that lines of two threads do not run into each other
	}

	std::string AppsNamed(const std::set<std::string>& Names)
	{
		std::string Out = Names.size() == 1 ? "app " : "apps ";
		for (const std::string& Name : Names)
		{
			Out += (Out.back() == ' ' ? "'" : ", '") + Name + "'";
		}
		return Out;
	}

	std::string OtherBuildsHere(const std::set<std::string>& Names)
	{
		return AppsNamed(Names) + " of this server " + (Names.size() == 1 ? "is another build" : "are other builds");
	}

} // namespace Strata::Core
