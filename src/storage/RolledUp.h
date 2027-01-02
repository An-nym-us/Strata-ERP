// Grouping sets added up from the groups of the finest of them: PostgreSQL reads a huge table once, in parallel, for the
// finest groups, and the coarser ones are worked out from those few lines (FStorePage::Sets).
#pragma once

#include "storage/Store.h"

#include <cstdint>
#include <vector>

namespace Strata::Core
{
	// Two whole numbers added up. Past the largest there is, or the smallest, a total is that one, on every storage: it neither
	// starts over at the other end nor fails for everybody who asks for it (609).
	constexpr int64_t AddedWithin(int64_t One, int64_t Other) noexcept
	{
		if (Other > 0 && One > INT64_MAX - Other)
		{
			return INT64_MAX;
		}
		if (Other < 0 && One < INT64_MIN - Other)
		{
			return INT64_MIN;
		}
		return One + Other;
	}
	// Whether each total can be worked out from the totals of smaller groups: not how many different values there are.
	bool CanRollUp(const std::vector<FStoreAggregate>& Aggregates);
	// The totals the finest groups are asked for: an average as its sum and how many have a value, the rest as they are.
	std::vector<FStoreAggregate> FineTotals(const std::vector<FStoreAggregate>& Aggregates);
	// The lines of every set, as FStorePage::Sets has them (place, every grouping or none, the totals), from `Fine`: a line
	// for each finest group, its groupings (those of `Used`, in the order of `By`), its FineTotals, then for each grouping
	// the rank of its value among them, as the database orders them. Each set's lines stand in the order of their values.
	std::vector<std::vector<FVal>> RollUp(const std::vector<std::vector<FVal>>& Fine, uint64_t Used, size_t ByCount, const std::vector<FStoreAggregate>& Aggregates,
	                                      const FStorePage& Page);
} // namespace Strata::Core
