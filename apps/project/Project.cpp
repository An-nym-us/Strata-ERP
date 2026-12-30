// The project app as a library Strata mounts: registers the models declared in Project.h.
#include "Project.h"
#include "Strata/Sdk.h"

using namespace Strata;

STRATA_APP()
{
	App.Register<FProjectTags, FProjectTaskType, FProject, FProjectTask>();
	App.Migrate("1.1", [](FEnv Env)
	{
		Project::KeepFirstPlanOfAll(Env["project.project"], Project::ProjectPlan);
		Project::KeepFirstPlanOfAll(Env["project.task"], Project::TaskPlan);
	});
}
