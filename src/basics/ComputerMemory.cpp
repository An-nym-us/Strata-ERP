// How much memory there is and how much of it is held (ComputerMemory.h), as Windows says it and as Linux does.
#include "basics/ComputerMemory.h"
#include "Strata/Sdk.h"

#include <cstddef>
#include <limits>
#ifdef _WIN32
#	include "basics/WindowsNames.h"
#	include <Psapi.h>
#else
#	include "basics/SystemCalls.h"
#	include "basics/Text.h"

#	include <algorithm>
#	include <array>
#	include <span>
#	include <string_view>
#	include <unistd.h>
#	ifdef __GLIBC__
#		include <malloc.h>
#	endif
#endif

namespace Strata::Core
{

#ifndef _WIN32
	// How a small file of the system's begins. Read without a `new`: asked while a request is refused memory, that would be refused too.
	static std::string_view BeginOf(const char* Path, std::span<char> Room) noexcept
	{
		const int File = OpenNumbered(Path, O_RDONLY | O_CLOEXEC);
		const ssize_t Length = File < 0 ? 0 : read(File, Room.data(), Room.size());
		if (File >= 0)
		{
			close(File);
		}
		return {Room.data(), NumberCutTo<size_t>(std::max<ssize_t>(Length, 0))};
	}
#endif

	// untested: what the computer has, which no test can change
	size_t MemoryOfComputer() noexcept
	{
#ifdef _WIN32
		MEMORYSTATUSEX Status{};
		Status.dwLength = sizeof(Status);
		return (GlobalMemoryStatusEx(&Status) != 0) ? NumberCutTo<size_t>(Status.ullTotalPhys) : std::numeric_limits<size_t>::max();
#else
		const long Pages = sysconf(_SC_PHYS_PAGES), PageSize = sysconf(_SC_PAGE_SIZE);
		size_t Bytes = Pages > 0 && PageSize > 0 ? NumberCutTo<size_t>(Pages) * NumberCutTo<size_t>(PageSize) : std::numeric_limits<size_t>::max();
		std::array<char, 32> Room{};
		const std::string_view OfContainer = BeginOf("/sys/fs/cgroup/memory.max", Room);
		if (const auto Given = WholeNumber(OfContainer.substr(0, OfContainer.find('\n'))); Given && *Given > 0)
		{ // "max", which is no number, when it has all
			Bytes = std::min(Bytes, NumberCutTo<size_t>(*Given));
		}
		return Bytes;
#endif
	}

	size_t MemoryHeld() noexcept
	{
#ifdef _WIN32
		PROCESS_MEMORY_COUNTERS Counters{};
		return GetProcessMemoryInfo(GetCurrentProcess(), &Counters, sizeof(Counters)) ? Counters.PagefileUsage : 0; // bytes: the system asks how large the structure is
#else
		std::array<char, 200> Room{};
		const std::string_view Line = BeginOf("/proc/self/statm", Room); // "reserved held shared ...", in pages
		const std::string_view FromHeld = Line.substr(std::min(Line.find(' ') + 1, Line.size()));
		return NumberCutTo<size_t>(WholeNumber(FromHeld.substr(0, FromHeld.find(' '))).value_or(0)) * NumberCutTo<size_t>(sysconf(_SC_PAGE_SIZE));
#endif
	}

	size_t FreedMemoryHeld() noexcept
	{
#ifndef __GLIBC__
		return 0;
#elif __GLIBC_PREREQ(2, 33)
		const struct mallinfo2 Memory = mallinfo2();
		const size_t Held = MemoryHeld(), Used = Memory.uordblks + Memory.hblkhd; // what it calls free may be given back already
		return Held > Used ? Held - Used : 0;                                     // untested (> as >=): 0 either way
#else
		return MemoryHeld(); // an older one does not say
#endif
	}

	// glibc keeps what a thread freed for that thread. Windows gives it back by itself, and so do other C libraries of Linux.
	void GiveMemoryBack() noexcept
	{
#ifdef __GLIBC__
		malloc_trim(0);
#endif
	}

	// At its end each thread's own memory keeps up to 64 MB, once a large piece was freed, that malloc_trim does not look at: glibc
	// raises both numbers by itself unless they were set. Fewer such memories would leave the holes, and make threads wait.
	void KeepLittleFreedMemory() noexcept
	{
#ifdef __GLIBC__
		constexpr int Most = 1 << 20;
		mallopt(M_MMAP_THRESHOLD, Most);
		mallopt(M_TRIM_THRESHOLD, Most);
#endif
	}

} // namespace Strata::Core
