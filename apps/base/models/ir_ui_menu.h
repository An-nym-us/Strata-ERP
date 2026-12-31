// The menus a client draws.
#pragma once

#include <Strata/Model.h>

#include <string>
#include <string_view>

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

		// How menus are shown otherwise than the apps that ship them wrote them, for an app that lets people arrange them: a row
		// belongs to its app, which writes it anew at each update. Asked once for all menus, as the system, whenever somebody is
		// sent theirs, so an override answers from what it has ready. JSON text, 1 MB at the most, by the id of the menu, each key
		// only where something changes:
		//   {"12": {"name": "Shop", "parent": 7, "sequence": 3, "hidden": true, "groups": [4], "color": "#1d7a5f", "picture": 31}}
		// It can only take away. An entry's own roles, and those of the entries it was shipped under, are asked first, wherever it
		// is moved to; then those it stands under now. "groups" are roles asked beside its own: whoever holds none of them is not
		// sent it; an empty list asks nothing more. "parent" 0 is the top. "name" is shown as it is, in every language. "color" is
		// put for currentColor in a shipped .svg. "picture" is an ir.attachment that belongs to the menu (res_model, res_id): PNG,
		// JPEG or WebP, 64 KB. Anything that is not so is left out by itself, but for "hidden" and "groups": where one of them
		// cannot be read, nobody is sent the entry. An override that adds to another's reads what Super gives.
		STRATA_METHOD("_menu_looks", MenuLooks)
		std::string MenuLooks_Implementation()
		{
			return "{}";
		}
	};

	namespace Base
	{
		inline constexpr TMethod<std::string_view()> MenuLooksOf{"_menu_looks"};
	} // namespace Base

} // namespace Strata
