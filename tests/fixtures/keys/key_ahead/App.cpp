// Calls a method of key_owner, which it needs, as if it gave a number: by a constant key inside a function that never runs.
#include <Strata/Base.h>
#include <Strata/Sdk.h>

#include <cstdint>

using namespace Strata;

inline constexpr TMethod<int64_t()> Asked{"_key_ahead_asked"};

STRATA_APP()
{
	App.Extend("res.partner").Method(Asked, [](TCall<int64_t()>& Self) -> int64_t
	{
		static constexpr TMethod<int64_t()> Owned{"t_key_owned"};
		return Owned(Self);
	});
}
