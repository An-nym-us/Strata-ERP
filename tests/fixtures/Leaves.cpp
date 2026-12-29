// A library whose own start code leaves a file where the program that loads it works, so a test can see that it ran.
#include <Strata/Abi.h>
#include <cstdio>
#include <memory>
#ifdef _WIN32
#	include "basics/WindowsNames.h"
#endif

extern "C" STRATA_EXPORT int SomeOtherFunction(void);
extern "C" STRATA_EXPORT int SomeOtherFunction(void)
{
	return 42;
}

namespace
{
	void LeaveFile() noexcept
	{
		std::FILE* Opened = nullptr;
#ifdef _WIN32
		if (fopen_s(&Opened, "start code ran", "w") != 0)
		{
			return;
		}
#else
		Opened = std::fopen("start code ran", "w");
#endif
		const std::unique_ptr<std::FILE, int (*)(std::FILE*)> File(Opened, &std::fclose); // closed at once, and empty
	}
} // namespace

#ifdef _WIN32
extern "C" BOOL WINAPI DllMain(HINSTANCE /*unused*/, DWORD Reason, LPVOID /*unused*/);
extern "C" BOOL WINAPI DllMain(HINSTANCE /*unused*/, DWORD Reason, LPVOID /*unused*/)
{
	if (Reason == DLL_PROCESS_ATTACH)
	{
		LeaveFile();
	}
	return TRUE;
}
#else
// The list of what the system runs as it loads a library.
__attribute__((section(".init_array"), used)) static void (*GAtStart)() = &LeaveFile;
#endif
