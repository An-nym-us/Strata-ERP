// Holding the secrets of the program's run apart from its other memory. See HeldSecrets.h.
#include "basics/HeldSecrets.h"
#include "Strata/Sdk.h"

#include <openssl/crypto.h>

#include <algorithm>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>

namespace Strata::Core
{

	namespace
	{
		constinit std::atomic<FHeldSecrets*> GHeldSecrets = nullptr;
	} // namespace

	FHeldSecrets::FHeld::FHeld(std::string_view InName, std::string& Secret)
		: Name(InName), Bytes(Secret.begin(), Secret.end())
	{
		OPENSSL_cleanse(Secret.data(), Secret.size()); // untested: what is freed is read by nobody but a dump
	}

	FHeldSecrets::FHeld::~FHeld()
	{
		OPENSSL_cleanse(Bytes.data(), Bytes.size()); // untested: as above
	}

	FHeldSecrets::FHeldSecrets() noexcept
	{
		FHeldSecrets* None = nullptr;
		GHeldSecrets.compare_exchange_strong(None, this); // a second run is refused, and the first keeps its own
	}

	FHeldSecrets::~FHeldSecrets()
	{
		FHeldSecrets* Own = this;
		GHeldSecrets.compare_exchange_strong(Own, nullptr);
	}

	const FHeldSecrets::FHeld* FHeldSecrets::Find(std::string_view Name) const noexcept
	{
		const auto Found = std::ranges::find_if(Held, [Name](const std::unique_ptr<const FHeld>& One) noexcept
		{ return One->IsNamed(Name); });
		return Found == Held.end() ? nullptr : Found->get();
	}

	std::string FHeldSecrets::Get(std::string_view Name, const std::function<std::string()>& Make)
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		if (const FHeld* const Found = Find(Name))
		{
			return Found->Text();
		}
		std::string Secret = Make();
		return Held.emplace_back(std::make_unique<const FHeld>(Name, Secret))->Text();
	}

	bool FHeldSecrets::Has(std::string_view Name)
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		return Find(Name) != nullptr;
	}

	void FHeldSecrets::Forget(std::string_view Name)
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		std::erase_if(Held, [Name](const std::unique_ptr<const FHeld>& One) noexcept
		{ return One->IsNamed(Name); });
	}

	FHeldSecrets& HeldSecrets()
	{
		FHeldSecrets* const Here = GHeldSecrets.load();
		if (Here == nullptr)
		{
			throw FFault("a secret was asked for outside of a Host::FProgramRun"); // untested: every program of ours makes one first
		}
		return *Here;
	}

} // namespace Strata::Core
