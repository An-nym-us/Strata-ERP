// The tables of the database and what belongs to them: columns, links between tables, indexes, relation tables and the
// triggers that note changes. Only what is missing is made, so a table that is already right is not locked.
#pragma once

#include "storage/PostgresColumnTypes.h"
#include "storage/PostgresStatements.h"

#include <set>
#include <string>
#include <vector>

namespace Strata::Core
{

	class FPostgresSchema
	{
	public:
		FPostgresSchema(FPostgresConnection& InConnection, FStatements& InStatements, FColumnTypes& InTypes)
			: Connection(InConnection), Statements(InStatements), Types(InTypes)
		{
		}

		// Each as IStore has it.
		std::vector<FMovedColumn> EnsureTable(const std::string& Table, const std::vector<FColumnSpec>& ColumnList);
		void DeleteStored(const FStoredParts& Parts);
		void NoteMovesDone(const std::vector<FMovedColumn>& Moved);
		bool IsMoveDone(const std::string& Table, const std::string& From, const std::string& To);
		void EnsureReference(const std::string& Table, const std::string& Column, const std::string& Target, uint32_t Ondelete);
		void DropReference(const std::string& Table, const std::string& Column);
		void EnsureIndex(const std::string& Table, const std::string& Column, bool bAnyPart);
		void EnsureRelation(const FRelSpec& RelationTable);
		void EnsureWatched(const std::vector<FWatchedTable>& Tables);

	private:
		std::set<std::string> ColumnNames(const std::string& Table);
		void CopyRenamed(const std::vector<FMovedColumn>& Moved);
		std::string AnyPartSchema();
		bool IsWatched(const std::string& Table, const std::set<std::string>& Columns);
		void DropCounters(const std::vector<std::string>& Starts);

		FPostgresConnection& Connection;
		FStatements& Statements;
		FColumnTypes& Types;
	};

} // namespace Strata::Core
