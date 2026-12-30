// Roles: what they are built on, who holds them and in which companies, and who holds a role.
#pragma once

#include <base/models/res_groups_privilege.h>
#include <base/models/res_users.h>

#include <algorithm>

namespace Strata
{

	// class Groups(models.Model):
	//     _name = 'res.groups'
	//
	// A role. It can be built on other roles (implied_ids): it then has what they
	// have, and stays linked to them. What it changes on top is its own rows: in
	// ir.model.access (mode allow, remove or forbid) and in the three rule
	// switches. A remove takes back an allow of a role it is built on, for this
	// role only; a forbid holds for every role built on this one and can never be
	// undone by them. The checks that keep that true run when a role is saved.
	struct FResGroups : TModel<FResGroups>
	{
		STRATA_MODEL_CLASS(FResGroups)
		static constexpr auto _name = "res.groups";
		static constexpr auto _description = "Access Groups";
		static constexpr auto _order = "full_name, id";
		static constexpr auto _rec_name = "full_name";

		FChar Name = Char("name").Required();
		// The name under its heading, as Odoo 19 shows a role: "Sales / Administrator".
		FChar FullName = Char("full_name").String("Role").Compute("_compute_full_name").Depends({"name", "privilege_id.name"}).Store();
		Strata::FText Comment = Text("comment");
		FBoolean Share = Boolean("share").String("Share Group").Default(false).Help("Group created to set access rights for sharing data with some users.");
		FInteger Sequence = Integer("sequence");
		FInteger SessionDays = Integer("session_days").String("Days a login lasts").Groups("base.group_system").Help("People with this role are logged out after this many days without use. 0: as in the settings. Where roles differ, the fewest days count.").Default(0);
		FConstraint SessionDaysInBounds = Check("session_days_in_bounds", FDomain{{.Field = "session_days", .OperatorCode = ST_GE, .Value = 0}, {.Field = "session_days", .OperatorCode = ST_LE, .Value = 3650}}, "The days a login lasts are from 1 to 3650, or 0 for what the settings say.");
		TMany2one<FResGroupsPrivilege> PrivilegeId = Many2one("privilege_id", "res.groups.privilege").String("Privilege").Index();
		FMany2many UserIds = Many2many("user_ids", "res.users").Relation("res_groups_users_rel", "gid", "uid").String("Users");
		FOne2many ModelAccess = One2many("model_access", "ir.model.access", "group_id").String("Access Controls");
		// The roles this one is built on ("Inherits" in Odoo), and those built on it.
		FMany2many ImpliedIds = Many2many("implied_ids", "res.groups").Relation("res_groups_implied_rel", "gid", "hid").String("Inherits").Help("Users of this group automatically inherit those groups");
		FMany2many ImpliedByIds = Many2many("implied_by_ids", "res.groups").Relation("res_groups_implied_rel", "hid", "gid").String("Implying Groups");
		// Record rules switched on for this role: allowing (Odoo's), forbidding, and not passing on an allow of a base role.
		FMany2many RuleGroups = Many2many("rule_groups", "ir.rule").Relation("rule_group_rel", "group_id", "rule_group_id").String("Rules");
		FMany2many ForbidRuleIds = Many2many("forbid_rule_ids", "ir.rule").Relation("rule_group_forbid_rel", "group_id", "rule_group_id").String("Forbidding Rules");
		FMany2many RemoveRuleIds = Many2many("remove_rule_ids", "ir.rule").Relation("rule_group_remove_rel", "group_id", "rule_group_id").String("Removed Rules");
		FOne2many LimitIds = One2many("limit_ids", "res.groups.limit", "group_id").String("People for whom it counts in some companies only").Copy(true); // a copy has the same people
		// What the role may do, counted with the roles it is built on, for the Settings screen: a
		// JSON document {"models": [{"model", "name", "read", "write", "create", "unlink", "never": [...]}],
		// "rules": [{"model", "text", "forbid"}], "rest": whether it also has every model no role is
		// given}. Worked out when read, never stored (src/access/RoleSummary.cpp).
		FJson AccessSummary = Json("access_summary").String("What it may do").Compute("_compute_access_summary").Depends({"implied_ids", "rule_groups", "forbid_rule_ids", "remove_rule_ids", "model_access.model_id", "model_access.mode", "model_access.perm_read", "model_access.perm_write", "model_access.perm_create", "model_access.perm_unlink", "model_access.active"});

		STRATA_METHOD("_compute_full_name", ComputeFullName)
		void ComputeFullName_Implementation()
		{
			for (const FResGroups& Role : *this)
			{
				const FRecordset Heading = Role.Related("privilege_id");
				Role.FullName = Heading.IsEmpty() ? std::string(Role.Name) : std::string(Heading.Get("name").AsStr()) + " / " + std::string(Role.Name);
			}
		}
	};

	// A role a person holds in chosen companies only (Strata's own; the owner, 2026-12-12). Without such a row a role
	// counts in every company. Every record is held to the roles that count in its own company; what belongs to no
	// company, to those that count in all the companies the person is working in. When the last of its companies is
	// deleted the row stays, and the role counts nowhere.
	struct FResGroupsLimit : TModel<FResGroupsLimit>
	{
		STRATA_MODEL_CLASS(FResGroupsLimit)
		static constexpr auto _name = "res.groups.limit";
		static constexpr auto _description = "Role in Some Companies";
		static constexpr auto _order = "id";

		TMany2one<FResUsers> UserId = Many2one("user_id", "res.users").String("User").Required().Index().OnDelete(Cascade);
		TMany2one<FResGroups> GroupId = Many2one("group_id", "res.groups").String("Role").Required().Index().OnDelete(Cascade);
		FMany2many CompanyIds = Many2many("company_ids", "res.company").Relation("res_groups_limit_company_rel", "limit_id", "company_id").String("Counts in");

		FConstraint Once = Unique("user_group_uniq", {"user_id", "group_id"}, "This role has a line for this person already: add the company to it.");
	};

	namespace Base
	{
		// The people who hold a role, given to them or had through one that is built on it, the system user apart:
		//   Base::HoldersOf(Env(), "base.group_system")
		inline FRecordset HoldersOf(const FEnv& Env, std::string_view Role)
		{
			const FEnv SystemEnv = Env.Sudo();
			std::vector<st_id> Roles = {SystemEnv.Ref(Role).Id()};
			for (size_t Count = 0; Count != Roles.size();)
			{
				Count = Roles.size();
				for (const st_id Above : Search(SystemEnv["res.groups"], FDomain{{.Field = "implied_ids", .OperatorCode = ST_IN, .Value = FValue::Ids(Roles)}}).Ids())
				{
					if (std::ranges::find(Roles, Above) == Roles.end())
					{
						Roles.push_back(Above);
					}
				}
			}
			return Search(SystemEnv["res.users"], FDomain{{.Field = "group_ids", .OperatorCode = ST_IN, .Value = FValue::Ids(Roles)}, {.Field = "id", .OperatorCode = ST_NE, .Value = 1}});
		}
	} // namespace Base

} // namespace Strata
