// Whether the stack of this thread still has room for work that calls itself, and room to say so when it had none.
#pragma once

namespace Strata::Core
{

	// True once only a quarter of this thread's stack is left: work that would go on one inside the other goes on in another
	// way from there. Also true where the size of the stack cannot be learnt.
	bool StackRunsLow() noexcept;

	// While it lives, a crash of this thread can be written down (CrashCatcher.h) also when its stack has overflowed, which leaves no
	// room for anything: on Linux a small stack beside it, on Windows a part of its own that is kept free. A thread without one ends
	// the process without a word then. Every thread the server starts makes one first (WithoutThrowing.h).
	class FRoomForCrash
	{
	public:
		FRoomForCrash() noexcept;
#ifdef _WIN32
		~FRoomForCrash() = default; // the room cannot be made smaller again, and goes with the thread
#else
		~FRoomForCrash();
#endif
		FRoomForCrash(const FRoomForCrash&) = delete;
		FRoomForCrash& operator=(const FRoomForCrash&) = delete;
		FRoomForCrash(FRoomForCrash&&) = delete;
		FRoomForCrash& operator=(FRoomForCrash&&) = delete;

#ifndef _WIN32
	private:
		void* Beside = nullptr; // where that stack is; none when the thread had one already, or there was no memory
#endif
	};

} // namespace Strata::Core
