// New rows and links held back on this side, to go out many to a statement. Whoever runs a statement that could see them
// sends them first (FStatements in PostgresStatements.h).
#pragma once

#include "storage/PostgresColumnTypes.h"
#include "storage/PostgresConnection.h"

#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Strata::Core
{

	class FHeldRows
	{
	public:
		FHeldRows(FPostgresConnection& InConnection, FColumnTypes& InTypes)
			: Connection(InConnection), Types(InTypes)
		{
		}
		FHeldRows(const FHeldRows&) = delete;
		FHeldRows& operator=(const FHeldRows&) = delete;
		FHeldRows(FHeldRows&&) = delete;
		FHeldRows& operator=(FHeldRows&&) = delete;
		~FHeldRows() = default;

		// Between the two, every row and link may be held back. Ending with `bKeep` off drops the ones still held.
		void BeginBatch() noexcept
		{
			++BatchDepth;
		}
		void EndBatch(bool bKeep);
		[[nodiscard]] bool IsInBatch() const noexcept
		{
			return BatchDepth > 0; // untested (never so): the rows and links then go one by one, which is only slower
		}

		[[nodiscard]] bool HasRows() const noexcept
		{
			return !Groups.empty(); // untested: rows that wait are then sent and changed in the database, which is only slower
		}
		// `Links`: the tables the row links to, rows of which go out before it.
		void AddRow(const std::string& Table, st_id Id, const FRow& Row, const std::vector<std::string>& Links);
		// Changes a row that has not been sent yet. False: there is none, or it does not carry all of the columns.
		bool ChangeRow(const std::string& Table, st_id Id, const std::vector<std::string>& Columns, const std::vector<FVal>& Values);
		void AddLinks(const FRelSpec& RelationTable, st_id FirstId, const std::vector<st_id>& SecondIds);

		void Send()
		{
			if (!Groups.empty() || !LinkGroups.empty()) // untested: with nothing held nothing is sent
			{
				SendAll();
			}
		}
		void Forget() noexcept
		{
			Groups.clear();
			Places.clear();
			LinkGroups.clear();
		}
		// The transaction is over, committed or taken back, and with it every batch: what is still held is dropped.
		void EndTransaction() noexcept
		{
			Forget();
			BatchDepth = 0;
		}

	private:
		// Rows of one table that have the same columns.
		struct FRowGroup
		{
			std::string Table{}, Shape{}; // the columns, as one text
			std::vector<std::string> Columns{};
			std::vector<std::vector<FVal>> Rows{}; // the id first
		};
		struct FLinkGroup
		{
			FRelSpec RelationTable;
			std::vector<st_id> FirstIds, SecondIds; // side by side
		};
		struct FPlace
		{
			size_t Group, Row;
		};

		size_t GroupFor(const std::string& Table, const FRow& Row, const std::vector<std::string>& Links);
		[[nodiscard]] bool IsLinkedLater(const FVal& Value, size_t Group) const;
		void SendAll();
		[[nodiscard]] FSql NamesOf(const FRowGroup& Group) const;
		void InsertRows(const FRowGroup& Group);
		bool CopyRows(const FRowGroup& Group);
		void InsertLinks(const FLinkGroup& Group);

		static constexpr size_t MostHeld = 20000, CopyFrom = 50; // rows: sent at the latest with so many; from so many by COPY

		FPostgresConnection& Connection;
		FColumnTypes& Types;
		std::vector<FRowGroup> Groups{};
		std::unordered_map<std::string, std::unordered_map<st_id, FPlace>> Places{}; // by table and id
		std::vector<FLinkGroup> LinkGroups{};                                        // sent after the rows: they are what is linked
		int BatchDepth = 0;
	};

} // namespace Strata::Core
