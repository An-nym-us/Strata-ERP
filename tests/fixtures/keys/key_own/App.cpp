// Calls a method of contacts as if it gave a number. tests/mounting/MethodKeyTests.cpp has it refused.
#include <Strata/Base.h>
#include <Strata/Sdk.h>

#include <cstdint>

using namespace Strata;

static constexpr TMethod<int64_t()> Greeting{"greeting"}; // contacts declares it as returning text

inline constexpr TMethod<int64_t()> Asked{"_key_own_asked"};

STRATA_APP()
{
	App.Extend("res.partner").Method(Asked, [](TCall<int64_t()>& Self) -> int64_t
	{ return Greeting(Self); });
}
