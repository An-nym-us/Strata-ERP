// The try that is under way on each thread, which a clash is noted for (Clashes.h).
#include "storage/Clashes.h"

namespace Strata::Core
{
	constinit thread_local FNextTry* FNextTry::Here = nullptr;
} // namespace Strata::Core
