// The tables of the models, made and kept in line with what the apps declare.
#pragma once

#include "models/Registry.h"

#include <set>
#include <string>
#include <vector>

namespace Strata::Core
{

	// Makes the tables of these models with their columns, or adds those they miss; `Moved` gets the columns whose values moved
	// to a new name. `Had`: classes whose columns are there already; a table they give the same ones is passed over.
	void EnsureColumns(IStore& Store, const FRegistry& Next, const FRegistry* Had, std::vector<FMovedColumn>& Moved);
	// What stands on those columns: indexes, rules, the tables of links and the references between tables. What the classes do
	// not have goes, so it is asked for with all of them. `Next`'s rules get the names the store keeps them under.
	// `Later`: tables of which a column is still to hold values of another sort (IStore::ChangeColumn). They are left out, for
	// another call once that is done.
	void EnsureRules(IStore& Store, const FRegistry& Next, const std::set<std::string>& Later);
	// Whether a search by this field alone finds its records by an index: one it asks for, one every link has, or one of a rule
	// or a list's order that begins with it. For an inherited field, whether it has one where it is kept.
	[[nodiscard]] bool HasIndex(const FModelClass& Model, const FField& Field);
} // namespace Strata::Core
