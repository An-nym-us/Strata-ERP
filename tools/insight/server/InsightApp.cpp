// Built into the library of each app in the Insight build: what the app's functions tell goes to the host's recording, so that the
// calls of both stand in one order (InsightHost.cpp). It uses nothing of Strata's own: that is followed too, and would ask for the
// host's function while that is being looked for, and wait for itself without end.
#include "basics/Insight.h"

#include <bit>
#include <cstdint>

#ifdef _WIN32
#	include "basics/WindowsNames.h"
#else
#	include <dlfcn.h>
#endif

namespace Strata::Insight
{
	namespace
	{
		using FEnter = void (*)(uint32_t) noexcept;
		using FLeave = void (*)() noexcept;

		// A function of the program that loaded this library, by its name; null for none.
		template <class FFunction>
		FFunction OfTheHost(const char* Name) noexcept
		{
#ifdef _WIN32
			return std::bit_cast<FFunction>(GetProcAddress(GetModuleHandleW(nullptr), Name)); // bytes: an address, which has no unused ones
#else
			return std::bit_cast<FFunction>(dlsym(RTLD_DEFAULT, Name)); // bytes: as above
#endif
		}
	} // namespace

	void Enter(uint32_t Function) noexcept
	{
		static const auto Told = OfTheHost<FEnter>("strata_insight_enter");
		if (Told != nullptr)
		{
			Told(Function);
		}
	}

	void Leave() noexcept
	{
		static const auto Told = OfTheHost<FLeave>("strata_insight_leave");
		if (Told != nullptr)
		{
			Told();
		}
	}
} // namespace Strata::Insight
