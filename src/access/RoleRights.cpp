// What roles say, read from the tables: what one allows, removes and forbids itself, the roles it is built on and those
// built on it, and what that gives together.
#include "basics/Text.h"
#include "access/AccessPlan.h"
#include "access/RoleRights.h"
#include "settings/Settings.h"

#include <Strata/BaseModels.h>

#include <algorithm>

namespace Strata::Core
{
	std::map<std::string, std::set<FItem>> WhatRoleItselfSays(const Strata::FEnv& Env, st_id Role)
	{
		std::map<std::string, std::set<FItem>> Out;
		const FRecordset Rows = Base::Search(Env["ir.model.access"], FDomain::All({ActiveAccessRows(), FDomain{{"group_id", ST_EQ, FValue::Ref(Role)}}}));
		for (uint32_t Index = 0; Index < Rows.Num(); ++Index)
		{
			const FRecordset Row = Rows[Index];
			const std::string Mode(Row.Get("mode").AsStr());
			for (const auto& [Field, Operation] : Operations)
			{
				if (Row.Get(Field).AsBool())
				{
					Out[Mode].insert({Row.Get("model_id").AsInt(), Operation});
				}
			}
		}
		const FRecordset Group = Env["res.groups"].Browse({Role});
		for (const auto& [Field, Mode] : {std::pair{"rule_groups", "allow"}, std::pair{"remove_rule_ids", "remove"}, std::pair{"forbid_rule_ids", "forbid"}})
		{
			for (const st_id Rule : Group.Related(Field).Ids())
			{
				Out[Mode].insert({Rule, nullptr});
			}
		}
		return Out;
	}

	std::string RoleName(const Strata::FEnv& Env, st_id Role)
	{
		return "'" + std::string(Env["res.groups"].Browse({Role}).Get("name").AsStr()) + "'";
	}

	std::vector<st_id> BasesOf(const Strata::FEnv& Env, st_id Role)
	{
		std::vector<st_id> Found;
		std::map<st_id, st_id> ReachedFrom;
		std::vector<st_id> Todo{Role};
		for (size_t At = 0; At < Todo.size(); ++At)
		{
			for (const st_id Base : Env["res.groups"].Browse({Todo[At]}).Related("implied_ids").Ids())
			{
				if (Base == Role)
				{
					std::string Way = RoleName(Env, Role);
					for (st_id Step = Todo[At]; Step != Role; Step = ReachedFrom[Step])
					{
						Way += " <- " + RoleName(Env, Step);
					}
					throw FError("role " + RoleName(Env, Role) + " cannot be built on itself: " + Way + " <- " + RoleName(Env, Role));
				}
				if (ReachedFrom.emplace(Base, Todo[At]).second)
				{
					Found.push_back(Base);
					Todo.push_back(Base);
				}
			}
		}
		return Found;
	}

	std::set<st_id> WithBases(const Strata::FEnv& SystemEnv, const std::vector<st_id>& Held)
	{
		std::set<st_id> Roles(Held.begin(), Held.end());
		for (const st_id Role : Held)
		{
			const std::vector<st_id> Bases = BasesOf(SystemEnv, Role);
			Roles.insert(Bases.begin(), Bases.end());
		}
		return Roles;
	}

	std::vector<st_id> WithBuiltOn(const Strata::FEnv& Env, const std::vector<st_id>& Roles)
	{
		std::vector<st_id> Found = Roles;
		std::set<st_id> Seen(Roles.begin(), Roles.end());
		for (size_t At = 0; At < Found.size(); ++At)
		{
			for (const st_id Above : Env.Sudo()["res.groups"].Browse({Found[At]}).Related("implied_by_ids").Ids())
			{
				if (Seen.insert(Above).second)
				{
					Found.push_back(Above);
				}
			}
		}
		return Found;
	}

	const FRoleRights& FRoleReader::RightsOf(st_id Role)
	{
		if (const auto Found = Known.find(Role); Found != Known.end())
		{
			return Found->second;
		}
		if (!Busy.insert(Role).second)
		{
			throw FError("role " + RoleName(SystemEnv, Role) + " is built on itself");
		}
		FRoleRights Out;
		for (const st_id Base : SystemEnv["res.groups"].Browse({Role}).Related("implied_ids").Ids())
		{
			const FRoleRights& Got = RightsOf(Base);
			Out.Allow.insert(Got.Allow.begin(), Got.Allow.end());
			Out.Forbid.insert(Got.Forbid.begin(), Got.Forbid.end());
		}
		std::map<std::string, std::set<FItem>> Own = WhatRoleItselfSays(SystemEnv, Role);
		for (const FItem& Item : Own["remove"])
		{
			Out.Allow.erase(Item);
		}
		Out.Allow.insert(Own["allow"].begin(), Own["allow"].end());
		Out.Forbid.insert(Own["forbid"].begin(), Own["forbid"].end());
		Busy.erase(Role);
		return Known[Role] = std::move(Out);
	}

	bool RoleOnlyAdds(const Strata::FEnv& SystemEnv, st_id Role)
	{
		std::vector<st_id> All = BasesOf(SystemEnv, Role);
		All.push_back(Role);
		const FDomain Taking = FDomain{{"share", ST_EQ, true}} || FDomain{{"forbid_rule_ids", ST_NE, FValue()}} || FDomain{{"remove_rule_ids", ST_NE, FValue()}};
		const bool bRows = !Base::Search(SystemEnv["ir.model.access"], FDomain{{"group_id", ST_IN, FValue::Ids(All)}, {"mode", ST_NE, "allow"}}).IsEmpty();
		return !bRows && Base::Search(SystemEnv["res.groups"], FDomain{{"id", ST_IN, FValue::Ids(All)}} && Taking).IsEmpty();
	}

	// Odoo's groups list read against the roles someone holds: "a,b,!c" lets through whoever
	// holds a or b and does not hold c, and "!c" alone everyone but c's holders. A role no
	// installed app has is held by nobody, and an empty list lets nobody through.
	bool PassesRoles(const Strata::FEnv& SystemEnv, const FRights& Rights, const std::vector<std::string>& Named)
	{
		bool bAsksForOne = false;
		bool bHoldsOne = false;
		for (const std::string& Entry : Named)
		{
			const bool bNot = Entry.front() == '!';
			const std::string Name(Core::Trimmed(std::string_view(Entry).substr(bNot ? 1 : 0))); // "! a" as "!a"
			const std::optional<bool> bSwitch = SwitchFor(Owner(SystemEnv.Raw()), Name);
			const bool bHolds = bSwitch ? *bSwitch : Rights.HoldsNamed(Name);
			if (bNot && bHolds)
			{
				return false;
			}
			bAsksForOne = bAsksForOne || !bNot;
			bHoldsOne = bHoldsOne || bHolds; // of one asked for: holding one named with "!" has answered already
		}
		return !Named.empty() && (bHoldsOne || !bAsksForOne);
	}
} // namespace Strata::Core
