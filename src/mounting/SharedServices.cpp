// Making the services apps offer, sharing them between threads, and freeing those no installed app offers any more.
#include "mounting/SharedServices.h"
#include "Strata/Sdk.h"
#include "mounting/Runtime.h"
#include "records/Database.h"
#include "records/Environment.h"

#include <memory>
#include <mutex>
#include <utility>

namespace Strata::Core
{

	FServices::~FServices()
	{
		for (const auto& [Declared, Service] : Made)
		{
			if ((Declared != nullptr) && (Declared->Free != nullptr)) // untested: an app written with the headers always gives one; the interface allows none
			{
				Declared->Free(Service);
			}
		}
	}

	void FSharedServices::HandOver(FServices& Of, const std::shared_ptr<const FRegistry>& Next, FReadyClasses& Ready) noexcept
	{
		std::scoped_lock<std::mutex> const Lock(Mutex); // FindOrMake walks from one registry to the next under it
		for (auto At = Of.Made.begin(); At != Of.Made.end();)
		{
			const auto One = At++;
			if (!Ready.Services.contains(One->first))
			{
				Ready.Gone->Made.insert(Of.Made.extract(One));
			}
		}
		if (Ready.Registry != nullptr)
		{ // freed when the last environment that began under the registry before (or one older) goes
			Ready.Registry->HandOver(Next, std::move(Ready.Gone));
		}
	}

	void* FSharedServices::FindOrMake(FEnv& Env, const FServiceDef& Declared)
	{
		std::scoped_lock<std::mutex> const Lock(Mutex);
		if (!OfTheProcess)
		{
			OfTheProcess = std::make_unique<FServices>();
		}
		auto& Shared = (Declared.Scope == ST_SCOPE_DATABASE ? Env.OwningDatabase->Services : *OfTheProcess).Made;
		if (const auto FoundEntry = Shared.find(&Declared); FoundEntry != Shared.end())
		{
			return FoundEntry->second;
		}
		for (const FRegistry* Since = Env.ModelRegistry.get(); Since != nullptr; Since = Since->NextRegistry())
		{ // the environment began before its app went: it goes on with the one it had (270)
			if (const auto* Gone = static_cast<const FServices*>(Since->KeptServicesGone()); (Gone != nullptr) && (Gone->Made.contains(&Declared)))
			{
				return Gone->Made.at(&Declared);
			}
		}
		void* Pointer = (Declared.Make != nullptr) ? Declared.Make() : nullptr;
		if (Pointer == nullptr)
		{
			return nullptr;
		}
		if (Declared.Scope == ST_SCOPE_REQUEST)
		{
			Env.Services[Declared.Name] = {Pointer, Declared.Free};
		}
		else
		{
			Shared[&Declared] = Pointer;
		}
		return Pointer;
	}

} // namespace Strata::Core
