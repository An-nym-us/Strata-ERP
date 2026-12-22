// Makes and changes the tables of the database (PostgresSchema.h).

#include "storage/PostgresSchema.h"
#include "storage/PostgresNames.h"

#include <algorithm>

namespace Strata::Core
{

	// The names of a table's columns; none when there is no such table.
	std::set<std::string> FPostgresSchema::ColumnNames(const std::string& Table)
	{
		FParams Params;
		Params.Add(FVal::OfStr(std::string(Connection.QuotedName(Table).Text())));
		FQueryResult Result = Statements.RunPrepared("SELECT attname FROM pg_attribute WHERE attrelid = to_regclass($1) AND attnum > 0 AND NOT attisdropped", Params, "checking a table");
		std::set<std::string> Have;
		for (int Row = 0, RowCount = PQntuples(Result.get()); Row < RowCount; ++Row)
		{
			Have.insert(PQgetvalue(Result.get(), Row, 0));
		}
		return Have;
	}

	std::vector<FMovedColumn> FPostgresSchema::EnsureTable(const std::string& Table, const std::vector<FColumnSpec>& ColumnList)
	{
		Types.Forget(Table); // its columns may change here
		const std::set<std::string> Have = ColumnNames(Table);
		std::vector<const FColumnSpec*> Missing;
		std::vector<FMovedColumn> Moved;
		for (const FColumnSpec& Column : ColumnList)
		{
			if (!Have.count(Column.Name))
			{
				Missing.push_back(&Column);
			}
			const auto Former = std::find_if(Column.Formerly.begin(), Column.Formerly.end(), [&](const std::string& Name)
			{ return Have.count(Name) != 0; });
			if (Former != Column.Formerly.end())
			{
				Moved.push_back({Table, *Former, Column.Name, Have.count(Column.Name) && IsMoveDone(Table, *Former, Column.Name)});
			}
		}
		if (!Have.empty() && Missing.empty() && Moved.empty()) // untested (never so; without "!Have.empty()"): what is there already is only left alone sooner, and no table is without columns
		{
			return Moved;
		}
		Statements.InTransaction([&]
		{
			if (Have.empty())
			{
				Statements.RunStatement("CREATE TABLE IF NOT EXISTS " + Connection.QuotedName(Table) + " (id bigserial PRIMARY KEY)", "creating a table");
			}
			for (const FColumnSpec* Column : Missing)
			{
				Statements.RunStatement("ALTER TABLE " + Connection.QuotedName(Table) + " ADD COLUMN IF NOT EXISTS " + Connection.QuotedName(Column->Name) + " " + Wire::SqlType(Column->Type, Column->Digits), "adding a column");
			}
			CopyRenamed(Moved);
		});
		return Moved;
	}

	// Copies the values of renamed columns to the ones that take their place.
	void FPostgresSchema::CopyRenamed(const std::vector<FMovedColumn>& Moved)
	{
		for (const FMovedColumn& One : Moved)
		{
			if (One.bOnlyOldLeft)
			{
				continue; // the new column is in use: what it holds is newer than the old one's
			}
			const FColumnTypes::FTypes& Kinds = Types.TypesOf(One.Table);
			if (Kinds.at(One.From) != Kinds.at(One.To))
			{
				throw FError("column '" + One.From + "' of '" + One.Table + "' was " + Kinds.at(One.From) + " and '" + One.To + "', which takes its place, is " + Kinds.at(One.To) +
				             ": a renamed field keeps its type. Give it a new name without RenamedFrom, and move the values in a step of the upgrade (Migrate)");
			}
			Statements.RunStatement("UPDATE " + Connection.QuotedName(One.Table) + " SET " + Connection.QuotedName(One.To) + " = " + Connection.QuotedName(One.From), "moving a renamed column");
		}
	}

	// Noted in the transaction that makes the change of apps lasting: with it, the new columns are the ones in use.
	void FPostgresSchema::NoteMovesDone(const std::vector<FMovedColumn>& Moved)
	{
		for (const FMovedColumn& One : Moved)
		{
			FParams Params;
			Params.Add(FVal::OfStr(One.Table));
			Params.Add(FVal::OfStr(One.From));
			Params.Add(FVal::OfStr(One.To));
			Statements.RunPrepared("INSERT INTO strata_moved_column VALUES ($1, $2, $3) ON CONFLICT DO NOTHING", Params, "noting the renamed columns");
		}
	}

	// Whether a change of apps that copied `From` to `To` was made lasting: `To` is then the one in use.
	bool FPostgresSchema::IsMoveDone(const std::string& Table, const std::string& From, const std::string& To)
	{
		FParams Params;
		Params.Add(FVal::OfStr(Table));
		Params.Add(FVal::OfStr(From));
		Params.Add(FVal::OfStr(To));
		return PQntuples(Statements.RunPrepared("SELECT 1 FROM strata_moved_column WHERE table_name = $1 AND from_column = $2 AND to_column = $3", Params, "reading the renamed columns").get()) > 0;
	}

	void FPostgresSchema::DeleteStored(const FStoredParts& Parts)
	{
		Statements.RunStatement("SET LOCAL lock_timeout = '10s'", "deleting an app's data"); // untested: rather than wait for ever for a table somebody works on
		FSql Tables;
		for (const std::string& Table : Parts.Tables)
		{
			Tables += (Tables.IsEmpty() ? FSql() : FSql(", ")) + Connection.QuotedName(Table);
			Types.Forget(Table); // one that comes back under this name may have columns of other kinds
		}
		if (!Tables.IsEmpty())
		{
			Statements.RunStatement("DROP TABLE IF EXISTS " + Tables, "deleting an app's tables"); // all at once, since they may refer to each other; refused while a table that stays refers to one
		}
		for (const auto& [Table, Column] : Parts.Columns)
		{
			FParams Params;
			Params.Add(FVal::OfStr(Table));
			Params.Add(FVal::OfStr(Column));
			Statements.RunPrepared("DELETE FROM strata_moved_column WHERE table_name = $1 AND (from_column = $2 OR to_column = $2)", Params, "deleting a column an app added");
			Statements.RunStatement("ALTER TABLE " + Connection.QuotedName(Table) + " DROP COLUMN IF EXISTS " + Connection.QuotedName(Column), "deleting a column an app added");
			Types.Forget(Table); // as above, for the column
		}
		DropCounters(Parts.Counters);
	}

	// The counters of columns that go, with the transaction: whoever takes from one meanwhile waits, and makes it again.
	void FPostgresSchema::DropCounters(const std::vector<std::string>& Starts)
	{
		FParams Params;
		Params.AddList(Starts.size(), [&](size_t Index)
		{ return FVal::OfStr(Starts[Index]); });
		const FQueryResult Found = Statements.RunPrepared("SELECT c.relname::text FROM pg_class c JOIN pg_namespace n ON n.oid = c.relnamespace JOIN unnest($1::text[]) s ON left(c.relname::text, char_length(s)) = s "
		                                                  "WHERE c.relkind = 'S' AND n.nspname = current_schema()",
		                                                  Params, "looking for the counters of what goes");
		for (int Row = 0; Row < PQntuples(Found.get()); ++Row)
		{
			Statements.RunStatement("DROP SEQUENCE IF EXISTS " + Connection.QuotedName(PQgetvalue(Found.get(), Row, 0)), "deleting a counter of what goes");
		}
	}

	// A foreign key matching the field's delete rule. It is added without checking
	// rows that are already there, so old data never blocks an install.
	void FPostgresSchema::EnsureReference(const std::string& Table, const std::string& Column, const std::string& Target, uint32_t Ondelete)
	{
		const std::string Name = ReferenceName(Table, Column);
		const char Want = Ondelete == ST_OD_CASCADE ? 'c' : (Ondelete == ST_OD_RESTRICT ? 'r' : 'n');
		FParams Params;
		Params.Add(FVal::OfStr(Name));
		Params.Add(FVal::OfStr(std::string(Connection.QuotedName(Table).Text())));
		FQueryResult Have = Statements.RunPrepared("SELECT confdeltype FROM pg_constraint WHERE conname = $1 AND conrelid = to_regclass($2)", Params, "checking a link between tables");
		if (PQntuples(Have.get()) == 1 && PQgetvalue(Have.get(), 0, 0)[0] == Want)
		{
			return;
		}
		const FSql Action = Want == 'c' ? FSql("CASCADE") : (Want == 'r' ? FSql("RESTRICT") : FSql("SET NULL"));
		Statements.InTransaction([&]
		{
			Statements.RunStatement("ALTER TABLE " + Connection.QuotedName(Table) + " DROP CONSTRAINT IF EXISTS " + Connection.QuotedName(Name), "linking two tables");
			Statements.RunStatement("ALTER TABLE " + Connection.QuotedName(Table) + " ADD CONSTRAINT " + Connection.QuotedName(Name) + " FOREIGN KEY (" + Connection.QuotedName(Column) + ") REFERENCES " +
			                            Connection.QuotedName(Target) + " (id) ON DELETE " + Action + " NOT VALID",
			                        "linking two tables");
		});
	}

	void FPostgresSchema::DropReference(const std::string& Table, const std::string& Column)
	{
		const std::string Name = ReferenceName(Table, Column);
		FParams Params;
		Params.Add(FVal::OfStr(Name));
		Params.Add(FVal::OfStr(std::string(Connection.QuotedName(Table).Text())));
		if (PQntuples(Statements.RunPrepared("SELECT 1 FROM pg_constraint WHERE conname = $1 AND conrelid = to_regclass($2)", Params, "checking a link between tables").get()))
		{
			Statements.InTransaction([&]
			{ Statements.RunStatement("ALTER TABLE " + Connection.QuotedName(Table) + " DROP CONSTRAINT " + Connection.QuotedName(Name), "letting go of a link between tables"); });
		}
	}

	// Where the part of PostgreSQL that indexes any part of a text is (pg_trgm: it comes with the server and is
	// switched on per database), as "schema". Empty when the server has not got it: searches then go through the table.
	std::string FPostgresSchema::AnyPartSchema()
	{
		const FSql Where = "SELECT n.nspname FROM pg_extension e JOIN pg_namespace n ON n.oid = e.extnamespace WHERE e.extname = 'pg_trgm'";
		FQueryResult Found = Statements.RunPrepared(Where, FParams{}, "looking for the text index");
		if (!PQntuples(Found.get())) // untested (never so): it is switched on once per database, by whichever test comes first
		{
			Connection.TryStatement("CREATE EXTENSION IF NOT EXISTS pg_trgm SCHEMA public"); // untested: refused where it is not there, not allowed or just being made by another server
			Found = Statements.RunPrepared(Where, FParams{}, "looking for the text index");
		}
		return PQntuples(Found.get()) ? PQgetvalue(Found.get(), 0, 0) : "";
	}

	void FPostgresSchema::EnsureIndex(const std::string& Table, const std::string& Column, bool bAnyPart)
	{
		const std::string Name = PostgresIndexName(Connection, Statements, Table, Column, bAnyPart);
		FParams Params;
		Params.Add(FVal::OfStr(std::string(Connection.QuotedName(Name).Text())));
		// untested (always so): making one that is there changes nothing, it only waits for whoever writes to the table
		if (PQgetisnull(Statements.RunPrepared("SELECT to_regclass($1::text)", Params, "looking for an index").get(), 0, 0))
		{ // asked first: making one waits for whoever writes to the table, also when it is there already
			const std::string Kept = bAnyPart ? AnyPartSchema() : "";
			if (bAnyPart && Kept.empty())
			{
				return; // untested: only the server it runs on decides it, and only the speed differs
			}
			Statements.InTransaction([&]
			{
				Statements.RunStatement("CREATE INDEX IF NOT EXISTS " + Connection.QuotedName(Name) + " ON " + Connection.QuotedName(Table) + (bAnyPart ? FSql(" USING gin (") : FSql(" (")) + Connection.QuotedName(Column) + (bAnyPart ? " " + Connection.QuotedName(Kept) + ".gin_trgm_ops)" : FSql(")")),
				                        "indexing a column");
			});
		}
	}

	// A relation table that is there already must have exactly the two columns
	// named, in either order (the other side ensures it too); anything else is refused.
	void FPostgresSchema::EnsureRelation(const FRelSpec& RelationTable)
	{
		const std::set<std::string> Have = ColumnNames(RelationTable.Table);
		if (!Have.empty())
		{
			if (Have != std::set<std::string>{RelationTable.HolderColumn, RelationTable.LinkedColumn})
			{
				std::string Listed;
				for (const std::string& Column : Have)
				{
					Listed += (Listed.empty() ? "" : ", ") + Column;
				}
				throw FError(RelationMismatch(RelationTable, Listed));
			}
			return;
		}
		const FSql Text = Connection.QuotedName(RelationTable.Table), FirstColumn = Connection.QuotedName(RelationTable.HolderColumn), SecondColumn = Connection.QuotedName(RelationTable.LinkedColumn);
		const std::string IndexName = PostgresIndexName(Connection, Statements, RelationTable.Table, RelationTable.LinkedColumn, false);
		Statements.InTransaction([&]
		{
			Statements.RunStatement("CREATE TABLE IF NOT EXISTS " + Text + " (" + FirstColumn + " bigint NOT NULL, " + SecondColumn + " bigint NOT NULL, PRIMARY KEY (" + FirstColumn + ", " + SecondColumn + "))",
			                        "creating a relation table");
			Statements.RunStatement("CREATE INDEX IF NOT EXISTS " + Connection.QuotedName(IndexName) + " ON " + Text + " (" + SecondColumn + ")", "indexing a relation table");
		});
	}

	// Has every change of these tables noted by a trigger, unless it is already.
	// A change is noted as the number of its transaction, as a part of it: nobody sees the one without the other.
	// Those before it go, so that there is nearly always one row to read; one that another is just letting go of
	// is left, and nobody waits. A number never comes back, so the rows are never again what they were.
	void FPostgresSchema::EnsureWatched(const std::vector<FWatchedTable>& Tables)
	{
		for (const FWatchedTable& One : Tables)
		{
			const std::set<std::string> Want(One.Columns.begin(), One.Columns.end());
			if (IsWatched(One.Table, Want))
			{
				continue;
			}
			FSql Columns;
			for (const std::string& Column : Want)
			{
				Columns += (Columns.IsEmpty() ? FSql(" OF ") : FSql(", ")) + Connection.QuotedName(Column);
			}
			Statements.InTransaction([&]
			{
				Statements.RunStatement("DROP TRIGGER IF EXISTS strata_change ON " + Connection.QuotedName(One.Table), "having changes noted");
				Statements.RunStatement("CREATE TRIGGER strata_change AFTER INSERT OR DELETE OR TRUNCATE OR UPDATE" + Columns + " ON " + Connection.QuotedName(One.Table) + " FOR EACH STATEMENT EXECUTE FUNCTION strata_note_change()", "having changes noted");
			});
		}
	}

	// Is there a trigger on the table that notes its changes, for updates of just these columns?
	bool FPostgresSchema::IsWatched(const std::string& Table, const std::set<std::string>& Columns)
	{
		FParams Params;
		Params.Add(FVal::OfStr(std::string(Connection.QuotedName(Table).Text())));
		const FQueryResult Have = Statements.RunPrepared("SELECT a.attname FROM pg_trigger t LEFT JOIN pg_attribute a ON a.attrelid = t.tgrelid AND a.attnum = ANY(t.tgattr) WHERE t.tgrelid = to_regclass($1) AND t.tgname = 'strata_change'", Params,
		                                                 "checking what is noted of a table");
		std::set<std::string> There;
		for (int Row = 0; Row < PQntuples(Have.get()); ++Row)
		{
			if (!PQgetisnull(Have.get(), Row, 0))
			{
				There.insert(PQgetvalue(Have.get(), Row, 0));
			}
		}
		return PQntuples(Have.get()) > 0 && There == Columns;
	}

} // namespace Strata::Core
