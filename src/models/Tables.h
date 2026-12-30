// The tables of the models, made and kept in line with what the apps declare.
#pragma once

#include "models/Registry.h"

#include <set>
#include <string>
#include <vector>

namespace Strata::Core
{

	// Makes the tables of these models, or adds what they miss; `Moved` gets the columns whose values moved to a
	// new name, and `Next`'s rules the names the store keeps them under.
	// `Later`: tables of which a column is still to hold values of another sort (IStore::ChangeColumn). What stands on columns
	// is left out there, for another call once that is done.
	void EnsureTables(IStore& Store, const FRegistry& Next, std::vector<FMovedColumn>& Moved, const std::set<std::string>& Later);
} // namespace Strata::Core
