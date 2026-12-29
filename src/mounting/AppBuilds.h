// Which build of an app a database was set up with. A build is told by a fingerprint of what the app declares that an upgrade
// writes into the database: what it says it is for, its models, with their fields and rules, and its data files. The database keeps, for each installed
// app, the build it was last set up with (FStoredApps::Builds), in a table of the host's own. A server that starts with another
// build of an app at the same version brings the app to its own build, whichever of the two was made first (problem 356).
#pragma once

#include "models/Definitions.h"

#include <set>
#include <string>

namespace Strata::Core
{

	class FRuntime;
	struct FStoredApps;

	inline constexpr size_t BuildDigits = 32; // hex digits of a build's fingerprint

	// The fingerprint of an app's build, in BuildDigits hex digits: the same for the same declarations on every computer, as
	// it is made of the texts and numbers they say, never of where the library was loaded. A data file of text is taken with
	// its lines ending in LF, as a Windows and a Linux build of one source have it each its own way.
	std::string BuildOf(const FAppDef& App);

	// What the database says of the builds of the apps this server runs at the version it has them at.
	struct FBuildsNoted
	{
		std::set<std::string> Other{};   // set up with another build than this server's
		std::set<std::string> Unnoted{}; // with none noted: the database is older than these notes
	};
	FBuildsNoted CompareBuilds(const FRuntime& Runtime, const FStoredApps& Stored, const std::set<std::string>& Apps);

} // namespace Strata::Core
