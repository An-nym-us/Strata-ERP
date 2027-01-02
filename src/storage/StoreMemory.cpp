// An in-memory implementation of the storage interface, for tests and
// experiments. Every connection shares one set of tables. A transaction here
// can be rolled back, but it is not isolated: other connections see changes
// before they are committed. Its parts: the tables and searching them (MemoryTables.h), their rules (MemoryRules.h),
// groups and totals (MemoryGrouping.h), and taking changes back (MemoryTransaction.h).
#include "basics/Crypto.h"
#include "Strata/Sdk.h"
#include "basics/KeptToTheEnd.h"
#include "basics/Values.h"
#include "basics/WithoutThrowing.h"
#include "storage/ClassesAlone.h"
#include "storage/MemoryGrouping.h"
#include "storage/MemoryRules.h"
#include "storage/MemoryTables.h"
#include "storage/MemoryTransaction.h"
#include "storage/RenamedColumns.h"
#include "storage/Store.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		// RowStampColumn, as a row's cells are looked up.
		std::string StampName()
		{
			return std::string(RowStampColumn);
		}

		// The sort of column PostgreSQL would keep this value in; a JSON document is held as its text.
		EColumnSort SortOfValue(const FVal& Value) noexcept
		{
			switch (Value.Type)
			{
				case ST_BOOL:
					return EColumnSort::Flag;
				case ST_FLOAT:
					return EColumnSort::Decimal;
				case ST_DATE:
					return EColumnSort::Day;
				case ST_DATETIME:
					return EColumnSort::Moment;
				case ST_BYTES:
					return EColumnSort::Bytes;
				case ST_STR:
					return EColumnSort::Text;
				default:
					return EColumnSort::Whole;
			}
		}

		// A whole number in a column of another sort, as PostgreSQL casts it (IStore::ChangeColumn).
		FVal AsOtherSort(const FVal& Value, EColumnSort Sort)
		{
			if (Value.IsNull())
			{
				return Value;
			}
			if (Sort == EColumnSort::Text)
			{
				return FVal::OfStr(std::to_string(Value.IntValue));
			}
			return OfFraction(Value.Num());
		}

		// What every connection shares.
		struct FSharedMemory
		{
			FSharedMemory() = default;
			FSharedMemory(const FSharedMemory&) = delete;
			FSharedMemory& operator=(const FSharedMemory&) = delete;
			FSharedMemory(FSharedMemory&&) = delete;
			FSharedMemory& operator=(FSharedMemory&&) = delete;
			~FSharedMemory() = default;

			std::mutex Mutex{}; // held for the length of every request; the parts below do not lock by themselves
			FMemoryTables Tables{};
			FMemoryRules Rules{};
			FMemoryRowLocks RowLocks{};
			FMemoryClassesLock ClassesLock{};
			std::map<std::string, int64_t> Counters{};                 // how many each has given out, apart from every transaction
			int64_t LastStamp = 0;                                     // of RowStampColumn
			std::vector<std::string> Apps{};                           // the installed apps, as SaveApps last gave them
			std::map<std::string, std::string> AppBuilds{};            // KeepAppBuild's
			std::map<std::string, std::string, std::less<>> Secrets{}; // KeptSecret's
			std::vector<FFieldNote> FieldNotes{};                      // KeepFieldNotes'
			int64_t ClassesNumber = AnyClassesNumber();
			std::string ClassesDigest{}; // NewClassesNumber's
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
				WithoutThrowing("the work of a store in memory could not be taken back", [this]
				{ Rollback(); });
			}
			FMemoryStore(const FMemoryStore&) = delete;
			FMemoryStore& operator=(const FMemoryStore&) = delete;
			FMemoryStore(FMemoryStore&&) = delete;
			FMemoryStore& operator=(FMemoryStore&&) = delete;

			std::unique_ptr<IStore> Connect() override
			{
				return std::make_unique<FMemoryStore>(Shared);
			}

			std::string Fingerprint() override
			{
				return Shared->Fingerprint;
			}
			std::string RunningSince() override
			{
				return "1";
			}
			// What only the server of a database needs: there is no connection here to lose, no statement to stop, nothing on
			// a disk, and every table is looked through from its first row to its last.
			void LimitTime(int /*Milliseconds*/) noexcept override
			{
			}
			void LimitLockWait(int /*Milliseconds*/) noexcept override
			{
			}
			void LiftTimeLimits() noexcept override
			{
			}
			bool Alive() noexcept override
			{
				return true; // untested: it would only be fetched again, the same one
			}
			bool Reusable() noexcept override
			{
				return true;
			}
			void EnsureReference(const std::string& /*Table*/, const std::string& /*Column*/, const std::string& /*Target*/, uint32_t /*Ondelete*/) noexcept override
			{
			}
			void DropReference(const std::string& /*Table*/, const std::string& /*Column*/) noexcept override
			{
			}
			void EnsureIndex(const std::string& /*Table*/, const std::string& /*Column*/, bool /*bAnyPart*/) noexcept override
			{
			}
			void BeginBatch() noexcept override
			{
			}
			void EndBatch(bool /*bKeep*/) noexcept override
			{
			}
			int64_t BytesOnDisk() noexcept override
			{
				return 0;
			}
			void EnsureWatched(const std::vector<FWatchedTable>& /*Tables*/) noexcept override
			{
			}
			std::string ChangesNoted() noexcept override
			{
				return {};
			}
			std::string ChangesNotedNow() noexcept override
			{
				return {};
			}
			int64_t ClassesNumber() noexcept override
			{
				return NumberTold;
			}
			using IStore::ClassesNumberNow;
			int64_t ClassesNumberNow(std::string& Digest) override
			{
				const std::scoped_lock<std::mutex> Lock(Shared->Mutex);
				Digest = Shared->ClassesDigest;
				return Shared->ClassesNumber;
			}
			int64_t NewClassesNumber(const std::string& Digest) override
			{
				NumberToSave = AnyClassesNumber();
				DigestToSave = Digest;
				return NumberToSave;
			}
			bool KnowsUnicodeCapitals() noexcept override
			{
				return true;
			}
			int64_t ClockMicros() noexcept override
			{
				return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
			}
			std::string KeptSecret(std::string_view Name) override
			{
				const std::scoped_lock<std::mutex> Lock(Shared->Mutex);
				const auto Found = Shared->Secrets.find(Name);
				return Found != Shared->Secrets.end() ? Found->second : Shared->Secrets.emplace(Name, Crypto::Hex(Crypto::RandomBytes(32))).first->second;
			}
			std::vector<std::string> LoadApps() override
			{
				const std::scoped_lock<std::mutex> Lock(Shared->Mutex);
				return Shared->Apps;
			}
			void SaveApps(const std::set<std::string>& Apps) override
			{
				const std::scoped_lock<std::mutex> Lock(Shared->Mutex);
				Undo.RememberHowToUndo([Kept = Shared, Was = Shared->Apps](FMemoryTables&)
				{ Kept->Apps = Was; });
				Shared->Apps.assign(Apps.begin(), Apps.end());
			}
			std::map<std::string, std::string> LoadAppBuilds() override
			{
				const std::scoped_lock<std::mutex> Lock(Shared->Mutex);
				return Shared->AppBuilds;
			}
			// What the transaction changes is noted as it was, so that a rollback puts it back.
			void KeepAppBuild(const std::string& App, const std::string& Build) override
			{
				const std::scoped_lock<std::mutex> Lock(Shared->Mutex);
				const auto Had = Shared->AppBuilds.find(App);
				if (Undo.IsOpen())
				{
					BuildsBefore.emplace_back(App, Had == Shared->AppBuilds.end() ? "" : Had->second);
				}
				PutBuild(App, Build);
			}

			// The list of servers is a table as any other here, in the order of its ids: a row is kept until the transaction ends, taken
			// back with it, and seen by the others once it is saved. Whoever joins waits for nobody, so the order holds only for one
			// transaction after another, which is all that tests in memory need. Nor does anything end one that stands still.
			void JoinServers(const std::string& Mark) override
			{
				Insert(ServerTable, {{"mark", FVal::OfStr(Mark)}, {"last_beat", FVal::OfInt(ClockMicros())}}, FInsertHint{});
			}
			bool BeatAsServer(const std::string& Mark) override
			{
				Update(ServerTable, ServersMarked(Mark), {{"last_beat", FVal::OfInt(ClockMicros())}});
				return !ServersMarked(Mark).empty(); // asked after the wait for whoever was taking it out
			}
			bool HoldFirstPlace(const std::string& Mark) override
			{
				const std::vector<st_id> Mine = ServersMarked(Mark);
				return !Mine.empty() && Search(ServerTable, {}, FStorePage{.Limit = 1}) == Mine && BeatAsServer(Mark);
			}
			void RemoveSilentServers(int64_t Milliseconds) override
			{
				const int64_t Now = ClockMicros();
				const FStoreTerm Silent{.Column = "last_beat", .OperatorCode = ST_LT, .Value = FVal::OfInt(Now - (Milliseconds * 1000))};
				const FStoreTerm Ahead{.Column = "last_beat", .OperatorCode = ST_GT, .Value = FVal::OfInt(Now + (Milliseconds * 1000))};
				Remove(ServerTable, Search(ServerTable, {FStoreTerm{.Group = FStoreTerm::Any, .Parts = {Silent, Ahead}}}, FStorePage{.bTakeFree = true}));
			}
			void LeaveServers(const std::string& Mark) override
			{
				Remove(ServerTable, ServersMarked(Mark));
			}

			// A table as well. The name of a key is kept first, so that whoever counts under it at the same time adds to what this one left.
			std::vector<FWrongKept> LoadWrongPasswords(const std::vector<FWrongKey>& Keys) override
			{
				std::vector<FWrongKept> Out(Keys.size());
				const auto Lock = HoldStoreLock(); // held for all of it: a row another puts in the place of one is never missed
				Shared->Tables.ForEachSeen(Shared->Tables.Table(WrongTable), [&](st_id /*Id*/, const FMemoryRow& Row)
				{
					for (size_t Index = 0; Index < Keys.size(); ++Index)
					{
						if (Row.at("key").StringValue == Keys.at(Index).Key)
						{
							Out.at(Index) = {.Wrong = Row.at("wrong").Num(), .At = Row.at("at").Num(), .UnderWay = MomentsIn(Row.at("under_way").StringValue), .Starts = Row.at("starts").Num()};
						}
					}
					return true;
				});
				return Out;
			}
			void CountWrongPasswords(const std::vector<FWrongKey>& Keys) override
			{
				std::vector<FWrongKey> Ordered(Keys);
				std::ranges::stable_sort(Ordered, {}, &FWrongKey::Key);
				for (const FWrongKey& One : Ordered)
				{
					HoldWrongPasswords(One.Key);
					FWrongKept Kept = LoadWrongPasswords({One}).front();
					Kept.Wrong = std::min(WrongLeft(One, Kept) + 1, One.Most);
					Kept.At = Kept.At - One.At > WrongPasswordsLast ? One.At : std::max(Kept.At, One.At);
					TakeMomentOff(Kept.UnderWay, One.At);
					PutWrongPasswords(One.Key, Kept);
				}
			}
			void ForgetWrongPasswords(double Before) override
			{
				const auto IsBefore = [Before](const char* Column)
				{ return FStoreTerm{.Column = Column, .OperatorCode = ST_LT, .Value = OfFraction(Before)}; };
				Remove(WrongTable, Search(WrongTable, {IsBefore("at"), IsBefore("starts")}, FStorePage{.bTakeFree = true}));
			}
			void HoldWrongPasswords(const std::string& Key) override
			{
				LockKey(WrongTable + Key);
			}
			void NoteAttempts(const std::string& Key, const std::vector<double>& UnderWay, double Starts) override
			{
				FWrongKept Kept = LoadWrongPasswords({{.Key = Key}}).front();
				Kept.UnderWay = UnderWay;
				Kept.Starts = Starts;
				PutWrongPasswords(Key, Kept);
			}
			void EndAttempt(const std::string& Key, double Started, bool bForget) override
			{
				HoldWrongPasswords(Key);
				FWrongKept Kept = LoadWrongPasswords({{.Key = Key}}).front();
				Kept.Wrong = bForget ? 0 : Kept.Wrong;
				TakeMomentOff(Kept.UnderWay, Started);
				PutWrongPasswords(Key, Kept);
			}

			std::vector<int64_t> ClassesTries(int64_t Since) override
			{
				std::vector<int64_t> Out;
				const auto Lock = HoldStoreLock();
				Shared->Tables.ForEachSeen(Shared->Tables.Table(TryTable), [&](st_id /*Id*/, const FMemoryRow& Row)
				{
					if (Row.at("at").IntValue > Since)
					{
						Out.push_back(Row.at("at").IntValue);
					}
					return true;
				});
				std::ranges::stable_sort(Out, std::ranges::greater{});
				Out.resize(std::min<size_t>(Out.size(), 100));
				return Out;
			}
			void NoteClassesTry(int64_t At, int64_t Until) override
			{
				Remove(TryTable, Search(TryTable, {FStoreTerm{.Column = "at", .OperatorCode = ST_LE, .Value = FVal::OfInt(Until)}}, FStorePage{.bTakeFree = true}));
				Insert(TryTable, {{"at", FVal::OfInt(At)}}, FInsertHint{});
			}

			std::vector<FFieldNote> LoadFieldNotes() override
			{
				const std::scoped_lock<std::mutex> Lock(Shared->Mutex);
				return Shared->FieldNotes;
			}
			void KeepFieldNotes(const std::vector<FFieldNote>& Notes) override
			{
				const std::scoped_lock<std::mutex> Lock(Shared->Mutex);
				Undo.RememberHowToUndo([Kept = Shared, Was = Shared->FieldNotes](FMemoryTables&)
				{ Kept->FieldNotes = Was; });
				Shared->FieldNotes = Notes;
				std::ranges::stable_sort(Shared->FieldNotes);
			}

			void Begin() override
			{
				std::unique_lock<std::mutex> Lock(Shared->Mutex);
				Shared->ClassesLock.Share(Lock, this);
				NumberTold = Shared->ClassesNumber;
				Undo.Begin();
			}
			bool BeginWithClassesAlone(std::chrono::milliseconds AtMost) override
			{
				return TryForClassesAlone(AtMost, [this](std::chrono::milliseconds LongestWait)
				{
					std::unique_lock<std::mutex> Lock(Shared->Mutex);
					if (!Shared->ClassesLock.TakeAlone(Lock, this, LongestWait))
					{
						return false;
					}
					NumberTold = Shared->ClassesNumber;
					Undo.Begin();
					return true;
				});
			}
			void BeginBeside() noexcept override
			{
				NumberTold = 0;
				Undo.Begin();
			}
			void Commit() override
			{
				const auto Lock = HoldStoreLock();
				if (NumberToSave != 0)
				{
					Shared->ClassesNumber = NumberToSave;
					Shared->ClassesDigest = DigestToSave;
				}
				EndTransaction();
			}
			void Rollback() override
			{
				const auto Lock = HoldStoreLock();
				Undo.TakeBackAll(Shared->Tables);
				for (auto& Back : std::views::reverse(BuildsBefore))
				{
					PutBuild(Back.first, Back.second);
				}
				EndTransaction();
			}
			// Under which name this counter is kept: its own, or while there is none, that of the column which holds its column's
			// values (RenamedColumns.h). Called with the shared part locked.
			std::string NameKept(const FCounter& Of)
			{
				const std::string Own = Of.Name();
				return (Shared->Counters.contains(Own)) ? Own : FCounter{.Table = Of.Table, .Column = ColumnInUse(Shared->Tables.NotesOf(Of.Table), Of.Column), .Id = Of.Id}.Name();
			}
			int64_t TakeFromCounter(const FCounter& Of) override
			{
				const std::scoped_lock<std::mutex> Lock(Shared->Mutex);
				return Shared->Counters[NameKept(Of)]++;
			}
			void LockCounter(const FCounter& /*Of*/) noexcept override
			{ // nothing to keep: here a counter starts again at once (ForgetCounter), and its takers hold nothing until they end
			}
			int64_t CounterTaken(const FCounter& Of) override
			{
				const std::scoped_lock<std::mutex> Lock(Shared->Mutex);
				const auto Found = Shared->Counters.find(NameKept(Of));
				return Found == Shared->Counters.end() ? 0 : Found->second;
			}
			// review: where this store does otherwise than PostgreSQL, as here: what is then proved by tests in memory alone
			void ForgetCounter(const FCounter& Of) override
			{ // untested (always so): at once, where PostgreSQL waits for the commit; only a transaction taken back tells them apart
				const std::scoped_lock<std::mutex> Lock(Shared->Mutex);
				Shared->Counters.erase(NameKept(Of));
			}
			void LockRow(const std::string& Table, st_id Id) override
			{
				auto Lock = HoldStoreLock();
				if (Shared->Tables.Seen(Shared->Tables.Table(Table), Id) != nullptr) // one that another made and has not saved is not there for it (338)
				{
					KeepRow(Lock, Table, Id);
				}
			}
			void LockRows(const std::string& Table, const std::vector<st_id>& Ids, bool /*bShared*/) override
			{
				auto Lock = HoldStoreLock();
				for (const st_id Id : std::set<st_id>(Ids.begin(), Ids.end()))
				{
					KeepRows(Lock, Table, {Id}); // each is looked for after the wait for the one before
				}
			}
			void LockKey(const std::string& Key) override
			{
				auto Lock = HoldStoreLock();
				KeepRow(Lock, std::string(KeyRow) + Key, 0);
			}
			bool TakeKeyIfFree(const std::string& Key) override
			{
				auto Lock = HoldStoreLock();
				const FMemoryRowLocks::EKept Kept = Shared->RowLocks.TakeIfFree(std::string(KeyRow) + Key, 0, this);
				if (Kept == FMemoryRowLocks::EKept::ByOthers)
				{
					return false;
				}
				LetGoWhenTakenBack(std::string(KeyRow) + Key, 0, Kept);
				return true;
			}
			std::vector<st_id> LockUnchanged(const std::string& Table, const std::vector<st_id>& Ids, const std::vector<int64_t>& Stamps) override
			{
				auto Lock = HoldStoreLock();
				std::map<st_id, int64_t> Read; // in the order of the ids, as the rows are taken
				for (size_t Index = 0; Index < Ids.size(); ++Index)
				{
					Read.emplace(Ids.at(Index), Stamps.at(Index));
				}
				std::set<st_id> Changed;
				for (const auto& [Id, Stamp] : Read)
				{
					KeepRows(Lock, Table, {Id}); // the row is looked at after the wait: as the one waited for left it
					const FMemoryRow* Row = Shared->Tables.Seen(Shared->Tables.Table(Table), Id);
					const int64_t Now = (Row != nullptr) ? Row->at(StampName()).IntValue : 0; // 0: gone, and no stamp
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
			void RenewStamps(const std::string& Table, const std::vector<st_id>& Ids, const std::vector<int64_t>& Stamps) override
			{
				const std::vector<std::vector<FVal>> Now = Read(Table, Ids, {StampName()}, nullptr);
				for (size_t Index = 0; Index < Ids.size(); ++Index)
				{
					if (!Now.at(Index).empty() && Now.at(Index).front().IntValue == Stamps.at(Index))
					{
						Update(Table, {Ids.at(Index)}, {});
					}
				}
			}
			void Savepoint(const std::string& Name) override
			{
				Undo.Savepoint(Name);
			}
			void RollbackTo(const std::string& Name) override
			{
				const auto Lock = HoldStoreLock();
				Undo.TakeBackTo(Name, Shared->Tables);
			}
			void Release(const std::string& Name) override
			{
				Undo.Release(Name);
			}

			// A column is there as far as a row holds a value of it, be it none.
			std::vector<FMovedColumn> EnsureTable(const std::string& Table, const std::vector<FColumnSpec>& ColumnList) override
			{
				const std::scoped_lock<std::mutex> Lock(Shared->Mutex);
				const bool bNew = !Shared->Tables.IsTable(Table);
				FRenamePlan Plan = PlanFor(Table, ColumnList);
				if (bNew) // untested (always so; never so): a table without rows is as none here
				{
					Shared->Tables.Table(Table);
					Undo.RememberHowToUndo([Name = std::string(Table)](FMemoryTables& Tables)
					{ Tables.TakeTable(Name); });
				}
				for (const FMovedColumn& One : Plan.Moved)
				{
					if (!One.bOnlyOldLeft)
					{
						CopyColumn(One);
					}
				}
				RememberNotes(Table);
				Shared->Tables.NotesOf(Table) = std::move(Plan.Notes);
				return std::move(Plan.Moved);
			}
			std::vector<FMovedColumn> MovesWaiting(const std::string& Table, const std::vector<FColumnSpec>& ColumnList) override
			{
				const std::scoped_lock<std::mutex> Lock(Shared->Mutex);
				return PlanFor(Table, ColumnList).Moved;
			}
			void ForgetKinds(const std::string& /*Table*/) noexcept override
			{ // nothing is remembered of them: each value says what it is
			}

			static FVal ValueIn(const FMemoryRow& Row, const std::string& Column)
			{
				const auto Found = Row.find(Column);
				return Found == Row.end() ? FVal{} : Found->second;
			}
			// What a renamed column holds goes to the one that takes its place, and back with the transaction. Called with the shared
			// part locked, as the next is.
			void CopyColumn(const FMovedColumn& Move)
			{
				std::vector<std::pair<st_id, std::optional<FVal>>> Before;
				for (auto& [Id, Row] : Shared->Tables.Table(Move.Table).Rows)
				{
					const auto Had = Row.find(Move.To);
					Before.emplace_back(Id, Had == Row.end() ? std::nullopt : std::optional<FVal>(Had->second));
					Row[Move.To] = ValueIn(Row, Move.From);
				}
				Undo.RememberHowToUndo([Move, Before](FMemoryTables& Tables)
				{
					for (const auto& [Id, Was] : Before)
					{
						FMemoryRow& Row = Tables.Table(Move.Table).Rows[Id];
						Row.erase(Move.To);
						if (Was)
						{
							Row.emplace(Move.To, *Was);
						}
					}
				});
			}
			FRenamePlan PlanFor(const std::string& Table, const std::vector<FColumnSpec>& ColumnList)
			{
				if (Shared->Tables.IsRelation(Table))
				{
					throw FError(TableOfLinks(Table));
				}
				const std::map<st_id, FMemoryRow> None;
				const std::map<st_id, FMemoryRow>& Rows = Shared->Tables.IsTable(Table) ? Shared->Tables.Table(Table).Rows : None; // only asked about, it is not made
				std::set<std::string> Have;
				for (const auto& [Id, Row] : Rows)
				{
					for (const auto& [Column, Value] : Row)
					{
						Have.insert(Column);
					}
				}
				const auto HoldsMore = [&](const std::string& Column, const std::string& Than)
				{
					return std::ranges::any_of(Rows, [&](const auto& One)
					{
						const FVal Value = ValueIn(One.second, Column);
						return !Value.IsNull() && Compare(Value, ValueIn(One.second, Than)) != 0;
					});
				};
				return PlanRenames(Table, ColumnList, Have, Shared->Tables.NotesOf(Table), HoldsMore);
			}

			std::map<std::string, std::map<std::string, EColumnSort>> ColumnSorts() override
			{
				const std::scoped_lock<std::mutex> Lock(Shared->Mutex);
				std::map<std::string, std::map<std::string, EColumnSort>> Out;
				Shared->Tables.ForEachTable([&](const std::string& Name, const FMemoryTable& Table)
				{
					for (const auto& [Id, Row] : Table.Rows)
					{
						for (const auto& [Column, Value] : Row)
						{
							if (!Value.IsNull())
							{
								Out[Name][Column] = SortOfValue(Value);
							}
						}
					}
				});
				return Out;
			}
			void ChangeColumn(const FColumnChange& Change, const std::function<void()>& Check) override
			{
				Check();
				const std::scoped_lock<std::mutex> Lock(Shared->Mutex);
				for (auto& [Id, Row] : Shared->Tables.Table(Change.Table).Rows)
				{
					FVal& Value = Row[Change.Column]; // one that is not there is as one that holds nothing
					Undo.RememberHowToUndo([Name = std::string(Change.Table), Column = std::string(Change.Column), Id, Was = Value](FMemoryTables& Tables)
					{ Tables.Table(Name).Rows[Id][Column] = Was; });
					Value = Change.bEmptied ? FVal{} : AsOtherSort(Value, SortOfField(Change.Type));
				}
			}
			int64_t CountLinks(const std::string& RelationTable) override
			{
				const std::scoped_lock<std::mutex> Lock(Shared->Mutex);
				return NumberAs<int64_t>(Shared->Tables.KeptRelation(RelationTable).Pairs.size());
			}

			void DeleteStored(const FStoredParts& Parts) override
			{
				const std::scoped_lock<std::mutex> Lock(Shared->Mutex);
				for (const std::string& Table : Parts.Tables)
				{ // a model's table or a relation's: the name is in one of the two
					RememberNotes(Table);
					Shared->Tables.NotesOf(Table).clear();
					if (const auto Model = Shared->Tables.TakeTable(Table))
					{
						Undo.RememberHowToUndo([Name = std::string(Table), Model](FMemoryTables& Tables)
						{ Tables.Table(Name) = *Model; });
					}
					if (const auto Relation = Shared->Tables.TakeRelation(Table))
					{
						Undo.RememberHowToUndo([Name = std::string(Table), Relation](FMemoryTables& Tables)
						{ Tables.KeptRelation(Name) = *Relation; });
					}
				}
				for (const auto& [Table, Column] : Parts.Columns)
				{
					RememberNotes(Table);
					ForgetColumn(Shared->Tables.NotesOf(Table), Column);
					for (auto& [Id, Row] : Shared->Tables.Table(Table).Rows)
					{
						if (auto Value = Row.extract(Column); !Value.empty())
						{
							Undo.RememberHowToUndo([Name = std::string(Table), Emptied = std::string(Column), Id, Was = std::move(Value.mapped())](FMemoryTables& Tables)
							{ Tables.Table(Name).Rows[Id][Emptied] = Was; });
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
				const std::scoped_lock<std::mutex> Lock(Shared->Mutex);
				for (const FMovedColumn& One : Moved)
				{
					RememberNotes(One.Table);
					NoteMoveDone(Shared->Tables.NotesOf(One.Table), One);
					MoveCounters(CounterNameStart(One.Table, One.From), CounterNameStart(One.Table, One.To));
				}
			}

			// The counters whose names start with `From` go on under `To`: of two for one record, the one that gave out more.
			// Called with the shared part locked.
			void MoveCounters(const std::string& From, const std::string& To)
			{
				std::map<std::string, int64_t> Moving;
				for (const auto& [Name, Taken] : Shared->Counters)
				{
					if (Name.starts_with(From))
					{
						Moving[To + Name.substr(From.size())] = Taken;
					}
				}
				ForgetCounters({From});
				for (const auto& [Name, Taken] : Moving)
				{
					const auto There = Shared->Counters.find(Name);
					const std::optional<int64_t> Was = There == Shared->Counters.end() ? std::nullopt : std::optional(There->second);
					Undo.RememberHowToUndo([Kept = Shared, Counter = Name, Was](FMemoryTables&)
					{
						Kept->Counters.erase(Counter);
						if (Was)
						{
							Kept->Counters[Counter] = *Was;
						}
					});
					Shared->Counters[Name] = std::max(Taken, Was.value_or(0));
				}
			}

			std::vector<std::string> NamesOfColumn(const std::string& Table, const std::string& Column) override
			{
				const std::scoped_lock<std::mutex> Lock(Shared->Mutex);
				return NamesOfOneColumn(Shared->Tables.NotesOf(Table), Column);
			}

			using IStore::EnsureConstraints;
			std::vector<FStoreConstraint> EnsureConstraints(const std::string& Table, const std::vector<FStoreConstraint>& Rules, bool bNamesOnly) override
			{
				const std::scoped_lock<std::mutex> Lock(Shared->Mutex);
				if (bNamesOnly)
				{
					return Shared->Rules.NamedAsKept(Table, Rules);
				}
				Undo.RememberHowToUndo([Kept = Shared, Name = std::string(Table), Was = Shared->Rules.KeptFor(Table)](FMemoryTables&)
				{ Kept->Rules.Put(Name, Was); });
				return Shared->Rules.Set(Table, Rules);
			}

			void EnsureRelation(const FRelSpec& RelationTable) override
			{
				const std::scoped_lock<std::mutex> Lock(Shared->Mutex);
				const bool bNew = !Shared->Tables.IsRelation(RelationTable.Table);
				bool bSwapped = false;
				Shared->Tables.Relation(RelationTable, bSwapped);
				if (bNew)
				{
					Undo.RememberHowToUndo([Name = std::string(RelationTable.Table)](FMemoryTables& Tables)
					{ Tables.TakeRelation(Name); });
				}
			}

			FIdPairs RelRead(const FRelSpec& RelationTable, const std::vector<st_id>& FirstIds) override
			{
				const auto Lock = HoldStoreLock();
				bool bSwapped = false;
				FIdPairs Out;
				for (const FMemoryPair& Pair : PairsOf(RelationTable, FirstIds, nullptr, bSwapped))
				{
					Out.push_back(bSwapped ? std::make_pair(Pair.second, Pair.first) : Pair);
				}
				std::ranges::stable_sort(Out);
				return Out;
			}

			void RelAdd(const FRelSpec& RelationTable, st_id FirstId, const std::vector<st_id>& SecondIds, bool /*bCertain*/) override
			{
				auto Lock = HoldStoreLock();
				bool bSwapped = false;
				Shared->Tables.Relation(RelationTable, bSwapped);
				std::vector<FMemoryPair> Wanted;
				Wanted.reserve(SecondIds.size());
				for (st_id const SecondId : SecondIds)
				{
					Wanted.push_back(bSwapped ? std::make_pair(SecondId, FirstId) : std::make_pair(FirstId, SecondId));
				}
				KeepPairs(Lock, RelationTable.Table, Wanted);
				FMemoryRelation& Relation = Shared->Tables.Relation(RelationTable, bSwapped);
				std::vector<FMemoryPair> Added;
				for (const FMemoryPair& Pair : Wanted)
				{
					if (!Shared->Tables.IsSeen(Relation, Pair))
					{
						KeepLastSaved(RelationTable.Table, Relation, Pair);
						Relation.Pairs.insert(Pair);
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
				auto Lock = HoldStoreLock();
				bool bSwapped = false;
				const std::vector<FMemoryPair> Hit = PairsOf(RelationTable, FirstIds, SecondIds, bSwapped);
				KeepPairs(Lock, RelationTable.Table, Hit);
				FMemoryRelation& Relation = Shared->Tables.Relation(RelationTable, bSwapped);
				std::vector<FMemoryPair> Removed;
				for (const FMemoryPair& Pair : Hit)
				{
					if (Shared->Tables.IsSeen(Relation, Pair)) // not taken out meanwhile by the one waited for
					{
						KeepLastSaved(RelationTable.Table, Relation, Pair);
						Relation.Pairs.erase(Pair);
						Removed.push_back(Pair);
					}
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
				const auto Lock = HoldStoreLock();
				FIdPairs Out;
				Shared->Tables.ForEachSeen(Shared->Tables.Table(Table), [&](st_id Id, const FMemoryRow& Row)
				{
					const auto Found = Row.find(Column);
					// untested (without): a row has a cell for each column, and a link cleared is nobody's (no parent is 0)
					if (Found != Row.end() && !Found->second.IsNull() && std::ranges::find(Parents, Found->second.IntValue) != Parents.end())
					{
						Out.emplace_back(Found->second.IntValue, Id);
					}
					return true;
				});
				std::ranges::stable_sort(Out);
				return Out;
			}

			st_id NewId(const std::string& Table) override
			{
				const auto Lock = HoldStoreLock();
				return Shared->Tables.Table(Table).Next++; // like a database sequence, a number is not reused after a rollback
			}
			st_id Insert(const std::string& Table, const FRow& Row, const FInsertHint& Hint) override
			{
				const st_id Id = Hint.Id != 0 ? Hint.Id : NewId(Table);
				const auto Lock = HoldStoreLock();
				FMemoryTable& TableData = Shared->Tables.Table(Table);
				if (TableData.Rows.contains(Id))
				{
					throw FStoreRefusal("23505", Table + "_pkey"); // as PostgreSQL refuses it
				}
				PlaceRow(Table, TableData, Id, Row);
				return Id;
			}

			void InsertAt(const std::string& Table, st_id Id, const FRow& Row) override
			{
				const auto Lock = HoldStoreLock();
				FMemoryTable& TableData = Shared->Tables.Table(Table);
				if (TableData.Rows.contains(Id))
				{
					throw FError("inserting a record: table " + Table + " already has a record with id " + std::to_string(Id));
				}
				PlaceRow(Table, TableData, Id, Row);
			}

			void Update(const std::string& Table, const std::vector<st_id>& Ids, const FRow& Vals) override
			{
				FKeptRows Before;
				const auto Lock = ChangeRows(Table, Ids, [&](FMemoryTable&, auto FoundEntry)
				{
					Before.emplace_back(FoundEntry->first, FoundEntry->second);
					for (const auto& [Key, Value] : Vals)
					{
						FoundEntry->second[Key] = Value;
					}
					StampRow(FoundEntry->second);
				});
				FMemoryTable& TableData = Shared->Tables.Table(Table);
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
				FKeptRows Before;
				const auto Lock = ChangeRows(Table, Ids, [&](FMemoryTable& TableData, auto FoundEntry)
				{
					if (Undo.IsOpen())
					{
						Before.emplace_back(FoundEntry->first, std::move(FoundEntry->second));
					}
					TableData.Rows.erase(FoundEntry);
				});
				RememberRows(Table, std::move(Before));
			}

			std::vector<std::vector<FVal>> Read(const std::string& Table, const std::vector<st_id>& Ids,
			                                    const std::vector<std::string>& ColumnList, FLongTexts* LongTexts) override
			{
				const auto Lock = HoldStoreLock();
				const FMemoryTable& TableData = Shared->Tables.Table(Table);
				std::vector<std::vector<FVal>> Out(Ids.size());
				for (size_t Index = 0; Index < Ids.size(); ++Index)
				{
					const FMemoryRow* Row = Shared->Tables.Seen(TableData, Ids.at(Index));
					if (Row == nullptr)
					{
						continue;
					}
					uint64_t Bytes = 0;
					for (size_t At = 0; (LongTexts != nullptr) && At < LongTexts->Columns.size(); ++At)
					{
						const auto Found = Row->find(LongTexts->Columns.at(At).first);
						Bytes += Found == Row->end() ? 0 : Found->second.StringValue.size();
					}
					if ((LongTexts != nullptr) && Bytes > LongTexts->Longest)
					{
						LongTexts->Left.emplace_back(Index, Bytes);
						continue;
					}
					std::vector<FVal>& Line = Out.at(Index);
					for (const std::string& Column : ColumnList)
					{
						const auto Found = Row->find(Column);
						Line.push_back(Found == Row->end() ? FVal{} : Found->second);
					}
					if (ColumnList.empty())
					{
						Line.push_back(FVal{});
					}
				}
				return Out;
			}

			std::vector<st_id> Search(const std::string& Table, const std::vector<FStoreTerm>& Terms, const FStorePage& Page) override
			{
				const auto Lock = HoldStoreLock();
				const FRememberLinks Remembering(Shared->Tables);
				// untested: the quicker way to the records in the order of their ids; SearchSorted finds the same ones
				std::vector<st_id> Out;
				const bool bById = (Page.From == 0) && !Page.bBefore && (Page.Order.empty() || (Page.Order.front().Column == "id" && Page.Order.front().Through.empty() && !Page.Order.front().bDescending));
				if (!Page.bTakeFree)
				{
					Out = bById ? SearchById(Table, Terms, Page) : SearchSorted(Table, Terms, Page);
					if (Page.Held && !Out.empty())
					{
						Page.Held(Out.size() * sizeof(st_id));
					}
					return Out;
				}
				FStorePage Every = Page;
				Every.Limit = 0;
				for (const st_id Id : bById ? SearchById(Table, Terms, Every) : SearchSorted(Table, Terms, Every))
				{
					if ((Page.Limit != 0U) && Out.size() == Page.Limit)
					{
						break;
					}
					const FMemoryRowLocks::EKept Kept = Shared->RowLocks.TakeIfFree(Table, Id, this);
					if (Kept != FMemoryRowLocks::EKept::ByOthers)
					{
						LetGoWhenTakenBack(Table, Id, Kept);
						Out.push_back(Id);
					}
				}
				return Out;
			}

			std::vector<std::vector<FVal>> Group(const std::string& Table, const std::vector<FStoreTerm>& Terms, const std::vector<FStoreGroup>& By,
			                                     const std::vector<FStoreAggregate>& Aggregates, const FStorePage& Page) override
			{
				const auto Lock = HoldStoreLock();
				const FRememberLinks Remembering(Shared->Tables);
				std::vector<std::vector<FVal>> Lines = Page.Sets.empty() ? GroupOnce(Table, Terms, By, Aggregates, Page) : GroupBySets(Table, Terms, By, Aggregates, Page);
				size_t Bytes = 0;
				for (const std::vector<FVal>& Line : Lines)
				{
					Bytes += BytesOf(Line);
				}
				if (Page.Held)
				{
					Page.Held(Bytes);
				}
				return Lines;
			}

			std::vector<std::vector<FVal>> GroupOnce(const std::string& Table, const std::vector<FStoreTerm>& Terms, const std::vector<FStoreGroup>& By,
			                                         const std::vector<FStoreAggregate>& Aggregates, const FStorePage& Page)
			{
				FMemoryGrouping Grouping(Shared->Tables, By, Aggregates);
				Shared->Tables.ForEachSeen(Shared->Tables.Table(Table), [&](st_id Id, const FMemoryRow& Row)
				{
					if (Shared->Tables.MeetsConditions(Id, Row, Terms))
					{
						Grouping.Add(Id, Row);
					}
					return true;
				});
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
					const uint64_t Set = Page.Sets.at(SetIndex);
					std::vector<FStoreGroup> Own;
					for (size_t Index = 0; Index < By.size(); ++Index)
					{
						if ((Set >> Index & 1U) != 0U)
						{
							Own.push_back(By.at(Index));
						}
					}
					for (std::vector<FVal>& Line : GroupOnce(Table, Terms, Own, Aggregates, FStorePage{}))
					{
						std::vector<FVal> Whole{FVal::OfInt(NumberAs<int64_t>(SetIndex))};
						size_t Taken = 0;
						for (size_t Index = 0; Index < By.size(); ++Index)
						{
							Whole.push_back(((Set >> Index & 1U) != 0U) ? std::move(Line.at(Taken++)) : FVal{});
						}
						Whole.insert(Whole.end(), std::make_move_iterator(Line.begin() + NumberAs<std::ptrdiff_t>(Taken)), std::make_move_iterator(Line.end()));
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
				const auto Lock = HoldStoreLock();
				const FRememberLinks Remembering(Shared->Tables);
				int64_t Total = 0;
				Shared->Tables.ForEachSeen(Shared->Tables.Table(Table), [&](st_id Id, const FMemoryRow& Row)
				{
					Total += Shared->Tables.MeetsConditions(Id, Row, Terms) ? 1 : 0;
					return !Most || std::cmp_less(Total, Most);
				});
				return Total;
			}

		private:
			static constexpr const char* ServerTable = "strata_server";
			const std::string WrongTable = "strata_wrong_password";
			const std::string TryTable = "strata_classes_try";
			std::vector<st_id> RowsWith(const std::string& Table, const char* Column, const std::string& Text)
			{
				return Search(Table, {FStoreTerm{.Column = Column, .OperatorCode = ST_EQ, .Value = FVal::OfStr(Text)}}, FStorePage{});
			}
			// Takes the first of these moments that is this one off them, if there is one.
			static void TakeMomentOff(std::vector<double>& Moments, double Moment)
			{
				const auto Found = std::ranges::find(Moments, Moment);
				if (Found != Moments.end())
				{
					Moments.erase(Found);
				}
			}
			// Of a key that is held: this, or no row where there is nothing to keep.
			void PutWrongPasswords(const std::string& Key, const FWrongKept& Kept)
			{
				Remove(WrongTable, RowsWith(WrongTable, "key", Key));
				if (Kept.Wrong > 0 || !Kept.UnderWay.empty())
				{
					std::string UnderWay;
					for (const double Moment : Kept.UnderWay)
					{
						UnderWay += OfFraction(Moment).Text() + ","; // the digits that give it back
					}
					Insert(WrongTable, {{"key", FVal::OfStr(Key)}, {"wrong", OfFraction(Kept.Wrong)}, {"at", OfFraction(Kept.At)}, {"under_way", FVal::OfStr(UnderWay)}, {"starts", OfFraction(Kept.Starts)}}, FInsertHint{});
				}
			}
			std::vector<st_id> ServersMarked(const std::string& Mark)
			{
				return RowsWith(ServerTable, "mark", Mark);
			}

			static constexpr std::string_view KeyRow = "a key: "; // a name kept is a row of no table: no table's name has a space in it
			// The notes of a table's renamed columns, given back if the transaction is taken back (under the store's lock).
			void RememberNotes(const std::string& Table)
			{
				Undo.RememberHowToUndo([Name = std::string(Table), Was = std::make_shared<const FColumnNotes>(Shared->Tables.NotesOf(Table))](FMemoryTables& Tables)
				{ Tables.NotesOf(Name) = *Was; });
			}

			using FKeptRows = std::vector<std::pair<st_id, FMemoryRow>>;

			// Whoever calls holds the store's lock. "" takes the build away.
			void PutBuild(const std::string& App, const std::string& Build)
			{
				if (Build.empty())
				{
					Shared->AppBuilds.erase(App);
				}
				else
				{
					Shared->AppBuilds[App] = Build;
				}
			}

			// The store's lock, with the rows read from now on as this transaction sees them (338).
			std::unique_lock<std::mutex> HoldStoreLock()
			{
				std::unique_lock<std::mutex> Lock(Shared->Mutex);
				Shared->Tables.ReadFor(this);
				return Lock;
			}

			void EndTransaction()
			{
				BuildsBefore.clear();
				Shared->Tables.ForgetLastSaved(Written);
				Written.clear(); // untested: only quicker, as no version kept is this connection's once it has ended
				OwnStamps.clear();
				NumberToSave = 0;
				Undo.End();
				Shared->RowLocks.LetGo(this);
				Shared->ClassesLock.LetGo(this);
			}

			// A row that a transaction changes is its own until it ends, as with PostgreSQL: taking its change back puts back the
			// row as it was before, which would undo what another had saved of it in between. Those of the rows that it sees,
			// the ones it changes; a row another made and has not saved is not there for it, and is not waited for (338).
			std::vector<st_id> KeepRows(std::unique_lock<std::mutex>& Lock, const std::string& Table, const std::vector<st_id>& Ids)
			{
				std::vector<st_id> Seen;
				std::ranges::copy_if(Ids, std::back_inserter(Seen), [&](st_id Id)
				{ return Shared->Tables.Seen(Shared->Tables.Table(Table), Id) != nullptr; });
				for (const st_id Id : Undo.IsOpen() ? Seen : std::vector<st_id>())
				{
					KeepRow(Lock, Table, Id);
				}
				return Seen;
			}
			// Keeps those of the rows that this transaction sees (KeepRows), and gives each that is still there after the waits to
			// Change, once what it was last saved as is kept for the others. The store's lock stays held.
			template <class F>
			std::unique_lock<std::mutex> ChangeRows(const std::string& Table, const std::vector<st_id>& Ids, const F& Change)
			{
				auto Lock = HoldStoreLock();
				const std::vector<st_id> Seen = KeepRows(Lock, Table, Ids);
				FMemoryTable& TableData = Shared->Tables.Table(Table);
				for (const st_id Id : Seen)
				{
					const auto FoundEntry = TableData.Rows.find(Id);
					if (FoundEntry != TableData.Rows.end()) // not taken out by the one waited for
					{
						KeepLastSaved(Table, TableData, Id);
						Change(TableData, FoundEntry);
					}
				}
				return Lock;
			}
			// A pair of a relation table is kept as a row is: who adds or takes out the same pair waits for its writer to end.
			void KeepPairs(std::unique_lock<std::mutex>& Lock, const std::string& Table, const std::vector<FMemoryPair>& Pairs)
			{
				for (const FMemoryPair& Pair : Undo.IsOpen() ? Pairs : std::vector<FMemoryPair>())
				{
					KeepRow(Lock, Table + " " + std::to_string(Pair.first), Pair.second); // no table's name has a space in it
				}
			}
			// Keeps a row, or a key, until the transaction ends, or until it is taken back to a savepoint set before (418).
			void KeepRow(std::unique_lock<std::mutex>& Lock, const std::string& Table, st_id Id)
			{
				const auto AtMost = Shared->ClassesLock.IsAlone(this) ? std::optional(std::chrono::milliseconds(ClassesAloneLimits().Table.load())) : std::nullopt;
				LetGoWhenTakenBack(Table, Id, Shared->RowLocks.Take(Lock, Table, Id, this, AtMost));
				Shared->Tables.ReadFor(this); // others may have read while this waited
			}
			// Before this transaction first writes a row or a pair, what the others go on seeing until it ends (338).
			template <class TKept, class TKey>
			void KeepLastSaved(const std::string& Table, TKept& Kept, const TKey& Key)
			{
				if (Undo.IsOpen())
				{
					Shared->Tables.KeepLastSaved(Kept, Key);
					Written.insert(Table);
				}
			}
			// The pairs this transaction sees, as they are kept, of the records `FirstIds` and, when given, `SecondIds` on the
			// other side.
			std::vector<FMemoryPair> PairsOf(const FRelSpec& RelationTable, const std::vector<st_id>& FirstIds, const std::vector<st_id>* SecondIds, bool& bSwapped)
			{
				std::vector<FMemoryPair> Out;
				Shared->Tables.ForEachSeen(Shared->Tables.Relation(RelationTable, bSwapped), [&](const FMemoryPair& Pair)
				{
					const st_id Mine = bSwapped ? Pair.second : Pair.first;
					const st_id Other = bSwapped ? Pair.first : Pair.second;
					if (std::ranges::find(FirstIds, Mine) != FirstIds.end() &&
					    (!SecondIds || std::ranges::find(*SecondIds, Other) != SecondIds->end()))
					{
						Out.push_back(Pair);
					}
				});
				return Out;
			}
			// As PostgreSQL does, taking back to a savepoint lets go of what was kept after it, and only of that.
			void LetGoWhenTakenBack(const std::string& Table, st_id Id, FMemoryRowLocks::EKept Kept)
			{
				if (Kept == FMemoryRowLocks::EKept::Now)
				{
					Undo.RememberHowToUndo([this, Name = std::string(Table), Id](FMemoryTables&)
					{ Shared->RowLocks.LetGoOfOne(Name, Id); });
				}
			}

			// These rows were changed or taken out: how they were.
			void RememberRows(const std::string& Table, FKeptRows&& Before)
			{
				if (!Before.empty())
				{
					Undo.RememberHowToUndo([Name = std::string(Table), Kept = std::move(Before)](FMemoryTables& Tables)
					{
						for (const auto& [Id, Fields] : Kept)
						{
							Tables.Table(Name).Rows[Id] = Fields;
						}
					});
				}
			}

			// Puts a row under an id that is free, checks the table's rules, and remembers how to take it out again.
			// A row that was made or changed is another version of itself, and this transaction's own until it ends.
			void StampRow(FMemoryRow& Row)
			{
				Row[StampName()] = FVal::OfInt(++Shared->LastStamp);
				if (Undo.IsOpen()) // untested (always so): the records layer writes only inside a transaction
				{
					OwnStamps.insert(Shared->LastStamp);
				}
			}

			void PlaceRow(const std::string& Table, FMemoryTable& TableData, st_id Id, const FRow& Row)
			{
				KeepLastSaved(Table, TableData, Id);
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
				Undo.RememberHowToUndo([Name = std::string(Table), Id](FMemoryTables& Tables)
				{ Tables.Table(Name).Rows.erase(Id); });
			}

			// Rows are kept in the order of their ids: it stops as soon as the page is full.
			std::vector<st_id> SearchById(const std::string& Table, const std::vector<FStoreTerm>& Terms, const FStorePage& Page)
			{
				std::vector<st_id> Out;
				uint32_t Skipped = 0;
				Shared->Tables.ForEachSeen(Shared->Tables.Table(Table), [&](st_id Id, const FMemoryRow& Row)
				{
					if (!Shared->Tables.MeetsConditions(Id, Row, Terms))
					{
						return true;
					}
					if (Skipped < Page.Offset)
					{
						++Skipped;
						return true;
					}
					Out.push_back(Id);
					return !Page.Limit || Out.size() < Page.Limit;
				});
				return Out;
			}

			using FFoundRow = std::pair<st_id, const FMemoryRow*>;

			// Whether one row comes before another in an order; the smaller id does where that says nothing.
			[[nodiscard]] bool StandsBefore(const FFoundRow& Left, const FFoundRow& Right, const std::vector<FStoreOrder>& Order) const
			{
				for (const FStoreOrder& Key : Order)
				{
					const FVal LeftValue = Shared->Tables.CellAt(Left.first, *Left.second, Key.Through, Key.Column);
					const FVal RightValue = Shared->Tables.CellAt(Right.first, *Right.second, Key.Through, Key.Column);
					// A record without a value counts as larger than any value.
					const int Compared = LeftValue.IsNull() || RightValue.IsNull()
					                         ? (LeftValue.IsNull() ? 1 : 0) - (RightValue.IsNull() ? 1 : 0)
					                         : Compare(LeftValue, RightValue);
					if (Compared != 0)
					{
						return Key.bDescending ? Compared > 0 : Compared < 0;
					}
				}
				return Left.first < Right.first;
			}

			std::vector<st_id> SearchSorted(const std::string& Table, const std::vector<FStoreTerm>& Terms, const FStorePage& Page)
			{
				std::vector<st_id> Out;
				std::vector<FFoundRow> Found;
				Shared->Tables.ForEachSeen(Shared->Tables.Table(Table), [&](st_id Id, const FMemoryRow& Row)
				{
					if (Shared->Tables.MeetsConditions(Id, Row, Terms))
					{
						Found.emplace_back(Id, &Row);
					}
					return true;
				});
				std::ranges::stable_sort(Found, [&](const FFoundRow& Left, const FFoundRow& Right)
				{ return StandsBefore(Left, Right, Page.Order); });
				const auto [First, Last] = CutOf(Found, Page);
				for (size_t Index = First; Index < Last && ((Page.Limit == 0U) || Out.size() < Page.Limit); ++Index)
				{
					Out.push_back(Found.at(Index).first);
				}
				return Out;
			}

			// The first of the records found that the page may take, and the one after its last. None where the search does not
			// find the record the page starts at.
			static std::pair<size_t, size_t> CutOf(const std::vector<FFoundRow>& Found, const FStorePage& Page)
			{
				if (Page.bBefore && (Page.From == 0))
				{ // the last page: as many as asked for, up to the end
					if (Page.Offset != 0U)
					{
						throw FError("a search that ends where the records do skips none");
					}
					return {(Page.Limit != 0U) && Found.size() > Page.Limit ? Found.size() - Page.Limit : 0, Found.size()};
				}
				if (Page.From != 0)
				{
					if (Page.Offset != 0U)
					{
						throw FError("a search that starts at a record skips none");
					}
					const auto Start = std::ranges::find_if(Found, [&](const auto& One) noexcept
					{ return One.first == Page.From; });
					if (Start == Found.end())
					{
						return {size_t{0}, size_t{0}};
					}
					const auto At = NumberAs<size_t>(Start - Found.begin());
					if (Page.bBefore)
					{
						return {(Page.Limit != 0U) && At > Page.Limit ? At - Page.Limit : 0, At};
					}
					return {At, Found.size()};
				}
				return {Page.Offset, Found.size()};
			}

			std::shared_ptr<FSharedMemory> Shared;
			FMemoryUndo Undo{};
			std::unordered_set<int64_t> OwnStamps{};                         // of the rows this transaction made or changed
			std::set<std::string> Written{};                                 // the tables and relation tables it wrote rows or pairs of
			int64_t NumberTold = 0, NumberToSave = 0;                        // of the classes: what Begin found, and what NewClassesNumber gave, 0 for none
			std::string DigestToSave{};                                      // what goes beside that
			std::vector<std::pair<std::string, std::string>> BuildsBefore{}; // KeepAppBuild's in this transaction: each app's build before
		};

	} // namespace

	std::unique_ptr<IStore> MakeMemoryStore(const std::string& Name)
	{
		if (Name.empty())
		{
			return std::make_unique<FMemoryStore>(std::make_shared<FSharedMemory>());
		}
		// A named store outlives the database that used it, so a test can close and open it again.
		static constinit std::mutex KeptMutex;
		static TKeptToTheEnd<std::map<std::string, std::shared_ptr<FSharedMemory>>> const Kept; // rows of tests
		const std::scoped_lock<std::mutex> Lock(KeptMutex);
		std::shared_ptr<FSharedMemory>& Data = (*Kept)[Name];
		if (!Data)
		{
			Data = std::make_shared<FSharedMemory>();
		}
		return std::make_unique<FMemoryStore>(Data);
	}

} // namespace Strata::Core
