// The caches of an environment: rows and columns of values, and how an app sees one of them.
#include "records/Cache.h"
#include "Strata/Sdk.h"
#include "basics/AppHandles.h"
#include "basics/ComputerMemory.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "records/EnvParts.h"
#include "records/GivenValues.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <memory>
#include <new>
#include <vector>

namespace Strata::Core
{
	size_t FArena::BytesFor(size_t Items, size_t OfOne)
	{
		if (Items > std::numeric_limits<size_t>::max() / OfOne) // untested: more than any computer has
		{
			throw std::bad_alloc();
		}
		return Items * OfOne;
	}

	// A block larger than the computer's memory is never asked of the system, which might promise it all the same (Linux) or
	// end the program (the address sanitizer) rather than refuse.
	void* FArena::Alloc(size_t Count)
	{
		static const size_t Most = MemoryOfComputer();
		if (Count > Most - 7)
		{
			throw std::bad_alloc(); // more than the computer has; and rounded up it could wrap round to a few bytes
		}
		Count = (Count + 7) & ~size_t{7};
		if (Count > Left)
		{
			const size_t BlockSize = std::max<size_t>(Count, size_t{64} * 1024);
			if (BeforeMore) // untested (always so): every environment sets one; an arena by itself, as a test may have, does not
			{
				BeforeMore(BlockSize);
			}
			Blocks.push_back(std::make_unique_for_overwrite<char[]>(BlockSize));
			Total += BlockSize;
			NextByte = Blocks.back().get();
			Left = BlockSize;
		}
		void* Pointer = NextByte;
		NextByte = std::next(NextByte, NumberAs<std::ptrdiff_t>(Count));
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
		HoldsKept.resize(Other->Fields.size());
		ColumnList.resize(Other->Fields.size());
		Sync();
	}

	void FCache::Sync() noexcept
	{
		for (size_t Index = 0; Index < ColumnList.size(); ++Index)
		{
			ColumnList.at(Index) = st_column{.cells = Cells.at(Index).data(), .state = States.at(Index).data()};
		}
		Abi.cols = ColumnList.data();
		Abi.ids = Ids.data();
		Abi.nrows = NumberCutTo<uint32_t>(Ids.size()); // it fits: AddRow numbers every row so
	}

	// Room for more rows in every column at once. Memory refused in the middle leaves some with room and some without, but
	// none with a row more than another: a row put into columns of different lengths would be written behind the end of one.
	void FCache::MakeRoom()
	{
		const size_t Rows = Ids.size() + (Ids.size() / 2) + 8; // untested: how many decides only how often they move
		try
		{
			Ids.reserve(Rows);
			Gone.reserve(Rows);
			Seen.reserve(Rows);
			Unasked.reserve(Rows);
			Stamps.reserve(Rows);
			for (std::vector<st_cell>& Column : Cells)
			{
				Column.reserve(Rows);
			}
			for (std::vector<uint8_t>& Column : States)
			{
				Column.reserve(Rows);
			}
		}
		catch (...)
		{
			Sync(); // a column that moved is no longer where apps read it
			throw;
		}
		Sync();
		Room = Rows;
	}

	uint32_t FCache::AddRow(st_id Id)
	{
		const auto Row = NumberAs<uint32_t>(Ids.size());
		if (Ids.size() >= Room) // untested (>= as >): the columns would find the room for one more themselves
		{
			MakeRoom();
		}
		RowOf[Id] = Row; // the last that may be refused memory
		Ids.push_back(Id);
		Gone.push_back(0);
		Seen.push_back(0);
		Unasked.push_back(0);
		Stamps.push_back(0);
		for (size_t Index = 0; Index < Cells.size(); ++Index)
		{
			Cells.at(Index).push_back(st_cell{});
			States.at(Index).push_back(0);
		}
		Abi.nrows = Row + 1; // the columns are where they were (MakeRoom)
		return Row;
	}

	uint32_t FCache::Row(st_id Id)
	{
		const auto FoundEntry = RowOf.find(Id);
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
			switch (KindLetter(ModelClass->Fields.at(Slot).Type))
			{
				case 'f':
					Cell = Detail::FractionCell(Value.Num());
					break;
				case 's':
					Cell = Detail::BlobCell(Env->Blob(Value.StringValue));
					break;
				default:
					Cell = Detail::WholeCell(Value.IntValue);
					break;
			}
		}
		Cells.at(Slot).at(Row) = Cell;
		States.at(Slot).at(Row) = StateOfNew(Row, Slot, State);
	}

	// review: whether all that sudo puts in the cache in a user's request is held back here, and whether these are the right tests
	bool FCache::KeepsFromUser(uint32_t Row) const
	{
		const uint64_t Now = Env->Access.Epoch();
		if (!Env->bAsSystem || Env->Who.bSystem || OpenEpoch == Now)
		{
			return false;
		}
		// What was answered of the row holds while nothing changed since: a rule may look at the record that did.
		return SeenEpoch != Now || SeenChanges != Env->ChangeCount() || Seen.at(Row) != 1;
	}

	void FCache::AskWhoReadsAgain(const st_rs& Records)
	{
		for (uint32_t Index = 0; Index < Records.n; ++Index)
		{
			Seen.at(Detail::RowsOf(Records).at(Index)) = 0;
		}
	}

	uint8_t FCache::StateOfNew(uint32_t Row, uint32_t Slot, uint8_t State)
	{
		if (!KeepsFromUser(Row))
		{
			return State;
		}
		HoldsKept.at(Slot) = 1;
		return NumberCutTo<uint8_t>(State | KeptFromUser);
	}

	// What a loaded to-many cell points at (host-private, kept in the environment's arena).
	struct FIdList
	{
		uint64_t Count;
		std::array<st_id, 1> Ids; // the first of them, the others behind it
	};

	void SetList(FCache* InCache, uint32_t Row, uint32_t Slot, const std::vector<st_id>& Ids)
	{
		FCache& Cache = RequirePointed(InCache);
		auto* Pointer = static_cast<FIdList*>(Cache.Env->Arena.Alloc(sizeof(uint64_t) + (sizeof(st_id) * (Ids.empty() ? 1 : Ids.size()))));
		Pointer->Count = Ids.size();
		std::ranges::copy(Ids, Detail::ListOf(std::data(Pointer->Ids), Ids.size()).begin());
		Cache.Cells.at(Slot).at(Row) = Detail::BlobCell(AppSide<st_blob>(Pointer));
		Cache.States.at(Slot).at(Row) = Cache.StateOfNew(Row, Slot, 1);
	}

	// Marks cached to-many values as not loaded, so the next read asks the store again.
	void Invalidate(const FEnv* Env, const FField::FTargets& Targets)
	{
		for (const auto& [ModelClass, Slot] : Targets)
		{
			FCache* Cache = Env->Caches.Find(ModelClass);
			if (Cache != nullptr && !FCarriedValue::PutOff(Env->Carried, ModelClass, Slot))
			{
				std::fill(Cache->States.at(Slot).begin(), Cache->States.at(Slot).end(), uint8_t{0});
			}
		}
	}

	st_value CellValue(const FField& Field, st_cell Cell, uint8_t State)
	{
		if (StateItself(State) != 1)
		{
			return Detail::NoValue();
		}
		if (IsMany(Field.Type))
		{
			const FIdList* const List = HostSide(Detail::BlobOf(Cell));
			return Detail::IdsValue(std::data(List->Ids), NumberAs<uint32_t>(List->Count));
		}
		st_value Value = Detail::NoValue();
		switch (Field.Type)
		{
			case ST_F_BOOL:
				Value = Detail::WholeValue<ST_BOOL>(Detail::WholeOf(Cell));
				break;
			case ST_F_INT:
				Value = Detail::WholeValue<ST_INT>(Detail::WholeOf(Cell));
				break;
			case ST_F_MANY2ONE:
				Value = Detail::WholeValue<ST_REF>(Detail::WholeOf(Cell));
				break;
			case ST_F_FLOAT:
			case ST_F_MONETARY:
				Value = Detail::FractionValue(Detail::FractionOf(Cell));
				break;
			case ST_F_DATE:
				Value = Detail::WholeValue<ST_DATE>(Detail::WholeOf(Cell));
				break;
			case ST_F_DATETIME:
				Value = Detail::WholeValue<ST_DATETIME>(Detail::WholeOf(Cell));
				break;
			default:
			{
				const st_blob* const Blob = Detail::BlobOf(Cell);
				Value = Detail::TextValue((Blob != nullptr) ? std::string_view(std::data(Blob->data), Blob->len) : std::string_view(""));
				Value.type = Field.Type == ST_F_BINARY ? ST_BYTES : ST_STR;
				break;
			}
		}
		return Value;
	}

	FVal FCache::Get(uint32_t Row, uint32_t Slot) const
	{
		return FVal::From(CellValue(ModelClass->Fields.at(Slot), Cells.at(Slot).at(Row), States.at(Slot).at(Row)));
	}

	void FCache::ForgetValues()
	{
		for (auto& Column : States)
		{
			std::ranges::fill(Column, uint8_t{0});
		}
		std::ranges::fill(Gone, uint8_t{0});
		std::ranges::fill(Unasked, uint8_t{0}); // the values are gone: what is loaded again is asked
		std::ranges::fill(Stamps, int64_t{0});  // and is a copy of the version it is loaded from
		RowOf.clear();
		for (uint32_t Row = 0; Row < Ids.size(); ++Row)
		{
			RowOf.emplace(Ids.at(Row), Row);
		}
	}

	FCache* FCaches::Of(FEnv* Env, FModelClass* ModelClass)
	{
		auto& Cache = Caches.at(ModelClass->Abi.index);
		if (!Cache)
		{
			Cache = std::make_unique<FCache>(Env, ModelClass);
			Faces.at(ModelClass->Abi.index) = &Cache->Abi;
		}
		return Cache.get();
	}

	size_t FCaches::Bytes() const noexcept
	{
		size_t Total = 0;
		for (const auto& Cache : Caches)
		{
			if (Cache)
			{ // a cell and its state for every field, the id, and its place in the index
				Total += Cache->Ids.size() * ((Cache->Cells.size() * (sizeof(st_cell) + 1)) + 64);
			}
		}
		return Total;
	}

} // namespace Strata::Core
