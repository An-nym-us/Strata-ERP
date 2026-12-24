// How much memory there is and how much of it is held (ComputerMemory.h), as Windows says it and as Linux does.
#include "basics/ComputerMemory.h"

#include <algorithm>
#include <limits>
#ifdef _WIN32
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	include <Windows.h>
#	include <Psapi.h>
#else
#	include <fstream>
#	include <unistd.h>
#	ifdef __GLIBC__
#		include <malloc.h>
#	endif
#endif

namespace Strata::Core
{

	// untested: what the computer has, which no test can change
	size_t MemoryOfComputer()
	{
#ifdef _WIN32
		MEMORYSTATUSEX Status{};
		Status.dwLength = sizeof(Status);
		return GlobalMemoryStatusEx(&Status) ? static_cast<size_t>(Status.ullTotalPhys) : std::numeric_limits<size_t>::max();
#else
		const long Pages = sysconf(_SC_PHYS_PAGES), PageSize = sysconf(_SC_PAGE_SIZE);
		size_t Bytes = Pages > 0 && PageSize > 0 ? static_cast<size_t>(Pages) * static_cast<size_t>(PageSize) : std::numeric_limits<size_t>::max();
		size_t Given = 0;
		if (std::ifstream("/sys/fs/cgroup/memory.max") >> Given && Given > 0)
		{ // a container's; "max", which is no number, when it has all
			Bytes = std::min(Bytes, Given);
		}
		return Bytes;
#endif
	}

	size_t MemoryHeld()
	{
#ifdef _WIN32
		PROCESS_MEMORY_COUNTERS Counters{};
		return GetProcessMemoryInfo(GetCurrentProcess(), &Counters, sizeof(Counters)) ? Counters.PagefileUsage : 0;
#else
		size_t Reserved = 0, Held = 0;
		std::ifstream("/proc/self/statm") >> Reserved >> Held;
		return Held * static_cast<size_t>(sysconf(_SC_PAGE_SIZE));
#endif
	}

	// glibc keeps what a thread freed for that thread. Windows gives it back by itself, and so do other C libraries of Linux.
	void GiveMemoryBack()
	{
#ifdef __GLIBC__
		malloc_trim(0);
#endif
	}

	// At its end each thread's own memory keeps up to 64 MB, once a large piece was freed, that malloc_trim does not look at: glibc
	// raises both numbers by itself unless they were set. Fewer such memories would leave the holes, and make threads wait.
	void KeepLittleFreedMemory()
	{
#ifdef __GLIBC__
		constexpr int Most = 1 << 20;
		mallopt(M_MMAP_THRESHOLD, Most);
		mallopt(M_TRIM_THRESHOLD, Most);
#endif
	}

} // namespace Strata::Core
