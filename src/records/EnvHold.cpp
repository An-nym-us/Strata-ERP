// What several may do to the same record at once without clashing: each waits for the one before, and then works on the
// record as that one left it. A number added to in one step, with a limit or without, and records taken before they are
// looked at. Everything else is found out when it is written (FEnv::RequireUnchanged), and done again.
#include "access/Access.h"
#include "basics/Crypto.h"
#include "records/EnvParts.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <optional>

namespace Strata::Core
{

	namespace
	{

		// The record is this transaction's from here, whatever became of it before: what was read of it earlier is read again.
		void ReadAgain(FCache* Cache, uint32_t Row)
		{
			for (std::vector<uint8_t>& States : Cache->States)
			{
				States[Row] = 0;
			}
			Cache->Stamps[Row] = FCache::StampKept;
		}

		// The field a number is added to in the database's own step: of the type asked, stored and of its own (not worked
		// out). Null when the model has no such field by that name.
		const FField* NumberToAddTo(const FModelClass* Model, st_name FieldName, decltype(FField::Type) Type)
		{
			const int Slot = Model->Find(FieldName);
			const FField* Field = Slot < 0 ? nullptr : &Model->Fields[static_cast<size_t>(Slot)];
			return Field && Field->Type == Type && Field->Stored() && !Field->Computed() ? Field : nullptr;
		}

		uint32_t SlotOf(const FModelClass* Model, const FField& Field)
		{
			return static_cast<uint32_t>(&Field - Model->Fields.data());
		}

		// Before a number of records is added to in the database: the right and the rules to change them are asked, what
		// waits is written first so the order of changes holds, and what depends on the field is marked as a write does (F8).
		void BeforeAdding(FEnv* Env, FModelClass* Model, const FField& Field, const std::vector<st_id>& Ids)
		{
			RequireRight(Env, Model, ST_PERM_WRITE);
			RequireRows(Env, Model, ST_PERM_WRITE, Ids);
			WriteComputed(Env);
			Env->NoteTouched(Model, Ids);
			MarkDependentsOutOfDate(Env, Model, {SlotOf(Model, Field)}, Ids, EWhen::Before);
		}

		// After it: what depends on the field is worked out anew, and whoever follows the field hears what each held before.
		void AfterAdding(FEnv* Env, FModelClass* Model, const FField& Field, const std::vector<st_id>& Ids, const std::vector<FVal>& Before)
		{
			MarkDependentsOutOfDate(Env, Model, {SlotOf(Model, Field)}, Ids, EWhen::After);
			if (Field.bFollowed) // untested (always so): noted for nobody, it only takes time
			{
				for (size_t Index = 0; Index < Ids.size(); ++Index)
				{
					NoteChange(Env, Model, Field, Ids[Index], Before[Index]);
				}
			}
		}

		// Adds to a whole-number field of one record, in the database's own step. With `Lowest`, only while the number stays
		// there or above: nothing then, when it would not.
		std::optional<int64_t> Add(FEnv* Env, st_rs Record, st_name FieldName, int64_t By, std::optional<int64_t> Lowest)
		{
			RequireRowsThere(Record);
			FCache* Cache = CacheOf(Record.cache);
			FModelClass* Model = Cache->ModelClass;
			const FField* Field = NumberToAddTo(Model, FieldName, ST_F_INT);
			if (Record.n != 1 || !Field)
			{
				throw FError("increment takes one record and a stored whole-number field of its model");
			}
			const uint32_t Row = Record.rows[0];
			const std::vector<st_id> Ids{Cache->Ids[Row]};
			BeforeAdding(Env, Model, *Field, Ids);
			// access: the right and the rules to change the record were asked just above
			const std::optional<int64_t> Was = Env->Store().Increment(Model->Table, Field->Column, Ids[0], By, Lowest);
			if (!Was)
			{
				return Was;
			}
			ReadAgain(Cache, Row);
			Cache->Set(Row, SlotOf(Model, *Field), FVal::OfInt(*Was + By)); // untested: without it the number is read again, the same
			AfterAdding(Env, Model, *Field, Ids, {FVal::OfInt(*Was)});
			return Was;
		}

		// Each record's amount, the same record twice counting both, in the order of the ids: as the store takes them.
		std::map<st_id, double> AmountsById(const FCache* Cache, st_rs Records, const double* Amounts)
		{
			std::map<st_id, double> Out;
			for (uint32_t Index = 0; Index < Records.n; ++Index)
			{
				if (!std::isfinite(Amounts[Index]))
				{
					throw FError("an amount to add is not a number");
				}
				Out[Cache->Ids[Records.rows[Index]]] += Amounts[Index];
			}
			return Out;
		}

		// Adds to a decimal field of records, each its own amount, in the database's own step (F6): of several who add to
		// the same records at once, every amount counts.
		void AddToMany(FEnv* Env, st_rs Records, st_name FieldName, const double* Amounts, uint32_t Count)
		{
			RequireRowsThere(Records);
			FCache* Cache = CacheOf(Records.cache);
			FModelClass* Model = Cache->ModelClass;
			const FField* Field = NumberToAddTo(Model, FieldName, ST_F_FLOAT);
			if (Count != Records.n || (Count && !Amounts) || !Field)
			{
				throw FError("add_to takes one amount for each record and a stored decimal field of their model");
			}
			const std::map<st_id, double> ById = AmountsById(Cache, Records, Amounts);
			std::vector<st_id> Ids;
			std::vector<double> Sums;
			for (const auto& [Id, Sum] : ById)
			{
				Ids.push_back(Id);
				Sums.push_back(Sum);
			}
			BeforeAdding(Env, Model, *Field, Ids);
			// access: the right and the rules to change the records were asked just above
			const std::vector<FVal> Before = Env->Store().AddTo(Model->Table, Field->Column, Ids, Sums, Field->Digits);
			for (const st_id Id : Ids)
			{
				ReadAgain(Cache, Cache->Row(Id)); // what the database added up is read from it, rounded as it rounded
			}
			AfterAdding(Env, Model, *Field, Ids, Before);
		}

		int STRATA_CALL ApiIncrement(st_env* RawEnv, st_rs Record, st_name FieldName, int64_t By, int64_t* Before)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				*Before = *Add(Env, Record, FieldName, By, std::nullopt);
				return 1;
			}
			catch (const std::exception& Exception)
			{
				Env->Fail(Exception);
				return 0;
			}
		}

		int STRATA_CALL ApiIncrementDownTo(st_env* RawEnv, st_rs Record, st_name FieldName, int64_t By, int64_t Lowest, int64_t* Before, int* Added)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				const std::optional<int64_t> Was = Add(Env, Record, FieldName, By, Lowest);
				*Added = Was ? 1 : 0;
				*Before = Was.value_or(0);
				return 1;
			}
			catch (const std::exception& Exception)
			{
				Env->Fail(Exception);
				return 0;
			}
		}

		// The longest name a lock may have: enough for a model, a few ids and words, not a document.
		constexpr uint64_t LongestLockKey = 1000;

		int STRATA_CALL ApiLockKey(st_env* RawEnv, const char* Key, uint64_t KeyLength)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				if (!Key || !KeyLength || KeyLength > LongestLockKey)
				{
					throw FError("lock_key takes a name of 1 to 1000 bytes");
				}
				const std::string Name(Key, KeyLength);
				if (Name.find('\0') != std::string::npos)
				{
					throw FError("a lock's name has no zero byte");
				}
				// access: a name is no record; whoever runs code may make others who keep the same name wait
				Env->Store().LockKey(Name);
				return 1;
			}
			catch (const std::exception& Exception)
			{
				Env->Fail(Exception);
				return 0;
			}
		}

		// The counter kept beside a whole-number field of one record (number_beside).
		std::string CounterName(const std::string& Table, const std::string& Column, st_id Id)
		{
			return CounterNameStart(Table, Column) + std::to_string(Id);
		}

		// Start + Taken * By, or an error where it would not fit in 64 bits.
		int64_t CountedNumber(int64_t Start, int64_t Taken, int64_t By)
		{
			constexpr int64_t Most = std::numeric_limits<int64_t>::max();
			if (Taken > Most / By || (Start > 0 && Taken * By > Most - Start))
			{
				throw FError("the sequence has run past the largest number it can hold");
			}
			return Start + Taken * By;
		}

		int STRATA_CALL ApiNumberBeside(st_env* RawEnv, st_rs Record, st_name FieldName, int64_t By, int What, int64_t* Number)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				RequireRowsThere(Record);
				FCache* Cache = CacheOf(Record.cache);
				FModelClass* Model = Cache->ModelClass;
				const FField* Field = NumberToAddTo(Model, FieldName, ST_F_INT);
				if (Record.n != 1 || !Field || What < 0 || What > 2 || By < 1 || By > 1000000000)
				{
					throw FError("number_beside takes one record, a stored whole-number field of its model, a step of 1 to 1,000,000,000, and 0, 1 or 2");
				}
				const std::vector<st_id> Ids{Cache->Ids[Record.rows[0]]};
				const auto Right = What == 2 ? ST_PERM_WRITE : ST_PERM_READ;
				RequireRight(Env, Model, Right);
				RequireRows(Env, Model, Right, Ids);
				Flush(Env); // the start may just have been written
				const std::string Name = CounterName(Model->Table, Field->Column, Ids[0]);
				// access: the right and the rules for the record were asked just above
				if (What == 2)
				{
					Env->Store().ForgetCounter(Name);
					*Number = 0;
					return 1;
				}
				// access: the right and the rules to read the record were asked above
				const std::vector<std::vector<FVal>> Rows = Env->Store().Read(Model->Table, Ids, {Field->Column});
				const int64_t Start = Rows.empty() || Rows[0].empty() || Rows[0][0].IsNull() ? 0 : Rows[0][0].IntValue;
				*Number = CountedNumber(Start, What == 0 ? Env->Store().TakeFromCounter(Name) : Env->Store().CounterTaken(Name), By);
				return 1;
			}
			catch (const std::exception& Exception)
			{
				Env->Fail(Exception);
				return 0;
			}
		}

		int STRATA_CALL ApiAddTo(st_env* RawEnv, st_rs Records, st_name FieldName, const double* Amounts, uint32_t Count)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				AddToMany(Env, Records, FieldName, Amounts, Count);
				return 1;
			}
			catch (const std::exception& Exception)
			{
				Env->Fail(Exception);
				return 0;
			}
		}

		// Keeps records to the transaction, in the order of their ids: two that take the same ones never wait for each other.
		st_rs STRATA_CALL ApiTakeFree(st_env* RawEnv, st_rs Of, st_domain Domain)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				FCache* Cache = CacheOf(Of.cache);
				FModelClass* Model = Cache->ModelClass;
				// Only who may change a record may make others pass it over.
				RequireRight(Env, Model, ST_PERM_WRITE);
				if (Domain.offset)
				{
					throw FError("take_free takes from the start of what it finds: no offset");
				}
				Flush(Env); // what is taken is found from the records as they were read
				const st_rs Taken = FoundRecords(Env, Cache, Domain, {}, true);
				std::vector<st_id> Ids;
				for (uint32_t Index = 0; Index < Taken.n; ++Index)
				{
					Ids.push_back(Cache->Ids[Taken.rows[Index]]);
				}
				RequireRows(Env, Model, ST_PERM_WRITE, Ids); // those found to read are refused whole if one may not be changed
				for (uint32_t Index = 0; Index < Taken.n; ++Index)
				{
					ReadAgain(Cache, Taken.rows[Index]);
				}
				return Taken;
			}
			catch (const std::exception& Exception)
			{
				Env->Fail(Exception);
				return st_rs{};
			}
		}

		int STRATA_CALL ApiLockRecords(st_env* RawEnv, st_rs Records)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				RequireRowsThere(Records);
				FCache* Cache = CacheOf(Records.cache);
				FModelClass* Model = Cache->ModelClass;
				std::vector<std::pair<st_id, uint32_t>> Taken;
				for (uint32_t Index = 0; Index < Records.n; ++Index)
				{
					Taken.emplace_back(Cache->Ids[Records.rows[Index]], Records.rows[Index]);
				}
				std::ranges::sort(Taken); // untested: only keeps two who take the same records in opposite orders from waiting for each other for good
				std::vector<st_id> Ids;
				std::ranges::transform(Taken, std::back_inserter(Ids), &std::pair<st_id, uint32_t>::first);
				// Only who may change a record may make others wait for it.
				RequireRight(Env, Model, ST_PERM_WRITE);
				RequireRows(Env, Model, ST_PERM_WRITE, Ids);
				Flush(Env); // what waits was worked out from the records as they were read
				for (const auto& [Id, Row] : Taken)
				{
					Env->Store().LockRow(Model->Table, Id); // access: asked just above
					ReadAgain(Cache, Row);
				}
				return 1;
			}
			catch (const std::exception& Exception)
			{
				Env->Fail(Exception);
				return 0;
			}
		}

	} // namespace

	void FillHoldApi(st_host_api& Api)
	{
		Api.increment = &ApiIncrement;
		Api.increment_down_to = &ApiIncrementDownTo;
		Api.lock_records = &ApiLockRecords;
		Api.take_free = &ApiTakeFree;
		Api.add_to = &ApiAddTo;
		Api.lock_key = &ApiLockKey;
		Api.number_beside = &ApiNumberBeside;
	}

} // namespace Strata::Core
