// The rules and indexes of a table (PostgresRules.h): which are added and which go, and how one is written in SQL.

#include "storage/PostgresRules.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "storage/PostgresQuery.h"
#include "storage/PostgresSql.h"
#include "storage/PostgresWire.h"
#include "storage/Store.h"

#include "storage/PostgresNames.h"
#include "storage/PostgresSearch.h"

#include <algorithm>
#include <libpq-fe.h>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{

	static constexpr const char* Ours = "strata: "; // what the comment beside a rule of this framework starts with

	std::vector<FStoreConstraint> FPostgresRules::NamedAsKept(const std::string& Table, const std::vector<FStoreConstraint>& Rules)
	{
		std::vector<FStoreConstraint> Named = Rules;
		for (FStoreConstraint& Rule : Named)
		{
			Rule.Name = PostgresRuleName(Connection, Statements, Table, Rule.Name);
		}
		return Named;
	}

	std::vector<FStoreConstraint> FPostgresRules::Ensure(const std::string& Table, const std::vector<FStoreConstraint>& Rules)
	{
		std::vector<FStoreConstraint> Named = NamedAsKept(Table, Rules);
		const std::map<std::string, FHeld> Have = Existing(Table);
		std::set<std::string> Wanted;
		for (const FStoreConstraint& Rule : Named)
		{
			Wanted.insert(Rule.Name);
		}
		for (const auto& [Name, Held] : Have)
		{
			if ((!Wanted.contains(Name)) && Held.Says.starts_with(Ours))
			{
				Statements.InTransaction([&]
				{ Remove(Table, Name, Held.bIndex); });
			}
		}
		for (const FStoreConstraint& Rule : Named)
		{
			const FSql What = Definition(Rule);
			const auto Was = Have.find(Rule.Name);
			if (Was == Have.end() || Was->second.Says != Ours + std::string(What.Text()))
			{
				Add(Table, Rule, What, Was != Have.end() ? &Was->second : nullptr);
			}
		}
		return Named;
	}

	// The rules and indexes the table has, apart from those PostgreSQL makes for a rule: by name, what the comment beside
	// each says.
	std::map<std::string, FPostgresRules::FHeld> FPostgresRules::Existing(const std::string& Table)
	{
		FParams Params;
		Params.Add(FVal::OfStr(std::string(Connection.QuotedName(Table).Text())));
		const FQueryResult Result = Statements.RunPrepared(
			FSql("SELECT conname, obj_description(oid, 'pg_constraint'), FALSE FROM pg_constraint WHERE conrelid = to_regclass($1) AND contype IN ('u', 'c') UNION ALL ") +
				FSql("SELECT c.relname, obj_description(c.oid, 'pg_class'), TRUE FROM pg_index i JOIN pg_class c ON c.oid = i.indexrelid ") +
				FSql("WHERE i.indrelid = to_regclass($1) AND NOT EXISTS (SELECT 1 FROM pg_constraint k WHERE k.conindid = i.indexrelid)"),
			Params, "checking the rules of a table");
		std::map<std::string, FHeld> Have;
		for (const int Row : RowNumbers(Result.get()))
		{
			Have[PQgetvalue(Result.get(), Row, 0)] = FHeld{.Says = PQgetvalue(Result.get(), Row, 1), .bIndex = std::string_view(PQgetvalue(Result.get(), Row, 2)) == "t"};
		}
		return Have;
	}

	// Inside a transaction.
	void FPostgresRules::Remove(const std::string& Table, const std::string& Name, bool bIndex)
	{
		Statements.RunStatement(bIndex ? "DROP INDEX " + Connection.QuotedName(Name) : "ALTER TABLE " + Connection.QuotedName(Table) + " DROP CONSTRAINT " + Connection.QuotedName(Name),
		                        "taking a rule away");
	}

	// `Replaced`: the one of that name there is already, which says something else.
	// speed: making an index reads the whole table and holds back its writers meanwhile; it is done on an upgrade.
	void FPostgresRules::Add(const std::string& Table, const FStoreConstraint& Rule, FSqlView Says, const FHeld* Replaced)
	{
		const std::string Doing = "adding the rule \"" + Rule.Name + "\"";
		const FSql Comment = QuotedValue(FVal::OfStr(Ours + std::string(Says.Text())));
		Statements.InTransaction([&]
		{
			if (Replaced)
			{
				Remove(Table, Rule.Name, Replaced->bIndex);
			}
			if (Rule.bIndexOnly)
			{
				const FSql Among = Conditions(Rule.Among, " AND ");
				Statements.RunStatement("CREATE INDEX " + Connection.QuotedName(Rule.Name) + " ON " + Connection.QuotedName(Table) + " " + ColumnsOf(Rule) +
				                            (Among.IsEmpty() ? FSql() : " WHERE " + Among),
				                        Doing.c_str());
				Statements.RunStatement("COMMENT ON INDEX " + Connection.QuotedName(Rule.Name) + " IS " + Comment, Doing.c_str());
				return;
			}
			Statements.RunStatement("ALTER TABLE " + Connection.QuotedName(Table) + " ADD CONSTRAINT " + Connection.QuotedName(Rule.Name) + " " + Says, Doing.c_str());
			Statements.RunStatement("COMMENT ON CONSTRAINT " + Connection.QuotedName(Rule.Name) + " ON " + Connection.QuotedName(Table) + " IS " + Comment, Doing.c_str());
		});
	}

	// What a rule says, as SQL; an index, what it is over.
	FSql FPostgresRules::Definition(const FStoreConstraint& Rule) const
	{
		if (Rule.bIndexOnly)
		{
			const FSql Among = Conditions(Rule.Among, " AND ");
			return "INDEX " + ColumnsOf(Rule) + (Among.IsEmpty() ? FSql() : " WHERE " + Among);
		}
		if (Rule.Columns.empty())
		{
			const FSql Sql = Conditions(Rule.Check, " AND ");
			return "CHECK (" + (Sql.IsEmpty() ? FSql("TRUE") : Sql) + ")";
		}
		return (Rule.bEmptyIsValue ? FSql("UNIQUE NULLS NOT DISTINCT ") : FSql("UNIQUE ")) + ColumnsOf(Rule);
	}

	// "(a, b DESC)": the rule's columns, in order. A search sorted just so reads its first page from the index alone.
	FSql FPostgresRules::ColumnsOf(const FStoreConstraint& Rule) const
	{
		FSql What;
		for (const std::string& Column : Rule.Columns)
		{
			What += (What.IsEmpty() ? FSql("(") : FSql(", ")) + Connection.QuotedName(Column) + (std::ranges::find(Rule.Falling, Column) != Rule.Falling.end() ? FSql(" DESC") : FSql());
		}
		return What + ")";
	}

	FSql FPostgresRules::Conditions(const std::vector<FStoreTerm>& Terms, FSqlView Joiner) const
	{
		FSql Sql;
		for (const FStoreTerm& Term : Terms)
		{
			if (!Sql.IsEmpty())
			{
				Sql += Joiner;
			}
			if (Term.Group == FStoreTerm::Leaf)
			{
				Sql += Comparison(Term);
				continue;
			}
			const FSql Inner = Conditions(Term.Parts, Term.Group == FStoreTerm::Any ? FSql(" OR ") : FSql(" AND "));
			const FSql Empty = Term.Group == FStoreTerm::Any ? FSql("FALSE") : FSql("TRUE");
			Sql += (Term.Group == FStoreTerm::Not ? FSql("NOT (") : FSql("(")) + (Inner.IsEmpty() ? Empty : Inner) + ")";
		}
		return Sql;
	}

	// One column beside one value, or a list of ids.
	FSql FPostgresRules::Comparison(const FStoreTerm& Term) const
	{
		const FSql ColumnText = Connection.QuotedName(Term.Column);
		if (Term.OperatorCode == ST_IN || Term.OperatorCode == ST_NOT_IN)
		{
			FSql List;
			for (const st_id Id : Term.Ids)
			{
				List += (List.IsEmpty() ? FSql() : FSql(",")) + FSql::Number(Id);
			}
			if (List.IsEmpty())
			{
				return Term.OperatorCode == ST_IN ? FSql("FALSE") : FSql("TRUE");
			}
			return ColumnText + (Term.OperatorCode == ST_IN ? FSql(" IN (") : FSql(" NOT IN (")) + List + ")";
		}
		if (Term.Value.IsNull())
		{
			if (Term.OperatorCode != ST_EQ && Term.OperatorCode != ST_NE)
			{
				throw FError("a rule can compare with no value only with = or !=");
			}
			return ColumnText + (Term.OperatorCode == ST_EQ ? FSql(" IS NULL") : FSql(" IS NOT NULL"));
		}
		const FSql ParameterText = QuotedValue(Term.Value);
		switch (Term.OperatorCode)
		{
			case ST_EQ:
				return ColumnText + " = " + ParameterText;
			case ST_NE:
				return ColumnText + " <> " + ParameterText;
			case ST_LT:
			case ST_LE:
			case ST_GT:
			case ST_GE:
				return ColumnText + ComparisonSign(Term.OperatorCode) + ParameterText;
			case ST_LIKE:
				return "strpos(" + ColumnText + ", " + ParameterText + ") > 0";
			case ST_ILIKE:
				return "strpos(lower(" + ColumnText + "), lower(" + ParameterText + ")) > 0";
			default:
				throw FError("a rule cannot use this comparison");
		}
	}

	// A value written into the text of a statement, for the one place parameters
	// cannot go: the definition of a rule.
	FSql FPostgresRules::QuotedValue(const FVal& Value) const
	{
		switch (Value.Type)
		{
			case ST_BOOL:
				return (Value.IntValue != 0) ? FSql("TRUE") : FSql("FALSE");
			case ST_INT:
			case ST_REF:
				return FSql::Number(Value.IntValue);
			case ST_FLOAT:
				return FSql::Fraction(Value.FloatValue);
			case ST_DATE: // quoted by libpq as every text, so the statement holds whatever the text: the same as before for a date
				return Connection.QuotedText(Wire::AsText(Value)) + "::date";
			case ST_DATETIME:
				return Connection.QuotedText(Wire::AsText(Value)) + "::timestamp";
			default:
				return Connection.QuotedText(Value.StringValue);
		}
	}

} // namespace Strata::Core
