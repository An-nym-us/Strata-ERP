// Fuzz target: what a library's file says of how it was built (WeakerThanHost), read before anything of it is loaded. Whatever the
// file holds, nothing past its end is read, and what is missing is named from the short list of the protections.
#include "Fuzz.h"

#include "mounting/LibraryFile.h"

#include <string>

STRATA_FUZZ_TARGET(LibraryFile)
{
	const std::string Missing = Strata::Core::WeakerThanHost(Input);
	Strata::Fuzz::Expect(Missing.size() < 200, "more was said to be missing than there is");
}
