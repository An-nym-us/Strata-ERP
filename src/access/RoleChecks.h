// The checks a role goes through when it, an access row, a record rule or a limit is saved.
#pragma once

#include "access/Access.h"

#include <vector>

namespace Strata::Core
{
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
