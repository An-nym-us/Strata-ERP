// The base model's create: the values a new record starts with, its parents, its row in the store, and what follows from it.
#include "access/Access.h"
#include "Strata/Base.h"
#include "basics/AppHandles.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "models/ParentPaths.h"
#include "records/EnvParts.h"
#include "records/Environment.h"
#include "records/Files.h"
#include "records/GivenValues.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <random>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		// An id for a record that only lives until a form's question is answered. It comes from far
		// above anything a table hands out (2^62 and up), and at random, so that two people working
		// on the same kind of form never wait for each other's number.
		st_id DraftId()
		{
			static thread_local std::mt19937_64 Random{std::random_device{}()};
			return FirstDraftId + NumberAs<st_id>(Random() >> 3U);
		}

		// What a field of a new record starts with: the value given; else what default_get said, for
		// a model that overrides it (`Decided`); else the context's default, the field's own
		// default method, or the default declared with the field.
		FVal StartValue(FEnv* Env, FCache* Cache, const FField& Field, const st_value* Given, const FValsObj* Decided)
		{
			FVal Value;
			FModelClass* Model = Cache->ModelClass;
			if (Given != nullptr)
			{
				Value = Checked(Model, Field, *Given);
				return Value;
			}
			if (Decided != nullptr)
			{
				for (const auto& [Key, Said] : Decided->Items)
				{
					if (Key == Field.Name)
					{
						Value = Checked(Model, Field, Said);
					}
				}
				return Value;
			}
			if (const FVal* FromContext = RequirePointed(Env).Context.IsEmpty() ? nullptr : ContextDefault(Env, Model, Field))
			{
				Value = Checked(Model, Field, FromContext->View());
				return Value;
			}
			if (Field.DefaultMethodId == 0U)
			{
				Value = Model->Defaults.at(Field.Slot);
				return Value;
			}
			// a method gives the default; it is called on the model, with no records
			st_call Ask{.env = RequirePointed(Env).Raw(), .self = st_rs{.cache = &Cache->Abi, .rows = nullptr, .n = 0, .reserved = 0}, .chain = &Model->Chains.Of(Field.DefaultMethodId), .pos = 0, .method = Field.DefaultMethodId};
			st_value Said = Detail::NoValue();
			if (Model->Chains.CallWithValues(Ask, nullptr, 0, &Said) == 0)
			{
				RequirePointed(Env).Rethrow();
			}
			Value = Checked(Model, Field, Said);
			return Value;
		}

		// One record being made. The steps run in the order Run() has them.
		struct FCreating
		{
			FCreating(FEnv* InEnv, FCache* InCache, const FValsObj* InVals)
				: Env(InEnv), Cache(InCache), Vals(InVals)
			{
			}
			FCreating(const FCreating&) = delete;
			FCreating& operator=(const FCreating&) = delete;
			FCreating(FCreating&&) = delete;
			FCreating& operator=(FCreating&&) = delete;
			~FCreating() = default;

			FEnv* Env;
			FCache* Cache;
			const FValsObj* Vals;
			FModelClass* Model = Cache->ModelClass;

			std::vector<const st_value*> Own = {};                     // what was given, by slot
			std::vector<std::pair<st_name, st_value>> Afterwards = {}; // what computed fields pass on: set once the record exists
			FPassed Passed = {};                                       // values that belong to a parent model
			const FValsObj* Decided = nullptr;                         // the defaults, where a model overrides default_get
			std::vector<FVal> Row = {};                                // the record, by slot
			std::vector<uint8_t> FromParent = {};                      // by slot: a link to a parent record that is still to be made
			std::vector<uint8_t> WorkedOut = {};                       // by slot: left to the field's compute method
			st_id Id = 0;
			uint32_t RowIndex = 0;
			FGivenValues::FGiving Giving{Env->Given, Env->Outdated};

			st_rs Run()
			{
				RequireRight(Env, Model, ST_PERM_CREATE);
				// Under record rules the new record is checked once it is stored (a rule may read
				// anything of it), and taken back if it is not the user's to make. A form being
				// filled in is not checked: nothing of it is kept.
				// speed: under rules each single create costs a savepoint, its release and a query;
				// CreateMany pays once for the whole batch. Rules that read only the new record's own
				// columns could be judged from the values, with no query at all.
				const bool bRuled = !Env->bDraft && HasRecordRules(Env, Model, ST_PERM_CREATE);
				FUndo Undo(Env, bRuled && (Env->CreatedInBatch == nullptr));
				SortValues();
				DecideWhatIsLeft();
				ChooseStartValues();
				MakeParents();
				NoteWho();
				HoldTree();
				if (Model->bAccessTable)
				{ // before the row is there: what is worked out of it from here on is this transaction's own, and not kept for others
					Env->Access.NoteWritten();
				}
				Insert();
				PlaceInTree();
				KeepValues();
				LinkLists();
				Finish(bRuled);
				Undo.KeepChanges();
				if (Model->bAccessTable)
				{
					Env->Access.NoteWritten();
				}
				return Env->Rows(Cache, {RowIndex});
			}

			void SortValues()
			{
				Own.assign(Model->Fields.size(), nullptr);
				for (const auto& NameAndValue : Vals->Items)
				{
					const int FieldPosition = Model->Find(NameAndValue.first);
					if (FieldPosition < 0)
					{
						throw FError("model '" + Model->NameText + "' has no field '" + NameToText(NameAndValue.first) + "'");
					}
					const FField& Field = Model->Fields.at(static_cast<size_t>(FieldPosition));
					if (Model->IsKeptByHost(FieldPosition))
					{
						continue; // kept by the base model itself; what a caller gives is ignored, as in Odoo
					}
					if (Field.bInherited)
					{
						Passed[Field.ParentModel].push_back(NameAndValue);
					}
					else if (Field.Computed() && !Field.bOverwritable)
					{
						if (!Field.bWriteThrough && (Field.InverseId == 0U))
						{
							throw FError(NotSettable(Model, Field));
						}
						Afterwards.push_back(NameAndValue);
					}
					else
					{
						Own.at(static_cast<size_t>(FieldPosition)) = &NameAndValue.second;
					}
				}
			}

			[[nodiscard]] const st_value* DecidedValue(const FField& Field) const noexcept
			{
				const st_value* Found = nullptr;
				if (Decided == nullptr)
				{
					return Found;
				}
				for (const auto& [Key, Said] : Decided->Items)
				{
					Found = Key == Field.Name ? &Said : Found;
				}
				return Found;
			}
			// Which values come from elsewhere: from a parent record still to be made, or from the field's compute method.
			void DecideWhatIsLeft()
			{
				// A model that overrides default_get decides the defaults itself.
				if (Model->Chains.Has(Base::DefaultGet.Numbers().Method) && Model->Chains.Of(Base::DefaultGet.Numbers().Method).len > 1)
				{
					Decided = HostSide(Base::DefaultGet(FRecordset(Env->Raw(), st_rs{.cache = &Cache->Abi, .rows = nullptr, .n = 0, .reserved = 0})).Raw());
				}
				FromParent.assign(Model->Fields.size(), 0);
				for (const auto& [Parent, Link] : Model->Delegates)
				{
					const auto Slot = static_cast<size_t>(Model->Find(Link));
					FromParent.at(Slot) = (Own.at(Slot) == nullptr) || Own.at(Slot)->type == ST_NULL ? uint8_t{1} : uint8_t{0};
				}
				WorkedOut.assign(Model->Fields.size(), 0);
				for (const uint32_t Slot : Model->ComputedSlots)
				{ // one a person may overwrite is worked out too, unless it was given a value
					const FField& Field = Model->Fields.at(Slot);
					const bool bGiven = (Own.at(Slot) != nullptr) || (Field.bOverwritable && ((DecidedValue(Field) != nullptr) || (ContextDefault(Env, Model, Field) != nullptr)));
					WorkedOut.at(Slot) = bGiven ? uint8_t{0} : uint8_t{1};
				}
			}

			// This record's own values are checked first, so a mistake in them stops the create before anything is stored.
			void ChooseStartValues()
			{
				Row.resize(Model->Fields.size());
				for (const FField& Field : Model->Fields)
				{
					if (IsMany(Field.Type) || (FromParent.at(Field.Slot) != 0U) || (WorkedOut.at(Field.Slot) != 0U))
					{
						continue;
					}
					FVal Value = StartValue(Env, Cache, Field, Own.at(Field.Slot), Decided);
					RequireValue(Env, Model, Field, Value);
					Row.at(Field.Slot) = std::move(Value);
				}
				for (const uint32_t Slot : Model->MonetarySlots)
				{
					const int Currency = Model->Find(Model->Fields.at(Slot).CurrencyName);
					RoundMoney(Env, Row.at(static_cast<size_t>(Currency)).IntValue, Row.at(Slot));
				}
			}

			void MakeParents()
			{
				for (const auto& [Parent, Link] : Model->Delegates)
				{
					const auto Slot = static_cast<size_t>(Model->Find(Link));
					const FRecordset Parents = ModelOf(Env, Parent);
					if (FromParent.at(Slot) != 0U)
					{ // create the parent record through its own chain
						Row.at(Slot).Type = ST_REF;
						Row.at(Slot).IntValue = Base::Create(Parents, MakeVals(Env, Passed[Parent])).Id();
					}
					else if (!Passed[Parent].empty())
					{
						Base::Write(Parents.Browse({Row.at(Slot).IntValue}), MakeVals(Env, Passed[Parent]));
					}
				}
			}

			// Who makes the record, and when.
			void NoteWho()
			{
				Env->Store(); // the transaction is open from here, and has its moment
				for (const int Slot : {Model->CreateDateSlot, Model->WriteDateSlot})
				{
					if (Slot >= 0)
					{
						Row.at(static_cast<size_t>(Slot)).Type = ST_DATETIME;
						Row.at(static_cast<size_t>(Slot)).IntValue = Env->Transaction.BeganAt();
					}
				}
				for (const int Slot : {Model->CreateUidSlot, Model->WriteUidSlot})
				{
					if (Slot >= 0)
					{
						Row.at(static_cast<size_t>(Slot)) = ActingUser(Env);
					}
				}
			}

			// The record's columns, and what the store may know of them to send records a batch to a statement.
			FRow Columns(IStore::FInsertHint& Hint)
			{
				FRow Stored;
				Hint.bCertain = Model->Rules.empty(); // untested (left out): then every record goes out by itself, only slower
				for (const FField& Field : Model->Fields)
				{
					if (!Field.Stored())
					{
						continue;
					}
					const FVal& Value = Row.at(Field.Slot);
					RequireLinkStays(Env, Field, Value);
					RequireNoHostSetting(Model, Field, Value);
					Stored.emplace_back(Field.Column, Value);
					if (!Model->IsKeptByHost(NumberAs<int>(Field.Slot))) // untested (always so): the row then goes out by itself, only slower
					{
						Hint.bCertain = Hint.bCertain && IsCertain(Env, Field, Value); // untested (never so): the row then goes out by itself, only slower
						if (Field.Type == ST_F_MANY2ONE && !Value.IsNull())            // untested (without "!Value.IsNull()"): a table too many to send first
						{
							Hint.Links.push_back(Field.LinkedModel->Table);
						}
					}
				}
				return Stored;
			}
			void Insert()
			{
				IStore::FInsertHint Hint;
				const FRow Stored = Columns(Hint);
				CountWritten(1, Stored);
				try
				{
					if (Env->bDraft)
					{ // taken back when the form's question is answered: the table's numbering is not touched
						Id = DraftId();
						InsertDraft(Env, Model, Id, Stored);
						return;
					}
					const auto SaveId = std::ranges::find_if(Env->SaveIds, [this](const FSaveId& One)
					{ return One.Model == Model && !One.bUsed; });
					const bool bHasSaveId = SaveId != Env->SaveIds.end();
					Hint.Id = bHasSaveId ? SaveId->Id : 0;
					Id = Env->StoreToChange().Insert(Model->Table, Stored, Hint);
					if (bHasSaveId)
					{
						SaveId->bUsed = true;
						SaveId->UsedAfter = Env->Transaction.LatestSavepoint();
					}
				}
				catch (const std::exception& Problem)
				{
					ExplainRefusal(Model, Problem);
				}
				Env->NoteTouched(Model, Detail::ListOf(&Id, 1));
				if (Env->CreatedInBatch == nullptr) // untested: noted or not, only the speed differs; in a batch it is not known yet
				{
					NoteThere(Hint.bCertain);
				}
			}
			// A record made below another holds the tree before it is stored, as a move and a deletion do before they list
			// what is below: who lists it meanwhile waits for it, and sees it (408, 451).
			void HoldTree() const
			{
				// untested (>= as >; without "Row): no model's path is its first field; a record made at the top would hold it for nothing
				if (Model->ParentPathSlot >= 0 && Row.at(static_cast<size_t>(Model->TreeParentSlot)).Type == ST_REF)
				{ // access: none, the paths are the host's to keep
					KeepTreeStill(Env->Store(), *Model);
				}
			}
			// A record of a model with _parent_store gets its place in the tree, now that it has its number.
			void PlaceInTree()
			{
				if (Model->ParentPathSlot < 0) // untested (< as <=): parent_path comes after parent_id, so it is never the first field
				{
					return;
				}
				const FVal& Parent = Row.at(static_cast<size_t>(Model->TreeParentSlot));
				// access: none, the path is the host's to keep; the record is the one this request has just made
				IStore& Store = Env->StoreToChange();
				FVal& Path = Row.at(static_cast<size_t>(Model->ParentPathSlot));
				Path = FVal::OfStr(NewParentPath(Store, *Model, Id, Parent.Type == ST_REF ? Parent.IntValue : 0));
				// speed: a second statement for each record made; the id could be taken before the row goes out, path and all
				Store.Update(Model->Table, {Id}, FRow{{Model->Fields.at(static_cast<size_t>(Model->ParentPathSlot)).Column, Path}});
			}
			// The database took the record, with every link it has (in a batch that is known at its end only).
			void NoteThere(bool bCertain)
			{
				Env->Transaction.NoteThere(Model, Id); // untested: only faster, as FTransaction::NoteThere() says
				for (const FField& Field : Model->Fields)
				{
					if (!bCertain && Field.Type == ST_F_MANY2ONE && !Field.bInherited && Field.Stored() && !Row.at(Field.Slot).IsNull() && !Model->IsKeptByHost(NumberAs<int>(Field.Slot))) // untested: only faster, as FTransaction::NoteThere() says
					{
						Env->Transaction.NoteThere(Field.LinkedModel, Row.at(Field.Slot).IntValue); // untested: as above
					}
				}
			}

			void KeepValues()
			{
				RowIndex = Cache->AddRow(Id);
				Cache->Stamps.at(RowIndex) = FCache::StampKept; // nobody else has it before the commit
				if (Model->bLinksRead && !Env->bDraft)
				{
					Env->InputsRead.NoteLinksChanged(Model->Abi.index, {Id}, true);
				}
				if (!Model->AfterChanges.empty()) // untested: noted for nobody, it only takes room
				{
					Env->Changes.NoteMade(Model->Abi.index, Id);
				}
				for (const FField& Field : Model->Fields)
				{
					if (Field.bInherited || ((WorkedOut.at(Field.Slot) != 0U) && !Field.Stored()))
					{
						continue;
					}
					if (WorkedOut.at(Field.Slot) != 0U)
					{ // when it is first needed
						Env->Outdated.Add(Model->Abi.index, Field.Slot, Id);
					}
					else if (IsMany(Field.Type))
					{
						SetList(Cache, RowIndex, Field.Slot, {}); // a new record has no links yet
					}
					else
					{
						Cache->Set(RowIndex, Field.Slot, Row.at(Field.Slot));
						if (Field.bOverwritable)
						{
							Giving.Protect(Model->Abi.index, Field.Slot, {Id});
						}
						if (Field.bFollowed)
						{
							NoteChange(Env, Model, Field, Id, FVal{}); // a new record held nothing before
						}
					}
					if (!Field.Watchers.empty())
					{
						ParentListChanged(Env, Field, Row.at(Field.Slot)); // it may now belong to one
					}
				}
			}

			// The lists the record starts with: what was given, or else what the model's own default_get says (a context holds none).
			void LinkLists()
			{
				for (const FField& Field : Model->Fields)
				{
					if (Field.bInherited || !IsMany(Field.Type) || Field.Computed())
					{
						continue;
					}
					const st_value* Links = (Own.at(Field.Slot) != nullptr) ? Own.at(Field.Slot) : DecidedValue(Field);
					if ((Links != nullptr) && Links->type != ST_NULL)
					{
						WriteMany(Env, Cache, RowIndex, Field, *Links, true);
					}
				}
			}

			void Finish(bool bRuled)
			{
				std::vector<uint32_t> Filled; // the fields that now have a value
				for (const FField& Field : Model->Fields)
				{
					if (!Field.bInherited && (WorkedOut.at(Field.Slot) == 0U)) // untested: what follows from more fields than these is only looked through for nothing
					{
						Filled.push_back(Field.Slot);
					}
				}
				MarkDependentsOutOfDate(Env, Model, Filled, {Id}, EWhen::After);
				if (!Afterwards.empty())
				{
					Base::Write(FRecordset(Env->Raw(), Env->Rows(Cache, {RowIndex})), MakeVals(Env, Afterwards));
				}
				if (!Model->Checks.empty())
				{
					RunChecks(Env, Cache, Env->Rows(Cache, {RowIndex}), nullptr);
				}
				CheckCompanies(Env, Cache, Env->Rows(Cache, {RowIndex}), nullptr);
				SettleFiles(Env, Model, nullptr, {Id});
				AskBeforeReadingAgain(Env, Cache, Env->Rows(Cache, {RowIndex}));
				if (bRuled && (Env->CreatedInBatch != nullptr))
				{ // a batch checks everything it made at its end, with one query
					Env->CreatedInBatch->Add(Model, Id, Env->Transaction.LatestSavepoint());
				}
				else if (bRuled)
				{
					RequireRows(Env, Model, ST_PERM_CREATE, {Id});
				}
			}
		};

	} // namespace

	st_rs STRATA_CALL BaseCreate(st_call* Call, st_vals* RawValues) noexcept
	{
		const FEntry Env = Enter(Call->env);
		try
		{
			FCache* Cache = CacheOf(Call->self.cache);
			if (Cache->ModelClass->bAbstract)
			{
				throw FError("model '" + Cache->ModelClass->NameText + "' is abstract and cannot hold records");
			}
			if (RawValues == nullptr)
			{
				throw FError("create needs a set of values");
			}
			return FCreating(Env, Cache, HostSide(RawValues)).Run();
		}
		catch (const std::exception& Exception)
		{
			Env->Fail(Exception);
		}
		return st_rs{};
	}

} // namespace Strata::Core
