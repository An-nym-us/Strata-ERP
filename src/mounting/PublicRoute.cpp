// The environment of a public app route (PublicRoute.h).
#include "mounting/PublicRoute.h"
#include "Strata/Host.h"

#include <string>

#include <Strata/Sdk.h>

namespace Strata::Core
{

	Host::FEnvPtr OpenPublicRouteEnvironment()
	{
		st_id Public = 0;
		{
			const Host::FEnvPtr System = Host::NewEnv(); // access: only to find the public user's id, read by its external id
			const FRecordset User = Strata::FEnv(System.get()).Ref("base.user_public", false).Exists();
			Public = User.IsEmpty() ? 0 : User.Id();
		}
		return (Public != 0) ? Host::NewEnvAs(Public) : Host::FEnvPtr();
	}

	std::string ChosenFrontPage()
	{
		const Host::FEnvPtr System = Host::NewEnv(); // access: only which app an administrator chose for "/", which whoever opens it sees
		const Strata::FEnv Env(System.get());
		const FValue Chosen = Env.Setting("front_page_id");
		const FRecordset App = Chosen.IsNull() ? Env["ir.module.module"] : Env["ir.module.module"].Browse({Chosen.AsInt()}).Exists();
		return App.IsEmpty() ? std::string() : std::string(App.Get("name").AsStr());
	}

} // namespace Strata::Core
