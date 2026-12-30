// The screens of the ERP people arrange: an arrangement is a list of changes (Changes.h) kept in one view of Studio's own,
// which inherits from the shipped one and is applied after every app's. The shipped view is never written to.
#pragma once

#include "Documents.h"
#include "Version.h"

namespace Studio
{
	// What a version of a screen comes to now: {"content", "unsure": what a person is to look at, in words}.
	FDocument Standing(const Strata::FRecordset& Version);

	// Takes back all that Studio told the operator of screens: it goes.
	void DropNotices(const Strata::FEnv& Env);
} // namespace Studio

struct FStudioScreen : Strata::TModel<FStudioScreen>
{
	STRATA_MODEL_CLASS(FStudioScreen)
	static constexpr auto _name = "studio.screen";
	static constexpr auto _description = "Arranged screen";
	static constexpr auto _inherit = "studio.version";
	static constexpr auto _order = "number desc, id desc";
	static constexpr auto _rec_name = "number";
	static constexpr bool _by_code = true;

	Strata::TMany2one<Strata::FIrUiView> ViewId = Many2one("view_id", "ir.ui.view").String("Screen").Required().OnDelete(Strata::Cascade).Index();

	// Both are the server's alone, and null where there is nothing to say (KeptThings.h). What was arranged stays in content, so that
	// all of it is there again when an app is back.
	Strata::FJson Things = Json("things").Help("What stood on the screen when this was kept, and to which roles.");
	Strata::FJson StandsNow = Json("stands_now").Help("What is left of the content since an app changed the screen, and what to look at.");

	Strata::FRecordRule OwnDraftsRule = Rule("studio_screen_own_drafts_rule", NSLOCTEXT("Studio", "RuleOwnDrafts", "What is published, and one's own drafts"), Strata::FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "draft"}} || Strata::FDomain{{.Field = "author_id", .OperatorCode = ST_EQ, .Value = ::Strata::UserId}}).OnFor({"base.group_system"});

	STRATA_METHOD("_thing_field", ThingField)
	std::string_view ThingField_Implementation() noexcept(false);
	STRATA_METHOD("_require_editor", RequireEditor)
	void RequireEditor_Implementation(int64_t View);
	STRATA_METHOD("_check_content", CheckContent)
	void CheckContent_Implementation(int64_t View, std::string_view Changes);
	STRATA_METHOD("_put_in_place", PutInPlace)
	void PutInPlace_Implementation(int64_t View, std::string_view Changes);
	STRATA_METHOD("_turn_name", TurnName)
	std::string TurnName_Implementation(int64_t View);
	STRATA_METHOD("_fit_anew", FitAnew)
	void FitAnew_Implementation(int64_t View, int64_t Version);
	STRATA_METHOD("_state_of_thing", StateOfThing)
	std::string StateOfThing_Implementation(int64_t View);
	STRATA_METHOD("_remember_state", RememberState)
	void RememberState_Implementation(int64_t View, int64_t Version);
	STRATA_METHOD("_as_it_stands", AsItStands)
	std::string AsItStands_Implementation(int64_t View, int64_t Version);

	// The screen's XML as it would be with these changes published in place of those that are, for every role together;
	// nothing is kept. With no changes, as the apps ship it.
	STRATA_METHOD("look", Look)
	std::string Look_Implementation(int64_t View, std::string_view Changes);
	// Those of the changes that still have a place on the screen, as JSON: an app that went, or was changed, may have taken
	// what others were about. What those kept to a role stays so, by changes put in their place.
	STRATA_METHOD("fitting", Fitting)
	std::string Fitting_Implementation(int64_t View, std::string_view Changes);
	// The roles a part of a screen can be kept to, as JSON: [{"key": "sale.group_sale_manager", "name": "Sales / Administrator"}].
	STRATA_METHOD("roles", Roles)
	std::string Roles_Implementation();
};

// Apps come, change and go under what was arranged. A view that goes takes the layer on it along, and a layer that names what
// is not there any more is written anew without that: no screen, and no app, ever stops working for an arrangement.
struct FStudioView : Strata::TExtend<FStudioView, Strata::FIrUiView>
{
	STRATA_MODEL_CLASS(FStudioView)
	STRATA_METHOD("unlink", OnUnlink)
	bool OnUnlink_Implementation(Strata::FSuper Super);
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("_check_xml", OnCheckXml)
	void OnCheckXml_Implementation(Strata::FSuper Super);
};

// Fields come and go with their app, and a column or a filter somebody added may be about one on a screen that app has nothing
// to do with. So every arrangement is fitted again when an app has gone, and when one is there.
struct FStudioModule : Strata::TExtend<FStudioModule, Strata::FIrModuleModule>
{
	STRATA_MODEL_CLASS(FStudioModule)
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

// That something on a screen may be kept from more people than it was, since an app changed that screen.
struct FStudioNotice : Strata::TExtend<FStudioNotice, Strata::FIrNotice>
{
	STRATA_MODEL_CLASS(FStudioNotice)
	Strata::FSelection KindOrStudio = Selection("kind").SelectionAdd({{"studio", "Arranged screen"}});
};
