// Fuzz target: values written as Python in views and window actions ("[('state', '=', 'draft')]"),
// read by Core::PythonToJson. What it accepts must be JSON nlohmann reads, as the server reads it.
#include "Fuzz.h"

#include <string>

#include <basics/PythonText.h>
#include <json.hpp>

STRATA_FUZZ_TARGET(PyValue)
{
	std::string Json;
	if (Strata::Core::PythonToJson(Input, Json))
	{
		Strata::Fuzz::Expect(!nlohmann::json::parse(Json, nullptr, false).is_discarded(), "PythonToJson gave text that is not JSON");
	}
}
