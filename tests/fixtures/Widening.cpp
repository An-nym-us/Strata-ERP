// An app that gives a field of another one (Keeping.cpp) another type while it is installed, for
// tests/mounting/KeptColumnsTests.cpp.
#include <Strata/Sdk.h>

using namespace Strata;

STRATA_APP()
{
	App.Extend("keeping.thing").Field("count", Float());
}

void StrataAppFiles(Strata::FApp& /*unused*/) noexcept(false)
{
}
