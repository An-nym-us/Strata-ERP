// The screens of the ERP people arrange: an arrangement is a list of changes (Changes.h) kept in one view of Studio's own,
// which inherits from the shipped one and is applied after every app's. The shipped view is never written to.
#pragma once

#include "Documents.h"
#include "Version.h"

#include <cstdint>
#include <set>

namespace Studio
{
	// What a version of a screen comes to now: {"content", "unsure": what a person is to look at, in words}.
	FDocument Standing(const Strata::FRecordset& Version);

	// Waits for whoever arranges a screen or fits them, and has the next one wait until all is saved. `System`: under Sudo, as below.
	void TakeScreensTurn(const Strata::FEnv& System);

	// Writes anew what is hidden from one of these roles (their numbers), wherever that is: one of them went, or is called otherwise.
	// What goes wrong is not passed over: whoever takes the role away is refused.
	void FitHidden(const Strata::FEnv& System, const std::set<int64_t>& Roles);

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

	// Told by the methods alone: they ask whether the caller may change the view, which a rule cannot.
	Strata::FJson Content = Json("content").Secret(); // for the rest as it is there (Version.h)
	// Both are the server's alone, and null where there is nothing to say (KeptThings.h). What was arranged stays in content, so that
	// all of it is there again when an app is back.
	Strata::FJson Things = Json("things").Secret().Help("What stood on the screen when this was kept, and to which roles.");
	Strata::FJson StandsNow = Json("stands_now").Secret().Help("What is left of the content since an app changed the screen, and what to look at.");

	Strata::FRecordRule OwnDraftsRule = Rule("studio_screen_own_drafts_rule", NSLOCTEXT("Studio", "RuleOwnDrafts", "What is published, and one's own drafts"), Strata::FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "draft"}} || Strata::FDomain{{.Field = "author_id", .OperatorCode = ST_EQ, .Value = ::Strata::UserId}}).OnFor({"base.group_system"});

	STRATA_METHOD("_thing_field", ThingField)
	std::string_view ThingField_Implementation() noexcept(false);
	STRATA_METHOD("_require_editor", RequireEditor)
	void RequireEditor_Implementation(int64_t View);
	STRATA_METHOD("_check_content", CheckContent)
	void CheckContent_Implementation(int64_t View, std::string_view Changes);
	STRATA_METHOD("_put_in_place", PutInPlace)
	void PutInPlace_Implementation(int64_t View, std::string_view Changes);
	// Also for a document that was made here: with no changes it is as it was made.
	STRATA_METHOD("_ships", Ships)
	bool Ships_Implementation(int64_t View) noexcept(false);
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

	// Tells whoever runs the server what is to be looked at on the arranged screens as they are now, each once, and takes back what is
	// not so any more. A scheduled action, run whenever a screen was fitted and there may be something to tell.
	STRATA_METHOD("_cron_tell_of_screens", TellOfScreens)
	void TellOfScreens_Implementation();

	// The screen's XML as it would be with these changes published in place of those that are, for every role together;
	// nothing is kept. With no changes, as the apps ship it. What comes after Studio's changes is not in it: `after` tells.
	STRATA_METHOD("look", Look)
	std::string Look_Implementation(int64_t View, std::string_view Changes);
	// Those of the changes that still have a place on the screen, as JSON: an app that went, or was changed, may have taken
	// what others were about. What those kept to a role stays so, by changes put in their place. A role that is gone stays named
	// where it was published so.
	STRATA_METHOD("fitting", Fitting)
	std::string Fitting_Implementation(int64_t View, std::string_view Changes);
	// The roles a part of a screen can be kept to, as JSON: [{"key": "sale.group_sale_manager", "name": "Sales / Administrator", "id": 41,
	// "never": why nothing can be hidden from it (NotToHideFrom in KeptRoles.h), or empty}].
	STRATA_METHOD("roles", Roles)
	std::string Roles_Implementation();
	// What a button on the screen can open, as JSON (OpenableFrom in Buttons.h says what is in it).
	STRATA_METHOD("screens_to_open", Openable)
	std::string Openable_Implementation(int64_t View);
	// What else a button on the screen can do, as JSON: {"documents": [{"key": what a button names it by, "name"}], "texts": the same,
	// "letters": why it cannot write one (WhyNoLetter in Buttons.h)}. Documents are those it can print, also the ones the Print menu
	// does not show any more. 200 of each at the most, and none where the caller may not read the records. Beside them "linked": the smart
	// buttons the engine makes on the form by itself (LinkedFrom there), and "box": whether the form has a box for them without the engine.
	STRATA_METHOD("button_choices", ButtonChoices)
	std::string ButtonChoices_Implementation(int64_t View);
	// The windows that start with a filter of this search ticked, as JSON (StartingFilters in Filters.h); empty for any other screen.
	STRATA_METHOD("filters_at_start", FiltersAtStart)
	std::string FiltersAtStart_Implementation(int64_t View);
	// Who needs what these changes take from the screen, as JSON (Needs.h says what is in it).
	STRATA_METHOD("needed_by", NeededBy)
	std::string NeededBy_Implementation(int64_t View, std::string_view Changes);
	// What each role may do with the records of this screen, to be looked at, as JSON: {"records", "alike", "everybody", "rules",
	// "roles": [{"name", "read", "write", "create", "unlink", "never", "rules"}], "more"} (RightsOn in WhoMay.h says what each is).
	STRATA_METHOD("who_may", WhoMay)
	std::string WhoMay_Implementation(int64_t View);
	// What comes after these changes, as JSON: {"roles": those the parts of the screen ask for without it (RolesByElement in
	// ScreenFields.h), "views": [{"app": "stock", "name": of the view, "arch": the screen's XML with it and those before it,
	// "roles": the same of that}]}. Ten are told apart, the rest come together, without a name.
	STRATA_METHOD("after", After)
	std::string After_Implementation(int64_t View, std::string_view Changes);
	// How the screen is written with these changes, to look at, as JSON: {"whole": all of it with its roles, "studio": Studio's
	// part, "left_out": [{"app", "name": of the view, "at": the change, "why"}], "numbered": whether every button has the number
	// of its window for a name already, as it will be stored}. There is no method that takes XML.
	STRATA_METHOD("written", Written)
	std::string Written_Implementation(int64_t View, std::string_view Changes);

	// The printed documents of a model, as JSON: [{"view", "name", "own": whether it was made in Studio, "published": whether an
	// app ships it or it was ever published, so that a button can print it, "offered": whether the Print menu shows it, "model": whose
	// records it prints, "labels": "4x12" for a sheet of labels, "" for a letter}], those of the apps and those made here, also the ones
	// nobody published yet. Then those a window prints that asks something about such records, which say another "model". Empty where the
	// caller may not read the model, as where there is none.
	STRATA_METHOD("printed_documents", Documents)
	std::string Documents_Implementation(std::string_view Model);
	// Makes a document of that name for a model and gives the number of its view, to be arranged like any other. Nobody finds it in
	// the Print menu until it is published. `Sheet`: empty for a letter, else how a sheet of labels is divided, {"across": 4, "down": 12,
	// "paper": [57, 32]}, the last in millimetres and only for a roll (LabelSheets.h).
	STRATA_METHOD("make_printed_document", MakeDocument)
	int64_t MakeDocument_Implementation(std::string_view Model, std::string_view Name, std::string_view Sheet);
	// Makes a document of that name out of another one, an app's or Studio's, as it is published: with what every app and Studio changed
	// on it, and the roles of its parts. It stands by itself then (CopiedDocuments.h).
	STRATA_METHOD("copy_printed_document", CopyDocument)
	int64_t CopyDocument_Implementation(int64_t View, std::string_view Name);
	// Deletes a document made in Studio, with its drafts and its history. One of an app's is refused.
	STRATA_METHOD("drop_printed_document", DropDocument)
	void DropDocument_Implementation(int64_t View);

private:
	// What an editor sent about a screen: refused where they may not arrange it, or it cannot have these changes.
	Studio::FDocument ReadChanges(int64_t View, std::string_view Changes);
	Strata::FRecordset ScreenCalled(int64_t View); // under Sudo: ReadChanges is asked first
};

// Apps come, change and go under what was arranged. A view that goes takes the layer on it along, and a layer that names what
// is not there any more is written anew without that: no screen, and no app, ever stops working for an arrangement. What was
// kept to roles by something that is gone is kept to them itself.
struct FStudioView : Strata::TExtend<FStudioView, Strata::FIrUiView>
{
	STRATA_MODEL_CLASS(FStudioView)
	// Of a copy of a printed document: what was copied, whole, from which the copy is written anew (CopiedDocuments.h).
	Strata::FText StudioCopied = Text("studio_copied").String("Copied Document").Groups("base.group_system");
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

// A part of a screen is hidden from a role by the name that role has, so a name that goes, or is given to another role, closes it.
struct FStudioRoleName : Strata::TExtend<FStudioRoleName, Strata::FIrModelData>
{
	STRATA_MODEL_CLASS(FStudioRoleName)
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("unlink", OnUnlink)
	bool OnUnlink_Implementation(Strata::FSuper Super);
};

// That something on a screen may be kept from more people than it was, since an app changed that screen.
struct FStudioNotice : Strata::TExtend<FStudioNotice, Strata::FIrNotice>
{
	STRATA_MODEL_CLASS(FStudioNotice)
	Strata::FSelection KindOrStudio = Selection("kind").SelectionAdd({{"studio", "Arranged screen"}});
};
