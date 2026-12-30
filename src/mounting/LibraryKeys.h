// The keys by which a loaded library calls methods and names fields (Detail::FKey), found in its memory by the mark they begin with.
#pragma once

#include "basics/Values.h"

#include <Strata/Sdk.h>

#include <cstddef>
#include <cstdint>
#include <set>
#include <span>
#include <string_view>
#include <vector>

namespace Strata::Core
{

	// Gives every key of the library, or of this program, that `Inside` is an address of the numbers of its name and its method, as
	// it is mounted: a method called with other arguments or another result than it is declared with is refused here and not at its
	// first call. Throws an FError that names it. Nothing is declared by it: that of a method no app has declared yet is looked at
	// again once more are mounted (CallsNobodyDeclared). A key whose name lies outside the library is left to its first use, and the
	// log says so of `App`.
	void BindKeysOf(const void* Inside, std::string_view App);
	// Whether an address lies in the program itself, rather than in a library beside it.
	bool IsOfThisProgram(const void* Inside);
	// The numbers of the methods that were asked for and that nobody has declared. Throws an FError for one that is declared with
	// another signature by now.
	std::set<uint32_t> CallsNobodyDeclared(const FMethodsDeclaredHere& Here);

	// A piece of a library as it lies in memory.
	struct FLibraryPart
	{
		std::span<const std::byte> Bytes;
		bool bWritten = false; // it may be written to: a key keeps its numbers in itself, so it lies in such a one
	};
	std::vector<FLibraryPart> PartsOf(const void* Inside);
	// A key as it was found.
	struct FFoundKey
	{
		const Detail::FKey* Key;
		bool bOwnName; // its name lies in the library. That of another (a text made as the library was loaded) is not read here: only its app knows how long it lives
	};
	// The keys that lie whole in the parts that are written to.
	std::vector<FFoundKey> KeysInParts(TListView<const FLibraryPart> Parts);

} // namespace Strata::Core
