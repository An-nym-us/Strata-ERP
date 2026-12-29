// The screens apps bring to the client themselves (ir.client.screen): which of them are there for a person.
#pragma once

#include "server/ServerRequest.h"

#include <string>

namespace Strata::Server
{
	// Those the person `Env` works for may open, in order: [{"tag", "name", "module", "icon" (a data: address, or ""), "bar"
	// ("always", "view" or "")}]. One for roles they hold none of is not there, nor is one whose module no route of an
	// installed app answers.
	FJson ScreensJson(Core::FEnv* Env);
	// Whether a client action with this tag is there for the person: any the client has itself is, a screen of an app's only
	// when ScreensJson gives it.
	bool MayOpenTag(Core::FEnv* Env, const std::string& Tag);
} // namespace Strata::Server
