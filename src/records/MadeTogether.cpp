// The records a batch create has made (MadeTogether.h): which of them are gone again, and which are left to ask about.
#include "records/MadeTogether.h"
#include "Strata/Sdk.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <map>
#include <vector>

namespace Strata::Core
{

	void FMadeTogether::Remove(const FModelClass* Model, const std::vector<st_id>& Ids)
	{
		std::erase_if(Made, [&](const FMade& One)
		{ return One.Model == Model && std::ranges::find(Ids, One.Id) != Ids.end(); });
	}

	void FMadeTogether::KeepAllowed(const FWhoMay& Who, const std::vector<st_id>& Ids)
	{
		KnownAllowed[Who].insert(Ids.begin(), Ids.end());
	}

	std::vector<st_id> FMadeTogether::TakeAllowed(const FWhoMay& Who, std::vector<st_id>& Ids) const
	{
		std::vector<st_id> Known;
		const auto Found = KnownAllowed.find(Who);
		if (Found != KnownAllowed.end())
		{
			std::ranges::copy_if(Ids, std::back_inserter(Known), [&](st_id Id)
			{ return Found->second.contains(Id); });
			std::erase_if(Ids, [&](st_id Id)
			{ return Found->second.contains(Id); });
		}
		return Known;
	}

	std::vector<st_id> FMadeTogether::NamedOf(const FModelClass* Model) const
	{
		const auto Found = Named.find(Model);
		return Found == Named.end() ? std::vector<st_id>{} : std::vector<st_id>(Found->second.begin(), Found->second.end());
	}

	void FMadeTogether::ForgetAllowed(const FModelClass* Model)
	{
		std::erase_if(KnownAllowed, [&](const auto& One)
		{ return One.first.Model == Model; });
	}

	void FMadeTogether::ForgetAllowed() noexcept
	{
		KnownAllowed.clear();
	}

	void FMadeTogether::ForgetSince(uint32_t Savepoint)
	{
		KnownAllowed.clear();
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
