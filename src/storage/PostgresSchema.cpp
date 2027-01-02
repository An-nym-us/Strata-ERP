// Makes and changes the tables of the database (PostgresSchema.h).

#include "storage/PostgresSchema.h"
#include "Strata/Sdk.h"
#include "basics/OutsideText.h"
#include "basics/Values.h"
#include "storage/DatabaseNames.h"
#include "storage/PostgresNames.h"
#include "storage/PostgresQuery.h"
#include "storage/PostgresWire.h"
#include "storage/RenamedColumns.h"
#include "storage/Store.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iostream>
#include <libpq-fe.h>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{

	// The names of a table's columns; none when there is no such table.
	std::set<std::string> FPostgresSchema::ColumnNames(const std::string& Table)
	{
		FParams Params;
		Params.Add(FVal::OfStr(std::string(Connection.QuotedName(Table).Text())));
		FQueryResult const Result = Statements.RunPrepared("SELECT attname FROM pg_attribute WHERE attrelid = to_regclass($1) AND attnum > 0 AND NOT attisdropped", Params, "checking a table");
		std::set<std::string> Have;
		for (const int Row : RowNumbers(Result.get()))
		{
			Have.insert(PQgetvalue(Result.get(), Row, 0));
		}
		return Have;
	}

	FRenamePlan FPostgresSchema::PlanFor(const std::string& Table, const std::vector<FColumnSpec>& ColumnList, const std::set<std::string>& Have, const FColumnNotes& Before)
	{
		return PlanRenames(Table, ColumnList, Have, Before, [&](const std::string& Column, const std::string& Than)
		{ return HoldsMore(Table, Column, Than); });
	}

	std::vector<FMovedColumn> FPostgresSchema::MovesWaiting(const std::string& Table, const std::vector<FColumnSpec>& ColumnList)
	{
		Types.Forget(Table); // another connection may have changed it
		return PlanFor(Table, ColumnList, ColumnNames(Table), ReadNotes(Table)).Moved;
	}

	void FPostgresSchema::ForgetKinds(const std::string& Table)
	{
		Types.Forget(Table);
		Connection.ForgetPrepared();
	}

	std::vector<FMovedColumn> FPostgresSchema::EnsureTable(const std::string& Table, const std::vector<FColumnSpec>& ColumnList)
	{
		Types.Forget(Table); // its columns may change here
		const std::set<std::string> Have = ColumnNames(Table);
		if (!Have.empty() && !Have.contains("id"))
		{
			throw FError(TableOfLinks(Table));
		}
		std::vector<const FColumnSpec*> Missing;
		for (const FColumnSpec& Column : ColumnList)
		{
			if (!Have.contains(Column.Name))
			{
				Missing.push_back(&Column);
			}
		}
		const FColumnNotes Before = ReadNotes(Table);
		FRenamePlan Plan = PlanFor(Table, ColumnList, Have, Before);
		if (!Have.empty() && Missing.empty() && Plan.Moved.empty() && Plan.Notes == Before) // untested (never so; without "!Have.empty()"): what is there already is only left alone sooner, and no table is without columns
		{
			return {};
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
			Types.Forget(Table); // asked for above, before the new ones were there
			CopyRenamed(Plan.Moved);
			KeepNotes(Table, Before, Plan.Notes);
		});
		return std::move(Plan.Moved);
	}

	namespace
	{
		// The sort of the values in a column, by its type as PostgreSQL's format_type writes it without a length.
		constexpr EColumnSort SortOfType(std::string_view Type) noexcept
		{
			using FNamedSort = std::pair<std::string_view, EColumnSort>;
			constexpr auto Sorts = std::to_array<FNamedSort>({{"boolean", EColumnSort::Flag},
			                                                  {"smallint", EColumnSort::Whole},
			                                                  {"integer", EColumnSort::Whole},
			                                                  {"bigint", EColumnSort::Whole},
			                                                  {"real", EColumnSort::Decimal},
			                                                  {"double precision", EColumnSort::Decimal},
			                                                  {"numeric", EColumnSort::Decimal},
			                                                  {"text", EColumnSort::Text},
			                                                  {"character varying", EColumnSort::Text},
			                                                  {"date", EColumnSort::Day},
			                                                  {"timestamp without time zone", EColumnSort::Moment},
			                                                  {"timestamp with time zone", EColumnSort::Moment},
			                                                  {"bytea", EColumnSort::Bytes},
			                                                  {"jsonb", EColumnSort::Json}});
			const auto Found = std::ranges::find(Sorts, Type, &FNamedSort::first);
			return Found == Sorts.end() ? EColumnSort::Other : Found->second;
		}
	} // namespace

	std::map<std::string, std::map<std::string, EColumnSort>> FPostgresSchema::ColumnSorts()
	{
		const FQueryResult Result = Statements.RunPrepared("SELECT c.relname, a.attname, format_type(a.atttypid, NULL) FROM pg_attribute a JOIN pg_class c ON c.oid = a.attrelid JOIN pg_namespace n ON n.oid = c.relnamespace "
		                                                   "WHERE n.nspname = current_schema() AND c.relkind = 'r' AND a.attnum > 0 AND NOT a.attisdropped",
		                                                   FParams{}, "reading the kinds of the columns");
		std::map<std::string, std::map<std::string, EColumnSort>> Out;
		for (const int Row : RowNumbers(Result.get()))
		{
			Out[PQgetvalue(Result.get(), Row, 0)][PQgetvalue(Result.get(), Row, 1)] = SortOfType(PQgetvalue(Result.get(), Row, 2));
		}
		return Out;
	}

	// The table is taken for this transaction alone before anything is asked, so that what `Check` finds stays true.
	void FPostgresSchema::ChangeColumn(const FColumnChange& Change, const std::function<void()>& Check)
	{
		const FSql Table = Connection.QuotedName(Change.Table);
		const FSql Column = Connection.QuotedName(Change.Column);
		const FSql Type(Wire::SqlType(Change.Type, Change.Digits));
		Statements.InTransaction([&]
		{
			Statements.RunStatement("LOCK TABLE " + Table + " IN ACCESS EXCLUSIVE MODE", "changing the type of a column");
			Check();
			DropWhatStandsOn(Change);
			Statements.RunStatement("ALTER TABLE " + Table + " ALTER COLUMN " + Column + " TYPE " + Type + " USING " + (Change.bEmptied ? FSql("NULL") : Column) + "::" + Type, "changing the type of a column");
		});
		ForgetKinds(Change.Table);
	}

	std::vector<std::string> FPostgresSchema::NamesOn(const FColumnChange& Change, FSqlView Question)
	{
		FParams Params;
		Params.Add(FVal::OfStr(std::string(Connection.QuotedName(Change.Table).Text())));
		Params.Add(FVal::OfStr(Change.Column));
		const FQueryResult Result = Statements.RunPrepared(Question, Params, "looking for what stands on a column");
		std::vector<std::string> Names;
		for (const int Row : RowNumbers(Result.get()))
		{
			Names.emplace_back(PQgetvalue(Result.get(), Row, 0));
		}
		return Names;
	}

	// A rule, an index or a trigger is written for the type the column has: PostgreSQL refuses the change with some of them,
	// and carries others over that then compare in another way.
	void FPostgresSchema::DropWhatStandsOn(const FColumnChange& Change)
	{
		const FSql Table = Connection.QuotedName(Change.Table);
		for (const std::string& Name : NamesOn(Change, "SELECT k.conname FROM pg_constraint k JOIN pg_attribute a ON a.attrelid = k.conrelid AND a.attnum = ANY (k.conkey) "
		                                               "WHERE k.conrelid = to_regclass($1) AND a.attname = $2::text"))
		{
			Statements.RunStatement("ALTER TABLE " + Table + " DROP CONSTRAINT " + Connection.QuotedName(Name), "changing the type of a column");
		}
		for (const std::string& Name : NamesOn(Change, "SELECT t.tgname FROM pg_trigger t JOIN pg_attribute a ON a.attrelid = t.tgrelid AND a.attnum = ANY (t.tgattr::smallint[]) "
		                                               "WHERE t.tgrelid = to_regclass($1) AND a.attname = $2::text AND NOT t.tgisinternal"))
		{
			Statements.RunStatement("DROP TRIGGER " + Connection.QuotedName(Name) + " ON " + Table, "changing the type of a column");
		}
		for (const std::string& Name : NamesOn(Change, "SELECT DISTINCT c.relname FROM pg_depend d JOIN pg_class c ON c.oid = d.objid AND c.relkind = 'i' JOIN pg_attribute a ON a.attrelid = d.refobjid AND a.attnum = d.refobjsubid "
		                                               "WHERE d.classid = 'pg_class'::regclass AND d.refclassid = 'pg_class'::regclass AND d.refobjid = to_regclass($1) AND a.attname = $2::text"))
		{
			Statements.RunStatement("DROP INDEX " + Connection.QuotedName(Name), "changing the type of a column");
		}
	}

	FColumnNotes FPostgresSchema::ReadNotes(const std::string& Table)
	{
		FParams Params;
		Params.Add(FVal::OfStr(Table));
		const FQueryResult Result = Statements.RunPrepared("SELECT from_column, to_column FROM strata_moved_column WHERE table_name = $1", Params, "reading the renamed columns");
		FColumnNotes Notes;
		for (const int Row : RowNumbers(Result.get()))
		{
			Notes[PQgetvalue(Result.get(), Row, 0)] = PQgetvalue(Result.get(), Row, 1);
		}
		return Notes;
	}

	void FPostgresSchema::KeepNotes(const std::string& Table, const FColumnNotes& Before, const FColumnNotes& Now)
	{
		if (Now == Before)
		{
			return;
		}
		FParams Params;
		Params.Add(FVal::OfStr(Table));
		Statements.RunPrepared("DELETE FROM strata_moved_column WHERE table_name = $1", Params, "noting the renamed columns");
		for (const auto& [Name, Holder] : Now)
		{
			FParams Note = Params;
			Note.Add(FVal::OfStr(Name));
			Note.Add(FVal::OfStr(Holder));
			Statements.RunPrepared("INSERT INTO strata_moved_column VALUES ($1, $2, $3)", Note, "noting the renamed columns");
		}
	}

	bool FPostgresSchema::HoldsMore(const std::string& Table, const std::string& Column, const std::string& Than)
	{
		RequireSameType(Table, Than, Column);
		const FSql Holds = Connection.QuotedName(Column);
		const FSql Other = Connection.QuotedName(Than);
		return PQntuples(Statements.RunPrepared("SELECT 1 FROM " + Connection.QuotedName(Table) + " WHERE " + Holds + " IS NOT NULL AND " + Holds + " IS DISTINCT FROM " + Other + " LIMIT 1", FParams{},
		                                        "comparing a renamed column")
		                     .get()) > 0;
	}

	void FPostgresSchema::RequireSameType(const std::string& Table, const std::string& From, const std::string& To)
	{
		const std::string Was = Types.TypeOf(Table, From);
		const std::string Now = Types.TypeOf(Table, To);
		if (Was != Now)
		{
			throw FError("column '" + From + "' of '" + Table + "' was " + Was + " and '" + To + "', which takes its place, is " + Now +
			             ": a renamed field keeps its type. Give it a new name without RenamedFrom, and move the values in a step of the upgrade (Migrate)");
		}
	}

	// Copies the values of renamed columns to the ones that take their place.
	void FPostgresSchema::CopyRenamed(const std::vector<FMovedColumn>& Moved)
	{
		for (const FMovedColumn& One : Moved)
		{
			if (One.bOnlyOldLeft)
			{
				CarryAgain(One); // and no copy: the new column is in use, what it holds is newer than the old one's
				continue;
			}
			RequireSameType(One.Table, One.From, One.To);
			CarryOver(One);
			Statements.RunStatement("UPDATE " + Connection.QuotedName(One.Table) + " SET " + Connection.QuotedName(One.To) + " = " + Connection.QuotedName(One.From), "moving a renamed column");
		}
	}

	// From here until one of the two columns is dropped (DeleteStored), what another server writes to `From` goes to `To` as
	// well (problem 524). Making the trigger waits for the writes under way and keeps new ones waiting, so none falls between
	// it and the copy.
	void FPostgresSchema::CarryOver(const FMovedColumn& One)
	{
		StopCarrying(One.Table, One.From);
		const FSql From = Connection.QuotedName(One.From);
		Statements.RunStatement("CREATE TRIGGER " + Connection.QuotedName(CarryName(One.From)) + " BEFORE INSERT OR UPDATE OF " + From + " ON " + Connection.QuotedName(One.Table) +
		                            " FOR EACH ROW EXECUTE FUNCTION strata_carry_over(" + From + ", " + Connection.QuotedName(One.To) + ")",
		                        "moving a renamed column");
	}

	// A database brought back from a backup has the old column still, and none of its triggers. A server of the build before
	// may work with it as well.
	void FPostgresSchema::CarryAgain(const FMovedColumn& One)
	{
		const std::vector<std::string> There = NamesOn({.Table = One.Table, .Column = CarryName(One.From)}, "SELECT t.tgname FROM pg_trigger t WHERE t.tgrelid = to_regclass($1) AND t.tgname = $2::text");
		if (There.empty() && Types.TypeOf(One.Table, One.From) == Types.TypeOf(One.Table, One.To))
		{
			CarryOver(One);
		}
	}

	void FPostgresSchema::StopCarrying(const std::string& Table, const std::string& From)
	{
		Statements.RunStatement("DROP TRIGGER IF EXISTS " + Connection.QuotedName(CarryName(From)) + " ON " + Connection.QuotedName(Table), "moving a renamed column");
	}

	// Noted in the transaction that makes the change of apps lasting: with it, the new columns are the ones in use.
	void FPostgresSchema::NoteMovesDone(const std::vector<FMovedColumn>& Moved)
	{
		for (const FMovedColumn& One : Moved)
		{
			const FColumnNotes Before = ReadNotes(One.Table);
			FColumnNotes Now = Before;
			NoteMoveDone(Now, One);
			KeepNotes(One.Table, Before, Now);
			MoveCounters(CounterNameStart(One.Table, One.From), CounterNameStart(One.Table, One.To));
		}
	}

	std::vector<std::string> FPostgresSchema::NamesOfColumn(const std::string& Table, const std::string& Column)
	{
		return NamesOfOneColumn(ReadNotes(Table), Column);
	}

	void FPostgresSchema::DeleteStored(const FStoredParts& Parts)
	{
		Statements.LimitWaitForTables("deleting an app's data"); // untested: rather than wait for ever for a table somebody works on
		// The columns first: one an app added to a table that stays may refer to a table that goes, which could not go then.
		for (const auto& [Table, Column] : Parts.Columns)
		{
			const FColumnNotes Before = ReadNotes(Table);
			FColumnNotes Now = Before;
			ForgetColumn(Now, Column);
			KeepNotes(Table, Before, Now);
			StopCarrying(Table, Column); // the trigger stands on it, or on what it was copied from
			if (const auto Copied = Before.find(Column); Copied != Before.end())
			{
				StopCarrying(Table, Copied->second);
			}
			Statements.RunStatement("ALTER TABLE " + Connection.QuotedName(Table) + " DROP COLUMN IF EXISTS " + Connection.QuotedName(Column), "deleting a column an app added");
			Types.Forget(Table); // as above, for the column
		}
		FSql Tables;
		for (const std::string& Table : Parts.Tables)
		{
			Tables += (Tables.IsEmpty() ? FSql() : FSql(", ")) + Connection.QuotedName(Table);
			Types.Forget(Table); // one that comes back under this name may have columns of other kinds
			KeepNotes(Table, ReadNotes(Table), {});
		}
		if (!Tables.IsEmpty())
		{
			Statements.RunStatement("DROP TABLE IF EXISTS " + Tables, "deleting an app's tables"); // all at once, since they may refer to each other; refused while something that stays refers to one
		}
		DropCounters(Parts.Counters);
	}

	// The counters whose names start with one of these.
	std::vector<std::string> FPostgresSchema::CountersNamed(const std::vector<std::string>& Starts)
	{
		FParams Params;
		Params.AddList(Starts.size(), [&](size_t Index)
		{ return FVal::OfStr(Starts.at(Index)); });
		const FQueryResult Found = Statements.RunPrepared("SELECT c.relname::text FROM pg_class c JOIN pg_namespace n ON n.oid = c.relnamespace JOIN unnest($1::text[]) s ON left(c.relname::text, char_length(s)) = s "
		                                                  "WHERE c.relkind = 'S' AND n.nspname = current_schema()",
		                                                  Params, "looking for the counters of a column");
		std::vector<std::string> Names;
		Names.reserve(NumberAs<size_t>(PQntuples(Found.get())));
		for (int Row = 0; Row < PQntuples(Found.get()); ++Row)
		{
			Names.emplace_back(PQgetvalue(Found.get(), Row, 0));
		}
		return Names;
	}

	// The counters of columns that go, with the transaction: whoever takes from one meanwhile waits, and makes it again.
	void FPostgresSchema::DropCounters(const std::vector<std::string>& Starts)
	{
		for (const std::string& Name : CountersNamed(Starts))
		{
			Statements.RunStatement("DROP SEQUENCE IF EXISTS " + Connection.QuotedName(Name), "deleting a counter of what goes");
		}
	}

	// The counters of a renamed column go on under its new name, with the transaction: whoever takes from one meanwhile waits,
	// and takes the next number. Of two for one record the one that gave out more stays, so that no number is given twice.
	// speed: a statement or two for each record that has a counter; few records have one
	// review: a server of the other build that asks for a record's very first number, finds no counter and no note yet, and makes
	// one under the old name just after this has looked: it counts from the start until the old column goes and this runs again
	void FPostgresSchema::MoveCounters(const std::string& From, const std::string& To)
	{
		for (const std::string& Name : CountersNamed({From}))
		{
			const FSql Old = Connection.QuotedName(Name);
			const std::string Now = To + Name.substr(From.size());
			const FSql New = Connection.QuotedName(Now);
			// untested: changes nothing, and keeps whoever takes numbers waiting until the two were compared and one is gone
			Statements.RunStatement("ALTER SEQUENCE " + Old + " OWNED BY NONE; ALTER SEQUENCE IF EXISTS " + New + " OWNED BY NONE", "moving a counter");
			FParams Params;
			Params.Add(FVal::OfStr(Name));
			Params.Add(FVal::OfStr(Now));
			const FQueryResult Ahead = Statements.RunPrepared("SELECT COALESCE(n.last_value, -1) >= COALESCE(o.last_value, -1) FROM pg_sequences o JOIN pg_sequences n ON n.schemaname = o.schemaname "
			                                                  "WHERE o.schemaname = current_schema() AND o.sequencename = $1::text AND n.sequencename = $2::text",
			                                                  Params, "comparing two counters");
			if ((PQntuples(Ahead.get()) != 0) && std::string_view(PQgetvalue(Ahead.get(), 0, 0)) == "t")
			{
				Statements.RunStatement("DROP SEQUENCE " + Old, "moving a counter");
				continue;
			}
			Statements.RunStatement("DROP SEQUENCE IF EXISTS " + New + "; ALTER SEQUENCE " + Old + " RENAME TO " + New, "moving a counter");
		}
	}

	// A foreign key matching the field's delete rule. It is added without checking
	// rows that are already there, so old data never blocks an install.
	void FPostgresSchema::EnsureReference(const std::string& Table, const std::string& Column, const std::string& Target, uint32_t Ondelete)
	{
		const std::string Name = ReferenceName(Table, Column);
		char Want = 'n'; // as PostgreSQL's catalog has it
		FSql Action("SET NULL");
		if (Ondelete == ST_OD_CASCADE)
		{
			Want = 'c';
			Action = FSql("CASCADE");
		}
		else if (Ondelete == ST_OD_RESTRICT)
		{
			Want = 'r';
			Action = FSql("RESTRICT");
		}
		FParams Params;
		Params.Add(FVal::OfStr(Name));
		Params.Add(FVal::OfStr(std::string(Connection.QuotedName(Table).Text())));
		Params.Add(FVal::OfStr(std::string(Connection.QuotedName(Target).Text()))); // the field may lead to another model than before
		FQueryResult const Have = Statements.RunPrepared("SELECT confdeltype FROM pg_constraint WHERE conname = $1 AND conrelid = to_regclass($2) AND confrelid = to_regclass($3)", Params, "checking a link between tables");
		if (PQntuples(Have.get()) == 1 && std::string_view(PQgetvalue(Have.get(), 0, 0)).starts_with(Want))
		{
			return;
		}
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
		if (PQntuples(Statements.RunPrepared("SELECT 1 FROM pg_constraint WHERE conname = $1 AND conrelid = to_regclass($2)", Params, "checking a link between tables").get()) != 0)
		{
			Statements.InTransaction([&]
			{ Statements.RunStatement("ALTER TABLE " + Connection.QuotedName(Table) + " DROP CONSTRAINT " + Connection.QuotedName(Name), "letting go of a link between tables"); });
		}
	}

	// Where the part of PostgreSQL that indexes any part of a text is (pg_trgm: it comes with the server and is
	// switched on per database), as "schema". Empty when the server has not got it: searches then go through the table. In a
	// transaction that is open it is only looked for: one that is refused would take the transaction with it.
	std::string FPostgresSchema::AnyPartSchema()
	{
		const FSql Where("SELECT n.nspname FROM pg_extension e JOIN pg_namespace n ON n.oid = e.extnamespace WHERE e.extname = 'pg_trgm'");
		FQueryResult Found = Statements.RunPrepared(Where, FParams{}, "looking for the text index");
		if (PQntuples(Found.get()) == 0 && Connection.IsIdle()) // untested (never so; without "Connection.IsIdle()"): it is switched on once per database, by whichever test comes first
		{
			Connection.TryStatement("CREATE EXTENSION IF NOT EXISTS pg_trgm SCHEMA public"); // untested: refused where it is not there, not allowed or just being made by another server
			Found = Statements.RunPrepared(Where, FParams{}, "looking for the text index");
		}
		return (PQntuples(Found.get()) != 0) ? PQgetvalue(Found.get(), 0, 0) : "";
	}

	void FPostgresSchema::EnsureIndex(const std::string& Table, const std::string& Column, bool bAnyPart)
	{
		const std::string Name = PostgresIndexName(Connection, Statements, Table, Column, bAnyPart);
		FParams Params;
		Params.Add(FVal::OfStr(std::string(Connection.QuotedName(Name).Text())));
		// untested (always so): making one that is there changes nothing, it only waits for whoever writes to the table
		if (PQgetisnull(Statements.RunPrepared("SELECT to_regclass($1::text)", Params, "looking for an index").get(), 0, 0) != 0)
		{ // asked first: making one waits for whoever writes to the table, also when it is there already
			const std::string Kept = bAnyPart ? AnyPartSchema() : "";
			if (bAnyPart && Kept.empty())
			{
				std::cerr << "strata database: no index of any part of " << PlainText(Table + "." + Column, EReader::Log) << ": the database has no pg_trgm\n"; // untested: as below
				return;                                                                                                                                         // untested: only the server it runs on decides it, and only the speed differs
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
		const FSql Text = Connection.QuotedName(RelationTable.Table);
		const FSql FirstColumn = Connection.QuotedName(RelationTable.HolderColumn);
		const FSql SecondColumn = Connection.QuotedName(RelationTable.LinkedColumn);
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
			if (PQgetisnull(Have.get(), Row, 0) == 0)
			{
				There.insert(PQgetvalue(Have.get(), Row, 0));
			}
		}
		return PQntuples(Have.get()) > 0 && There == Columns;
	}

} // namespace Strata::Core
