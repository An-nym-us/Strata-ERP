// What people may not change of who may do what, whatever their roles: the roles, access rows and external ids apps ship,
// the rows Strata keeps of models and apps, and the system user with the roles it holds.
#pragma once

#include "access/Access.h"

#include <functional>

namespace Strata::Core
{

	// Runs `Save`, a create or write, and gives back what it returns. Outside the system it runs as
	// one step that `Check` then looks at, as saved: a refusal (Check throws) undoes it. The saved
	// records are checked, not the values given, so a value the save takes from elsewhere (a
	// default_<field> in the context, a default method) is checked as well.
	FRecordset SaveChecked(const FRecordset& Records, const std::function<FRecordset()>& Save, const std::function<void(const FRecordset&)>& Check);
	// A write that `Check` looks at before (the records as they were) and after (as they are now).
	bool WriteChecked(TCall<bool(FVals)>& Self, const FVals& Vals, void (*Check)(const FRecordset&));

	// Refuses, unless the environment is the system's, any of these external ids whose module is
	// not one no app can have (IsOutsideApps: "__export__", "__import__"). Which roles and access
	// rows an app owns is read from its ids; its install loads its files onto the records they
	// name, and its upgrades delete those its files no longer list. An id made, moved or deleted
	// from outside under a name an app has, or may have once it is mounted, would make the app's
	// role editable, or have the app overwrite or delete a record that is not its own.
	void RequireNotAppIds(const FRecordset& Ids);
	// Refuses, unless the environment is the system's, to change a role an app ships in
	// any way but its users and how long their logins last, or its access rows at all: the app's files say what such a
	// role may do, and say it again at every upgrade. A role built on it is the way to change that.
	void RequireOwnRoles(const FRecordset& Roles, bool bOnlyPeople);
	// The same for access rows: a row an app ships, or one on a role an app ships.
	void RequireOwnRows(const FRecordset& Rows); // and KeepPublicRights for the roles they give
	// Refuses, unless the environment is the system's, a change to what a role an app ships is
	// built on that is made from the other side of the link, where RequireOwnRoles does not see
	// it: a role put under it or taken from under it through implied_by_ids (written, created,
	// copied), or a role it is built on deleted. The app's files say what its roles are built on.
	void RequireAppBasesKept(const FRecordset& Changed);
	// Refuses, unless the environment is the system's, to delete a role the system user holds, or one the public user holds
	// or holds through another (what every stranger may do).
	void KeepSystemAndPublicRoles(const FRecordset& Roles);
	// Refuses, unless the environment is the system's, a change to what any of these roles may do (its rules, its access
	// rows) when the public user holds it or holds it through another: it is what every stranger may do.
	void KeepPublicRights(const FRecordset& Roles);
	// Runs `Save`, a create or write of roles with `Vals`, and outside the system refuses it,
	// undone, when it changed what a role an app ships is built on (implied_by_ids), which roles
	// the system user holds (user_ids), or which roles the public user holds and what they are
	// built on (user_ids, implied_by_ids, implied_ids): what every stranger may do. These are links
	// written from the other side, where the guards of the app's role and of those users do not see
	// them. `Before` is the roles written as they were (nothing for a create); `Save` returns them as they are after.
	FRecordset SaveRoles(const FRecordset& Before, const FVals& Vals, const std::function<FRecordset()>& Save);

	// Whether a write of roles says nothing of what they may do: only who holds them, and for how many days they stay logged in.
	bool OnlyPeople(const FVals& Vals);
	// The records one many2one field of these records points at, each once, in the order first met.
	std::vector<st_id> LinkedIds(const FRecordset& Records, std::string_view Field);
	// The models whose rows only the system writes refuse every create, write and delete of anybody else.
	void DefineSystemKept(FAppDef& App);

} // namespace Strata::Core
