// The context of an environment: which of the values given for a name is in force.
#include <ranges>

#include "records/ContextValues.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"

namespace Strata::Core
{

	const FVal* FContextValues::Find(st_name Key) const
	{
		for (const auto& Frame : std::views::reverse(Frames))
		{
			for (const auto& [Name, Value] : Frame)
			{
				if (IsSameName(Name, Key))
				{
					return &Value;
				}
			}
		}
		return nullptr;
	}

} // namespace Strata::Core
