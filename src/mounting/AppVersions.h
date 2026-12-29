// What an app's library says of itself: whether this host can read it, its version, and what it needs at which versions.
#pragma once

#include "models/Definitions.h"

#include <string>
#include <string_view>

namespace Strata::Core
{

	// Why this host cannot run a library that says this of itself; "" when it can: built for this interface or an
	// earlier one that is still taken, with the same structs, and with the very table of functions its interface has.
	// Only its numbers are looked at; a library too old or too new may have nothing else where it is expected.
	std::string WhyUnreadable(const st_app_info& Info);
	// What a library says about itself; nullptr, with the reason, when this host cannot read it.
	const st_app_info* InfoOf(st_entry_fn Entry, std::string& ErrorText);
	// Reads an app's "depends" text (see st_app_info in Abi.h) into Needs, Depends, After and Interface,
	// and checks the app's name. Throws FError.
	void ReadDepends(FAppDef& App, std::string_view Text);

	// 1.10 is newer than 1.9: versions compare number by number.
	int CompareVersions(std::string_view Left, std::string_view Right);
	// The first number of a version: the one that changes when an app breaks what was built against it.
	std::string MajorVersion(std::string_view Version);
	// Whether a version is one a dependency written with `Min` accepts: Min or newer, below the next major version.
	bool DoesVersionFit(const std::string& Min, const std::string& Version);
	// "1.2 or newer, below 2.0"
	std::string VersionRangeText(const std::string& Min);

} // namespace Strata::Core
