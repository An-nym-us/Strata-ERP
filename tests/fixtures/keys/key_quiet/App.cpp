// Has the same wrong keys, in comments and where they are switched off: nothing is wrong with it.
#include <Strata/Base.h>
#include <Strata/Sdk.h>

#include <cstdint>
#include <iterator>

using namespace Strata;

// static constexpr TMethod<int64_t()> Greeting{"greeting"};
#if 0
static constexpr TMethod<int64_t()> Greeting{"greeting"};
#endif
static constexpr const char* Written = "TMethod<int64_t()> Greeting{\"greeting\"};";

inline constexpr TMethod<int64_t()> Asked{"_key_quiet_asked"};

STRATA_APP()
{
	App.Extend("res.partner").Method(Asked, [](TCall<int64_t()>&) -> int64_t
	{ return int64_t{std::ssize(std::string_view(Written))}; });
}
