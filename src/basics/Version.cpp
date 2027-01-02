// What a later version of Strata will no longer do (Version.h).
#include "basics/Version.h"

#include "basics/KeptToTheEnd.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{

	std::vector<FDeprecated>& Deprecations() noexcept
	{
		// A line here is all there is to do: the warnings, the list of what is promised and the check that it is not taken away
		// too soon read it (docs/STABILITY.md, "How something goes").
		static TKeptToTheEnd<std::vector<FDeprecated>> const All(std::vector<FDeprecated>{});
		return *All;
	}

	std::string DeprecationOf(std::string_view Kind, std::string_view Name)
	{
		const std::string Thing = std::string(Kind).append(" ").append(Name);
		const std::vector<FDeprecated>& All = Deprecations();
		const auto Found = std::ranges::find_if(All, [&](const FDeprecated& One)
		{ return One.What == Thing; });
		return Found == All.end() ? std::string() : Found->What + " is deprecated and goes in Strata " + Found->Goes + ": " + Found->Instead;
	}

} // namespace Strata::Core
