// New rows and links held back on this side, to go out many to a statement. Whoever runs a statement that could see them
// sends them first (FStatements in PostgresStatements.h).
#pragma once

#include "storage/PostgresColumnTypes.h"
#include "storage/PostgresConnection.h"
#include "storage/Store.h"

#include <optional>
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
		[[nodiscard]] bool Has(const std::string& Table, st_id Id) const;
		// What a row that waits holds in these columns; none when it does not carry all of them.
		[[nodiscard]] std::optional<std::vector<FVal>> ValuesOf(const std::string& Table, st_id Id, const std::vector<std::string>& Columns) const;
		// Whether a search in the table, by conditions that look at nothing but its own rows, might find one that waits. When it
		// could not, what waits changes nothing for the search.
		[[nodiscard]] bool MayMeet(const std::string& Table, const std::vector<FStoreTerm>& Terms) const;
		// Which of the asked records that wait meet the conditions, and which of the asked do not wait. None when a condition is
		// one the database has to judge: it follows a link, or compares anything but whole numbers and yes or no.
		struct FJudged
		{
			std::vector<st_id> Met{}, NotHeld{};
		};
		[[nodiscard]] std::optional<FJudged> Judge(const std::string& Table, const std::vector<FStoreTerm>& Terms, const std::vector<st_id>& Asked) const;
		// IStore::IsLinkedByNobody: any statement that could have named one of them sent it first.
		[[nodiscard]] bool IsLinkedByNobody(const std::string& Table, const std::string& Column, const std::string& Linked, const std::vector<st_id>& Ids) const;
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
		// Whether the row meets the condition, as the database would say; none when that is not known here.
		static std::optional<bool> Meets(const FRowGroup& Group, const std::vector<FVal>& Row, const FStoreTerm& Term);
		// Whether the row certainly fails one of the conditions, all of which are to hold.
		static bool IsRuledOut(const FRowGroup& Group, const std::vector<FVal>& Row, const std::vector<FStoreTerm>& Terms);
		void SendAll();
		[[nodiscard]] FSql NamesOf(const FRowGroup& Group) const;
		void InsertRows(const FRowGroup& Group);
		bool CopyRows(const FRowGroup& Group);
		void InsertLinks(const FLinkGroup& Group);

		static constexpr size_t MostCompared = 2000;             // rows a search is compared with: with more of them they are sent
		static constexpr size_t MostLookedThrough = 64;          // rows that may link to others: with more of them storage is asked, which sends them
		static constexpr size_t MostHeld = 20000, CopyFrom = 50; // rows: sent at the latest with so many; from so many by COPY

		FPostgresConnection& Connection;
		FColumnTypes& Types;
		std::vector<FRowGroup> Groups{};
		std::unordered_map<std::string, std::unordered_map<st_id, FPlace>> Places{}; // by table and id
		std::vector<FLinkGroup> LinkGroups{};                                        // sent after the rows: they are what is linked
		int BatchDepth = 0;
	};

} // namespace Strata::Core
