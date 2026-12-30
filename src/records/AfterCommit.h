// What follows once an environment's transaction is committed: open screens hear of the records that changed, the bytes of
// deleted files go, and whoever runs background jobs looks for the new ones. What is taken back takes the bytes it stored with it.
#pragma once

#include <Strata/Sdk.h>

#include <algorithm>
#include <cstdint>
#include <list>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{

	struct FDatabase;
	struct FModelClass;

	class FAfterCommit
	{
	public:
		// These records were changed, made or deleted, or got another line in a list (src/live/ChangeLog.h). Many of one model
		// become "any of them" (the id 0).
		void NoteTouched(const FModelClass* Model, TListView<const st_id> Ids);
		// Files were deleted: their bytes go with RemoveNotedFiles, so many lots of them now.
		void NoteFilesGoing(int Lots = 1) noexcept
		{
			LotsGoing = std::max(LotsGoing, Lots);
		}
		// Bytes were put in the file store under this key for a row not saved yet, after the savepoint with this number
		// (0: none) was set: they go again when the transaction, or that savepoint, is taken back.
		void NoteBytesStored(std::string Key, uint32_t Savepoint)
		{
			Stored.push_back({.Key = std::move(Key), .Savepoint = Savepoint});
		}
		// Whether this transaction put bytes in the file store under this key, for a row it makes.
		[[nodiscard]] bool HasStored(std::string_view Key) const
		{
			return std::ranges::any_of(Stored, [&](const FStoredBytes& One) noexcept
			{ return One.Key == Key; });
		}
		// The savepoint with this number was gone back to: the bytes stored since go.
		void TakeBackBytesSince(uint32_t Savepoint);
		// Whether the commit went through cannot be told: the bytes stay, and the daily clean-up does not know them.
		void LetBytesStay() noexcept
		{
			Stored.clear(); // untested: only a lost connection during a commit leaves this unsure
		}
		// A background job was written down.
		void NoteJobPlanned() noexcept
		{
			bJobPlanned = true;
		}
		// Another environment did this in the same transaction, which is this one's to commit.
		void TakeOver(FAfterCommit& Other) noexcept;
		// The transaction was taken back: nothing follows, and the bytes it stored go.
		void Forget();
		// It is committed: what this person (a user's id) did in it is there to stay.
		void Run(FDatabase* Database, st_id Person);

	private:
		void AddTouched(st_name Model, TListView<const st_id> Ids);
		void TellScreens(st_id Person) noexcept;

		std::map<st_name, std::vector<st_id>> Touched{}; // by the model's name: who works in one transaction may have other classes
		struct FStoredBytes
		{
			std::string Key;
			uint32_t Savepoint = 0;
		};
		std::list<FStoredBytes> Stored{}; // a list, which another takes over without asking for memory
		int LotsGoing = 0;
		bool bJobPlanned = false;
	};

} // namespace Strata::Core
