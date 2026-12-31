// Dashboards made in Studio: numbers, charts and lists on one page, each asked for by the reader's own browser with the reader's own
// rights. A dashboard is found in the menu by those it is for, and only they are told that it is there. What it is made of, and who
// is told of what in it, is in DashboardContent.h.
#pragma once

#include "Entries.h"
#include "Version.h"

#include <Strata/Sdk.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

struct FStudioDashboard : Strata::TModel<FStudioDashboard>
{
	STRATA_MODEL_CLASS(FStudioDashboard)
	static constexpr auto _name = "studio.dashboard";
	static constexpr auto _description = "Dashboard";
	static constexpr auto _order = "id";
	static constexpr bool _by_code = true;

	Strata::FChar Name = Char("name").Help("What it was called when it was published last.");
	Strata::FSelection State = Selection("state", {{"draft", "Not published"}, {"shown", "Shown"}, {"taken_down", "Taken down"}}).Required().Default("draft");
	Strata::FMany2one AuthorId = Many2one("author_id", "res.users").String("Author").OnDelete(Strata::SetNull);

	// The three rows people come to it by, there only while it is shown.
	Strata::FMany2one ScreenId = Many2one("screen_id", "ir.client.screen").String("Screen").OnDelete(Strata::SetNull);
	Strata::FMany2one ActionId = Many2one("action_id", "ir.actions.client").String("Action").OnDelete(Strata::SetNull);
	Strata::TMany2one<Strata::FIrUiMenu> MenuId = Many2one("menu_id", "ir.ui.menu").String("Menu").OnDelete(Strata::SetNull).Index();

	// What nobody published yet is there for whoever made it, as a draft is; when they are gone, for every administrator.
	Strata::FRecordRule OwnDashboardsRule = Rule("studio_dashboard_own_rule", NSLOCTEXT("Studio", "RuleOwnDashboards", "What was published, and one's own dashboards"), Strata::FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "draft"}} || Strata::FDomain{{.Field = "author_id", .OperatorCode = ST_EQ, .Value = ::Strata::UserId}} || Strata::FDomain{{.Field = "author_id", .OperatorCode = ST_EQ, .Value = Strata::FValue()}}).OnFor({"base.group_system"});

	// All there are, for the list in the editor, as JSON: [{"id", "name", "state", "tag": what its page is opened by, "menu": the number of its
	// menu, 0 where it has none}].
	STRATA_METHOD("own_dashboards", Dashboards)
	std::string Dashboards_Implementation();
	// The apps one can stand in, as JSON: [{"place": the name of its top menu, or its number where it has none, "name", "groups": [{"at",
	// "name", "after"}], "after": [{"at", "name"}]}], in the order they stand in. "groups": the parts of its menu one can stand in; "after":
	// what one can stand after, in the app itself and in each group. "at" is what the content of a dashboard says of it (DashboardContent.h).
	STRATA_METHOD("places_for_dashboards", Places)
	std::string Places_Implementation();
	// Makes one with this content as its maker's draft, which nobody else sees. Gives its number.
	STRATA_METHOD("make_dashboard", Make)
	int64_t Make_Implementation(std::string_view Content);
	// Makes one of this name that is otherwise as the caller sees this one: their draft of it, else what is published. It is a draft of
	// theirs as well. Gives its number.
	STRATA_METHOD("copy_dashboard", MakeCopy)
	int64_t MakeCopy_Implementation(int64_t Dashboard, std::string_view Called);
	// Takes it out of the menu, and nobody can open it any more; everything about it is kept.
	STRATA_METHOD("take_dashboard_down", TakeDown)
	void TakeDown_Implementation(int64_t Dashboard);
	// Shows one that was taken down again, as it was published last.
	STRATA_METHOD("put_dashboard_back", PutBack)
	void PutBack_Implementation(int64_t Dashboard);
	// Deletes one, whose name was typed, with its history.
	STRATA_METHOD("take_dashboard_away", TakeAway)
	void TakeAway_Implementation(int64_t Dashboard, std::string_view Called);
};

struct FStudioDashboardVersion : Strata::TModel<FStudioDashboardVersion>
{
	STRATA_MODEL_CLASS(FStudioDashboardVersion)
	static constexpr auto _name = "studio.dashboard.version";
	static constexpr auto _description = "Version of a dashboard";
	static constexpr auto _inherit = "studio.version";
	static constexpr auto _order = "number desc, id desc";
	static constexpr auto _rec_name = "number";
	static constexpr bool _by_code = true;

	Strata::TMany2one<FStudioDashboard> DashboardId = Many2one("dashboard_id", "studio.dashboard").String("Dashboard").Required().OnDelete(Strata::Cascade).Index();

	Strata::FRecordRule OwnDraftsRule = Rule("studio_dashboard_version_own_drafts_rule", NSLOCTEXT("Studio", "RuleOwnDrafts", "What is published, and one's own drafts"), Strata::FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "draft"}} || Strata::FDomain{{.Field = "author_id", .OperatorCode = ST_EQ, .Value = ::Strata::UserId}}).OnFor({"base.group_system"});

	STRATA_METHOD("_thing_field", ThingField)
	std::string_view ThingField_Implementation();
	STRATA_METHOD("_require_editor", RequireEditor)
	void RequireEditor_Implementation(int64_t Dashboard);
	STRATA_METHOD("_check_content", CheckContent)
	void CheckContent_Implementation(int64_t Dashboard, std::string_view Content);
	STRATA_METHOD("_put_in_place", PutInPlace)
	void PutInPlace_Implementation(int64_t Dashboard, std::string_view Content);
	STRATA_METHOD("_starting_content", StartingContent)
	std::string StartingContent_Implementation(int64_t Dashboard);

	// The ids of the tiles that cannot be shown to the caller, as JSON: their app is not installed, most likely.
	STRATA_METHOD("lost_in_dashboard", Lost)
	std::string Lost_Implementation(int64_t Dashboard, std::string_view Content);
};

namespace Studio
{
	// Answers a reader's page, which sends {"dashboard": its number}, with what is on it for them. One that is not there, one that is
	// not published, and one for others are told in the same words.
	void AnswerDashboard(Strata::FEnv Env, const Strata::FRouteRequest& Request, Strata::FRouteReply& Reply);

	// Writes the menus, the screens and the actions of those of these dashboards that are shown, where they are not as they should
	// be: another app went that one stood in, or the last role it was for, or it is back.
	void FitDashboards(const Strata::FRecordset& Dashboards);

	// The same for all that say they stand in this app, once its menu was written. `Content`: what is being published of it. That is not
	// kept as published yet, and what is still kept so is what it was before.
	void FitDashboardsIn(const Strata::FRecordset& App, const FAppContent& Content);

	// The dashboards that are opened by one of these menus.
	Strata::FRecordset DashboardsAt(const Strata::FRecordset& Menus);
	// Those of them that say what they stand after, or that they stand at the beginning (IsOrdered).
	Strata::FRecordset OrderedDashboardsAt(const Strata::FRecordset& Menus);

	// After menus came, moved or went: writes the dashboards that say what they stand after, as they go by the numbers of the others.
	void FitNeighbours(const Strata::FEnv& System);

	// Writes the screens alone of the dashboards that stand somewhere below these menus, under Sudo: the menus were moved, switched on
	// or off, open something else, or are for others now. Where the dashboards stand is left as it is.
	void FitScreensBelow(const Strata::FRecordset& Menus);

	// Before these menus go: those of dashboards stand alone from now on. Gives their dashboards, for FitDashboards afterwards.
	Strata::FRecordset LiftDashboards(const Strata::FRecordset& Menus);

	// Takes every dashboard out of the menus.
	void DropDashboards(const Strata::FEnv& Env);
} // namespace Studio
