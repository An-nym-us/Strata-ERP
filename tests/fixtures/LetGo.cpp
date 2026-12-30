// Loads the first library it is given and lets go of it again and again, then the second, which has no model classes. Ends 0 when no
// more memory was lost with the first: what an app's model classes make as they name their fields is the library's own
// (Strata/sdk/ModelBasics.h, FClassesOfLibrary).
#include <Strata/Abi.h>
#include <Strata/sdk/SdkMemory.h>
#include <algorithm>
#include <cstddef>
#include <iostream>
#include <iterator>
#include <limits>
#include <vector>

#include <cstdint>
#ifdef _WIN32
#	include "basics/WindowsNames.h"
#else
#	include <dlfcn.h>
#	include <malloc.h>
#endif

namespace
{
	using FNameFields = int (*)(const st_host_api*);

	// Another number each time: nothing here looks a name up.
	st_name NumberGiven(const char* Text, uint64_t Length) noexcept
	{
		static constinit st_name Last = 0;
		return (Text != nullptr) && (Length != 0U) ? ++Last : 0;
	}

#ifdef _WIN32
	size_t MemoryHeld() noexcept
	{
		HEAP_SUMMARY Summary{};
		Summary.cb = sizeof(Summary);
		return (HeapSummary(GetProcessHeap(), 0, &Summary) != 0) ? Summary.cbAllocated : 0;
	}
	// Whether the library came, named its fields and was let go of.
	bool Visit(const char* Path, const st_host_api& Api) noexcept
	{
		const HMODULE Library = LoadLibraryA(Path);
		const auto NameFields = (Library != nullptr) ? Strata::Detail::FunctionAt<FNameFields>(Strata::Detail::AddressOfFunction(GetProcAddress(Library, "NameFields"))) : nullptr;
		const bool bNamed = (NameFields != nullptr) && NameFields(&Api) == 1;
		return (Library != nullptr) && (FreeLibrary(Library) != 0) && (GetModuleHandleA(Path) == nullptr) && bNamed;
	}
#else
	size_t MemoryHeld() noexcept
	{
		return mallinfo2().uordblks;
	}
	bool Visit(const char* Path, const st_host_api& Api) noexcept
	{
		void* const Library = dlopen(Path, RTLD_NOW | RTLD_LOCAL);
		const auto NameFields = Library ? Strata::Detail::FunctionAt<FNameFields>(dlsym(Library, "NameFields")) : nullptr;
		const bool bNamed = NameFields && NameFields(&Api) == 1;
		return Library && dlclose(Library) == 0 && !dlopen(Path, RTLD_NOW | RTLD_NOLOAD) && bNamed; // gone: gcc's too (-fno-gnu-unique)
	}
#endif
} // namespace

int main(int Count, char** Words)
{
	constexpr int Settling = 10;
	constexpr int Blocks = 10;
	constexpr int VisitsOfBlock = 10;
	if ((Words == nullptr) || Count != 3)
	{
		std::cout << "usage: strata_letgo <library> <the one to compare it with>\n";
		return 2;
	}
	st_host_api Api{};
	Api.make_permanent_name = &NumberGiven;
	std::vector<size_t> Least; // of each library
	for (const char* const Path : {*std::next(Words), *std::next(Words, 2)})
	{
		// The system's loader keeps something of its own now and then. What a library loses is lost at every visit, and so in
		// the block of visits that lost least as well.
		Least.push_back(std::numeric_limits<size_t>::max());
		size_t Before = 0;
		for (int Visits = 0; Visits < Settling + (Blocks * VisitsOfBlock); ++Visits)
		{
			if (Visits == Settling)
			{
				Before = MemoryHeld();
			}
			if (!Visit(Path, Api))
			{
				std::cout << "the library did not come, or did not go\n";
				return 2;
			}
			if (Visits >= Settling && (Visits - Settling) % VisitsOfBlock == VisitsOfBlock - 1)
			{
				const size_t After = MemoryHeld();
				Least.back() = std::min(Least.back(), After > Before ? After - Before : 0);
				Before = After;
			}
		}
		std::cout << Least.back() << " bytes lost in ten visits\n";
	}
	return Least.at(0) <= Least.at(1) ? 0 : 1;
}
