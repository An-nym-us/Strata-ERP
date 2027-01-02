// When a change of who may do what is looked at: the creates, writes and deletes of roles, access rows, record rules,
// limits and external ids, each with the checks (RoleChecks.h) and the refusals (ShippedRecords.h) that go with it.
#include "access/Access.h"
#include "Strata/Base.h"
#include "access/RoleChecks.h"
#include "access/RoleRights.h"
#include "access/ShippedRecords.h"
#include "models/Definitions.h"
#include "records/Environment.h"

#include <Strata/BaseModels.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		// The checks, as methods run when the fields they watch are written (Odoo's @api.constrains).
		constexpr TMethod<void()> CheckRoles{"_check_role"};                       // res.groups: its own rule switches
		constexpr TMethod<void()> CheckBases{"_check_implied_ids"};                // res.groups: what it is built on, for it and every role built on it
		constexpr TMethod<void()> CheckBuiltOnThis{"_check_implied_by_ids"};       // res.groups: roles newly built on it
		constexpr TMethod<void()> CheckAccessRows{"_check_access_rows"};           // ir.model.access: the roles of its rows
		constexpr TMethod<void()> CheckRuleRoles{"_check_rule_roles"};             // ir.rule: the roles it is switched on for
		constexpr TMethod<void()> ComputeAccessSummary{"_compute_access_summary"}; // res.groups: what the role may do, to show
		constexpr TMethod<void()> CheckLimits{"_check_limits"};                    // res.groups.limit: it names a company, and no role that manages users
		constexpr TMethod<void()> CheckAdministrator{"_check_administrator"};      // res.users, res.groups: somebody is left who administers
		// The fields of a role that say what it may do: its rule switches. Its access rows (model_access) are guarded by the
		// rows' own create, write and delete, whichever side they are written from (RequireOwnRows).
		constexpr auto FieldsOfRights = std::to_array<const char*>({"rule_groups", "forbid_rule_ids", "remove_rule_ids"});

		// res.groups: what a role is checked for when it is saved or deleted, and what it may do, to show.
		void DefineRoleMethods(FAppDef& App)
		{
			FModelBuilder(ModelDefOf(App, "res.groups"))
				.Method(ComputeAccessSummary, [](TCall<void()>& Self)
			{
				const Strata::FEnv SystemEnv = Self.Env().Sudo();
				for (uint32_t Index = 0; Index < Self.Num(); ++Index)
				{
					Self[Index].Set("access_summary", FValue(RoleSummary(SystemEnv, Self.Id(Index))));
				}
			}).Method(CheckRoles, [](TCall<void()>& Self)
			{ RequireRolesAgree(Self.Env(), Self.Ids()); })
				.Constrains("_check_role", {"rule_groups", "forbid_rule_ids", "remove_rule_ids"})
				// A new base reaches every role built on this one too: each is checked against its bases as they are now.
				// (A forbid added to the role itself is not checked against them: the forbid wins over their allows.)
				.Method(CheckBases, [](TCall<void()>& Self)
			{
				HoldRoles(Self.Env());
				RequireRolesAgree(Self.Env(), WithBuiltOn(Self.Env(), Self.Ids()));
				RequireLimitsAllowed(Self.Env().Sudo());
			}).Constrains("_check_implied_ids", {"implied_ids"})
				.Method(CheckBuiltOnThis, [](TCall<void()>& Self)
			{
				HoldRoles(Self.Env());
				RequireRolesAgree(Self.Env(), WithBuiltOn(Self.Env(), Self.Related("implied_by_ids").Ids()));
				RequireLimitsAllowed(Self.Env().Sudo());
			}).Constrains("_check_implied_by_ids", {"implied_by_ids"})
				.Method(CheckAdministrator, [](TCall<void()>& Self)
			{ RequireAdministrator(Self.Env()); })
				.Constrains("_check_administrator", {"user_ids", "implied_ids"})
				.Method(Base::Create, [](TCall<FRecordset(FVals)>& Self, FVals Vals)
			{ return SaveRoles(Self.Browse(nullptr, 0), Vals, [&]
			  { return Self.Super(Vals); }); })
				.Method(Base::Write, [](TCall<bool(FVals)>& Self, FVals Vals)
			{
				RequireOwnRoles(Self, OnlyPeople(Vals));
				if (std::ranges::any_of(FieldsOfRights, [&](const char* Field)
				{ return Vals.Has(Field); }))
				{
					KeepPublicRights(Self);
				}
				bool bDone = false;
				SaveRoles(Self, Vals, [&]
				{
					bDone = Self.Super(Vals);
					return FRecordset(Self.RawEnv(), Self.Raw());
				});
				return bDone;
			}).Method(Base::Unlink, [](TCall<bool()>& Self)
			{
				RequireOwnRoles(Self, false);
				RequireAppBasesKept(Self.Related("implied_by_ids"));
				KeepSystemAndPublicRoles(Self);
				const Strata::FEnv Env = Self.Env();
				const bool bDone = Self.Super();
				RequireAdministrator(Env);
				return bDone;
			});
		}

		// res.groups: what an app asks about roles.
		void DefineRoleQuestions(FAppDef& App)
		{
			FModelBuilder(ModelDefOf(App, "res.groups")).Method(Base::IsRoleHeldAnywhere, [](TCall<bool()>& Self)
			{
				const FEntry Env = HostEnv(Self);
				return HoldsAny(Env, Self.Ids());
			});
		}

		// ir.model.data: which records an app owns is read from its external ids.
		void DefineExternalIdMethods(FAppDef& App)
		{
			FModelBuilder(ModelDefOf(App, "ir.model.data"))
				.Method(Base::Create, [](TCall<FRecordset(FVals)>& Self, FVals Vals)
			{ return SaveChecked(Self, [&]
			  { return Self.Super(Vals); }, RequireNotAppIds); })
				.Method(Base::Write, [](TCall<bool(FVals)>& Self, FVals Vals)
			{ return WriteChecked(Self, Vals, RequireNotAppIds); })
				.Method(Base::Unlink, [](TCall<bool()>& Self)
			{
				RequireNotAppIds(Self);
				return Self.Super();
			});
		}

		// ir.model.access: what a role is given here is checked with the rest of the role.
		void DefineAccessRowMethods(FAppDef& App)
		{
			FModelBuilder(ModelDefOf(App, "ir.model.access"))
				.Method(CheckAccessRows, [](TCall<void()>& Self)
			{
				RequireRolesAgree(Self.Env(), LinkedIds(Self, "group_id"));
				RequireLimitsAllowed(Self.Env().Sudo());
			}).Constrains("_check_access_rows", {"group_id", "model_id", "mode", "perm_read", "perm_write", "perm_create", "perm_unlink", "active"})
				.Method(Base::Create, [](TCall<FRecordset(FVals)>& Self, FVals Vals)
			{ return SaveChecked(Self, [&]
			  { return Self.Super(Vals); }, RequireOwnRows); })
				.Method(Base::Write, [](TCall<bool(FVals)>& Self, FVals Vals)
			{ return WriteChecked(Self, Vals, RequireOwnRows); })
				.Method(Base::Unlink, [](TCall<bool()>& Self)
			{
				RequireOwnRows(Self);
				return Self.Super();
			});
		}

		// ir.rule: the roles a record rule is switched on for.
		void DefineRuleMethods(FAppDef& App)
		{
			FModelBuilder(ModelDefOf(App, "ir.rule"))
				.Method(CheckRuleRoles, [](TCall<void()>& Self)
			{
				std::vector<st_id> Roles;
				for (uint32_t Index = 0; Index < Self.Num(); ++Index)
				{
					for (const st_id Role : Self[Index].Related("groups").Ids())
					{
						Roles.push_back(Role);
					}
				}
				RequireRolesAgree(Self.Env(), Roles);
			}).Constrains("_check_rule_roles", {"groups"});
		}

		// The limits of roles to companies are asked again whenever what they rest on changes.
		void DefineLimitMethods(FAppDef& App)
		{
			FModelBuilder(ModelDefOf(App, "res.groups.limit")).Method(CheckLimits, [](TCall<void()>& Self)
			{
				KeepPublicLimits(Self);
				for (uint32_t Index = 0; Index < Self.Num(); ++Index)
				{
					RequireLimitMeans(Self[Index]);
				}
				RequireLimitsAllowed(Self.Env().Sudo());
			}).Constrains("_check_limits", {"user_id", "group_id", "company_ids"})
				.Method(Base::Write, [](TCall<bool(FVals)>& Self, FVals Vals)
			{
				KeepPublicLimits(Self); // the lines as they were: the check above sees them as they are after
				return Self.Super(Vals);
			}).Method(Base::Unlink, [](TCall<bool()>& Self)
			{
				KeepPublicLimits(Self);
				return Self.Super();
			});
			for (const auto& [Model, Roles] : {std::pair("res.users", "group_ids"), std::pair("res.groups", "user_ids")})
			{
				FModelBuilder(ModelDefOf(App, Model)).Method(CheckLimits, [](TCall<void()>& Self)
				{ RequireLimitsAllowed(Self.Env().Sudo()); })
					.Constrains("_check_limits", {Roles});
			}
		}

		// res.users: after a change of who is active or of someone's roles, an administrator is left.
		void DefineAdministratorCheck(FAppDef& App)
		{
			FModelBuilder(ModelDefOf(App, "res.users")).Method(CheckAdministrator, [](TCall<void()>& Self)
			{ RequireAdministrator(Self.Env()); })
				.Constrains("_check_administrator", {"active", "group_ids"});
		}
	} // namespace

	void DefineAccessMethods(FAppDef& App)
	{
		DefineRoleMethods(App);
		DefineRoleQuestions(App);
		DefineExternalIdMethods(App);
		DefineAccessRowMethods(App);
		DefineRuleMethods(App);
		DefineSystemKept(App);
		DefineLimitMethods(App);
		DefineAdministratorCheck(App);
	}
} // namespace Strata::Core
