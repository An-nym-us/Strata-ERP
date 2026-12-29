// The type of each column of a table, as PostgreSQL writes it; asked once for each table.
#pragma once

#include "storage/PostgresConnection.h"

#include <string>
#include <unordered_map>

namespace Strata::Core
{

	class FColumnTypes
	{
	public:
		using FTypes = std::unordered_map<std::string, std::string>; // by the column's name

		explicit FColumnTypes(FPostgresConnection& InConnection)
			: Connection(InConnection)
		{
		}
		FColumnTypes(const FColumnTypes&) = delete;
		FColumnTypes& operator=(const FColumnTypes&) = delete;
		FColumnTypes(FColumnTypes&&) = delete;
		FColumnTypes& operator=(FColumnTypes&&) = delete;
		~FColumnTypes() = default;

		// Of all columns; none when there is no such table.
		const FTypes& TypesOf(const std::string& Table);
		// Of one, which has to be there.
		const std::string& TypeOf(const std::string& Table, const std::string& Column);
		// The same, as a cast in a statement: "::numeric(16,2)".
		FSql CastTo(const std::string& Table, const std::string& Column)
		{
			return "::" + FSql::TypeName(TypeOf(Table, Column));
		}
		// The table's columns may change, or it may go and come back with others.
		void Forget(const std::string& Table) noexcept
		{
			Known.erase(Table);
		}

	private:
		FPostgresConnection& Connection; // asked without sending the rows held back first: the answer does not depend on them
		std::unordered_map<std::string, FTypes> Known{};
	};

} // namespace Strata::Core
