// PostgreSQL storage through libpq, PostgreSQL's own client library: the statements that read and change records and
// their links. Every value travels as a statement parameter, never as SQL text. Beside it: the connection
// (PostgresConnection.h), rows held back to go out together (PostgresHeldRows.h), the tables themselves
// (PostgresSchema.h, PostgresRules.h), the text of searches (PostgresSearch.h) and reading answers (PostgresValues.h).
#include "storage/Store.h"

#include "basics/Crypto.h"
#include "basics/Text.h"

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

#include <unordered_map>
#include <algorithm>
#include <cstdlib>
#include <optional>

namespace Strata::Core
{

	namespace
	{

		class FPostgresStore final : public IStore
		{
		public:
			// `bFirst`: the connection that opens the database.
			FPostgresStore(const std::string& InSettings, const std::string& InSchemaName, bool bFirst)
				: Settings(InSettings), SchemaName(InSchemaName), Connection(InSettings, InSchemaName, bFirst)
			{
			}

			std::unique_ptr<IStore> Connect() override
			{
				return std::make_unique<FPostgresStore>(Settings, SchemaName, false);
			}
			void Begin() override
			{
				Connection.Begin();
			}
			void LimitTime(int Milliseconds) override
			{
				FParams Params;
				Params.Add(FVal::OfStr(std::to_string(Milliseconds)));
				// speed: a journey of its own each transaction of a request; it could go with the BEGIN as a prepared statement
				Connection.RunPrepared("SELECT set_config('statement_timeout', $1, true)", Params, "limiting the time of the request");
			}
			void Commit() override
			{
				Held.Send();
				// After a failed statement PostgreSQL answers COMMIT by quietly rolling back; say so instead.
				if (Connection.IsTransactionLost())
				{
					Rollback();
					throw FError("the changes were not saved: an earlier database error had already ended this transaction");
				}
				NewIds.Forget();
				Connection.RunStatement("COMMIT", "saving the changes");
				Held.EndTransaction(); // a batch begun in it does not go on in the next one, which may be somebody else's
			}
			void Rollback() override
			{
				Held.EndTransaction();
				NewIds.Forget();
				Connection.TryStatement("ROLLBACK");
			}
			void Savepoint(const std::string& Name) override
			{
				Statements.RunStatement("SAVEPOINT " + Connection.QuotedName(Name), "setting a savepoint");
			}
			void RollbackTo(const std::string& Name) override
			{
				Held.Forget(); // setting the savepoint sent what was held before it: the rest goes with it
				Connection.RunStatement("ROLLBACK TO SAVEPOINT " + Connection.QuotedName(Name), "going back to a savepoint");
			}
			void Release(const std::string& Name) override
			{
				// What is held goes out first: if the database refuses any of it, that is said to the step that made it.
				Statements.RunStatement("RELEASE SAVEPOINT " + Connection.QuotedName(Name), "ending a savepoint");
			}
			bool Alive() override
			{
				return PQresultStatus(Connection.TryStatement("SELECT 1").get()) == PGRES_TUPLES_OK; // untested (never so): a new connection every time would only take longer
			}
			bool Reusable() override
			{
				return Connection.IsIdle();
			}
			std::string ChangesNoted() override
			{
				return Connection.ChangesNoted();
			}
			void BeginBatch() override
			{
				Held.BeginBatch();
			}
			void EndBatch(bool bKeep) override
			{
				Held.EndBatch(bKeep);
			}

			// ---- the tables ----

			std::vector<FMovedColumn> EnsureTable(const std::string& Table, const std::vector<FColumnSpec>& ColumnList) override
			{
				return Schema.EnsureTable(Table, ColumnList);
			}
			void NoteMovesDone(const std::vector<FMovedColumn>& Moved) override
			{
				Schema.NoteMovesDone(Moved);
			}

			void DeleteStored(const FStoredParts& Parts) override
			{
				Schema.DeleteStored(Parts);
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
			std::vector<FStoreConstraint> EnsureConstraints(const std::string& Table, const std::vector<FStoreConstraint>& List) override
			{
				return Rules.Ensure(Table, List);
			}

			// ---- changing records ----

			st_id Insert(const std::string& Table, const FRow& Row, const FInsertHint& Hint) override
			{
				if ((Held.IsInBatch() || Hint.bCertain) && !Row.empty()) // untested (never so; without "Held.IsInBatch()"; without "Hint.bCertain"; without "!Row.empty()"): the row then goes by the other way, at another speed
				{
					const st_id Id = NewIds.Next(Table);
					Held.AddRow(Table, Id, Row, Hint.Links);
					return Id;
				}
				if (NewIds.HasSpare(Table))
				{ // ids were taken ahead: the next one of those, so that they rise in the order of creation
					const st_id Id = NewIds.Next(Table);
					InsertAt(Table, Id, Row);
					return Id;
				}
				return InsertNumbered(Table, Row);
			}

			void InsertAt(const std::string& Table, st_id Id, const FRow& Row) override
			{
				FParams Params;
				Params.Add(FVal::OfInt(Id));
				FSql Names = "id", Marks = "$1";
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
					if (!Held.ChangeRow(Table, Ids[Index], Columns, Rows[Index])) // untested (always so): it is then sent as well, with the same values
					{
						Sent.push_back(Ids[Index]);
						SentRows.push_back(Rows[Index]);
					}
				}
				if (Held.HasRows() && Sent.size() < Ids.size()) // untested (never so): those that wait are then sent and changed there, which is only slower
				{
					return UpdateRows(Table, Columns, Sent, SentRows);
				}
				FParams Params;
				Params.AddIds(Ids);
				FSql Sets, Names = "id", Arrays = "$1::bigint[]";
				for (size_t Column = 0; Column < Columns.size(); ++Column)
				{
					const FSql Alias = "c" + FSql::Number(static_cast<int64_t>(Column));
					Params.AddColumn(Rows, 0, Rows.size(), Column);
					Sets += (Sets.IsEmpty() ? FSql() : FSql(", ")) + Connection.QuotedName(Columns[Column]) + " = v." + Alias + Types.CastTo(Table, Columns[Column]);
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

			int64_t TakeFromCounter(const std::string& Name) override
			{
				FParams Params;
				Params.Add(FVal::OfStr(Name));
				const FSql Take = FSql("SELECT nextval(c.oid::regclass) ") + FSql(CounterOf);
				FQueryResult Taken = Statements.RunPrepared(Take, Params, "taking from a counter");
				if (PQntuples(Taken.get()) == 0)
				{ // made on a connection of its own, committed at once: made in this transaction, anybody else who wants the
					// same counter would wait until it ends
					const FQueryResult SchemaNow = Statements.RunPrepared("SELECT current_schema()", FParams(), "making a counter");
					const FSql Where = Connection.QuotedName(PQgetvalue(SchemaNow.get(), 0, 0)) + "." + Connection.QuotedName(Name);
					const std::unique_ptr<IStore> Side = Connect();
					static_cast<FPostgresStore&>(*Side).MakeCounter(Where);
					Taken = Statements.RunPrepared(Take, Params, "taking from a counter");
				}
				if (PQntuples(Taken.get()) == 0)
				{
					throw FFault("a counter that was made is not there"); // untested (never so): only if somebody removed it at that moment
				}
				return WholeNumber(PQgetvalue(Taken.get(), 0, 0)).value_or(0);
			}

			// Makes a counter outside any transaction, at `Where` (its schema and name, quoted); one made by another at the
			// same moment is taken as it is.
			void MakeCounter(const FSql& Where)
			{
				try
				{
					Statements.RunStatement("CREATE SEQUENCE IF NOT EXISTS " + Where + " MINVALUE 0 START 0", "making a counter");
				}
				catch (const FError&) // untested: only when two make the same counter at the same moment
				{
				}
			}

			int64_t CounterTaken(const std::string& Name) override
			{
				FParams Params;
				Params.Add(FVal::OfStr(Name));
				const FQueryResult Got = Statements.RunPrepared("SELECT COALESCE(last_value + 1, 0) FROM pg_sequences WHERE schemaname = current_schema() AND sequencename = $1::text", Params, "reading a counter");
				return PQntuples(Got.get()) == 0 ? 0 : WholeNumber(PQgetvalue(Got.get(), 0, 0)).value_or(0);
			}

			// Started again, not dropped: taken back with the transaction, and whoever takes from it meanwhile waits for the
			// commit; dropped, another connection would still find the old one and not make it again.
			void ForgetCounter(const std::string& Name) override
			{
				FParams Params;
				Params.Add(FVal::OfStr(Name));
				if (PQntuples(Statements.RunPrepared(FSql("SELECT 1 ") + FSql(CounterOf), Params, "looking for a counter").get()) > 0)
				{
					Statements.RunStatement("ALTER SEQUENCE " + Connection.QuotedName(Name) + " RESTART", "starting a counter again");
				}
			}

			void LockRow(const std::string& Table, st_id Id) override
			{
				FParams Params;
				Params.Add(FVal::OfInt(Id));
				// Rows that only refer to this one can still be added by others ("no key").
				Statements.RunPrepared("SELECT id FROM " + Connection.QuotedName(Table) + " WHERE id = $1::bigint FOR NO KEY UPDATE", Params, "locking a record");
			}

			void LockKey(const std::string& Key) override
			{
				FParams Params;
				Params.Add(FVal::OfStr(Key));
				// The name's 64-bit hash is the lock: two names with one hash only wait for each other, which is safe.
				Statements.RunPrepared("SELECT pg_advisory_xact_lock(hashtextextended($1::text, 0))", Params, "keeping a name");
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
				const FSql Whole = "(own.now + ((seen.stamp_now - (own.now & 4294967295) + 6442450944) % 4294967296) - 2147483648)";
				const FSql Sql = "SELECT seen.id FROM (SELECT t.id, t.xmin::text::bigint AS stamp_now, known.stamp FROM " + Connection.QuotedName(Table) +
				                 " t JOIN unnest($1::bigint[], $2::bigint[]) AS known(id, stamp) ON t.id = known.id ORDER BY t.id FOR NO KEY UPDATE OF t) seen,"
				                 " (SELECT pg_current_xact_id()::text::bigint AS now) own WHERE CASE WHEN seen.stamp_now = seen.stamp THEN true"
				                 " ELSE COALESCE(pg_xact_status(" +
				                 Whole + "::text::xid8) = 'in progress', false) END";
				std::vector<st_id> Unchanged, Others;
				TakeIds(Statements.RunPrepared(Sql, Params, "locking records", true), Unchanged);
				std::ranges::sort(Unchanged); // untested: PostgreSQL gives them in id order already, which SQL does not promise of the outer query
				std::ranges::copy_if(Ids, std::back_inserter(Others), [&](st_id Id)
				{ return !std::ranges::binary_search(Unchanged, Id); });
				return Others;
			}

			std::optional<int64_t> Increment(const std::string& Table, const std::string& Column, st_id Id, int64_t By, std::optional<int64_t> Lowest) override
			{
				const FSql ColumnText = Connection.QuotedName(Column), Sum = "COALESCE(" + ColumnText + ", 0) + $1::bigint";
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
				FQueryResult Result = Statements.RunPrepared("UPDATE " + Connection.QuotedName(Table) + " SET " + ColumnText + " = " + Sum + " WHERE id = $2::bigint" + Limit + " RETURNING " + ColumnText + " - $1::bigint", Params,
				                                             "taking the next number");
				if (PQntuples(Result.get()) == 1)
				{
					return std::strtoll(PQgetvalue(Result.get(), 0, 0), nullptr, 10);
				}
				if (!Lowest || Read(Table, {Id}, {})[0].empty()) // untested: without a limit only a row that is not there changes nothing; nothing is ever given back then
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
				{
					FVal Amount;
					Amount.Type = ST_FLOAT;
					Amount.FloatValue = Amounts[Index];
					return Amount;
				});
				// A column with decimals kept is numeric and rounds as RoundDigits does (halves away from zero); one without is
				// double precision, and adds as the memory store does.
				const FSql ColumnText = Connection.QuotedName(Column), Name = Connection.QuotedName(Table), Sum = "COALESCE(taken.was, 0) + given.amount";
				const FSql Kept = Digits >= 0 ? FSql("round(") + Sum + ", " + FSql::Number(Digits) + ")" : Sum;
				// The rows are taken in the order of their ids first, then added to: two who add to the same rows never wait for
				// each other. What each held is read under the lock, so nothing another added meanwhile is lost.
				const FSql Sql = "WITH taken AS (SELECT t.id, t." + ColumnText + " AS was FROM " + Name + " t WHERE t.id = ANY($1::bigint[]) ORDER BY t.id FOR NO KEY UPDATE OF t) UPDATE " + Name +
				                 " t SET " + ColumnText + " = " + Kept + " FROM taken JOIN unnest($1::bigint[], $2::" + (Digits >= 0 ? FSql("numeric") : FSql("float8")) +
				                 "[]) AS given(id, amount) ON given.id = taken.id WHERE t.id = taken.id AND (SELECT count(*) FROM taken) = cardinality($1::bigint[]) RETURNING t.id, taken.was";
				const FQueryResult Result = Statements.RunPrepared(Sql, Params, "adding to numbers", true);
				std::unordered_map<st_id, FVal> Was;
				for (int Row = 0, RowCount = PQntuples(Result.get()); Row < RowCount; ++Row)
				{
					Was.emplace(IdAt(Result, Row), ValueAt(Result.get(), Row, 1));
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
				FQueryResult Result = Statements.RunPrepared(Sql, Params, "searching", true);
				const int RowCount = PQntuples(Result.get());
				Ids.clear();
				Rows.clear();
				Ids.reserve(static_cast<size_t>(RowCount));
				Rows.reserve(static_cast<size_t>(RowCount));
				for (int Row = 0; Row < RowCount; ++Row)
				{
					Ids.push_back(IdAt(Result, Row));
					std::vector<FVal> Line;
					Line.reserve(ColumnList.size());
					for (size_t Column = 0; Column < ColumnList.size(); ++Column)
					{
						Line.push_back(ValueAt(Result.get(), Row, static_cast<int>(Column + 1)));
					}
					Rows.push_back(std::move(Line));
				}
			}

			std::vector<std::vector<FVal>> Read(const std::string& Table, const std::vector<st_id>& Ids,
			                                    const std::vector<std::string>& ColumnList) override
			{
				std::vector<std::vector<FVal>> Out(Ids.size());
				if (Ids.empty())
				{
					return Out;
				}
				FSql Sql = "SELECT id";
				for (const std::string& Column : ColumnList)
				{
					Sql += "," + Connection.QuotedName(Column);
				}
				FParams Params;
				Params.AddIds(Ids);
				FQueryResult Result = Statements.RunPrepared(Sql + " FROM " + Connection.QuotedName(Table) + " WHERE id = ANY($1::bigint[])", Params, "reading records", true);

				// speed: each row is built as a vector of its own, to be copied into the cache's columns
				// after. Filling the columns straight from the answer would save an allocation or two per
				// row: this is the path of every read in a loop.
				std::vector<std::pair<st_id, size_t>> Where; // in the order of the ids; an id may be asked for more than once
				Where.reserve(Ids.size());
				for (size_t Index = 0; Index < Ids.size(); ++Index)
				{
					Where.emplace_back(Ids[Index], Index);
				}
				std::sort(Where.begin(), Where.end());
				for (int Row = 0, RowCount = PQntuples(Result.get()); Row < RowCount; ++Row)
				{
					const st_id Id = IdAt(Result, Row);
					for (auto At = std::lower_bound(Where.begin(), Where.end(), std::pair(Id, size_t(0))); At != Where.end() && At->first == Id; ++At)
					{
						const size_t Index = At->second;
						Out[Index].reserve(std::max<size_t>(ColumnList.size(), 1));
						for (size_t Count = 0; Count < ColumnList.size(); ++Count)
						{
							Out[Index].push_back(ValueAt(Result.get(), Row, static_cast<int>(Count + 1)));
						}
						if (ColumnList.empty())
						{
							Out[Index].push_back(FVal{});
						}
					}
				}
				return Out;
			}

			std::vector<st_id> Search(const std::string& Table, const std::vector<FStoreTerm>& Terms, const FStorePage& Page) override
			{
				if (Page.From)
				{
					return SearchFrom(Table, Terms, Page);
				}
				if (Page.bBefore && Page.Offset)
				{
					throw FError("a search that ends where the records do skips none");
				}
				FParams Params;
				const FSql Sql = FSearchText(Connection, Table, Terms, Params).Records(Page, {}); // the last page: every key turned
				std::vector<st_id> Out;
				TakeIds(Statements.RunPrepared(Sql, Params, "searching", true), Out);
				if (Page.bBefore)
				{
					std::reverse(Out.begin(), Out.end()); // read backwards, from the end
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
				FQueryResult Result = Statements.RunPrepared(Sql, Params, "working out totals");
				const int Width = static_cast<int>(By.size() + Aggregates.size() + (Page.Sets.empty() ? 0 : 1)); // with sets, the set's place first
				std::vector<std::vector<FVal>> Out;
				for (int Row = 0, RowCount = PQntuples(Result.get()); Row < RowCount; ++Row)
				{
					std::vector<FVal> Line;
					for (int Column = 0; Column < Width; ++Column)
					{
						Line.push_back(ValueAt(Result.get(), Row, Column));
					}
					Out.push_back(std::move(Line));
				}
				return Out;
			}

			// Grouping sets from one statement over the finest groups, which PostgreSQL reads in parallel where GROUPING SETS
			// reads with one process; none when the finest groups are more than the lines asked for, as GROUPING SETS then
			// reads fewer.
			// review: that the added-up totals and their order are those of GROUPING SETS for every kind of grouping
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
					if (Used >> Index & 1)
					{
						Finest.push_back(By[Index]);
					}
				}
				if (Finest.empty())
				{
					return std::nullopt; // the whole alone: one line either way
				}
				const std::vector<FStoreAggregate> Asked = FineTotals(Aggregates);
				FParams Params;
				const FSql Sql = FSearchText(Connection, Table, Terms, Params).FinestTotals(Finest, Asked, Page.Limit ? Page.Limit + 1 : 0);
				FQueryResult Result = Statements.RunPrepared(Sql, Params, "working out totals");
				const int Rows = PQntuples(Result.get()), Width = static_cast<int>(Finest.size() * 2 + Asked.size());
				if (Page.Limit && Rows > static_cast<int>(Page.Limit))
				{
					return std::nullopt;
				}
				std::vector<std::vector<FVal>> Fine(static_cast<size_t>(Rows));
				for (int Row = 0; Row < Rows; ++Row)
				{
					for (int Column = 0; Column < Width; ++Column)
					{
						Fine[static_cast<size_t>(Row)].push_back(ValueAt(Result.get(), Row, Column));
					}
				}
				return RollUp(Fine, Used, By.size(), Aggregates, Page.Sets, Page.Limit);
			}

			int64_t Count(const std::string& Table, const std::vector<FStoreTerm>& Terms, uint32_t Most) override
			{
				FParams Params;
				const FSql Sql = FSearchText(Connection, Table, Terms, Params).Count(Most);
				FQueryResult Result = Statements.RunPrepared(Sql, Params, "counting");
				return std::strtoll(PQgetvalue(Result.get(), 0, 0), nullptr, 10);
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
				return ReadPairs(Statements.RunPrepared("SELECT " + ColumnText + ", id FROM " + Connection.QuotedName(Table) + " WHERE " + ColumnText + " = ANY($1::bigint[]) ORDER BY 1, 2", Params,
				                                        "listing related records", true));
			}

			// ---- links ----

			FIdPairs RelRead(const FRelSpec& RelationTable, const std::vector<st_id>& FirstIds) override
			{
				if (FirstIds.empty())
				{
					return {};
				}
				const FSql FirstColumn = Connection.QuotedName(RelationTable.HolderColumn), SecondColumn = Connection.QuotedName(RelationTable.LinkedColumn);
				FParams Params;
				Params.AddIds(FirstIds);
				return ReadPairs(Statements.RunPrepared("SELECT " + FirstColumn + ", " + SecondColumn + " FROM " + Connection.QuotedName(RelationTable.Table) + " WHERE " + FirstColumn + " = ANY($1::bigint[]) ORDER BY 1, 2", Params,
				                                        "reading links", true));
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
				if (FirstIds.empty() || (SecondIds && SecondIds->empty()))
				{
					return;
				}
				FParams Params;
				Params.AddIds(FirstIds);
				FSql Sql = "DELETE FROM " + Connection.QuotedName(RelationTable.Table) + " WHERE " + Connection.QuotedName(RelationTable.HolderColumn) + " = ANY($1::bigint[])";
				if (SecondIds)
				{
					Params.AddIds(*SecondIds);
					Sql += " AND " + Connection.QuotedName(RelationTable.LinkedColumn) + " = ANY($2::bigint[])";
				}
				Statements.RunPrepared(Sql, Params, "removing links");
			}

			std::string Fingerprint() override
			{
				FQueryResult Result = Statements.RunPrepared(FSql("SELECT ") + FSql(DatabaseFingerprintSql) + FSql("current_schema()"), FParams{}, "reading what tells the database apart");
				return PQntuples(Result.get()) == 1 ? PQgetvalue(Result.get(), 0, 0) : std::string();
			}

			int64_t ClockMicros() override
			{
				FQueryResult Result = Statements.RunPrepared("SELECT (extract(epoch FROM clock_timestamp()) * 1000000)::bigint", FParams{}, "reading the database's clock");
				return std::strtoll(PQgetvalue(Result.get(), 0, 0), nullptr, 10);
			}

			// Read first, as it is there nearly always; servers that make it at once keep whichever came first.
			std::string KeptSecret(std::string_view Name) override
			{
				FParams Params;
				Params.Add(FVal::OfStr(std::string(Name)));
				// untested (always so): only spares the write of one that is there, which changes nothing
				if (FQueryResult Kept = Statements.RunPrepared("SELECT value FROM strata_secret WHERE name = $1", Params, "reading a secret of the database"); PQntuples(Kept.get()) == 1)
				{
					return PQgetvalue(Kept.get(), 0, 0);
				}
				// Made on a connection of its own, so that it stays whatever becomes of the work this one is in.
				FParams Made = Params;
				Made.Add(FVal::OfStr(Crypto::Hex(Crypto::RandomBytes(32))));
				FPostgresStore Apart(Settings, SchemaName, false);
				Apart.Statements.RunPrepared("INSERT INTO strata_secret (name, value) VALUES ($1, $2) ON CONFLICT (name) DO NOTHING", Made, "keeping a secret of the database");
				FQueryResult Kept = Statements.RunPrepared("SELECT value FROM strata_secret WHERE name = $1", Params, "reading a secret of the database");
				return PQgetvalue(Kept.get(), 0, 0);
			}

			// ---- the installed apps ----

			std::vector<std::string> LoadApps() override
			{
				FQueryResult Result = Statements.RunPrepared("SELECT name FROM strata_app ORDER BY name", FParams{}, "reading the installed apps");
				std::vector<std::string> Out;
				for (int Row = 0, RowCount = PQntuples(Result.get()); Row < RowCount; ++Row)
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
			static void TakeIds(const FQueryResult& Result, std::vector<st_id>& Out)
			{
				for (int Row = 0, RowCount = PQntuples(Result.get()); Row < RowCount; ++Row)
				{
					Out.push_back(IdAt(Result, Row));
				}
			}

			// A page that starts at a record (or ends before it): the start's order keys first, then the records from there,
			// each side of where records without a first key stand read on its own, so that an index can take each.
			std::vector<st_id> SearchFrom(const std::string& Table, const std::vector<FStoreTerm>& Terms, const FStorePage& Page)
			{
				if (Page.Offset)
				{
					throw FError("a search that starts at a record skips none");
				}
				FParams KeyParams;
				const FQueryResult Keys = Statements.RunPrepared(FSearchText(Connection, Table, Terms, KeyParams).StartKeys(Page), KeyParams, "finding where a page starts");
				std::vector<st_id> Out;
				if (!PQntuples(Keys.get()))
				{
					return Out; // the search does not find it
				}
				std::vector<FVal> Start;
				for (int Column = 0; Column < PQnfields(Keys.get()); ++Column)
				{
					Start.push_back(ValueAt(Keys.get(), 0, Column));
				}
				for (const bool bOtherSide : {false, true})
				{
					if (bOtherSide && (!FSearchText::HasOtherSide(Page, Start) || (Page.Limit && Out.size() >= Page.Limit)))
					{
						break;
					}
					FStorePage Rest = Page;
					Rest.Limit = Page.Limit ? Page.Limit - static_cast<uint32_t>(Out.size()) : 0;
					FParams Params;
					TakeIds(Statements.RunPrepared(FSearchText(Connection, Table, Terms, Params).RecordsFrom(Rest, Start, bOtherSide), Params, "searching from a record", true), Out);
				}
				if (Page.bBefore)
				{
					std::reverse(Out.begin(), Out.end()); // read backwards, from the start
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
					FSql Names, Marks;
					for (const auto& [Key, Value] : Row)
					{
						Params.Add(Value);
						Names += (Names.IsEmpty() ? FSql() : FSql(",")) + Connection.QuotedName(Key);
						Marks += (Marks.IsEmpty() ? FSql() : FSql(",")) + Params.LastPlace();
					}
					Sql += " (" + Names + ") VALUES (" + Marks + ")";
				}
				FQueryResult Result = Statements.RunPrepared(Sql + " RETURNING id", Params, "inserting a record");
				return std::strtoll(PQgetvalue(Result.get(), 0, 0), nullptr, 10);
			}

			const std::string Settings, SchemaName; // kept to open further connections; never shown to anyone
			FPostgresConnection Connection;
			FColumnTypes Types{Connection};
			FHeldRows Held{Connection, Types};
			FRecordIds NewIds{Connection};
			FStatements Statements{Connection, Held};
			FPostgresSchema Schema{Connection, Statements, Types};
			FPostgresRules Rules{Connection, Statements};
		};

	} // namespace

	std::unique_ptr<IStore> MakePostgresStore(const std::string& Conninfo, const std::string& Schema)
	{
		return std::make_unique<FPostgresStore>(Conninfo, Schema, true);
	}

} // namespace Strata::Core
