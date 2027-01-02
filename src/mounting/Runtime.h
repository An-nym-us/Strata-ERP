// The process and its database: the apps mounted, the functions they call, and the database that is open.
#pragma once

#include "mounting/AppLibraries.h"
#include "mounting/MountedApps.h"
#include "mounting/SharedServices.h"
#include "records/Database.h"

#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>

namespace Strata::Core
{

	class FRuntime
	{
	public:
		// `Functions`: where the host's functions stand for apps to find, which it fills.
		explicit FRuntime(st_host_api& Functions);
		~FRuntime();
		FRuntime(const FRuntime&) = delete;
		FRuntime& operator=(const FRuntime&) = delete;
		FRuntime(FRuntime&&) = delete;
		FRuntime& operator=(FRuntime&&) = delete;

		FMountedApps Apps{};
		FAppLibraries Libraries{*this};
		FSharedServices Services{};
		// Whoever changes the classes of this server, or opens or closes its database, has this alone, and takes it before all the
		// rest. Whoever waits for anything of it waits in this one order, and so nobody for somebody who waits for them:
		//   1. the gate of the server (Gate.h)
		//   2. ClassesChange
		//   3. the turn of the apps, which the servers of the database share (FAppsTurn)
		//   4. Mutex, for a short time, and never while the next is held
		//   5. the lock on the classes in the database, shared or alone (IStore::Begin, IStore::BeginWithClassesAlone)
		//   6. tables, then rows
		// review: installing, upgrading, removing and following hold Mutex to their end, and take shares of the classes (5) under it:
		// their classes are in use before their transaction is saved, and nobody is to open an environment with them until then. That
		// waits for nobody here, as only a change under ClassesChange takes the classes alone, and for another server's for as long
		// as that one holds them.
		// review: which apps are mounted (Apps, Libraries) is changed only by whoever has both ClassesChange and Mutex, and read by
		// whoever has one of the two: who makes classes within a transaction has the first alone
		std::timed_mutex ClassesChange{};
		// Mounting, installing, opening and closing take `Mutex` alone; opening an
		// environment shares it. Environments then run without it: each keeps the
		// model classes it was opened with, and those never change.
		std::shared_mutex Mutex{};

		// The functions an app calls in the host.
		static const st_host_api& AppApi() noexcept;
		// Takes an app in under its name. A newer version of one that is mounted takes its place, or
		// waits while the open database has the app installed.
		bool RegisterEntry(st_entry_fn Entry, const std::string& Path, std::string& ErrorText);

		FDatabase& OwningDatabase(); // the one Host::Open() opened; throws when there is none
		// The database that is open; null before the first use.
		[[nodiscard]] FDatabase* OpenDatabase() const noexcept
		{
			return Database.get();
		}
		// Works with this database from now on; null lets go of the one there is.
		void UseDatabase(std::unique_ptr<FDatabase> Opened) noexcept;

	private:
		std::unique_ptr<FDatabase> Database{}; // the one database of this process
	};
	FRuntime& TheRuntime();
	// Writes the addresses of the host's functions that declare an app where an app finds them.
	void FillAppApi(st_host_api& Api) noexcept;
	// And of those that say how models and fields are declared (DeclaredApi.cpp).
	void FillDeclaredApi(st_host_api& Api) noexcept;
	// And of the one that leaves a change of the classes to a background job (ClassesLater.cpp).
	void FillClassesApi(st_host_api& Api) noexcept;
} // namespace Strata::Core
