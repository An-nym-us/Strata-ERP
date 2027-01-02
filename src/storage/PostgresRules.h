// The rules PostgreSQL itself keeps for a table: no two rows alike in some columns, or a condition on every row; and the
// indexes a model asked for over several columns, or over some rows.
#pragma once

#include "storage/PostgresStatements.h"

#include <map>
#include <string>
#include <vector>

namespace Strata::Core
{

	// What a rule says is kept beside it, as a comment: PostgreSQL writes rules in its own words, so what it
	// shows could not be compared. A rule of these that is missing is added, one that says something else
	// is made again, and one that is not among them goes: an app that left, or an earlier version, put it
	// there. A rule without such a comment was made by somebody else and is left alone, unless it has the
	// name of one of these.
	class FPostgresRules
	{
	public:
		FPostgresRules(FPostgresConnection& InConnection, FStatements& InStatements) noexcept
			: Connection(InConnection), Statements(InStatements)
		{
		}
		FPostgresRules(const FPostgresRules&) = delete;
		FPostgresRules& operator=(const FPostgresRules&) = delete;
		FPostgresRules(FPostgresRules&&) = delete;
		FPostgresRules& operator=(FPostgresRules&&) = delete;
		~FPostgresRules() = default;

		// Makes these the rules of the table, named as they are kept in it, and gives them back with those names.
		std::vector<FStoreConstraint> Ensure(const std::string& Table, const std::vector<FStoreConstraint>& Rules);
		// Gives them back with the names they are kept by in the table, and changes nothing.
		std::vector<FStoreConstraint> NamedAsKept(const std::string& Table, const std::vector<FStoreConstraint>& Rules);

	private:
		// A rule or an index the table has, and what the comment beside it says.
		struct FHeld
		{
			std::string Says{};
			bool bIndex = false;
		};
		std::map<std::string, FHeld> Existing(const std::string& Table);
		void Add(const std::string& Table, const FStoreConstraint& Rule, FSqlView Says, const FHeld* Replaced);
		void Remove(const std::string& Table, const std::string& Name, bool bIndex);
		[[nodiscard]] FSql Definition(const FStoreConstraint& Rule) const;
		[[nodiscard]] FSql ColumnsOf(const FStoreConstraint& Rule) const;
		[[nodiscard]] FSql Conditions(const std::vector<FStoreTerm>& Terms, FSqlView Joiner) const;
		[[nodiscard]] FSql Comparison(const FStoreTerm& Term) const;
		[[nodiscard]] FSql QuotedValue(const FVal& Value) const;

		FPostgresConnection& Connection;
		FStatements& Statements;
	};

} // namespace Strata::Core
