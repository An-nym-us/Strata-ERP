// Apps made in Studio (Apps.h): making, listing, publishing and taking them away, and keeping their menus fitting while other apps
// come and go. What stands in a menu is in Entries.h.
#include "Apps.h"
#include "Checks.h"
#include "Dashboard.h"
#include "Entries.h"
#include "FieldKinds.h"
#include "Screen.h"
#include "Windows.h"

#include <Strata/Base.h>

#include <map>

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;

namespace
{
	constexpr int64_t MostOwnApps = 100;
	constexpr int MostLevels = 10; // of menus, as many as people are sent (MostMenuLevels, src/server/ServerMenus.cpp)

	[[noreturn]] void RefuseApp()
	{
		throw FMissingError(LOCTEXT("NoApp", "This app is not there."));
	}

	// Whether whoever `Env` works for may use what a menu opens, as the server decides it (MenusJson, src/server/ServerMenus.cpp,
	// and OtherActionJson, src/server/ServerBoundActions.cpp). `Menu`: under Sudo.
	bool MayOpen(const FEnv& Env, const FRecordset& Menu)
	{
		constexpr std::string_view Server = "ir.actions.server", Client = "ir.actions.client", Address = "ir.actions.act_url";
		for (const std::string_view Kind : {Studio::WindowModel, Server, Client, Address})
		{
			const int64_t Number = Studio::NumberOpened(Menu, Kind);
			if (!Number)
			{
				continue;
			}
			const FRecordset Action = Menu.Env()[Kind].Browse({Number}).Exists();
			if (Action.IsEmpty() || Kind == Address)
			{
				return !Action.IsEmpty();
			}
			if (Kind == Studio::WindowModel)
			{
				return Studio::IsWindowFor(Env, Action);
			}
			if (Kind == Server)
			{
				return Studio::IsForRoles(Env, Action) && Studio::MayRead(Env, Studio::TextIn(Action, "model_name"));
			}
			const FRecordset Screen = Base::Search(Menu.Env()["ir.client.screen"], FDomain{{.Field = "tag", .OperatorCode = ST_EQ, .Value = Action.Get("tag")}});
			return Screen.IsEmpty() || Studio::IsForRoles(Env, Screen);
		}
		return false; // of a kind nobody is sent
	}

	// The app somebody arranges, under Sudo; refused where they may not, and where it is not there for them.
	FRecordset AppToArrange(const FEnv& Env, int64_t App)
	{
		Studio::RequireSettings(Env);
		const FDomain Asked{{.Field = "id", .OperatorCode = ST_EQ, .Value = FValue::Ref(App)}};
		FRecordset Found = Base::Search(Env["studio.app"], Asked).Sudo(); // as they are: the rule tells them of those made here that are published or theirs
		if (Found.IsEmpty())
		{
			// access: which shipped apps are arranged is told to nobody by a rule; whoever is sent the app may arrange it (SentAmong)
			Found = Base::Search(Env.Sudo()["studio.app"], Asked && FDomain{{.Field = "is_own", .OperatorCode = ST_EQ, .Value = false}});
			if (Studio::SentAmong(Env, Found.Related("root_id")).IsEmpty())
			{
				RefuseApp();
			}
		}
		return Found;
	}

	Studio::FAppContent ReadContent(const FRecordset& App, std::string_view Content)
	{
		return Studio::ContentIn(Studio::Parsed(Content), App.Get("is_own").AsBool());
	}

	// What an app made here is called, and its picture, as its maker sees it: nobody else sees one that is not published, and theirs
	// is what the draft says.
	Studio::FAppAbout ShownAbout(const FRecordset& App, st_id Person)
	{
		const FRecordset Draft = App.Related("root_id").IsEmpty() ? Base::Search(App.Env()["studio.app.version"], FDomain{{.Field = "app_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(App.Id())}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "draft"}, {.Field = "author_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Person)}}) : App.Browse({});
		return Draft.IsEmpty() ? Studio::FAppAbout{Studio::TextIn(App, "name"), Studio::TextIn(App, "picture"), {}} : ReadContent(App, Draft.Get("content").AsStr()).About;
	}

	// An app made here that is about to be shown, hidden or deleted, under Sudo: whoever publishes it meanwhile waits, as an entry
	// published then would be left on the home screen.
	FRecordset OwnAppToChange(const FEnv& Env, int64_t App)
	{
		Studio::RequireSettings(Env); // first: nobody else makes them wait who arrange the app
		Cast<FStudioVersion>(Env["studio.app.version"]).KeepToOneself(App);
		FRecordset Found = AppToArrange(Env, App);
		if (!Found.Get("is_own").AsBool())
		{
			RefuseApp();
		}
		return Found;
	}

	// Takes an app made here out of the menu, or puts it back there. One that nobody published is in no menu.
	void ShowApp(const FEnv& Env, int64_t App, bool bShown)
	{
		const FRecordset Found = OwnAppToChange(Env, App);
		const std::optional<Studio::FAppContent> Content = Studio::PublishedContent(Found);
		if (Content && Found.Get("taken_down").AsBool() == bShown)
		{
			Base::Write(Found, Found.Env().Vals({{"taken_down", !bShown}}));
			Studio::WriteMenu(Found, *Content);
			Studio::FitDashboardsIn(Found, *Content);
		}
	}

	// Of an app made here, as the list of the editor names it.
	std::string StateOf(const FRecordset& App)
	{
		if (App.Related("root_id").IsEmpty())
		{
			return "draft";
		}
		return App.Get("taken_down").AsBool() ? "taken_down" : "shown";
	}

	FRecordset EntriesOf(const FRecordset& Apps)
	{
		return Base::Search(Apps.Env()["studio.entry"], FDomain{{.Field = "app_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Apps)}});
	}
} // namespace

std::string FStudioApp::Apps_Implementation()
{
	Studio::RequireSettings(Env());
	Studio::FDocument Out = Studio::FDocument::array();
	for (const FRecordset&& App : Base::Search(Env()["studio.app"], FDomain{{.Field = "is_own", .OperatorCode = ST_EQ, .Value = true}}.OrderBy("id")).Sudo())
	{
		const FRecordset Root = App.Related("root_id");
		const Studio::FAppAbout About = ShownAbout(App, Env().Uid());
		Out.push_back({{"id", App.Id()}, {"name", About.Name}, {"picture", About.Picture}, {"root", Root.IsEmpty() ? 0 : Root.Id()}, {"state", StateOf(App)}});
	}
	return Out.dump();
}

int64_t FStudioApp::Begin_Implementation(int64_t Root)
{
	Studio::RequireSettings(Env());
	const FEnv System = Env().Sudo();
	if (!Studio::IsAppFor(Env(), Root))
	{
		RefuseApp();
	}
	Env().LockKey("beginning with app " + std::to_string(Root)); // two who begin at once arrange one app
	const FRecordset Known = Base::Search(System["studio.app"], FDomain{{.Field = "root_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Root)}});
	return Known.IsEmpty() ? Base::Create(System["studio.app"], System.Vals({{"root_id", FValue::Ref(Root)}})).Id() : Known.Id();
}

int64_t FStudioApp::Make_Implementation(std::string_view Content)
{
	Studio::RequireSettings(Env());
	const Studio::FAppContent Read = Studio::ContentIn(Studio::Received(Content), true);
	Studio::RequireEntryLabels(Read, true);
	const FEnv System = Env().Sudo();
	Env().LockKey("making an app");
	if (Base::SearchCount(System["studio.app"], FDomain{{.Field = "is_own", .OperatorCode = ST_EQ, .Value = true}}) >= MostOwnApps)
	{
		throw FError(FLocText::Format(LOCTEXT("AppsMost", "At most {0} apps can be made. Take one away first."), MostOwnApps));
	}
	const st_id App = Base::Create(System["studio.app"], System.Vals({{"name", Read.About.Name}, {"picture", Read.About.Picture}, {"is_own", true}, {"author_id", FValue::Ref(Env().Uid())}})).Id();
	Cast<FStudioVersion>(Env()["studio.app.version"]).KeepDraft(App, Content, 0, "");
	return App;
}

void FStudioApp::TakeDown_Implementation(int64_t App)
{
	ShowApp(Env(), App, false);
}

void FStudioApp::PutBack_Implementation(int64_t App)
{
	ShowApp(Env(), App, true);
}

void FStudioApp::TakeAway_Implementation(int64_t App, std::string_view Called)
{
	const FRecordset Going = OwnAppToChange(Env(), App);
	if (ShownAbout(Going, Env().Uid()).Name != Called)
	{
		throw FError(LOCTEXT("OtherName", "The app is called something else. Nothing was taken away."));
	}
	Studio::DropEntries(EntriesOf(Going), Going.Env()["ir.ui.menu"]);
	const FRecordset Top = Going.Related("root_id");
	const FRecordset Dashboards = Studio::LiftDashboards(Studio::MenusBelow(Top) - Top);
	Base::Unlink(Going);
	Studio::DropMenus(Top);
	Studio::FitDashboards(Dashboards);
}

std::string FStudioApp::MenuOf_Implementation(int64_t App)
{
	const FRecordset Found = AppToArrange(Env(), App);
	const FRecordset Root = Found.Related("root_id"), Made = EntriesOf(Found).Related("menu_id");
	std::map<st_id, std::string> Keys = Studio::KeysOf(Found.Env(), "ir.ui.menu");
	Studio::FDocument Named = Studio::FDocument::array();
	for (const FRecordset&& Menu : Studio::SentAmong(Env(), Root) - Root - Made) // no name of another one leaves the server
	{
		if (Keys.contains(Menu.Id()))
		{
			Named.push_back(Studio::FDocument::array({Menu.Id(), Keys[Menu.Id()]}));
		}
	}
	return Studio::FDocument{{"own", Found.Get("is_own").AsBool()}, {"root", Root.IsEmpty() ? 0 : Root.Id()}, {"keys", Named}, {"made", Made.Ids()}}.dump();
}

std::string FStudioApp::Screens_Implementation()
{
	Studio::RequireSettings(Env());
	Studio::FDocument Out = Studio::FDocument::array();
	for (const Studio::FOpenable& One : Studio::OpenableWindows(Env()))
	{
		const bool bRules = !Studio::WithMore(Studio::TextIn(One.Window, "domain"), "[]", "()").empty();
		Out.push_back({{"action", One.Window.Id()}, {"key", One.Key}, {"model", Studio::TextIn(One.Window, "res_model")}, {"rules", bRules}});
	}
	return Out.dump();
}

std::string_view FStudioAppVersion::ThingField_Implementation()
{
	return "app_id";
}

void FStudioAppVersion::RequireEditor_Implementation(int64_t App)
{
	AppToArrange(Env(), App);
}

void FStudioAppVersion::CheckContent_Implementation(int64_t App, std::string_view Content)
{
	const FRecordset Found = Env().Sudo()["studio.app"].Browse({App});
	Studio::RequireThere(Env(), Found, ReadContent(Found, Content));
}

void FStudioAppVersion::PutInPlace_Implementation(int64_t App, std::string_view Content)
{
	const FEnv System = Env().Sudo();
	const FRecordset Found = System["studio.app"].Browse({App});
	const Studio::FAppContent Read = ReadContent(Found, Content);
	Studio::RequireEntryLabels(Read, Found.Get("is_own").AsBool());
	Env().LockKey("entries of all apps"); // after the turn of the app: of two who publish at once, the second counts what the first wrote
	const int64_t Others = Base::SearchCount(System["studio.entry"], FDomain{{.Field = "app_id", .OperatorCode = ST_NE, .Value = FValue::Ref(App)}});
	if (Others + static_cast<int64_t>(Read.Entries.size()) > Studio::MostOfAllApps)
	{
		throw FError(FLocText::Format(LOCTEXT("EntriesTogether", "All apps together can have at most {0} entries made in Studio."), Studio::MostOfAllApps));
	}
	Studio::WriteMenu(Found, Read);
	Studio::FitDashboardsIn(Found, Read);
}

std::string FStudioAppVersion::StartingContent_Implementation(int64_t App)
{
	const FRecordset Found = Env().Sudo()["studio.app"].Browse({App});
	Studio::FDocument Out{{"entries", Studio::FDocument::array()}};
	if (Found.Get("is_own").AsBool())
	{
		Out["about"] = {{"name", Studio::TextIn(Found, "name")}, {"picture", Studio::TextIn(Found, "picture")}, {"roles", Studio::FDocument::array()}};
	}
	return Out.dump();
}

bool FStudioAppVersion::Ships_Implementation(int64_t App)
{
	return !Env().Sudo()["studio.app"].Browse({App}).Get("is_own").AsBool();
}

std::string FStudioAppVersion::Fitting_Implementation(int64_t App, std::string_view Content)
{
	const FRecordset Found = AppToArrange(Env(), App);
	return Studio::WithoutGone(Env(), Found, Studio::Received(Content)).dump();
}

bool FStudioMenu::OnUnlink_Implementation(FSuper Super)
{
	CheckAccess(EPerm::Unlink); // first: what follows is done as the system
	const FRecordset Going = Sudo(), All = Studio::MenusBelow(Going);
	const FRecordset Dashboards = Studio::LiftDashboards(All - Going);
	const FRecordset Entries = Studio::EntriesAt(All);
	const FRecordset Apps = Entries.Related("app_id"), Shipped = Going - Entries.Related("menu_id");
	Studio::DropEntries(Entries, Going);
	const bool bGone = Super();
	if (!Shipped.IsEmpty()) // else somebody deleted the entry itself, and it would be back at once
	{
		Studio::FitApps(Apps);
	}
	Studio::FitDashboards(Dashboards);
	if (!Shipped.IsEmpty()) // no dashboard stands after an entry
	{
		Studio::FitNeighbours(Going.Env());
	}
	return bGone;
}

bool FStudioMenu::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	const bool bDone = Super(Vals); // refuses whoever may not change these menus
	if (Vals.Has("group_ids") || Vals.Has("active") || Vals.Has("parent_id") || Vals.Has("action"))
	{
		Studio::FitScreensBelow(Sudo()); // access: Super asked for the right to write them; nothing of what is below is told
	}
	return bDone;
}

// review: what is hidden from a role would be there for everybody once it is gone. So the turn of the screens is taken first: nobody publishes
// one between, and what is hidden from this role is closed in the same transaction, or the role stays
bool FStudioRole::OnUnlink_Implementation(FSuper Super)
{
	CheckAccess(EPerm::Unlink);
	const FEnv System = Env().Sudo();
	const std::vector<st_id> Going = Ids();
	Studio::TakeScreensTurn(System);
	const FRecordset Kept = Base::Search(System["ir.ui.menu"], FDomain{{.Field = "group_ids", .OperatorCode = ST_IN, .Value = FValue::Ids(*this)}}.WithArchived());
	const FRecordset Apps = Base::Search(System["studio.app"], FDomain{{.Field = "root_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Kept)}}) | Studio::EntriesAt(Kept).Related("app_id");
	const bool bGone = Super();
	Studio::FitHidden(System, {Going.begin(), Going.end()});
	Studio::FitApps(Apps);
	Studio::FitDashboards(Base::Search(System["studio.dashboard"], FDomain()));
	return bGone;
}

bool Studio::IsAppFor(const FEnv& Env, const FDocument& Menu)
{
	const FRecordset Found = RecordCalled(Env.Sudo(), "ir.ui.menu", Menu);
	const bool bOfDashboard = !DashboardsAt(Found).IsEmpty(); // nothing stands in one: it would be left behind on the home screen
	return !Found.IsEmpty() && !bOfDashboard && Found.Related("parent_id").IsEmpty() && !SentAmong(Env, Found).IsEmpty();
}

bool Studio::IsMenuFor(const FEnv& Env, const FRecordset& Menu)
{
	return IsForRoles(Env, Menu) && (TextIn(Menu, "action").empty() || MayOpen(Env, Menu));
}

FRecordset Studio::SentAmong(const FEnv& Env, const FRecordset& Menus, int Level)
{
	FRecordset Out = Menus.Browse({});
	if (Level > MostLevels)
	{
		return Out;
	}
	for (const FRecordset&& Menu : Menus)
	{
		if (!IsMenuFor(Env, Menu))
		{
			continue;
		}
		const FRecordset Below = SentAmong(Env, Base::Search(Menu, FDomain{{.Field = "parent_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Menu.Id())}}), Level + 1);
		Out = !TextIn(Menu, "action").empty() || !Below.IsEmpty() ? Out | Menu | Below : Out;
	}
	return Out;
}

std::optional<Studio::FAppContent> Studio::PublishedContent(const FRecordset& App)
{
	const FRecordset Version = Base::Search(App.Env()["studio.app.version"], FDomain{{.Field = "app_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(App.Id())}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "published"}});
	return Version.IsEmpty() ? std::nullopt : std::optional(ReadContent(App, Version.Get("content").AsStr()));
}

void Studio::FitApps(const FRecordset& Apps)
{
	for (const FRecordset&& App : Apps.Exists())
	{
		try
		{
			App.Env().Atomic([&]
			{
				if (const std::optional<FAppContent> Content = PublishedContent(App))
				{
					WriteMenu(App, *Content);
				}
			});
		}
		catch (const FError&)
		{ // untested: whatever is wrong with one menu, no app is kept from being installed or uninstalled for it
		}
	}
}

void Studio::DropApps(const FEnv& Env)
{
	const FEnv System = Env.Sudo();
	const FRecordset Own = Base::Search(System["studio.app"], FDomain{{.Field = "is_own", .OperatorCode = ST_EQ, .Value = true}});
	DropEntries(Base::Search(System["studio.entry"], FDomain()), System["ir.ui.menu"]);
	DropMenus(Own.Related("root_id"));
}

#undef LOCTEXT_NAMESPACE
