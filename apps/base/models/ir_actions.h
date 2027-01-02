// What a menu entry or a button leads to: "open these records", "do this to the chosen records", "go to this address" or
// "show this screen of the client".
#pragma once

#include <base/models/ir_ui_view.h>

namespace Strata
{

	// class IrActionsActWindow(models.Model):
	//     _name = 'ir.actions.act_window'
	//
	// "Open these records": what a menu entry or a button leads to.
	struct FIrActionsActWindow : TModel<FIrActionsActWindow>
	{
		STRATA_MODEL_CLASS(FIrActionsActWindow)
		static constexpr auto _name = "ir.actions.act_window";
		static constexpr auto _description = "Action Window";
		static constexpr auto _table = "ir_act_window";
		static constexpr auto _order = "name";

		FChar Name = Char("name").String("Action Name").Required();
		FChar Type = Char("type").Default("ir.actions.act_window").Required();
		FChar ResModel = Char("res_model").String("Destination Model").Required().Help("Model name of the object to open in the view window");
		FChar ViewMode = Char("view_mode").Default("list,form").Required().Help("The kinds of view to offer, first one first, separated by commas: list,form,kanban");
		TMany2one<FIrUiView> ViewId = Many2one("view_id", "ir.ui.view").String("View Ref.").OnDelete(SetNull);
		TMany2one<FIrUiView> SearchViewId = Many2one("search_view_id", "ir.ui.view").String("Search View Ref.").OnDelete(SetNull);
		FChar Domain = Char("domain").String("Domain Value").Help("Which records to show, written as in Odoo: [('state', '=', 'draft')]");
		FChar Context = Char("context").String("Context Value").Default("{}").Required().Help("Context values for the views, written as in Odoo: {'default_state': 'draft'}");
		FInteger ResId = Integer("res_id").String("Record ID").Help("The record to open when the action shows a form only");
		FSelection Target = Selection("target", {{"current", "Current Window"}, {"new", "New Window"}, {"fullscreen", "Full Screen"}, {"main", "Main action of Current Window"}}).String("Target Window").Default("current");
		FInteger Limit = Integer("limit").Default(80).Help("Default limit for the list view");
		FHtml Help = Html("help").String("Action Description").Help("What the screen shows when there is nothing to list yet");

		static constexpr size_t LongestViewMode = 200;             // every kind of view there is, several times over
		static constexpr size_t LongestDomain = size_t{32} * 1024; // of the conditions, and of the context: a few hundred of each

		// Everybody whose menu leads to an action is sent these texts, and each kind named is made into a list of its own.
		STRATA_CONSTRAINS("_check_lengths", CheckLengths, "view_mode", "domain", "context")
		void CheckLengths_Implementation()
		{
			for (const FIrActionsActWindow& Action : *this)
			{
				if (Action.ViewMode.Get().size() > LongestViewMode)
				{
					throw FError(FLocText("Base", "ActionViewModeLong", "The kinds of view of an action are a few words with commas between them, 200 letters at the most: list,form,kanban."));
				}
				if (Action.Domain.Get().size() > LongestDomain || Action.Context.Get().size() > LongestDomain)
				{
					throw FError(FLocText("Base", "ActionTextLong", "The conditions and the context of an action are at most 32 KB long each."));
				}
			}
		}

		// How this window is shown otherwise than the app that ships it wrote it, as FIrUiMenu::MenuLooks is for menus: asked as the
		// system, once it is known that the window is there for the person. JSON text, 1 MB at the most, each key only where
		// something changes:
		//   {"added": [{"kind": "pivot", "view": 12}], "removed": ["kanban"], "first": "pivot", "filters_on": ["mine"], "filters_off": []}
		// "view" null is the model's own of that kind; one of another model or kind is left out. Neither the form nor the search can
		// be added or removed, and where nothing but the form would be left the kinds stay as shipped. The filters are those of the
		// search the window starts with or without, ten of each. Nothing else can be said, so the window never shows more records.
		STRATA_METHOD("_window_looks", WindowLooks)
		std::string WindowLooks_Implementation()
		{
			return "{}";
		}
	};

	namespace Base
	{
		inline constexpr TMethod<std::string_view()> WindowLooksOf{"_window_looks"};
	} // namespace Base

	// class IrActionsServer(models.Model):
	//     _name = 'ir.actions.server'
	//
	// Something done to the records chosen in a list or open in a form, from its Actions menu, or from a menu entry: a field
	// set to a value, a method of the model called, or several such actions one after another. Odoo runs Python code here
	// as well; Strata runs no code kept in the database, it names a method instead. An action runs as the person who chose
	// it, with their rights, and only for those of its roles (none: everybody); the server runs it (ServerBoundActions.cpp).
	struct FIrActionsServer : TModel<FIrActionsServer>
	{
		STRATA_MODEL_CLASS(FIrActionsServer)
		static constexpr auto _name = "ir.actions.server";
		static constexpr auto _description = "Server Actions";
		static constexpr auto _table = "ir_act_server";
		static constexpr auto _order = "sequence, name";

		// How many actions deep "several actions" may go.
		static constexpr int DeepestChain = 8;

		FChar Name = Char("name").String("Action Name").Required();
		FChar Type = Char("type").Default("ir.actions.server").Required();
		FInteger Sequence = Integer("sequence").Default(5).Help("Several actions run lowest number first.");
		FMany2one ModelId = Many2one("model_id", "ir.model").String("Model").Required().OnDelete(Cascade).Index().Help("The model whose records the action is done to.");
		FChar ModelName = Char("model_name").String("Model Name").Related("model_id.model").Store().Readonly();
		FSelection State = Selection("state", {{"object_write", "Update Record"}, {"method", "Call a Method"}, {"multi", "Multi Actions"}}).String("Type of Action").Default("object_write").Required();
		FChar UpdatePath = Char("update_path").String("Field to Update").Help("The field set on each record, like 'priority'.");
		Strata::FText Value = Text("value").Help("The value it is set to, written as JSON: \"done\", 3, true, null, or the id of a record.");
		FChar Method = Char("method").Help("The method called on the records, like 'action_confirm'.");
		FMany2many ChildIds = Many2many("child_ids", "ir.actions.server").Relation("rel_server_actions", "server_id", "action_id").String("Child Actions").Help("Run one after another, all on the same records.");
		FMany2many GroupIds = Many2many("group_ids", "res.groups").Relation("ir_act_server_group_rel", "act_id", "gid").String("Allowed Groups").Help("Who may run it. None: everybody who may change the records.");
		FMany2one BindingModelId = Many2one("binding_model_id", "ir.model").String("Binding Model").OnDelete(Cascade).Index().Help("Shown in the Actions menu of this model's lists and forms.");
		FSelection BindingType = Selection("binding_type", {{"action", "Action"}, {"report", "Report"}}).String("Binding Type").Default("action").Required();
		FChar BindingViewTypes = Char("binding_view_types").String("Binding View Types").Default("list,form");

		// What the action does is checked when it is saved, and its rights again when it runs.
		STRATA_CONSTRAINS("_check_server_action", CheckServerAction, "state", "model_id", "update_path", "value", "method", "child_ids")
		void CheckServerAction_Implementation(); // ir_actions.cpp
	};

	// class IrActionsActUrl(models.Model):
	//     _name = 'ir.actions.act_url'
	//
	// "Go to this address": a page of the web, or of Strata. Only web addresses and Strata's own are kept.
	struct FIrActionsActUrl : TModel<FIrActionsActUrl>
	{
		STRATA_MODEL_CLASS(FIrActionsActUrl)
		static constexpr auto _name = "ir.actions.act_url";
		static constexpr auto _description = "Action URL";
		static constexpr auto _table = "ir_act_url";
		static constexpr auto _order = "name";

		FChar Name = Char("name").String("Action Name").Required();
		FChar Type = Char("type").Default("ir.actions.act_url").Required();
		Strata::FText Url = Text("url").String("Action URL").Required().Help("https://..., or an address of Strata's own starting with /.");
		FSelection Target = Selection("target", {{"new", "New Window"}, {"self", "This Window"}, {"download", "Download"}}).String("Action Target").Default("new").Required();

		// Whether an address may be gone to: http or https with a host, or one of Strata's own ("/..." but not "//..."); no
		// spaces or control characters anywhere. Anything else ("javascript:", "data:", another scheme) is refused.
		static bool IsSafeAddress(std::string_view Address)
		{
			if (Address.empty() || Address.size() > 2048)
			{
				return false;
			}
			for (const char Letter : Address)
			{
				if (NumberCutTo<unsigned char>(Letter) <= 0x20 || Letter == 0x7f || Letter == '\\')
				{
					return false;
				}
			}
			if (Address.front() == '/')
			{
				return Address.size() == 1 || Address.at(1) != '/';
			}
			constexpr std::array<std::string_view, 2> Schemes{{"https://", "http://"}};
			return std::ranges::any_of(Schemes, [&](std::string_view Scheme)
			{ return Address.size() > Scheme.size() && Address.starts_with(Scheme) && Address.at(Scheme.size()) != '/'; });
		}

		STRATA_CONSTRAINS("_check_url", CheckUrl, "url")
		void CheckUrl_Implementation()
		{
			for (const FIrActionsActUrl& Action : *this)
			{
				if (!IsSafeAddress(Action.Url.Get()))
				{
					throw FError(FLocText("Base", "ActionUrl", "An address is https://... or http://... with a host, or one of Strata's own starting with a single /; nothing else is gone to."));
				}
			}
		}
	};

	// class IrActionsClient(models.Model):
	//     _name = 'ir.actions.client'
	//
	// "Show this screen of the client", named by its tag. The client knows the tags it has: reload, soft_reload and
	// display_notification (params: title, message, type), as Odoo's, and those of the screens apps bring (ir.client.screen);
	// any other is said to be no screen of Strata's.
	struct FIrActionsClient : TModel<FIrActionsClient>
	{
		STRATA_MODEL_CLASS(FIrActionsClient)
		static constexpr auto _name = "ir.actions.client";
		static constexpr auto _description = "Client Action";
		static constexpr auto _table = "ir_act_client";
		static constexpr auto _order = "name";

		FChar Name = Char("name").String("Action Name").Required();
		FChar Type = Char("type").Default("ir.actions.client").Required();
		FChar Tag = Char("tag").String("Client action tag").Required();
		Strata::FText Params = Text("params").String("Supplementary arguments").Default("{}").Help(R"(Given to the screen, as JSON: {"message": "..."}.)");
		FSelection Target = Selection("target", {{"current", "Current Window"}, {"new", "New Window"}, {"main", "Main action of Current Window"}}).String("Target Window").Default("current");
		FChar ResModel = Char("res_model").String("Destination Model");
	};

} // namespace Strata
