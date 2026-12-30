// Declares an existing method with a different signature.
#include <Strata/Base.h>
#include <Strata/Sdk.h>

#include <cstdint>

using namespace Strata;

namespace
{
	inline TMethod<void()> OnlyHere{"_badsig_only_here"};
	inline TMethod<int64_t()> Greeting{"greeting"}; // contacts declares it as returning text
} // namespace

STRATA_APP()
{
	static_cast<void>(OnlyHere); // known by its name before the library is refused
	App.Extend("res.partner").Method(Greeting, [](TCall<int64_t()>&)
	{ return int64_t{1}; });
}

void StrataAppFiles(Strata::FApp& /*unused*/) noexcept(false)
{
}
