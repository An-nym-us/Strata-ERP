// The environment a public app route answers in: the public user's, which reads only what is published.
#pragma once

#include <Strata/Host.h>

#include <string>

namespace Strata::Core
{

	// A public app route works as the public user (base.user_public): archived, the Public role alone, so
	// it reads only what record rules let the public read, never as the system. Empty while base has not made that
	// user (a database base was not upgraded in): the route is then not answered.
	Host::FEnvPtr OpenPublicRouteEnvironment();

	// The app an administrator chose to answer "/" (the setting front_page_id), by its name; empty while there is none. It may
	// have been uninstalled since.
	std::string ChosenFrontPage();

} // namespace Strata::Core
