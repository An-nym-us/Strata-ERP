// The place of each record in the tree of a model kept with _parent_store: its parent_path, "1/5/12/", the ids from the
// top down to its own. What stands below a record is then found by the start of that text alone, in one search, as in Odoo.
#pragma once

#include "models/ModelClass.h"
#include "storage/Store.h"

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace Strata::Core
{

	// The paths of a model's tree stay as they are for this transaction while it reads one to write another: who moves
	// records, makes one below another, or deletes some, waits until it ends. Two moves at once would each read the paths
	// from before the other's, and could put each record below the other, or a record below a parent at the place it left;
	// a deletion that listed what is below before a record was made or moved there would leave its path wrong (408, 451).
	// Taken before the statement holds a row of the model. The engine keeps only the paths right: an app whose own stored
	// values are worked out from the records above (a complete name, the warehouse of a place) holds the tree in its hook
	// before it reads them, with LockKey("the parent paths of " + the model's table), the name this keeps (451).
	void KeepTreeStill(IStore& Store, const FModelClass& Model);

	// The path a record placed under `Parent` gets (0: at the top). The caller holds the tree when there is a parent.
	std::string NewParentPath(IStore& Store, const FModelClass& Model, st_id Id, st_id Parent);

	// Puts the records under `Parent` (0: at the top), and every record below them moves with them. A record is not put
	// below itself. Gives each record whose path changed, with its new path. The caller holds the tree (KeepTreeStill).
	// `Held` is told what the paths take in memory while they are read and kept, as FStorePage::Held is.
	std::unordered_map<st_id, std::string> MoveParentPaths(IStore& Store, const FModelClass& Model, const std::vector<st_id>& Ids, st_id Parent, const std::function<void(size_t)>& Held);

	// The records with all those below them (`bBelow`), or with all those above them, read from their paths. `Held`: as above.
	std::vector<st_id> TreeByPath(IStore& Store, const FModelClass& Model, const std::vector<st_id>& Ids, bool bBelow, const std::function<void(size_t)>& Held);

	// Gives a path to every record of the model that has none yet: the model has just begun to keep them.
	void FillParentPaths(IStore& Store, const FModelClass& Model);

} // namespace Strata::Core
