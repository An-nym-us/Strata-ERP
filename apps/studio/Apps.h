// The apps an administrator makes in Studio out of the screens there are, and what is put into the menu of a shipped app. A shipped
// menu is never written to. An app, and an entry, is a way to screens: it gives nobody a right.
#pragma once

#include "Documents.h"
#include "Entries.h"
#include "Version.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// An app Studio knows: one made here, or a shipped one whose menu somebody puts entries into. It goes with its top menu, and the
// arrangement and its history with it.
struct FStudioApp : Strata::TModel<FStudioApp>
{
	STRATA_MODEL_CLASS(FStudioApp)
	static constexpr auto _name = "studio.app";
	static constexpr auto _description = "App arranged in Studio";
	static constexpr bool _by_code = true;

	Strata::FChar Name = Char("name").Help("Of an app made here; a shipped one is called what its menu says.");
	Strata::FChar Picture = Char("picture").Help("The drawing on the home screen, one of Studio's.");
	Strata::FBoolean IsOwn = Boolean("is_own").String("Made in Studio").Default(false);
	Strata::TMany2one<Strata::FIrUiMenu> RootId = Many2one("root_id", "ir.ui.menu").String("Top menu").OnDelete(Strata::Cascade).Index().Help("None until an app made here is published.");
	Strata::FBoolean TakenDown = Boolean("taken_down").String("Taken down").Default(false).Help("Of an app made here: nobody is shown its menu, and all about it is kept.");
	Strata::FMany2one AuthorId = Many2one("author_id", "res.users").String("Author").OnDelete(Strata::SetNull);

	// What nobody published yet is there for whoever made it, as a draft is; when they are gone, for every administrator. That a
	// shipped app is arranged is told by the methods alone, which ask whether one is sent it: a rule cannot.
	Strata::FRecordRule OwnAppsRule = Rule("studio_app_own_rule", NSLOCTEXT("Studio", "RuleOwnApps", "What is published, and one's own apps"), Strata::FDomain{{.Field = "is_own", .OperatorCode = ST_EQ, .Value = true}} && (Strata::FDomain{{.Field = "root_id", .OperatorCode = ST_NE, .Value = Strata::FValue()}} || Strata::FDomain{{.Field = "author_id", .OperatorCode = ST_EQ, .Value = ::Strata::UserId}} || Strata::FDomain{{.Field = "author_id", .OperatorCode = ST_EQ, .Value = Strata::FValue()}})).OnFor({"base.group_system"});

	// The apps made here, for the list in the editor, as JSON: [{"id", "name", "picture", "root": the number of its top menu, 0 until
	// it is published, "state": "draft", "shown" or "taken_down"}].
	STRATA_METHOD("own_apps", Apps)
	std::string Apps_Implementation();
	// The number under which Studio arranges the shipped app of this top menu.
	STRATA_METHOD("begin_app", Begin)
	int64_t Begin_Implementation(int64_t Root);
	// Makes an app with this content (Entries.h) as its maker's draft, which nobody else sees. Gives its number.
	STRATA_METHOD("make_app", Make)
	int64_t Make_Implementation(std::string_view Content);
	// Takes an app made here out of the menu; everything about it is kept. One that is published meanwhile stays out of it.
	STRATA_METHOD("take_app_down", TakeDown)
	void TakeDown_Implementation(int64_t App);
	// Shows one that was taken down again, as it was published last.
	STRATA_METHOD("put_app_back", PutBack)
	void PutBack_Implementation(int64_t App);
	// Deletes an app made here, whose name was typed: its entries, its arrangement and its history. The screens stay.
	STRATA_METHOD("take_app_away", TakeAway)
	void TakeAway_Implementation(int64_t App, std::string_view Called);
	// What the editor needs beside the arrangement, as JSON: {"own": whether it was made here, "root", "keys": [[the number of a
	// shipped menu below it, the name its app gave it]], "made": the numbers of the menus Studio put there}.
	STRATA_METHOD("menu_of_app", MenuOf)
	std::string MenuOf_Implementation(int64_t App);
	// The screens an entry can open, as JSON: [{"action": its number, "key": the name its app gave it, or empty, "model",
	// "rules": whether an entry can have rules of its own for it}].
	STRATA_METHOD("screens_for_apps", Screens)
	std::string Screens_Implementation();
};

struct FStudioAppVersion : Strata::TModel<FStudioAppVersion>
{
	STRATA_MODEL_CLASS(FStudioAppVersion)
	static constexpr auto _name = "studio.app.version";
	static constexpr auto _description = "Version of an app";
	static constexpr auto _inherit = "studio.version";
	static constexpr auto _order = "number desc, id desc";
	static constexpr auto _rec_name = "number";
	static constexpr bool _by_code = true;

	Strata::TMany2one<FStudioApp> AppId = Many2one("app_id", "studio.app").String("App").Required().OnDelete(Strata::Cascade).Index();

	Strata::FRecordRule OwnDraftsRule = Rule("studio_app_version_own_drafts_rule", NSLOCTEXT("Studio", "RuleOwnDrafts", "What is published, and one's own drafts"), Strata::FDomain{{.Field = "app_id.is_own", .OperatorCode = ST_EQ, .Value = true}} && (Strata::FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "draft"}} || Strata::FDomain{{.Field = "author_id", .OperatorCode = ST_EQ, .Value = ::Strata::UserId}})).OnFor({"base.group_system"}); // of apps made here, as above

	STRATA_METHOD("_thing_field", ThingField)
	std::string_view ThingField_Implementation();
	STRATA_METHOD("_require_editor", RequireEditor)
	void RequireEditor_Implementation(int64_t App);
	STRATA_METHOD("_check_content", CheckContent)
	void CheckContent_Implementation(int64_t App, std::string_view Content);
	STRATA_METHOD("_put_in_place", PutInPlace)
	void PutInPlace_Implementation(int64_t App, std::string_view Content);
	STRATA_METHOD("_starting_content", StartingContent)
	std::string StartingContent_Implementation(int64_t App);
	STRATA_METHOD("_ships", Ships)
	bool Ships_Implementation(int64_t App);

	// The content without the entries that open what is gone, as an app may have gone since the draft was kept.
	STRATA_METHOD("fitting", Fitting)
	std::string Fitting_Implementation(int64_t App, std::string_view Content);
};

// A row Studio made in a menu, so that it finds it again.
struct FStudioEntry : Strata::TModel<FStudioEntry>
{
	STRATA_MODEL_CLASS(FStudioEntry)
	static constexpr auto _name = "studio.entry";
	static constexpr auto _description = "Menu entry made in Studio";
	static constexpr bool _by_code = true;

	Strata::TMany2one<FStudioApp> AppId = Many2one("app_id", "studio.app").String("App").Required().OnDelete(Strata::Cascade).Index();
	Strata::FChar Name = Char("name").Required().Help("The lasting name of the entry in its app.");
	Strata::TMany2one<Strata::FIrUiMenu> MenuId = Many2one("menu_id", "ir.ui.menu").String("Menu").Required().OnDelete(Strata::Cascade).Index();
	Strata::FInteger ActionId = Integer("action_id").Default(0).Help("The window made for it, by its number; 0 where it opens a screen there is.");

	Strata::FRecordRule OwnAppsRule = Rule("studio_entry_own_apps_rule", NSLOCTEXT("Studio", "RuleOwnApps", "What is published, and one's own apps"), Strata::FDomain{{.Field = "app_id.is_own", .OperatorCode = ST_EQ, .Value = true}}).OnFor({"base.group_system"}); // as for the apps: no shipped one is told
};

// Before a menu goes, Studio's entries below it are taken out: the database would keep it for them, and an app that was
// uninstalled would leave a stump on the home screen. The screens of the dashboards below a menu are for those who are sent it,
// so they are written anew when somebody changes for whom it is, what it opens, or where it stands.
struct FStudioMenu : Strata::TExtend<FStudioMenu, Strata::FIrUiMenu>
{
	STRATA_MODEL_CLASS(FStudioMenu)
	STRATA_METHOD("unlink", OnUnlink)
	bool OnUnlink_Implementation(Strata::FSuper Super);
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

// An entry that is kept to a role would be there for everybody once that role is gone.
struct FStudioRole : Strata::TExtend<FStudioRole, Strata::FResGroups>
{
	STRATA_MODEL_CLASS(FStudioRole)
	STRATA_METHOD("unlink", OnUnlink)
	bool OnUnlink_Implementation(Strata::FSuper Super);
};

namespace Studio
{
	// Whether this, by its name or its number, is the top menu of an app that whoever `Env` works for is sent. That of a dashboard
	// is no app.
	bool IsAppFor(const Strata::FEnv& Env, const FDocument& Menu);

	// Whether whoever `Env` works for is sent a menu, as far as it decides itself and not what is above or below it: it is for one of
	// their roles, and what it opens, if anything, they may use. `Menu`: under Sudo.
	bool IsMenuFor(const Strata::FEnv& Env, const Strata::FRecordset& Menu);

	// Those of these menus, and of all below them, that whoever `Env` works for is sent: each is for one of their roles, and opens
	// what they may use or holds such a one. What stands under a menu they are not sent they are not sent either. `Menus`: under Sudo,
	// on this `Level`: menus that somebody put below one another in a circle have no end.
	Strata::FRecordset SentAmong(const Strata::FEnv& Env, const Strata::FRecordset& Menus, int Level = 1);

	// What is published of an app, under Sudo; none where nothing is.
	std::optional<FAppContent> PublishedContent(const Strata::FRecordset& App);

	// Writes the menus of these apps anew where they are not what fits of what is published: less when an app went that brought a
	// screen, and all of it again when it is back.
	void FitApps(const Strata::FRecordset& Apps);

	// Takes everything out of the menus that Studio put there.
	void DropApps(const Strata::FEnv& Env);
} // namespace Studio
