// Strata/SdkRecords.h
//
// Typed field handles and recordsets (part of Strata/Sdk.h).
#pragma once

#include "SdkValue.h"

#include <optional>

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
			static bool Ok(uint32_t Type)
			{
				return Type == ST_F_BOOL;
			}
			static bool Get(st_cell Cell)
			{
				return Cell.i != 0;
			}
			static bool Val(const st_value& Value)
			{
				return FValue(Value).AsBool();
			}
		};
		template <>
		struct TCellCodec<int64_t>
		{
			static bool Ok(uint32_t Type)
			{
				return Type == ST_F_INT || Type == ST_F_MANY2ONE || Type == ST_F_BOOL;
			}
			static int64_t Get(st_cell Cell)
			{
				return Cell.i;
			}
			static int64_t Val(const st_value& Value)
			{
				return FValue(Value).AsInt();
			}
		};
		template <>
		struct TCellCodec<double>
		{
			static bool Ok(uint32_t Type)
			{
				return Type == ST_F_FLOAT || Type == ST_F_MONETARY;
			}
			static double Get(st_cell Cell)
			{
				return Cell.f;
			}
			static double Val(const st_value& Value)
			{
				return FValue(Value).AsFloat();
			}
		};
		template <>
		struct TCellCodec<std::string_view>
		{
			static bool Ok(uint32_t Type)
			{
				return Type == ST_F_CHAR || Type == ST_F_TEXT || Type == ST_F_SELECTION || Type == ST_F_HTML || Type == ST_F_BINARY || Type == ST_F_JSON;
			}
			static std::string_view Get(st_cell Cell)
			{
				return Cell.p ? std::string_view(Cell.p->data, Cell.p->len) : std::string_view();
			}
			static std::string_view Val(const st_value& Value)
			{
				return FValue(Value).AsStr();
			}
		};
		template <>
		struct TCellCodec<FDateValue>
		{
			static bool Ok(uint32_t Type)
			{
				return Type == ST_F_DATE;
			}
			static FDateValue Get(st_cell Cell)
			{
				return FDateValue{Cell.i};
			}
			static FDateValue Val(const st_value& Value)
			{
				return FValue(Value).AsDate();
			}
		};
		template <>
		struct TCellCodec<FDatetimeValue>
		{
			static bool Ok(uint32_t Type)
			{
				return Type == ST_F_DATETIME;
			}
			static FDatetimeValue Get(st_cell Cell)
			{
				return FDatetimeValue{Cell.i};
			}
			static FDatetimeValue Val(const st_value& Value)
			{
				return FValue(Value).AsDatetime();
			}
		};
	} // namespace Detail

	// TField<double> CreditLimit{"credit_limit"};  T is bool, int64_t, double, std::string_view,
	// FDateValue or FDatetimeValue, or FRecordset for a many2one, one2many or many2many field read as records.
	template <class T>
	struct TField : Detail::FKey
	{
		const char* Text;
		st_name Name = 0;
		explicit TField(const char* Str)
			: Text(Str)
		{
		}
		void Bind() override
		{
			Name = Detail::MakePermanentName(Text);
		}
	};

	// ---- recordsets ------------------------------------------------------------

	namespace Detail
	{
		// How two values sort: nothing first, text by its letters, the rest as numbers.
		inline int ValueOrder(const st_value& Left, const st_value& Right)
		{
			if (Left.type == ST_NULL || Right.type == ST_NULL)
			{
				return (Left.type != ST_NULL) - (Right.type != ST_NULL);
			}
			if (Left.type == ST_STR && Right.type == ST_STR)
			{
				const int Order = std::string_view(Left.u.s, Left.len).compare(std::string_view(Right.u.s, Right.len));
				return (Order > 0) - (Order < 0);
			}
			const double First = Left.type == ST_FLOAT ? Left.u.f : static_cast<double>(Left.u.i);
			const double Second = Right.type == ST_FLOAT ? Right.u.f : static_cast<double>(Right.u.i);
			return (First > Second) - (First < Second);
		}
	} // namespace Detail

	class FRecordset
	{
		st_env* EnvPtr = nullptr;
		st_rs RawRecords{};

		void NeedOne() const
		{
			if (!RawRecords.cache || RawRecords.n == 0)
			{
				throw FError("expected a record, got an empty recordset");
			}
			if (RawRecords.n != 1)
			{
				throw FError("expected one record of '" + Model() + "', got " + std::to_string(RawRecords.n)); // Odoo's "Expected singleton"
			}
		}
		const st_field_slot* Slot(st_name Name, const char* Text) const
		{
			const st_field_slot* FieldSlot = st_find_slot(RawRecords.cache->model, Name);
			if (!FieldSlot)
			{
				throw FError("model '" + Detail::NameStr(RawRecords.cache->model->name) + "' has no field '" + Text + "'");
			}
			return FieldSlot;
		}
		FRecordset Related(const st_field_slot* FieldSlot) const
		{
			st_rs Result = GApi->rel_get(EnvPtr, RawRecords.cache, RawRecords.rows[0], FieldSlot->slot);
			if (Detail::Failed(EnvPtr))
			{
				Detail::Raise(EnvPtr);
			}
			return FRecordset(EnvPtr, Result);
		}

	public:
		FRecordset() = default;
		FRecordset(st_env* InEnv, st_rs InRs)
			: EnvPtr(InEnv), RawRecords(InRs)
		{
		}

		uint32_t Num() const
		{
			return RawRecords.n;
		}
		bool IsEmpty() const
		{
			return RawRecords.n == 0;
		}
		st_id Id(uint32_t Index = 0) const
		{
			return Index < RawRecords.n ? RawRecords.cache->ids[RawRecords.rows[Index]] : 0;
		}
		std::vector<st_id> Ids() const
		{
			std::vector<st_id> Out(RawRecords.n);
			for (uint32_t Index = 0; Index < RawRecords.n; ++Index)
			{
				Out[Index] = Id(Index);
			}
			return Out;
		}
		FRecordset operator[](uint32_t Index) const
		{
			return FRecordset(EnvPtr, st_rs{RawRecords.cache, RawRecords.rows + Index, 1, 0});
		}
		std::string Model() const
		{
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
			FIterator& operator++()
			{
				++Index;
				return *this;
			}
			bool operator!=(const FIterator& Other) const
			{
				return Index != Other.Index;
			}
		};
		FIterator begin() const
		{
			return FIterator{this, 0};
		}
		FIterator end() const
		{
			return FIterator{this, RawRecords.n};
		}

		// Typed read of one record (an error for several, as in Odoo): a direct memory read when the value is loaded.
		template <class T>
		T Get(const TField<T>& Field) const
		{
			NeedOne();
			const st_field_slot* FieldSlot = Slot(Field.Name, Field.Text);
			if (!Detail::TCellCodec<T>::Ok(FieldSlot->type))
			{
				throw FError(std::string("field '") + Field.Text + "' is read with the wrong type");
			}
			uint32_t Row = RawRecords.rows[0];
			const uint8_t* Undeclared = RawRecords.cache->undeclared;                                 // set while a compute method runs
			if (!(FieldSlot->flags & ST_FF_INDIRECT) && !(Undeclared && Undeclared[FieldSlot->slot])) // untested (without "Undeclared[FieldSlot->slot]"): the long way round gives the same
			{
				const st_column& CachedColumn = RawRecords.cache->cols[FieldSlot->slot];
				uint8_t State = CachedColumn.state[Row];
				if (State == 1)
				{
					return Detail::TCellCodec<T>::Get(CachedColumn.cells[Row]);
				}
				if (State == 2)
				{
					return T{};
				}
			}
			st_value Value{};
			if (!GApi->cell_get(EnvPtr, RawRecords.cache, Row, FieldSlot->slot, &Value))
			{
				Detail::Raise(EnvPtr);
			}
			return Detail::TCellCodec<T>::Val(Value);
		}

		// The records a relational field refers to: for several records, all that any of them refers to, each once.
		FRecordset Get(const TField<FRecordset>& Field) const
		{
			if (RawRecords.n == 1) // untested (never so): the long way round gives the same
			{
				return Related(Slot(Field.Name, Field.Text));
			}
			return Related(std::string_view(Field.Text));
		}
		FRecordset Related(std::string_view Field) const
		{
			if (RawRecords.n > 1)
			{
				return Mapped(Field);
			}
			NeedOne();
			std::string Text(Field);
			return Related(Slot(Detail::MakePermanentName(Field), Text.c_str()));
		}

		FValue Get(std::string_view Field) const
		{
			NeedOne();
			std::string Text(Field);
			const st_field_slot* FieldSlot = Slot(Detail::MakePermanentName(Field), Text.c_str());
			st_value Value{};
			if (!GApi->cell_get(EnvPtr, RawRecords.cache, RawRecords.rows[0], FieldSlot->slot, &Value))
			{
				Detail::Raise(EnvPtr);
			}
			return FValue(Value);
		}

		// In a method told of changes (AfterChange): whether the record was made in this same transaction, also when it
		// was told of before.
		bool IsMadeNow() const
		{
			NeedOne();
			return GApi->made_now(EnvPtr, RawRecords.cache, RawRecords.rows[0]) != 0;
		}
		// In a method told of changes (AfterChange): the value this record had before the change. A new record had none.
		//   if (Order.Before("state").AsStr() == "draft") ...
		FValue Before(std::string_view Field) const
		{
			NeedOne();
			std::string Text(Field);
			st_value Value{};
			if (!GApi->value_before(EnvPtr, RawRecords.cache, RawRecords.rows[0], Slot(Detail::MakePermanentName(Field), Text.c_str())->slot, &Value))
			{
				Detail::Raise(EnvPtr);
			}
			return FValue(Value);
		}

		// Sets one field of the first record. Inside the field's compute method
		// this assigns the computed value; anywhere else it writes the field.
		void Set(std::string_view Field, const FValue& Value) const
		{
			NeedOne();
			std::string Text(Field);
			const st_field_slot* FieldSlot = Slot(Detail::MakePermanentName(Field), Text.c_str());
			if (!GApi->cell_set(EnvPtr, RawRecords.cache, RawRecords.rows[0], FieldSlot->slot, Value.Raw))
			{
				Detail::Raise(EnvPtr);
			}
		}
		template <class T>
		void Set(const TField<T>& Field, std::type_identity_t<T> Value) const
		{
			NeedOne();
			if (!GApi->cell_set(EnvPtr, RawRecords.cache, RawRecords.rows[0], Slot(Field.Name, Field.Text)->slot, FValue(Value).Raw))
			{
				Detail::Raise(EnvPtr);
			}
		}

		// Sum of a float field over every record: a tight loop over one column.
		double Sum(const TField<double>& Field) const
		{
			if (!RawRecords.cache || RawRecords.n == 0)
			{
				return 0;
			}
			const st_field_slot* FieldSlot = Slot(Field.Name, Field.Text);
			if (FieldSlot->flags & ST_FF_INDIRECT)
			{
				double Acc = 0;
				for (FRecordset Record : *this)
				{
					Acc += Record.Get(Field);
				}
				return Acc;
			}
			if (!GApi->ensure_loaded(EnvPtr, RawRecords.cache, FieldSlot->slot))
			{
				Detail::Raise(EnvPtr);
			}
			const st_column& CachedColumn = RawRecords.cache->cols[FieldSlot->slot];
			double Acc = 0;
			for (uint32_t Index = 0; Index < RawRecords.n; ++Index)
			{
				const uint32_t Row = RawRecords.rows[Index];
				if (CachedColumn.state[Row] == 0)
				{ // not loaded: a record the user may not read, which reading one value says (or it is gone)
					st_value Value{};
					if (!GApi->cell_get(EnvPtr, RawRecords.cache, Row, FieldSlot->slot, &Value))
					{
						Detail::Raise(EnvPtr);
					}
				}
				Acc += CachedColumn.cells[Row].f;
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
		int64_t NumberBeside(std::string_view Field, int64_t By, int What) const
		{
			int64_t Number = 0;
			if (!GApi->number_beside(EnvPtr, RawRecords, Detail::MakePermanentName(Field), By, What, &Number))
			{
				Detail::Raise(EnvPtr);
			}
			return Number;
		}

	public:
		int64_t Increment(std::string_view Field, int64_t By = 1) const
		{
			int64_t Before = 0;
			if (!GApi->increment(EnvPtr, RawRecords, Detail::MakePermanentName(Field), By, &Before))
			{
				Detail::Raise(EnvPtr);
			}
			return Before;
		}
		// Numbers counted beside a whole-number field of this one record, apart from the transaction, as a "standard"
		// ir.sequence gives them: nobody waits for another, and a number taken by work that is taken back is skipped.
		// TakeNumberBeside gives the field's value plus `By` for every one taken before; NextNumberBeside says which the
		// next would be; RestartNumbersBeside counts from the field's value again (write the new start there first).
		int64_t TakeNumberBeside(std::string_view Field, int64_t By = 1) const
		{
			return NumberBeside(Field, By, 0);
		}
		int64_t NextNumberBeside(std::string_view Field, int64_t By = 1) const
		{
			return NumberBeside(Field, By, 1);
		}
		void RestartNumbersBeside(std::string_view Field) const
		{
			NumberBeside(Field, 1, 2);
		}
		// The same, only while the number stays at `Lowest` or above: the database decides that in the step it adds in, so of
		// several who take the last ones at once nobody takes what is not there. Gives the value it had, or nothing when
		// it would have gone below:   if (!Voucher.IncrementDownTo("uses_left", -1, 0)) { ...none left... }
		std::optional<int64_t> IncrementDownTo(std::string_view Field, int64_t By, int64_t Lowest) const
		{
			int64_t Before = 0;
			int Added = 0;
			if (!GApi->increment_down_to(EnvPtr, RawRecords, Detail::MakePermanentName(Field), By, Lowest, &Before, &Added))
			{
				Detail::Raise(EnvPtr);
			}
			return Added ? std::optional<int64_t>(Before) : std::nullopt;
		}
		// Adds to a decimal field of these records, the i-th amount to the i-th record, in one step of the database: of
		// several who add to the same records at once, every amount counts. For quantities kept, reserved and received:
		//   Quants.AddTo("reserved_quantity", {2.0, -1.5});
		void AddTo(std::string_view Field, const std::vector<double>& Amounts) const
		{
			if (!GApi->add_to(EnvPtr, RawRecords, Detail::MakePermanentName(Field), Amounts.data(), static_cast<uint32_t>(Amounts.size())))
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
			if (!GApi->lock_records(EnvPtr, RawRecords))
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
		std::vector<std::vector<FValue>> ReadGroup(const FDomain& Conditions, std::initializer_list<std::string_view> GroupBy,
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
		const FRecordset& EnsureOne() const
		{
			if (RawRecords.n != 1)
			{
				throw FError("expected one record" + (RawRecords.cache ? " of '" + Model() + "'" : std::string()) + ", got " + std::to_string(RawRecords.n));
			}
			return *this;
		}
		bool Contains(st_id Wanted) const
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
		FRecordset Exists() const;
		// Those the function says yes to: filtered(). The function is given one record at a time.
		template <class F>
		FRecordset Filtered(F&& Keep) const
		{
			std::vector<st_id> Kept;
			for (uint32_t Index = 0; Index < RawRecords.n; ++Index)
			{
				if (Keep((*this)[Index]))
				{
					Kept.push_back(Id(Index));
				}
			}
			return RawRecords.cache ? Browse(Kept.data(), static_cast<uint32_t>(Kept.size())) : *this;
		}
		// In the order of what the function gives for each record: sorted(key=...).
		template <class F>
			requires std::is_invocable_v<F&, FRecordset>
		FRecordset Sorted(F&& Key, bool bDescending = false) const
		{
			using FKeyType = std::decay_t<std::invoke_result_t<F&, FRecordset>>;
			std::vector<std::pair<FKeyType, st_id>> Keyed;
			Keyed.reserve(RawRecords.n);
			for (uint32_t Index = 0; Index < RawRecords.n; ++Index)
			{
				Keyed.emplace_back(Key((*this)[Index]), Id(Index));
			}
			std::stable_sort(Keyed.begin(), Keyed.end(), [bDescending](const auto& Left, const auto& Right)
			{ return bDescending ? Right.first < Left.first : Left.first < Right.first; });
			std::vector<st_id> Ordered;
			Ordered.reserve(Keyed.size());
			for (const auto& Entry : Keyed)
			{
				Ordered.push_back(Entry.second);
			}
			return RawRecords.cache ? Browse(Ordered.data(), static_cast<uint32_t>(Ordered.size())) : *this;
		}
		// In the order of one field: sorted("name").
		FRecordset Sorted(std::string_view Field, bool bDescending = false) const
		{
			std::vector<std::pair<st_value, st_id>> Keyed;
			Keyed.reserve(RawRecords.n);
			for (uint32_t Index = 0; Index < RawRecords.n; ++Index)
			{
				Keyed.emplace_back((*this)[Index].Get(Field).Raw, Id(Index));
			}
			std::stable_sort(Keyed.begin(), Keyed.end(), [bDescending](const auto& Left, const auto& Right)
			{ return (bDescending ? Detail::ValueOrder(Right.first, Left.first) : Detail::ValueOrder(Left.first, Right.first)) < 0; });
			std::vector<st_id> Ordered;
			Ordered.reserve(Keyed.size());
			for (const auto& Entry : Keyed)
			{
				Ordered.push_back(Entry.second);
			}
			return RawRecords.cache ? Browse(Ordered.data(), static_cast<uint32_t>(Ordered.size())) : *this;
		}
		// The records a link leads to, from all of these, each once: mapped("order_id.partner_id").
		// A recordset holds one model, so every link must lead to one: a Reference that names several
		// models is followed one record at a time, with Related() or Mapped() on each record.
		FRecordset Mapped(std::string_view Path) const
		{
			FRecordset Current = *this;
			while (!Path.empty() && Current.RawRecords.cache)
			{
				const size_t Dot = Path.find('.');
				const std::string Step(Path.substr(0, Dot));
				Path = Dot == std::string_view::npos ? std::string_view() : Path.substr(Dot + 1);
				if (Current.IsEmpty())
				{ // none of them: none of the model the path leads to, as in Odoo
					st_cache* Linked = GApi->linked_cache(EnvPtr, Current.RawRecords.cache, Current.Slot(Detail::MakePermanentName(Step), Step.c_str())->slot);
					if (!Linked)
					{
						Detail::Raise(EnvPtr);
					}
					Current = FRecordset(EnvPtr, st_rs{Linked, nullptr, 0, 0});
					continue;
				}
				FRecordset Linked;
				std::vector<st_id> Found;
				std::unordered_set<st_id> Seen;
				for (uint32_t Index = 0; Index < Current.Num(); ++Index)
				{
					const FRecordset Other = Current[Index].Related(Step);
					if (!Linked.RawRecords.cache)
					{
						Linked = Other;
					}
					else if (Other.RawRecords.cache)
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
				Current = Linked.RawRecords.cache ? Linked.Browse(Found.data(), static_cast<uint32_t>(Found.size())) : Linked;
			}
			return Path.empty() ? Current : FRecordset();
		}
		// One field of every record, in order: mapped("amount").
		std::vector<FValue> Values(std::string_view Field) const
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
			if (!RawRecords.cache || !Other.RawRecords.cache)
			{
				return RawRecords.cache ? *this : Other;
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
			return Browse(All.data(), static_cast<uint32_t>(All.size()));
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
		bool SameAs(const FRecordset& Other) const
		{
			if (RawRecords.n != Other.RawRecords.n || (RawRecords.n && RawRecords.cache != Other.RawRecords.cache))
			{
				return false;
			}
			std::vector<st_id> Mine = Ids(), Theirs = Other.Ids();
			std::sort(Mine.begin(), Mine.end());
			std::sort(Theirs.begin(), Theirs.end());
			return Mine == Theirs;
		}

	private:
		void SameModel(const FRecordset& Other, const char* Action = "put together") const
		{
			if (RawRecords.cache != Other.RawRecords.cache)
			{
				throw FError("records of '" + Model() + "' and of '" + Other.Model() + "' cannot be " + Action);
			}
		}
		FRecordset Common(const FRecordset& Other, bool bWanted) const
		{
			if (!RawRecords.cache)
			{
				return *this;
			}
			std::unordered_set<st_id> Theirs;
			if (Other.RawRecords.cache)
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
				if ((Theirs.count(Id(Index)) > 0) == bWanted)
				{
					Kept.push_back(Id(Index));
				}
			}
			return Browse(Kept.data(), static_cast<uint32_t>(Kept.size()));
		}

	public:
		// The fields declared with this attribute switched on ("tracking"), of those the user may see. "@tracking": only
		// the worked-out ones that are stored, one value with each record. "->res.partner": those that link to one contact.
		std::vector<std::string> FieldsWith(std::string_view Attr) const
		{
			const st_name* Names = nullptr;
			uint32_t Count = 0;
			if (!GApi->fields_with(EnvPtr, RawRecords, Detail::MakePermanentName(Attr), &Names, &Count)) // untested (never so): only a failure of the host itself
			{
				Detail::Raise(EnvPtr); // untested: only after a failure of the host itself
			}
			std::vector<std::string> Out;
			for (uint32_t Index = 0; Index < Count; ++Index)
			{
				Out.push_back(Detail::NameStr(Names[Index]));
			}
			return Out;
		}
		// Those of these records that another user may read (or do `Perm` to), by that user's own
		// rights and rules: whom a record may be given to, or shown to.
		FRecordset AllowedFor(st_id Uid, EPerm Perm = EPerm::Read) const
		{
			const st_id* Found = nullptr;
			uint32_t Count = 0;
			if (!GApi->user_may(EnvPtr, Uid, RawRecords, static_cast<uint32_t>(Perm), &Found, &Count)) // untested (never so): only a failure of the database
			{
				Detail::Raise(EnvPtr); // untested: only after a failure of the database
			}
			return Browse(Found, Count);
		}
		// Those of them whoever asks may read: all of them in work for the system. For what is shown of records reached
		// through a link, where the rest is left out without a word.
		FRecordset Seen() const;
		FRecordset Browse(const std::vector<st_id>& Ids) const
		{
			return Browse(Ids.data(), static_cast<uint32_t>(Ids.size()));
		}
		FRecordset Browse(std::initializer_list<st_id> Ids) const
		{
			return Browse(Ids.begin(), static_cast<uint32_t>(Ids.size()));
		}
		FRecordset Browse(const st_id* Ids, uint32_t Count) const
		{
			st_rs Result = GApi->browse(EnvPtr, RawRecords.cache, Ids, Count);
			if (Detail::Failed(EnvPtr))
			{
				Detail::Raise(EnvPtr);
			}
			return FRecordset(EnvPtr, Result);
		}

		// Name-based call with dynamic arguments (the slow path, for RPC-style use).
		FValue CallDynamic(std::string_view Method, std::initializer_list<FValue> Args = {}) const
		{
			st_value Returned{};
			const st_value* Left = Args.size() ? &Args.begin()->Raw : nullptr;
			if (!GApi->call_dynamic(EnvPtr, RawRecords, Detail::MakePermanentName(Method), Left, static_cast<uint32_t>(Args.size()), &Returned))
			{
				Detail::Raise(EnvPtr);
			}
			return FValue(Returned);
		}

		template <class ResultType, class... ArgumentTypes>
		ResultType Call(const TMethod<ResultType(ArgumentTypes...)>& Method, std::type_identity_t<ArgumentTypes>... Args) const
		{
			return Method(*this, Args...);
		}

		// The same records with rights and record rules not checked (On), or checked again (Off),
		// as Odoo's sudo(). The user stays the same. Records reached from these (links, method
		// calls) carry the same choice; nothing carries into the next request.
		FRecordset Sudo(bool bOn = true) const
		{
			return FRecordset(GApi->env_sudo(EnvPtr, bOn ? 1 : 0), RawRecords);
		}
		// Whether these records skip the checks: reached through Sudo(), or the system's own.
		bool IsSudo() const
		{
			return (EnvPtr->flags & ST_ENV_SU) != 0;
		}
		// Throws unless the environment's user may do `Perm` (one operation) to these records:
		// Odoo's check_access. Under sudo it always passes.
		void CheckAccess(EPerm Perm) const
		{
			if (!GApi->check_access(EnvPtr, RawRecords, static_cast<uint32_t>(Perm)))
			{
				Detail::Raise(EnvPtr);
			}
		}

		FEnv Env() const;
		st_env* RawEnv() const
		{
			return EnvPtr;
		}
		st_rs Raw() const
		{
			return RawRecords;
		}
	};

	inline FValue FValue::Ids(const FRecordset& Records)
	{
		uint32_t Count = Records.RawEnv() ? Records.Num() : 0;
		if (!Count)
		{
			return Ids(nullptr, 0);
		}
		st_id* List = static_cast<st_id*>(Detail::TakeMemory(Records.RawEnv(), sizeof(st_id) * Count)); // lives as long as the environment
		for (uint32_t Index = 0; Index < Count; ++Index)
		{
			List[Index] = Records.Id(Index);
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
