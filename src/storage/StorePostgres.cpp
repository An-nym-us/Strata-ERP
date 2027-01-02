// PostgreSQL storage through libpq, PostgreSQL's own client library: the statements that read and change records and
// their links. Every value travels as a statement parameter, never as SQL text. Beside it: the connection
// (PostgresConnection.h), rows held back to go out together (PostgresHeldRows.h), the tables themselves
// (PostgresSchema.h, PostgresRules.h), the text of searches (PostgresSearch.h) and reading answers (PostgresValues.h).
#include "storage/Store.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "storage/PostgresQuery.h"
#include "storage/PostgresSql.h"

#include "basics/Crypto.h"
#include "basics/Text.h"

#include "storage/ClassesAlone.h"
#include "storage/PostgresAnswerBytes.h"
#include "storage/PostgresColumnTypes.h"
#include "storage/PostgresConnection.h"
#include "storage/PostgresDatabases.h"
#include "storage/PostgresHeldRows.h"
#include "storage/PostgresRecordIds.h"
#include "storage/PostgresRules.h"
#include "storage/PostgresSchema.h"
#include "storage/PostgresSearch.h"
#include "storage/PostgresStatements.h"
#include "storage/PostgresValues.h"
#include "storage/RolledUp.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <iterator>
#include <libpq-fe.h>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		// A list without the first place in it that holds this, and as it is where none does: the SQL for it, of the SQL for both.
		FSql WithoutOne(FSqlView List, FSqlView One)
		{
			const FSql Place = "array_position(" + List + ", " + One + ")";
			return "coalesce(" + List + "[:" + Place + " - 1] || " + List + "[" + Place + " + 1:], " + List + ")";
		}

		std::atomic<int>& ServersIdleAtMost() noexcept
		{
			static std::atomic<int> Milliseconds{10000};
			return Milliseconds;
		}

		class FPostgresStore final : public IStore
		{
		public:
			// `bFirst`: the connection that opens the database. `bReads`: one to a database that is only read from.
			FPostgresStore(std::string InSettings, std::string InSchemaName, bool bFirst, bool bReads = false)
				: Settings(std::move(InSettings)), SchemaName(std::move(InSchemaName)), bOnlyReads(bReads), Connection(Settings, SchemaName, bFirst, bReads) // its own, which live as long as it
			{
			}
			FPostgresStore(const FPostgresStore&) = delete;
			FPostgresStore& operator=(const FPostgresStore&) = delete;
			FPostgresStore(FPostgresStore&&) = delete;
			FPostgresStore& operator=(FPostgresStore&&) = delete;
			~FPostgresStore() override = default;

			std::unique_ptr<IStore> Connect() override
			{
				return std::make_unique<FPostgresStore>(Settings, SchemaName, false, bOnlyReads);
			}
			void Begin() override
			{
				if (std::exchange(bWasRefused, false))
				{
					Connection.ForgetPrepared();
				}
				Connection.Begin();
			}
			void BeginBeside() override
			{
				Connection.BeginBeside();
			}
			bool BeginWithClassesAlone(std::chrono::milliseconds AtMost) override
			{
				RequireMain("having the classes alone");
				return Connection.BeginWithClassesAlone(AtMost);
			}
			void LimitTime(int Milliseconds) override
			{
				// speed: a journey of its own each transaction of a request; it could go with the BEGIN as a prepared statement
				Limit("SELECT set_config('statement_timeout', $1, true)", Connection.HasClassesAlone() ? ShorterLimit(Milliseconds, ClassesAloneLimits().Standstill) : Milliseconds);
			}
			void LimitLockWait(int Milliseconds) override
			{
				Limit("SELECT set_config('lock_timeout', $1, true)", Connection.HasClassesAlone() ? ShorterLimit(Milliseconds, ClassesAloneLimits().Table) : Milliseconds);
			}
			void Limit(FSqlView Setting, int Milliseconds)
			{
				FParams Params;
				Params.Add(FVal::OfStr(std::to_string(Milliseconds)));
				Connection.RunPrepared(Setting, Params, "limiting the time of the request");
			}
			void Commit() override
			{
				Held.Send();
				// After a failed statement PostgreSQL answers COMMIT by quietly rolling back; say so instead.
				if (Connection.IsTransactionLost() || bWasRefused)
				{
					Rollback();
					throw FError("the changes were not saved: an earlier database error had already ended this transaction");
				}
				NewIds.Forget();
				Connection.NoteTransactionEnds();
				Connection.RunStatement("COMMIT", "saving the changes");
				Held.EndTransaction(); // a batch begun in it does not go on in the next one, which may be somebody else's
			}
			void Rollback() override
			{
				NoteRefused();
				Held.EndTransaction();
				NewIds.Forget();
				Connection.NoteTransactionEnds();
				Connection.TryStatement("ROLLBACK");
			}
			void Savepoint(const std::string& Name) override
			{
				Held.Send(); // what is held was made before it
				Connection.Savepoint(Name);
			}
			void RollbackTo(const std::string& Name) override
			{
				NoteRefused();
				Held.Forget(); // setting the savepoint sent what was held before it: the rest goes with it
				Connection.RollbackTo(Name);
			}
			void Release(const std::string& Name) override
			{
				// What is held goes out first: if the database refuses any of it, that is said to the step that made it.
				Held.Send();
				Connection.Release(Name);
			}
			bool Alive() override
			{
				return PQresultStatus(Connection.TryStatement("SELECT 1").get()) == PGRES_TUPLES_OK; // untested (never so): a new connection every time would only take longer
			}
			bool Reusable() noexcept override
			{
				return Connection.IsIdle();
			}
			std::string ChangesNoted() override
			{
				return Connection.ChangesNoted();
			}
			std::string ChangesNotedNow() override
			{
				const FQueryResult Result = Statements.RunPrepared("SELECT string_agg(transaction::text, ' ' ORDER BY transaction) FROM strata_change", FParams{}, "asking what changed");
				return PQgetvalue(Result.get(), 0, 0); // "" when there is none
			}
			int64_t ClassesNumber() noexcept override
			{
				return Connection.ClassesNumber();
			}
			using IStore::ClassesNumberNow;
			int64_t ClassesNumberNow(std::string& Digest) override
			{
				const FQueryResult Result = Statements.RunPrepared("SELECT number, digest FROM strata_classes", FParams{}, "asking which classes the database is worked with");
				const bool bThere = PQntuples(Result.get()) == 1;
				Digest = bThere ? PQgetvalue(Result.get(), 0, 1) : "";
				return bThere ? WholeNumber(PQgetvalue(Result.get(), 0, 0)).value_or(0) : 0;
			}
			int64_t NewClassesNumber(const std::string& Digest) override
			{
				const int64_t Number = AnyClassesNumber();
				FParams Params;
				Params.Add(FVal::OfInt(Number));
				Params.Add(FVal::OfStr(Digest));
				Statements.RunPrepared("UPDATE strata_classes SET number = $1, digest = $2", Params, "noting that the classes are others");
				return Number;
			}
			void BeginBatch() noexcept override
			{
				Held.BeginBatch();
			}
			void EndBatch(bool bKeep) override
			{
				Held.EndBatch(bKeep);
			}
			bool IsLinkedByNobody(const std::string& Table, const std::string& Column, const std::string& Linked, const std::vector<st_id>& Ids) override
			{
				return Held.IsLinkedByNobody(Table, Column, Linked, Ids);
			}

			// ---- the tables ----

			std::vector<FMovedColumn> EnsureTable(const std::string& Table, const std::vector<FColumnSpec>& ColumnList) override
			{
				return Schema.EnsureTable(Table, ColumnList);
			}
			std::vector<FMovedColumn> MovesWaiting(const std::string& Table, const std::vector<FColumnSpec>& ColumnList) override
			{
				return Schema.MovesWaiting(Table, ColumnList);
			}
			void ForgetKinds(const std::string& Table) override
			{
				Schema.ForgetKinds(Table);
			}
			void NoteMovesDone(const std::vector<FMovedColumn>& Moved) override
			{
				Schema.NoteMovesDone(Moved);
			}
			std::vector<std::string> NamesOfColumn(const std::string& Table, const std::string& Column) override
			{
				return Schema.NamesOfColumn(Table, Column);
			}

			void DeleteStored(const FStoredParts& Parts) override
			{
				Schema.DeleteStored(Parts);
			}
			std::map<std::string, std::map<std::string, EColumnSort>> ColumnSorts() override
			{
				return Schema.ColumnSorts();
			}
			void ChangeColumn(const FColumnChange& Change, const std::function<void()>& Check) override
			{
				Schema.ChangeColumn(Change, Check);
			}
			int64_t CountLinks(const std::string& RelationTable) override
			{
				const FQueryResult Result = Statements.RunPrepared("SELECT count(*) FROM " + Connection.QuotedName(RelationTable), FParams{}, "counting links");
				return WholeNumber(PQgetvalue(Result.get(), 0, 0)).value_or(0);
			}
			void EnsureReference(const std::string& Table, const std::string& Column, const std::string& Target, uint32_t Ondelete) override
			{
				Schema.EnsureReference(Table, Column, Target, Ondelete);
			}
			void DropReference(const std::string& Table, const std::string& Column) override
			{
				Schema.DropReference(Table, Column);
			}
			void EnsureIndex(const std::string& Table, const std::string& Column, bool bAnyPart) override
			{
				Schema.EnsureIndex(Table, Column, bAnyPart);
			}
			void EnsureRelation(const FRelSpec& RelationTable) override
			{
				Schema.EnsureRelation(RelationTable);
			}
			void EnsureWatched(const std::vector<FWatchedTable>& Tables) override
			{
				Schema.EnsureWatched(Tables);
			}
			using IStore::EnsureConstraints;
			std::vector<FStoreConstraint> EnsureConstraints(const std::string& Table, const std::vector<FStoreConstraint>& List, bool bNamesOnly) override
			{
				return bNamesOnly ? Rules.NamedAsKept(Table, List) : Rules.Ensure(Table, List);
			}

			// ---- changing records ----

			st_id NewId(const std::string& Table) override
			{
				return NewIds.Next(Table, 1);
			}
			st_id Insert(const std::string& Table, const FRow& Row, const FInsertHint& Hint) override
			{
				const auto TakeId = [&]
				{ return Hint.Id != 0 ? Hint.Id : NewIds.Next(Table); };
				if ((Held.IsInBatch() || Hint.bCertain) && !Row.empty()) // untested (never so; without "Held.IsInBatch()"; without "Hint.bCertain"; without "!Row.empty()"): the row then goes by the other way, at another speed
				{
					const st_id Id = TakeId();
					Held.AddRow(Table, Id, Row, Hint.Links);
					return Id;
				}
				if (Hint.Id != 0 || NewIds.HasSpare(Table))
				{ // ids were taken ahead: the next one of those, so that they rise in the order of creation
					const st_id Id = TakeId();
					InsertAt(Table, Id, Row);
					return Id;
				}
				return InsertNumbered(Table, Row);
			}

			void InsertAt(const std::string& Table, st_id Id, const FRow& Row) override
			{
				FParams Params;
				Params.Add(FVal::OfInt(Id));
				FSql Names("id");
				FSql Marks("$1");
				for (const auto& [Key, Value] : Row)
				{
					Params.Add(Value);
					Names += "," + Connection.QuotedName(Key);
					Marks += "," + Params.LastPlace();
				}
				Statements.RunPrepared("INSERT INTO " + Connection.QuotedName(Table) + " (" + Names + ") VALUES (" + Marks + ")", Params, "inserting a record");
			}

			void Update(const std::string& Table, const std::vector<st_id>& Ids, const FRow& Vals) override
			{
				if (Vals.empty() || Ids.empty())
				{
					return;
				}
				FSql Sql = "UPDATE " + Connection.QuotedName(Table) + " SET ";
				FParams Params;
				for (const auto& [Key, Value] : Vals)
				{
					Params.Add(Value);
					Sql += (Params.Count() > 1 ? FSql(",") : FSql()) + Connection.QuotedName(Key) + "=" + Params.LastPlace();
				}
				Params.AddIds(Ids);
				Statements.RunPrepared(Sql + " WHERE id = ANY(" + Params.LastPlace() + "::bigint[])", Params, "updating records");
			}

			void UpdateRows(const std::string& Table, const std::vector<std::string>& Columns, const std::vector<st_id>& Ids, const std::vector<std::vector<FVal>>& Rows) override
			{
				if (Ids.empty() || Columns.empty())
				{
					return;
				}
				std::vector<st_id> Sent; // the others are still held: what they are given goes out with them
				std::vector<std::vector<FVal>> SentRows;
				for (size_t Index = 0; Index < Ids.size() && Held.HasRows(); ++Index)
				{
					if (!Held.ChangeRow(Table, Ids.at(Index), Columns, Rows.at(Index))) // untested (always so): it is then sent as well, with the same values
					{
						Sent.push_back(Ids.at(Index));
						SentRows.push_back(Rows.at(Index));
					}
				}
				if (Held.HasRows() && Sent.size() < Ids.size()) // untested (never so): those that wait are then sent and changed there, which is only slower
				{
					UpdateRows(Table, Columns, Sent, SentRows);
					return;
				}
				FParams Params;
				Params.AddIds(Ids);
				FSql Sets;
				FSql Names("id");
				FSql Arrays("$1::bigint[]");
				for (size_t Column = 0; Column < Columns.size(); ++Column)
				{
					const FSql Alias = "c" + FSql::Number(NumberAs<int64_t>(Column));
					Params.AddColumn(Rows, 0, Rows.size(), Column);
					Sets += (Sets.IsEmpty() ? FSql() : FSql(", ")) + Connection.QuotedName(Columns.at(Column)) + " = v." + Alias + Types.CastTo(Table, Columns.at(Column));
					Names += ", " + Alias;
					Arrays += ", " + Params.LastPlace() + "::text[]";
				}
				Statements.RunPrepared("UPDATE " + Connection.QuotedName(Table) + " t SET " + Sets + " FROM unnest(" + Arrays + ") AS v(" + Names + ") WHERE t.id = v.id", Params, "storing values");
			}

			void Remove(const std::string& Table, const std::vector<st_id>& Ids) override
			{
				if (Ids.empty())
				{
					return;
				}
				FParams Params;
				Params.AddIds(Ids);
				Statements.RunPrepared("DELETE FROM " + Connection.QuotedName(Table) + " WHERE id = ANY($1::bigint[])", Params, "deleting records");
			}

			// A counter of this schema found through the catalog's table, read afresh by every statement: by its name, the
			// connection could still remember that there was none, after another made it (problem 393).
			static constexpr const char* CounterOf = "FROM pg_class c JOIN pg_namespace n ON n.oid = c.relnamespace WHERE c.relname = $1::text AND n.nspname = current_schema() AND c.relkind = 'S'";

			int64_t BytesOnDisk() override
			{
				const FQueryResult Size = Statements.RunPrepared("SELECT pg_catalog.pg_database_size(pg_catalog.current_database())", FParams(), "asking how large the database is");
				return WholeNumber(PQgetvalue(Size.get(), 0, 0)).value_or(0);
			}

			// The next number of the counter of this name; none when there is no such counter.
			std::optional<int64_t> TakeNext(const std::string& Name)
			{
				FParams Params;
				Params.Add(FVal::OfStr(Name));
				const FQueryResult Taken = Statements.RunPreparedBesideHeld(FSql("SELECT nextval(c.oid::regclass) ") + FSql(CounterOf), Params, "taking from a counter");
				return (PQntuples(Taken.get()) != 0) ? WholeNumber(PQgetvalue(Taken.get(), 0, 0)) : std::nullopt;
			}
			// The same counter as another build of the app names it, after the column that holds the values (RenamedColumns.h).
			std::string NameInUse(const FCounter& Of)
			{
				return FCounter{.Table = Of.Table, .Column = NamesOfColumn(Of.Table, Of.Column).front(), .Id = Of.Id}.Name();
			}

			int64_t TakeFromCounter(const FCounter& Of) override
			{
				std::optional<int64_t> Taken = TakeNext(Of.Name());
				if (Taken)
				{
					return *Taken;
				}
				const std::string Name = NameInUse(Of);
				Taken = TakeNext(Name);
				if (!Taken)
				{
					MakeCounterBeside(Name);
					Taken = TakeNext(Name);
				}
				if (!Taken)
				{
					throw FFault("a counter that was made is not there"); // untested (never so): only if somebody removed it at that moment
				}
				return *Taken;
			}

			// Makes a counter on a connection of its own, committed at once: made in this transaction, anybody else who wants
			// the same counter would wait until it ends.
			void MakeCounterBeside(const std::string& Name)
			{
				RequireMain("making a counter");
				const FQueryResult SchemaNow = Statements.RunPrepared("SELECT current_schema()", FParams(), "making a counter");
				const FSql Where = Connection.QuotedName(PQgetvalue(SchemaNow.get(), 0, 0)) + "." + Connection.QuotedName(Name);
				FPostgresStore(Settings, SchemaName, false).MakeCounter(Where);
			}

			// Makes a counter outside any transaction, at `Where` (its schema and name, quoted); one made by another at the
			// same moment is taken as it is.
			void MakeCounter(FSqlView Where)
			{
				try
				{
					Statements.RunStatement("CREATE SEQUENCE IF NOT EXISTS " + Where + " MINVALUE 0 START 0", "making a counter");
				}
				catch (const FError&) // untested: only when two make the same counter at the same moment
				{
					FParams Params;                                                                                                            // untested: as above
					Params.Add(FVal::OfStr(std::string(Where.Text())));                                                                        // untested: as above
					if (PQgetisnull(Statements.RunPrepared("SELECT to_regclass($1::text)", Params, "looking for a counter").get(), 0, 0) != 0) // untested: as above
					{
						throw; // untested: nobody made it: the reason it could not be made is told, not that it is missing
					}
				}
			}

			int64_t CounterTaken(const FCounter& Of) override
			{
				RequireMain("reading a counter"); // what others take from it meanwhile counts
				FParams Params;
				Params.Add(FVal::OfStr(Of.Name()));
				Params.Add(FVal::OfStr(NameInUse(Of)));
				// its own name first, as TakeFromCounter
				const FQueryResult Got = Statements.RunPrepared("SELECT COALESCE(last_value + 1, 0) FROM pg_sequences WHERE schemaname = current_schema() AND sequencename IN ($1::text, $2::text) "
				                                                "ORDER BY sequencename = $1::text DESC LIMIT 1",
				                                                Params, "reading a counter");
				return PQntuples(Got.get()) == 0 ? 0 : WholeNumber(PQgetvalue(Got.get(), 0, 0)).value_or(0);
			}

			// Changes this counter as `How` says, under each of its names there is. Gives whether there is any.
			bool ChangeCounter(const FCounter& Of, FSqlView How, const char* Doing)
			{
				bool bThere = false;
				for (const std::string& Name : {Of.Name(), NameInUse(Of)}) // untested (the same twice): what was done is done again, the same
				{
					FParams Params;
					Params.Add(FVal::OfStr(Name));
					if (PQntuples(Statements.RunPrepared(FSql("SELECT 1 ") + FSql(CounterOf), Params, "looking for a counter").get()) > 0)
					{
						Statements.RunStatement("ALTER SEQUENCE " + Connection.QuotedName(Name) + How, Doing);
						bThere = true;
					}
				}
				return bThere;
			}

			// PostgreSQL has no statement that only locks a sequence. One that says again that no column owns it changes nothing,
			// and its lock is kept to the end of the transaction as nextval's is: the one waits for the other. One that is not
			// there yet is made first, or whoever makes it would take from it while this transaction believes that nobody did.
			// review: that nextval's and ALTER SEQUENCE's locks exclude each other until both transactions end, in every supported version
			void LockCounter(const FCounter& Of) override
			{
				const FSql OnlyLock(" OWNED BY NONE");
				constexpr const char* Doing = "keeping a counter";
				if (!ChangeCounter(Of, OnlyLock, Doing))
				{
					MakeCounterBeside(NameInUse(Of));
					ChangeCounter(Of, OnlyLock, Doing);
				}
			}

			// Started again, not dropped: taken back with the transaction, and whoever takes from it meanwhile waits for the
			// commit; dropped, another connection would still find the old one and not make it again.
			void ForgetCounter(const FCounter& Of) override
			{
				ChangeCounter(Of, " RESTART", "starting a counter again");
			}

			void LockRow(const std::string& Table, st_id Id) override
			{
				FParams Params;
				Params.Add(FVal::OfInt(Id));
				// Rows that only refer to this one can still be added by others ("no key").
				Statements.RunPrepared("SELECT id FROM " + Connection.QuotedName(Table) + " WHERE id = $1::bigint FOR NO KEY UPDATE", Params, "locking a record");
			}

			void LockRows(const std::string& Table, const std::vector<st_id>& Ids, bool bShared) override
			{
				FParams Params;
				Params.AddIds(Ids);
				const FSql Those = "SELECT id FROM " + Connection.QuotedName(Table) + " WHERE id = ANY($1::bigint[]) ORDER BY id";
				Statements.RunPrepared(Those + (bShared ? FSql(" FOR SHARE") : FSql(" FOR NO KEY UPDATE")), Params, "locking records");
			}

			void LockKey(const std::string& Key) override
			{
				KeepName(true, Key);
			}
			bool TakeKeyIfFree(const std::string& Key) override
			{
				const FQueryResult Kept = KeepName(false, Key);
				return std::string_view(PQgetvalue(Kept.get(), 0, 0)) == "t";
			}

			// The lock's 64 bits are in two columns of pg_locks, each as a number without a sign. Since when it is connected, the
			// database tells only a superuser and whoever has the holder's rights.
			std::string KeyHolder(const std::string& Key) override
			{
				FParams Params;
				Params.Add(FVal::OfStr(Key));
				const FQueryResult Holders = Statements.RunPrepared(
					"SELECT COALESCE(NULLIF(a.application_name, ''), 'a program') || ' (process ' || a.pid || COALESCE(', connected since ' || date_trunc('second', a.backend_start), '') || ')' FROM pg_catalog.pg_locks l "
					"JOIN pg_catalog.pg_stat_activity a ON a.pid = l.pid WHERE l.locktype = 'advisory' AND l.granted AND l.objsubid = 1 "
					"AND l.database = (SELECT oid FROM pg_catalog.pg_database WHERE datname = current_database()) "
					"AND ((l.classid::bigint << 32) | l.objid::bigint) = hashtextextended(concat_ws(chr(31), current_schema(), $1::text), 0) LIMIT 1",
					Params, "asking who keeps a name");
				return (PQntuples(Holders.get()) != 0) ? PQgetvalue(Holders.get(), 0, 0) : "";
			}

			void LiftTimeLimits() override
			{
				Connection.LiftTimeLimits();
			}

			std::vector<st_id> LockUnchanged(const std::string& Table, const std::vector<st_id>& Ids, const std::vector<int64_t>& Stamps) override
			{
				FParams Params;
				Params.AddIds(Ids);
				Params.AddIds(Stamps);
				// A version that is not the one read, written by a transaction still under way, is this transaction's own: nobody
				// sees another's before it is committed. The stamp has 32 bits, pg_xact_status asks for all 64: those of the
				// transaction now, moved by how far the two are apart. After a wait for a row, PostgreSQL asks all this again of
				// the version the other one left.
				const FSql Whole("(own.now + ((seen.stamp_now - (own.now & 4294967295) + 6442450944) % 4294967296) - 2147483648)");
				const FSql Sql = "SELECT seen.id FROM (SELECT t.id, t.xmin::text::bigint AS stamp_now, known.stamp FROM " + Connection.QuotedName(Table) +
				                 " t JOIN unnest($1::bigint[], $2::bigint[]) AS known(id, stamp) ON t.id = known.id ORDER BY t.id FOR NO KEY UPDATE OF t) seen,"
				                 " (SELECT pg_current_xact_id()::text::bigint AS now) own WHERE CASE WHEN seen.stamp_now = seen.stamp THEN true"
				                 " ELSE COALESCE(pg_xact_status(" +
				                 Whole + "::text::xid8) = 'in progress', false) END";
				std::vector<st_id> Unchanged;
				std::vector<st_id> Others;
				TakeIds(Statements.RunPrepared(Sql, Params, "locking records", true).get(), Unchanged);
				std::ranges::stable_sort(Unchanged); // untested: PostgreSQL gives them in id order already, which SQL does not promise of the outer query
				std::ranges::copy_if(Ids, std::back_inserter(Others), [&](st_id Id)
				{ return !std::ranges::binary_search(Unchanged, Id); });
				return Others;
			}

			// review: that an id written as it is takes the lock of a row whose key stays: who links to the record does not wait
			void RenewStamps(const std::string& Table, const std::vector<st_id>& Ids, const std::vector<int64_t>& Stamps) override
			{
				FParams Params;
				Params.AddIds(Ids);
				Params.AddIds(Stamps);
				Statements.RunPrepared("UPDATE " + Connection.QuotedName(Table) + " t SET id = t.id FROM unnest($1::bigint[], $2::bigint[]) AS known(id, stamp) WHERE t.id = known.id AND t.xmin::text::bigint = known.stamp", Params, "noting a request on its records");
			}

			std::optional<int64_t> Increment(const std::string& Table, const std::string& Column, st_id Id, int64_t By, std::optional<int64_t> Lowest) override
			{
				const FSql ColumnText = Connection.QuotedName(Column);
				const FSql Sum = "COALESCE(" + ColumnText + ", 0) + $1::bigint";
				FParams Params;
				Params.Add(FVal::OfInt(By));
				Params.Add(FVal::OfInt(Id));
				FSql Limit;
				if (Lowest)
				{ // asked of the row as the one waited for left it: PostgreSQL looks at the condition again after the wait
					Params.Add(FVal::OfInt(*Lowest));
					Limit = " AND " + Sum + " >= $3::bigint";
				}
				// The row stays locked until the transaction ends: numbers are given out in order, with no gaps.
				FQueryResult const Result = Statements.RunPrepared("UPDATE " + Connection.QuotedName(Table) + " SET " + ColumnText + " = " + Sum + " WHERE id = $2::bigint" + Limit + " RETURNING " + ColumnText + " - $1::bigint", Params,
				                                                   "taking the next number");
				if (PQntuples(Result.get()) == 1)
				{
					return WholeNumber(PQgetvalue(Result.get(), 0, 0)).value_or(0);
				}
				if (!Lowest || Read(Table, {Id}, {}, nullptr).at(0).empty()) // untested: without a limit only a row that is not there changes nothing; nothing is ever given back then
				{
					throw FError("the record does not exist");
				}
				return std::nullopt;
			}

			std::vector<FVal> AddTo(const std::string& Table, const std::string& Column, const std::vector<st_id>& Ids, const std::vector<double>& Amounts, int Digits) override
			{
				FParams Params;
				Params.AddIds(Ids);
				Params.AddList(Amounts.size(), [&](size_t Index)
				{ return OfFraction(Amounts.at(Index)); });
				// A column with decimals kept is numeric and rounds as RoundDigits does (halves away from zero); one without is
				// double precision, and adds as the memory store does.
				const FSql ColumnText = Connection.QuotedName(Column);
				const FSql Name = Connection.QuotedName(Table);
				const FSql Sum("COALESCE(taken.was, 0) + given.amount");
				const FSql Kept = Digits >= 0 ? FSql("round(") + Sum + ", " + FSql::Number(Digits) + ")" : Sum;
				// The rows are taken in the order of their ids first, then added to: two who add to the same rows never wait for
				// each other. What each held is read under the lock, so nothing another added meanwhile is lost.
				const FSql Sql = "WITH taken AS (SELECT t.id, t." + ColumnText + " AS was FROM " + Name + " t WHERE t.id = ANY($1::bigint[]) ORDER BY t.id FOR NO KEY UPDATE OF t) UPDATE " + Name +
				                 " t SET " + ColumnText + " = " + Kept + " FROM taken JOIN unnest($1::bigint[], $2::" + (Digits >= 0 ? FSql("numeric") : FSql("float8")) +
				                 "[]) AS given(id, amount) ON given.id = taken.id WHERE t.id = taken.id AND (SELECT count(*) FROM taken) = cardinality($1::bigint[]) RETURNING t.id, taken.was";
				const FQueryResult Result = Statements.RunPrepared(Sql, Params, "adding to numbers", true);
				std::unordered_map<st_id, FVal> Was;
				for (const int Row : RowNumbers(Result.get()))
				{
					Was.emplace(IdAt(Result.get(), Row), ValueAt(Result.get(), Row, 1));
				}
				std::vector<FVal> Before;
				for (const st_id Id : Ids)
				{
					const auto Found = Was.find(Id);
					if (Found == Was.end())
					{ // one is not there, and then nothing was added to
						throw FError("the record does not exist");
					}
					Before.push_back(Found->second);
				}
				return Before;
			}

			// ---- searching and reading ----

			void SearchRead(const std::string& Table, const std::vector<FStoreTerm>& Terms, const FStorePage& Page, const std::vector<std::string>& ColumnList, std::vector<st_id>& Ids,
			                std::vector<std::vector<FVal>>& Rows) override
			{
				FParams Params;
				const FSql Sql = FSearchText(Connection, Table, Terms, Params).Records(Page, ColumnList);
				const int Width = NumberAs<int>(ColumnList.size());
				Ids.clear();
				Rows.clear();
				FAnswerBytes Taken(Page);
				Statements.RunInPieces(Sql, Params, "searching", [&](const PGresult* Piece)
				{
					Taken.Expect(Piece);
					for (const int Row : RowNumbers(Piece))
					{
						Ids.push_back(IdAt(Piece, Row));
						std::vector<FVal> Line;
						Line.reserve(ColumnList.size());
						for (int Column = 1; Column <= Width; ++Column) // after the id
						{
							Line.push_back(ValueAt(Piece, Row, Column));
						}
						Taken.Add(Line);
						Rows.push_back(std::move(Line));
					}
				}, Page.Held ? OneByOne : OfTexts);
				Taken.TellAll();
			}

			// What a read of many records asks for a column: a text only where its record's are not long, which `Bytes` says.
			FSql ColumnUnless(const std::string& Column, const FLongTexts& LongTexts, FSqlView Bytes)
			{
				const bool bText = std::ranges::any_of(LongTexts.Columns, [&](const auto& One) noexcept
				{ return One.first == Column; });
				return bText ? "CASE WHEN " + Bytes + " <= $2::bigint THEN " + Connection.QuotedName(Column) + " END" : Connection.QuotedName(Column);
			}

			// How long these texts of a record are together. PostgreSQL knows the length of a text without reading it, but not
			// that of a document as text.
			FSql LengthOf(const FLongTexts& LongTexts)
			{
				FSql Out("(0::bigint"); // three of them may be more than an integer holds
				for (const auto& [Column, Type] : LongTexts.Columns)
				{
					Out += "+coalesce(octet_length(" + Connection.QuotedName(Column) + (Type == ST_F_JSON ? FSql("::text") : FSql()) + "),0)";
				}
				return Out + ")";
			}

			// Each id with its place in the list, in the order of the ids; an id may be there more than once.
			static std::vector<std::pair<st_id, size_t>> PlacesOf(const std::vector<st_id>& Ids)
			{
				std::vector<std::pair<st_id, size_t>> Out;
				Out.reserve(Ids.size());
				for (size_t Index = 0; Index < Ids.size(); ++Index)
				{
					Out.emplace_back(Ids.at(Index), Index);
				}
				std::ranges::stable_sort(Out);
				return Out;
			}

			// Puts the records of a piece of an answer where they are asked for. One whose texts are long is only noted.
			// speed: each row is built as a vector of its own, to be copied into the cache's columns after. Filling the columns
			// straight from the answer would save an allocation or two per row: this is the path of every read in a loop.
			static void TakeRecords(const PGresult* Piece, const std::vector<std::pair<st_id, size_t>>& Where, size_t Columns, FLongTexts* LongTexts, std::vector<std::vector<FVal>>& Out)
			{
				const int Width = NumberAs<int>(Columns);
				for (const int Row : RowNumbers(Piece))
				{
					const st_id Id = IdAt(Piece, Row);
					const uint64_t Long = (LongTexts != nullptr) ? NumberAs<uint64_t>(IdAt(Piece, Row, Width + 1)) : 0;
					for (auto At = std::ranges::lower_bound(Where, std::pair(Id, size_t{0})); At != Where.end() && At->first == Id; ++At)
					{
						const size_t Index = At->second;
						if ((LongTexts != nullptr) && Long > LongTexts->Longest)
						{
							LongTexts->Left.emplace_back(Index, Long);
							continue;
						}
						std::vector<FVal>& Line = Out.at(Index);
						Line.reserve(std::max<size_t>(Columns, 1));
						for (int Column = 1; Column <= Width; ++Column) // after the id
						{
							Line.push_back(ValueAt(Piece, Row, Column));
						}
						if (Columns == 0)
						{
							Line.push_back(FVal{});
						}
					}
				}
			}

			// Rows that are held back are read where they wait, the others from the database, and nothing has to go out for it.
			std::vector<std::vector<FVal>> Read(const std::string& Table, const std::vector<st_id>& Ids, const std::vector<std::string>& ColumnList, FLongTexts* LongTexts) override
			{
				if (Held.HasRows())
				{
					if (std::optional<std::vector<std::vector<FVal>>> Found = ReadWithHeld(Table, Ids, ColumnList, LongTexts))
					{
						return std::move(*Found);
					}
					Held.Send();
				}
				return ReadStored(Table, Ids, ColumnList, LongTexts);
			}

			// None when a row that waits does not carry all that is asked for: how the database stamped it, say.
			std::optional<std::vector<std::vector<FVal>>> ReadWithHeld(const std::string& Table, const std::vector<st_id>& Ids, const std::vector<std::string>& ColumnList, FLongTexts* LongTexts)
			{
				std::vector<std::vector<FVal>> Out(Ids.size());
				std::vector<st_id> Stored;
				std::vector<size_t> Places; // of those in `Ids`
				for (size_t Index = 0; Index < Ids.size(); ++Index)
				{
					if (!Held.Has(Table, Ids.at(Index)))
					{
						Stored.push_back(Ids.at(Index));
						Places.push_back(Index);
						continue;
					}
					std::optional<std::vector<FVal>> Values = Held.ValuesOf(Table, Ids.at(Index), ColumnList);
					if (!Values || (LongTexts != nullptr && HasLongTexts(*Values, LongTexts->Longest)))
					{
						return std::nullopt;
					}
					if (ColumnList.empty())
					{
						Values->emplace_back(); // that it is there
					}
					Out.at(Index) = std::move(*Values);
				}
				std::vector<std::vector<FVal>> Rows = ReadStored(Table, Stored, ColumnList, LongTexts);
				for (size_t Index = 0; Index < Rows.size(); ++Index)
				{
					Out.at(Places.at(Index)) = std::move(Rows.at(Index));
				}
				if (LongTexts != nullptr)
				{
					for (auto& Left : LongTexts->Left)
					{
						Left.first = Places.at(Left.first);
					}
				}
				return Out;
			}
			static bool HasLongTexts(const std::vector<FVal>& Values, uint64_t Longest) noexcept
			{
				size_t Bytes = 0;
				for (const FVal& Value : Values)
				{
					Bytes += Value.StringValue.size();
				}
				return Bytes > Longest;
			}

			// speed: a read of many records adds up the lengths of their texts, which costs PostgreSQL a few hundredths of a
			// millisecond for a page of a list.
			std::vector<std::vector<FVal>> ReadStored(const std::string& Table, const std::vector<st_id>& Ids, const std::vector<std::string>& ColumnList, FLongTexts* LongTexts)
			{
				std::vector<std::vector<FVal>> Out(Ids.size());
				if (Ids.empty())
				{
					return Out;
				}
				FSql Sql("SELECT id");
				const FSql Bytes = (LongTexts != nullptr) ? LengthOf(*LongTexts) : FSql();
				for (const std::string& Column : ColumnList)
				{
					Sql += "," + ((LongTexts != nullptr) ? ColumnUnless(Column, *LongTexts, Bytes) : Connection.QuotedName(Column));
				}
				FParams Params;
				Params.AddIds(Ids);
				if (LongTexts != nullptr)
				{
					Sql += "," + Bytes;
					Params.Add(FVal::OfInt(NumberAs<int64_t>(LongTexts->Longest)));
				}
				const std::vector<std::pair<st_id, size_t>> Where = PlacesOf(Ids);
				Statements.RunBesideHeld(Sql + " FROM " + Connection.QuotedName(Table) + " WHERE id = ANY($1::bigint[])", Params, "reading records", [&](const PGresult* Piece)
				{ TakeRecords(Piece, Where, ColumnList.size(), LongTexts, Out); }, OfTexts);
				if (LongTexts != nullptr)
				{
					std::ranges::stable_sort(LongTexts->Left); // PostgreSQL answers in an order of its own
				}
				return Out;
			}

			static bool FollowsLinks(const std::vector<FStoreTerm>& Terms)
			{
				return std::ranges::any_of(Terms, [](const FStoreTerm& Term)
				{ return Term.Link != nullptr || FollowsLinks(Term.Parts); });
			}
			// Whether a search looks at nothing but the rows of its table, and none of those held back can be among what it finds:
			// what is held then changes nothing for it.
			[[nodiscard]] bool IsBesideHeld(const std::string& Table, const std::vector<FStoreTerm>& Terms, const FStorePage& Page) const
			{
				return !FollowsLinks(Terms) && std::ranges::all_of(Page.Order, [](const FStoreOrder& Order)
				{ return Order.Through.empty(); }) &&
				       !Held.MayMeet(Table, Terms);
			}
			// Which of some records, all named, meet the conditions, where some of them wait: those are judged as they wait, and
			// need not go out for it; the others are asked of the database. None when that is not what is searched.
			std::optional<std::vector<st_id>> AskedWithHeld(const std::string& Table, const std::vector<FStoreTerm>& Terms, const FStorePage& Page)
			{
				const auto Asked = std::ranges::find_if(Terms, [](const FStoreTerm& Term) noexcept
				{ return Term.Group == FStoreTerm::Leaf && Term.Link == nullptr && Term.Column == "id" && Term.OperatorCode == ST_IN; });
				const bool bPlain = Page.Order.empty() && Page.Limit == 0 && Page.Offset == 0 && Page.From == 0 && !Page.bBefore && !Page.bTakeFree;
				if (!Held.HasRows() || !bPlain || Asked == Terms.end() || std::ranges::none_of(Asked->Ids, [&](st_id Id)
				{ return Held.Has(Table, Id); }))
				{
					return std::nullopt;
				}
				std::optional<FHeldRows::FJudged> Judged = Held.Judge(Table, Terms, Asked->Ids);
				if (!Judged)
				{
					return std::nullopt;
				}
				std::vector<st_id> Out = std::move(Judged->Met);
				if (!Judged->NotHeld.empty())
				{
					std::vector<FStoreTerm> OfOthers = Terms;
					OfOthers.at(NumberAs<size_t>(Asked - Terms.begin())).Ids = std::move(Judged->NotHeld);
					const std::vector<st_id> Others = Search(Table, OfOthers, Page);
					Out.insert(Out.end(), Others.begin(), Others.end());
					std::ranges::stable_sort(Out); // by id, as a search in no other order gives them
				}
				return Out;
			}
			std::vector<st_id> Search(const std::string& Table, const std::vector<FStoreTerm>& Terms, const FStorePage& Page) override
			{
				if (const st_id One = Held.HasRows() ? OnlyOneAsked(Terms, Page) : 0; One != 0)
				{ // whether one record is there: what waits need not go out for it
					const bool bThere = Held.Has(Table, One) || !ReadStored(Table, {One}, {}, nullptr).front().empty();
					return bThere ? std::vector<st_id>{One} : std::vector<st_id>();
				}
				if (std::optional<std::vector<st_id>> Known = AskedWithHeld(Table, Terms, Page))
				{
					return std::move(*Known);
				}
				if (Page.From != 0)
				{
					return SearchFrom(Table, Terms, Page);
				}
				if (Page.bBefore && (Page.Offset != 0U))
				{
					throw FError("a search that ends where the records do skips none");
				}
				FParams Params;
				const FSql Sql = FSearchText(Connection, Table, Terms, Params).Records(Page, {}); // the last page: every key turned
				if (!IsBesideHeld(Table, Terms, Page))
				{
					Held.Send();
				}
				std::vector<st_id> Out;
				TakeFound(Sql, Params, "searching", Page, Out);
				if (Page.bBefore)
				{
					std::ranges::reverse(Out); // read backwards, from the end
				}
				return Out;
			}

			std::vector<std::vector<FVal>> Group(const std::string& Table, const std::vector<FStoreTerm>& Terms, const std::vector<FStoreGroup>& By,
			                                     const std::vector<FStoreAggregate>& Aggregates, const FStorePage& Page) override
			{
				if (!Page.Sets.empty() && CanRollUp(Aggregates))
				{
					if (std::optional<std::vector<std::vector<FVal>>> Rolled = RolledUpSets(Table, Terms, By, Aggregates, Page))
					{
						return std::move(*Rolled);
					}
				}
				FParams Params;
				const FSql Sql = FSearchText(Connection, Table, Terms, Params).Totals(By, Aggregates, Page);
				return LinesOf(Sql, Params, HoldTexts(By, Aggregates), By.size() + Aggregates.size() + (Page.Sets.empty() ? 0 : 1), Page); // with sets, the set's place first
			}

			// Whether the lines of a grouping may hold texts of any length: what is grouped by, or the least or most of one.
			static bool HoldTexts(const std::vector<FStoreGroup>& By, const std::vector<FStoreAggregate>& Aggregates)
			{
				const auto IsText = [](uint32_t Ftype) noexcept
				{ return Ftype == ST_F_CHAR || Ftype == ST_F_TEXT || Ftype == ST_F_HTML; };
				return std::ranges::any_of(By, IsText, &FStoreGroup::Ftype) || std::ranges::any_of(Aggregates, IsText, &FStoreAggregate::Ftype); // a count of texts is a number, and only read a little slower
			}

			// The lines of a grouping, read as they come: what they take is asked meanwhile, and of each piece before it is copied
			// (FStorePage::Held).
			std::vector<std::vector<FVal>> LinesOf(FSqlView Sql, const FParams& Params, bool bTexts, size_t Width, const FStorePage& Page)
			{
				const int Columns = NumberAs<int>(Width);
				std::vector<std::vector<FVal>> Out;
				FAnswerBytes Taken(Page);
				Statements.RunInPieces(Sql, Params, "working out totals", [&](const PGresult* Piece)
				{
					Taken.Expect(Piece);
					for (const int Row : RowNumbers(Piece))
					{
						std::vector<FVal>& Line = Out.emplace_back();
						Line.reserve(Width);
						for (int Column = 0; Column < Columns; ++Column)
						{
							Line.push_back(ValueAt(Piece, Row, Column));
						}
						Taken.Add(Line);
					}
				}, FPieces{.Rows = bTexts ? 1 : 1000});
				Taken.TellAll();
				return Out;
			}

			// Grouping sets from one statement over the finest groups, which PostgreSQL reads in parallel where GROUPING SETS
			// reads with one process; none when the finest groups are more than the lines asked for, as GROUPING SETS then
			// reads fewer.
			// review: the totals and their order are those of GROUPING SETS, but for the last digits of sums of doubles, and the
			// least and most of a text in a database made with another collation than Strata's own
			std::optional<std::vector<std::vector<FVal>>> RolledUpSets(const std::string& Table, const std::vector<FStoreTerm>& Terms, const std::vector<FStoreGroup>& By,
			                                                           const std::vector<FStoreAggregate>& Aggregates, const FStorePage& Page)
			{
				CheckSets(By, Page);
				uint64_t Used = 0;
				for (const uint64_t Set : Page.Sets)
				{
					Used |= Set;
				}
				std::vector<FStoreGroup> Finest;
				for (size_t Index = 0; Index < By.size(); ++Index)
				{
					if ((Used >> Index & 1U) != 0U)
					{
						Finest.push_back(By.at(Index));
					}
				}
				if (Finest.empty())
				{
					return std::nullopt; // the whole alone: one line either way
				}
				const std::vector<FStoreAggregate> Asked = FineTotals(Aggregates);
				FParams Params;
				const FSql Sql = FSearchText(Connection, Table, Terms, Params).FinestTotals(Finest, Asked, (Page.Limit != 0U) ? Page.Limit + 1 : 0);
				const std::vector<std::vector<FVal>> Fine = LinesOf(Sql, Params, HoldTexts(Finest, Asked), (Finest.size() * 2) + Asked.size(), Page);
				if ((Page.Limit != 0U) && Fine.size() > Page.Limit)
				{
					return std::nullopt;
				}
				return RollUp(Fine, Used, By.size(), Aggregates, Page);
			}

			int64_t Count(const std::string& Table, const std::vector<FStoreTerm>& Terms, uint32_t Most) override
			{
				FParams Params;
				const FSql Sql = FSearchText(Connection, Table, Terms, Params).Count(Most);
				FQueryResult const Result = Statements.RunPrepared(Sql, Params, "counting");
				return WholeNumber(PQgetvalue(Result.get(), 0, 0)).value_or(0);
			}

			FIdPairs Children(const std::string& Table, const std::string& Column, const std::vector<st_id>& Parents) override
			{
				if (Parents.empty())
				{
					return {};
				}
				const FSql ColumnText = Connection.QuotedName(Column);
				FParams Params;
				Params.AddIds(Parents);
				return PairsOf("SELECT " + ColumnText + ", id FROM " + Connection.QuotedName(Table) + " WHERE " + ColumnText + " = ANY($1::bigint[]) ORDER BY 1, 2", Params, "listing related records");
			}

			// ---- links ----

			FIdPairs RelRead(const FRelSpec& RelationTable, const std::vector<st_id>& FirstIds) override
			{
				if (FirstIds.empty())
				{
					return {};
				}
				const FSql FirstColumn = Connection.QuotedName(RelationTable.HolderColumn);
				const FSql SecondColumn = Connection.QuotedName(RelationTable.LinkedColumn);
				FParams Params;
				Params.AddIds(FirstIds);
				return PairsOf("SELECT " + FirstColumn + ", " + SecondColumn + " FROM " + Connection.QuotedName(RelationTable.Table) + " WHERE " + FirstColumn + " = ANY($1::bigint[]) ORDER BY 1, 2", Params, "reading links");
			}

			void RelAdd(const FRelSpec& RelationTable, st_id FirstId, const std::vector<st_id>& SecondIds, bool bCertain) override
			{
				if (SecondIds.empty())
				{
					return;
				}
				if (Held.IsInBatch() || bCertain) // untested: the links go at once or later, and are the same
				{
					Held.AddLinks(RelationTable, FirstId, SecondIds);
					return;
				}
				FParams Params;
				Params.Add(FVal::OfInt(FirstId));
				Params.AddIds(SecondIds);
				Statements.RunPrepared("INSERT INTO " + Connection.QuotedName(RelationTable.Table) + " (" + Connection.QuotedName(RelationTable.HolderColumn) + ", " + Connection.QuotedName(RelationTable.LinkedColumn) +
				                           ") SELECT $1::bigint, unnest($2::bigint[]) ON CONFLICT DO NOTHING",
				                       Params, "adding links");
			}

			void RelRemove(const FRelSpec& RelationTable, const std::vector<st_id>& FirstIds, const std::vector<st_id>* SecondIds) override
			{
				if (FirstIds.empty() || ((SecondIds != nullptr) && SecondIds->empty()))
				{
					return;
				}
				FParams Params;
				Params.AddIds(FirstIds);
				FSql Sql = "DELETE FROM " + Connection.QuotedName(RelationTable.Table) + " WHERE " + Connection.QuotedName(RelationTable.HolderColumn) + " = ANY($1::bigint[])";
				if (SecondIds != nullptr)
				{
					Params.AddIds(*SecondIds);
					Sql += " AND " + Connection.QuotedName(RelationTable.LinkedColumn) + " = ANY($2::bigint[])";
				}
				Statements.RunPrepared(Sql, Params, "removing links");
			}

			std::string Fingerprint() override
			{
				FQueryResult const Result = Statements.RunPrepared(FSql("SELECT ") + FSql(DatabaseFingerprintSql) + FSql("current_schema()"), FParams{}, "reading what tells the database apart");
				return PQntuples(Result.get()) == 1 ? PQgetvalue(Result.get(), 0, 0) : std::string();
			}

			std::string RunningSince() override
			{
				FQueryResult const Result = Statements.RunPrepared(FSql("SELECT ") + FSql(DatabaseRunningSql), FParams{}, "reading when PostgreSQL was started");
				return PQgetvalue(Result.get(), 0, 0);
			}

			bool KnowsUnicodeCapitals() override
			{
				FQueryResult const Result = Statements.RunPrepared("SELECT lower(U&'\\00C9') = U&'\\00E9'", FParams{}, "asking how capitals are told");
				return std::string_view(PQgetvalue(Result.get(), 0, 0)) == "t";
			}

			int64_t ClockMicros() override
			{
				FQueryResult const Result = Statements.RunPrepared("SELECT (extract(epoch FROM clock_timestamp()) * 1000000)::bigint", FParams{}, "reading the database's clock");
				return WholeNumber(PQgetvalue(Result.get(), 0, 0)).value_or(0);
			}

			// Read first, as it is there nearly always; servers that make it at once keep whichever came first.
			std::string KeptSecret(std::string_view Name) override
			{
				FParams Params;
				Params.Add(FVal::OfStr(std::string(Name)));
				// untested (always so): only spares the write of one that is there, which changes nothing
				if (FQueryResult const Kept = Statements.RunPrepared("SELECT value FROM strata_secret WHERE name = $1", Params, "reading a secret of the database"); PQntuples(Kept.get()) == 1)
				{
					return PQgetvalue(Kept.get(), 0, 0);
				}
				// Made on a connection of its own, so that it stays whatever becomes of the work this one is in.
				RequireMain("keeping a secret of the database");
				FParams Made = Params;
				Made.Add(FVal::OfStr(Crypto::Hex(Crypto::RandomBytes(32))));
				FPostgresStore Apart(Settings, SchemaName, false);
				Apart.Statements.RunPrepared("INSERT INTO strata_secret (name, value) VALUES ($1, $2) ON CONFLICT (name) DO NOTHING", Made, "keeping a secret of the database");
				FQueryResult const Kept = Statements.RunPrepared("SELECT value FROM strata_secret WHERE name = $1", Params, "reading a secret of the database");
				return PQgetvalue(Kept.get(), 0, 0);
			}

			// ---- the installed apps ----

			std::map<std::string, std::string> LoadAppBuilds() override
			{
				const FQueryResult Result = Statements.RunPrepared("SELECT name, build FROM strata_app_build", FParams{}, "reading the builds of the apps");
				std::map<std::string, std::string> Out;
				for (const int Row : RowNumbers(Result.get()))
				{
					Out.emplace(PQgetvalue(Result.get(), Row, 0), PQgetvalue(Result.get(), Row, 1));
				}
				return Out;
			}

			void KeepAppBuild(const std::string& App, const std::string& Build) override
			{
				FParams Params;
				Params.Add(FVal::OfStr(App));
				if (Build.empty())
				{
					Statements.RunPrepared("DELETE FROM strata_app_build WHERE name = $1", Params, "forgetting the build of an app");
					return;
				}
				Params.Add(FVal::OfStr(Build));
				Statements.RunPrepared("INSERT INTO strata_app_build (name, build) VALUES ($1, $2) ON CONFLICT (name) DO UPDATE SET build = EXCLUDED.build", Params,
				                       "noting the build of an app");
			}

			// ---- the servers of the database (src/swarm) ----

			// The lock keeps every change of the list out, and what it waited for is seen by the statement after it: the number is
			// higher than any there is. No sequence: one can fall behind the rows once a database was put in another's place.
			void JoinServers(const std::string& Mark) override
			{
				LimitIdling();
				Statements.RunStatement("LOCK TABLE strata_server IN SHARE ROW EXCLUSIVE MODE", "joining the servers");
				Statements.RunPrepared("INSERT INTO strata_server (number, mark, last_beat) SELECT COALESCE(max(number), 0) + 1, $1::text, clock_timestamp() FROM strata_server", ServerParams(Mark), "joining the servers");
			}
			bool BeatAsServer(const std::string& Mark) override
			{
				LimitIdling();
				return HasChanged(Statements.RunPrepared("UPDATE strata_server SET last_beat = clock_timestamp() WHERE mark = $1", ServerParams(Mark), "saying that the server lives"));
			}
			// review: that there are never two Doms, both told yes. Whoever was told yes holds its row, so nobody can take that out
			// before its transaction ends, and until then every other server sees a row before its own; none is ever added before one
			// that is there (JoinServers)
			bool HoldFirstPlace(const std::string& Mark) override
			{
				LimitIdling();
				return HasChanged(Statements.RunPrepared("UPDATE strata_server SET last_beat = clock_timestamp() WHERE mark = $1 AND number = (SELECT min(number) FROM strata_server)", ServerParams(Mark), "holding the first place"));
			}
			void RemoveSilentServers(int64_t Milliseconds) override
			{
				LimitIdling();
				FParams Params;
				Params.Add(FVal::OfInt(Milliseconds));
				Statements.RunPrepared("DELETE FROM strata_server WHERE number IN (SELECT number FROM strata_server WHERE abs(extract(epoch FROM clock_timestamp() - last_beat)) * 1000 > $1::bigint FOR UPDATE SKIP LOCKED)", Params, "taking out silent servers");
			}
			void LeaveServers(const std::string& Mark) override
			{
				LimitIdling();
				Statements.RunPrepared("DELETE FROM strata_server WHERE mark = $1", ServerParams(Mark), "leaving the servers");
			}

			// ---- the wrong passwords (src/login/LoginSlowdown.h) ----

			std::vector<FWrongKept> LoadWrongPasswords(const std::vector<FWrongKey>& Keys) override
			{
				FParams Params;
				Params.AddList(Keys.size(), [&](size_t Index)
				{ return FVal::OfStr(Keys.at(Index).Key); });
				const FQueryResult Result = Statements.RunPrepared("SELECT kept.wrong, kept.at, array_to_string(kept.under_way, ','), kept.starts FROM unnest($1::text[]) WITH ORDINALITY AS given (key, place) LEFT JOIN strata_wrong_password AS kept USING (key) ORDER BY place", Params, "reading the wrong passwords");
				std::vector<FWrongKept> Out;
				for (const int Row : RowNumbers(Result.get()))
				{
					FWrongKept& Kept = Out.emplace_back();
					ReadNumber(PQgetvalue(Result.get(), Row, 0), Kept.Wrong); // where nothing is kept there is no number to read, and it stays 0
					ReadNumber(PQgetvalue(Result.get(), Row, 1), Kept.At);
					Kept.UnderWay = MomentsIn(PQgetvalue(Result.get(), Row, 2));
					ReadNumber(PQgetvalue(Result.get(), Row, 3), Kept.Starts);
				}
				return Out;
			}
			// review: that no wrong password is lost when several servers count at once. It is one statement, and its sum goes by the row
			// as whoever was waited for left it (ON CONFLICT DO UPDATE); the sum is WrongLeft's
			void CountWrongPasswords(const std::vector<FWrongKey>& Keys) override
			{
				LimitIdling();
				FParams Params;
				Params.AddList(Keys.size(), [&](size_t Index)
				{ return FVal::OfStr(Keys.at(Index).Key); });
				for (double FWrongKey::* const Part : {&FWrongKey::At, &FWrongKey::PerSecond, &FWrongKey::Most})
				{
					Params.AddList(Keys.size(), [&](size_t Index)
					{ return OfFraction(Keys.at(Index).*Part); });
				}
				Statements.RunPrepared("WITH given AS (SELECT * FROM unnest($1::text[], $2::double precision[], $3::double precision[], $4::double precision[]) AS one (key, at, per_second, most)) "
				                       "INSERT INTO strata_wrong_password AS kept (key, wrong, at) SELECT key, 1, at FROM given ORDER BY key "
				                       "ON CONFLICT (key) DO UPDATE SET at = CASE WHEN kept.at - excluded.at > " +
				                           FSql::Fraction(WrongPasswordsLast) + " THEN excluded.at ELSE greatest(kept.at, excluded.at) END, (under_way, wrong) = (SELECT " +
				                           WithoutOne("kept.under_way", "given.at") + ", least(given.most, 1 + CASE WHEN abs(given.at - kept.at) > " +
				                           FSql::Fraction(WrongPasswordsLast) + " THEN 0 ELSE greatest(0, kept.wrong - greatest(0, given.at - kept.at) * given.per_second) END) FROM given WHERE given.key = excluded.key)",
				                       Params, "counting a wrong password");
			}
			void ForgetWrongPasswords(double Before) override
			{
				LimitIdling();
				FParams Params;
				Params.Add(OfFraction(Before));
				Statements.RunPrepared("DELETE FROM strata_wrong_password WHERE key IN (SELECT key FROM strata_wrong_password WHERE greatest(at, starts) < $1::double precision FOR UPDATE SKIP LOCKED)", Params, "forgetting old wrong passwords");
			}
			// One statement makes the row or holds the one that is there, so that it cannot go in between.
			void HoldWrongPasswords(const std::string& Key) override
			{
				LimitIdling();
				FParams Params;
				Params.Push(Key);
				Statements.RunPrepared("INSERT INTO strata_wrong_password AS kept (key, wrong, at) VALUES ($1, 0, 0) ON CONFLICT (key) DO UPDATE SET wrong = kept.wrong", Params, "holding the wrong passwords of a key");
			}
			void NoteAttempts(const std::string& Key, const std::vector<double>& UnderWay, double Starts) override
			{
				FParams Params;
				Params.Push(Key);
				Params.AddList(UnderWay.size(), [&](size_t Index)
				{ return OfFraction(UnderWay.at(Index)); });
				Params.Add(OfFraction(Starts));
				Statements.RunPrepared("UPDATE strata_wrong_password SET under_way = $2, starts = $3 WHERE key = $1", Params, "noting an attempt under way");
			}
			// review: that no end is lost when several attempts end at once: the row is held first, and what becomes of it goes by what
			// whoever was waited for left there
			void EndAttempt(const std::string& Key, double Started, bool bForget) override
			{
				LimitIdling();
				FParams Params;
				Params.Push(Key);
				Params.Push(bForget ? "true" : "false");
				Params.Add(OfFraction(Started));
				Statements.RunPrepared("WITH held AS MATERIALIZED (SELECT key, CASE WHEN $2::boolean THEN 0 ELSE wrong END AS wrong, " +
				                           WithoutOne("under_way", "$3::double precision") + " AS others FROM strata_wrong_password WHERE key = $1 FOR UPDATE), gone AS (DELETE FROM strata_wrong_password AS kept USING held WHERE kept.key = held.key AND cardinality(held.others) = 0 AND held.wrong = 0) UPDATE strata_wrong_password AS kept SET under_way = held.others, wrong = held.wrong FROM held WHERE kept.key = held.key AND (cardinality(held.others) > 0 OR held.wrong > 0)",
				                       Params, "ending an attempt under way");
			}
			std::vector<int64_t> ClassesTries(int64_t Since) override
			{
				FParams Params;
				Params.Add(FVal::OfInt(Since));
				const FQueryResult Result = Statements.RunPrepared("SELECT at FROM strata_classes_try WHERE at > $1::bigint ORDER BY at DESC LIMIT 100", Params, "reading when the classes were tried to be changed");
				std::vector<int64_t> Out;
				std::ranges::transform(RowNumbers(Result.get()), std::back_inserter(Out), [&](int Row)
				{ return WholeNumber(PQgetvalue(Result.get(), Row, 0)).value_or(0); });
				return Out;
			}
			void NoteClassesTry(int64_t At, int64_t Until) override
			{
				FParams Params;
				Params.Add(FVal::OfInt(At));
				Params.Add(FVal::OfInt(Until));
				Statements.RunPrepared("WITH gone AS (DELETE FROM strata_classes_try WHERE at <= $2::bigint) INSERT INTO strata_classes_try (at) VALUES ($1::bigint)", Params, "noting that the classes were tried to be changed");
			}
			std::vector<FFieldNote> LoadFieldNotes() override
			{
				const FQueryResult Result = Statements.RunPrepared("SELECT table_name, column_name, app, model, field, label, kind, detail, gone, rule FROM strata_field_note", FParams{},
				                                                   "reading what is known of the fields");
				std::vector<FFieldNote> Notes;
				for (const int Row : RowNumbers(Result.get()))
				{
					const auto Text = [&](int Column)
					{ return std::string(PQgetvalue(Result.get(), Row, Column)); };
					Notes.push_back({.Table = Text(0), .Column = Text(1), .App = Text(2), .Model = Text(3), .Field = Text(4), .Label = Text(5), .Kind = Text(6), .Detail = Text(7), .bGone = Text(8) == "t", .Rule = Text(9)});
				}
				std::ranges::stable_sort(Notes); // by the letters themselves, whatever the database's language orders by
				return Notes;
			}

			void KeepFieldNotes(const std::vector<FFieldNote>& Notes) override
			{
				Statements.RunStatement("DELETE FROM strata_field_note", "noting the fields");
				FParams Params;
				for (std::string FFieldNote::* const Part : {&FFieldNote::Table, &FFieldNote::Column, &FFieldNote::App, &FFieldNote::Model, &FFieldNote::Field, &FFieldNote::Label, &FFieldNote::Kind, &FFieldNote::Detail})
				{
					Params.AddList(Notes.size(), [&](size_t Index)
					{ return FVal::OfStr(Notes.at(Index).*Part); });
				}
				Params.AddList(Notes.size(), [&](size_t Index)
				{ return FVal::OfStr(std::string(Notes.at(Index).bGone ? "t" : "f")); });
				Params.AddList(Notes.size(), [&](size_t Index)
				{ return FVal::OfStr(Notes.at(Index).Rule); });
				Statements.RunPrepared("INSERT INTO strata_field_note (table_name, column_name, app, model, field, label, kind, detail, gone, rule) "
				                       "SELECT * FROM unnest($1::text[], $2::text[], $3::text[], $4::text[], $5::text[], $6::text[], $7::text[], $8::text[], $9::boolean[], $10::text[])",
				                       Params, "noting the fields");
			}

			std::vector<std::string> LoadApps() override
			{
				FQueryResult const Result = Statements.RunPrepared("SELECT name FROM strata_app ORDER BY name", FParams{}, "reading the installed apps");
				std::vector<std::string> Out;
				for (const int Row : RowNumbers(Result.get()))
				{
					Out.emplace_back(PQgetvalue(Result.get(), Row, 0));
				}
				return Out;
			}

			// Servers that open the same database at once each write the whole list: the lock makes them take turns, so the
			// second deletes what the first wrote and does not meet it half-written (a duplicate key, problem 388). Readers go on.
			void SaveApps(const std::set<std::string>& Apps) override
			{
				Statements.InTransaction([&]
				{
					Statements.RunStatement("LOCK TABLE strata_app IN EXCLUSIVE MODE", "recording the installed apps");
					Statements.RunStatement("DELETE FROM strata_app", "recording the installed apps");
					for (const std::string& AppName : Apps)
					{
						FParams Params;
						Params.Add(FVal::OfStr(AppName));
						Statements.RunPrepared("INSERT INTO strata_app (name) VALUES ($1)", Params, "recording the installed apps");
					}
				});
			}

		private:
			// Before anything of the list of servers or of the wrong passwords is held: PostgreSQL throws out whoever freezes while it holds it.
			void LimitIdling()
			{
				Limit("SELECT set_config('idle_in_transaction_session_timeout', $1, true)", ServersIdleAtMost());
			}
			static FParams ServerParams(const std::string& Mark)
			{
				FParams Params;
				Params.Add(FVal::OfStr(Mark));
				return Params;
			}
			static bool HasChanged(const FQueryResult& Result) noexcept
			{
				return std::string_view(PQcmdTuples(Result.get())) != "0";
			}

			FIdPairs PairsOf(FSqlView Sql, const FParams& Params, const char* Doing)
			{
				FIdPairs Out;
				Statements.RunInPieces(Sql, Params, Doing, [&](const PGresult* Piece)
				{ TakePairs(Piece, Out); }, OfIds);
				return Out;
			}

			// Adds the ids a search finds. Where the page asks what they take (FStorePage::Held) they are read a piece at a time, and
			// it is asked before room is made for more. What is held back has been sent, where it could be among them.
			void TakeFound(FSqlView Sql, const FParams& Params, const char* Doing, const FStorePage& Page, std::vector<st_id>& Out)
			{
				Statements.RunBesideHeld(Sql, Params, Doing, [&](const PGresult* Piece)
				{
					const size_t Needed = Out.size() + NumberAs<size_t>(PQntuples(Piece));
					if (Page.Held && Needed > Out.capacity())
					{
						const size_t Room = std::max(Needed, 2 * Out.capacity());
						Page.Held((Out.capacity() + Room) * sizeof(st_id)); // the old room and the new are both there while it grows
						Out.reserve(Room);
					}
					TakeIds(Piece, Out);
				}, OfIds);
			}

			// A page that starts at a record (or ends before it): the start's order keys first, then the records from there,
			// each side of where records without a first key stand read on its own, so that an index can take each.
			std::vector<st_id> SearchFrom(const std::string& Table, const std::vector<FStoreTerm>& Terms, const FStorePage& Page)
			{
				if (Page.Offset != 0U)
				{
					throw FError("a search that starts at a record skips none");
				}
				FParams KeyParams;
				const FQueryResult Keys = Statements.RunPrepared(FSearchText(Connection, Table, Terms, KeyParams).StartKeys(Page), KeyParams, "finding where a page starts");
				std::vector<st_id> Out;
				if (PQntuples(Keys.get()) == 0)
				{
					return Out; // the search does not find it
				}
				std::vector<FVal> Start;
				Start.reserve(NumberAs<size_t>(PQnfields(Keys.get())));
				for (int Column = 0; Column < PQnfields(Keys.get()); ++Column)
				{
					Start.push_back(ValueAt(Keys.get(), 0, Column));
				}
				for (const bool bOtherSide : {false, true})
				{
					if (bOtherSide && (!FSearchText::HasOtherSide(Page, Start) || ((Page.Limit != 0U) && Out.size() >= Page.Limit)))
					{
						break;
					}
					FStorePage Rest = Page;
					Rest.Limit = (Page.Limit != 0U) ? Page.Limit - NumberAs<uint32_t>(Out.size()) : 0;
					FParams Params;
					TakeFound(FSearchText(Connection, Table, Terms, Params).RecordsFrom(Rest, Start, bOtherSide), Params, "searching from a record", Page, Out);
				}
				if (Page.bBefore)
				{
					std::ranges::reverse(Out); // read backwards, from the start
				}
				return Out;
			}

			// A row that goes out by itself and gets its id from the table.
			st_id InsertNumbered(const std::string& Table, const FRow& Row)
			{
				FSql Sql = "INSERT INTO " + Connection.QuotedName(Table);
				FParams Params;
				if (Row.empty())
				{
					Sql += " DEFAULT VALUES";
				}
				else
				{
					FSql Names;
					FSql Marks;
					for (const auto& [Key, Value] : Row)
					{
						Params.Add(Value);
						Names += (Names.IsEmpty() ? FSql() : FSql(",")) + Connection.QuotedName(Key);
						Marks += (Marks.IsEmpty() ? FSql() : FSql(",")) + Params.LastPlace();
					}
					Sql += " (" + Names + ") VALUES (" + Marks + ")";
				}
				FQueryResult const Result = Statements.RunPrepared(Sql + " RETURNING id", Params, "inserting a record");
				return WholeNumber(PQgetvalue(Result.get(), 0, 0)).value_or(0);
			}

			// The 64-bit hash of the schema and the name is the lock: such a lock is the whole PostgreSQL database's, which may
			// hold several Stratas, one a schema. Two names with one hash only wait for each other, which is safe.
			// `bWait`: until it is free; else only if it is free now, which the answer says.
			// review: the lock's number has the schema in it, unlike that of builds before it: what an old and a new server do at once on one database
			FQueryResult KeepName(bool bWait, const std::string& Key)
			{
				RequireMain("keeping a name"); // it would be kept there, where nobody else asks for it
				FParams Params;
				Params.Add(FVal::OfStr(Key));
				return Statements.RunPrepared(bWait ? FSql("SELECT pg_advisory_xact_lock(hashtextextended(concat_ws(chr(31), current_schema(), $1::text), 0))")
				                                    : FSql("SELECT pg_try_advisory_xact_lock(hashtextextended(concat_ws(chr(31), current_schema(), $1::text), 0))"),
				                              Params, "keeping a name");
			}

			// Refuses what a database that is only read from would do as if it were the main one, where it means nothing.
			void RequireMain(const char* Doing)
			{
				if (bOnlyReads)
				{
					bWasRefused = true;
					throw FFault(std::string("only the main database can carry out ") + Doing);
				}
			}
			void NoteRefused() noexcept
			{
				bWasRefused = bWasRefused || (bOnlyReads && Connection.IsTransactionLost());
			}

			const std::string Settings, SchemaName; // kept to open further connections; never shown to anyone
			const bool bOnlyReads;
			// Of a database that is only read from: something was refused in this transaction. It cannot be kept then, also where an
			// app went back to a savepoint and on as if nothing were: the main one would have done it. And the next one knows no
			// statement any more: a change of the tables comes there later than this program lets go of its connections
			// (FConnections::NoteTablesGone), and what one of them knew from before would fail each time.
			bool bWasRefused = false;
			FPostgresConnection Connection;
			FColumnTypes Types{Connection};
			FHeldRows Held{Connection, Types};
			FRecordIds NewIds{Connection};
			FStatements Statements{Connection, Held};
			FPostgresSchema Schema{Connection, Statements, Types};
			FPostgresRules Rules{Connection, Statements};
		};

	} // namespace

	void EndServersIdleAfter(int Milliseconds) noexcept
	{
		ServersIdleAtMost() = Milliseconds;
	}

	std::unique_ptr<IStore> MakePostgresStore(const std::string& Conninfo, const std::string& Schema)
	{
		return std::make_unique<FPostgresStore>(Conninfo, Schema, true);
	}

	std::unique_ptr<IStore> MakePostgresReader(const std::string& Conninfo, const std::string& Schema)
	{
		// Of several addresses the library takes any, where it knows how to (16 or later); else the first that answers. Two seconds
		// for each address, and ten for a computer that went away without a word while a statement was sent to it: these never send
		// a COPY, and whoever gives up on one asks the main one. One that lives and whose PostgreSQL says nothing is given up after
		// thirty (FPostgresConnection::WaitForAnswer). A word in the environment that the main one has to take writing is not meant
		// for these.
		const char* const Any = PQlibVersion() >= 160000 ? " load_balance_hosts=random" : ""; // untested (always so; never so): with another version of the library
		// untested: the ten seconds (tcp_user_timeout) count only for a computer that is gone without a word, which a test has none of
		return std::make_unique<FPostgresStore>(Conninfo + " connect_timeout=2 tcp_user_timeout=10000 target_session_attrs=any" + Any, Schema, false, true);
	}

} // namespace Strata::Core
