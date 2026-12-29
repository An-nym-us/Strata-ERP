// Fuzz target: the list of the libraries a server may load (FAllowedLibraries). Whatever the file holds, it is read or refused, a
// name it allows is a file's name and no path, and what is written back allows the same.
#include "Fuzz.h"

#include "mounting/AllowedLibraries.h"

#include <string>

STRATA_FUZZ_TARGET(AllowedLibraries)
{
	using namespace Strata;
	const Core::FAllowedLibraries List(Input);
	for (const auto& [File, Hashes] : List.HashesByFile())
	{
		Fuzz::Expect(!File.empty() && File.find_first_of("/\\\n") == std::string::npos, "a name that is no file's was allowed");
		for (const std::string& Hash : Hashes)
		{
			Fuzz::Expect(Hash.size() == 64 && Hash.find_first_not_of("0123456789abcdef") == std::string::npos, "what is no SHA-256 was allowed");
		}
	}
	Fuzz::Expect(Core::FAllowedLibraries(List.AsText()).HashesByFile() == List.HashesByFile(), "a list written and read again allows something else");
}
