// The menus a client draws.
#pragma once

#include <Strata/Model.h>

namespace Strata
{

	// class IrUiMenu(models.Model):
	//     _name = 'ir.ui.menu'
	struct FIrUiMenu : TModel<FIrUiMenu>
	{
		STRATA_MODEL_CLASS(FIrUiMenu)
		static constexpr auto _name = "ir.ui.menu";
		static constexpr auto _description = "Menu";
		static constexpr auto _order = "sequence, id";

		FChar Name = Char("name").String("Menu").Required();
		FBoolean Active = Boolean("active").Default(true);
		FInteger Sequence = Integer("sequence").Default(10);
		TMany2one<FIrUiMenu> ParentId = Many2one("parent_id", "ir.ui.menu").String("Parent Menu").Index().OnDelete(Restrict);
		TOne2many<FIrUiMenu> ChildId = One2many("child_id", "ir.ui.menu", "parent_id").String("Child IDs");
		FChar WebIcon = Char("web_icon").String("Web Icon File");
		// What the entry opens, written as Odoo keeps it: "ir.actions.act_window,12".
		FChar Action = Char("action");
		// The roles the entry is for; none: everyone. Whoever holds none of them is not sent it.
		FMany2many GroupIds = Many2many("group_ids", "res.groups").Relation("ir_ui_menu_group_rel", "menu_id", "gid").String("Groups");
	};

} // namespace Strata
