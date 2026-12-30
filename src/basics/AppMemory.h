// How the library of an app tells the host of the memory it takes, on Windows, where each library has a `new` of its own: it
// is handed three functions of the host's under a name it exports. A library without that name (one built before there was it,
// or by other means than strata_add_app) works as it did, and what it takes for itself is not on the account of the work.
#pragma once

#include <cstddef>

namespace Strata::Counted
{

	struct FHostMemory
	{
		// So many bytes are about to be taken: null when they may be, or why not, in words that last as long as the program.
		const char* (*Take)(std::size_t Bytes) noexcept;
		// So many were taken, whatever the limit (Counted::TakeBlock); and so many were given back.
		void (*Note)(std::size_t Bytes) noexcept;
		void (*Give)(std::size_t Bytes) noexcept;
	};

	// The function the library exports, and its name. It is called once, before any code of the app runs. Libraries in use were
	// built with these three functions: whoever changes them gives the export another name.
	using FUseHostMemory = void (*)(const FHostMemory* Host) noexcept;
	inline constexpr const char* UseHostMemoryName = "strata_use_host_memory";

} // namespace Strata::Counted
