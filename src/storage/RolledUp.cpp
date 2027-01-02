// Grouping sets added up from the finest groups, in their database's order.
#include "storage/RolledUp.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		FVal Number(double Value) noexcept
		{
			FVal Out;
			Out.Type = ST_FLOAT;
			Out.FloatValue = Value;
			return Out;
		}

		// One total of a set's group, from the finest groups it holds. `Into` starts as none.
		void AddUp(FVal& Into, const FVal& Value, EAggregate Kind)
		{
			if (Value.IsNull())
			{
				return;
			}
			if (Into.IsNull())
			{
				Into = Value;
				return;
			}
			if (Kind == EAggregate::Least || Kind == EAggregate::Most)
			{
				const int Order = Compare(Value, Into);
				if (Kind == EAggregate::Least ? Order < 0 : Order > 0)
				{
					Into = Value;
				}
				return;
			}
			if (Into.Type == ST_INT && Value.Type == ST_INT)
			{
				Into.IntValue = AddedWithin(Into.IntValue, Value.IntValue);
				return;
			}
			Into = Number(Into.Num() + Value.Num());
		}

		struct FSetGroup
		{
			std::vector<int64_t> Ranks{}; // the order of its values
			std::vector<FVal> Keys{}, Totals{};
		};
	} // namespace

	bool CanRollUp(const std::vector<FStoreAggregate>& Aggregates)
	{
		return std::ranges::none_of(Aggregates, [](const FStoreAggregate& One) noexcept
		{ return One.TotalKind == EAggregate::Different; });
	}

	std::vector<FStoreAggregate> FineTotals(const std::vector<FStoreAggregate>& Aggregates)
	{
		std::vector<FStoreAggregate> Out;
		for (const FStoreAggregate& One : Aggregates)
		{
			if (One.TotalKind != EAggregate::Average)
			{
				Out.push_back(One);
				continue;
			}
			FStoreAggregate Sum = One;
			FStoreAggregate Filled = One;
			Sum.TotalKind = EAggregate::Sum;
			Sum.Ftype = ST_F_FLOAT; // added up as the average would be
			Filled.TotalKind = EAggregate::Filled;
			Out.push_back(Sum);
			Out.push_back(Filled);
		}
		return Out;
	}

	namespace
	{
		// The groups of one set, by the ranks of their values, each with its values and its totals added up.
		std::map<std::vector<int64_t>, FSetGroup> GroupsOfSet(const std::vector<std::vector<FVal>>& Fine, const std::vector<size_t>& Places, size_t KeyCount,
		                                                      const std::vector<FStoreAggregate>& Asked, uint64_t Set)
		{
			const size_t ByCount = Places.size();
			std::map<std::vector<int64_t>, FSetGroup> Groups;
			for (const std::vector<FVal>& Line : Fine)
			{
				std::vector<int64_t> Ranks;
				Ranks.reserve(ByCount);
				for (size_t Index = 0; Index < ByCount; ++Index)
				{
					Ranks.push_back(((Set >> Index & 1U) != 0U) ? Line.at(KeyCount + Asked.size() + Places.at(Index)).IntValue : 0);
				}
				FSetGroup& Group = Groups[Ranks];
				if (Group.Totals.empty())
				{
					for (size_t Index = 0; Index < ByCount; ++Index)
					{
						Group.Keys.push_back(((Set >> Index & 1U) != 0U) ? Line.at(Places.at(Index)) : FVal{});
					}
					Group.Totals.resize(Asked.size());
				}
				for (size_t Index = 0; Index < Asked.size(); ++Index)
				{
					AddUp(Group.Totals.at(Index), Line.at(KeyCount + Index), Asked.at(Index).TotalKind);
				}
			}
			if (Groups.empty() && (Set == 0U))
			{ // totals over nothing are still one line, as in SQL
				FSetGroup& Whole = Groups[std::vector<int64_t>(ByCount, 0)];
				Whole.Keys.resize(ByCount);
				Whole.Totals.resize(Asked.size());
			}
			return Groups;
		}

		// A set's line: its place, its values, then each total asked for, an average from its sum and how many it holds.
		std::vector<FVal> SetLine(size_t SetIndex, const FSetGroup& Group, const std::vector<FStoreAggregate>& Aggregates)
		{
			std::vector<FVal> Line{FVal::OfInt(NumberAs<int64_t>(SetIndex))};
			Line.insert(Line.end(), Group.Keys.begin(), Group.Keys.end());
			size_t At = 0;
			for (const FStoreAggregate& Asked : Aggregates)
			{
				const EAggregate Kind = Asked.TotalKind;
				const FVal& Total = Group.Totals.at(At++);
				if (Kind == EAggregate::Average)
				{
					const FVal& Sum = Total;
					const FVal& Filled = Group.Totals.at(At++);
					Line.push_back(Filled.IsNull() || Filled.IntValue == 0 ? FVal{} : Number(Sum.Num() / NumberCutTo<double>(Filled.IntValue)));
					continue;
				}
				const bool bCounts = Kind == EAggregate::Records || Kind == EAggregate::Filled;
				Line.push_back(bCounts && Total.IsNull() ? FVal::OfInt(0) : Total);
			}
			return Line;
		}
	} // namespace

	std::vector<std::vector<FVal>> RollUp(const std::vector<std::vector<FVal>>& Fine, uint64_t Used, size_t ByCount, const std::vector<FStoreAggregate>& Aggregates,
	                                      const FStorePage& Page)
	{
		std::vector<size_t> Places; // where each grouping of `By` stands in a fine line, if it is there
		for (size_t Index = 0, Next = 0; Index < ByCount; ++Index)
		{
			Places.push_back(((Used >> Index & 1U) != 0U) ? Next++ : SIZE_MAX);
		}
		const auto KeyCount = NumberAs<size_t>(std::ranges::count_if(Places, [](size_t One) noexcept
		{ return One != SIZE_MAX; }));
		const std::vector<FStoreAggregate> Asked = FineTotals(Aggregates);
		std::vector<std::vector<FVal>> Out;
		size_t Bytes = 0;
		for (const std::vector<FVal>& Line : Fine)
		{
			Bytes += BytesOf(Line); // still held, and once more by the groups of the set under way
		}
		for (size_t SetIndex = 0; SetIndex < Page.Sets.size(); ++SetIndex)
		{
			for (const auto& [Ranks, Group] : GroupsOfSet(Fine, Places, KeyCount, Asked, Page.Sets.at(SetIndex)))
			{
				Out.push_back(SetLine(SetIndex, Group, Aggregates));
				Bytes += BytesOf(Out.back());
				if (Page.Held)
				{
					Page.Held(Bytes);
				}
				if (Out.size() == Page.Limit) // never so with no limit (0): a line is there
				{
					return Out;
				}
			}
		}
		return Out;
	}
} // namespace Strata::Core
