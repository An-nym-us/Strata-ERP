// The values that a write or create in progress gives computed fields.
#include "records/GivenValues.h"
#include "Strata/Sdk.h"
#include "basics/WithoutThrowing.h"

#include <cstdint>
#include <vector>

namespace Strata::Core
{

	FGivenValues::FGiving::~FGiving()
	{
		WithoutThrowing("values given to records are still noted as given, and are not worked out again in this request", [this]
		{
			for (const auto& [Model, Slot, Id] : Mine)
			{
				if (const auto Found = Values.Given.find({Model, Slot}); Found != Values.Given.end()) // untested (always so): what is here was put there
				{
					Found->second.erase(Id);
				}
			}
		});
	}

	void FGivenValues::FGiving::Protect(uint32_t Model, uint32_t Slot, const std::vector<st_id>& Ids)
	{
		Outdated.Remove(Model, Slot, Ids);
		for (const st_id Id : Ids)
		{
			Mine.emplace_back(Model, Slot, Id); // noted first, so that what is given is always let go of
			if (!Values.Given[{Model, Slot}].insert(Id).second)
			{
				Mine.pop_back(); // a write around this one gave it
			}
		}
	}

} // namespace Strata::Core
