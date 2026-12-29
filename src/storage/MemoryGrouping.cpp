// Groups and totals in memory (MemoryGrouping.h), in the order PostgreSQL gives them.
#include "storage/MemoryGrouping.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "storage/MemoryTables.h"
#include "storage/Store.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		// Puts lines in the order asked for by their columns, those without a value last, and leaves the page wanted.
		void SortAndCut(std::vector<std::vector<FVal>>& Lines, const FStorePage& Page)
		{
			std::ranges::stable_sort(Lines, [&](const std::vector<FVal>& Left, const std::vector<FVal>& Right)
			{
				for (const auto& [Column, bDescending] : Page.ByResult)
				{
					const FVal& One = Left.at(Column);
					const FVal& Other = Right.at(Column);
					if (One.IsNull() != Other.IsNull())
					{
						return Other.IsNull(); // without a value: last, whichever way
					}
					const int Order = One.IsNull() ? 0 : Compare(One, Other);
					if (Order != 0)
					{
						return bDescending ? Order > 0 : Order < 0;
					}
				}
				return false;
			});
			Lines.erase(Lines.begin(), Lines.begin() + NumberAs<std::ptrdiff_t>(std::min<size_t>(Page.Offset, Lines.size())));
			if ((Page.Limit != 0U) && Lines.size() > Page.Limit) // untested (> as >=): a list already as long as asked keeps its length
			{
				Lines.resize(Page.Limit);
			}
		}

		// The start of the hour, day, week, month, quarter or year a date falls in, on the clock of `Zone` (none: UTC).
		FVal StartOfPeriod(const FVal& Moment, const std::string& To, const std::string& Zone)
		{
			FVal Value = Moment;
			if (To.empty() || Value.IsNull())
			{
				return Value;
			}
			constexpr int64_t DayMicros = 86400000000;
			constexpr auto HourMicros = int64_t{3600000000};
			const bool bTime = Value.Type == ST_DATETIME;
			if (!Zone.empty())
			{
				const std::chrono::sys_time<std::chrono::microseconds> At{std::chrono::microseconds(Value.IntValue)};
				Value.IntValue = std::chrono::locate_zone(Zone)->to_local(At).time_since_epoch().count();
			}
			if (To == "hour")
			{
				Value.IntValue -= ((Value.IntValue % HourMicros) + HourMicros) % HourMicros;
				return Value;
			}
			int64_t Days = Value.IntValue;
			if (bTime)
			{
				Days = Value.IntValue >= 0 ? Value.IntValue / DayMicros : -((-Value.IntValue + DayMicros - 1) / DayMicros);
			}
			const FDateValue Day{Days};
			if (To == "week")
			{
				Days -= ((Days % 7) + 7 + 3) % 7; // 1970-01-01 was a Thursday; weeks start on Monday
			}
			else if (To == "month")
			{
				Days = FDateValue::Of(Day.Year(), Day.Month(), 1).Days;
			}
			else if (To == "quarter")
			{
				Days = FDateValue::Of(Day.Year(), ((Day.Month() - 1) / 3 * 3) + 1, 1).Days;
			}
			else if (To == "year")
			{
				Days = FDateValue::Of(Day.Year(), 1, 1).Days;
			}
			Value.IntValue = bTime ? Days * DayMicros : Days;
			return Value;
		}

		// The records each record is linked to, for grouping by them.
		std::map<st_id, std::vector<FVal>> LinksOf(FMemoryTables& Tables, const FStoreGroup& By)
		{
			std::map<st_id, std::vector<FVal>> Out;
			if (By.RelationTable.Table.empty()) // untested (never so): no table has no name, so no link is found in it
			{
				return Out;
			}
			const std::set<st_id> Only(By.Only ? By.Only->begin() : std::vector<st_id>::const_iterator(), By.Only ? By.Only->end() : std::vector<st_id>::const_iterator());
			bool bSwapped = false;
			Tables.ForEachSeen(Tables.Relation(By.RelationTable, bSwapped), [&](const FMemoryPair& Pair)
			{
				const st_id Mine = bSwapped ? Pair.second : Pair.first;
				const st_id Other = bSwapped ? Pair.first : Pair.second;
				if (!By.Only || Only.contains(Other))
				{
					Out[Mine].push_back(FVal::OfInt(Other));
				}
			});
			return Out;
		}

	} // namespace

	FMemoryGrouping::FMemoryGrouping(FMemoryTables& InTables, const std::vector<FStoreGroup>& InBy, const std::vector<FStoreAggregate>& InAggregates)
		: Tables(InTables), By(InBy), Aggregates(InAggregates)
	{
		for (const FStoreGroup& One : By)
		{
			Links.push_back(LinksOf(Tables, One));
		}
	}

	void FMemoryGrouping::Add(st_id Id, const FMemoryRow& Row)
	{
		for (const std::vector<FVal>& Key : GroupsOf(Id, Row))
		{
			FGroupTotals& Totals = Groups[Key];
			Totals.Each.resize(Aggregates.size());
			++Totals.Records;
			auto Total = Totals.Each.begin();
			for (const FStoreAggregate& Asked : Aggregates)
			{
				(Total++)->Add(Tables.CellAt(Id, Row, Asked.Through, Asked.Column), Asked.TotalKind == EAggregate::Different);
			}
		}
	}

	// The groups a record is in, each as its value of every thing grouped by: several where that is a list of links.
	std::vector<std::vector<FVal>> FMemoryGrouping::GroupsOf(st_id Id, const FMemoryRow& Row)
	{
		std::vector<std::vector<FVal>> Out(1);
		auto LinksOfOne = Links.begin();
		for (const FStoreGroup& One : By)
		{
			const FLinks& Linked = *LinksOfOne++;
			std::vector<FVal> Values(1); // no link: the group for none
			if (One.RelationTable.Table.empty())
			{
				const bool bNone = !One.NoneWhere.empty() && Tables.MeetsConditions(Id, Row, One.NoneWhere);
				FVal& Value = Values.front();
				Value = bNone ? FVal{} : StartOfPeriod(Tables.CellAt(Id, Row, One.Through, One.Column), One.Granularity, One.Zone);
				if (One.Ftype == ST_F_BOOL && Value.IsNull())
				{
					Value = FVal::From(FValue(false).Raw); // never set is not true: one group, as a search has it
				}
			}
			else if (const auto Found = Linked.find(Tables.CellAt(Id, Row, One.Through, "id").IntValue); Found != Linked.end())
			{
				Values = Found->second;
			}
			std::vector<std::vector<FVal>> Longer;
			for (const std::vector<FVal>& Start : Out)
			{
				for (const FVal& Value : Values)
				{
					Longer.push_back(Start);
					Longer.back().push_back(Value);
				}
			}
			Out = std::move(Longer);
		}
		return Out;
	}

	std::vector<std::vector<FVal>> FMemoryGrouping::Lines(const FStorePage& Page)
	{
		if (By.empty() && Groups.empty())
		{ // totals over nothing are still one row, as in SQL
			Groups[{}].Each.resize(Aggregates.size());
		}
		std::vector<std::vector<FVal>> Out;
		for (const auto& [Key, Totals] : Groups)
		{
			std::vector<FVal> Line = Key;
			auto Total = Totals.Each.begin();
			for (const FStoreAggregate& Asked : Aggregates)
			{
				const FRunningTotal& One = *Total++;
				Line.push_back(Asked.TotalKind == EAggregate::Records ? FVal::OfInt(Totals.Records) : One.Result(Asked));
			}
			Out.push_back(std::move(Line));
		}
		SortAndCut(Out, Page);
		return Out;
	}

} // namespace Strata::Core
