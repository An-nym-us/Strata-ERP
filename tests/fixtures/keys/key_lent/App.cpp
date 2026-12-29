// Calls a method by the key in the header of an app it needs, which was written for another contacts.
#include <Strata/Base.h>
#include <Strata/Sdk.h>
#include <key_lender/Lender.h>

#include <cstdint>

using namespace Strata;

inline constexpr TMethod<int64_t()> Asked{"_key_lent_asked"};

STRATA_APP()
{
	App.Extend("res.partner").Method(Asked, [](TCall<int64_t()>& Self) -> int64_t
	{ return Lender::Greeting(Self); });
}
