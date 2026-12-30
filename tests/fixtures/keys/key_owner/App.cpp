// Has a method that gives text. key_ahead and key_apart call it as if it gave a number, and both come before it by name.
#include <Strata/Base.h>
#include <Strata/Sdk.h>

#include <string_view>

using namespace Strata;

inline constexpr TMethod<std::string_view()> Owned{"t_key_owned"};

STRATA_APP()
{
	App.Extend("res.partner").Method(Owned, [](TCall<std::string_view()>&) -> std::string_view
	{ return "owned"; });
}
