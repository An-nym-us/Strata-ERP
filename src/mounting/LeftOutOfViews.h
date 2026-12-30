// The changes of screens that no longer fit, told to whoever runs the server.
#pragma once

#include "records/Environment.h"

namespace Strata::Core
{
	// Note: at the end of every sync of the apps (a start, an install, an upgrade) and of every uninstall, as the system: each
	// change that is left out of a view, as what it names is not there any more (a layer's, or one written optional="1"), is
	// written to the log and to a notice for the operator, one for each view whose changes they are. The same notice is not
	// given again while nothing about it is different; once everything fits, it is taken away.
	void NoteLeftOutOfViews(FEnv& Env);
} // namespace Strata::Core
