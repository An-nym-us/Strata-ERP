// Dashboards (Dashboard.h): making, publishing, showing and taking them away, and what a reader's page is told.
#include "Apps.h"
#include "Checks.h"
#include "Dashboard.h"
#include "DashboardContent.h"
#include "Entries.h"
#include "FieldKinds.h"
#include "Members.h"
#include "Windows.h"

#include <Strata/Base.h>

#include <algorithm>
#include <array>
#include <map>

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;

namespace
{
	constexpr int64_t MostDashboards = 200;
	constexpr int64_t MostVersionsRead = 100; // of one dashboard, for what stood on it before
	constexpr int64_t AfterAllOthers = 1000;  // its place among the entries of an app
	constexpr size_t LongestQuestion = 200;   // characters a reader's page sends

	constexpr std::string_view TagBefore = "studio.dashboard."; // and its number

	[[noreturn]] void RefuseDashboard()
	{
		throw FMissingError(LOCTEXT("NoDashboard", "This dashboard is not there."));
	}

	// The dashboard somebody arranges, under Sudo; refused where they may not, and where it is not there for them.
	FRecordset DashboardToArrange(const FEnv& Env, int64_t Dashboard)
	{
		Studio::RequireSettings(Env);
		const FRecordset Found = Base::Search(Env["studio.dashboard"], FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Dashboard)}}); // as they are, so that the rule of their own dashboards holds
		if (Found.IsEmpty())
		{
			RefuseDashboard();
		}
		return Found.Sudo();
	}

	// The same for one that is about to be shown, hidden or deleted: whoever publishes it meanwhile waits.
	FRecordset DashboardToChange(const FEnv& Env, int64_t Dashboard)
	{
		Studio::RequireSettings(Env); // first: nobody else makes them wait who arrange it
		Cast<FStudioVersion>(Env["studio.dashboard.version"]).KeepToOneself(Dashboard);
		return DashboardToArrange(Env, Dashboard);
	}

	// Those of the versions of a dashboard, drafts first, then the newest. `Dashboard`: under Sudo.
	FRecordset VersionsIn(const FRecordset& Dashboard, const FDomain& Among)
	{
		return Base::Search(Dashboard.Env()["studio.dashboard.version"], (FDomain{{.Field = "dashboard_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Dashboard.Id())}} && Among).OrderBy("state, number desc").Limit(MostVersionsRead));
	}

	// What stands on a dashboard for somebody who works on it: their own draft, and then what is published.
	FRecordset VersionsStanding(const FRecordset& Dashboard, st_id Person)
	{
		return VersionsIn(Dashboard, FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "published"}} || (FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "draft"}} && FDomain{{.Field = "author_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Person)}}));
	}

	Studio::FDocument ContentOfVersion(const FRecordset& Version)
	{
		return Studio::Parsed(Version.Get("content").AsStr());
	}

	// What a dashboard is called, as its maker sees it: nobody else sees one that is not published, and theirs is what the draft says.
	std::string ShownName(const FRecordset& Dashboard, st_id Person)
	{
		const FRecordset Draft = Studio::TextIn(Dashboard, "state") == "draft" ? VersionsIn(Dashboard, FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "draft"}, {.Field = "author_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Person)}}) : Dashboard.Browse({});
		return Draft.IsEmpty() ? Studio::TextIn(Dashboard, "name") : Studio::TextOf(ContentOfVersion(Draft), "name");
	}

	// A new one of nobody's but the caller's, with nothing on it yet; refused where there are too many.
	st_id NewDashboard(const FEnv& Env)
	{
		const FEnv System = Env.Sudo();
		Env.LockKey("making a dashboard");
		if (Base::SearchCount(System["studio.dashboard"], FDomain()) >= MostDashboards)
		{
			throw FError(FLocText::Format(LOCTEXT("DashboardsMost", "At most {0} dashboards can be made. Delete one first."), MostDashboards));
		}
		return Base::Create(System["studio.dashboard"], System.Vals({{"author_id", FValue::Ref(Env.Uid())}})).Id();
	}

	std::string TagOf(st_id Dashboard)
	{
		return std::string(TagBefore) + std::to_string(Dashboard);
	}

	// ---- how people come to it ----

	// Takes a dashboard out of the menu, and what the menu opens with it. `Dashboards`: under Sudo. What Studio has below it, where
	// somebody moved it by hand, goes back to where it was published: it would be left on everybody's home screen.
	void DropWays(const FRecordset& Dashboards)
	{
		const FEnv System = Dashboards.Env();
		const FRecordset Actions = Dashboards.Related("action_id"), Menus = Dashboards.Related("menu_id");
		const FRecordset Below = Studio::MenusBelow(Menus) - Menus;
		const FRecordset Inside = Studio::LiftDashboards(Below);
		const FRecordset Entries = Base::Search(System["studio.entry"], FDomain{{.Field = "menu_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Below)}});
		const FRecordset Apps = Entries.Related("app_id");
		Studio::DropEntries(Entries, Menus);
		Studio::DropMenus(Menus);
		Base::Unlink(Actions);
		Base::Unlink(Dashboards.Related("screen_id")); // those there are now: a menu that was moved just before may have given one a new one
		Studio::FitApps(Apps);
		Studio::FitDashboards(Inside);
	}

	// The top menu a dashboard is to stand under, by its number; 0 where it stands alone, as when that app is gone.
	st_id PlaceIn(const FRecordset& Dashboard, const Studio::FDocument& Content)
	{
		const Studio::FDocument& Place = Studio::MemberAt(Content, "place");
		const FRecordset Above = Studio::RecordCalled(Dashboard.Env(), "ir.ui.menu", Place);
		const bool bTop = !Above.IsEmpty() && Above.Related("parent_id").IsEmpty() && Above.Id() != Dashboard.Related("menu_id").Id();
		return bTop ? Above.Id() : 0;
	}

	// The menu of a dashboard and all above it; none where nobody is sent it (MenusJson): one of them is switched off, or they stand
	// below one another in a circle.
	FRecordset WayTo(const FRecordset& Dashboard)
	{
		const FRecordset Own = Dashboard.Related("menu_id");
		FRecordset Way = Own.Browse({});
		bool bSent = true;
		for (FRecordset Menu = Own; bSent && !Menu.IsEmpty(); Menu = Menu.Related("parent_id"))
		{
			bSent = Menu.Get("active").AsBool() && !Way.Contains(Menu.Id());
			Way = bSent ? Way | Menu : Own.Browse({});
		}
		return Way;
	}

	// Writes the screen a dashboard is shown in, as its menu stands now. The client is sent the names of all screens that are for
	// somebody, so there is none while nobody is sent the menu, and it is kept to the roles of the dashboard, or else to those of a
	// menu above. A screen cannot ask for the roles of two at once, nor whether somebody may use what a menu above opens: then its
	// name says nothing.
	void WriteScreen(const FRecordset& Dashboard, const Studio::FDocument& Content)
	{
		const FEnv System = Dashboard.Env();
		const std::vector<std::string> Named = Studio::RolesOf(Content);
		const FRecordset Way = WayTo(Dashboard), Had = Dashboard.Related("screen_id");
		std::vector<st_id> Roles = Studio::RolesThere(System, Named);
		bool bNameless = false;
		st_id Screen = 0;
		if (!Way.IsEmpty() && Named.empty() == Roles.empty()) // untested (without the roles): where those are all gone its menu goes too (WriteWays); it would be for everybody
		{
			for (const FRecordset&& Menu : Way)
			{
				std::vector<st_id> Here = Menu.Related("group_ids").Ids();
				std::ranges::stable_sort(Here);
				const bool bOpens = Menu.Id() != Dashboard.Related("menu_id").Id() && !Studio::TextIn(Menu, "action").empty();
				bNameless = bNameless || bOpens || (!Here.empty() && !Roles.empty() && Here != Roles);
				Roles = Roles.empty() ? Here : Roles;
			}
			const std::string Tag = TagOf(Dashboard.Id());
			const FVals Wanted = System.Vals({{"name", bNameless ? Tag : Studio::TextOf(Content, "name")}, {"tag", Tag}, {"module", "/studio/dashboard.js"}});
			Screen = Studio::KeepWithRoles(Had, Wanted, std::array<std::string_view, 3>{{"name", "tag", "module"}}, Roles);
		}
		Studio::WriteWhatDiffers(Dashboard, System.Vals({{"screen_id", Screen ? FValue::Ref(Screen) : FValue()}}), std::array<std::string_view, 1>{{"screen_id"}});
		if (!Screen)
		{
			Base::Unlink(Had);
		}
	}

	// Writes the menu, the action and the screen of a dashboard that is shown. The menu is kept to its roles; where those are all
	// gone nobody comes to it: without a role it would be there for everybody.
	void WriteWays(const FRecordset& Dashboard, const Studio::FDocument& Content)
	{
		const FEnv System = Dashboard.Env();
		const std::vector<std::string> Named = Studio::RolesOf(Content);
		const std::vector<st_id> Roles = Studio::RolesThere(System, Named);
		if (!Named.empty() && Roles.empty())
		{
			DropWays(Dashboard);
			return;
		}
		const std::string Name = Studio::TextOf(Content, "name"), Tag = TagOf(Dashboard.Id());
		const st_id Above = PlaceIn(Dashboard, Content);
		const st_id Action = Studio::KeepRecord(Dashboard.Related("action_id"), System.Vals({{"name", Name}, {"tag", Tag}}), std::array<std::string_view, 2>{{"name", "tag"}});
		const FVals Wanted = System.Vals({{"name", Name},
		                                  {"parent_id", Above ? FValue::Ref(Above) : FValue()},
		                                  {"action", "ir.actions.client," + std::to_string(Action)},
		                                  {"web_icon", Above ? FValue() : FValue("studio,static/app-chart.svg")},
		                                  {"sequence", AfterAllOthers},
		                                  {"active", true}});
		const st_id Menu = Studio::KeepWithRoles(Dashboard.Related("menu_id"), Wanted, std::array<std::string_view, 5>{{"name", "parent_id", "action", "web_icon", "active"}}, Roles);
		Studio::WriteWhatDiffers(Dashboard, System.Vals({{"action_id", FValue::Ref(Action)}, {"menu_id", FValue::Ref(Menu)}}), std::array<std::string_view, 2>{{"action_id", "menu_id"}});
		WriteScreen(Dashboard, Content);
	}

	// ---- what a reader is told ----

	// Whether somebody is sent the menu a dashboard is opened by, as the server decides it (MenusJson): it and all above it are
	// switched on, for one of their roles, and open nothing they may not use.
	bool IsInMenuOf(const FEnv& Env, const FRecordset& Dashboard)
	{
		const FRecordset Way = WayTo(Dashboard);
		bool bSent = !Way.IsEmpty();
		for (const FRecordset&& Menu : Way)
		{
			bSent = bSent && Studio::IsMenuFor(Env, Menu);
		}
		return bSent;
	}

	// Writes something of each of these dashboards that is shown, with what is published of it.
	void WriteShown(const FRecordset& Dashboards, void (*WriteOne)(const FRecordset&, const Studio::FDocument&))
	{
		for (const FRecordset&& Dashboard : Dashboards.Sudo().Exists())
		{
			if (Studio::TextIn(Dashboard, "state") != "shown")
			{
				continue;
			}
			try
			{
				Dashboard.Env().Atomic([&]
				{ WriteOne(Dashboard, ContentOfVersion(VersionsIn(Dashboard, FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "published"}}))); });
			}
			catch (const FError&)
			{ // untested: whatever is wrong with one menu, no app is kept from being installed or uninstalled for it
			}
		}
	}

	// The dashboard a reader's page asks for, as it is for them; nothing (null) for one that is not there for them, whatever the
	// reason.
	Studio::FDocument Answered(const FEnv& Env, std::string_view Body)
	{
		const FEnv System = Env.Sudo(); // access: who holds none of its roles, or is not sent its menu, is told nothing, and what is on it is tried with their own rights (DashboardFor)
		const int64_t Number = Studio::NumberOf(Studio::Received(Body, LongestQuestion), "dashboard");
		const FRecordset Dashboard = Base::Search(System["studio.dashboard"], FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Number)}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "shown"}});
		const FRecordset Version = Dashboard.IsEmpty() ? Dashboard : VersionsIn(Dashboard, FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "published"}});
		if (Version.IsEmpty() || !IsInMenuOf(Env, Dashboard))
		{
			return {};
		}
		const Studio::FDocument Content = ContentOfVersion(Version);
		return Studio::IsForReader(Env, Content) ? Studio::DashboardFor(Env, Content) : Studio::FDocument();
	}
} // namespace

std::string FStudioDashboard::Dashboards_Implementation()
{
	Studio::RequireSettings(Env());
	Studio::FDocument Out = Studio::FDocument::array();
	for (const FRecordset&& Dashboard : Base::Search(Env()["studio.dashboard"], FDomain()).Sudo())
	{
		Out.push_back({{"id", Dashboard.Id()}, {"name", ShownName(Dashboard, Env().Uid())}, {"state", Studio::TextIn(Dashboard, "state")}, {"tag", TagOf(Dashboard.Id())}});
	}
	return Out.dump();
}

std::string FStudioDashboard::Places_Implementation()
{
	Studio::RequireSettings(Env());
	const FEnv System = Env().Sudo();
	std::map<st_id, std::string> Keys = Studio::KeysOf(System, "ir.ui.menu");
	Studio::FDocument Out = Studio::FDocument::array();
	for (const FRecordset&& Menu : Base::Search(System["ir.ui.menu"], FDomain{{.Field = "parent_id", .OperatorCode = ST_EQ, .Value = FValue()}}.OrderBy("sequence, id")))
	{
		if (Studio::IsAppFor(Env(), Menu.Id()))
		{
			const Studio::FDocument Place = Keys.contains(Menu.Id()) ? Studio::FDocument(Keys[Menu.Id()]) : Studio::FDocument(Menu.Id());
			Out.push_back({{"place", Place}, {"name", Studio::TextIn(Menu, "name")}});
		}
	}
	return Out.dump();
}

int64_t FStudioDashboard::Make_Implementation(std::string_view Content)
{
	Studio::RequireSettings(Env());
	const st_id Dashboard = NewDashboard(Env());
	Cast<FStudioVersion>(Env()["studio.dashboard.version"]).KeepDraft(Dashboard, Content, 0, "");
	return Dashboard;
}

int64_t FStudioDashboard::MakeCopy_Implementation(int64_t Dashboard, std::string_view Called)
{
	const FRecordset Found = DashboardToArrange(Env(), Dashboard);
	if (!Studio::HasLetter(Called, Studio::IsSeen))
	{
		throw FError(LOCTEXT("CopyUnnamed", "Give the copy a name."));
	}
	const FRecordset Versions = VersionsStanding(Found, Env().Uid());
	Studio::FDocument Content = Studio::Parsed(Versions.IsEmpty() ? Cast<FStudioVersion>(Env()["studio.dashboard.version"]).StartingContent(Dashboard) : std::string(Versions[0].Get("content").AsStr()));
	Content["name"] = Called;
	const std::string Written = Content.dump();
	Studio::DashboardIn(Written);
	const st_id Copy = NewDashboard(Env());
	// Not kept as a draft is (KeepDraft): that refuses a tile whose app is gone, and a copy has all the first one has.
	Base::Create(Found.Env()["studio.dashboard.version"], Found.Env().Vals({{"dashboard_id", FValue::Ref(Copy)}, {"author_id", FValue::Ref(Env().Uid())}, {"content", Written}, {"based_on", 0}}));
	return Copy;
}

void FStudioDashboard::TakeDown_Implementation(int64_t Dashboard)
{
	const FRecordset Found = DashboardToChange(Env(), Dashboard);
	if (Studio::TextIn(Found, "state") == "shown")
	{
		Base::Write(Found, Found.Env().Vals({{"state", "taken_down"}}));
		DropWays(Found);
	}
}

void FStudioDashboard::PutBack_Implementation(int64_t Dashboard)
{
	const FRecordset Found = DashboardToChange(Env(), Dashboard);
	if (Studio::TextIn(Found, "state") == "taken_down")
	{
		Base::Write(Found, Found.Env().Vals({{"state", "shown"}}));
		WriteWays(Found, ContentOfVersion(VersionsIn(Found, FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "published"}})));
	}
}

void FStudioDashboard::TakeAway_Implementation(int64_t Dashboard, std::string_view Called)
{
	const FRecordset Going = DashboardToChange(Env(), Dashboard);
	if (ShownName(Going, Env().Uid()) != Called)
	{
		throw FError(LOCTEXT("OtherDashboard", "The dashboard is called something else. Nothing was deleted."));
	}
	DropWays(Going);
	Base::Unlink(Going);
}

std::string_view FStudioDashboardVersion::ThingField_Implementation()
{
	return "dashboard_id";
}

void FStudioDashboardVersion::RequireEditor_Implementation(int64_t Dashboard)
{
	DashboardToArrange(Env(), Dashboard);
}

void FStudioDashboardVersion::CheckContent_Implementation(int64_t Dashboard, std::string_view Content)
{
	Studio::RequireOnDashboard(Env(), Studio::DashboardIn(Content), [&]
	{
		std::vector<Studio::FDocument> Before;
		const FRecordset Found = Env().Sudo()["studio.dashboard"].Browse({Dashboard});
		// Their own draft as well: an app may have gone while they were working on it. Those of the past are read by themselves, as only
		// so many are: what stands there now would not be among them.
		for (const FRecordset& Versions : {VersionsStanding(Found, Env().Uid()), VersionsIn(Found, FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "past"}})})
		{
			for (const FRecordset&& Version : Versions)
			{
				Before.push_back(ContentOfVersion(Version));
			}
		}
		return Before;
	});
}

void FStudioDashboardVersion::PutInPlace_Implementation(int64_t Dashboard, std::string_view Content)
{
	const Studio::FDocument Read = Studio::DashboardIn(Content);
	const std::string Name = Studio::TextOf(Read, "name");
	if (!Studio::HasLetter(Name, Studio::IsSeen))
	{
		throw FError(LOCTEXT("DashboardUnnamed", "Give the dashboard a name first."));
	}
	const FRecordset Found = Env().Sudo()["studio.dashboard"].Browse({Dashboard});
	Base::Write(Found, Found.Env().Vals({{"name", Name}, {"state", "shown"}}));
	WriteWays(Found, Read);
}

std::string FStudioDashboardVersion::StartingContent_Implementation(int64_t)
{
	return R"({"name": "", "place": "", "roles": [], "items": []})";
}

std::string FStudioDashboardVersion::Lost_Implementation(int64_t Dashboard, std::string_view Content)
{
	RequireEditor(Dashboard);
	Studio::Received(Content);
	return Studio::FDocument(Studio::TilesLost(Env(), Studio::DashboardIn(Content))).dump();
}

void Studio::AnswerDashboard(FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
{
	FDocument Out;
	try
	{
		Out = Answered(Env, Request.Body);
	}
	catch (const FFault&) // a mistake of ours, not a refusal: the host says so
	{
		throw;
	}
	catch (const FError&)
	{ // a question that is none is answered as one for a dashboard that is not there
	}
	if (Out.is_null())
	{
		Out = {{"error", {{"message", LOCTEXT("NotForYou", "This is not there.").ToString()}}}};
		Reply.Status = 404;
	}
	else
	{
		Reply.Status = 200;
	}
	Reply.Headers = {{"Cache-Control", "no-store"}};
	Reply.Body = Out.dump();
}

void Studio::FitDashboards(const FRecordset& Dashboards)
{
	WriteShown(Dashboards, WriteWays);
}

void Studio::FitScreensBelow(const FRecordset& Menus)
{
	const FRecordset Below = MenusBelow(Menus);
	WriteShown(Base::Search(Below.Env()["studio.dashboard"], FDomain{{.Field = "menu_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Below)}}), WriteScreen);
}

FRecordset Studio::LiftDashboards(const FRecordset& Menus)
{
	const FRecordset Dashboards = Base::Search(Menus.Env()["studio.dashboard"], FDomain{{.Field = "menu_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Menus)}});
	Base::Write(Dashboards.Related("menu_id"), Menus.Env().Vals({{"parent_id", FValue()}}));
	return Dashboards;
}

void Studio::DropDashboards(const FEnv& Env)
{
	DropWays(Base::Search(Env.Sudo()["studio.dashboard"], FDomain()));
}

#undef LOCTEXT_NAMESPACE
