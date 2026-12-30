// The services apps offer (an object one app makes and others use) that are kept longer than a request: one for the whole
// process, or one for the database. Every thread shares them; what they do with their own data is theirs to guard.
#pragma once

#include "records/Database.h"

#include <memory>
#include <mutex>
#include <set>

namespace Strata::Core
{

	struct FEnv;

	class FSharedServices
	{
	public:
		FSharedServices() = default;
		FSharedServices(const FSharedServices&) = delete;
		FSharedServices& operator=(const FSharedServices&) = delete;
		FSharedServices(FSharedServices&&) = delete;
		FSharedServices& operator=(FSharedServices&&) = delete;
		~FSharedServices() = default;

		// The service declared like this, made when it is asked for the first time; null when it cannot be made. One that is
		// declared for a request is kept in `Env` and made anew for the next one.
		void* FindOrMake(FEnv& Env, const FServiceDef& Declared);
		// Takes the services in `Of` that the registry `Next` does not declare, and gives them to `Before`, the registry it
		// takes over from, to be freed with it; with none before, they are freed now.
		void HandOver(FServices& Of, const std::shared_ptr<const FRegistry>& Next, FRegistry* Before);

	private:
		std::mutex Mutex{};                        // guards what is in an FServices, a database's as well
		std::unique_ptr<FServices> OfTheProcess{}; // null before the first of them
	};

} // namespace Strata::Core
