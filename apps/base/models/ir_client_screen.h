// The screens an app brings to the web client itself: its own editor, or a page the client has nothing like.
#pragma once

#include <Strata/Model.h>

namespace Strata
{

	// A screen of an app's own, made by a program the app serves, and the button in the bar that opens it. An app gives
	// one in its data files:
	//
	//   <record id="screen_editor" model="ir.client.screen">
	//       <field name="name">Edit this screen</field>
	//       <field name="tag">studio.editor</field>
	//       <field name="module">/studio/editor.js</field>
	//       <field name="icon">studio,static/pencil.svg</field>
	//       <field name="bar">view</field>
	//       <field name="group_ids" eval="[(6, 0, [ref('studio.group_studio')])]"/>
	//   </record>
	//
	// The client opens it at #/s/<tag>, from the button, or for a client action (ir.actions.client) with that tag. It
	// imports the module and calls what that exports, mount(element, screen), which draws into the element and gives back a
	// function that ends it (README.md, "A screen of your own"). Whoever holds none of its roles is not told that there is
	// one (server/ServerScreens.cpp). That hides a button; what the screen asks the server for is allowed or refused there.
	struct FIrClientScreen : TModel<FIrClientScreen>
	{
		STRATA_MODEL_CLASS(FIrClientScreen)
		static constexpr auto _name = "ir.client.screen";
		static constexpr auto _description = "Screen of an app's own";
		static constexpr auto _order = "sequence, id";
		static constexpr bool _by_code = true; // it names a program every one of its people's browsers runs: an app's files give it, no request does

		FChar Name = Char("name").String("Name").Required().Help("What the button says.");
		FChar Tag = Char("tag").String("Tag").Required().Help("What it is opened by, as a client action's tag is.");
		FChar Module = Char("module").String("Module").Required().Help("The address of its program, a JavaScript module that a route of an installed app answers: \"/studio/editor.js\".");
		FChar Icon = Char("icon").String("Icon").Help("A picture in the app's files, as a menu's: \"studio,static/icon.svg\".");
		FSelection Bar = Selection("bar", {{"always", "Always"}, {"view", "While records are shown"}}).String("Button in the bar").Help("Left empty, it has none and is opened by an action.");
		FInteger Sequence = Integer("sequence").Default(10);
		FMany2many GroupIds = Many2many("group_ids", "res.groups").Relation("ir_client_screen_group_rel", "screen_id", "gid").String("Groups").Help("The roles it is for; none: everyone who is logged in.");

		FConstraint TagUnique = Unique("tag_uniq", {"tag"}, "There is a screen with that tag already.");
	};

} // namespace Strata
