// Calls a method of key_owner as if it gave a number, and does not say that it needs that app.
#include <Strata/Base.h>
#include <Strata/Sdk.h>

#include <cstdint>

using namespace Strata;

static constexpr TMethod<int64_t()> Owned{"t_key_owned"};

inline constexpr TMethod<int64_t()> Asked{"_key_apart_asked"};

STRATA_APP()
{
	App.Extend("res.partner").Method(Asked, [](TCall<int64_t()>& Self) -> int64_t
	{ return Owned(Self); });
}
