// Fields given a new name: which column holds the values of one that is not there under its name, whichever of two builds
// of an app comes after the other. The database keeps a note for each name a column had, with the column that holds its
// values since; both storages keep the notes, and ask here what a table's columns are to be made of.
#pragma once

#include "storage/Store.h"

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace Strata::Core
{

	// Of one table: by a name a column had, the column that holds its values. The column in use has no note of its own, and
	// a copy that is not in use yet has one that names the column it was copied from.
	using FColumnNotes = std::map<std::string, std::string>;

	struct FRenamePlan
	{
		std::vector<FMovedColumn> Moved; // what is copied, or only left to be taken away, in the order it is to be done
		FColumnNotes Notes;              // as they are to be kept, together with the copies
	};

	// Whether a column holds a value that another does not hold in the same record: copied over, it would be lost.
	using FHoldsMore = std::function<bool(const std::string& Column, const std::string& Than)>;

	// What a version of an app that declares `ColumnList` makes of the columns `Have` of `Table`:
	//   - a column whose values are noted to be in another that this version knows nothing of takes them over: an earlier
	//     build is back after one that renamed the field, or a copy that was never put to use is made again;
	//   - a column that a former name of it still stands for takes over that one's values.
	// Throws when both columns hold values and nothing says which is in use: a copy would lose the other's.
	FRenamePlan PlanRenames(const std::string& Table, const std::vector<FColumnSpec>& ColumnList, const std::set<std::string>& Have,
	                        FColumnNotes Notes, const FHoldsMore& HoldsMore);

	// The change of apps that copied `One` is made lasting: `One.To` is in use, and holds what every name that led to
	// `One.From` stood for.
	void NoteMoveDone(FColumnNotes& Notes, const FMovedColumn& One);
	// The column that holds the values of `Name`: `Name` itself, unless a note says another.
	std::string ColumnInUse(const FColumnNotes& Notes, const std::string& Name);
	// Every name that leads to the same column as `Name`, that one among them.
	std::vector<std::string> NamesOfOneColumn(const FColumnNotes& Notes, const std::string& Name);
	// `Column` goes with all it holds. What it was copied from, or to, keeps its note.
	void ForgetColumn(FColumnNotes& Notes, const std::string& Column);

} // namespace Strata::Core
