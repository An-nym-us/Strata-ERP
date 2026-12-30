// An app that adds a field to every message and note on a record, and one to an order that has them. The build compiles it with the
// headers of each released interface (CMakeLists.txt): the host has to hide the notes as if it were not there.
#include <Strata/Sdk.h>

using namespace Strata;

STRATA_APP()
{
	App.Extend("mail.message").Field("fixture_mark", Char().Default("marked"));
	App.Extend("sale.order").Field("fixture_mark", Char().Default("marked"));
}

void StrataAppFiles(Strata::FApp& /*unused*/) noexcept(false)
{
}
