// Which version of Strata this is, and what it says of what a later one will no longer do (docs/STABILITY.md).
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{

	// MAJOR.MINOR.PATCH: the one place it is written (CMakeLists.txt and tools/versions.mjs read this line). A patch only mends,
	// a minor adds, a major may take away. The interface apps are built for has a number of its own (Strata/Abi.h).
	inline constexpr const char* StrataVersion = "0.9.0";

	// Something Strata still does as before, and will stop doing.
	struct FDeprecated
	{
		std::string What;    // as the list of what is promised names it: "method sale.order.name", "field res.partner.name", "option db_name", "route /api/name"
		std::string Instead; // what to use from now on: "use sale.order.other"
		std::string Goes;    // the major version it is gone in: "2.0.0"
	};
	// All of it: the one list, in Version.cpp. A test may add to it.
	std::vector<FDeprecated>& Deprecations() noexcept;
	// What people are warned with when they use `Kind` `Name`: what to use instead, and until when they can. Empty when it stays.
	std::string DeprecationOf(std::string_view Kind, std::string_view Name);

} // namespace Strata::Core
