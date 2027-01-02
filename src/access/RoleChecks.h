// The checks a role goes through when it, an access row, a record rule or a limit is saved.
#pragma once

#include "access/Access.h"

#include <vector>

namespace Strata::Core
{
	// Who holds which role, and what each role is built on, stay as they are for this transaction until it ends: whoever else
	// saves some of it waits. What was read of what roles are built on is let go of, so that it is read as the one before left
	// it. Two at once would each check their role against the roles from before the other's save, and could build two roles on
	// each other, whose holders are then refused everything (503), or each take away one of the last two administrators (S45).
	void HoldRoles(const Strata::FEnv& Asked);
	// Refuses any of these roles that would be built on itself, that allows and removes one
	// thing, or that allows or removes what a role it is built on forbids. A forbid of the role
	// itself next to its own allow is let be: the forbid wins anyway.
	// Everything of every role is looked at, also what whoever saves one may not see.
	void RequireRolesAgree(const Strata::FEnv& Asked, const std::vector<st_id>& Roles);
	// Refuses a line of res.groups.limit that says nothing: one without companies, or for a role its person was not given.
	void RequireLimitMeans(const FRecordset& Line);
	// Refuses, outside the system, any of these lines that is for the public user (RequireSystemForPublic): made, changed,
	// taken from it or deleted.
	void KeepPublicLimits(const FRecordset& Lines);
	// Refuses a limit on a role whose holders manage users: they do so for the whole database.
	void RequireLimitsAllowed(const Strata::FEnv& SystemEnv);
} // namespace Strata::Core
