// Record rules: which records of a model an operation may touch.
#pragma once

#include <base/models/ir_model.h>

namespace Strata
{

	// class IrRule(models.Model):
	//     _name = 'ir.rule'
	//
	// A record rule: which records of a model an operation may touch. Rules are
	// declared in C++ next to their model, each with a sentence an administrator
	// reads (`name`); domain_force is the condition printed for people and
	// imports, never read back. A global rule holds for everyone; any other is
	// switched on per role (res.groups' rule_groups, forbid_rule_ids,
	// remove_rule_ids). Rows are written by Strata only.
	struct FIrRule : TModel<FIrRule>
	{
		STRATA_MODEL_CLASS(FIrRule)
		static constexpr auto _name = "ir.rule";
		static constexpr auto _description = "Record Rule";
		static constexpr auto _order = "model_id desc, id";

		FChar Name = Char("name").Index();
		FBoolean Active = Boolean("active").Default(true).Help("If you uncheck the active field, it will disable the record rule without deleting it (if you delete a native record rule, it may be re-created when you reload the module).");
		TMany2one<FIrModel> ModelId = Many2one("model_id", "ir.model").String("Model").Required().Index().OnDelete(Cascade);
		FMany2many Groups = Many2many("groups", "res.groups").Relation("rule_group_rel", "rule_group_id", "group_id");
		Strata::FText DomainForce = Text("domain_force").String("Domain");
		FBoolean PermRead = Boolean("perm_read").String("Read").Default(true);
		FBoolean PermWrite = Boolean("perm_write").String("Write").Default(true);
		FBoolean PermCreate = Boolean("perm_create").String("Create").Default(true);
		FBoolean PermUnlink = Boolean("perm_unlink").String("Delete").Default(true);
		// Declared, not worked out from `groups` as in Odoo: a rule switched on for no role is not global here.
		FBoolean Global = Boolean("global").Default(false).Help("If no group is specified the rule is global and applied to everyone");
	};

} // namespace Strata
