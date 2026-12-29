// Calls a method every model has as if it gave a number.
#include <Strata/Base.h>
#include <Strata/Sdk.h>

#include <cstdint>

using namespace Strata;

static constexpr TMethod<int64_t()> DisplayName{"display_name"}; // Base::DisplayName gives text

inline constexpr TMethod<int64_t()> Asked{"_key_base_asked"};

STRATA_APP()
{
	App.Extend("res.partner").Method(Asked, [](TCall<int64_t()>& Self) -> int64_t
	{ return DisplayName(Self); });
}
