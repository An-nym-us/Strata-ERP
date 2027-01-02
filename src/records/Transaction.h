// The transaction of an environment: the connection it goes over, the savepoints set in it, and the records that are there
// for as long as it lasts.
#pragma once

#include "records/ClassesAlone.h"
#include "records/Connections.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <unordered_set>
#include <vector>

namespace Strata::Core
{

	struct FDatabase;
	struct FModelClass;
	class FRegistry;

	class FTransaction
	{
	public:
		// `InClasses`: those the work is done with, which live as long as this.
		FTransaction(FDatabase* In, const FRegistry* InClasses)
			: Database(In), Classes(InClasses)
		{
		}
		FTransaction(const FTransaction&) = delete;
		FTransaction& operator=(const FTransaction&) = delete;
		FTransaction(FTransaction&&) = delete;
		FTransaction& operator=(FTransaction&&) = delete;
		~FTransaction() = default;

		// Its work only reads, and is asked of a database that is only read from where there is one (FConnections::ReadFrom).
		// Said before the first use of storage, by whoever does the work again on the main one when any of it goes wrong.
		void OnlyRead() noexcept
		{
			bOnlyReads = true;
		}
		// Its work is right with any classes, and goes on where the database is worked with others by now: that a running job
		// lives, and how it ended.
		void GoOnWithAnyClasses() noexcept
		{
			bAnyClasses = true;
		}
		[[nodiscard]] bool GoesOnWithAnyClasses() const noexcept
		{
			return bAnyClasses;
		}
		// Whether one that was to begin found that the database is worked with other classes than these.
		[[nodiscard]] bool HasOtherClasses() const noexcept
		{
			return bOtherClasses;
		}
		// The connection, with the transaction open on it: both start at the first use of storage and last until End(). Throws
		// OtherClassesWords() where the database is worked with other classes than the environment has.
		IStore& Store();
		[[nodiscard]] bool IsOpen() const noexcept
		{
			return bOpen;
		}
		// When it began: every record it touches gets this time.
		[[nodiscard]] int64_t BeganAt() const noexcept
		{
			return Began;
		}
		// The database is the truth, and rights and settings kept in memory are copies: what it had noted of changes to them
		// when the transaction began says whether they still hold (IStore::ChangesNoted).
		const std::string& NotedChanges()
		{
			// untested (always so): the connection it has is the one it gets
			if (!bOpen)
			{
				Store();
			}
			return Noted;
		}
		// Asks what is noted by now, so that rights another server took away meanwhile are gone for what comes next (602).
		void AskChangesAgain();
		// Commits it, or takes back all of it, and hands the connection back for other environments to use.
		void End(bool bKeep);
		// From now on, in this transaction and those after it, a statement that takes longer is stopped (IStore::LimitTime).
		void LimitTime(int Milliseconds);
		// Throws while it is lent or borrowed: neither side may end it under the other, which would go on with no transaction.
		void RequireUnshared() const;

		// Sets a savepoint and gives its number, never 0.
		uint32_t SetSavepoint();
		// A number as for a savepoint, which the database is not told of (FMadeTogether::bInOneGo): it ends as one does, and
		// nobody goes back to it.
		uint32_t MarkStep();
		// Whether this open one is such a mark.
		[[nodiscard]] bool IsStepOnly(uint32_t Number) const noexcept
		{
			return std::ranges::find(Steps, Number) != Steps.end();
		}
		// The number of the one set last, open or not; 0: none was. Whatever is done now is undone by going back to that one or
		// to one before it.
		[[nodiscard]] uint32_t LatestSavepoint() const noexcept
		{
			return LastSavepoint;
		}
		// The savepoint with this number is done with, and so are those set after it. Gives its name, which RollbackTo() and
		// Release() take; throws when it is not open any more.
		std::string CloseSavepoint(uint32_t Number);
		void RollbackTo(const std::string& Savepoint)
		{
			Connection->RollbackTo(Savepoint);
		}
		void Release(const std::string& Savepoint)
		{
			Connection->Release(Savepoint);
		}

		// Another environment goes on in this transaction, on this connection, until it is taken back: nothing else reaches
		// storage from here meanwhile.
		void LendTo(FTransaction& Borrower);
		void TakeBack(FTransaction& Borrower) noexcept;

		// The groups of the bytes of files it holds (HoldBytes in Files.h).
		[[nodiscard]] const std::set<int>& BytesGroups() const noexcept
		{
			return HeldBytesGroups;
		}
		void NoteBytesGroup(int Group)
		{
			HeldBytesGroups.insert(Group);
		}

		// Records that are there until the transaction ends: it made them, or the database let a row link to them and keeps
		// them since. A link to one cannot be refused.
		bool IsThere(const FModelClass* Model, st_id Id) const;
		void NoteThere(const FModelClass* Model, st_id Id);
		void ForgetThere() noexcept
		{
			There.clear();
		}
		// Some of this model's were deleted.
		void ForgetThere(const FModelClass* Model);

	private:
		void Open();
		void BeginAlone(FConnections& Connections, std::unique_ptr<IStore>& Taken);
		void RefuseOtherClasses(FConnections& Connections, std::unique_ptr<IStore>& Taken);

		FDatabase* Database;
		const FRegistry* Classes;
		FClassesAlone::FHold ClassesHold{}; // of one that has the classes alone: let go of once its connection is
		FConnectionTurn Turn{};             // held from the first connection to the end of the transaction; declared first, left last
		std::unique_ptr<IStore> Connection{};
		int TimeLimit = 0; // milliseconds a statement may take; 0: no limit
		uint32_t LastSavepoint = 0;
		bool bOnlyReads = false; // which connections its own is taken from, and given back to
		bool bTakenBack = false; // of work that only reads: some of it was, or could not be kept, so that none of it counts
		bool bAnyClasses = false;
		bool bOtherClasses = false;
		bool bOpen = false;
		bool bLent = false;
		bool bBorrowed = false;
		int64_t Began = 0;
		uint64_t TablesThen = 0; // how often tables had gone when the connection was taken (FConnections)
		std::string Noted{};
		std::vector<uint32_t> Savepoints{}; // the open ones, oldest first
		std::vector<uint32_t> Steps{};      // those of them the database does not know
		std::set<int> HeldBytesGroups{};
		std::vector<std::unordered_set<st_id>> There{}; // by the model's place in the registry
	};

} // namespace Strata::Core
