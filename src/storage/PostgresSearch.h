// Writes the statements that search, count and total a table.
#pragma once

#include "storage/PostgresConnection.h"
#include "storage/PostgresQuery.h"
#include "storage/Store.h"

#include <map>
#include <string>
#include <vector>

namespace Strata::Core
{

	// How SQL writes the four comparisons that put values in order.
	FWrittenSql ComparisonSign(uint32_t OperatorCode) noexcept;

	// One statement over a table, which is known in it as t0. Its values go to `Params`, never into the text.
	class FSearchText
	{
	public:
		FSearchText(const FPostgresConnection& InConnection, const std::string& InTable, const std::vector<FStoreTerm>& Terms, FParams& InParams);
		FSearchText(const FSearchText&) = delete;
		FSearchText& operator=(const FSearchText&) = delete;
		FSearchText(FSearchText&&) = delete;
		FSearchText& operator=(FSearchText&&) = delete;
		~FSearchText() = default;

		// The ids of the records on the page, and these columns of them.
		FSql Records(const FStorePage& Page, const std::vector<std::string>& ColumnList);
		// The order keys of the record `Page.From`, of those the search finds: no line when it finds no such record.
		FSql StartKeys(const FStorePage& Page);
		// The ids on a page that starts at a record (Page.From), whose order keys are `Start`, read from an index where there
		// is one. `bOtherSide`: the second part, past where records without a first key stand (see HasOtherSide).
		FSql RecordsFrom(const FStorePage& Page, const std::vector<FVal>& Start, bool bOtherSide);
		// Whether such a page goes on, past the records with the first key's value, to those on the other side of no
		// value: going up, those without one come last; going down, first.
		static bool HasOtherSide(const FStorePage& Page, const std::vector<FVal>& Start);
		// How many there are; not zero: at most `Most` of them are counted.
		FSql Count(uint32_t Most);
		// One line per group: its values, then its totals.
		FSql Totals(const std::vector<FStoreGroup>& By, const std::vector<FStoreAggregate>& Aggregates, const FStorePage& Page);
		// Every set of `Page.Sets` in one statement (GROUPING SETS); each line starts with its set's place.
		FSql TotalsBySets(const std::vector<FStoreGroup>& By, const std::vector<FStoreAggregate>& Aggregates, const FStorePage& Page);
		// The finest groups alone, each with the rank of each of its values among those of the others (RollUp); at most `Limit`.
		FSql FinestTotals(const std::vector<FStoreGroup>& By, const std::vector<FStoreAggregate>& Aggregates, uint32_t Limit);
		static FSql SetPlace(const std::vector<uint64_t>& Sets, uint64_t Used, size_t Count);
		static FSql SetsText(const std::vector<uint64_t>& Sets, size_t Count);

	private:
		[[nodiscard]] FSql Quoted(const std::string& Name) const
		{
			return Connection.QuotedName(Name);
		}
		// The column at the end of some links, the tables on the way being joined once each (Joined).
		FSql ColumnOf(const FStorePath& Through, const std::string& Column);
		FSql Conditions(const std::vector<FStoreTerm>& Terms, FSqlView Alias);
		FSql Combined(const FStoreTerm& Term, FSqlView Alias);
		FSql OfLinked(const FStoreLink& Link, FSqlView Alias);
		FSql Comparison(const FStoreTerm& Term, FSqlView ColumnText);
		FSql GroupColumn(const FStoreGroup& Group, size_t Place);
		// The records after the one whose keys are `Start`, in this order; `bAndItself`: that one too.
		FSql AfterStart(const std::vector<FStoreOrder>& Order, const std::vector<FVal>& Start, bool bAndItself);
		FSql OneValue(FSqlView ColumnText, uint32_t OperatorCode, const FVal& Value);

		const FPostgresConnection& Connection;
		FParams& Params;
		FSql Table;
		int Aliases = 0;                      // the linked tables named so far
		FSql Joins{};                         // the tables beside t0
		std::map<std::string, FSql> Joined{}; // the way to a linked table -> what it is known as
		FSql Where;                           // with the word itself; empty when every record is meant
	};

} // namespace Strata::Core
