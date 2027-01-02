// The tables of the models, made and kept in line with what the apps declare.
#pragma once

#include "models/Registry.h"

#include <set>
#include <string>
#include <vector>

namespace Strata::Core
{

	// Makes the tables of these models with their columns, or adds those they miss; `Moved` gets the columns whose values moved
	// to a new name. `There`: classes whose columns are there already; a table they give the same ones is passed over.
	void EnsureColumns(IStore& Store, const FRegistry& Next, const FRegistry* There, std::vector<FMovedColumn>& Moved);
	// The columns whose values EnsureColumns would move, and has not moved for good before: one of which only the old column is
	// left, as it stays while an app is switched off, is in use under its new name. Nothing is done.
	std::vector<FMovedColumn> ColumnsToMove(IStore& Store, const FRegistry& Next);
	// What stands on those columns: indexes, rules, the tables of links and the references between tables. What the classes do
	// not have goes, so it is asked for with all of them. `Next`'s rules get the names the store keeps them under.
	// `Later`: tables of which a column is still to hold values of another sort (IStore::ChangeColumn). They are left out, for
	// another call once that is done. `There`: classes for which all this was done; what they say the same is passed over, and
	// the rules of `Next` get the names that theirs have.
	void EnsureRules(IStore& Store, const FRegistry& Next, const std::set<std::string>& Later, const FRegistry* There);
	// Whether a search by this field alone finds its records by an index: one it asks for, one every link has, or one of a rule
	// or a list's order that begins with it. For an inherited field, whether it has one where it is kept.
	[[nodiscard]] bool HasIndex(const FModelClass& Model, const FField& Field);
} // namespace Strata::Core
