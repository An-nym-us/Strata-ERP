// The tables of the database and what belongs to them: columns, links between tables, indexes, relation tables and the
// triggers that note changes. Only what is missing is made, so a table that is already right is not locked.
#pragma once

#include "storage/PostgresColumnTypes.h"
#include "storage/PostgresStatements.h"
#include "storage/RenamedColumns.h"

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace Strata::Core
{

	class FPostgresSchema
	{
	public:
		FPostgresSchema(FPostgresConnection& InConnection, FStatements& InStatements, FColumnTypes& InTypes) noexcept
			: Connection(InConnection), Statements(InStatements), Types(InTypes)
		{
		}
		FPostgresSchema(const FPostgresSchema&) = delete;
		FPostgresSchema& operator=(const FPostgresSchema&) = delete;
		FPostgresSchema(FPostgresSchema&&) = delete;
		FPostgresSchema& operator=(FPostgresSchema&&) = delete;
		~FPostgresSchema() = default;

		// Each as IStore has it.
		std::vector<FMovedColumn> EnsureTable(const std::string& Table, const std::vector<FColumnSpec>& ColumnList);
		std::vector<FMovedColumn> MovesWaiting(const std::string& Table, const std::vector<FColumnSpec>& ColumnList);
		void ForgetKinds(const std::string& Table);
		void DeleteStored(const FStoredParts& Parts);
		void NoteMovesDone(const std::vector<FMovedColumn>& Moved);
		std::vector<std::string> NamesOfColumn(const std::string& Table, const std::string& Column);
		std::map<std::string, std::map<std::string, EColumnSort>> ColumnSorts();
		void ChangeColumn(const FColumnChange& Change, const std::function<void()>& Check);
		void EnsureReference(const std::string& Table, const std::string& Column, const std::string& Target, uint32_t Ondelete);
		void DropReference(const std::string& Table, const std::string& Column);
		void EnsureIndex(const std::string& Table, const std::string& Column, bool bAnyPart);
		void EnsureRelation(const FRelSpec& RelationTable);
		void EnsureWatched(const std::vector<FWatchedTable>& Tables);

	private:
		std::set<std::string> ColumnNames(const std::string& Table);
		// Of a table's renamed columns (RenamedColumns.h): kept are only those that changed.
		FColumnNotes ReadNotes(const std::string& Table);
		void KeepNotes(const std::string& Table, const FColumnNotes& Before, const FColumnNotes& Now);
		FRenamePlan PlanFor(const std::string& Table, const std::vector<FColumnSpec>& ColumnList, const std::set<std::string>& Have, const FColumnNotes& Before);
		bool HoldsMore(const std::string& Table, const std::string& Column, const std::string& Than);
		void RequireSameType(const std::string& Table, const std::string& From, const std::string& To);
		void CopyRenamed(const std::vector<FMovedColumn>& Moved);
		void CarryOver(const FMovedColumn& One);
		void CarryAgain(const FMovedColumn& One);
		void StopCarrying(const std::string& Table, const std::string& From);
		// The names a question about one column of a table finds: "$1" is the table, "$2" the column.
		std::vector<std::string> NamesOn(const FColumnChange& Change, FSqlView Question);
		void DropWhatStandsOn(const FColumnChange& Change);
		std::string AnyPartSchema();
		bool IsWatched(const std::string& Table, const std::set<std::string>& Columns);
		std::vector<std::string> CountersNamed(const std::vector<std::string>& Starts);
		void DropCounters(const std::vector<std::string>& Starts);
		void MoveCounters(const std::string& From, const std::string& To);

		FPostgresConnection& Connection;
		FStatements& Statements;
		FColumnTypes& Types;
	};

} // namespace Strata::Core
