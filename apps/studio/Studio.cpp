// The Studio app as a library Strata mounts: arranging screens (Screen.h), and the page of its editor (Editor.h).
#include "Apps.h"
#include "Automation.h"
#include "Buttons.h"
#include "CompanyPaper.h"
#include "Dashboard.h"
#include "Editor.h"
#include "Layer.h"
#include "Needs.h"
#include "OwnActions.h"
#include "Paper.h"
#include "Screen.h"
#include "Shipped.h"
#include "Side.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "studio/Version.h"

using namespace Strata;

STRATA_APP()
{
	App.Register<FStudioVersion, FStudioScreen, FStudioButton, FStudioView, FStudioModule, FStudioRoleName, FStudioNotice, FStudioSide, FStudioNeed>();
	App.Register<FStudioCompanyPaper>();
	App.Register<FStudioApp, FStudioAppVersion, FStudioEntry, FStudioMenu, FStudioRole>();
	App.Register<FStudioAction, FStudioActionVersion, FStudioActionRole>();
	App.Register<FStudioDashboard, FStudioDashboardVersion>();
	App.Register<FStudioAutomation, FStudioAutomationVersion, FStudioSequence, FStudioMade>();
	App.Route("/api/studio/sides", ST_ROUTE_USER, [](FEnv Env, const FRouteRequest&, FRouteReply& Reply)
	{
		Reply.Status = 200;
		Reply.Body = Cast<FStudioSide>(Env["studio.side"]).Sides();
	});
	App.Route("/api/studio/dashboard", ST_ROUTE_USER, [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{ Studio::AnswerDashboard(Env, Request, Reply); });
	App.Route("/studio", ST_ROUTE_PUBLIC, [](FEnv, const FRouteRequest& Request, FRouteReply& Reply)
	{ Studio::AnswerFile(StudioEditorFiles(), "/studio", Request, Reply); });
	// The layers and the documents made here are views of Studio's making, and the windows of its buttons, the entries in the menus and
	// those in the menus "Actions" are its own as well, which no file of its names: they go with it, and every screen and every menu is
	// as shipped.
	App.OnUninstall([](FEnv Env)
	{
		const FRecordset Views = Env.Sudo()["ir.ui.view"];
		const FRecordset Layers = Base::Search(Views, FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = Studio::LayerKey}}.WithArchived());
		const FRecordset Documents = Base::Search(Views, FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = Studio::DocumentKey}}.WithArchived());
		Studio::RequireNoneBuiltOn(Layers | Documents);
		Base::Unlink(Layers); // first: some of them are on documents
		Base::Unlink(Documents);
		Studio::DropDashboards(Env);
		Studio::DropApps(Env);
		Studio::DropButtons(Base::Search(Env.Sudo()["studio.button"], FDomain()));
		Studio::DropActions(Env);
		Studio::DropNotices(Env);
	});
}
