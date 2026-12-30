// Breaks one safety rule on purpose, the one named on the command line, so that a check can see the
// build stop it (tools/check.mjs: protect and sanitize). strata_probe is built with the same switches
// as the host, strata_probe_bare with none. When nothing stops it, it says so and ends normally (0).
//
//   strata_probe stack      writes 4 bytes past a buffer on the stack   stopped by /GS, -fstack-protector
//                           (onto the check value /GS puts there, short of the return address)
//   strata_probe return     returns to another place than its caller    stopped by the shadow stack (cet);
//                           ends 4 when the shadow stack is off in this process (no /CETCOMPAT, or
//                           a processor or Windows without it)
//   strata_probe stl        reads past the end of a std::vector         stopped by the hardened library
//   strata_probe guard      calls into the middle of a function         stopped by control-flow guard
//   strata_probe sdl        reads through a pointer after delete        stopped by /sdl (the pointer is spoiled)
//   strata_probe heap       reads past a block on the heap              stopped by the address sanitizer
//   strata_probe overflow   adds past the largest int                   stopped by the undefined-behaviour sanitizer
//
// tools/tidy.mjs looks for two of them in what clang-tidy says, to see that it works: ReadAfterDelete, and IsOneWord.
#include <array>
#include <bit>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>
#ifdef _WIN32
#	include "basics/WindowsNames.h"
#	include <WerApi.h>
#	include <intrin.h>
#endif

#ifdef _MSC_VER
#	define PROBE_NOINLINE __declspec(noinline)
#else
#	define PROBE_NOINLINE __attribute__((noinline))
#endif

// The name the guidelines of C++ give to a pointer whose holder lets go of what it points at.
namespace gsl
{
	template <class PointerType>
	using owner = PointerType;
} // namespace gsl

namespace
{
	// Each value comes from the command line's length, so the compiler cannot see the rule broken.
	PROBE_NOINLINE int OverrunStack(const std::string& Text)
	{
		std::array<char, 16> Buffer{};
		Text.copy(Buffer.data(), Text.size());
		return Buffer.at(0) + Buffer.at(15);
	}

#ifdef _WIN32
	// Where ReturnElsewhere lands when nothing stops it. It is entered by a return, not a call, so
	// the stack is aligned wrongly for the C library: only plain system calls are used.
	PROBE_NOINLINE void Landed() noexcept
	{
		static constexpr std::string_view Text = "return: went through\n";
		constexpr DWORD Length = std::integral_constant<DWORD, Text.size()>::value;
		DWORD Written = 0;
		WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), Text.data(), Length, &Written, nullptr);
		TerminateProcess(GetCurrentProcess(), 0);
	}

	// Overwrites its own return address, as a stack overrun aimed past /GS's check value would.
	PROBE_NOINLINE int ReturnElsewhere(bool bElsewhere)
	{
		PROCESS_MITIGATION_USER_SHADOW_STACK_POLICY Policy{};
		if (GetProcessMitigationPolicy(GetCurrentProcess(), ProcessUserShadowStackPolicy, &Policy, sizeof(Policy)) == FALSE || (std::bit_cast<DWORD>(Policy) & 1U) == 0) // bytes: a structure of 32 flags; the first says whether it is on
		{
			std::cout << "return: the shadow stack is off in this process\n";
			std::cout << std::flush;
			TerminateProcess(GetCurrentProcess(), 4);
		}
		auto* const Slot = static_cast<uintptr_t*>(_AddressOfReturnAddress());
		if (bElsewhere && Slot != nullptr)
		{
			*Slot = std::bit_cast<uintptr_t>(&Landed);
		}
		return bElsewhere ? 1 : 0;
	}
#endif

	// The first of none: the block has room for four, so without the library's check something is read.
	PROBE_NOINLINE constexpr int ReadPastVector(size_t Count)
	{
		std::vector<int> Values(4, 1);
		Values.resize(Count);
		return Values.front();
	}

	PROBE_NOINLINE int Target() noexcept
	{
		return 7;
	}

	PROBE_NOINLINE int CallIntoTheMiddle(uintptr_t Offset) noexcept
	{
		const volatile uintptr_t Address = std::bit_cast<uintptr_t>(&Target) + Offset;
		const uintptr_t Place = Address;
		return std::bit_cast<int (*)() noexcept>(Place)();
	}

#ifdef _MSC_VER
#	pragma warning(push)
#	pragma warning(default : 26409) // by hand and on purpose (cmake/warnings-shown.txt)
#endif
	PROBE_NOINLINE void LetGo(gsl::owner<int*>& Block) noexcept
	{
		delete Block; // /sdl spoils the pointer here
	}
#ifdef _MSC_VER
#	pragma warning(pop)
#endif

	PROBE_NOINLINE int ReadAfterDelete(int Value)
	{
		int* Kept = std::make_unique<int>(Value).release();
		LetGo(Kept);
		return Kept != nullptr ? *Kept : Value; // it points somewhere still, which is no place of this program any more
	}

	PROBE_NOINLINE constexpr int ReadPastHeap(std::ptrdiff_t Index)
	{
		const std::vector<int> Block = {1, 2, 3, 4};
		return *std::next(Block.data(), Index);
	}

	// Whether two words stand in one place, which says nothing of whether they are the same.
	bool IsOneWord(const char* Left, const char* Right) noexcept
	{
		return Left == Right;
	}

	PROBE_NOINLINE constexpr int AddPastMost(int By) noexcept
	{
		return INT_MAX + By;
	}
} // namespace

int main(int ArgCount, char** Args)
{
#ifdef _WIN32
	// A stopped probe is expected: no error window may wait for someone to click it.
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
	WerSetFlags(WER_FAULT_REPORTING_NO_UI);
#endif
	const bool bNamed = Args != nullptr && ArgCount > 1;
	const std::string Rule = bNamed ? *std::next(Args) : "";
	const bool bBreaks = bNamed && !IsOneWord(*Args, *std::next(Args)); // true, unknown to the compiler
	int Result = 0;
	if (Rule == "stack")
	{
		Result = OverrunStack(std::string(bBreaks ? 20 : 0, 'x'));
	}
#ifdef _WIN32
	else if (Rule == "return")
	{
		Result = ReturnElsewhere(bBreaks);
	}
#endif
	else if (Rule == "stl")
	{
		Result = ReadPastVector(bBreaks ? 0 : 4);
	}
	else if (Rule == "guard")
	{
		Result = CallIntoTheMiddle(bBreaks ? 1 : 0);
	}
	else if (Rule == "sdl")
	{
		Result = ReadAfterDelete(bBreaks ? 1 : 0);
	}
	else if (Rule == "heap")
	{
		Result = ReadPastHeap(bBreaks ? 4 : 0);
	}
	else if (Rule == "overflow")
	{
		Result = AddPastMost(bBreaks ? 1 : 0);
	}
	else
	{
		std::cout << "usage: strata_probe stack|return|stl|guard|sdl|heap|overflow\n";
		return 2;
	}
	std::cout << Rule << ": went through (" << Result << ")\n";
	return 0;
}
