// The calls of Linux that are declared with "...": what comes after the flags is not checked by any compiler, and one left
// out is read from wherever the machine happens to look. Here each is called in one shape, with everything it may read, and
// everything else goes through these. Windows has no such calls: there this file is empty.
// review: in this file alone the rules about such calls are shown and do not stop the build (cppcoreguidelines-pro-type-vararg,
// hicpp-vararg; cmake/warnings-shown.txt)
#pragma once

#ifndef _WIN32

#	include <fcntl.h>
#	include <sys/prctl.h>
#	include <sys/stat.h>

namespace Strata::Core
{

	// Opens a file and gives its number, or -1 with the reason in errno. `Rights` are those of a file that is made by it
	// (O_CREAT), and are always given: without them a new file would have whatever rights chance has it.
	inline int OpenNumbered(const char* Path, int Flags, mode_t Rights = S_IRUSR | S_IWUSR) noexcept
	{
		return ::open(Path, Flags, Rights);
	}

	// Closes a file in memory (memfd_create) to every change, for good; and whether one is so closed.
	inline constexpr int EverySeal = F_SEAL_WRITE | F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL;
	inline bool SealForGood(int Number) noexcept
	{
		return ::fcntl(Number, F_ADD_SEALS, EverySeal) == 0;
	}
	inline bool IsSealedForGood(int Number) noexcept
	{
		const int Seals = ::fcntl(Number, F_GET_SEALS, 0);
		return Seals != -1 && (Seals & EverySeal) == EverySeal;
	}

	// From now on nobody but root is given the memory of this process, not even another program of the same account, and the system
	// writes it down for nobody; and whether that is so. A program this one starts begins anew.
	inline bool KeepMemoryToMyself() noexcept
	{
		return ::prctl(PR_SET_DUMPABLE, 0UL, 0UL, 0UL, 0UL) == 0;
	}
	inline bool IsMemoryKeptToMyself() noexcept
	{
		return ::prctl(PR_GET_DUMPABLE, 0UL, 0UL, 0UL, 0UL) == 0;
	}

} // namespace Strata::Core

#endif
