// The context of an environment: which of the values given for a name is in force.
#include <ranges>

#include "records/ContextValues.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"

namespace Strata::Core
{

	namespace
	{
		// The newest value of this name in some frames, the last frame first.
		const FVal* FindIn(const auto& Frames, st_name Key)
		{
			for (const auto& Frame : Frames)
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
	} // namespace

	const FVal* FContextValues::Find(st_name Key) const
	{
		return FindIn(std::views::reverse(Frames), Key);
	}

	const FVal* FContextValues::FindBelowNewest(st_name Key) const
	{
		return FindIn(std::views::reverse(Frames) | std::views::drop(1), Key);
	}

} // namespace Strata::Core
