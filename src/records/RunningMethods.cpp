// The compute methods that are running, and the fields refused to them.
#include "records/RunningMethods.h"
#include "records/Cache.h"

#include <utility>

namespace Strata::Core
{

	FRunningMethods::FMarks FRunningMethods::Refuse(FMarks Marks) noexcept
	{
		for (const auto& [Cache, Undeclared] : Refused)
		{
			Cache->Abi.undeclared = nullptr;
		}
		std::swap(Refused, Marks);
		for (const auto& [Cache, Undeclared] : Refused)
		{
			Cache->Abi.undeclared = Undeclared;
		}
		return Marks;
	}

} // namespace Strata::Core
