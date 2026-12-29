// The Studio app as a library Strata mounts: arranging screens (Screen.h), and the page of its editor (Editor.h).
#include "Editor.h"
#include "Screen.h"
#include "Side.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "studio/Version.h"

using namespace Strata;

STRATA_APP()
{
	App.Register<FStudioVersion, FStudioScreen, FStudioView, FStudioModule, FStudioNotice, FStudioSide>();
	App.Route("/api/studio/sides", ST_ROUTE_USER, [](FEnv Env, const FRouteRequest&, FRouteReply& Reply)
	{
		Reply.Status = 200;
		Reply.Body = Cast<FStudioSide>(Env["studio.side"]).Sides();
	});
	App.Route("/studio", ST_ROUTE_PUBLIC, [](FEnv, const FRouteRequest& Request, FRouteReply& Reply)
	{ Studio::AnswerFile(StudioEditorFiles(), "/studio", Request, Reply); });
	// The layers are views of Studio's making, which no file of its names: they go with it, and every screen is as shipped.
	App.OnUninstall([](FEnv Env)
	{
		const FRecordset Layers = Base::Search(Env.Sudo()["ir.ui.view"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "studio.layer"}}.WithArchived());
		Base::Unlink(Layers);
		Studio::DropNotices(Env);
	});
}
