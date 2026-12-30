// The order apps are set up in, and what keeps some apps from being set up together.
#pragma once

#include "models/Definitions.h"

#include "Strata/Host.h"

#include <set>
#include <string>
#include <vector>

namespace Strata::Core
{

	class FMountedApps;
	class FRuntime;

	// The apps one app is set up after: what it depends on, and what it names in "after" that is in `Want`.
	std::vector<std::string> AppsToSetUpBefore(const FAppDef& App, const std::set<std::string>& Want);
	// What keeps these apps from being set up together: one that is not mounted, a dependency
	// missing or at a version it does not accept, apps that depend on each other in a circle.
	std::vector<Host::FAppProblem> NeedsProblems(const FRuntime& Runtime, const std::set<std::string>& Want);
	// The order apps are set up in: each after what it depends on and after the installed apps
	// it names in "after"; where that leaves a choice, the first by name. Throws FError listing every problem.
	std::vector<const FAppDef*> SetUpOrder(const FRuntime& Runtime, const std::set<std::string>& Want);
	// These apps, and those of `Installed` that inherit one of them: that depend on it, straight or through another app.
	// Every app inherits base. An upgrade takes them all, as in Odoo.
	std::set<std::string> WithInheriting(const FMountedApps& Apps, const std::set<std::string>& Names, const std::set<std::string>& Installed);

} // namespace Strata::Core
