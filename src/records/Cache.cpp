// The caches of an environment: rows and columns of values, and how an app sees one of them.
#include "records/Cache.h"
#include "records/EnvParts.h"

#include <algorithm>
#include <limits>
#include <new>
#ifdef _WIN32
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	include <windows.h>
#else
#	include <unistd.h>
#endif

namespace Strata::Core
{
	// How many bytes of memory the computer has. A block larger than that is never asked of the system, which might promise
	// it all the same (Linux) or end the program (the address sanitizer) rather than refuse.
	// untested: what the computer has, read once
	static size_t MemoryOfComputer()
	{
#ifdef _WIN32
		MEMORYSTATUSEX Status{};
		Status.dwLength = sizeof(Status);
		return GlobalMemoryStatusEx(&Status) ? static_cast<size_t>(Status.ullTotalPhys) : std::numeric_limits<size_t>::max();
#else
		const long Pages = sysconf(_SC_PHYS_PAGES), PageSize = sysconf(_SC_PAGE_SIZE);
		return Pages > 0 && PageSize > 0 ? static_cast<size_t>(Pages) * static_cast<size_t>(PageSize) : std::numeric_limits<size_t>::max();
#endif
	}

	void* FArena::Alloc(size_t Count)
	{
		static const size_t Most = MemoryOfComputer();
		if (Count > Most - 7)
		{
			throw std::bad_alloc(); // more than the computer has; and rounded up it could wrap round to a few bytes
		}
		Count = (Count + 7) & ~static_cast<size_t>(7);
		if (Count > Left)
		{
			size_t BlockSize = std::max<size_t>(Count, size_t(64) * 1024);
			Blocks.push_back(std::make_unique_for_overwrite<char[]>(BlockSize));
			Total += BlockSize;
			NextByte = Blocks.back().get();
			Left = BlockSize;
		}
		void* Pointer = NextByte;
		NextByte += Count;
		Left -= Count;
		return Pointer;
	}

	FCache::FCache(FEnv* RawEnv, FModelClass* Other)
		: Env(RawEnv), ModelClass(Other)
	{
		Abi.model = &Other->Abi;
		Cells.resize(Other->Fields.size());
		States.resize(Other->Fields.size());
		ReaderOf.resize(Other->Fields.size());
		ColumnList.resize(Other->Fields.size());
		Sync();
	}

	void FCache::Sync()
	{
		for (size_t Index = 0; Index < ColumnList.size(); ++Index)
		{
			ColumnList[Index] = st_column{Cells[Index].data(), States[Index].data()};
		}
		Abi.cols = ColumnList.data();
		Abi.ids = Ids.data();
		Abi.nrows = static_cast<uint32_t>(Ids.size());
	}

	uint32_t FCache::AddRow(st_id Id)
	{
		uint32_t Row = static_cast<uint32_t>(Ids.size());
		Ids.push_back(Id);
		Gone.push_back(0);
		Seen.push_back(0);
		Unasked.push_back(0);
		Stamps.push_back(0);
		for (size_t Index = 0; Index < Cells.size(); ++Index)
		{
			Cells[Index].push_back(st_cell{});
			States[Index].push_back(0);
		}
		RowOf[Id] = Row;
		Sync();
		return Row;
	}

	uint32_t FCache::Row(st_id Id)
	{
		auto FoundEntry = RowOf.find(Id);
		return FoundEntry == RowOf.end() ? AddRow(Id) : FoundEntry->second;
	}

	void FCache::Set(uint32_t Row, uint32_t Slot, const FVal& Value)
	{
		st_cell Cell{};
		uint8_t State = 1;
		if (Value.IsNull())
		{
			State = 2;
		}
		else
		{
			switch (KindLetter(ModelClass->Fields[Slot].Type))
			{
				case 'f':
					Cell.f = Value.Num();
					break;
				case 's':
					Cell.p = Env->Blob(Value.StringValue);
					break;
				default:
					Cell.i = Value.IntValue;
					break;
			}
		}
		Cells[Slot][Row] = Cell;
		States[Slot][Row] = State;
	}

	// What a loaded to-many cell points at (host-private, kept in the environment's arena).
	struct FIdList
	{
		uint64_t Count;
		st_id Ids[1];
	};

	void SetList(FCache* Cache, uint32_t Row, uint32_t Slot, const std::vector<st_id>& Ids)
	{
		auto* Pointer = static_cast<FIdList*>(Cache->Env->Arena.Alloc(sizeof(uint64_t) + sizeof(st_id) * (Ids.empty() ? 1 : Ids.size())));
		Pointer->Count = Ids.size();
		std::copy(Ids.begin(), Ids.end(), Pointer->Ids);
		Cache->Cells[Slot][Row].p = reinterpret_cast<const st_blob*>(Pointer);
		Cache->States[Slot][Row] = 1;
	}

	// Marks cached to-many values as not loaded, so the next read asks the store again.
	void Invalidate(FEnv* Env, const FField::FTargets& Targets)
	{
		for (const auto& [ModelClass, Slot] : Targets)
		{
			FCache* Cache = Env->Caches.Find(ModelClass);
			if (Cache)
			{
				std::fill(Cache->States[Slot].begin(), Cache->States[Slot].end(), uint8_t(0));
			}
		}
	}

	st_value CellValue(const FField& Field, st_cell Cell, uint8_t State)
	{
		st_value Value{};
		if (State != 1)
		{
			return Value;
		}
		if (IsMany(Field.Type))
		{
			const auto* List = reinterpret_cast<const FIdList*>(Cell.p);
			Value.type = ST_IDS;
			Value.len = static_cast<uint32_t>(List->Count);
			Value.u.ids = List->Ids;
			return Value;
		}
		switch (Field.Type)
		{
			case ST_F_BOOL:
				Value.type = ST_BOOL;
				Value.u.i = Cell.i;
				break;
			case ST_F_INT:
				Value.type = ST_INT;
				Value.u.i = Cell.i;
				break;
			case ST_F_MANY2ONE:
				Value.type = ST_REF;
				Value.u.i = Cell.i;
				break;
			case ST_F_FLOAT:
			case ST_F_MONETARY:
				Value.type = ST_FLOAT;
				Value.u.f = Cell.f;
				break;
			case ST_F_DATE:
				Value.type = ST_DATE;
				Value.u.i = Cell.i;
				break;
			case ST_F_DATETIME:
				Value.type = ST_DATETIME;
				Value.u.i = Cell.i;
				break;
			default:
				Value.type = Field.Type == ST_F_BINARY ? ST_BYTES : ST_STR;
				Value.len = Cell.p ? Cell.p->len : 0;
				Value.u.s = Cell.p ? Cell.p->data : "";
				break;
		}
		return Value;
	}

	FVal FCache::Get(uint32_t Row, uint32_t Slot) const
	{
		return FVal::From(CellValue(ModelClass->Fields[Slot], Cells[Slot][Row], States[Slot][Row]));
	}

	void FCache::ForgetValues()
	{
		for (auto& Column : States)
		{
			std::fill(Column.begin(), Column.end(), uint8_t(0));
		}
		std::fill(Gone.begin(), Gone.end(), uint8_t(0));
		std::fill(Unasked.begin(), Unasked.end(), uint8_t(0)); // the values are gone: what is loaded again is asked
		std::fill(Stamps.begin(), Stamps.end(), int64_t(0));   // and is a copy of the version it is loaded from
		RowOf.clear();
		for (uint32_t Row = 0; Row < Ids.size(); ++Row)
		{
			RowOf.emplace(Ids[Row], Row);
		}
	}

	FCache* FCaches::Of(FEnv* Env, FModelClass* ModelClass)
	{
		auto& Cache = Caches[ModelClass->Abi.index];
		if (!Cache)
		{
			Cache = std::make_unique<FCache>(Env, ModelClass);
			Faces[ModelClass->Abi.index] = &Cache->Abi;
		}
		return Cache.get();
	}

	size_t FCaches::Bytes() const
	{
		size_t Total = 0;
		for (const auto& Cache : Caches)
		{
			if (Cache)
			{ // a cell and its state for every field, the id, and its place in the index
				Total += Cache->Ids.size() * (Cache->Cells.size() * (sizeof(st_cell) + 1) + 64);
			}
		}
		return Total;
	}

} // namespace Strata::Core
