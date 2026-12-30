// Whether an automation can work, and whether all it names may be used by whoever it works for: asked before it is published, and
// before it is tried, as a draft may name what its maker has never been shown.
#pragma once

#include "Documents.h"

namespace Studio
{
	// Refuses the first thing that is missing in a flow (FlowIn), that is not there, or that whoever `Env` works for may not do. What
	// is not there and what is kept from them are told in the same words.
	void RequireDoable(const Strata::FEnv& Env, const FDocument& Flow);
} // namespace Studio
