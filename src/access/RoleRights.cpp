// What roles say, read from the tables: what one allows, removes and forbids itself, the roles it is built on and those
// built on it, and what that gives together.
#include "basics/Text.h"
#include "Strata/Base.h"
#include "access/AccessPlan.h"
#include "access/RoleRights.h"
#include "records/Environment.h"
#include "settings/Settings.h"

#include <Strata/BaseModels.h>

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{
	std::map<std::string, std::set<FItem>> WhatRoleItselfSays(const Strata::FEnv& Env, st_id Role)
	{
		std::map<std::string, std::set<FItem>> Out;
		const FRecordset Rows = Base::Search(Env["ir.model.access"], FDomain::All({ActiveAccessRows(), FDomain{{.Field = "group_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Role)}}}));
		for (uint32_t Index = 0; Index < Rows.Num(); ++Index)
		{
			const FRecordset Row = Rows[Index];
			const std::string Mode(Row.Get("mode").AsStr());
			for (uint32_t Which = 0; Which < std::size(Operations); ++Which)
			{
				if (Row.Get(Operations.at(Which).first).AsBool())
				{
					Out[Mode].insert({.Target = Row.Get("model_id").AsInt(), .Operation = NumberAs<uint8_t>(1U << Which)});
				}
			}
		}
		const FRecordset Group = Env["res.groups"].Browse({Role});
		for (const auto& [Field, Mode] : {std::pair{"rule_groups", "allow"}, std::pair{"remove_rule_ids", "remove"}, std::pair{"forbid_rule_ids", "forbid"}})
		{
			for (const st_id Rule : Group.Related(Field).Ids())
			{
				Out[Mode].insert({.Target = Rule, .Operation = 0});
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
			for (const st_id Base : Env["res.groups"].Browse({Todo.at(At)}).Related("implied_ids").Ids())
			{
				if (Base == Role)
				{
					std::string Way = RoleName(Env, Role);
					for (st_id Step = Todo.at(At); Step != Role; Step = ReachedFrom[Step])
					{
						Way += " <- " + RoleName(Env, Step);
					}
					throw FError("role " + RoleName(Env, Role) + " cannot be built on itself: " + Way + " <- " + RoleName(Env, Role));
				}
				if (ReachedFrom.emplace(Base, Todo.at(At)).second)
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
			for (const st_id Above : Env.Sudo()["res.groups"].Browse({Found.at(At)}).Related("implied_by_ids").Ids())
			{
				if (Seen.insert(Above).second)
				{
					Found.push_back(Above);
				}
			}
		}
		return Found;
	}

	std::shared_ptr<const FRoleRights> FRoleReader::RightsOf(st_id Role)
	{
		// A list of what is still to do, and no call within a call: nothing says how many roles stand on one another, and a
		// thread has only so much stack.
		std::set<st_id> Begun;
		std::vector<st_id> Todo{Role};
		while (!Todo.empty())
		{
			const st_id Next = Todo.back();
			if (Known.contains(Next))
			{
				Todo.pop_back();
				continue;
			}
			const std::vector<st_id> Bases = SystemEnv["res.groups"].Browse({Next}).Related("implied_ids").Ids();
			if (!Begun.insert(Next).second) // met again: what it is built on is known by now
			{
				Known.insert_or_assign(Next, PutTogether(Next, Bases));
				Todo.pop_back();
				continue;
			}
			for (const st_id Base : Bases)
			{
				if (Known.contains(Base))
				{
					continue;
				}
				if (Begun.contains(Base))
				{
					throw FError("role " + RoleName(SystemEnv, Base) + " is built on itself");
				}
				Todo.push_back(Base);
			}
		}
		return Known.at(Role);
	}

	std::shared_ptr<const FRoleRights> FRoleReader::PutTogether(st_id Role, const std::vector<st_id>& Bases) const
	{
		const auto Made = std::make_shared<FRoleRights>();
		for (const st_id Base : Bases)
		{
			const FRoleRights& Got = *Known.at(Base);
			Made->Allow.insert(Got.Allow.begin(), Got.Allow.end());
			Made->Forbid.insert(Got.Forbid.begin(), Got.Forbid.end());
		}
		std::map<std::string, std::set<FItem>> Own = WhatRoleItselfSays(SystemEnv, Role);
		for (const FItem& Item : Own["remove"])
		{
			Made->Allow.erase(Item);
		}
		Made->Allow.insert(Own["allow"].begin(), Own["allow"].end());
		Made->Forbid.insert(Own["forbid"].begin(), Own["forbid"].end());
		return Made;
	}

	bool IsFirstLoginAdministrator(const Strata::FEnv& SystemEnv)
	{
		const FRecordset First = SystemEnv.Ref("base.user_admin", false);
		return !First.IsEmpty() && First.Get("active").AsBool() && WithBases(SystemEnv, First.Related("group_ids").Ids()).contains(SystemEnv.Ref("base.group_system").Id());
	}

	bool RoleOnlyAdds(const Strata::FEnv& SystemEnv, st_id Role)
	{
		std::vector<st_id> All = BasesOf(SystemEnv, Role);
		All.push_back(Role);
		const FDomain Taking = FDomain{{.Field = "share", .OperatorCode = ST_EQ, .Value = true}} || FDomain{{.Field = "forbid_rule_ids", .OperatorCode = ST_NE, .Value = FValue()}} || FDomain{{.Field = "remove_rule_ids", .OperatorCode = ST_NE, .Value = FValue()}};
		const bool bRows = !Base::Search(SystemEnv["ir.model.access"], FDomain{{.Field = "group_id", .OperatorCode = ST_IN, .Value = FValue::Ids(All)}, {.Field = "mode", .OperatorCode = ST_NE, .Value = "allow"}}).IsEmpty();
		return !bRows && Base::Search(SystemEnv["res.groups"], FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(All)}} && Taking).IsEmpty();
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
