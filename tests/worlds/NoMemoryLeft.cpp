// See NoMemoryLeft.h.
#include "worlds/NoMemoryLeft.h"
#include "Harness.h"

#include <array>
#include <cstdint>
#include <memory>
#include <new>
#include <stdexcept>

#ifdef _WIN32
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	include <Windows.h>
#	include <Psapi.h>
#else
#	include <fstream>
#	include <sys/resource.h>
#	include <unistd.h>
#endif

namespace
{
	constexpr size_t LeftToTake = size_t{32} << 20; // soon taken, and enough for the system's own needs until then

#ifdef _WIN32
	// The most this process may have from now on; 0: as much as it wants. A job of its own inside the test program's, which
	// ends the program when its ceiling is met.
	void LetHave(size_t Bytes)
	{
		static auto* const Job = []
		{
			auto* const Made = CreateJobObjectW(nullptr, nullptr); // open until the program ends
			if (!Made || !AssignProcessToJobObject(Made, GetCurrentProcess()))
			{ // untested: Windows refuses neither to a program that may make jobs
				throw std::runtime_error("the memory of the test could not be limited");
			}
			return Made;
		}();
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits{};
		Limits.BasicLimitInformation.LimitFlags = Bytes ? JOB_OBJECT_LIMIT_PROCESS_MEMORY : 0;
		Limits.ProcessMemoryLimit = Bytes;
		if (!SetInformationJobObject(Job, JobObjectExtendedLimitInformation, &Limits, sizeof(Limits)))
		{ // untested: as above
			throw std::runtime_error("the memory of the test could not be limited");
		}
	}
	size_t HeldNow()
	{
		PROCESS_MEMORY_COUNTERS Counters{};
		GetProcessMemoryInfo(GetCurrentProcess(), &Counters, sizeof(Counters));
		return Counters.PagefileUsage;
	}
#else
	void LetHave(size_t Bytes)
	{
		rlimit Limit{};
		getrlimit(RLIMIT_AS, &Limit);
		Limit.rlim_cur = Bytes ? Bytes : Limit.rlim_max;
		setrlimit(RLIMIT_AS, &Limit);
	}
	size_t HeldNow()
	{
		size_t Pages = 0;
		std::ifstream("/proc/self/statm") >> Pages;
		return Pages * static_cast<size_t>(sysconf(_SC_PAGESIZE));
	}
#endif
	// Windows gives a thread its stack piece by piece as it is used, from the same memory: what is called meanwhile finds its
	// piece there. Read at its end, so that the room is really used.
	uint8_t UseStack()
	{
		std::array<volatile uint8_t, size_t{400} << 10> Room;
		for (size_t At = Room.size(); At > 0; At -= 1024)
		{
			Room[At - 1] = 1;
		}
		return Room[Room.size() - 1];
	}
} // namespace

FNoMemoryLeft::FNoMemoryLeft()
	: WhenRefused(std::set_new_handler(nullptr)), Used(UseStack())
{
	LetHave(HeldNow() + LeftToTake);
	constexpr size_t Small = 1024; // of these every size is taken by itself: the system keeps places apart for each
	for (size_t Size = size_t{1} << 20; Size >= 16; Size = Size > Small ? Size / 2 : Size - 16)
	{
		while (void* const Room = ::operator new(Size, std::nothrow))
		{
			Newest = std::construct_at(static_cast<FTaken*>(Room), FTaken{Newest});
		}
	}
}

FNoMemoryLeft::~FNoMemoryLeft()
{
	LetHave(0);
	while (Newest)
	{
		FTaken* const Last = Newest;
		Newest = Last->Next;
		::operator delete(Last);
	}
	std::set_new_handler(WhenRefused);
}

bool CanBeWithoutMemory()
{
	return !bAddressSanitized;
}

bool CanStartThreadsWithoutMemory()
{
#ifdef _WIN32
	return false;
#else
	return true;
#endif
}
