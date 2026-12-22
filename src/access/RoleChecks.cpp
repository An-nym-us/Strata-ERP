// The checks a role goes through when it is saved: it is not built on itself, it does not allow and remove the same
// thing, it does not undo a forbid of a role it is built on, a limit of it to companies limits something, and somebody is
// left who can administer.
#include "access/RoleChecks.h"
#include "access/AccessParts.h"
#include "access/RoleRights.h"

#include <Strata/BaseModels.h>

#include <algorithm>

namespace Strata::Core
{
	namespace
	{
		// An item as a sentence part: "create on sale.order", "the rule 'Confirmed orders'".
		std::string ItemText(const Strata::FEnv& Env, const FItem& Item)
		{
			if (!Item.Operation)
			{
				return "the rule '" + RuleSentence(Owner(Env.Raw()), Item.Target) + "'";
			}
			return std::string(Item.Operation) + " on " + std::string(Env["ir.model"].Browse({Item.Target}).Get("model").AsStr());
		}
	} // namespace

	void RequireRolesAgree(const Strata::FEnv& Asked, const std::vector<st_id>& Roles)
	{
		const Strata::FEnv Env = Asked.Sudo();
		for (const st_id Role : Roles)
		{
			const std::vector<st_id> Bases = BasesOf(Env, Role);
			std::map<std::string, std::set<FItem>> Own = WhatRoleItselfSays(Env, Role);
			for (const FItem& Item : Own["allow"])
			{
				if (Own["remove"].count(Item))
				{
					throw FError("role " + RoleName(Env, Role) + " both allows and removes " + ItemText(Env, Item) + "; keep one of the two");
				}
			}
			for (const st_id Base : Bases)
			{
				const std::set<FItem> Forbidden = WhatRoleItselfSays(Env, Base)["forbid"];
				for (const char* Mode : {"allow", "remove"})
				{
					for (const FItem& Item : Own[Mode])
					{
						if (Forbidden.count(Item))
						{
							throw FError("role " + RoleName(Env, Role) + " cannot " + Mode + " " + ItemText(Env, Item) + ": it is forbidden by " + RoleName(Env, Base) +
							             "; a forbid cannot be undone by a role built on it");
						}
					}
				}
			}
		}
	}

	void RequireLimitMeans(const FRecordset& Line)
	{
		const FRecordset Role = Line.Related("group_id"), Person = Line.Related("user_id");
		if (Line.Related("company_ids").IsEmpty())
		{
			throw FError(NSLOCTEXT("Access", "LimitWhere", "Say in which companies the role counts, or take the line away: without it the role counts in all of them."));
		}
		const std::vector<st_id> Given = Person.Related("group_ids").Ids();
		if (std::find(Given.begin(), Given.end(), Role.Id()) == Given.end())
		{ // it may come with another role, which would go on giving it everywhere
			throw FError(FLocText::Format(NSLOCTEXT("Access", "LimitNotGiven", "{0} was not given the role '{1}' itself, so this line would limit nothing: limit the role it comes with, or give it first."), std::string(Base::DisplayName(Person)), std::string(Base::DisplayName(Role))));
		}
	}

	void KeepPublicLimits(const FRecordset& Lines)
	{
		const Strata::FEnv SystemEnv = Lines.Env().Sudo();
		for (uint32_t Index = 0; Index < Lines.Num(); ++Index)
		{
			if (IsPublicUser(SystemEnv, Lines[Index].Related("user_id")))
			{ // where its role counts is what every stranger may read
				RequireSystemForPublic(Lines.RawEnv());
			}
		}
	}

	// Refuses a limit of a role that another role of the same person brings along everywhere: it would limit nothing.
	static void RequireNotBroughtAlong(const Strata::FEnv& SystemEnv, const FRecordset& Person, const FRecordset& Role)
	{
		const FRoleLimits Limits(Person);
		const FRecordset Given = Person.Related("group_ids");
		for (uint32_t Index = 0; Index < Given.Num(); ++Index)
		{
			if (!Limits.Has(Given.Id(Index)) && WithBases(SystemEnv, {Given.Id(Index)}).count(Role.Id()))
			{
				throw FError(FLocText::Format(NSLOCTEXT("Access", "LimitBrought", "{0} has the role '{1}' everywhere, as it comes with their role '{2}': limit that one too, or take the line for '{1}' away."), std::string(Base::DisplayName(Person)), std::string(Base::DisplayName(Role)), std::string(Base::DisplayName(Given[Index]))));
			}
		}
	}

	void RequireLimitsAllowed(const Strata::FEnv& SystemEnv)
	{
		const FRecordset Limits = Base::Search(SystemEnv["res.groups.limit"], FDomain());
		for (uint32_t Index = 0; Index < Limits.Num(); ++Index)
		{
			const FRecordset Role = Limits[Index].Related("group_id");
			if (DecidesAccess(SystemEnv, WithBases(SystemEnv, {Role.Id()})))
			{
				throw FError(FLocText::Format(NSLOCTEXT("Access", "ManagersEverywhere", "'{0}' manages users, and does so for the whole database: it cannot count in some companies only."), std::string(Base::DisplayName(Role))));
			}
			RequireNotBroughtAlong(SystemEnv, Limits[Index].Related("user_id"), Role);
		}
	}

	void RequireAdministrator(const Strata::FEnv& Env)
	{
		if (IsSuperuser(Env.Raw()))
		{
			return;
		}
		const Strata::FEnv SystemEnv = Env.Sudo();
		const st_id Settings = SystemEnv.Ref("base.group_system").Id();
		// Two at once, each taking a different administrator away, would each still see the other's: the second waits here for
		// the first to end, and then counts what it left (S45).
		Owner(SystemEnv.Raw())->Store().LockRow("res_groups", Settings);
		const std::vector<st_id> Roles = WithBuiltOn(SystemEnv, {Settings});
		// "active" said, so that a request's context (active_test false) cannot count archived people (S42).
		if (Base::Search(SystemEnv["res.users"], FDomain{{"group_ids", ST_IN, FValue::Ids(Roles)}, {"active", ST_EQ, true}}.Limit(1)).IsEmpty())
		{
			throw FError(NSLOCTEXT("Base", "KeepAnAdministrator", "This would leave nobody to administer the database. At least one active user must hold the Settings role."));
		}
	}
} // namespace Strata::Core
