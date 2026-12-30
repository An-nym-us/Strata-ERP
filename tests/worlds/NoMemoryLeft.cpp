// See NoMemoryLeft.h.
#include "worlds/NoMemoryLeft.h"
#include "Harness.h"

#include "basics/WithoutThrowing.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <stdexcept>

#ifdef _WIN32
#	include "basics/WindowsNames.h"
#	include <Psapi.h>
#else
#	include <fstream>
#	include <sys/resource.h>
#	include <unistd.h>
#endif

namespace
{
	constexpr size_t LeftToTake = size_t{32} << 20U; // soon taken, and enough for the system's own needs until then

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
		Limits.BasicLimitInformation.LimitFlags = (Bytes != 0U) ? JOB_OBJECT_LIMIT_PROCESS_MEMORY : 0;
		Limits.ProcessMemoryLimit = Bytes;
		if (SetInformationJobObject(Job, JobObjectExtendedLimitInformation, &Limits, sizeof(Limits)) == 0)
		{ // untested: as above
			throw std::runtime_error("the memory of the test could not be limited");
		}
	}
	size_t HeldNow() noexcept
	{
		PROCESS_MEMORY_COUNTERS Counters{};
		GetProcessMemoryInfo(GetCurrentProcess(), &Counters, sizeof(Counters));
		return Counters.PagefileUsage;
	}
	// A piece of the memory `new` takes from as well; none when there is none left.
	void* TakeRoom(size_t Bytes) noexcept
	{
		return HeapAlloc(GetProcessHeap(), 0, Bytes);
	}
	void GiveRoom(void* Room) noexcept
	{
		static_cast<void>(HeapFree(GetProcessHeap(), 0, Room));
	}
#else
	void LetHave(size_t Bytes)
	{
		rlimit Limit{};
		getrlimit(RLIMIT_AS, &Limit);
		Limit.rlim_cur = Bytes ? Bytes : Limit.rlim_max;
		setrlimit(RLIMIT_AS, &Limit);
	}
	size_t HeldNow() noexcept
	{
		size_t Held = 0;
		Strata::Core::WithoutThrowing("asking how much memory the test holds", [&Held]
		{
			size_t Pages = 0;
			std::ifstream("/proc/self/statm") >> Pages;
			Held = Pages * Strata::NumberAs<size_t>(sysconf(_SC_PAGESIZE));
		});
		return Held;
	}
	void* TakeRoom(size_t Bytes) noexcept
	{
		return ::operator new(Bytes, std::nothrow);
	}
	void GiveRoom(void* Room) noexcept
	{
		::operator delete(Room);
	}
#endif
	// What the process holds once this thread has used that many pieces of its stack. Windows gives a thread its stack piece by
	// piece as it is used, from the same memory: what is called later finds its piece there. Each is read again when the ones
	// below it are done with, so that all of them are really used.
	constexpr size_t BytesOfPiece = 10240;
	constexpr int Pieces = 40;
	template <int Left>
	size_t HeldWithStack() noexcept
	{
		if constexpr (Left == 0)
		{
			return HeldNow();
		}
		else
		{
			std::array<volatile uint8_t, BytesOfPiece> Room{};
			for (volatile uint8_t& Byte : Room)
			{
				Byte = 1;
			}
			size_t (*volatile Next)() noexcept = &HeldWithStack<Left - 1>; // by its address, so that no two pieces are built into one function
			size_t (*const Below)() noexcept = Next;
			const size_t Held = Below != nullptr ? Below() : 0;
			return Room.back() == 1 ? Held : 0;
		}
	}
} // namespace

FNoMemoryLeft::FNoMemoryLeft() noexcept(false)
	: WhenRefused(std::set_new_handler(nullptr))
{
	size_t (*volatile Measure)() noexcept = &HeldWithStack<Pieces>; // called by its address: built in here, all its pieces would lie above what is called below
	size_t (*const Held)() noexcept = Measure;
	LetHave((Held != nullptr ? Held() : 0) + LeftToTake);
	constexpr size_t Small = 1024; // of these every size is taken by itself: the system keeps places apart for each
	for (size_t Size = size_t{1} << 20U; Size >= sizeof(FTaken); Size = Size > Small ? Size / 2 : Size - sizeof(FTaken))
	{
		while (void* const Room = TakeRoom(Size))
		{
			Newest = std::construct_at(static_cast<FTaken*>(Room), FTaken{Newest});
		}
	}
}

FNoMemoryLeft::~FNoMemoryLeft()
{
	Strata::Core::WithoutThrowing("giving the test its memory back", []
	{ LetHave(0); });
	while (Newest != nullptr)
	{
		FTaken* const Last = Newest;
		Newest = Last->Next;
		GiveRoom(Last);
	}
	std::set_new_handler(WhenRefused);
}

bool CanBeWithoutMemory() noexcept
{
	return !bAddressSanitized;
}

bool CanStartThreadsWithoutMemory() noexcept
{
#ifdef _WIN32
	return false;
#else
	return true;
#endif
}
