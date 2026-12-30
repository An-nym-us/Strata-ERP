// The names of PostgreSQL's indexes and rules (PostgresNames.h): Odoo's own, or a tagged one where another
// table already holds that.

#include "storage/DatabaseNames.h"
#include "basics/Values.h"
#include "storage/PostgresConnection.h"
#include "storage/PostgresNames.h"
#include "storage/PostgresQuery.h"
#include "storage/PostgresStatements.h"

#include <libpq-fe.h>
#include <string>

namespace Strata::Core
{

	namespace
	{

		// Whether `Table` has an index over `Column` alone under `Name`.
		bool IndexOnTable(const FPostgresConnection& Connection, FStatements& Statements, const std::string& Table, const std::string& Column, const std::string& Name)
		{
			FParams Params;
			Params.Add(FVal::OfStr(std::string(Connection.QuotedName(Table).Text())));
			Params.Add(FVal::OfStr(Name));
			Params.Add(FVal::OfStr(Column));
			const FQueryResult Result = Statements.RunPrepared(
				"SELECT 1 FROM pg_index i JOIN pg_class c ON c.oid = i.indexrelid WHERE i.indrelid = to_regclass($1) AND c.relname::text = $2 AND i.indnkeyatts = 1 "
				"AND (SELECT a.attname::text FROM pg_attribute a WHERE a.attrelid = i.indrelid AND a.attnum = i.indkey[0]) = $3",
				Params, "looking for an index");
			return PQntuples(Result.get()) > 0;
		}

		// Whether `Table` has a unique or check rule under `Name`, or an index this framework made for a rule (Index(...),
		// its comment says so; an index of a column, or one made by hand, is not taken for it and left alone).
		bool RuleOnTable(const FPostgresConnection& Connection, FStatements& Statements, const std::string& Table, const std::string& Name)
		{
			FParams Params;
			Params.Add(FVal::OfStr(std::string(Connection.QuotedName(Table).Text())));
			Params.Add(FVal::OfStr(Name));
			const FSql Query("SELECT 1 FROM pg_constraint WHERE conrelid = to_regclass($1) AND conname::text = $2 AND contype IN ('u', 'c') "
			                 "UNION ALL "
			                 "SELECT 1 FROM pg_index i JOIN pg_class c ON c.oid = i.indexrelid WHERE i.indrelid = to_regclass($1) AND c.relname::text = $2 "
			                 "AND obj_description(c.oid, 'pg_class') LIKE 'strata: %' AND NOT EXISTS (SELECT 1 FROM pg_constraint k WHERE k.conindid = i.indexrelid)");
			return PQntuples(Statements.RunPrepared(Query, Params, "looking for a rule").get()) > 0;
		}

		// Whether anything in the current schema, a relation or a constraint, already keeps `Name`. Asked as the type of such names,
		// and in the order those are kept in, so that PostgreSQL finds it by its index: read as text it would go through every
		// table of every schema of the database.
		bool NameInUse(FStatements& Statements, const std::string& Name)
		{
			FParams Params;
			Params.Add(FVal::OfStr(Name));
			const FSql Query("SELECT 1 FROM pg_class c JOIN pg_namespace n ON n.oid = c.relnamespace WHERE c.relname = $1::text::name COLLATE \"C\" AND n.nspname = current_schema() "
			                 "UNION ALL "
			                 "SELECT 1 FROM pg_constraint c JOIN pg_namespace n ON n.oid = c.connamespace "
			                 "WHERE c.conname = $1::text::name COLLATE \"C\" AND n.nspname = current_schema() LIMIT 1");
			return PQntuples(Statements.RunPrepared(Query, Params, "looking for a name").get()) > 0;
		}

		// The first name from `Base` on that is either `Table`'s own already or free in the schema.
		template <class FIsOwn>
		std::string FreeName(FStatements& Statements, const std::string& Base, const std::string& Key, FIsOwn IsOwn)
		{
			// Odoo's name, or a tagged one this table already holds, stays even after the clash that made it is gone: all those
			// it may hold are asked first, so a name freed since is never taken for a second index or rule beside its own.
			// Names past these four would need three tags in a row to meet another table's (8 hex digits each)
			// speed: a question each; at a start almost every name is its own at the first
			constexpr int Kept = 4;
			std::string Name;
			for (int Try = 0; Try < Kept; ++Try)
			{
				Name = ClashingName(Base, Key, Try);
				if (IsOwn(Name))
				{
					return Name;
				}
			}
			for (int Try = 0;; ++Try)
			{
				Name = ClashingName(Base, Key, Try);
				if (!NameInUse(Statements, Name))
				{
					return Name;
				}
			}
		}

	} // namespace

	std::string PostgresIndexName(FPostgresConnection& Connection, FStatements& Statements, const std::string& Table, const std::string& Column, bool bAnyPart)
	{
		const std::string Base = OdooIndexName(Table, Column, bAnyPart);
		return FreeName(Statements, Base, IndexClashKey(Table, Column), [&](const std::string& Name)
		{ return IndexOnTable(Connection, Statements, Table, Column, Name); });
	}

	std::string PostgresRuleName(FPostgresConnection& Connection, FStatements& Statements, const std::string& Table, const std::string& Base)
	{
		return FreeName(Statements, Base, RuleClashKey(Table, Base), [&](const std::string& Name)
		{ return RuleOnTable(Connection, Statements, Table, Name); });
	}

} // namespace Strata::Core
