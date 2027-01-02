// The function by which an app leaves a change of the classes to a background job (st_host_api::change_classes_after): the path and
// body its own route that changes them is called with later, kept in the caller's transaction. The server runs it
// (ServerClassRoutes.h).
#include "Strata/Sdk.h"
#include "access/Access.h"
#include "basics/AppHandles.h"
#include "basics/Values.h"
#include "jobs/Jobs.h"
#include "mounting/ClassesChange.h"
#include "mounting/Runtime.h"
#include "records/Environment.h"

#include <json.hpp>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <string>
#include <string_view>

namespace Strata::Core
{
	namespace
	{
		// review: that nothing the system does, for itself or in somebody's name (a job that runs as the system, work under sudo),
		// leaves a job that works as an administrator
		void RequireOwnAdministrator(FEnv* Env)
		{
			const FEnv& Asking = RequirePointed(Env);
			if (Asking.bAsSystem || Asking.Who.bSystem || Asking.Who.Agent || !HoldsNamed(Env, {"base.group_system"}))
			{
				throw FAccessError("only an administrator, working as themselves, has the models of the database changed");
			}
		}

		int STRATA_CALL ApiChangeClassesAfter(st_env* RawEnv, const char* Path, uint64_t PathLength, const char* Body, uint64_t BodyLength)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				RequireOwnAdministrator(Env);
				const nlohmann::json Given{{"path", std::string(Path, NumberAs<size_t>(PathLength))}, {"body", std::string(Body, NumberAs<size_t>(BodyLength))}};
				const Strata::FEnv Work(RawEnv);
				const std::string Name = NSLOCTEXT("Base", "ChangingTheModels", "Changing the models of the database").ToString();
				if (Jobs::KeepRequest(Work["ir.job"], ClassesJob, Name, Given.dump()).IsEmpty())
				{
					throw FError(Jobs::TooManyKept());
				}
				return 1;
			}
			catch (const std::exception& Problem)
			{
				Env->Fail(Problem);
				return 0;
			}
		}
	} // namespace

	void FillClassesApi(st_host_api& Api) noexcept
	{
		Api.change_classes_after = &ApiChangeClassesAfter;
	}
} // namespace Strata::Core
