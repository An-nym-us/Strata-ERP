// The changes of screens that no longer fit, told to whoever runs the server.
#pragma once

#include "records/Environment.h"

#include <Strata/Sdk.h>

#include <map>
#include <string>

namespace Strata::Core
{
	// Note: at the end of every sync of the apps (a start, an install, an upgrade) and of every uninstall, as the system: each
	// change that is left out of a view, as what it names is not there any more (a layer's, or one written optional="1"), is
	// written to the log and to a notice for the operator, one for each view whose changes they are. The same notice is not
	// given again while nothing about it is different; once everything fits, it is taken away.
	void NoteLeftOutOfViews(FEnv& Env);
	// The notices of one kind for the operator, brought in line with what there is to say (`Words`, by key): one that is said
	// already is not said again, and one about which there is nothing to say any more is taken away.
	void SettleNotices(const Strata::FEnv& Env, const std::string& Kind, std::map<std::string, std::string> Words);
} // namespace Strata::Core
