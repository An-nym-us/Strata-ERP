// The conditions people give in Studio: of a filter of a search, which finds records, and of a link, which offers them. Which fields
// there are, and what each can be asked. How they are written into a view is in Filters.cpp too (FilterOf, RulesOf and LimitOf in
// ChangeParts.h).
#pragma once

#include "Documents.h"

#include <functional>
#include <string>

namespace Studio
{
	// Refuses changes of a search that its records cannot be asked: a new filter by a day that is none of theirs, by a field nothing can be
	// searched by, and other rules for a filter that has none as the app ships it, or goes by a date. `Records`: any of the model, under
	// Sudo. `Shipped`: gives the XML of the screen as the apps ship it; it is asked only where the rules of a filter are changed.
	void RequireSearches(const Strata::FRecordset& Records, const FDocument& Changes, const std::function<std::string()>& Shipped);

	// Refuses limits of what a link offers (LimitOf) where the field links to nothing whoever `Env` works for may read, where they cannot
	// search by one of its fields, and where a day is named in words. Under Sudo it asks alone whether all is there. `Records`: as above.
	void RequireLimits(const Strata::FEnv& Env, const Strata::FRecordset& Records, const FDocument& Changes);

	// The windows in the menus that start with a filter of this search already ticked, of those that are there for whoever `Env` works
	// for, as a JSON list of {"filter": its name, "window": what the window is called}. `View`: under Sudo.
	FDocument StartingFilters(const Strata::FEnv& Env, const Strata::FRecordset& View);
} // namespace Studio
