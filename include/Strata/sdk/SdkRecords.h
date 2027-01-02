// Strata/SdkRecords.h
//
// Typed field handles and recordsets (part of Strata/Sdk.h).
#pragma once

#include "SdkValue.h"

#include <algorithm>
#include <functional>
#include <optional>
#include <span>

namespace Strata
{

	// ---- typed field handles ---------------------------------------------------

	namespace Detail
	{
		template <class T>
		struct TCellCodec;
		template <>
		struct TCellCodec<bool>
		{
			static constexpr bool Ok(uint32_t Type) noexcept
			{
				return Type == ST_F_BOOL;
			}
			static constexpr bool Get(st_cell Cell) noexcept
			{
				return WholeOf(Cell) != 0;
			}
			static bool Val(const st_value& Value) noexcept
			{
				return FValue(Value).AsBool();
			}
		};
		template <>
		struct TCellCodec<int64_t>
		{
			static constexpr bool Ok(uint32_t Type) noexcept
			{
				return Type == ST_F_INT || Type == ST_F_MANY2ONE || Type == ST_F_BOOL;
			}
			static constexpr int64_t Get(st_cell Cell) noexcept
			{
				return WholeOf(Cell);
			}
			static int64_t Val(const st_value& Value) noexcept
			{
				return FValue(Value).AsInt();
			}
		};
		template <>
		struct TCellCodec<double>
		{
			static constexpr bool Ok(uint32_t Type) noexcept
			{
				return Type == ST_F_FLOAT || Type == ST_F_MONETARY;
			}
			static constexpr double Get(st_cell Cell) noexcept
			{
				return FractionOf(Cell);
			}
			static double Val(const st_value& Value) noexcept
			{
				return FValue(Value).AsFloat();
			}
		};
		template <>
		struct TCellCodec<std::string_view>
		{
			static constexpr bool Ok(uint32_t Type) noexcept
			{
				return Type == ST_F_CHAR || Type == ST_F_TEXT || Type == ST_F_SELECTION || Type == ST_F_HTML || Type == ST_F_BINARY || Type == ST_F_JSON;
			}
			static std::string_view Get(st_cell Cell) noexcept
			{
				const st_blob* const Blob = BlobOf(Cell);
				return (Blob != nullptr) ? std::string_view(std::data(Blob->data), Blob->len) : std::string_view();
			}
			static std::string_view Val(const st_value& Value)
			{
				return FValue(Value).AsStr();
			}
		};
		template <>
		struct TCellCodec<FDateValue>
		{
			static constexpr bool Ok(uint32_t Type) noexcept
			{
				return Type == ST_F_DATE;
			}
			static constexpr FDateValue Get(st_cell Cell) noexcept
			{
				return FDateValue{WholeOf(Cell)};
			}
			static FDateValue Val(const st_value& Value) noexcept
			{
				return FValue(Value).AsDate();
			}
		};
		template <>
		struct TCellCodec<FDatetimeValue>
		{
			static constexpr bool Ok(uint32_t Type) noexcept
			{
				return Type == ST_F_DATETIME;
			}
			static constexpr FDatetimeValue Get(st_cell Cell) noexcept
			{
				return FDatetimeValue{WholeOf(Cell)};
			}
			static FDatetimeValue Val(const st_value& Value) noexcept
			{
				return FValue(Value).AsDatetime();
			}
		};
	} // namespace Detail

	// inline constexpr TField<double> CreditLimit{"credit_limit"};  T is bool, int64_t, double, std::string_view,
	// FDateValue or FDatetimeValue, or FRecordset for a many2one, one2many or many2many field read as records.
	template <class T>
	struct TField : Detail::FKey
	{
		constexpr explicit TField(const char* InText) noexcept
			: FKey(InText)
		{
		}
	};

	// ---- recordsets ------------------------------------------------------------

	namespace Detail
	{
		// How two values sort: nothing first, then numbers, then text and bytes by their letters. Lists have no order.
		inline int ValueOrder(const st_value& Left, const st_value& Right)
		{
			if (Left.type == ST_NULL || Right.type == ST_NULL)
			{
				return static_cast<int>(Left.type != ST_NULL) - static_cast<int>(Right.type != ST_NULL);
			}
			const FValue First(Left);
			const FValue Second(Right);
			if (First.IsText() || Second.IsText())
			{
				const int Order = First.IsText() && Second.IsText() ? First.AsStr().compare(Second.AsStr()) : static_cast<int>(First.IsText()) - static_cast<int>(Second.IsText());
				return static_cast<int>(Order > 0) - static_cast<int>(Order < 0);
			}
			return static_cast<int>(First.AsFloat() > Second.AsFloat()) - static_cast<int>(First.AsFloat() < Second.AsFloat());
		}
	} // namespace Detail

	class FRecordset
	{
		st_env* EnvPtr = nullptr;
		st_rs RawRecords{};

		// A reference that names nothing has no model to ask (410).
		void NeedModel() const
		{
			if (RawRecords.cache == nullptr)
			{
				throw FError("records of no model: a reference that names no record has none");
			}
		}
		void NeedOne() const
		{
			if ((RawRecords.cache == nullptr) || RawRecords.n == 0)
			{
				throw FError("expected a record, got an empty recordset");
			}
			if (RawRecords.n != 1)
			{
				throw FError("expected one record of '" + Model() + "', got " + std::to_string(RawRecords.n)); // Odoo's "Expected singleton"
			}
		}
		// The environment the records are asked through. A set made with none (FRecordset(), which stands for none of no
		// model) has none: asking anything through it is an error, never a crash (435).
		[[nodiscard]] st_env* Through() const
		{
			if (EnvPtr == nullptr)
			{
				throw FError("records of no environment: FRecordset() stands for none, and nothing can be asked through it");
			}
			return EnvPtr;
		}
		const st_field_slot* Slot(st_name Name, const char* Text) const
		{
			const st_field_slot* FieldSlot = st_find_slot(RawRecords.cache->model, Name);
			if (FieldSlot == nullptr)
			{
				throw FError("model '" + Detail::NameStr(RawRecords.cache->model->name) + "' has no field '" + Text + "'");
			}
			return FieldSlot;
		}
		FRecordset Related(const st_field_slot* FieldSlot) const
		{
			const st_rs Result = GApi->rel_get(EnvPtr, RawRecords.cache, Detail::RowsOf(RawRecords).at(0), FieldSlot->slot);
			if (Detail::Failed(EnvPtr))
			{
				Detail::Raise(EnvPtr);
			}
			return {EnvPtr, Result};
		}

	public:
		// None, of no model and no environment: what it holds (Num, IsEmpty, Ids, a loop, Mapped) is there; anything asked
		// through an environment is an error (435).
		FRecordset() = default;
		FRecordset(st_env* InEnv, st_rs InRs) noexcept
			: EnvPtr(InEnv), RawRecords(InRs)
		{
		}

		[[nodiscard]] uint32_t Num() const noexcept
		{
			return RawRecords.n;
		}
		// Whether the model has a field of this name: one that another app adds may not be there.
		[[nodiscard]] bool HasField(const std::string_view& Name) const // since 18
		{
			NeedModel();
			return st_find_slot(RawRecords.cache->model, Detail::MakePermanentName(Name)) != nullptr;
		}
		[[nodiscard]] bool IsEmpty() const noexcept
		{
			return RawRecords.n == 0;
		}
		[[nodiscard]] st_id Id(uint32_t Index = 0) const
		{
			return Index < RawRecords.n ? Detail::IdAt(RawRecords, Index) : 0;
		}
		[[nodiscard]] std::vector<st_id> Ids() const
		{
			std::vector<st_id> Out(RawRecords.n);
			uint32_t Index = 0;
			for (st_id& Each : Out)
			{
				Each = Id(Index);
				++Index;
			}
			return Out;
		}
		// The record at a place below Num(): any other is an error.
		FRecordset operator[](uint32_t Index) const
		{
			Detail::RequirePlace(Index, RawRecords.n);
			return FRecordset(EnvPtr, st_rs{.cache = RawRecords.cache, .rows = Detail::RowsOf(RawRecords).subspan(Index).data(), .n = 1, .reserved = 0});
		}
		[[nodiscard]] std::string Model() const
		{
			NeedModel();
			return Detail::NameStr(RawRecords.cache->model->name);
		}

		struct FIterator
		{
			const FRecordset* Records;
			uint32_t Index;
			FRecordset operator*() const
			{
				return (*Records)[Index];
			}
			FIterator& operator++() noexcept
			{
				++Index;
				return *this;
			}
			bool operator!=(const FIterator& Other) const noexcept
			{
				return Index != Other.Index;
			}
		};
		[[nodiscard]] FIterator begin() const noexcept
		{
			return FIterator{.Records = this, .Index = 0};
		}
		[[nodiscard]] FIterator end() const noexcept
		{
			return FIterator{.Records = this, .Index = RawRecords.n};
		}

		// Typed read of one record (an error for several, as in Odoo): a direct memory read when the value is loaded.
		template <class T>
		[[nodiscard]] T Get(const TField<T>& Field) const
		{
			NeedOne();
			const st_field_slot* FieldSlot = Slot(Field.NameNumber(), Field.Text);
			if (!Detail::TCellCodec<T>::Ok(FieldSlot->type))
			{
				throw FError(std::string("field '") + Field.Text + "' is read with the wrong type");
			}
			const uint32_t Row = Detail::RowsOf(RawRecords).at(0);
			const uint8_t* Undeclared = RawRecords.cache->undeclared;                                                                                            // set while a compute method runs
			if (!HasFlag(FieldSlot->flags, ST_FF_INDIRECT) && !(Undeclared && Detail::ListOf(Undeclared, RawRecords.cache->model->nfields).at(FieldSlot->slot))) // untested (without the last part): the long way round gives the same
			{
				const st_column& CachedColumn = Detail::ListOf(RawRecords.cache->cols, RawRecords.cache->model->nfields).at(FieldSlot->slot);
				const uint8_t CellState = Detail::ListOf(CachedColumn.state, RawRecords.cache->nrows).at(Row);
				if (CellState == 1)
				{
					return Detail::TCellCodec<T>::Get(Detail::ListOf(CachedColumn.cells, RawRecords.cache->nrows).at(Row));
				}
				if (CellState == 2)
				{
					return T{};
				}
			}
			st_value CellValue = Detail::NoValue();
			if (!GApi->cell_get(EnvPtr, RawRecords.cache, Row, FieldSlot->slot, &CellValue))
			{
				Detail::Raise(EnvPtr);
			}
			return Detail::TCellCodec<T>::Val(CellValue);
		}

		// The records a relational field refers to: for several records, all that any of them refers to, each once; for none,
		// none of the model it leads to (S14).
		[[nodiscard]] FRecordset Get(const TField<FRecordset>& Field) const
		{
			if (RawRecords.n == 1) // untested (never so): the long way round gives the same
			{
				return Related(Slot(Field.NameNumber(), Field.Text));
			}
			return Related(std::string_view(Field.Text));
		}
		[[nodiscard]] FRecordset Related(const std::string_view& Field) const
		{
			if (RawRecords.n != 1)
			{
				return Mapped(Field);
			}
			std::string const Text(Field);
			return Related(Slot(Detail::MakePermanentName(Field), Text.c_str()));
		}

		[[nodiscard]] FValue Get(const std::string_view& Field) const
		{
			NeedOne();
			std::string const Text(Field);
			const st_field_slot* FieldSlot = Slot(Detail::MakePermanentName(Field), Text.c_str());
			st_value Value = Detail::NoValue();
			if (GApi->cell_get(EnvPtr, RawRecords.cache, Detail::RowsOf(RawRecords).at(0), FieldSlot->slot, &Value) == 0)
			{
				Detail::Raise(EnvPtr);
			}
			return {Value};
		}

		// In a method told of changes (AfterChange): whether the record was made in this same transaction, also when it
		// was told of before.
		[[nodiscard]] bool IsMadeNow() const
		{
			NeedOne();
			return GApi->made_now(EnvPtr, RawRecords.cache, Detail::RowsOf(RawRecords).at(0)) != 0;
		}
		// In a method told of changes (AfterChange): the value this record had before the change. A new record had none.
		//   if (Order.Before("state").AsStr() == "draft") ...
		[[nodiscard]] FValue Before(const std::string_view& Field) const
		{
			NeedOne();
			std::string const Text(Field);
			st_value Value = Detail::NoValue();
			if (GApi->value_before(EnvPtr, RawRecords.cache, Detail::RowsOf(RawRecords).at(0), Slot(Detail::MakePermanentName(Field), Text.c_str())->slot, &Value) == 0)
			{
				Detail::Raise(EnvPtr);
			}
			return {Value};
		}

		// Sets one field of the first record. Inside the field's compute method
		// this assigns the computed value; anywhere else it writes the field.
		void Set(const std::string_view& Field, const FValue& Value) const
		{
			NeedOne();
			std::string const Text(Field);
			const st_field_slot* FieldSlot = Slot(Detail::MakePermanentName(Field), Text.c_str());
			if (GApi->cell_set(EnvPtr, RawRecords.cache, Detail::RowsOf(RawRecords).at(0), FieldSlot->slot, Value.Raw) == 0)
			{
				Detail::Raise(EnvPtr);
			}
		}
		template <class T, Detail::CNoValueOf<T> OtherType>
		void Set(const TField<T>& Field, const OtherType& Value) const = delete;
		template <class T>
		void Set(const TField<T>& Field, std::type_identity_t<T> NewValue) const
		{
			NeedOne();
			if (!GApi->cell_set(EnvPtr, RawRecords.cache, Detail::RowsOf(RawRecords).at(0), Slot(Field.NameNumber(), Field.Text)->slot, FValue(NewValue).Raw))
			{
				Detail::Raise(EnvPtr);
			}
		}

		// Sum of a float field over every record: a tight loop over one column.
		[[nodiscard]] double Sum(const TField<double>& Field) const
		{
			if ((RawRecords.cache == nullptr) || RawRecords.n == 0)
			{
				return 0;
			}
			const st_field_slot* FieldSlot = Slot(Field.NameNumber(), Field.Text);
			if (HasFlag(FieldSlot->flags, ST_FF_INDIRECT))
			{
				double Acc = 0;
				for (const FRecordset&& Record : *this)
				{
					Acc += Record.Get(Field);
				}
				return Acc;
			}
			if (GApi->ensure_loaded(EnvPtr, RawRecords.cache, FieldSlot->slot) == 0)
			{
				Detail::Raise(EnvPtr);
			}
			TListView<const uint8_t> States;
			TListView<const st_cell> Cells;
			const auto LookAtColumn = [&]
			{
				const st_column& CachedColumn = Detail::ListOf(RawRecords.cache->cols, RawRecords.cache->model->nfields).at(FieldSlot->slot);
				States = Detail::ListOf(CachedColumn.state, RawRecords.cache->nrows);
				Cells = Detail::ListOf(CachedColumn.cells, RawRecords.cache->nrows);
			};
			LookAtColumn();
			double Acc = 0;
			for (const uint32_t Row : Detail::RowsOf(RawRecords))
			{
				if (States.at(Row) != 1 && States.at(Row) != 2)
				{ // not loaded, or not to be read directly: a record the user may not read, which reading one value says (or it is gone)
					st_value Value = Detail::NoValue();
					if (GApi->cell_get(EnvPtr, RawRecords.cache, Row, FieldSlot->slot, &Value) == 0)
					{
						Detail::Raise(EnvPtr);
					}
					LookAtColumn(); // working out one value may bring more records into the cache, and the column then stands elsewhere
				}
				Acc += Detail::FractionOf(Cells.at(Row));
			}
			return Acc;
		}

		// ---- big tables ----

		// Many records in one go: the rows are sent to the database together, which
		// is several times faster than one create after another.
		FRecordset CreateMany(const std::vector<FVals>& Values) const;
		// Adds to a whole-number field of this one record in a single step and gives
		// the value it had. Safe when several do it at once: each gets its own number.
	private:
		[[nodiscard]] int64_t NumberBeside(const std::string_view& Field, int64_t By, int What) const
		{
			int64_t Number = 0;
			if (GApi->number_beside(Through(), RawRecords, Detail::MakePermanentName(Field), By, What, &Number) == 0)
			{
				Detail::Raise(EnvPtr);
			}
			return Number;
		}

	public:
		int64_t Increment(const std::string_view& Field, int64_t By = 1) const
		{
			int64_t Before = 0;
			if (GApi->increment(Through(), RawRecords, Detail::MakePermanentName(Field), By, &Before) == 0)
			{
				Detail::Raise(EnvPtr);
			}
			return Before;
		}
		// Numbers counted beside a whole-number field of this one record, apart from the transaction, as a "standard"
		// ir.sequence gives them: nobody waits for another, and a number taken by work that is taken back is skipped.
		// TakeNumberBeside gives the field's value plus `By` for every one taken before; NextNumberBeside says which the
		// next would be; RestartNumbersBeside counts from the field's value again (write the new start there first).
		// Whoever works the new start out from the next number calls KeepNumbersBeside before that: nobody takes one until
		// this transaction ends, so none is given twice.
		int64_t TakeNumberBeside(const std::string_view& Field, int64_t By = 1) const
		{
			return NumberBeside(Field, By, 0);
		}
		[[nodiscard]] int64_t NextNumberBeside(const std::string_view& Field, int64_t By = 1) const
		{
			return NumberBeside(Field, By, 1);
		}
		void RestartNumbersBeside(const std::string_view& Field) const
		{
			std::ignore = NumberBeside(Field, 1, 2);
		}
		void KeepNumbersBeside(const std::string_view& Field) const // since 18
		{
			std::ignore = NumberBeside(Field, 1, 3);
		}
		// The same, only while the number stays at `Lowest` or above: the database decides that in the step it adds in, so of
		// several who take the last ones at once nobody takes what is not there. Gives the value it had, or nothing when
		// it would have gone below:   if (!Voucher.IncrementDownTo("uses_left", -1, 0)) { ...none left... }
		std::optional<int64_t> IncrementDownTo(const std::string_view& Field, int64_t By, int64_t Lowest) const
		{
			int64_t Before = 0;
			int Added = 0;
			if (GApi->increment_down_to(Through(), RawRecords, Detail::MakePermanentName(Field), By, Lowest, &Before, &Added) == 0)
			{
				Detail::Raise(EnvPtr);
			}
			return (Added != 0) ? std::optional<int64_t>(Before) : std::nullopt;
		}
		// Adds to a decimal field of these records, the i-th amount to the i-th record, in one step of the database: of
		// several who add to the same records at once, every amount counts. For quantities kept, reserved and received:
		//   Quants.AddTo("reserved_quantity", {2.0, -1.5});
		void AddTo(const std::string_view& Field, const std::vector<double>& Amounts) const
		{
			if (GApi->add_to(Through(), RawRecords, Detail::MakePermanentName(Field), Amounts.data(), NumberAs<uint32_t>(Amounts.size())) == 0)
			{
				Detail::Raise(EnvPtr);
			}
		}
		// Keeps these records to this work until it is committed or taken back: it waits for whoever has them now, and
		// whoever else wants them waits for it. What was read of them before is read again, as they are then. For work
		// that decides from records many change at once (taking stock, a queue): each then works on what the one before
		// left, and nobody's work is done twice. Changing a record without this is safe too: a clash is found when it is
		// written, and the request is done again.
		void LockForChange() const
		{
			if (GApi->lock_records(Through(), RawRecords) == 0)
			{
				Detail::Raise(EnvPtr);
			}
		}
		// The records of this model meeting `Conditions` (its order, and its limit at most) that nobody else keeps now, kept
		// to this work as LockForChange keeps them: of several who take free stock at once, each gets other records and
		// none waits for another. Those somebody keeps are passed over, not waited for.
		FRecordset TakeFree(const FDomain& Conditions) const;
		// For each row, adds its `Amounts` (decimal fields) to the record of this model whose `Keys` fields hold the row's
		// values (links or whole numbers; none is a value too), or makes one with the row's values when there is none: a
		// ledger with one line for each key, as Inventory's quants. Of several who add to the same key at once, each waits
		// for the one before it and none makes it twice. Gives the records, one for each row, in the rows' order.
		FRecordset AddByKey(std::initializer_list<std::string_view> Keys, std::initializer_list<std::string_view> Amounts, const std::vector<FVals>& Rows) const;
		// Totals worked out by the database, without loading the records:
		//   Orders.ReadGroup(FDomain(), {"partner_id", "date_order:month"}, {"amount_total:sum", "__count"})
		// gives one row per group: the group's values, then the totals, in the order asked for.
		[[nodiscard]] std::vector<std::vector<FValue>> ReadGroup(const FDomain& Conditions, std::initializer_list<std::string_view> GroupBy,
		                                                         std::initializer_list<std::string_view> Aggregates) const;
		// Works through everything a search finds, `BatchSize` records at a time, in id
		// order. Each batch is let go when the function returns, so memory stays flat
		// however many records there are. Use the batch it is given, not records from outside.
		// The batches are one step of the transaction: if the function throws, what all of them
		// changed is undone, the rest of the transaction stays, and the error goes on to the caller.
		template <class F>
		void ForEachBatch(const FDomain& Conditions, uint32_t BatchSize, F&& Body) const;

		// ---- working with the set, as in Odoo ----

		// Exactly one record, or an error: ensure_one().
		void EnsureOne() const
		{
			if (RawRecords.n != 1)
			{
				throw FError("expected one record" + ((RawRecords.cache != nullptr) ? " of '" + Model() + "'" : std::string()) + ", got " + std::to_string(RawRecords.n));
			}
		}
		[[nodiscard]] bool Contains(st_id Wanted) const
		{
			for (uint32_t Index = 0; Index < RawRecords.n; ++Index)
			{
				if (Id(Index) == Wanted)
				{
					return true;
				}
			}
			return false;
		}
		// Those that are still stored: exists(). One may have been deleted since the set was made.
		[[nodiscard]] FRecordset Exists() const;
		// Those the function says yes to: filtered(). The function is given one record at a time.
		template <class F>
		[[nodiscard]] FRecordset Filtered(F&& Keep) const
		{
			auto&& IsKept = std::forward<F>(Keep); // one function for every call, wherever it came from: what it notes in itself stays noted
			std::vector<st_id> KeptIds;
			for (uint32_t Index = 0; Index < RawRecords.n; ++Index)
			{
				if (std::invoke(IsKept, (*this)[Index]))
				{
					KeptIds.push_back(Id(Index));
				}
			}
			return RawRecords.cache ? Browse(KeptIds) : *this;
		}
		// In the order of what the function gives for each record: sorted(key=...).
		template <class F>
			requires std::is_invocable_v<F&, FRecordset>
		FRecordset Sorted(F&& SortKey, bool bDescending = false) const
		{
			using FKeyType = std::decay_t<std::invoke_result_t<F&, FRecordset>>;
			auto&& KeyOf = std::forward<F>(SortKey); // as in Filtered
			std::vector<std::pair<FKeyType, st_id>> Keyed;
			Keyed.reserve(RawRecords.n);
			for (uint32_t Index = 0; Index < RawRecords.n; ++Index)
			{
				Keyed.emplace_back(std::invoke(KeyOf, (*this)[Index]), Id(Index));
			}
			std::stable_sort(Keyed.begin(), Keyed.end(), [bDescending](const auto& Left, const auto& Right)
			{ return bDescending ? Right.first < Left.first : Left.first < Right.first; });
			std::vector<st_id> Ordered;
			Ordered.reserve(Keyed.size());
			for (const auto& Entry : Keyed)
			{
				Ordered.push_back(Entry.second);
			}
			return RawRecords.cache ? Browse(Ordered) : *this;
		}
		// In the order of one field: sorted("name").
		[[nodiscard]] FRecordset Sorted(const std::string_view& Field, bool bDescending = false) const
		{
			std::vector<std::pair<st_value, st_id>> Keyed;
			Keyed.reserve(RawRecords.n);
			for (uint32_t Index = 0; Index < RawRecords.n; ++Index)
			{
				Keyed.emplace_back((*this)[Index].Get(Field).Raw, Id(Index));
			}
			std::ranges::stable_sort(Keyed, [bDescending](const auto& Left, const auto& Right)
			{ return (bDescending ? Detail::ValueOrder(Right.first, Left.first) : Detail::ValueOrder(Left.first, Right.first)) < 0; });
			std::vector<st_id> Ordered;
			Ordered.reserve(Keyed.size());
			for (const auto& Entry : Keyed)
			{
				Ordered.push_back(Entry.second);
			}
			return (RawRecords.cache != nullptr) ? Browse(Ordered) : *this;
		}
		// The records a link leads to, from all of these, each once: mapped("order_id.partner_id").
		// A recordset holds one model, so every link must lead to one: a Reference that names several
		// models is followed one record at a time, with Related() or Mapped() on each record.
		[[nodiscard]] FRecordset Mapped(const std::string_view& Path) const
		{
			FRecordset Current = *this;
			std::string_view Rest = Path;
			while (!Rest.empty() && (Current.RawRecords.cache != nullptr))
			{
				const size_t Dot = Rest.find('.');
				const std::string Step(Rest.substr(0, Dot));
				Rest = Dot == std::string_view::npos ? std::string_view() : Rest.substr(Dot + 1);
				if (Current.IsEmpty())
				{ // none of them: none of the model the path leads to, as in Odoo; through a reference, which may name any of
					// several, of no model, as one that names nothing (410)
					const st_field_slot* Link = Current.Slot(Detail::MakePermanentName(Step), Step.c_str());
					st_cache* Linked = Link->type == ST_F_REFERENCE ? nullptr : GApi->linked_cache(EnvPtr, Current.RawRecords.cache, Link->slot);
					if ((Linked == nullptr) && Link->type != ST_F_REFERENCE)
					{
						Detail::Raise(EnvPtr);
					}
					Current = FRecordset(EnvPtr, st_rs{.cache = Linked, .rows = nullptr, .n = 0, .reserved = 0});
					continue;
				}
				Current = Current.LinkedBy(Step);
			}
			return Current; // past a reference that names nothing: none, of no model, still of this environment
		}
		// One field of every record, in order: mapped("amount").
		[[nodiscard]] std::vector<FValue> Values(const std::string_view& Field) const
		{
			std::vector<FValue> Out;
			Out.reserve(RawRecords.n);
			for (uint32_t Index = 0; Index < RawRecords.n; ++Index)
			{
				Out.push_back((*this)[Index].Get(Field));
			}
			return Out;
		}
		// Both sets together, each record once: a | b.
		FRecordset operator|(const FRecordset& Other) const
		{
			if ((RawRecords.cache == nullptr) || (Other.RawRecords.cache == nullptr))
			{
				return (RawRecords.cache != nullptr) ? *this : Other;
			}
			SameModel(Other);
			std::vector<st_id> All = Ids();
			std::unordered_set<st_id> Seen(All.begin(), All.end());
			for (uint32_t Index = 0; Index < Other.RawRecords.n; ++Index)
			{
				if (Seen.insert(Other.Id(Index)).second)
				{
					All.push_back(Other.Id(Index));
				}
			}
			return Browse(All);
		}
		// The records in both: a & b.
		FRecordset operator&(const FRecordset& Other) const
		{
			return Common(Other, true);
		}
		// The records of this set that are not in the other: a - b.
		FRecordset operator-(const FRecordset& Other) const
		{
			return Common(Other, false);
		}
		// The same records, in any order.
		[[nodiscard]] bool SameAs(const FRecordset& Other) const
		{
			if (RawRecords.n != Other.RawRecords.n || ((RawRecords.n != 0U) && RawRecords.cache != Other.RawRecords.cache))
			{
				return false;
			}
			std::vector<st_id> Mine = Ids();
			std::vector<st_id> Theirs = Other.Ids();
			std::ranges::stable_sort(Mine);
			std::ranges::stable_sort(Theirs);
			return Mine == Theirs;
		}

	private:
		// The records these are linked to by one field, each once, in the order they are met.
		[[nodiscard]] FRecordset LinkedBy(const std::string& Field) const
		{
			FRecordset Linked(EnvPtr, st_rs{}); // none, of no model, until a record leads somewhere
			std::vector<st_id> Found;
			std::unordered_set<st_id> Seen;
			for (uint32_t Index = 0; Index < Num(); ++Index)
			{
				const FRecordset Other = (*this)[Index].Related(Field);
				if (Linked.RawRecords.cache == nullptr)
				{
					Linked = Other;
				}
				else if (Other.RawRecords.cache != nullptr)
				{
					Linked.SameModel(Other, "mapped together: a recordset holds one model, so follow each record on its own with Related()");
				}
				for (const st_id Id : Other.Ids())
				{
					if (Seen.insert(Id).second)
					{
						Found.push_back(Id);
					}
				}
			}
			return (Linked.RawRecords.cache != nullptr) ? Linked.Browse(Found) : Linked;
		}
		void SameModel(const FRecordset& Other, const char* Action = "put together") const
		{
			if (RawRecords.cache != Other.RawRecords.cache)
			{
				throw FError("records of '" + Model() + "' and of '" + Other.Model() + "' cannot be " + Action);
			}
		}
		[[nodiscard]] FRecordset Common(const FRecordset& Other, bool bWanted) const
		{
			if (RawRecords.cache == nullptr)
			{
				return *this;
			}
			std::unordered_set<st_id> Theirs;
			if (Other.RawRecords.cache != nullptr)
			{
				SameModel(Other);
				for (uint32_t Index = 0; Index < Other.RawRecords.n; ++Index)
				{
					Theirs.insert(Other.Id(Index));
				}
			}
			std::vector<st_id> Kept;
			for (uint32_t Index = 0; Index < RawRecords.n; ++Index)
			{
				if ((Theirs.contains(Id(Index))) == bWanted)
				{
					Kept.push_back(Id(Index));
				}
			}
			return Browse(Kept);
		}

	public:
		// The fields declared with this attribute switched on ("tracking"), of those the user may see. "@tracking": only
		// the worked-out ones that are stored, one value with each record. "->res.partner": those that link to one contact.
		// "=>res.partner": those that link to any number of them.
		[[nodiscard]] std::vector<std::string> FieldsWith(const std::string_view& Attr) const
		{
			const st_name* Names = nullptr;
			uint32_t Count = 0;
			if (GApi->fields_with(Through(), RawRecords, Detail::MakePermanentName(Attr), &Names, &Count) == 0) // untested (never so): only a failure of the host itself
			{
				Detail::Raise(EnvPtr); // untested: only after a failure of the host itself
			}
			std::vector<std::string> Out;
			for (const st_name Name : Detail::ListOf(Names, Count))
			{
				Out.push_back(Detail::NameStr(Name));
			}
			return Out;
		}
		// Those of these records that another user may read (or do `Perm` to), by that user's own
		// rights and rules: whom a record may be given to, or shown to.
		[[nodiscard]] FRecordset AllowedFor(st_id Uid, EPerm Perm = EPerm::Read) const
		{
			const st_id* Found = nullptr;
			uint32_t Count = 0;
			if (GApi->user_may(Through(), Uid, RawRecords, static_cast<uint32_t>(Perm), &Found, &Count) == 0) // untested (never so): only a failure of the database
			{
				Detail::Raise(EnvPtr); // untested: only after a failure of the database
			}
			return Browse(Found, Count);
		}
		// Those of them whoever asks may read: all of them in work for the system. For what is shown of records reached
		// through a link, where the rest is left out without a word.
		[[nodiscard]] FRecordset Seen() const;
		[[nodiscard]] FRecordset Browse(const std::vector<st_id>& Ids) const
		{
			return Browse(Ids.data(), NumberAs<uint32_t>(Ids.size()));
		}
		[[nodiscard]] FRecordset Browse(std::initializer_list<st_id> Ids) const
		{
			return Browse(Ids.begin(), NumberAs<uint32_t>(Ids.size()));
		}
		FRecordset Browse(const st_id* Ids, uint32_t Count) const
		{
			const st_rs Result = GApi->browse(Through(), RawRecords.cache, Ids, Count);
			if (Detail::Failed(EnvPtr))
			{
				Detail::Raise(EnvPtr);
			}
			return {EnvPtr, Result};
		}

		// Name-based call with dynamic arguments (the slow path, for RPC-style use).
		FValue CallDynamic(const std::string_view& Method, std::initializer_list<FValue> Args = {}) const
		{
			st_value Returned = Detail::NoValue();
			const st_value* Left = std::empty(Args) ? nullptr : &Args.begin()->Raw;
			if (GApi->call_dynamic(Through(), RawRecords, Detail::MakePermanentName(Method), Left, NumberAs<uint32_t>(Args.size()), &Returned) == 0)
			{
				Detail::Raise(EnvPtr);
			}
			return {Returned};
		}

		template <class ResultType, class... ArgumentTypes>
		ResultType Call(const TMethod<ResultType(ArgumentTypes...)>& Method, std::type_identity_t<ArgumentTypes>... Args) const
		{
			return Method(*this, Args...);
		}

		// The same records with rights and record rules not checked (On), or checked again (Off),
		// as Odoo's sudo(). The user stays the same. Records reached from these (links, method
		// calls) carry the same choice; nothing carries into the next request.
		[[nodiscard]] FRecordset Sudo(bool bOn = true) const
		{
			return {GApi->env_sudo(Through(), bOn ? 1 : 0), RawRecords};
		}
		// Whether these records skip the checks: reached through Sudo(), or the system's own.
		[[nodiscard]] bool IsSudo() const
		{
			return HasFlag(Through()->flags, ST_ENV_SU);
		}
		// Throws unless the environment's user may do `Perm` (one operation) to these records:
		// Odoo's check_access. Under sudo it always passes.
		void CheckAccess(EPerm Perm) const
		{
			if (GApi->check_access(Through(), RawRecords, static_cast<uint32_t>(Perm)) == 0)
			{
				Detail::Raise(EnvPtr);
			}
		}

		[[nodiscard]] FEnv Env() const;
		[[nodiscard]] st_env* RawEnv() const noexcept
		{
			return EnvPtr;
		}
		[[nodiscard]] st_rs Raw() const noexcept
		{
			return RawRecords;
		}
	};

	inline FValue FValue::Ids(const FRecordset& Records)
	{
		const uint32_t Count = (Records.RawEnv() != nullptr) ? Records.Num() : 0;
		if (Count == 0U)
		{
			return Ids(nullptr, 0);
		}
		auto* List = static_cast<st_id*>(Detail::TakeMemory(Records.RawEnv(), sizeof(st_id) * Count)); // lives as long as the environment
		uint32_t Index = 0;
		for (st_id& Id : Detail::ListOf(List, Count))
		{
			Id = Records.Id(Index);
			++Index;
		}
		return Ids(List, Count);
	}
	inline FValue FValue::Link(const FRecordset& Records)
	{
		FValue Result = Ids(Records);
		Result.Raw.type = ST_IDS_ADD;
		return Result;
	}
	inline FValue FValue::Unlink(const FRecordset& Records)
	{
		FValue Result = Ids(Records);
		Result.Raw.type = ST_IDS_REMOVE;
		return Result;
	}

} // namespace Strata
