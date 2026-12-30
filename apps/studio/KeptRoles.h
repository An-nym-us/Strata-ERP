// Parts of a screen that are kept to roles, while roles and apps come and go: what was kept from somebody stays kept from them.
#pragma once

#include "Documents.h"
#include "KeptThings.h"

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
} // namespace Studio
