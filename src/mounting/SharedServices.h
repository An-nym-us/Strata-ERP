// The services apps offer (an object one app makes and others use) that are kept longer than a request: one for the whole
// process, or one for the database. Every thread shares them; what they do with their own data is theirs to guard.
#pragma once

#include "records/Database.h"

#include <memory>
#include <mutex>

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
		// Takes the services in `Of` that `Ready` does not declare, and gives them to the registry `Ready` has by now, the one that
		// `Next` takes over from, to be freed with it (270): an app that comes back, or whose install failed, starts with a new one,
		// not with what the last one remembered. With none before, `Ready` keeps them. Asks for no memory, and frees nothing.
		void HandOver(FServices& Of, const std::shared_ptr<const FRegistry>& Next, FReadyClasses& Ready) noexcept;

	private:
		std::mutex Mutex{};                        // guards what is in an FServices, a database's as well
		std::unique_ptr<FServices> OfTheProcess{}; // null before the first of them
	};

} // namespace Strata::Core
