// What the model ir.apart does (ir_apart.h): a transaction beside the request's own.
#include <base/models/ir_apart.h>

#include "Strata/Host.h"
#include "Strata/Sdk.h"

#include <string>
#include <string_view>

namespace Strata
{

	// review: the work is done as the system. Only an app's own code says which method of which model it is; no request does.
	std::string FIrApart::Run_Implementation(std::string_view Model, std::string_view Method, std::string_view Text)
	{
		const Host::FEnvPtr Handle = Host::NewEnv();
		const FEnv System(Handle.get());
		const std::string Out(System[Model].CallDynamic(Method, {Text}).AsStr());
		System.Commit();
		return Out;
	}

} // namespace Strata
