// The Studio app as a library Strata mounts: arranging screens (Screen.h), and the page of its editor (Editor.h).
#include "Apps.h"
#include "Automation.h"
#include "Buttons.h"
#include "Dashboard.h"
#include "Editor.h"
#include "Layer.h"
#include "Needs.h"
#include "Paper.h"
#include "Screen.h"
#include "Side.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Windows.h"
#include "studio/Version.h"

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;

namespace
{
	// Refuses to delete views while others inherit from them, and names those: the database keeps a view another one is built on.
	void RequireNoneBuiltOn(const FRecordset& Views)
	{
		std::string Named;
		for (const FRecordset&& View : Studio::WithAllBelow(Views, "inherit_id") - Views)
		{
			Named += (Named.empty() ? "'" : ", '") + Studio::TextIn(View, "name") + "' (" + std::to_string(View.Id()) + ")";
		}
		if (!Named.empty())
		{
			throw FError(FLocText::Format(LOCTEXT("ViewsBuiltOn", "Other views inherit from what was made in Studio: {0}. Delete them or let them inherit from another view first."), Named));
		}
	}
} // namespace

STRATA_APP()
{
	App.Register<FStudioVersion, FStudioScreen, FStudioButton, FStudioView, FStudioModule, FStudioNotice, FStudioSide, FStudioNeed>();
	App.Register<FStudioApp, FStudioAppVersion, FStudioEntry, FStudioMenu, FStudioRole>();
	App.Register<FStudioDashboard, FStudioDashboardVersion>();
	App.Register<FStudioAutomation, FStudioAutomationVersion, FStudioSequence>();
	App.Route("/api/studio/sides", ST_ROUTE_USER, [](FEnv Env, const FRouteRequest&, FRouteReply& Reply)
	{
		Reply.Status = 200;
		Reply.Body = Cast<FStudioSide>(Env["studio.side"]).Sides();
	});
	App.Route("/api/studio/dashboard", ST_ROUTE_USER, [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{ Studio::AnswerDashboard(Env, Request, Reply); });
	App.Route("/studio", ST_ROUTE_PUBLIC, [](FEnv, const FRouteRequest& Request, FRouteReply& Reply)
	{ Studio::AnswerFile(StudioEditorFiles(), "/studio", Request, Reply); });
	// The layers and the documents made here are views of Studio's making, and the windows of its buttons and the entries in the
	// menus are its own as well, which no file of its names: they go with it, and every screen and every menu is as shipped.
	App.OnUninstall([](FEnv Env)
	{
		const FRecordset Views = Env.Sudo()["ir.ui.view"];
		const FRecordset Layers = Base::Search(Views, FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = Studio::LayerKey}}.WithArchived());
		const FRecordset Documents = Base::Search(Views, FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = Studio::DocumentKey}}.WithArchived());
		RequireNoneBuiltOn(Layers | Documents);
		Base::Unlink(Layers); // first: some of them are on documents
		Base::Unlink(Documents);
		Studio::DropDashboards(Env);
		Studio::DropApps(Env);
		Studio::DropButtons(Base::Search(Env.Sudo()["studio.button"], FDomain()));
		Studio::DropNotices(Env);
	});
}

#undef LOCTEXT_NAMESPACE
