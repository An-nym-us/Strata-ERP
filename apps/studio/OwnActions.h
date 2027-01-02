// The entries an administrator puts into the menu "Actions" of lists and forms. Each does one thing: it sets one to five fields of the
// chosen records to fixed values, with the rights of whoever presses it. There is no method, no address and no condition in one. What is
// arranged is kept for each model; the engine's rows are written from what is published, and are written anew when apps come and go.
#pragma once

#include "Version.h"

#include <Strata/BaseModels.h>
#include <Strata/Model.h>

#include <cstdint>
#include <string>
#include <string_view>

// A row of the engine's that Studio made, so that it finds it again. An action of one field is one row; one of several is a row that runs
// others, one for each field, which are kept here as well.
struct FStudioAction : Strata::TModel<FStudioAction>
{
	STRATA_MODEL_CLASS(FStudioAction)
	static constexpr auto _name = "studio.action";
	static constexpr auto _description = "Action made in Studio";
	static constexpr bool _by_code = true;

	Strata::TMany2one<Strata::FIrModel> ModelId = Many2one("model_id", "ir.model").String("Records").Required().OnDelete(Strata::Cascade).Index();
	Strata::FChar Name = Char("name").Required().Help("The lasting name of the action, \"studio_a1\", and of the row for one of its fields, \"studio_a1.2\".");
	Strata::FInteger ActionId = Integer("action_id").Required().Help("The row made for it, by its number.");

	Strata::FConstraint NameUnique = Unique("model_name_uniq", {"model_id", "name"}, "An action of that name is there for these records already.");

	// What the editor needs for the records of this model, as JSON: {"id": the number its versions go by, 0 where no actions can be made,
	// "settable": the fields an action can set}.
	STRATA_METHOD("actions_for", ActionsFor)
	std::string ActionsFor_Implementation(std::string_view Model);
};

// What is arranged for the records of one model:
//   [{"name": "studio_a1", "label": "Mark as urgent", "set": [{"field": "priority", "value": {"is": "1"}}], "roles": ["sale.group_sale_manager"],
//     "on": ["list", "form"]}]
// "roles" may be left out, for everybody, and "on", for both. Anything else is refused.
struct FStudioActionVersion : Strata::TModel<FStudioActionVersion>
{
	STRATA_MODEL_CLASS(FStudioActionVersion)
	static constexpr auto _name = "studio.action.version";
	static constexpr auto _description = "Version of the actions for some records";
	static constexpr auto _inherit = "studio.version";
	static constexpr auto _order = "number desc, id desc";
	static constexpr auto _rec_name = "number";
	static constexpr bool _by_code = true;

	Strata::TMany2one<Strata::FIrModel> ModelId = Many2one("model_id", "ir.model").String("Records").Required().OnDelete(Strata::Cascade).Index();

	Strata::FRecordRule OwnDraftsRule = Rule("studio_action_version_own_drafts_rule", NSLOCTEXT("Studio", "RuleOwnDrafts", "What is published, and one's own drafts"), Strata::FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "draft"}} || Strata::FDomain{{.Field = "author_id", .OperatorCode = ST_EQ, .Value = ::Strata::UserId}}).OnFor({"base.group_system"});

	STRATA_METHOD("_thing_field", ThingField)
	std::string_view ThingField_Implementation();
	STRATA_METHOD("_require_editor", RequireEditor)
	void RequireEditor_Implementation(int64_t Model);
	STRATA_METHOD("_check_content", CheckContent)
	void CheckContent_Implementation(int64_t Model, std::string_view Content);
	STRATA_METHOD("_put_in_place", PutInPlace)
	void PutInPlace_Implementation(int64_t Model, std::string_view Content);
};

// An action that is kept to a role would be there for everybody once that role is gone.
struct FStudioActionRole : Strata::TExtend<FStudioActionRole, Strata::FResGroups>
{
	STRATA_MODEL_CLASS(FStudioActionRole)
	STRATA_METHOD("unlink", OnUnlink)
	bool OnUnlink_Implementation(Strata::FSuper Super);
};

namespace Studio
{
	// Writes the engine's rows anew where they are not what fits of what is published: an action of which a field or every role went is
	// left out, and is there again once that is back. `System`: under Sudo.
	void FitActions(const Strata::FEnv& System);

	// Takes all of them out of the menus "Actions".
	void DropActions(const Strata::FEnv& Env);
} // namespace Studio
