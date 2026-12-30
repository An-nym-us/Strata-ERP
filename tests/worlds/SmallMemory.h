// A server that lets work hold little memory, for as long as this lives: so that a test meets the limit after a few megabytes.
#pragma once

#include "Harness.h"

#include "basics/HeldMemory.h"

#include <cstddef>

inline constexpr size_t Megabyte = size_t{1} << 20U;

struct FSmallMemory
{
	// What one piece of work may hold, and all of them together beside what is held already; 0: as much as there is.
	explicit FSmallMemory(size_t OfWork, size_t OfAll = 0) noexcept
	{
		Strata::Core::GMemoryLimit = OfWork;
		Strata::Core::GWholeMemoryLimit = OfAll == 0 ? 0 : Strata::Core::FMemoryShare::AllHeld() + OfAll;
	}
	~FSmallMemory()
	{
		Strata::Core::GMemoryLimit = 0;
		Strata::Core::GWholeMemoryLimit = 0;
	}
	FSmallMemory(const FSmallMemory&) = delete;
	FSmallMemory(FSmallMemory&&) = delete;
	FSmallMemory& operator=(const FSmallMemory&) = delete;
	FSmallMemory& operator=(FSmallMemory&&) = delete;
};

// Whether memory is counted in this program: not with a sanitizer that has a new and delete of its own. Then it says why the
// test is skipped.
inline bool IsMemoryCounted()
{
	if (!Strata::Counted::IsCounting())
	{
		Skip("the sanitizer has a new and delete of its own", "a build without a sanitizer of memory");
	}
	return Strata::Counted::IsCounting();
}
