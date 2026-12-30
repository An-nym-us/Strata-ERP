// The tables of the models, made and kept in line with what the apps declare.
#pragma once

#include "models/Registry.h"

#include <vector>

namespace Strata::Core
{

	// Makes the tables of these models, or adds what they miss; `Moved` gets the columns whose values moved to a
	// new name, and `Next`'s rules the names the store keeps them under.
	void EnsureTables(IStore& Store, const FRegistry& Next, std::vector<FMovedColumn>& Moved);
} // namespace Strata::Core
