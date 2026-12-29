// The records a batch create has made so far: whether the user may make them is asked once at its end, per model, and
// only of those that are still there then.
#pragma once

#include <Strata/Abi.h>

#include <cstdint>
#include <map>
#include <vector>

namespace Strata::Core
{

	struct FModelClass;

	class FMadeTogether
	{
	public:
		// `Savepoint`: the number of the last one that was set when the record was made.
		void Add(FModelClass* Model, st_id Id, uint32_t Savepoint)
		{
			Made.push_back({.Model = Model, .Id = Id, .Savepoint = Savepoint});
		}
		// These were deleted again.
		void Remove(const FModelClass* Model, const std::vector<st_id>& Ids);
		// The work went back to the savepoint with this number: what was made after it was set is not there any more.
		void ForgetSince(uint32_t Savepoint);
		// Those that are left, by their model.
		[[nodiscard]] std::map<FModelClass*, std::vector<st_id>> ByModel() const;

	private:
		struct FMade
		{
			FModelClass* Model;
			st_id Id;
			uint32_t Savepoint;
		};
		std::vector<FMade> Made{};
	};

} // namespace Strata::Core
