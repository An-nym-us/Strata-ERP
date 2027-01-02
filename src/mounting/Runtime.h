// The process and its database: the apps mounted, the functions they call, and the database that is open.
#pragma once

#include "mounting/AppLibraries.h"
#include "mounting/MountedApps.h"
#include "mounting/SharedServices.h"
#include "records/Database.h"

#include <memory>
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
} // namespace Strata::Core
