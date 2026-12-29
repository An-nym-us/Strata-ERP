// What an environment remembers of records: a cache for each model, with a row for each record and a column for each field, and
// the memory their texts and lists are in.
#pragma once

#include "models/Registry.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace Strata::Core
{

	struct FEnv;

	// Memory that is handed out piece by piece and let go of all at once, with its environment.
	struct FArena
	{
		std::vector<std::unique_ptr<char[]>> Blocks{};
		char* NextByte = nullptr;
		size_t Left = 0;
		size_t Total = 0;                         // bytes held
		std::function<void(size_t)> BeforeMore{}; // asked each time so many bytes more are about to be held; what it throws, Alloc throws
		void* Alloc(size_t Count);
		// How many bytes so many items take. Out of memory where that is more than a number can say.
		static size_t BytesFor(size_t Items, size_t OfOne);
		// Room for so many, side by side, as an app is handed a list: also of none there is a place to point at.
		template <class ItemType>
		TListView<ItemType> RoomFor(size_t Count)
		{
			static_assert(std::is_trivially_copyable_v<ItemType>, "nothing in an arena is destroyed");
			return Detail::ListOf(static_cast<ItemType*>(Alloc(BytesFor(Count == 0 ? 1 : Count, sizeof(ItemType)))), Count);
		}
		// These, copied there.
		template <class ItemType>
		TListView<ItemType> KeepCopy(TListView<const ItemType> Items)
		{
			const TListView<ItemType> Kept = RoomFor<ItemType>(Items.size());
			std::ranges::copy(Items, Kept.begin());
			return Kept;
		}
	};

	// Beside the 1 or 2 of a cell's state: the value was put there by code working as the system inside a user's request
	// (sudo), of a row that user was not known to be allowed to read. Code under sudo and the user share the cache, and what
	// the one reads must not become the other's (519): apps' direct reads take a state of 1 or 2 alone, so they pass such a
	// cell by and ask cell_get, which asks the user's right to the row before it serves one (CellGet).
	inline constexpr uint8_t KeptFromUser = 4;
	// A cell's state without that.
	constexpr uint8_t StateItself(uint8_t State) noexcept
	{
		return NumberCutTo<uint8_t>(State & ~uint32_t{KeptFromUser});
	}

	// The records of one model that an environment has met, a row each, with the values it has read or set: a column for each field.
	struct FCache
	{
		st_cache Abi{}; // must stay first
		FEnv* Env;
		FModelClass* ModelClass;
		std::vector<st_column> ColumnList{};
		std::vector<std::vector<st_cell>> Cells{};
		std::vector<std::vector<uint8_t>> States{};
		std::vector<st_id> Ids{};
		// 1: the record is not there any more. GoneUnasked: so found by code under sudo, of a row the user was not known to be
		// allowed to read: to them it reads as one kept from them does, in the same words (CellGet).
		std::vector<uint8_t> Gone{};
		static constexpr uint8_t GoneUnasked = 2;
		// Whether the environment's user may read the row, where record rules choose: 0 not asked
		// yet, 1 yes, 2 no. Only remembers what storage answered; it holds while SeenEpoch is the one of the environment's access.
		std::vector<uint8_t> Seen{};
		uint64_t SeenEpoch = 0;
		// For each field held for its reader (FField::HeldForItsReader): the reader its values are for, as code under sudo
		// shares the cache with the user: the access epoch twice, and one more under sudo. 0: none yet.
		std::vector<uint64_t> ReaderOf{};
		uint64_t SeenChanges = 0; // the environment's ChangeCount when it was asked
		// The state of the user's access (FKnownAccess::Epoch) in which they were found to read every row of the model: the
		// right, and no rule that narrows it. 0: not found so.
		uint64_t OpenEpoch = 0;
		// By field: whether some cell of its column may be kept from the user (KeptFromUser), so that a column that has none
		// is not gone through to find them.
		std::vector<uint8_t> HoldsKept{};
		// Rows a user wrote or made: what the write loaded of them was not asked of the user, so their next read asks (75).
		std::vector<uint8_t> Unasked{};
		// Which version of the row its values were first read from (RowStampColumn): the values are a copy of that one, and
		// go back to storage only while the row still is it (FEnv::RequireUnchanged). 0: nothing read of it yet;
		// StampKept: found unchanged and kept to this transaction, so not asked again.
		std::vector<int64_t> Stamps{};
		static constexpr int64_t StampKept = -1;
		std::unordered_map<st_id, uint32_t> RowOf{};
		size_t Room = 0; // so many rows fit into every column where it is

		FCache(FEnv* Env, FModelClass* Other);
		FCache(const FCache&) = delete;
		FCache& operator=(const FCache&) = delete;
		FCache(FCache&&) = delete;
		FCache& operator=(FCache&&) = delete;
		~FCache() = default;
		uint32_t AddRow(st_id Id);
		uint32_t Row(st_id Id);
		void Set(uint32_t Row, uint32_t Slot, const FVal& Value);
		// Whether what is put in a row now is kept from the user: the environment works as the system inside a user's
		// request, and the user is not known to be allowed to read the row.
		[[nodiscard]] bool KeepsFromUser(uint32_t Row) const;
		// The state of a cell that is given a value (1) or none (2) now, kept from the user where it has to be.
		uint8_t StateOfNew(uint32_t Row, uint32_t Slot, uint8_t State);
		// These records change: whether the user may read them is asked again, as the change may move them out of their reach.
		void AskWhoReadsAgain(const st_rs& Records);
		// What a read of the row found in RowStampColumn: the first one stays.
		void NoteStamp(uint32_t Row, const FVal& Stamp)
		{
			if (Stamps.at(Row) == 0)
			{
				Stamps.at(Row) = Stamp.IntValue;
			}
		}
		[[nodiscard]] FVal Get(uint32_t Row, uint32_t Slot) const;
		void Sync() noexcept;
		void MakeRoom();
		// Record sets handed out earlier stay usable: rows keep their place, only their values go.
		void ForgetValues();
	};

	// The caches of an environment, by the model's place in the registry.
	class FCaches
	{
	public:
		explicit FCaches(size_t ModelCount)
			: Caches(ModelCount), Faces(ModelCount, nullptr)
		{
		}
		// The cache of a model, made when it has none yet. `Env`: the environment they are of.
		FCache* Of(FEnv* Env, FModelClass* ModelClass);
		// Null when nothing was asked of the model yet.
		FCache* Find(const FModelClass* ModelClass) const
		{
			return Caches.at(ModelClass->Abi.index).get();
		}
		// About how much memory the records in them take.
		[[nodiscard]] size_t Bytes() const noexcept;
		// Whoever goes through them finds null for a model that has none yet.
		[[nodiscard]] auto begin() const noexcept
		{
			return Caches.begin();
		}
		[[nodiscard]] auto end() const noexcept
		{
			return Caches.end();
		}
		// As apps see them (st_env): the same places, each null until there is one.
		std::vector<st_cache*>& ForApps() noexcept
		{
			return Faces;
		}

	private:
		std::vector<std::unique_ptr<FCache>> Caches;
		std::vector<st_cache*> Faces;
	};

} // namespace Strata::Core
