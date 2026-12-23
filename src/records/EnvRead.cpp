// Reading: loading fields into the cache, record rules on what is read, computed values on demand.
#include "access/Access.h"

#include "records/EnvParts.h"

#include <algorithm>
#include <set>
#include <unordered_map>

namespace Strata::Core
{

	// Computed fields: works out one value, or the whole column. False with the environment's error set.
	static bool ComputeCell(FEnv* Env, FCache* Cache, uint32_t Row, uint32_t Slot);

	static bool ComputeColumn(FEnv* Env, FCache* Cache, uint32_t Slot);

	// A read of one row brings its neighbours along, but not a whole table: this many rows at most.
	constexpr size_t PrefetchRows = 50000;

	// The Seen marks of a cache hold for one state of the user's access: after a change they start again.
	static void SyncSeen(FEnv* Env, FCache* Cache)
	{
		if (Cache->SeenEpoch != Env->Access.Epoch())
		{
			std::fill(Cache->Seen.begin(), Cache->Seen.end(), uint8_t(0));
			Cache->SeenEpoch = Env->Access.Epoch();
		}
	}

	// Whether a condition looks at other records than the one it is asked of.
	static bool LooksAtOthers(const std::vector<FStoreTerm>& Terms)
	{
		return std::any_of(Terms.begin(), Terms.end(), [](const FStoreTerm& Term)
		{ return Term.Link || LooksAtOthers(Term.Parts); }); // untested (always so): whether the rules allow a record is then only asked again more often
	}

	// For a user whose reading of the model the record rules narrow: drops the rows they may not
	// read. Rows not asked about yet are settled with one query; a record that does not exist is
	// out of reach like a hidden one. Stored values that are out of date are settled first (Flush).
	static void KeepReadable(FEnv* Env, FCache* Cache, std::vector<uint32_t>& Rows)
	{
		std::vector<FStoreTerm> Terms = ReachTerms(Env, Cache->ModelClass, ST_PERM_READ);
		SyncSeen(Env, Cache);
		// untested (without "Cache->SeenChanges != Env->ChangeCount()"): they are only asked again more often
		if (Cache->SeenChanges != Env->ChangeCount() && LooksAtOthers(Terms)) // untested (without "LooksAtOthers(Terms)"): as above
		{                                                                     // a record such a rule looks at (the order of a line) may be the one that changed
			std::fill(Cache->Seen.begin(), Cache->Seen.end(), uint8_t(0));
		}
		Cache->SeenChanges = Env->ChangeCount(); // untested: as above
		FStoreTerm Among;
		Among.Column = "id";
		Among.OperatorCode = ST_IN;
		for (const uint32_t Row : Rows)
		{
			if (Cache->Ids[Row] >= FirstDraftId) // untested (>= as >): that very number is never drawn
			{                                    // what the person is typing into a form: the rules are asked when it is saved, as in Odoo
				Cache->Seen[Row] = 1;
			}
			if (Cache->Seen[Row] == 0)
			{
				Among.Ids.push_back(Cache->Ids[Row]);
				Cache->Seen[Row] = 2;
			}
		}
		if (!Among.Ids.empty())
		{
			Terms.push_back(std::move(Among));
			// speed: a query of its own before the read that follows it. The rules could go into
			// that read (SearchRead) so that a load under rules is one query, not two.
			// access: this is the check: the read rules, asked of storage for exactly these records
			for (const st_id Id : Env->Store().Search(Cache->ModelClass->Table, Terms, FStorePage{}))
			{
				Cache->Seen[Cache->Row(Id)] = 1;
			}
		}
		Rows.erase(std::remove_if(Rows.begin(), Rows.end(), [Cache](uint32_t Row)
		{ return Cache->Seen[Row] != 1; }),
		           Rows.end());
	}

	// Records a search under the rules found are known to be readable: reading them asks nothing more. Only while the
	// access is the one the search was asked under (`AskedIn`, the epoch once its conditions were made): what rights
	// another server narrowed in between leaves them to be asked again (285).
	void MarkSeen(FEnv* Env, FCache* Cache, const st_rs& Records, uint64_t AskedIn)
	{
		if (!HasRecordRules(Env, Cache->ModelClass, ST_PERM_READ))
		{
			return;
		}
		SyncSeen(Env, Cache);
		// review: 285, that no rebuild of the plan between the search's conditions and here can leave its finds marked
		if (Env->Access.Epoch() != AskedIn) // untested: a rights change another server commits between the search and this line; no test can place one there
		{
			return;
		}
		for (uint32_t Index = 0; Index < Records.n; ++Index)
		{
			Cache->Seen[Records.rows[Index]] = 1;
		}
	}

	void AskBeforeReadingAgain(FEnv* Env, FCache* Cache, const st_rs& Records)
	{
		// Only where the user may not read the model: one who may sees what they wrote, as in Odoo. Asked once, here, as
		// the write's own right was; asking it on every read would read the roles again in the middle of a write of roles
		if (Env->bAsSystem || IsOperationAllowed(Env, Cache->ModelClass, ST_PERM_READ))
		{
			return;
		}
		for (uint32_t Index = 0; Index < Records.n; ++Index)
		{
			Cache->Unasked[Records.rows[Index]] = 1;
		}
	}

	// Whether a checked user may read this one record: the model right, then the rules. False
	// with the refusal left pending.
	static bool MayRead(FEnv* Env, FCache* Cache, uint32_t Row)
	{
		try
		{
			RequireRight(Env, Cache->ModelClass, ST_PERM_READ);
			if (!HasRecordRules(Env, Cache->ModelClass, ST_PERM_READ))
			{
				return true;
			}
			Flush(Env);
			std::vector<uint32_t> Rows{Row};
			KeepReadable(Env, Cache, Rows);
			if (Rows.empty())
			{
				throw FAccessError(OutOfReach(Cache->ModelClass, ST_PERM_READ, {Cache->Ids[Row]}));
			}
			return true;
		}
		catch (const std::exception& Exception)
		{
			Env->Fail(Exception);
			return false;
		}
	}

	void RequireReadable(FEnv* Env, FCache* Cache, const st_rs& Records)
	{
		if (Env->bAsSystem || !Records.n)
		{
			return;
		}
		RequireRight(Env, Cache->ModelClass, ST_PERM_READ);
		if (!HasRecordRules(Env, Cache->ModelClass, ST_PERM_READ))
		{
			return;
		}
		Flush(Env);
		std::vector<uint32_t> Rows(Records.rows, Records.rows + Records.n);
		KeepReadable(Env, Cache, Rows);
		std::vector<st_id> Hidden;
		for (uint32_t Index = 0; Index < Records.n; ++Index)
		{
			if (Cache->Seen[Records.rows[Index]] != 1)
			{
				Hidden.push_back(Cache->Ids[Records.rows[Index]]);
			}
		}
		if (!Hidden.empty())
		{
			throw FAccessError(OutOfReach(Cache->ModelClass, ST_PERM_READ, Hidden));
		}
	}

	void RequireShown(FEnv* Env, const FModelClass* Model, const FField& Field, const char* Tail)
	{
		if (!FieldShown(Env, Model, Field))
		{
			throw FError(NoSuchField(Model, NameToText(Field.Name)) + Tail);
		}
	}

	void RequireReferable(FEnv* Env, const FField& Field, const FReferred& To)
	{
		FModelClass* Model = HasChoice(Field, To.Model) ? Env->ModelRegistry->Get(FindPermanentName(To.Model)) : nullptr;
		if (!Model || !IsOperationAllowed(Env, Model, ST_PERM_READ))
		{
			throw FError("'" + Field.Label + "' does not link to such records");
		}
		RequireRows(Env, Model, ST_PERM_READ, {To.Id});
		if (FRecordset(Env->Raw(), Browse(Env, Env->Cache(Model), &To.Id, 1)).Sudo().Exists().IsEmpty())
		{
			throw FError("'" + Field.Label + "' links to a record that does not exist");
		}
	}

	// Whether a default that came with a request is the sender's to give: a field they may fill in, and a record they may read.
	static bool MayAskFor(FEnv* Env, const FModelClass* Model, const FField& Field, const FVal& Value)
	{
		if (Env->bAsSystem || Model->bByCode || (Field.Flags & ST_FF_READONLY) || !FieldShown(Env, Model, Field)) // untested (without "Model->bByCode"): rows that only code makes are made under sudo, which is left out already
		{
			return false;
		}
		if (Field.Type == ST_F_MANY2ONE && Field.LinkedModel && (Value.Type == ST_INT || Value.Type == ST_REF) && Value.IntValue > 0)
		{
			RequireRight(Env, Field.LinkedModel, ST_PERM_READ);
			if (HasRecordRules(Env, Field.LinkedModel, ST_PERM_READ)) // untested (always so): asking after the rows of a model without rules only takes longer
			{
				RequireRows(Env, Field.LinkedModel, ST_PERM_READ, {Value.IntValue});
			}
		}
		if (FReferred To; Field.Type == ST_F_REFERENCE && FReferred::Parse(Value.StringValue, To))
		{
			RequireReferable(Env, Field, To);
		}
		return true;
	}

	const FVal* ContextDefault(FEnv* Env, const FModelClass* Model, const FField& Field)
	{
		return Env->Context.FindWhere(Field.ContextDefault, [&](const FVal& Value, bool bAsked)
		{ return !bAsked || MayAskFor(Env, Model, Field, Value); });
	}

	std::vector<st_id> ReadableOf(FEnv* Env, FModelClass* LinkedModel, const std::vector<st_id>& Ids)
	{
		FCache* Cache = Env->Cache(LinkedModel);
		Flush(Env);
		std::vector<uint32_t> Rows;
		for (const st_id Id : Ids)
		{
			if (Id > 0)
			{
				Rows.push_back(Cache->Row(Id));
			}
		}
		KeepReadable(Env, Cache, Rows);
		std::vector<st_id> Mine;
		for (const uint32_t Row : Rows)
		{
			Mine.push_back(Cache->Ids[Row]);
		}
		return Mine;
	}

	// How many of these the user may read: what a message may say there are. For the framework's own work on their behalf.
	size_t KnownTo(FEnv* Env, FModelClass* LinkedModel, const std::vector<st_id>& Ids)
	{
		const bool bWas = std::exchange(Env->bAsSystem, false);
		size_t Known = 0;
		if (IsOperationAllowed(Env, LinkedModel, ST_PERM_READ))
		{
			Known = ReadableOf(Env, LinkedModel, Ids).size();
		}
		Env->bAsSystem = bWas; // untested: the refusal this is asked for ends the delete, which puts it back as well
		return Known;
	}

	// Whether a list of links into `LinkedModel` may hold records its reader is not shown (ShownOf).
	bool RulesMayHideRecords(FEnv* Env, const FModelClass* LinkedModel)
	{
		return LinkedModel->ActiveSlot >= 0 || HasRecordRules(Env, LinkedModel, ST_PERM_READ) || !NotOnTheirWayOut(Env, LinkedModel).empty(); // untested (always so): a list nothing is hidden from comes out as it was
	}

	// The records of a list that following the link shows: those the user may read and, as in Odoo,
	// that are not archived, unless the context has `active_test` off; never one on its way out.
	std::vector<st_id> ShownOf(FEnv* Env, FModelClass* LinkedModel, std::vector<st_id> Ids)
	{
		DropOnTheirWayOut(Env, LinkedModel, Ids);
		if (HasRecordRules(Env, LinkedModel, ST_PERM_READ)) // untested (always so): of a model without rules everything is readable: asked for nothing
		{
			Ids = ReadableOf(Env, LinkedModel, Ids);
		}
		if (LinkedModel->ActiveSlot < 0 || AsksForArchived(Env))
		{
			return Ids;
		}
		// speed: one read of `active` per list and column loaded; asked once for every list of a screen it would be one
		FCache* Cache = Env->Cache(LinkedModel);
		const uint32_t Slot = static_cast<uint32_t>(LinkedModel->ActiveSlot);
		for (const st_id Id : Ids)
		{
			// untested: only faster
			Cache->Row(Id); // known first, so that one read brings them all
		}
		std::erase_if(Ids, [&](st_id Id)
		{
			st_value Active{};
			if (!CellGet(Env, Cache, Cache->Row(Id), Slot, &Active))
			{
				Env->Rethrow(); // untested: only after a failure of the database
			}
			return !Active.u.i; // nothing counts as no, as in a search
		});
		return Ids;
	}

	// Whether a field is a small value in a column of its own, cheap to read along with another.
	static bool PlainColumn(const FField& Field)
	{
		switch (Field.Type)
		{
			case ST_F_CHAR:
			case ST_F_SELECTION:
			case ST_F_REFERENCE:
			case ST_F_BOOL:
			case ST_F_INT:
			case ST_F_FLOAT:
			case ST_F_MONETARY:
			case ST_F_DATE:
			case ST_F_DATETIME:
			case ST_F_MANY2ONE:
				return Field.Stored();
			default: // a long text, a document, a list
				return false;
		}
	}

	void EmptyLinksOnTheirWayOut(FEnv* Env, const FModelClass* Model, const std::vector<uint32_t>& Slots, std::vector<std::vector<FVal>>& Rows)
	{
		for (size_t At = 0; At < Slots.size(); ++At)
		{
			const FField& Field = Model->Fields[Slots[At]];
			if (!Field.LinkedModel || NotOnTheirWayOut(Env, Field.LinkedModel).empty()) // untested (without "NotOnTheirWayOut(Env, Field.LinkedModel).empty()"): every link is looked at, and stays
			{
				continue;
			}
			std::vector<st_id> Staying;
			for (const std::vector<FVal>& Row : Rows)
			{
				if (!Row.empty()) // the record is there; one without a link links to 0, which nothing has
				{
					Staying.push_back(Row[At].IntValue);
				}
			}
			DropOnTheirWayOut(Env, Field.LinkedModel, Staying);
			const std::set<st_id> Kept(Staying.begin(), Staying.end());
			for (std::vector<FVal>& Row : Rows)
			{
				if (!Row.empty() && !Kept.contains(Row[At].IntValue))
				{
					Row[At] = FVal{};
				}
			}
		}
	}

	void SetStored(FCache* Cache, uint32_t Row, uint32_t Slot, const FVal& Stored)
	{
		FVal Value;
		std::string ErrorText;
		if (!ConvertToFieldType(Cache->ModelClass->Fields[Slot], Stored, Value, ErrorText))
		{
			Value = FVal{};
		}
		Cache->Set(Row, Slot, Value);
	}

	namespace
	{

		// One load of a field from storage, for the rows of a cache that wait for it. The steps run in the order Run() has them.
		class FLoading
		{
		public:
			FLoading(FEnv* InEnv, FCache* InCache, uint32_t InSlot)
				: Env(InEnv), Cache(InCache), Slot(InSlot), Field(InCache->ModelClass->Fields[InSlot])
			{
			}

			void Run(uint32_t Around)
			{
				const bool bRuled = !Env->bAsSystem && RulesNarrow();
				ChooseRows(Around);
				if (bRuled && !Rows.empty())
				{
					KeepAllowed();
				}
				DropGoing();
				if (Ids.empty())
				{
					return;
				}
				SendWhatWaits();
				if (IsMany(Field.Type))
				{
					ReadLists();
				}
				else if (Field.Stored())
				{
					ReadColumns();
				}
				else
				{
					for (const uint32_t Row : Rows)
					{
						Cache->States[Slot][Row] = 2;
					}
				}
			}

		private:
			// A user's read: the right to read the model first; whether the rules narrow the rows as well.
			bool RulesNarrow()
			{
				RequireRight(Env, Cache->ModelClass, ST_PERM_READ);
				if (!HasRecordRules(Env, Cache->ModelClass, ST_PERM_READ))
				{
					return false;
				}
				Flush(Env); // a rule may read a stored value that is out of date
				return true;
			}

			// The rows that have no value yet: all of them, or a page of them from the row `Around` on.
			void ChooseRows(uint32_t Around)
			{
				// A stored computed value that is out of date is not worth reading back.
				const std::set<st_id>* StaleIds = Env->Outdated.Find(Cache->ModelClass->Abi.index, Slot);
				const uint32_t RowCount = static_cast<uint32_t>(Cache->Ids.size());
				const bool bAround = Around < RowCount;
				for (uint32_t Row = bAround ? Around : 0; Row < RowCount && (!bAround || Ids.size() < PrefetchRows); ++Row)
				{
					if (Cache->States[Slot][Row] == 0 && !Cache->Gone[Row] && !(StaleIds && StaleIds->count(Cache->Ids[Row])))
					{
						Ids.push_back(Cache->Ids[Row]);
						Rows.push_back(Row);
					}
				}
			}

			// Only what the user may read is loaded: the rest stays unread, and reading it is refused (CellGet).
			void KeepAllowed()
			{
				KeepReadable(Env, Cache, Rows);
				Ids.clear();
				for (const uint32_t Row : Rows)
				{
					Ids.push_back(Cache->Ids[Row]);
				}
			}

			// What a big delete has marked is not loaded: it reads as a record that is not there any more, for everybody.
			void DropGoing()
			{
				std::vector<st_id> Staying = Ids;
				DropOnTheirWayOut(Env, Cache->ModelClass, Staying);
				if (Staying.size() == Ids.size()) // untested (never so): then each is looked up to find that it stays
				{
					return;
				}
				const std::set<st_id> Kept(Staying.begin(), Staying.end());
				std::erase_if(Rows, [&](uint32_t Row)
				{
					const bool bGoing = !Kept.contains(Cache->Ids[Row]);
					Cache->Gone[Row] |= uint8_t(bGoing);
					return bGoing;
				});
				Ids = std::move(Staying);
			}

			// Values on their way to storage go first, so what is read is what was written; and links that wait to be worked
			// out, for the list they make.
			void SendWhatWaits()
			{
				Link = Field.Type == ST_F_ONE2MANY ? &Field.LinkedModel->Fields[static_cast<size_t>(Field.LinkedModel->Find(Field.Inverse))] : nullptr;
				const bool bLinkWorkedOut = Link && Link->Computed(); // untested (without "Link->Computed()"): what waits is then written earlier than it has to be
				if (!Env->Computed.IsEmpty() || bLinkWorkedOut)       // untested (always so): with nothing waiting there is nothing to do
				{
					bLinkWorkedOut ? Flush(Env) : WriteComputed(Env);
				}
			}

			// One store call lists the related records of every waiting row.
			void ReadLists()
			{
				// access: the rows were narrowed to what the user may read above; the list itself is narrowed when it is followed (ReadLinked)
				FIdPairs Pairs = Link ? Env->Store().Children(Field.LinkedModel->Table, Link->Column, Ids)
				                      : Env->Store().RelRead(FRelSpec{Field.RelationTableName, Field.RelationColumn1, Field.RelationColumn2}, Ids);
				std::unordered_map<st_id, std::vector<st_id>> Found;
				for (const auto& [Mine, Other] : Pairs)
				{
					Found[Mine].push_back(Other);
				}
				for (size_t Index = 0; Index < Rows.size(); ++Index)
				{
					SetList(Cache, Rows[Index], Slot, Found[Ids[Index]]);
				}
			}

			// The field itself first. The plain fields that were read before, by anyone, come in the same query: code that goes
			// through records reads the same few of them each time. (Odoo reads every plain column of
			// the model at the first read.)
			void ChooseColumns()
			{
				Slots.push_back(Slot);
				Columns.push_back(Field.Column);
				if (!PlainColumn(Field)) // untested: only faster: what is read along is what would be read a moment later
				{
					return;
				}
				Cache->ModelClass->ReadBefore[Slot] = true;
				for (const FField& Other : Cache->ModelClass->Fields)
				{
					if (Other.Slot != Slot && Cache->ModelClass->ReadBefore[Other.Slot] && !Env->Outdated.Find(Cache->ModelClass->Abi.index, Other.Slot)) // untested (without "Other.Slot != Slot"): the same column twice, with the same value
					{
						Slots.push_back(Other.Slot);
						Columns.push_back(Other.Column);
					}
				}
			}

			void ReadColumns()
			{
				ChooseColumns();
				// What code under sudo asked for stays with the request, as in Odoo, and the user's code may read it again; what
				// came along with it stays only on rows the user may read themself, or it would be theirs to read unchecked (406).
				// While the user's access is being worked out it cannot be asked: nothing comes along then.
				bool bAlongForEveryRow = true;
				// untested: on the user's own reads, or of one column, what follows only asks again what was asked: slower, the same values
				if (Env->bAsSystem && !Env->Who.bSystem && Slots.size() > 1)
				{
					// speed: the access plan's own reads then take a query per field; they could come along and be forgotten after
					const FAsSystem User(Env, false);
					// A model the user may not read at all is refused at every read before its values are looked at; asked here too, so
					// that none of it stays.
					// untested: false only reads again later what would have come along
					bAlongForEveryRow = !Env->Access.IsPlanning() && IsOperationAllowed(Env, Cache->ModelClass, ST_PERM_READ) && !HasRecordRules(Env, Cache->ModelClass, ST_PERM_READ);
					SyncSeen(Env, Cache); // untested: a mark from before the rights narrowed in this request; what was cached by then is served anyway (ROADMAP review)
				}
				Columns.emplace_back(RowStampColumn); // which version of each row this is
				// access: the rows were narrowed to what the user may read above
				std::vector<std::vector<FVal>> Data = Env->Store().Read(Cache->ModelClass->Table, Ids, Columns);
				for (size_t Index = 0; Index < Rows.size(); ++Index)
				{
					if (!Data[Index].empty())
					{
						Cache->NoteStamp(Rows[Index], Data[Index].back());
						Data[Index].pop_back(); // untested: a value after the last column asked for is never looked at
					}
				}
				EmptyLinksOnTheirWayOut(Env, Cache->ModelClass, Slots, Data);
				for (size_t Index = 0; Index < Rows.size(); ++Index)
				{
					if (Data[Index].empty())
					{
						Cache->Gone[Rows[Index]] = 1;
						Cache->States[Slot][Rows[Index]] = 2;
						continue;
					}
					// untested: rows read along for fewer of them are only read again later
					const bool bAlongToo = bAlongForEveryRow || (!Env->Access.IsPlanning() && Cache->Seen[Rows[Index]] == 1);
					for (size_t At = 0; At < Slots.size(); ++At)
					{
						if (At > 0 && !bAlongToo)
						{
							break; // what came along with what code under sudo asked for, of a row the user may not read
						}
						if (At > 0 && Cache->States[Slots[At]][Rows[Index]] != 0) // untested: what was written goes out before anything is read, so both are the same value; kept for a value that cannot go out yet
						{
							// untested: as above
							continue; // known already, maybe newer than what is stored
						}
						SetStored(Cache, Rows[Index], Slots[At], Data[Index][At]);
					}
				}
			}

			FEnv* Env;
			FCache* Cache;
			uint32_t Slot;
			const FField& Field;
			const FField* Link = nullptr; // of a one2many: the field its lines link back with
			std::vector<st_id> Ids;       // of the records to load, and beside them the rows they have
			std::vector<uint32_t> Rows;
			std::vector<uint32_t> Slots; // the fields read together, and beside them their columns
			std::vector<std::string> Columns;
		};

	} // namespace

	// Loads a field for the rows that wait for it. False with the environment's error set.
	static bool Prefetch(FEnv* Env, FCache* Cache, uint32_t Slot, uint32_t Around = UINT32_MAX)
	{
		try
		{
			FLoading(Env, Cache, Slot).Run(Around);
			return true;
		}
		catch (const std::exception& Exception)
		{
			Env->Fail(Exception);
			return false;
		}
	}

	bool EnsureLoaded(FEnv* Env, FCache* Cache, uint32_t Slot)
	{
		return Cache->ModelClass->Fields[Slot].Computed() ? ComputeColumn(Env, Cache, Slot) : Prefetch(Env, Cache, Slot);
	}

	void ForgetValuesOfAnotherReader(FEnv* Env, FCache* Cache, uint32_t Slot)
	{
		const uint64_t Reader = Env->Access.Epoch() * 2 + (Env->bAsSystem ? 1 : 0);
		// untested: forgetting them every time works them out again each read: slower, the same values
		if (Cache->ReaderOf[Slot] != Reader)
		{
			for (uint8_t& State : Cache->States[Slot])
			{
				State = State == 3 ? State : uint8_t(0);
			}
			Cache->ReaderOf[Slot] = Reader; // untested: as above
		}
	}

	bool CellGet(FEnv* Env, FCache* Cache, uint32_t Row, uint32_t Slot, st_value* Out)
	{
		const FField& Field = Cache->ModelClass->Fields[Slot];
		if (Field.HeldForItsReader())
		{
			ForgetValuesOfAnotherReader(Env, Cache, Slot);
		}
		if (Field.bInherited)
		{ // follow the link to the parent record
			st_value Link{};
			if (!CellGet(Env, Cache, Row, static_cast<uint32_t>(Cache->ModelClass->Find(Field.ViaLink)), &Link))
			{
				return false;
			}
			if (Link.type == ST_NULL)
			{
				*Out = st_value{};
				return true;
			}
			FModelClass* ParentModelClass = Env->ModelRegistry->Get(Field.ParentModel);
			FCache* ParentCache = Env->Cache(ParentModelClass);
			// The part kept on the parent is the record's own: once the record itself was read, it
			// is read as Odoo reads a related field, without asking again.
			const FAsSystem Own(Env);
			return CellGet(Env, ParentCache, ParentCache->Row(Link.u.i), static_cast<uint32_t>(ParentModelClass->Find(Field.Name)), Out);
		}
		if (Cache->States[Slot][Row] == 0)
		{
			if (!Env->bAsSystem && Field.Computed() && !MayRead(Env, Cache, Row))
			{ // nothing is worked out for a record the user may not read
				return false;
			}
			if (!(Field.Computed() ? ComputeCell(Env, Cache, Row, Slot) : Prefetch(Env, Cache, Slot, Row)))
			{
				return false;
			}
		}
		if (Cache->Gone[Row])
		{
			Env->SetError("record " + Cache->ModelClass->NameText + "(" + std::to_string(Cache->Ids[Row]) + ") does not exist", ST_ERROR_MISSING);
			return false;
		}
		if (Cache->States[Slot][Row] == 0 && !Env->bAsSystem)
		{ // not loaded: the rules keep the record from this user, or it is gone, which reads the same
			Env->SetError(OutOfReach(Cache->ModelClass, ST_PERM_READ, {Cache->Ids[Row]}), ST_ERROR_ACCESS);
			return false;
		}
		if (Cache->Unasked[Row] && !Env->bAsSystem)
		{ // written or made by a user who may not read the model: what the write loaded is not theirs to see
			Env->SetError(OutOfReach(Cache->ModelClass, ST_PERM_READ, {Cache->Ids[Row]}), ST_ERROR_ACCESS);
			return false;
		}
		*Out = CellValue(Field, Cache->Cells[Slot][Row], Cache->States[Slot][Row]);
		return true;
	}

	// The records of a list, those a user's search would show them.
	static st_rs ReadListed(FEnv* Env, const FField& Field, const std::vector<st_id>& All)
	{
		try
		{
			if (RulesMayHideRecords(Env, Field.LinkedModel)) // untested (always so): of a model without rules, and without archived records, everything is shown: asked for nothing
			{
				const std::vector<st_id> Mine = ShownOf(Env, Field.LinkedModel, All);
				return Browse(Env, Env->Cache(Field.LinkedModel), Mine.data(), static_cast<uint32_t>(Mine.size()));
			}
		}
		catch (const std::exception& Exception)
		{
			Env->Fail(Exception);
			return st_rs{};
		}
		return Browse(Env, Env->Cache(Field.LinkedModel), All.data(), static_cast<uint32_t>(All.size()));
	}

	// The record a reference names; none when it is gone, or its model with the app that had it.
	static st_rs ReadReferred(FEnv* Env, FCache* Cache, uint32_t Row, uint32_t Slot)
	{
		st_value Value{};
		FReferred To;
		if (!CellGet(Env, Cache, Row, Slot, &Value) || !FReferred::Parse(FVal::From(Value).StringValue, To))
		{
			return st_rs{};
		}
		FModelClass* Model = Env->ModelRegistry->Get(FindPermanentName(To.Model));
		if (!Model)
		{
			return st_rs{};
		}
		try
		{
			const FRecordset Named(Env->Raw(), Browse(Env, Env->Cache(Model), &To.Id, 1));
			return Named.Sudo().Exists().IsEmpty() ? Named.Browse(nullptr, 0).Raw() : Named.Raw();
		}
		catch (const std::exception& Exception)
		{
			Env->Fail(Exception); // untested: only after a failure of the database
			return st_rs{};
		}
	}

	st_rs ReadLinked(FEnv* Env, FCache* Cache, uint32_t Row, uint32_t Slot)
	{
		const FField& Field = Cache->ModelClass->Fields[Slot];
		if (Field.bInherited)
		{ // the field lives on the delegated parent record
			FModelClass* ParentModelClass = Env->ModelRegistry->Get(Field.ParentModel);
			FCache* ParentCache = Env->Cache(ParentModelClass);
			st_value Link{};
			if (!CellGet(Env, Cache, Row, static_cast<uint32_t>(Cache->ModelClass->Find(Field.ViaLink)), &Link))
			{
				return st_rs{};
			}
			uint32_t ParentSlot = static_cast<uint32_t>(ParentModelClass->Find(Field.Name));
			if (Link.type != ST_NULL)
			{
				return ReadLinked(Env, ParentCache, ParentCache->Row(Link.u.i), ParentSlot);
			}
			const FField& ParentField = ParentModelClass->Fields[ParentSlot];
			return ParentField.LinkedModel ? st_rs{&Env->Cache(ParentField.LinkedModel)->Abi, nullptr, 0, 0} : st_rs{};
		}
		if (Field.Type == ST_F_REFERENCE)
		{
			return ReadReferred(Env, Cache, Row, Slot);
		}
		const std::string Where = "field '" + Cache->ModelClass->NameText + "." + NameToText(Field.Name) + "'";
		if (Field.Type != ST_F_MANY2ONE && !IsMany(Field.Type))
		{
			Env->SetError(Where + " does not refer to other records");
			return st_rs{};
		}
		if (!Field.LinkedModel)
		{
			Env->SetError(Where + " refers to model '" + NameToText(Field.Comodel) + "', which no installed app defines");
			return st_rs{};
		}
		st_value Value{};
		if (!CellGet(Env, Cache, Row, Slot, &Value))
		{
			return st_rs{};
		}
		FCache* LinkedCache = Env->Cache(Field.LinkedModel);
		if (Value.type == ST_REF)
		{
			return Browse(Env, LinkedCache, &Value.u.i, 1);
		}
		if (Value.type == ST_IDS)
		{
			return ReadListed(Env, Field, std::vector<st_id>(Value.u.ids, Value.u.ids + Value.len));
		}
		return st_rs{&LinkedCache->Abi, nullptr, 0, 0};
	}

	st_rs Browse(FEnv* Env, FCache* Cache, const st_id* Ids, uint32_t Count)
	{
		// review: an abstract model has no records and no table: a name of one kept in the database (a file's model, a timed
		// job's, a reference) leads to nothing, as one of a record that is gone does
		const uint32_t Named = Cache->ModelClass->bAbstract ? 0 : Count;
		std::vector<uint32_t> Rows;
		Rows.reserve(Named);
		for (uint32_t Index = 0; Index < Named; ++Index)
		{
			if (Ids[Index] > 0)
			{
				Rows.push_back(Cache->Row(Ids[Index]));
			}
		}
		return Env->Rows(Cache, Rows);
	}

	static bool ComputeCell(FEnv* Env, FCache* Cache, uint32_t Row, uint32_t Slot)
	{
		const FField& Field = Cache->ModelClass->Fields[Slot];
		try
		{
			if (!Field.Stored())
			{
				Recompute(Env, Cache->ModelClass, Slot, {Cache->Ids[Row]});
				return true;
			}
			if (Env->Outdated.Has(Cache->ModelClass->Abi.index, Slot, Cache->Ids[Row]))
			{ // settle every record that is waiting
				Recompute(Env, Cache->ModelClass, Slot, Env->Outdated.Take(Cache->ModelClass->Abi.index, Slot));
				return true;
			}
		}
		catch (const std::exception& Exception)
		{
			Env->Fail(Exception);
			return false;
		}
		// Up to date in storage: read with its neighbours, as many as a plain field brings along (O4).
		// untested: only how many rows come along changes, which a test sees in memory used and nowhere else
		return Prefetch(Env, Cache, Slot, Row);
	}

	static bool ComputeColumn(FEnv* Env, FCache* Cache, uint32_t Slot)
	{
		const FField& Field = Cache->ModelClass->Fields[Slot];
		try
		{
			std::vector<st_id> Ids;
			if (Field.Stored())
			{
				Ids = Env->Outdated.Take(Cache->ModelClass->Abi.index, Slot);
			}
			else
			{
				bool bRuled = false;
				if (!Env->bAsSystem)
				{ // nothing is worked out for records the user may not read
					RequireRight(Env, Cache->ModelClass, ST_PERM_READ);
					bRuled = HasRecordRules(Env, Cache->ModelClass, ST_PERM_READ);
					if (bRuled)
					{
						Flush(Env);
					}
				}
				std::vector<uint32_t> Rows;
				for (uint32_t Row = 0; Row < Cache->Ids.size(); ++Row)
				{
					if (Cache->States[Slot][Row] == 0 && !Cache->Gone[Row])
					{
						Rows.push_back(Row);
					}
				}
				if (bRuled)
				{
					KeepReadable(Env, Cache, Rows);
				}
				for (const uint32_t Row : Rows)
				{
					Ids.push_back(Cache->Ids[Row]);
				}
			}
			Recompute(Env, Cache->ModelClass, Slot, Ids);
		}
		catch (const std::exception& Exception)
		{
			Env->Fail(Exception);
			return false;
		}
		return Field.Stored() ? Prefetch(Env, Cache, Slot) : true;
	}

} // namespace Strata::Core
