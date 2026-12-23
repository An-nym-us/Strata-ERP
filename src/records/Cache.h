// What an environment remembers of records: a cache for each model, with a row for each record and a column for each field, and
// the memory their texts and lists are in.
#pragma once

#include "models/Registry.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace Strata::Core
{

	struct FEnv;

	// Memory that is handed out piece by piece and let go of all at once, with its environment.
	struct FArena
	{
		std::vector<std::unique_ptr<char[]>> Blocks;
		char* NextByte = nullptr;
		size_t Left = 0;
		size_t Total = 0; // bytes held
		void* Alloc(size_t Count);
	};

	// The records of one model that an environment has met, a row each, with the values it has read or set: a column for each field.
	struct FCache
	{
		st_cache Abi{}; // must stay first
		FEnv* Env;
		FModelClass* ModelClass;
		std::vector<st_column> ColumnList;
		std::vector<std::vector<st_cell>> Cells;
		std::vector<std::vector<uint8_t>> States;
		std::vector<st_id> Ids;
		std::vector<uint8_t> Gone;
		// Whether the environment's user may read the row, where record rules choose: 0 not asked
		// yet, 1 yes, 2 no. Only remembers what storage answered; it holds while SeenEpoch is the one of the environment's access.
		std::vector<uint8_t> Seen;
		uint64_t SeenEpoch = 0;
		// For each field held for its reader (FField::HeldForItsReader): the reader its values are for, as code under sudo
		// shares the cache with the user: the access epoch twice, and one more under sudo. 0: none yet.
		std::vector<uint64_t> ReaderOf;
		uint64_t SeenChanges = 0; // the environment's ChangeCount when it was asked
		// Rows a user wrote or made: what the write loaded of them was not asked of the user, so their next read asks (75).
		std::vector<uint8_t> Unasked;
		// Which version of the row its values were first read from (RowStampColumn): the values are a copy of that one, and
		// go back to storage only while the row still is it (FEnv::RequireUnchanged). 0: nothing read of it yet;
		// StampKept: found unchanged and kept to this transaction, so not asked again.
		std::vector<int64_t> Stamps;
		static constexpr int64_t StampKept = -1;
		std::unordered_map<st_id, uint32_t> RowOf;

		FCache(FEnv* Env, FModelClass* Other);
		uint32_t AddRow(st_id Id);
		uint32_t Row(st_id Id);
		void Set(uint32_t Row, uint32_t Slot, const FVal& Value);
		// What a read of the row found in RowStampColumn: the first one stays.
		void NoteStamp(uint32_t Row, const FVal& Stamp)
		{
			if (Stamps[Row] == 0)
			{
				Stamps[Row] = Stamp.IntValue;
			}
		}
		FVal Get(uint32_t Row, uint32_t Slot) const;
		void Sync();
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
			return Caches[ModelClass->Abi.index].get();
		}
		// About how much memory the records in them take.
		size_t Bytes() const;
		// Whoever goes through them finds null for a model that has none yet.
		auto begin() const
		{
			return Caches.begin();
		}
		auto end() const
		{
			return Caches.end();
		}
		// As apps see them (st_env): the same places, each null until there is one.
		std::vector<st_cache*>& ForApps()
		{
			return Faces;
		}

	private:
		std::vector<std::unique_ptr<FCache>> Caches;
		std::vector<st_cache*> Faces;
	};

} // namespace Strata::Core
