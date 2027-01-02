// Parts of a screen that are kept to roles, while roles and apps come and go: what was kept from somebody stays kept from them.
#pragma once

#include "Changes.h"
#include "Documents.h"
#include "KeptThings.h"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace Studio
{
	// The first role a change keeps something to that is not there, empty where all are. A part that was kept to the same roles
	// in a version that was published is passed over: nobody has such a role, so it stays hidden. `View`: a screen under Sudo.
	// `Look`: how it is written with other changes.
	std::string MissingRole(const Strata::FRecordset& View, const FLook& Look, const FDocument& Changes);

	// These changes (`Asked`) with none that MissingRole would name: such a one keeps its part to those of its roles that are there. Where
	// none is, the part and all that was put into it are kept to what they are kept to in the published version, or to nothing if
	// they were everybody's.
	FDocument WithRolesThere(const Strata::FRecordset& View, const FLook& Look, const FDocument& Asked);

	// The changes of a screen on which not all have a place any more, without those that have none. What was put into something
	// that is kept to roles, and cannot be put there now, is kept to those roles itself where it stands, or is not added at all. No
	// change says what an app's own parts are in: what stood beside a lost one is kept to the roles of all of them that have some.
	// Changes that keep something to roles are all in it. `Fits`: which of the changes have a place.
	FDocument WithRolesOfLost(const FDocument& Changes, const std::vector<bool>& Fits);

	// ---- hidden from a role (NotRoleIn in Changes.h) ----

	// What is hidden from a role is hidden from whoever holds the very one it was said of. A view names roles by their names, and "!name"
	// shows a thing to everybody once nobody holds that name: so where that role is gone, or its name leads to another one, or says
	// nothing of a person any more, the thing is closed, for administrators alone. `System`: under Sudo.

	// The XML of a layer with each "studio.not." word turned into "!" and the name its role has now, or into the role of the
	// administrators where it is closed. Whatever writes a layer that people read asks this; nothing else turns them.
	std::string WithRolesNow(const Strata::FEnv& System, const std::string& Layer);

	// Those of these changes that hide something from a role and are closed now.
	FDocument ClosedIn(const Strata::FEnv& System, const FDocument& Changes);

	// Whether one of these changes hides something from a role with one of these numbers.
	bool IsHiddenFrom(const FDocument& Changes, const std::set<int64_t>& Roles);

	// The roles nothing can be hidden from, by their numbers, and why: "everybody" who works here has it, a "setting" says who has it,
	// or it is of people "outside".
	std::map<st_id, std::string> NotToHideFrom(const Strata::FEnv& System);

	// Refuses to hide something anew from such a role, or from more than MostRoles at once. What the published version hides already
	// stays as it is: it is closed by itself where it has to be. `View`: a screen under Sudo.
	void RequireHideable(const Strata::FRecordset& View, const FDocument& Changes);

	// The role a change hides something from, as people know it; empty where it is closed.
	std::string NameHiddenFrom(const Strata::FEnv& System, const FNotRole& Hidden);
} // namespace Studio
