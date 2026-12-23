// The apps as administrators see and change them: the list, and installing, upgrading and uninstalling one.
#pragma once
#include "server/ServerRequest.h"

#include <string>
#include <vector>

namespace Strata::Server
{
	// Every app whose library is in the folder: its state ("installed", "off", "uninstalled", or
	// "refused" with the reason), the newer version that waits ("newer"), and which apps need it.
	FJson AppsJson();

	// POST /api/apps/<app>/changes, for ChangeApps: which app changes what. The models of others it extends (fields, and
	// methods with every app's version in the order they run), the apps that extend its own, and the screens of others it
	// changes with what each change is anchored on. Changes nothing.
	FReply WhatItChanges(const FRequest& ClientRequest, const std::string& App);

	// Changes the apps the server runs, for administrators (Settings) only; to anyone else there is no such path. A library
	// is never taken from a request: only the folder on the server is looked at. Answers {"apps": [...], "found": [...]}.
	// POST /api/apps/look                  looks through the folder again, for new apps and newer versions
	// POST /api/apps/<app>/install         with the apps it needs
	// POST /api/apps/<app>/upgrade         to the newer version that waits; without one, its data files again
	// POST /api/apps/<app>/uninstall       {"confirm": "<app>"}: the app and all it keeps
	// POST /api/apps/<app>/run_anyway      a library that was refused for the protections it was built without
	// POST /api/apps/<app>/what_goes       what uninstalling it would delete; changes nothing
	// POST /api/apps/<app>/changes         which app changes what (WhatItChanges); changes nothing
	FReply ChangeApps(const Core::Auth::FWho& Who, const std::string& Method, const std::vector<std::string>& Parts, const std::string& Body);
} // namespace Strata::Server
