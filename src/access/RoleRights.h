// What roles say: what each allows, removes and forbids, itself and through the roles it is built on. The checks a role
// goes through, the plan of what a user may do and the summary of a role are all made from this.
#pragma once

#include "access/Access.h"

#include <array>
#include <compare>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{
	class FRights;

	// The operations on a model: the field of an access row that switches each on, and its word. In the order of the st_perm bits.
	inline constexpr std::array<std::pair<const char*, const char*>, 4> Operations{{{"perm_read", "read"}, {"perm_write", "write"}, {"perm_create", "create"}, {"perm_unlink", "unlink"}}};

	// One thing a role can allow, remove or forbid: an operation on a model (by its
	// ir.model id), or a record rule (Operation 0, by its ir.rule id).
	struct FItem
	{
		st_id Target = 0;
		uint8_t Operation = 0; // its st_perm bit, never its word: two files need not have a word at one address (825)
		auto operator<=>(const FItem&) const = default;
	};

	// The access rows in force: an archived row gives and takes nothing (Odoo reads only active
	// ones), also when the context asks searches for archived records (active_test false).
	inline FDomain ActiveAccessRows()
	{
		return {{.Field = "active", .OperatorCode = ST_EQ, .Value = true}};
	}

	// What one role says itself, by mode ("allow", "remove", "forbid").
	std::map<std::string, std::set<FItem>> WhatRoleItselfSays(const Strata::FEnv& Env, st_id Role);
	// Its name in quotes, as messages give it.
	std::string RoleName(const Strata::FEnv& Env, st_id Role);
	// Every role `Role` is built on, directly or through others, nearest first. Refuses a
	// role that would be built on itself, naming the way round.
	std::vector<st_id> BasesOf(const Strata::FEnv& Env, st_id Role);
	// These roles, with every role they are built on. A remove does not take membership away.
	std::set<st_id> WithBases(const Strata::FEnv& SystemEnv, const std::vector<st_id>& Held);
	// Whether the first login (base.user_admin) still is an administrator: it is there, not archived, and holds the Settings role.
	bool IsFirstLoginAdministrator(const Strata::FEnv& SystemEnv);
	// These roles and every role built on them, directly or through others: the roles whose
	// bases change when one of these gets another base.
	std::vector<st_id> WithBuiltOn(const Strata::FEnv& Env, const std::vector<st_id>& Roles);
	// Whether roles pass a list of them by name ("sale.group_sale_manager", "!base.group_system").
	bool PassesRoles(const Strata::FEnv& SystemEnv, const FRights& Rights, const std::vector<std::string>& Named);

	// What one role allows and forbids, with the roles it is built on:
	//   Allow = (what its bases allow) - what it removes itself + what it allows itself
	//   Forbid = what its bases forbid + what it forbids itself (never taken away)
	// so a remove holds for the role and those built on it, and a forbid for every role built on it.
	struct FRoleRights
	{
		std::set<FItem> Allow{}, Forbid{};
	};
	// Works that out from the tables, each role once however many are built on it.
	class FRoleReader
	{
	public:
		// `InSystemEnv` reads as the system.
		explicit FRoleReader(const Strata::FEnv& InSystemEnv)
			: SystemEnv(InSystemEnv)
		{
		}
		FRoleReader(const FRoleReader&) = delete;
		FRoleReader& operator=(const FRoleReader&) = delete;
		FRoleReader(FRoleReader&&) = delete;
		FRoleReader& operator=(FRoleReader&&) = delete;
		~FRoleReader() = default;
		std::shared_ptr<const FRoleRights> RightsOf(st_id Role);

	private:
		// What a role says itself, on top of the roles it is built on, which are all in `Known`.
		[[nodiscard]] std::shared_ptr<const FRoleRights> PutTogether(st_id Role, const std::vector<st_id>& Bases) const;

		const Strata::FEnv SystemEnv;
		std::map<st_id, std::shared_ptr<const FRoleRights>> Known{}; // the roles worked out already
	};

	// What a role may do, as the Settings screen shows it (res.groups' access_summary): for each
	// model what the role and the roles it is built on allow, less what they forbid, and the record
	// rules switched on for it. It is the working-out a user's access is built from (FRoleReader),
	// for this role alone; what holds for everyone whatever their roles is not a role's and is left out.
	std::string RoleSummary(const Strata::FEnv& SystemEnv, st_id Role);

} // namespace Strata::Core
