// The rules of the tables of a store kept in memory: refused what PostgreSQL would refuse, with its words.
#pragma once

#include "storage/MemoryTables.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace Strata::Core
{

	class FMemoryRules
	{
	public:
		// Makes these the rules of the table, under the names they are kept by: Odoo's, or the tagged one a clash
		// with another table takes. Gives them back with those names.
		std::vector<FStoreConstraint> Set(const std::string& Table, const std::vector<FStoreConstraint>& Rules);
		// Gives them back with the names they have or would take, and keeps nothing.
		[[nodiscard]] std::vector<FStoreConstraint> NamedAsKept(const std::string& Table, const std::vector<FStoreConstraint>& Rules) const;
		// Throws an FStoreRefusal if the row, which is in its table already, breaks a rule of that.
		void Require(FMemoryTables& Tables, const std::string& Table, st_id Id, const FMemoryRow& Row) const;

	private:
		std::unordered_map<std::string, std::vector<FStoreConstraint>> ByTable{};
		// For each table, the name each rule was given for the name it was asked for: a later start keeps it.
		std::unordered_map<std::string, std::unordered_map<std::string, std::string>> NamesByBase{};
	};

} // namespace Strata::Core
