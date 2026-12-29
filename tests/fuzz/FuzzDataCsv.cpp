// Fuzz target: a CSV data file loaded as installing an app loads it. Its first line may name the
// file, and so the model ("res.partner.tag.csv"); otherwise it is fuzz.thing's. Undone afterwards.
#include "Fuzz.h"

#include <cstddef>
#include <string>

#include <mounting/Apps.h>
#include <records/Environment.h>

STRATA_FUZZ_TARGET(DataCsv)
{
	std::string File = "data/fuzz.thing.csv";
	const size_t End = Input.find('\n');
	if (End != std::string_view::npos && End > 4 && Input.substr(End - 4, 4) == ".csv")
	{
		File = "data/" + std::string(Input.substr(0, End));
		Input.remove_prefix(End + 1);
	}
	const Strata::Fuzz::FScope Scope;
	Strata::Core::LoadDataFile(*Strata::Core::Owner(Scope.Raw()), "fuzz", File, Input);
}
