// The connections of a database while the one that changes tables is opened again: a request that opens a connection of its
// own meanwhile works with what it was opened from to the end (512).
#include "Harness.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "records/Connections.h"
#include "storage/Store.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;
using namespace Strata::Core;

// What the stores below do, seen from the test.
struct FConnectWatch
{
	FConnectWatch() = default;
	FConnectWatch(const FConnectWatch&) = delete;
	FConnectWatch& operator=(const FConnectWatch&) = delete;
	FConnectWatch(FConnectWatch&&) = delete;
	FConnectWatch& operator=(FConnectWatch&&) = delete;
	~FConnectWatch() = default;

	std::atomic<bool> bAlive = true;   // what Alive() says
	std::atomic<int> HeldConnects = 1; // so many Connect() calls wait until bGoOn
	std::atomic<bool> bGoOn = false;
	std::atomic<bool> bFreedWhileConnecting = false;
	std::atomic<const void*> Connecting = nullptr; // the store whose Connect() waits
};

namespace
{

	// A store that opens further connections only when the test lets it, and can be found dropped. Nothing else is asked of it.
	class FConnectingStore final : public Core::IStore
	{
	public:
		explicit FConnectingStore(std::shared_ptr<FConnectWatch> InWatch) noexcept
			: Watch(std::move(InWatch))
		{
		}
		~FConnectingStore() override
		{
			if (Watch->Connecting == this)
			{
				Watch->bFreedWhileConnecting = true;
			}
		}
		FConnectingStore(const FConnectingStore&) = delete;
		FConnectingStore& operator=(const FConnectingStore&) = delete;
		FConnectingStore(FConnectingStore&&) = delete;
		FConnectingStore& operator=(FConnectingStore&&) = delete;

		// Nothing of this store is touched after the wait: it may be gone by then, which is what the test looks for.
		std::unique_ptr<Core::IStore> Connect() override
		{
			const std::shared_ptr<FConnectWatch> Seen = Watch;
			if (Seen->HeldConnects.fetch_sub(1) > 0)
			{
				Seen->Connecting = this;
				Becomes([&]() noexcept
				{ return Seen->bGoOn.load(); });
				if (!Seen->bFreedWhileConnecting)
				{
					Seen->Connecting = nullptr;
				}
			}
			return std::make_unique<FConnectingStore>(Seen);
		}
		bool Alive() noexcept override
		{
			return Watch->bAlive;
		}
		void Begin() override
		{
			Refuse();
		}
		void Commit() override
		{
			Refuse();
		}
		void Rollback() noexcept override
		{
		}
		void Savepoint(const std::string& /*Name*/) override
		{
			Refuse();
		}
		void RollbackTo(const std::string& /*Name*/) override
		{
			Refuse();
		}
		void Release(const std::string& /*Name*/) override
		{
			Refuse();
		}
		std::vector<FMovedColumn> EnsureTable(const std::string& /*Table*/, const std::vector<FColumnSpec>& /*ColumnList*/) override
		{
			Refuse();
			return {};
		}
		std::vector<FMovedColumn> MovesWaiting(const std::string& /*Table*/, const std::vector<FColumnSpec>& /*ColumnList*/) override
		{
			Refuse();
			return {};
		}
		void ForgetKinds(const std::string& /*Table*/) override
		{
			Refuse();
		}
		void DeleteStored(const FStoredParts& /*Parts*/) override
		{
			Refuse();
		}
		std::string RunningSince() override
		{
			Refuse();
			return {};
		}
		std::vector<std::string> NamesOfColumn(const std::string& /*Table*/, const std::string& /*Column*/) override
		{
			Refuse();
			return {};
		}
		void NoteMovesDone(const std::vector<FMovedColumn>& /*Moved*/) override
		{
			Refuse();
		}
		st_id NewId(const std::string& /*Table*/) override
		{
			Refuse();
			return {};
		}
		st_id Insert(const std::string& /*Table*/, const FRow& /*Row*/, const FInsertHint& /*Hint*/) override
		{
			Refuse();
			return {};
		}
		void InsertAt(const std::string& /*Table*/, st_id /*Id*/, const FRow& /*Row*/) override
		{
			Refuse();
		}
		void Update(const std::string& /*Table*/, const std::vector<st_id>& /*Ids*/, const FRow& /*Vals*/) override
		{
			Refuse();
		}
		void Remove(const std::string& /*Table*/, const std::vector<st_id>& /*Ids*/) override
		{
			Refuse();
		}
		bool Reusable() noexcept override
		{
			return true;
		}
		void LimitTime(int /*Milliseconds*/) override
		{
			Refuse();
		}
		void LimitLockWait(int /*Milliseconds*/) override
		{
			Refuse();
		}
		void LiftTimeLimits() override
		{
			Refuse();
		}
		void EnsureReference(const std::string& /*Table*/, const std::string& /*Column*/, const std::string& /*Target*/, uint32_t /*Ondelete*/) override
		{
			Refuse();
		}
		void DropReference(const std::string& /*Table*/, const std::string& /*Column*/) override
		{
			Refuse();
		}
		void EnsureIndex(const std::string& /*Table*/, const std::string& /*Column*/, bool /*bAnyPart*/) override
		{
			Refuse();
		}
		void EnsureWatched(const std::vector<FWatchedTable>& /*Tables*/) override
		{
			Refuse();
		}
		void BeginBatch() override
		{
			Refuse();
		}
		void EndBatch(bool /*bKeep*/) override
		{
			Refuse();
		}
		int64_t BytesOnDisk() override
		{
			Refuse();
			return {};
		}
		void BeginBeside() override
		{
			Begin();
		}
		bool BeginWithClassesAlone(std::chrono::milliseconds /*AtMost*/) override
		{
			Refuse();
			return {};
		}
		int64_t ClassesNumber() override
		{
			Refuse();
			return {};
		}
		using IStore::ClassesNumberNow;
		int64_t ClassesNumberNow(std::string& /*Digest*/) override
		{
			Refuse();
			return {};
		}
		int64_t NewClassesNumber(const std::string& /*Digest*/) override
		{
			Refuse();
			return {};
		}
		std::string ChangesNoted() override
		{
			Refuse();
			return {};
		}
		std::string ChangesNotedNow() override
		{
			Refuse();
			return {};
		}
		std::vector<std::string> LoadApps() override
		{
			Refuse();
			return {};
		}
		void SaveApps(const std::set<std::string>& /*Apps*/) override
		{
			Refuse();
		}
		void LockRows(const std::string& /*Table*/, const std::vector<st_id>& /*Ids*/, bool /*bShared*/) override
		{
			Refuse();
		}
		std::vector<std::vector<FVal>> Read(const std::string& /*Table*/, const std::vector<st_id>& /*Ids*/, const std::vector<std::string>& /*ColumnList*/, FLongTexts* /*LongTexts*/) override
		{
			Refuse();
			return {};
		}
		std::vector<st_id> Search(const std::string& /*Table*/, const std::vector<FStoreTerm>& /*Terms*/, const FStorePage& /*Page*/) override
		{
			Refuse();
			return {};
		}
		int64_t Count(const std::string& /*Table*/, const std::vector<FStoreTerm>& /*Terms*/, uint32_t /*Most*/) override
		{
			Refuse();
			return {};
		}
		std::vector<std::vector<FVal>> Group(const std::string& /*Table*/, const std::vector<FStoreTerm>& /*Terms*/, const std::vector<FStoreGroup>& /*By*/, const std::vector<FStoreAggregate>& /*Aggregates*/, const FStorePage& /*Page*/) override
		{
			Refuse();
			return {};
		}
		void EnsureRelation(const FRelSpec& /*RelationTable*/) override
		{
			Refuse();
		}
		FIdPairs RelRead(const FRelSpec& /*RelationTable*/, const std::vector<st_id>& /*FirstIds*/) override
		{
			Refuse();
			return {};
		}
		void RelAdd(const FRelSpec& /*RelationTable*/, st_id /*FirstId*/, const std::vector<st_id>& /*SecondIds*/, bool /*bCertain*/) override
		{
			Refuse();
		}
		void RelRemove(const FRelSpec& /*RelationTable*/, const std::vector<st_id>& /*FirstIds*/, const std::vector<st_id>* /*SecondIds*/) override
		{
			Refuse();
		}
		FIdPairs Children(const std::string& /*Table*/, const std::string& /*Column*/, const std::vector<st_id>& /*Parents*/) override
		{
			Refuse();
			return {};
		}
		void LockRow(const std::string& /*Table*/, st_id /*Id*/) override
		{
			Refuse();
		}
		void LockKey(const std::string& /*Key*/) override
		{
			Refuse();
		}
		bool TakeKeyIfFree(const std::string& /*Key*/) override
		{
			Refuse();
			return {};
		}
		std::vector<st_id> LockUnchanged(const std::string& /*Table*/, const std::vector<st_id>& /*Ids*/, const std::vector<int64_t>& /*Stamps*/) override
		{
			Refuse();
			return {};
		}
		void RenewStamps(const std::string& /*Table*/, const std::vector<st_id>& /*Ids*/, const std::vector<int64_t>& /*Stamps*/) override
		{
			Refuse();
		}
		int64_t TakeFromCounter(const FCounter& /*Of*/) override
		{
			Refuse();
			return {};
		}
		void LockCounter(const FCounter& /*Of*/) override
		{
			Refuse();
		}
		int64_t CounterTaken(const FCounter& /*Of*/) override
		{
			Refuse();
			return {};
		}
		void ForgetCounter(const FCounter& /*Of*/) override
		{
			Refuse();
		}
		std::string Fingerprint() override
		{
			Refuse();
			return {};
		}
		bool KnowsUnicodeCapitals() override
		{
			Refuse();
			return {};
		}
		int64_t ClockMicros() override
		{
			Refuse();
			return {};
		}
		std::string KeptSecret(std::string_view /*Name*/) override
		{
			Refuse();
			return {};
		}
		std::map<std::string, std::map<std::string, Core::EColumnSort>> ColumnSorts() override
		{
			Refuse();
			return {};
		}
		void ChangeColumn(const Core::FColumnChange& /*Change*/, const std::function<void()>& /*Check*/) override
		{
			Refuse();
		}
		std::vector<Core::FFieldNote> LoadFieldNotes() override
		{
			Refuse();
			return {};
		}
		void KeepFieldNotes(const std::vector<Core::FFieldNote>& /*Notes*/) override
		{
			Refuse();
		}
		int64_t CountLinks(const std::string& /*RelationTable*/) override
		{
			Refuse();
			return 0;
		}
		std::map<std::string, std::string> LoadAppBuilds() override
		{
			Refuse();
			return {};
		}
		void KeepAppBuild(const std::string& /*App*/, const std::string& /*Build*/) override
		{
			Refuse();
		}
		void JoinServers(const std::string& /*Mark*/) override
		{
			Refuse();
		}
		bool BeatAsServer(const std::string& /*Mark*/) override
		{
			Refuse();
			return {};
		}
		bool HoldFirstPlace(const std::string& /*Mark*/) override
		{
			Refuse();
			return {};
		}
		void RemoveSilentServers(int64_t /*Milliseconds*/) override
		{
			Refuse();
		}
		void LeaveServers(const std::string& /*Mark*/) override
		{
			Refuse();
		}
		std::vector<Core::FWrongKept> LoadWrongPasswords(const std::vector<Core::FWrongKey>& /*Keys*/) override
		{
			Refuse();
			return {};
		}
		void CountWrongPasswords(const std::vector<Core::FWrongKey>& /*Keys*/) override
		{
			Refuse();
		}
		void ForgetWrongPasswords(double /*Before*/) override
		{
			Refuse();
		}
		void HoldWrongPasswords(const std::string& /*Key*/) override
		{
			Refuse();
		}
		void NoteAttempts(const std::string& /*Key*/, const std::vector<double>& /*UnderWay*/, double /*Starts*/) override
		{
			Refuse();
		}
		void EndAttempt(const std::string& /*Key*/, double /*Started*/, bool /*bForget*/) override
		{
			Refuse();
		}
		std::vector<int64_t> ClassesTries(int64_t /*Since*/) override
		{
			Refuse();
			return {};
		}
		void NoteClassesTry(int64_t /*At*/, int64_t /*Until*/) override
		{
			Refuse();
		}

	private:
		// Whatever is asked of a store that is only opened and closed.
		void Refuse() const
		{
			if (Watch)
			{
				throw FError("not asked of this store");
			}
		}

		std::shared_ptr<FConnectWatch> Watch;
	};

	void StorageConnectionsTestsEach()
	{
		Run("connections: a request that opens a connection while the one that changes tables is opened again keeps what it opens from", []
		{
			const auto Watch = std::make_shared<FConnectWatch>();
			Core::FConnections Pool(std::make_unique<FConnectingStore>(Watch));
			std::unique_ptr<Core::IStore> Taken;
			std::thread Request([&]
			{
				uint64_t TablesThen = 0;
				Taken = Pool.Take(TablesThen); // none waits: a new one is opened from the schema's
			});
			CHECK(Becomes([&]() noexcept
			{ return Watch->Connecting.load() != nullptr; }));
			Watch->bAlive = false; // the database server dropped it: the planner opens it again
			const Core::IStore& Again = Pool.LiveSchema();
			CHECK(Watch->Connecting.load() != &Again);
			Watch->bGoOn = true;
			Request.join();
			CHECK(!Watch->bFreedWhileConnecting);
			CHECK(Taken != nullptr);
		});
	}
} // namespace

extern const FArea StorageConnectionsTests;
constinit const FArea StorageConnectionsTests("connections", {}, StorageConnectionsTestsEach);
