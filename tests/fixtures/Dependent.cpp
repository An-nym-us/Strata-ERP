// An app that adds a field to the contacts app's partner. The build compiles it several
// times, each with a "depends" text that says it was built against another contacts.
#include <Strata/Sdk.h>

using namespace Strata;

STRATA_APP()
{
	App.Extend("res.partner").Field("fixture_note", Char());
}

void StrataAppFiles(Strata::FApp& /*unused*/) noexcept(false)
{
}
