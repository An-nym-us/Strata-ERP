// Stored values that are worked out from other records, while others change those records at the same time.
//
// A transaction does not see what another one has not saved, and what is worked out from one of the two states is wrong once
// both are saved. Two things keep that from happening. Who works a value out keeps its record first, and reads what it is
// worked out from after that: of two who change lines of one order the second waits, and adds up what the first has saved
// (502). And who gives a record a link cannot be found by somebody who changes the record it leads to: so what was read
// through such a link is asked for once more just before the commit, and the work is done again when it is no longer so (504).
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "records/Cache.h"
#include "records/EnvParts.h"
#include "records/Environment.h"
#include "records/InputsRead.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{
	void FInputsRead::Drop(uint32_t Model, const std::vector<uint32_t>& Slots, const std::vector<st_id>& Ids)
	{
		const auto Records = Read.find(Model);
		if (Records == Read.end())
		{
			return;
		}
		for (const st_id Id : Ids)
		{
			const auto Record = Records->second.find(Id);
			if (Record == Records->second.end())
			{
				continue;
			}
			for (const uint32_t Slot : Slots)
			{
				Record->second.erase(Slot);
			}
			if (Record->second.empty()) // untested: a record nothing is known of is then asked of the database for nothing
			{
				Records->second.erase(Record);
			}
		}
	}

	namespace
	{

		// A value that something is worked out from, where the cache holds it. `bUnseen`: it was reached through a link that
		// nobody else sees yet.
		struct FInput
		{
			FCache* Cache = nullptr;
			uint32_t Row = 0, Slot = 0;
			bool bUnseen = false;
		};

		bool IsHeld(const FCache* Cache, uint32_t Row, uint32_t Slot)
		{
			const uint8_t State = StateItself(Cache->States.at(Slot).at(Row));
			return State == 1 || State == 2; // read, or found empty; not one that is being worked out
		}

		// Whether what others change meanwhile matters: not for a form, which saves nothing.
		// review: nor while whole tables get a new field at an upgrade (NewFields.cpp): whoever still works with the apps as they were
		// before would not work the new field out again
		bool ComesFromOthers(const FEnv& Env, const FField& Field) noexcept
		{
			return Field.bReadsOthers && Field.Stored() && !Env.bDraft && Env.Filling == nullptr;
		}

		void GatherInputs(const FEnv& Env, uint32_t Row, const FField& Field, bool bUnseen, std::vector<FInput>& Out);

		// The rows of `Linked` that the cache holds of the records a link leads to.
		std::vector<uint32_t> RowsBehind(const FCache& Cache, uint32_t Row, const FField& Link, const FCache* Linked)
		{
			std::vector<uint32_t> Rows;
			const auto Add = [&](st_id Id)
			{
				if (const auto Found = Linked->RowOf.find(Id); Found != Linked->RowOf.end())
				{
					Rows.push_back(Found->second);
				}
			};
			if (IsMany(Link.Type))
			{
				for (const st_id Id : Detail::IdsIn(CellValue(Link, Cache.Cells.at(Link.Slot).at(Row), Cache.States.at(Link.Slot).at(Row))))
				{
					Add(Id);
				}
			}
			else
			{
				Add(Cache.Get(Row, Link.Slot).IntValue);
			}
			return Rows;
		}

		// The values along one path from a record, as far as they were read: what was not is not what anything was worked out from.
		void GatherAlong(const FEnv& Env, uint32_t FirstRow, const FField::FTargets& Path, bool bFirstUnseen, std::vector<FInput>& Out)
		{
			std::vector<std::pair<uint32_t, bool>> At{{FirstRow, bFirstUnseen}};
			for (size_t Step = 0; Step < Path.size() && !At.empty(); ++Step)
			{
				const auto& [Model, Slot] = Path.at(Step);
				FCache* const Cache = Env.Caches.Find(Model);
				if (Cache == nullptr)
				{
					return; // untested: nothing of the model was read, so no value of it is held either
				}
				const FCache* const Linked = Step + 1 < Path.size() ? Env.Caches.Find(Path.at(Step + 1).first) : nullptr;
				const FField& Field = Model->Fields.at(Slot);
				std::vector<std::pair<uint32_t, bool>> Next;
				for (const auto& [Row, bUnseen] : At)
				{
					if (!IsHeld(Cache, Row, Slot))
					{
						continue;
					}
					Out.push_back({.Cache = Cache, .Row = Row, .Slot = Slot, .bUnseen = bUnseen});
					if (Field.Computed() && !Field.Stored())
					{
						GatherInputs(Env, Row, Field, bUnseen, Out);
					}
					if (Linked != nullptr)
					{
						const bool bNextUnseen = bUnseen || Env.InputsRead.HasNewLinks(Model->Abi.index, Cache->Ids.at(Row));
						for (const uint32_t Behind : RowsBehind(*Cache, Row, Field, Linked))
						{
							Next.emplace_back(Behind, bNextUnseen);
						}
					}
				}
				std::ranges::stable_sort(Next);                            // untested: a record many lines lead to is then gone through once, not once for each
				Next.erase(std::ranges::unique(Next).begin(), Next.end()); // untested: as above
				At = std::move(Next);
			}
		}

		// Every value read to work out this field of a record, `Row` in the cache of the field's model; those that a value
		// which is not stored comes from, too.
		void GatherInputs(const FEnv& Env, uint32_t Row, const FField& Field, bool bUnseen, std::vector<FInput>& Out)
		{
			for (const FField::FTargets& Path : Field.Inputs)
			{
				GatherAlong(Env, Row, Path, bUnseen, Out);
			}
		}

		// Keeps these records to the transaction, unless somebody changed one since it was read here.
		void KeepRecords(FEnv& Env, FModelClass* Model, const std::vector<st_id>& Ids)
		{
			Env.RequireUnchanged(Model, Ids);
			FCache* const Cache = Env.Cache(Model);
			std::vector<st_id> Unread;
			std::ranges::copy_if(Ids, std::back_inserter(Unread), [&](st_id Id)
			{ return Cache->Stamps.at(Cache->Row(Id)) == 0; });
			if (!Unread.empty()) // untested (always so): nothing is asked of the database for no records
			{
				Env.Store().LockRows(Model->Table, Unread, false); // access: none, the framework works out values of records whoever changed them may not see
				NoteKept(Env, Model, Unread);
			}
		}

	} // namespace

	void NoteKept(const FEnv& Env, const FModelClass* Model, const std::vector<st_id>& Ids)
	{
		FCache* const Cache = Env.Caches.Find(Model);
		for (size_t Index = 0; Cache != nullptr && Index < Ids.size(); ++Index)
		{
			const auto Row = Cache->RowOf.find(Ids.at(Index));
			if (Row != Cache->RowOf.end() && Cache->Stamps.at(Row->second) == 0)
			{
				Cache->Stamps.at(Row->second) = FCache::StampKept;
			}
		}
	}

	// review: the order the rows are taken in. A record is now kept before its value is worked out, no longer when that is stored, and
	// two that keep two records each the other way round wait for each other; PostgreSQL ends one after a second, and its work is done again
	void KeepWithInputs(FEnv* InEnv, FModelClass* Model, const FField& Field, const std::vector<st_id>& Ids)
	{
		FEnv& Env = RequirePointed(InEnv);
		if (!ComesFromOthers(Env, Field))
		{
			return;
		}
		const std::vector<st_id> Unkept = Env.InputsRead.TakeUnkept(Model->Abi.index, Field.Slot, Ids);
		if (Unkept.empty())
		{
			return;
		}
		WriteComputed(&Env); // what is read again below has to be there
		KeepRecords(Env, Model, Unkept);
		FCache& Cache = RequirePointed(Env.Cache(Model));
		std::vector<FInput> Inputs;
		for (const st_id Id : Unkept)
		{
			GatherInputs(Env, Cache.Row(Id), Field, false, Inputs);
		}
		for (const FInput& Input : Inputs)
		{
			const FField& Read = Input.Cache->ModelClass->Fields.at(Input.Slot);
			const bool bWorkedOut = Read.Computed() && !Read.Stored();
			if (bWorkedOut && Read.InverseId != 0)
			{ // it may be what a person gave, on its way to where its method carries it
				continue;
			}
			// A record that is kept is as it was read; but not what is worked out from others, nor who is in its lists.
			if (bWorkedOut || IsMany(Read.Type) || Input.Cache->Stamps.at(Input.Row) != FCache::StampKept)
			{
				Input.Cache->ForgetCell(Input.Row, Input.Slot);
			}
		}
	}

	// review: what leads on from a record of somebody else's through a list is noted as far as its records' values go, not that
	// another record came into the list meanwhile
	void NoteInputs(FEnv* InEnv, FModelClass* Model, const FField& Field, const std::vector<st_id>& Ids)
	{
		FEnv& Env = RequirePointed(InEnv);
		if (!ComesFromOthers(Env, Field))
		{
			return;
		}
		FCache& Cache = RequirePointed(Env.Cache(Model));
		std::vector<FInput> Inputs;
		for (const st_id Id : Ids)
		{
			GatherInputs(Env, Cache.Row(Id), Field, false, Inputs);
		}
		for (const FInput& Input : Inputs)
		{
			const FCache& From = *Input.Cache;
			const FField& Read = From.ModelClass->Fields.at(Input.Slot);
			// One that is kept to this transaction, or was made here, changes for nobody else before the commit.
			if (Input.bUnseen && Read.Stored() && !IsMany(Read.Type) && From.Stamps.at(Input.Row) > 0)
			{
				Env.InputsRead.Note(From.ModelClass->Abi.index, Input.Slot, From.Ids.at(Input.Row), From.Get(Input.Row, Input.Slot));
			}
		}
	}

	void CarryNewLinks(const FEnv& From, FEnv& To)
	{
		for (const auto& [ModelIndex, Records] : From.InputsRead.Linked())
		{
			const FModelClass* const There = To.ModelRegistry->Get(RequirePointed(From.ModelRegistry->ModelAt(ModelIndex)).Name);
			for (const auto& [Id, bMade] : Records)
			{
				if (There != nullptr)
				{
					To.InputsRead.NoteLinksChanged(There->Abi.index, {Id}, bMade); // untested: only somebody who changes the linked record in the very moment an app goes would show it missing
				}
			}
		}
	}

	void RequireInputsUnchanged(FEnv* Env)
	{
		const FAsSystem Framework(Env);
		for (const auto& [ModelIndex, Records] : Env->InputsRead.Noted())
		{
			FModelClass* const Model = Env->ModelRegistry->ModelAt(ModelIndex);
			std::vector<st_id> Ids;
			std::set<uint32_t> Fields;
			for (const auto& [Id, Values] : Records)
			{
				Ids.push_back(Id);
				std::ranges::transform(Values, std::inserter(Fields, Fields.end()), &std::pair<const uint32_t, FVal>::first);
			}
			if (Fields.empty())
			{
				continue;
			}
			const std::vector<uint32_t> Slots(Fields.begin(), Fields.end());
			std::vector<std::string> Columns;
			std::ranges::transform(Slots, std::back_inserter(Columns), [&](uint32_t Slot)
			{ return Model->Fields.at(Slot).Column; });
			// Whoever changes one of them now waits for the commit, and then finds what was worked out from it.
			// access: none, what is read is compared with what was read before and shown to nobody
			Env->Store().LockRows(Model->Table, Ids, true);
			std::vector<std::vector<FVal>> Rows = Env->Store().Read(Model->Table, Ids, Columns); // access: as above
			EmptyLinksOnTheirWayOut(Env, Model, Slots, Rows);
			FCache* const Cache = Env->Cache(Model);
			for (size_t Index = 0; Index < Ids.size(); ++Index)
			{
				const uint32_t Row = Cache->Row(Ids.at(Index));
				for (const auto& [Slot, Value] : Records.at(Ids.at(Index)))
				{
					if (Rows.at(Index).empty())
					{
						break; // it is gone: the database let nobody take out a record that is still linked from here
					}
					const auto Place = std::ranges::lower_bound(Slots, Slot) - Slots.begin();
					SetStored(Cache, Row, Slot, Rows.at(Index).at(NumberAs<size_t>(Place))); // as a read would put it there, so that like is compared with like
					if (Compare(Cache->Get(Row, Slot), Value) != 0)
					{
						throw FStoreRefusal("40001", "");
					}
				}
			}
		}
	}

} // namespace Strata::Core
