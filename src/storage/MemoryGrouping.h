// Puts the records of a store kept in memory into groups and adds up their totals.
#pragma once

#include "storage/MemoryTables.h"
#include "storage/RolledUp.h"

#include <map>
#include <set>
#include <vector>

namespace Strata::Core
{

	// Groups in the order of their values, those without one last.
	struct FGroupOrder
	{
		bool operator()(const std::vector<FVal>& Left, const std::vector<FVal>& Right) const
		{
			for (size_t Index = 0; Index < Left.size(); ++Index)
			{
				const FVal& One = Left.at(Index);
				const FVal& Other = Right.at(Index);
				if (One.IsNull() != Other.IsNull())
				{
					return Other.IsNull();
				}
				const int Order = One.IsNull() ? 0 : Compare(One, Other);
				if (Order != 0)
				{
					return Order < 0;
				}
			}
			return false;
		}
	};

	// One column's total over the records of a group, while they are gone through.
	class FRunningTotal
	{
	public:
		// `bDifferent`: how many different ones there are is asked for.
		void Add(const FVal& Value, bool bDifferent)
		{
			if (Value.IsNull())
			{
				return;
			}
			++Filled;
			Whole = AddedWithin(Whole, Value.Type == ST_FLOAT ? 0 : Value.IntValue);
			Sum += Value.Type == ST_FLOAT ? Value.FloatValue : NumberCutTo<double>(Value.IntValue);
			if (Least.IsNull() || Compare(Value, Least) < 0) // untested (< as <=): one as small is the same
			{
				Least = Value;
			}
			if (Compare(Value, Most) > 0) // untested (> as >=): one as large is the same
			{
				Most = Value;
			}
			if (bDifferent) // untested: only faster
			{
				Seen.insert({Value});
			}
		}

		// The total asked for; none over no values, except of how many there were.
		[[nodiscard]] FVal Result(const FStoreAggregate& Asked) const
		{
			if (Asked.TotalKind == EAggregate::Filled)
			{
				return FVal::OfInt(Filled);
			}
			if (Asked.TotalKind == EAggregate::Different)
			{
				return FVal::OfInt(NumberAs<int64_t>(Seen.size()));
			}
			if (Asked.TotalKind == EAggregate::Least)
			{
				return Least;
			}
			if (Asked.TotalKind == EAggregate::Most)
			{
				return Most;
			}
			if (Asked.TotalKind == EAggregate::Average)
			{
				return (Filled != 0) ? FVal::From(FValue(Sum / NumberCutTo<double>(Filled)).Raw) : FVal{};
			}
			// The sum; how many records there are is the group's to say, not a column's.
			if (Filled == 0)
			{
				return FVal{};
			}
			return Asked.Ftype == ST_F_INT ? FVal::OfInt(Whole) : FVal::From(FValue(Sum).Raw);
		}

	private:
		int64_t Filled = 0, Whole = 0;
		double Sum = 0;
		FVal Least{}, Most{};
		std::set<std::vector<FVal>, FGroupOrder> Seen{};
	};

	// One question for groups: the records it is about are added one by one, then it gives its lines.
	class FMemoryGrouping
	{
	public:
		FMemoryGrouping(FMemoryTables& InTables, const std::vector<FStoreGroup>& InBy, const std::vector<FStoreAggregate>& InAggregates);
		FMemoryGrouping(const FMemoryGrouping&) = delete;
		FMemoryGrouping& operator=(const FMemoryGrouping&) = delete;
		FMemoryGrouping(FMemoryGrouping&&) = delete;
		FMemoryGrouping& operator=(FMemoryGrouping&&) = delete;
		~FMemoryGrouping() = default;

		void Add(st_id Id, const FMemoryRow& Row);
		// One line per group: its values, then its totals; those on the page.
		std::vector<std::vector<FVal>> Lines(const FStorePage& Page);

	private:
		struct FGroupTotals
		{
			int64_t Records = 0;
			std::vector<FRunningTotal> Each{};
		};

		using FLinks = std::map<st_id, std::vector<FVal>>; // a record, and those it is linked to

		std::vector<std::vector<FVal>> GroupsOf(st_id Id, const FMemoryRow& Row);

		FMemoryTables& Tables;
		const std::vector<FStoreGroup>& By;
		const std::vector<FStoreAggregate>& Aggregates;
		std::vector<FLinks> Links{}; // beside By; empty where that is a column
		std::map<std::vector<FVal>, FGroupTotals, FGroupOrder> Groups{};
	};

} // namespace Strata::Core
