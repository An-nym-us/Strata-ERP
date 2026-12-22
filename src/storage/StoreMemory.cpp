// An in-memory implementation of the storage interface, for tests and
// experiments. Every connection shares one set of tables. A transaction here
// can be rolled back, but it is not isolated: other connections see changes
// before they are committed. Its parts: the tables and searching them (MemoryTables.h), their rules (MemoryRules.h),
// groups and totals (MemoryGrouping.h), and taking changes back (MemoryTransaction.h).
#include "basics/Crypto.h"
#include "storage/MemoryGrouping.h"
#include "storage/MemoryRules.h"
#include "storage/MemoryTables.h"
#include "storage/MemoryTransaction.h"
#include "storage/Store.h"

#include <algorithm>
#include <chrono>
#include <map>
#include <mutex>

namespace Strata::Core
{

	namespace
	{

		// What every connection shares.
		struct FSharedMemory
		{
			std::mutex Mutex; // held for the length of every request; the parts below do not lock by themselves
			FMemoryTables Tables;
			FMemoryRules Rules;
			FMemoryRowLocks RowLocks;
			std::map<std::string, int64_t> Counters;                 // how many each has given out, apart from every transaction
			int64_t LastStamp = 0;                                   // of RowStampColumn
			std::vector<std::string> Apps;                           // the installed apps, as SaveApps last gave them
			std::map<std::string, std::string, std::less<>> Secrets; // KeptSecret's
			const std::string Fingerprint = "memory " + Crypto::Hex(Crypto::RandomBytes(16));
		};

		class FMemoryStore final : public IStore
		{
		public:
			explicit FMemoryStore(std::shared_ptr<FSharedMemory> InShared)
				: Shared(std::move(InShared))
			{
			}
			~FMemoryStore() override
			{
				Rollback();
			}
			FMemoryStore(const FMemoryStore&) = delete;
			FMemoryStore& operator=(const FMemoryStore&) = delete;

			std::unique_ptr<IStore> Connect() override
			{
				return std::make_unique<FMemoryStore>(Shared);
			}
			std::string Fingerprint() override
			{
				return Shared->Fingerprint;
			}
			int64_t ClockMicros() override
			{
				return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
			}
			std::string KeptSecret(std::string_view Name) override
			{
				const std::lock_guard Lock(Shared->Mutex);
				const auto Found = Shared->Secrets.find(Name);
				return Found != Shared->Secrets.end() ? Found->second : Shared->Secrets.emplace(Name, Crypto::Hex(Crypto::RandomBytes(32))).first->second;
			}
			std::vector<std::string> LoadApps() override
			{
				const std::lock_guard Lock(Shared->Mutex);
				return Shared->Apps;
			}
			void SaveApps(const std::set<std::string>& Apps) override
			{
				const std::lock_guard Lock(Shared->Mutex);
				Shared->Apps.assign(Apps.begin(), Apps.end());
			}

			void Begin() override
			{
				Undo.Begin();
			}
			void Commit() override
			{
				const std::lock_guard Lock(Shared->Mutex);
				EndTransaction();
			}
			void Rollback() override
			{
				const std::lock_guard Lock(Shared->Mutex);
				Undo.TakeBackAll(Shared->Tables);
				EndTransaction();
			}
			int64_t TakeFromCounter(const std::string& Name) override
			{
				const std::lock_guard Lock(Shared->Mutex);
				return Shared->Counters[Name]++;
			}
			int64_t CounterTaken(const std::string& Name) override
			{
				const std::lock_guard Lock(Shared->Mutex);
				const auto Found = Shared->Counters.find(Name);
				return Found == Shared->Counters.end() ? 0 : Found->second;
			}
			void ForgetCounter(const std::string& Name) override
			{ // untested (always so): at once, where PostgreSQL waits for the commit; only a transaction taken back tells them apart
				const std::lock_guard Lock(Shared->Mutex);
				Shared->Counters.erase(Name);
			}
			void LockRow(const std::string& Table, st_id Id) override
			{
				std::unique_lock Lock(Shared->Mutex);
				Shared->RowLocks.Take(Lock, Table, Id, this);
			}
			void LockKey(const std::string& Key) override
			{
				std::unique_lock Lock(Shared->Mutex);
				Shared->RowLocks.Take(Lock, "a key: " + Key, 0, this); // no table's name has a space in it
			}
			std::vector<st_id> LockUnchanged(const std::string& Table, const std::vector<st_id>& Ids, const std::vector<int64_t>& Stamps) override
			{
				std::unique_lock Lock(Shared->Mutex);
				std::map<st_id, int64_t> Read; // in the order of the ids, as the rows are taken
				for (size_t Index = 0; Index < Ids.size(); ++Index)
				{
					Read.emplace(Ids[Index], Stamps[Index]);
				}
				std::set<st_id> Changed;
				for (const auto& [Id, Stamp] : Read)
				{
					KeepRows(Lock, Table, {Id}); // the row is looked at after the wait: as the one waited for left it
					const FMemoryTable& TableData = Shared->Tables.Table(Table);
					const auto Row = TableData.Rows.find(Id);
					const int64_t Now = Row == TableData.Rows.end() ? 0 : Row->second.at(RowStampColumn).IntValue; // 0: gone, and no stamp
					if (Now != Stamp && !OwnStamps.contains(Now))
					{
						Changed.insert(Id);
					}
				}
				std::vector<st_id> Others;
				std::ranges::copy_if(Ids, std::back_inserter(Others), [&](st_id Id)
				{ return Changed.contains(Id); });
				return Others;
			}
			void Savepoint(const std::string& Name) override
			{
				Undo.Savepoint(Name);
			}
			void RollbackTo(const std::string& Name) override
			{
				const std::lock_guard Lock(Shared->Mutex);
				Undo.TakeBackTo(Name, Shared->Tables);
			}
			void Release(const std::string& Name) override
			{
				Undo.Release(Name);
			}

			std::vector<FMovedColumn> EnsureTable(const std::string& Table, const std::vector<FColumnSpec>& ColumnList) override
			{
				const std::lock_guard Lock(Shared->Mutex);
				std::vector<FMovedColumn> Moved;
				for (const FColumnSpec& Column : ColumnList)
				{
					for (const std::string& Former : Column.Formerly)
					{
						if (Shared->Tables.MovesDone().count({Table, Former, Column.Name}))
						{ // the new column is the one in use: the old is only to be taken away
							Moved.push_back({Table, Former, Column.Name, true});
							break;
						}
						bool bThere = false;
						for (auto& [Id, Row] : Shared->Tables.Table(Table).Rows)
						{
							if (const auto Value = Row.find(Former); Value != Row.end())
							{
								const FVal Copy = Value->second;
								Row[Column.Name] = Copy;
								bThere = true;
							}
						}
						if (bThere)
						{
							Moved.push_back({Table, Former, Column.Name});
							break;
						}
					}
				}
				Shared->Tables.Table(Table);
				return Moved;
			}

			void DeleteStored(const FStoredParts& Parts) override
			{
				const std::lock_guard Lock(Shared->Mutex);
				for (const std::string& Table : Parts.Tables)
				{ // a model's table or a relation's: the name is in one of the two
					if (auto Model = Shared->Tables.TakeTable(Table))
					{
						Undo.RememberHowToUndo([Table, Rows = std::move(*Model)](FMemoryTables& Tables)
						{ Tables.Table(Table) = Rows; });
					}
					if (auto Relation = Shared->Tables.TakeRelation(Table))
					{
						Undo.RememberHowToUndo([Table, Links = std::move(*Relation)](FMemoryTables& Tables)
						{ Tables.KeptRelation(Table) = Links; });
					}
				}
				for (const auto& [Table, Column] : Parts.Columns)
				{
					ForgetMoves(Table, Column);
					for (auto& [Id, Row] : Shared->Tables.Table(Table).Rows)
					{
						if (auto Value = Row.extract(Column); !Value.empty())
						{
							Undo.RememberHowToUndo([Table, Column, Id, Was = std::move(Value.mapped())](FMemoryTables& Tables)
							{ Tables.Table(Table).Rows[Id][Column] = Was; });
						}
					}
				}
				ForgetCounters(Parts.Counters);
			}

			// The counters whose names start so, given back if the transaction is taken back (as PostgreSQL's sequences).
			// Called with the shared part locked.
			void ForgetCounters(const std::vector<std::string>& Starts)
			{
				std::erase_if(Shared->Counters, [&](const auto& Counter)
				{
					const bool bGoes = std::any_of(Starts.begin(), Starts.end(), [&](const std::string& Start)
					{ return Counter.first.starts_with(Start); });
					if (bGoes)
					{
						Undo.RememberHowToUndo([Kept = Shared, Name = Counter.first, Was = Counter.second](FMemoryTables&)
						{ Kept->Counters[Name] = Was; });
					}
					return bGoes;
				});
			}

			void NoteMovesDone(const std::vector<FMovedColumn>& Moved) override
			{
				const std::lock_guard Lock(Shared->Mutex);
				for (const FMovedColumn& One : Moved)
				{
					std::vector<std::string> Move{One.Table, One.From, One.To};
					if (Shared->Tables.MovesDone().insert(Move).second)
					{
						Undo.RememberHowToUndo([Move](FMemoryTables& Tables)
						{ Tables.MovesDone().erase(Move); });
					}
				}
			}

			std::vector<FStoreConstraint> EnsureConstraints(const std::string& Table, const std::vector<FStoreConstraint>& Rules) override
			{
				const std::lock_guard Lock(Shared->Mutex);
				return Shared->Rules.Set(Table, Rules);
			}

			void EnsureRelation(const FRelSpec& RelationTable) override
			{
				const std::lock_guard Lock(Shared->Mutex);
				bool bSwapped;
				Shared->Tables.Relation(RelationTable, bSwapped);
			}

			FIdPairs RelRead(const FRelSpec& RelationTable, const std::vector<st_id>& FirstIds) override
			{
				const std::lock_guard Lock(Shared->Mutex);
				bool bSwapped;
				FMemoryRelation& Relation = Shared->Tables.Relation(RelationTable, bSwapped);
				FIdPairs Out;
				for (const auto& [First, Second] : Relation.Pairs)
				{
					st_id Mine = bSwapped ? Second : First, Other = bSwapped ? First : Second;
					if (std::find(FirstIds.begin(), FirstIds.end(), Mine) != FirstIds.end())
					{
						Out.emplace_back(Mine, Other);
					}
				}
				std::sort(Out.begin(), Out.end());
				return Out;
			}

			void RelAdd(const FRelSpec& RelationTable, st_id FirstId, const std::vector<st_id>& SecondIds, bool) override
			{
				const std::lock_guard Lock(Shared->Mutex);
				bool bSwapped;
				FMemoryRelation& Relation = Shared->Tables.Relation(RelationTable, bSwapped);
				std::vector<std::pair<st_id, st_id>> Added;
				for (st_id SecondId : SecondIds)
				{
					auto Pair = bSwapped ? std::make_pair(SecondId, FirstId) : std::make_pair(FirstId, SecondId);
					if (Relation.Pairs.insert(Pair).second)
					{
						Added.push_back(Pair);
					}
				}
				if (!Added.empty())
				{
					Undo.RememberHowToUndo([Table = RelationTable.Table, Added](FMemoryTables& Tables)
					{
						for (const auto& Pair : Added)
						{
							Tables.KeptRelation(Table).Pairs.erase(Pair);
						}
					});
				}
			}

			void RelRemove(const FRelSpec& RelationTable, const std::vector<st_id>& FirstIds, const std::vector<st_id>* SecondIds) override
			{
				const std::lock_guard Lock(Shared->Mutex);
				bool bSwapped;
				FMemoryRelation& Relation = Shared->Tables.Relation(RelationTable, bSwapped);
				std::vector<std::pair<st_id, st_id>> Removed;
				for (auto FoundEntry = Relation.Pairs.begin(); FoundEntry != Relation.Pairs.end();)
				{
					st_id Mine = bSwapped ? FoundEntry->second : FoundEntry->first, Other = bSwapped ? FoundEntry->first : FoundEntry->second;
					bool bHit = std::find(FirstIds.begin(), FirstIds.end(), Mine) != FirstIds.end() &&
					            (!SecondIds || std::find(SecondIds->begin(), SecondIds->end(), Other) != SecondIds->end());
					if (bHit)
					{
						Removed.push_back(*FoundEntry);
					}
					FoundEntry = bHit ? Relation.Pairs.erase(FoundEntry) : std::next(FoundEntry);
				}
				if (!Removed.empty())
				{
					Undo.RememberHowToUndo([Table = RelationTable.Table, Removed](FMemoryTables& Tables)
					{
						for (const auto& Pair : Removed)
						{
							Tables.KeptRelation(Table).Pairs.insert(Pair);
						}
					});
				}
			}

			FIdPairs Children(const std::string& Table, const std::string& Column, const std::vector<st_id>& Parents) override
			{
				const std::lock_guard Lock(Shared->Mutex);
				FIdPairs Out;
				for (const auto& [Id, Row] : Shared->Tables.Table(Table).Rows)
				{
					auto Found = Row.find(Column);
					if (Found == Row.end() || Found->second.IsNull())
					{
						continue;
					}
					if (std::find(Parents.begin(), Parents.end(), Found->second.IntValue) != Parents.end())
					{
						Out.emplace_back(Found->second.IntValue, Id);
					}
				}
				std::sort(Out.begin(), Out.end());
				return Out;
			}

			st_id Insert(const std::string& Table, const FRow& Row, const FInsertHint&) override
			{
				const std::lock_guard Lock(Shared->Mutex);
				FMemoryTable& TableData = Shared->Tables.Table(Table);
				st_id Id = TableData.Next++; // like a database sequence, a number is not reused after a rollback
				PlaceRow(Table, TableData, Id, Row);
				return Id;
			}

			void InsertAt(const std::string& Table, st_id Id, const FRow& Row) override
			{
				const std::lock_guard Lock(Shared->Mutex);
				FMemoryTable& TableData = Shared->Tables.Table(Table);
				if (TableData.Rows.count(Id))
				{
					throw FError("inserting a record: table " + Table + " already has a record with id " + std::to_string(Id));
				}
				PlaceRow(Table, TableData, Id, Row);
			}

			void Update(const std::string& Table, const std::vector<st_id>& Ids, const FRow& Vals) override
			{
				std::unique_lock Lock(Shared->Mutex);
				KeepRows(Lock, Table, Ids);
				FMemoryTable& TableData = Shared->Tables.Table(Table);
				FKeptRows Before;
				for (st_id Id : Ids)
				{
					auto FoundEntry = TableData.Rows.find(Id);
					if (FoundEntry == TableData.Rows.end())
					{
						continue;
					}
					Before.emplace_back(Id, FoundEntry->second);
					for (const auto& [Key, Value] : Vals)
					{
						FoundEntry->second[Key] = Value;
					}
					StampRow(FoundEntry->second);
				}
				try
				{
					for (const auto& [Id, Fields] : Before)
					{
						Shared->Rules.Require(Shared->Tables, Table, Id, TableData.Rows[Id]);
					}
				}
				catch (...)
				{ // a statement that fails changes nothing
					for (const auto& [Id, Fields] : Before)
					{
						TableData.Rows[Id] = Fields;
					}
					throw;
				}
				RememberRows(Table, std::move(Before));
			}

			void Remove(const std::string& Table, const std::vector<st_id>& Ids) override
			{
				std::unique_lock Lock(Shared->Mutex);
				KeepRows(Lock, Table, Ids);
				FMemoryTable& TableData = Shared->Tables.Table(Table);
				FKeptRows Before;
				for (st_id Id : Ids)
				{
					auto FoundEntry = TableData.Rows.find(Id);
					if (FoundEntry == TableData.Rows.end())
					{
						continue;
					}
					if (Undo.IsOpen())
					{
						Before.emplace_back(Id, std::move(FoundEntry->second));
					}
					TableData.Rows.erase(FoundEntry);
				}
				RememberRows(Table, std::move(Before));
			}

			std::vector<std::vector<FVal>> Read(const std::string& Table, const std::vector<st_id>& Ids,
			                                    const std::vector<std::string>& ColumnList) override
			{
				const std::lock_guard Lock(Shared->Mutex);
				FMemoryTable& TableData = Shared->Tables.Table(Table);
				std::vector<std::vector<FVal>> Out(Ids.size());
				for (size_t Index = 0; Index < Ids.size(); ++Index)
				{
					auto FoundEntry = TableData.Rows.find(Ids[Index]);
					if (FoundEntry == TableData.Rows.end())
					{
						continue;
					}
					for (const std::string& Column : ColumnList)
					{
						auto Found = FoundEntry->second.find(Column);
						Out[Index].push_back(Found == FoundEntry->second.end() ? FVal{} : Found->second);
					}
					if (ColumnList.empty())
					{
						Out[Index].push_back(FVal{});
					}
				}
				return Out;
			}

			std::vector<st_id> Search(const std::string& Table, const std::vector<FStoreTerm>& Terms, const FStorePage& Page) override
			{
				const std::lock_guard Lock(Shared->Mutex);
				const FRememberLinks Remembering(Shared->Tables);
				// untested: the quicker way to the records in the order of their ids; SearchSorted finds the same ones
				const bool bById = !Page.From && !Page.bBefore && (Page.Order.empty() || (Page.Order[0].Column == "id" && Page.Order[0].Through.empty() && !Page.Order[0].bDescending));
				if (!Page.bTakeFree)
				{
					return bById ? SearchById(Table, Terms, Page) : SearchSorted(Table, Terms, Page);
				}
				FStorePage Every = Page;
				Every.Limit = 0;
				std::vector<st_id> Taken;
				for (const st_id Id : bById ? SearchById(Table, Terms, Every) : SearchSorted(Table, Terms, Every))
				{
					if (Page.Limit && Taken.size() == Page.Limit)
					{
						break;
					}
					if (Shared->RowLocks.TakeIfFree(Table, Id, this))
					{
						Taken.push_back(Id);
					}
				}
				return Taken;
			}

			std::vector<std::vector<FVal>> Group(const std::string& Table, const std::vector<FStoreTerm>& Terms, const std::vector<FStoreGroup>& By,
			                                     const std::vector<FStoreAggregate>& Aggregates, const FStorePage& Page) override
			{
				const std::lock_guard Lock(Shared->Mutex);
				const FRememberLinks Remembering(Shared->Tables);
				if (!Page.Sets.empty())
				{
					return GroupBySets(Table, Terms, By, Aggregates, Page);
				}
				return GroupOnce(Table, Terms, By, Aggregates, Page);
			}

			std::vector<std::vector<FVal>> GroupOnce(const std::string& Table, const std::vector<FStoreTerm>& Terms, const std::vector<FStoreGroup>& By,
			                                         const std::vector<FStoreAggregate>& Aggregates, const FStorePage& Page)
			{
				FMemoryGrouping Grouping(Shared->Tables, By, Aggregates);
				for (const auto& [Id, Row] : Shared->Tables.Table(Table).Rows)
				{
					if (Shared->Tables.MeetsConditions(Id, Row, Terms))
					{
						Grouping.Add(Id, Row);
					}
				}
				return Grouping.Lines(Page);
			}

			// Each set grouped on its own, as PostgreSQL's one pass gives them: its place first, no value outside it.
			std::vector<std::vector<FVal>> GroupBySets(const std::string& Table, const std::vector<FStoreTerm>& Terms, const std::vector<FStoreGroup>& By,
			                                           const std::vector<FStoreAggregate>& Aggregates, const FStorePage& Page)
			{
				CheckSets(By, Page);
				std::vector<std::vector<FVal>> Out;
				for (size_t SetIndex = 0; SetIndex < Page.Sets.size(); ++SetIndex)
				{
					std::vector<FStoreGroup> Own;
					for (size_t Index = 0; Index < By.size(); ++Index)
					{
						if (Page.Sets[SetIndex] >> Index & 1)
						{
							Own.push_back(By[Index]);
						}
					}
					for (std::vector<FVal>& Line : GroupOnce(Table, Terms, Own, Aggregates, FStorePage{}))
					{
						std::vector<FVal> Whole{FVal::OfInt(static_cast<int64_t>(SetIndex))};
						size_t Taken = 0;
						for (size_t Index = 0; Index < By.size(); ++Index)
						{
							Whole.push_back(Page.Sets[SetIndex] >> Index & 1 ? std::move(Line[Taken++]) : FVal{});
						}
						Whole.insert(Whole.end(), std::make_move_iterator(Line.begin() + static_cast<std::ptrdiff_t>(Taken)), std::make_move_iterator(Line.end()));
						Out.push_back(std::move(Whole));
						if (Out.size() == Page.Limit) // never so with no limit (0): a line is there
						{
							return Out;
						}
					}
				}
				return Out;
			}

			int64_t Count(const std::string& Table, const std::vector<FStoreTerm>& Terms, uint32_t Most) override
			{
				const std::lock_guard Lock(Shared->Mutex);
				const FRememberLinks Remembering(Shared->Tables);
				int64_t Total = 0;
				for (const auto& [Id, Row] : Shared->Tables.Table(Table).Rows)
				{
					if (Most && Total == Most)
					{
						break;
					}
					Total += Shared->Tables.MeetsConditions(Id, Row, Terms) ? 1 : 0;
				}
				return Total;
			}

		private:
			// A column taken away: no note of a move from or to it is kept (under the store's lock).
			void ForgetMoves(const std::string& Table, const std::string& Column)
			{
				std::set<std::vector<std::string>>& Done = Shared->Tables.MovesDone();
				for (auto At = Done.begin(); At != Done.end();)
				{
					if ((*At)[0] == Table && ((*At)[1] == Column || (*At)[2] == Column))
					{
						Undo.RememberHowToUndo([Move = *At](FMemoryTables& Tables)
						{ Tables.MovesDone().insert(Move); });
						At = Done.erase(At);
						continue;
					}
					++At;
				}
			}

			using FKeptRows = std::vector<std::pair<st_id, FMemoryRow>>;

			void EndTransaction()
			{
				OwnStamps.clear();
				Undo.End();
				Shared->RowLocks.LetGo(this);
			}

			// A row that a transaction changes is its own until it ends, as with PostgreSQL: taking its change back puts back the
			// row as it was before, which would undo what another had saved of it in between.
			void KeepRows(std::unique_lock<std::mutex>& Lock, const std::string& Table, const std::vector<st_id>& Ids)
			{
				for (const st_id Id : Undo.IsOpen() ? Ids : std::vector<st_id>())
				{
					Shared->RowLocks.Take(Lock, Table, Id, this);
				}
			}

			// These rows were changed or taken out: how they were.
			void RememberRows(const std::string& Table, FKeptRows&& Before)
			{
				if (!Before.empty())
				{
					Undo.RememberHowToUndo([Table, Kept = std::move(Before)](FMemoryTables& Tables)
					{
						for (const auto& [Id, Fields] : Kept)
						{
							Tables.Table(Table).Rows[Id] = Fields;
						}
					});
				}
			}

			// Puts a row under an id that is free, checks the table's rules, and remembers how to take it out again.
			// A row that was made or changed is another version of itself, and this transaction's own until it ends.
			void StampRow(FMemoryRow& Row)
			{
				Row[RowStampColumn] = FVal::OfInt(++Shared->LastStamp);
				if (Undo.IsOpen()) // untested (always so): the records layer writes only inside a transaction
				{
					OwnStamps.insert(Shared->LastStamp);
				}
			}

			void PlaceRow(const std::string& Table, FMemoryTable& TableData, st_id Id, const FRow& Row)
			{
				auto& Stored = TableData.Rows[Id];
				for (const auto& [Key, Value] : Row)
				{
					Stored[Key] = Value;
				}
				StampRow(Stored);
				try
				{
					Shared->Rules.Require(Shared->Tables, Table, Id, Stored);
				}
				catch (...)
				{
					TableData.Rows.erase(Id);
					throw;
				}
				Undo.RememberHowToUndo([Table, Id](FMemoryTables& Tables)
				{ Tables.Table(Table).Rows.erase(Id); });
			}

			// Rows are kept in the order of their ids: it stops as soon as the page is full.
			std::vector<st_id> SearchById(const std::string& Table, const std::vector<FStoreTerm>& Terms, const FStorePage& Page)
			{
				std::vector<st_id> Out;
				uint32_t Skipped = 0;
				for (const auto& [Id, Row] : Shared->Tables.Table(Table).Rows)
				{
					if (!Shared->Tables.MeetsConditions(Id, Row, Terms))
					{
						continue;
					}
					if (Skipped < Page.Offset)
					{
						++Skipped;
						continue;
					}
					Out.push_back(Id);
					if (Page.Limit && Out.size() >= Page.Limit)
					{
						break;
					}
				}
				return Out;
			}

			std::vector<st_id> SearchSorted(const std::string& Table, const std::vector<FStoreTerm>& Terms, const FStorePage& Page)
			{
				std::vector<std::pair<st_id, const FMemoryRow*>> Found;
				for (const auto& [Id, Row] : Shared->Tables.Table(Table).Rows)
				{
					if (Shared->Tables.MeetsConditions(Id, Row, Terms))
					{
						Found.emplace_back(Id, &Row);
					}
				}
				std::sort(Found.begin(), Found.end(), [&](const auto& Left, const auto& Right)
				{
					for (const FStoreOrder& Key : Page.Order)
					{
						const FVal LeftValue = Shared->Tables.CellAt(Left.first, *Left.second, Key.Through, Key.Column), RightValue = Shared->Tables.CellAt(Right.first, *Right.second, Key.Through, Key.Column);
						// A record without a value counts as larger than any value.
						const int Order = LeftValue.IsNull() || RightValue.IsNull()
						                      ? static_cast<int>(LeftValue.IsNull()) - static_cast<int>(RightValue.IsNull())
						                      : Compare(LeftValue, RightValue);
						if (Order != 0)
						{
							return Key.bDescending ? Order > 0 : Order < 0;
						}
					}
					return Left.first < Right.first;
				});
				size_t First = Page.Offset, Last = Found.size(); // the page is cut from these
				if (Page.bBefore && !Page.From)
				{ // the last page: as many as asked for, up to the end
					if (Page.Offset)
					{
						throw FError("a search that ends where the records do skips none");
					}
					First = Page.Limit && Found.size() > Page.Limit ? Found.size() - Page.Limit : 0;
				}
				else if (Page.From)
				{
					if (Page.Offset)
					{
						throw FError("a search that starts at a record skips none");
					}
					const auto Start = std::find_if(Found.begin(), Found.end(), [&](const auto& One)
					{ return One.first == Page.From; });
					if (Start == Found.end())
					{
						return {}; // the search does not find it
					}
					const size_t At = static_cast<size_t>(Start - Found.begin());
					First = Page.bBefore ? (Page.Limit && At > Page.Limit ? At - Page.Limit : 0) : At;
					Last = Page.bBefore ? At : Found.size();
				}
				std::vector<st_id> Out;
				for (size_t Index = First; Index < Last && (!Page.Limit || Out.size() < Page.Limit); ++Index)
				{
					Out.push_back(Found[Index].first);
				}
				return Out;
			}

			std::shared_ptr<FSharedMemory> Shared;
			FMemoryUndo Undo;
			std::unordered_set<int64_t> OwnStamps; // of the rows this transaction made or changed
		};

	} // namespace

	std::unique_ptr<IStore> MakeMemoryStore(const std::string& Name)
	{
		if (Name.empty())
		{
			return std::make_unique<FMemoryStore>(std::make_shared<FSharedMemory>());
		}
		// A named store outlives the database that used it, so a test can close and open it again.
		static std::mutex KeptMu;
		static std::map<std::string, std::shared_ptr<FSharedMemory>> Kept;
		std::lock_guard Lock(KeptMu);
		std::shared_ptr<FSharedMemory>& Data = Kept[Name];
		if (!Data)
		{
			Data = std::make_shared<FSharedMemory>();
		}
		return std::make_unique<FMemoryStore>(Data);
	}

} // namespace Strata::Core
