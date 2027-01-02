// What an environment remembers of records: a cache for each model, with a row for each record and a column for each field, and
// the memory their texts and lists are in.
#pragma once

#include "models/Registry.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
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

	// The values of a field that is worked out from the context, kept while another value of the context is in force (FContextSwitches).
	struct FColumnAside
	{
		uint32_t Slot = 0;
		std::vector<st_cell> Cells{};
		std::vector<uint8_t> States{};
		uint64_t Reader = 0;
		uint8_t HoldsKept = 0;
	};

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
		bool bSeenAsked = false; // whether storage was asked since they last started again: the next question takes the rows beside along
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
		// Fields nobody keeps whose value of one record is forgotten while others' are worked out: they are worked out one by one.
		std::set<uint32_t> OneByOne{};
		std::vector<FColumnAside> Aside{}; // the newest last, each with as many rows as the others
		// Rows a user wrote or made: what the write loaded of them was not asked of the user, so their next read asks (75).
		std::vector<uint8_t> Unasked{};
		// Which version of the row its values were first read from (RowStampColumn): the values are a copy of that one, and
		// go back to storage only while the row still is it (FEnv::RequireUnchanged). 0: nothing read of it yet;
		// StampKept: found unchanged and kept to this transaction, so not asked again.
		std::vector<int64_t> Stamps{};
		static constexpr int64_t StampKept = -1;
		std::vector<uint32_t> StampedAt{}; // the number of the savepoint that was the last one set when the version was read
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
		// From now on whoever reads what is held of the row comes through CellGet, apps' direct reads too, which knows what became
		// of the row: it is gone, or not its reader's to see (596).
		void AskForEachValue(uint32_t Row);
		// These records change: whether the user may read them is asked again, as the change may move them out of their reach.
		void AskWhoReadsAgain(const st_rs& Records);
		// What a read of the row found in RowStampColumn: the first one stays. `Savepoint`: the number of the last one set.
		void NoteStamp(uint32_t Row, const FVal& Stamp, uint32_t Savepoint)
		{
			if (Stamps.at(Row) == 0)
			{
				Stamps.at(Row) = Stamp.IntValue;
				StampedAt.at(Row) = Savepoint;
			}
		}
		[[nodiscard]] FVal Get(uint32_t Row, uint32_t Slot) const;
		// Starts a field's column anew and keeps the one there was, which TakeBack() brings back.
		void PutAside(uint32_t Slot);
		void TakeBack(uint32_t Slot) noexcept;
		// The value of a record is out of date, also those put aside; or that of every record.
		void ForgetCell(uint32_t Row, uint32_t Slot) noexcept;
		// Of the columns there are of the field, those put aside counted from 0 and then the one in use, `Kept` stays as it is.
		void ForgetField(uint32_t Slot, std::optional<size_t> Kept = std::nullopt) noexcept;
		// How many columns of the field are put aside.
		[[nodiscard]] size_t TimesAside(uint32_t Slot) const noexcept;
		// How many columns are put aside, of all fields.
		[[nodiscard]] size_t HowManyAside() const noexcept
		{
			return Aside.size();
		}
		// A compute method set the value of a record. Where it has another value of the context in force than when it began, with
		// `AsideBefore` columns put aside, the value belongs to the one it began in, and is not of what is in force now.
		void HandToWhoAsked(uint32_t Row, uint32_t Slot, size_t AsideBefore) noexcept;
		void Sync() noexcept;
		void MakeRoom();
		// Record sets handed out earlier stay usable: rows keep their place, only their values go.
		// `ReadBefore`: of the rows read before the savepoint with this number it is still known which version was read, as
		// whoever read them may go on from that; 0: of none.
		void ForgetValues(uint32_t ReadBefore = 0);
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
