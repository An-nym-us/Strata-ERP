// What is wrong with the apps of a database, or worth knowing about them, before it is opened.
#pragma once

#include "models/Definitions.h"

#include "Strata/Host.h"

#include <map>
#include <set>
#include <string>
#include <vector>

namespace Strata::Core
{

	class FMountedApps;
	class FRuntime;
	struct FStoredApps;

	Host::FAppProblem Problem(Host::FAppProblem::EKind Kind, const std::string& App, std::string Text);
	// Why an app that is wanted is not mounted: no library for it, or its library was refused.
	std::string NotMounted(const FRuntime& Runtime, const std::string& Name);
	// How an app's library compares with the apps it was built against, as they are mounted now. A
	// different major version is a real break (an Error); another version or other headers of the same
	// major are a Warning, or a Note when the admin chose to run it anyway. Gives the mismatch as a
	// text that a "run anyway" choice keeps ("" when there is none).
	std::string BuildProblems(const FMountedApps& Apps, const FAppDef& App, const std::map<std::string, std::string>& Choices, std::vector<Host::FAppProblem>& Out);
	// Everything wrong with starting these apps, every problem at once. `Off` gets the apps that are
	// switched off, those that need one included. An Error means the database must not be opened.
	// An app that an installed one has come to need since is added to `Stored.Installed`, with a note:
	// it is installed along, as Odoo's upgrade does.
	std::vector<Host::FAppProblem> StartProblems(const FRuntime& Runtime, FStoredApps& Stored, std::set<std::string>& Off);
	// Adds to `Problems` what shows only once the classes of the installed apps that are not `Off` are put together: why
	// they cannot be, and what an older app goes on with though a newer one is refused for it. With an Error already
	// among them nothing is looked at: those apps cannot be put together.
	void AddClassProblems(const FStoredApps& Stored, const std::set<std::string>& Off, std::vector<Host::FAppProblem>& Problems);

} // namespace Strata::Core
