// What several may do to the same record at once without clashing: each waits for the one before, and then works on the
// record as that one left it. A number added to in one step, with a limit or without, and records taken before they are
// looked at. Everything else is found out when it is written (FEnv::RequireUnchanged), and done again.
#include "Strata/Sdk.h"
#include "access/Access.h"
#include "basics/Values.h"
#include "basics/WorkMeasure.h"
#include "models/Field.h"
#include "records/EnvParts.h"
#include "records/Environment.h"
#include "storage/Store.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		// The record is this transaction's from here, whatever became of it before: what was read of it earlier is read again.
		void ReadAgain(FCache& Cache, uint32_t Row)
		{
			for (uint32_t Slot = 0; Slot < Cache.States.size(); ++Slot)
			{
				Cache.ForgetCell(Row, Slot);
			}
			Cache.Stamps.at(Row) = FCache::StampKept;
		}

		// The same of a record kept already: nobody else has changed its row since, but who is in its lists, and what is worked out
		// from others when it is read, may be another.
		void ReadAround(FCache& Cache, uint32_t Row)
		{
			for (const FField& Field : RequirePointed(Cache.ModelClass).Fields)
			{
				if (IsMany(Field.Type) || !Field.Stored())
				{
					Cache.ForgetCell(Row, Field.Slot);
				}
			}
		}

		// The field a number is added to in the database's own step: of the type asked, stored and of its own (not worked
		// out). Null when the model has no such field by that name.
		const FField* NumberToAddTo(const FModelClass* Model, st_name FieldName, decltype(FField::Type) Type)
		{
			const int Slot = RequirePointed(Model).Find(FieldName);
			const FField* Field = Slot < 0 ? nullptr : &RequirePointed(Model).Fields.at(static_cast<size_t>(Slot));
			return (Field != nullptr) && Field->Type == Type && Field->Stored() && !Field->Computed() ? Field : nullptr;
		}

		// Before a number of records is added to in the database: the right and the rules to change them are asked, what
		// waits is written first so the order of changes holds, and what depends on the field is marked as a write does (F8).
		void BeforeAdding(FEnv* Env, FModelClass* Model, const FField& Field, const std::vector<st_id>& Ids)
		{
			RequireRight(Env, Model, ST_PERM_WRITE);
			RequireRows(Env, Model, ST_PERM_WRITE, Ids);
			WriteComputed(Env);
			RequirePointed(Env).NoteTouched(Model, Ids);
			MarkDependentsOutOfDate(Env, Model, {Field.Slot}, Ids, EWhen::Before);
		}

		// After it: what depends on the field is worked out anew, and whoever follows the field hears what each held before.
		void AfterAdding(FEnv* Env, const FModelClass* Model, const FField& Field, const std::vector<st_id>& Ids, const std::vector<FVal>& Before)
		{
			MarkDependentsOutOfDate(Env, Model, {Field.Slot}, Ids, EWhen::After);
			if (IsFollowed(Env, Model, Field)) // untested (always so): noted for nobody, it only takes time
			{
				for (size_t Index = 0; Index < Ids.size(); ++Index)
				{
					NoteChange(Env, Model, Field, Ids.at(Index), Before.at(Index));
				}
			}
		}

		// Adds to a whole-number field of one record, in the database's own step. With `Lowest`, only while the number stays
		// there or above: nothing then, when it would not.
		std::optional<int64_t> Add(FEnv* Env, st_rs Record, st_name FieldName, int64_t By, std::optional<int64_t> Lowest)
		{
			RequireRowsThere(Record);
			FCache* Cache = CacheOf(Record.cache);
			FModelClass* Model = RequirePointed(Cache).ModelClass;
			const FField* Field = NumberToAddTo(Model, FieldName, ST_F_INT);
			if (Record.n != 1 || (Field == nullptr))
			{
				throw FError("increment takes one record and a stored whole-number field of its model");
			}
			const uint32_t Row = Detail::RowsOf(Record).at(0);
			const std::vector<st_id> Ids{RequirePointed(Cache).Ids.at(Row)};
			FWorkMeasure::CountWritten(Ids.size(), 0);
			BeforeAdding(Env, Model, *Field, Ids);
			// access: the right and the rules to change the record were asked just above
			const std::optional<int64_t> Was = RequirePointed(Env).StoreToChange().Increment(Model->Table, Field->Column, Ids.at(0), By, Lowest);
			if (!Was)
			{
				return Was;
			}
			ReadAgain(RequirePointed(Cache), Row);
			RequirePointed(Cache).Set(Row, Field->Slot, FVal::OfInt(*Was + By)); // untested: without it the number is read again, the same
			AfterAdding(Env, Model, *Field, Ids, {FVal::OfInt(*Was)});
			return Was;
		}

		// Each record's amount, the same record twice counting both, in the order of the ids: as the store takes them.
		std::map<st_id, double> AmountsById(const st_rs& Records, TListView<const double> Amounts)
		{
			std::map<st_id, double> Out;
			for (uint32_t Index = 0; Index < Records.n; ++Index)
			{
				if (!std::isfinite(Amounts.at(Index)))
				{
					throw FError("an amount to add is not a number");
				}
				double& Sum = Out[Detail::IdAt(Records, Index)];
				Sum += Amounts.at(Index);
				if (!std::isfinite(Sum))
				{
					throw FError("the amounts to add are too large together");
				}
			}
			return Out;
		}

		// Adds to a decimal field of records, each its own amount, in the database's own step (F6): of several who add to
		// the same records at once, every amount counts.
		void AddToMany(FEnv* Env, st_rs Records, st_name FieldName, const double* Amounts, uint32_t Count)
		{
			RequireRowsThere(Records);
			FCache* Cache = CacheOf(Records.cache);
			FModelClass* Model = RequirePointed(Cache).ModelClass;
			const FField* Field = NumberToAddTo(Model, FieldName, ST_F_FLOAT);
			if (Count != Records.n || ((Count != 0U) && (Amounts == nullptr)) || (Field == nullptr))
			{
				throw FError("add_to takes one amount for each record and a stored decimal field of their model");
			}
			if (Count == 0)
			{
				return; // to none: nothing, and nothing is asked (S15)
			}
			const std::map<st_id, double> ById = AmountsById(Records, Detail::ListOf(Amounts, Records.n));
			std::vector<st_id> Ids;
			std::vector<double> Sums;
			for (const auto& [Id, Sum] : ById)
			{
				Ids.push_back(Id);
				Sums.push_back(Sum);
			}
			FWorkMeasure::CountWritten(Ids.size(), 0);
			BeforeAdding(Env, Model, *Field, Ids);
			// access: the right and the rules to change the records were asked just above
			const std::vector<FVal> Before = RequirePointed(Env).StoreToChange().AddTo(Model->Table, Field->Column, Ids, Sums, Field->Digits);
			for (const st_id Id : Ids)
			{
				ReadAgain(RequirePointed(Cache), RequirePointed(Cache).Row(Id)); // what the database added up is read from it, rounded as it rounded
			}
			AfterAdding(Env, Model, *Field, Ids, Before);
		}

		int STRATA_CALL ApiIncrement(st_env* RawEnv, st_rs Record, st_name FieldName, int64_t By, int64_t* Before)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				const std::optional<int64_t> Was = Add(Env, Record, FieldName, By, std::nullopt);
				if (!Was) // untested (never so): only a number that has a limit may be left as it is
				{
					throw FFault("a number without a limit was not added to");
				}
				RequirePointed(Before) = *Was;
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
				RequirePointed(Added) = Was ? 1 : 0;
				RequirePointed(Before) = Was.value_or(0);
				return 1;
			}
			catch (const std::exception& Exception)
			{
				Env->Fail(Exception);
				return 0;
			}
		}

		// After a wait somebody else may have changed who may do what, or a record they may do it to.
		void ForgetWhatWasAllowed(const FEnv& Env) noexcept
		{
			if (Env.CreatedInBatch != nullptr)
			{
				Env.CreatedInBatch->ForgetAllowed();
			}
		}

		// The longest name a lock may have: enough for a model, a few ids and words, not a document.
		constexpr uint64_t LongestLockKey = 1000;

		int STRATA_CALL ApiLockKey(st_env* RawEnv, const char* Key, uint64_t KeyLength)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				if ((Key == nullptr) || (KeyLength == 0U) || KeyLength > LongestLockKey)
				{
					throw FError("lock_key takes a name of 1 to 1000 bytes");
				}
				const std::string Name(Key, KeyLength);
				if (Strata::HasPart(Name, '\0'))
				{
					throw FError("a lock's name has no zero byte");
				}
				// access: a name is no record; whoever runs code may make others who keep the same name wait
				Env->Store().LockKey(Name);
				ForgetWhatWasAllowed(*Env);
				return 1;
			}
			catch (const std::exception& Exception)
			{
				Env->Fail(Exception);
				return 0;
			}
		}

		// Start + Taken * By, or an error where it would not fit in 64 bits.
		int64_t CountedNumber(int64_t Start, int64_t Taken, int64_t By)
		{
			constexpr int64_t Most = std::numeric_limits<int64_t>::max();
			if (Taken > Most / By || (Start > 0 && Taken * By > Most - Start))
			{
				throw FError("the sequence has run past the largest number it can hold");
			}
			return Start + (Taken * By);
		}

		// What number_beside is asked for, as the interface numbers it.
		constexpr int TakeNumber = 0, TellNumber = 1, StartAgain = 2, KeepCounter = 3;

		// The number of the counter beside a field that comes next; with `bTake` it is given out. The counter is asked before
		// the start is read: whoever starts it again keeps it until the new start is saved, so the two belong together (536).
		int64_t NumberFromCounter(FEnv* InEnv, const FCache* Cache, uint32_t Row, const FField& Field, int64_t By, bool bTake)
		{
			FEnv& Env = RequirePointed(InEnv);
			const FModelClass* const Model = Cache->ModelClass;
			const std::vector<st_id> Ids{Cache->Ids.at(Row)};
			const FCounter Counter{.Table = Model->Table, .Column = Field.Column, .Id = Ids.at(0)};
			if (bTake && Env.bOnlyLooks)
			{
				throw FError("an open screen that looks again takes no number: it would be gone for good");
			}
			// A number taken is a change, though no record is: an answer that took one is not asked for again by itself (493).
			// access: number_beside asked the right and the rules to read the record
			const int64_t Taken = bTake ? Env.StoreToChange().TakeFromCounter(Counter) : Env.Store().CounterTaken(Counter);
			// access: as above
			const std::vector<std::vector<FVal>> Rows = Env.Store().Read(Model->Table, Ids, {Field.Column, std::string(RowStampColumn)});
			if (Rows.empty() || Rows.at(0).empty()) // untested: a record that is not there is refused before
			{
				return CountedNumber(0, Taken, By);
			}
			if (Cache->Stamps.at(Row) > 0 && Cache->Stamps.at(Row) != Rows.at(0).at(1).IntValue)
			{ // somebody else changed the record since it was read here: the step may be another one now, and the number one given out already
				throw FStoreRefusal("40001", "");
			}
			return CountedNumber(Rows.at(0).at(0).IsNull() ? 0 : Rows.at(0).at(0).IntValue, Taken, By);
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
				if (Record.n != 1 || (Field == nullptr) || What < TakeNumber || What > KeepCounter || By < 1 || By > 1000000000)
				{
					throw FError("number_beside takes one record, a stored whole-number field of its model, a step of 1 to 1,000,000,000, and 0, 1, 2 or 3");
				}
				const uint32_t Row = Detail::RowsOf(Record).at(0);
				const std::vector<st_id> Ids{Cache->Ids.at(Row)};
				const bool bGives = What == TakeNumber || What == TellNumber;
				const auto Right = bGives ? ST_PERM_READ : ST_PERM_WRITE;
				RequireRight(Env, Model, Right);
				RequireRows(Env, Model, Right, Ids);
				Flush(Env); // the start may just have been written
				RequirePointed(Number) = 0;
				if (bGives)
				{
					RequirePointed(Number) = NumberFromCounter(Env, Cache, Row, *Field, By, What == TakeNumber);
					return 1;
				}
				const FCounter Counter{.Table = Model->Table, .Column = Field->Column, .Id = Ids.at(0)};
				// access: the right and the rules to change the record were asked just above
				IStore& Store = Env->StoreToChange();
				if (What == StartAgain)
				{
					Store.ForgetCounter(Counter);
				}
				else
				{
					Store.LockCounter(Counter); // untested in memory, where there is nothing to keep
				}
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
				if (Domain.offset != 0U)
				{
					throw FError("take_free takes from the start of what it finds: no offset");
				}
				Flush(Env); // what is taken is found from the records as they were read
				const st_rs Taken = FoundRecords(Env, Cache, Domain, {}, true);
				std::vector<st_id> Ids;
				Ids.reserve(Taken.n);
				for (uint32_t Index = 0; Index < Taken.n; ++Index)
				{
					Ids.push_back(Detail::IdAt(Taken, Index));
				}
				RequireRows(Env, Model, ST_PERM_WRITE, Ids); // those found to read are refused whole if one may not be changed
				for (uint32_t Index = 0; Index < Taken.n; ++Index)
				{
					ReadAgain(RequirePointed(Cache), Detail::RowsOf(Taken).at(Index));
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
				FCache& Cache = RequirePointed(CacheOf(Records.cache)); // also of none: a set of no model at all is refused
				if (Records.n == 0)
				{
					return 1; // none: nothing to keep, and nothing is asked (S15)
				}
				FModelClass* Model = Cache.ModelClass;
				std::vector<std::pair<st_id, uint32_t>> Taken;
				Taken.reserve(Records.n);
				for (uint32_t Index = 0; Index < Records.n; ++Index)
				{
					Taken.emplace_back(Detail::IdAt(Records, Index), Detail::RowsOf(Records).at(Index));
				}
				std::ranges::stable_sort(Taken); // untested: only keeps two who take the same records in opposite orders from waiting for each other for good
				std::vector<st_id> Ids;
				std::ranges::transform(Taken, std::back_inserter(Ids), &std::pair<st_id, uint32_t>::first);
				// Only who may change a record may make others wait for it.
				RequireRight(Env, Model, ST_PERM_WRITE);
				RequireRows(Env, Model, ST_PERM_WRITE, Ids);
				Flush(Env);                // what waits was worked out from the records as they were read
				std::vector<st_id> Others; // those this transaction does not keep yet
				for (const auto& [Id, Row] : Taken)
				{
					if (Cache.Stamps.at(Row) == FCache::StampKept)
					{
						ReadAround(Cache, Row);
						continue;
					}
					Others.push_back(Id);
				}
				if (!Others.empty())
				{
					Env->Store().LockRows(Model->Table, Others, false); // access: asked just above
					ForgetWhatWasAllowed(*Env);
				}
				for (const st_id Id : Others)
				{
					ReadAgain(Cache, Cache.Row(Id));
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

	void FillHoldApi(st_host_api& Api) noexcept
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
