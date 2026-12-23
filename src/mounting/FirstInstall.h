// What a new database starts with that is not in a data file (FirstInstall.cpp): base's users, and what people change.
#pragma once

#include "records/Environment.h"

namespace Strata::Core
{
	// What a new database gets that is not in a data file, because people change it: the first company, which currencies are in use.
	void BaseFirstInstall(const Strata::FEnv& Env);
	// Whether base still has to make its users: res_users is empty (a new database, or one made before
	// there were users). Read from the users themselves, not from an external id; users without user 1
	// (the system) throw, as everything the system does would name a user who is not there.
	bool NeedsBaseUsers(const Strata::FEnv& Env);
	// The system user (id 1, base.user_root, who never logs in) and the first administrator (id 2,
	// base.user_admin, password "admin" to be changed at the first login), when NeedsBaseUsers.
	// Records made before there is one name no one as their maker (uid 0).
	void BaseUsers(FEnv& Env);
	// review: fable: the public user (base.user_public, Odoo's): whoever is not logged in works as this user, archived, with
	// no password and only the Public role, so it never logs in and reads only what record rules let the public read. Made
	// when base is set up and missing, in a new database and in one from before it existed alike, and made again where
	// its row is gone; where only its external id is gone, the id is given back to the user with the login '__public__'.
	void PublicUser(FEnv& Env);
	// review: at the end of every sync of the apps (a start, an install, an upgrade: after the data files and every hook)
	// and of every uninstall, as the system: the public user is there, holds base.group_public and nothing else, no line
	// limits its roles to some companies, and it has no password. Anything else, whoever gave it (SQL, the system in an
	// earlier run, an app's data file or hook: ROADMAP 458 waits for the owner), is put back, and what was is written to
	// the log and to a notice for the operator. What base.group_public is built on is left as it is, and said in the same
	// way (458 too). Its name, contact, company, login and archived state are put back only with a lost external id: outside
	// the system nobody changes them (res_users.cpp).
	void KeepPublicUserAsShipped(FEnv& Env);
} // namespace Strata::Core
