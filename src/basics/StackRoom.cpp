// Whether the stack of this thread still has room: asked of the system once for each thread.
#include "basics/StackRoom.h"

#include <bit>
#include <cstddef>
#include <cstdint>

#ifdef _WIN32
#	define WIN32_LEAN_AND_MEAN
#	include "basics/WindowsNames.h"

#	include <intrin.h>
#else
#	include <csignal>
#	include <pthread.h>
#	include <sys/mman.h>
#endif

namespace Strata::Core
{

	namespace
	{
		constexpr size_t CrashRoomBytes = size_t{64} * 1024;

		// An address as the number it is.
		uintptr_t NumberOf(const void* Address) noexcept
		{
			return std::bit_cast<uintptr_t>(Address); // bytes: a pointer has no unused ones
		}

		// Where the stack of this thread is; it grows from High down to Low.
		struct FStack
		{
			uintptr_t Low = 0, High = 0;
		};

		FStack StackOfThread() noexcept
		{
#ifdef _WIN32
			ULONG_PTR Low = 0;
			ULONG_PTR High = 0;
			GetCurrentThreadStackLimits(&Low, &High);
			return {.Low = Low, .High = High};
#else
			pthread_attr_t Attributes;
			if (pthread_getattr_np(pthread_self(), &Attributes) != 0)
			{ // untested: no system we run on refuses it
				return {};
			}
			void* Low = nullptr;
			size_t Size = 0;
			pthread_attr_getstack(&Attributes, &Low, &Size);
			pthread_attr_destroy(&Attributes);
			return {NumberOf(Low), NumberOf(Low) + Size};
#endif
		}
	} // namespace

	// review: a quarter has to be enough for whatever one more level does, an app's own code and a sanitizer build included:
	// 256 KB of the 1 MB a thread has on Windows, 2 MB of 8 on Linux
	bool StackRunsLow() noexcept
	{
		static thread_local const FStack Stack = StackOfThread();
#ifdef _WIN32
		const auto Here = NumberOf(_AddressOfReturnAddress());
#else
		const auto Here = NumberOf(__builtin_frame_address(0)); // not that of a variable, which a sanitizer keeps elsewhere
#endif
		return Here < Stack.Low + ((Stack.High - Stack.Low) / 4) || Stack.High == 0;
	}

#ifdef _WIN32
	FRoomForCrash::FRoomForCrash() noexcept
	{
		ULONG Bytes = CrashRoomBytes;
		SetThreadStackGuarantee(&Bytes); // untested: a handler as small as ours was seen to find room without it too; the system promises none
	}
#else
	FRoomForCrash::FRoomForCrash() noexcept
	{
		stack_t Had{};
		if (sigaltstack(nullptr, &Had) != 0 || !(Had.ss_flags & SS_DISABLE))
		{
			return; // a sanitizer gives each thread its own
		}
		void* const Place = mmap(nullptr, CrashRoomBytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
		if (Place == MAP_FAILED)
		{
			return; // untested: without memory; the thread works on without
		}
		stack_t Ours{};
		Ours.ss_sp = Place;
		Ours.ss_size = CrashRoomBytes;
		sigaltstack(&Ours, nullptr);
		Beside = Place;
	}
	FRoomForCrash::~FRoomForCrash()
	{
		if (Beside)
		{
			stack_t None{};
			None.ss_flags = SS_DISABLE;
			sigaltstack(&None, nullptr);
			munmap(Beside, CrashRoomBytes);
		}
	}
#endif

} // namespace Strata::Core
