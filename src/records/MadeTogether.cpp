// The records a batch create has made (MadeTogether.h): which of them are gone again, and which are left to ask about.
#include "records/MadeTogether.h"
#include "Strata/Sdk.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <vector>

namespace Strata::Core
{

	void FMadeTogether::Remove(const FModelClass* Model, const std::vector<st_id>& Ids)
	{
		std::erase_if(Made, [&](const FMade& One)
		{ return One.Model == Model && std::ranges::find(Ids, One.Id) != Ids.end(); });
	}

	void FMadeTogether::ForgetSince(uint32_t Savepoint)
	{
		std::erase_if(Made, [&](const FMade& One) noexcept
		{ return One.Savepoint >= Savepoint; });
	}

	std::map<FModelClass*, std::vector<st_id>> FMadeTogether::ByModel() const
	{
		std::map<FModelClass*, std::vector<st_id>> Left;
		for (const FMade& One : Made)
		{
			Left[One.Model].push_back(One.Id);
		}
		return Left;
	}

} // namespace Strata::Core
