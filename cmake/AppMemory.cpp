// Built into the library of each app on Windows (strata_add_app), with src/basics/MemoryOperators.cpp: the memory the app takes
// is on the account of the work it does for the host, and refused with the host's words (src/basics/AppMemory.h).
#include "basics/AppMemory.h"
#include "basics/MemoryOperators.h"

#include <atomic>
#include <cstddef>

namespace Strata::Counted
{
	namespace
	{
		constinit std::atomic<const FHostMemory*> TheHosts{nullptr}; // none while the library is being loaded
	} // namespace

	void Take(std::size_t Bytes)
	{
		const FHostMemory* const Host = TheHosts.load(std::memory_order_acquire);
		if (const char* const Why = Host == nullptr ? nullptr : Host->Take(Bytes); Why != nullptr)
		{
			throw FMemoryRefused(Why);
		}
	}

	void Note(std::size_t Bytes) noexcept
	{
		if (const FHostMemory* const Host = TheHosts.load(std::memory_order_acquire); Host != nullptr)
		{
			Host->Note(Bytes);
		}
	}

	void Give(std::size_t Bytes) noexcept
	{
		if (const FHostMemory* const Host = TheHosts.load(std::memory_order_acquire); Host != nullptr)
		{
			Host->Give(Bytes);
		}
	}
} // namespace Strata::Counted

extern "C" __declspec(dllexport) void strata_use_host_memory(const Strata::Counted::FHostMemory* Host) noexcept;
extern "C" __declspec(dllexport) void strata_use_host_memory(const Strata::Counted::FHostMemory* Host) noexcept
{
	Strata::Counted::TheHosts.store(Host, std::memory_order_release);
}
