// Reading: loading fields into the cache, record rules on what is read, computed values on demand.
#include "access/Access.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "records/Cache.h"
#include "records/Environment.h"
#include "storage/Store.h"

#include "records/EnvParts.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iterator>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{
		// Computed fields: works out one value, or the whole column. False with the environment's error set.
		bool ComputeCell(FEnv* Env, FCache* Cache, uint32_t Row, uint32_t Slot);

		bool ComputeColumn(FEnv* Env, FCache* Cache, uint32_t Slot);
	} // namespace

	// A read of one row brings its neighbours along, but not a whole table: this many rows at most.
	constexpr size_t PrefetchRows = 50000;
	// A value nobody keeps is worked out for so many records at once, as in Odoo.
	constexpr size_t ComputedTogether = 1000;
	// So many linked records come along with the first one that is followed.
	constexpr size_t LinkedAtOnce = 10000;
	// And this much text of theirs: a record with a longer one is read when its turn comes.
	constexpr uint64_t PrefetchText = uint64_t{16} << 20U;

	bool LooksAtOthers(const std::vector<FStoreTerm>& Terms)
	{
		return std::ranges::any_of(Terms, [](const FStoreTerm& Term)
		{ return Term.Link || LooksAtOthers(Term.Parts); }); // untested (always so): whether the rules allow a record is then only asked again more often
	}

	namespace
	{
		// The Seen marks of a cache hold for one state of the user's access: after a change they start again.
		void SyncSeen(const FEnv* Env, FCache* Cache)
		{
			if (Cache->SeenEpoch != Env->Access.Epoch())
			{
				std::ranges::fill(Cache->Seen, uint8_t{0});
				Cache->bSeenAsked = false;
				Cache->SeenEpoch = Env->Access.Epoch();
			}
		}

		// The rows after these that were not asked about yet: whoever asks a second time, with nothing changed in between, goes
		// through the lists of many records one by one. Only what storage finds of them is remembered; of the rest nothing is said.
		std::vector<st_id> UnaskedAfter(const FCache& Cache, const std::vector<uint32_t>& Rows)
		{
			std::vector<st_id> Beside;
			const uint32_t Last = Rows.empty() ? 0 : *std::ranges::max_element(Rows);
			for (uint32_t Row = Last + 1; Row < Cache.Ids.size() && Beside.size() < ComputedTogether; ++Row)
			{
				if (Cache.Seen.at(Row) == 0 && Cache.Gone.at(Row) == 0U && Cache.Ids.at(Row) < FirstDraftId)
				{
					Beside.push_back(Cache.Ids.at(Row));
				}
			}
			return Beside;
		}

		// For a user whose reading of the model the record rules narrow: drops the rows they may not
		// read. Rows not asked about yet are settled with one query; a record that does not exist is
		// out of reach like a hidden one. Stored values that are out of date are settled first (Flush).
		void KeepReadable(FEnv* InEnv, FCache* InCache, std::vector<uint32_t>& Rows)
		{
			FEnv& Env = RequirePointed(InEnv);
			FCache& Cache = RequirePointed(InCache);
			std::vector<FStoreTerm> Terms = ReachTerms(&Env, Cache.ModelClass, ST_PERM_READ);
			SyncSeen(&Env, &Cache);
			// untested (without "Cache.SeenChanges != Env.ChangeCount()"): they are only asked again more often
			if (Cache.SeenChanges != Env.ChangeCount() && LooksAtOthers(Terms)) // untested (without "LooksAtOthers(Terms)"): as above
			{                                                                   // a record such a rule looks at (the order of a line) may be the one that changed
				std::ranges::fill(Cache.Seen, uint8_t{0});
				Cache.bSeenAsked = false;
			}
			Cache.SeenChanges = Env.ChangeCount(); // untested: as above
			FStoreTerm Among;
			Among.Column = "id";
			Among.OperatorCode = ST_IN;
			for (const uint32_t Row : Rows)
			{
				if (Cache.Ids.at(Row) >= FirstDraftId) // untested (>= as >): that very number is never drawn
				{                                      // what the person is typing into a form: the rules are asked when it is saved, as in Odoo
					Cache.Seen.at(Row) = 1;
				}
				if (Cache.Seen.at(Row) == 0)
				{
					Among.Ids.push_back(Cache.Ids.at(Row));
					Cache.Seen.at(Row) = 2;
				}
			}
			if (!Among.Ids.empty())
			{
				if (std::exchange(Cache.bSeenAsked, true)) // untested (always so, never so): only the number of questions to storage differs
				{
					std::ranges::copy(UnaskedAfter(Cache, Rows), std::back_inserter(Among.Ids));
				}
				Terms.push_back(std::move(Among));
				// speed: a query of its own before the read that follows it. The rules could go into
				// that read (SearchRead) so that a load under rules is one query, not two.
				// access: this is the check: the read rules, asked of storage for exactly these records
				for (const st_id Id : Env.Store().Search(Cache.ModelClass->Table, Terms, FStorePage{}))
				{
					Cache.Seen.at(Cache.Row(Id)) = 1;
				}
			}
			std::erase_if(Rows, [&Cache](uint32_t Row)
			{ return Cache.Seen.at(Row) != 1; });
		}
	} // namespace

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
		// A plan built anew between the search's conditions and here leaves none of its finds marked (285).
		if (Env->Access.Epoch() != AskedIn) // untested: a rights change another server commits between the search and this line; no test can place one there
		{
			return;
		}
		for (uint32_t Index = 0; Index < Records.n; ++Index)
		{
			Cache->Seen.at(Detail::RowsOf(Records).at(Index)) = 1;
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
			const uint32_t Row = Detail::RowsOf(Records).at(Index);
			RequirePointed(Cache).Unasked.at(Row) = 1;
			RequirePointed(Cache).AskForEachValue(Row);
		}
	}

	namespace
	{
		// Whether a checked user may read this one record: the model right, then the rules. False
		// with the refusal left pending.
		bool MayRead(FEnv* Env, FCache* Cache, uint32_t Row)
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
					throw FAccessError(OutOfReach(Cache->ModelClass, ST_PERM_READ, {Cache->Ids.at(Row)}));
				}
				return true;
			}
			catch (const std::exception& Exception)
			{
				RequirePointed(Env).Fail(Exception);
				return false;
			}
		}
	} // namespace

	void RequireReadable(FEnv* Env, FCache* Cache, const st_rs& Records)
	{
		if (Env->bAsSystem || (Records.n == 0U))
		{
			return;
		}
		RequireRight(Env, Cache->ModelClass, ST_PERM_READ);
		if (!HasRecordRules(Env, Cache->ModelClass, ST_PERM_READ))
		{
			return;
		}
		Flush(Env);
		std::vector<uint32_t> Rows(Records.n);
		std::ranges::copy(Detail::RowsOf(Records), Rows.begin());
		KeepReadable(Env, Cache, Rows);
		std::vector<st_id> Hidden;
		for (uint32_t Index = 0; Index < Records.n; ++Index)
		{
			if (Cache->Seen.at(Detail::RowsOf(Records).at(Index)) != 1)
			{
				Hidden.push_back(Detail::IdAt(Records, Index));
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
		FModelClass* Model = HasChoice(Field, To.Model) ? RequirePointed(Env).ModelRegistry->Get(FindPermanentName(To.Model)) : nullptr;
		if ((Model == nullptr) || !IsOperationAllowed(Env, Model, ST_PERM_READ))
		{
			throw FError("'" + Field.Label + "' does not link to such records");
		}
		RequireRows(Env, Model, ST_PERM_READ, {To.Id});
		if (FRecordset(RequirePointed(Env).Raw(), Browse(Env, RequirePointed(Env).Cache(Model), &To.Id, 1)).Sudo().Exists().IsEmpty())
		{
			throw FError("'" + Field.Label + "' links to a record that does not exist");
		}
	}

	namespace
	{
		// Whether a default that came with a request is the sender's to give: a field they may fill in, and a record they may read.
		bool MayAskFor(FEnv* Env, const FModelClass* Model, const FField& Field, const FVal& Value)
		{
			if (Env->bAsSystem || Model->bByCode || HasFlag(Field.Flags, ST_FF_READONLY) || !FieldShown(Env, Model, Field)) // untested (without "Model->bByCode"): rows that only code makes are made under sudo, which is left out already
			{
				return false;
			}
			if (Field.Type == ST_F_MANY2ONE && (Field.LinkedModel != nullptr))
			{ // asked of the record the field's own reading makes of the value (530): what is no record's number is refused there
				FVal Link;
				std::string Problem;
				if (!ConvertToFieldType(Field, Value, Link, Problem))
				{
					throw FError("'" + Field.Label + "': " + Problem);
				}
				if (!Link.IsNull())
				{
					RequireRight(Env, Field.LinkedModel, ST_PERM_READ);
					if (HasRecordRules(Env, Field.LinkedModel, ST_PERM_READ)) // untested (always so): asking after the rows of a model without rules only takes longer
					{
						RequireRows(Env, Field.LinkedModel, ST_PERM_READ, {Link.IntValue});
					}
				}
			}
			if (FReferred To; Field.Type == ST_F_REFERENCE && FReferred::Parse(Value.StringValue, To))
			{
				RequireReferable(Env, Field, To);
			}
			return true;
		}
	} // namespace

	const FVal* ContextDefault(FEnv* Env, const FModelClass* Model, const FField& Field)
	{
		return Env->Context.FindWhere(Field.ContextDefault, [&](const FVal& Value, bool bAsked)
		{ return !bAsked || MayAskFor(Env, Model, Field, Value); });
	}

	std::vector<st_id> ReadableOf(FEnv* Env, FModelClass* LinkedModel, const std::vector<st_id>& Ids)
	{
		FCache* Cache = RequirePointed(Env).Cache(LinkedModel);
		Flush(Env);
		std::vector<uint32_t> Rows;
		for (const st_id Id : Ids)
		{
			if (Id > 0)
			{
				Rows.push_back(RequirePointed(Cache).Row(Id));
			}
		}
		KeepReadable(Env, Cache, Rows);
		std::vector<st_id> Mine;
		Mine.reserve(Rows.size());
		for (const uint32_t Row : Rows)
		{
			Mine.push_back(RequirePointed(Cache).Ids.at(Row));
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
		FCache* Cache = RequirePointed(Env).Cache(LinkedModel);
		const auto Slot = NumberAs<uint32_t>(LinkedModel->ActiveSlot);
		for (const st_id Id : Ids)
		{
			// untested: only faster
			RequirePointed(Cache).Row(Id); // known first, so that one read brings them all
		}
		std::erase_if(Ids, [&](st_id Id)
		{
			st_value Active = Detail::NoValue();
			if (!CellGet(Env, Cache, RequirePointed(Cache).Row(Id), Slot, &Active))
			{
				RequirePointed(Env).Rethrow(); // untested: only after a failure of the database
			}
			return !Detail::WholeIn(Active); // nothing counts as no, as in a search
		});
		return Ids;
	}

	namespace
	{
		// Whether a field is a small value in a column of its own, cheap to read along with another.
		bool PlainColumn(const FField& Field) noexcept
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
	} // namespace

	void EmptyLinksOnTheirWayOut(FEnv* Env, const FModelClass* Model, const std::vector<uint32_t>& Slots, std::vector<std::vector<FVal>>& Rows)
	{
		for (size_t At = 0; At < Slots.size(); ++At)
		{
			const FField& Field = Model->Fields.at(Slots.at(At));
			if ((Field.LinkedModel == nullptr) || NotOnTheirWayOut(Env, Field.LinkedModel).empty()) // untested (without "NotOnTheirWayOut(Env, Field.LinkedModel).empty()"): every link is looked at, and stays
			{
				continue;
			}
			std::vector<st_id> Staying;
			for (const std::vector<FVal>& Row : Rows)
			{
				if (!Row.empty()) // the record is there; one without a link links to 0, which nothing has
				{
					Staying.push_back(Row.at(At).IntValue);
				}
			}
			DropOnTheirWayOut(Env, Field.LinkedModel, Staying);
			const std::set<st_id> Kept(Staying.begin(), Staying.end());
			for (std::vector<FVal>& Row : Rows)
			{
				if (!Row.empty() && !Kept.contains(Row.at(At).IntValue))
				{
					Row.at(At) = FVal{};
				}
			}
		}
	}

	void SetStored(FCache* Cache, uint32_t Row, uint32_t Slot, const FVal& Stored)
	{
		FVal Value;
		std::string ErrorText;
		if (!ConvertToFieldType(RequirePointed(Cache).ModelClass->Fields.at(Slot), Stored, Value, ErrorText))
		{
			Value = FVal{};
		}
		RequirePointed(Cache).Set(Row, Slot, Value);
	}

	namespace
	{

		// One load of a field from storage, for the rows of a cache that wait for it. The steps run in the order Run() has them.
		class FLoading
		{
		public:
			FLoading(FEnv* InEnv, FCache* InCache, uint32_t InSlot)
				: Env(InEnv), Cache(InCache), Slot(InSlot), Field(InCache->ModelClass->Fields.at(InSlot))
			{
			}
			FLoading(const FLoading&) = delete;
			FLoading& operator=(const FLoading&) = delete;
			FLoading(FLoading&&) = delete;
			FLoading& operator=(FLoading&&) = delete;
			~FLoading() = default;

			void Run(uint32_t Around)
			{
				bWhole = Around == UINT32_MAX;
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
						Cache->States.at(Slot).at(Row) = Cache->StateOfNew(Row, Slot, 2);
					}
				}
			}

		private:
			// The record is not there, or on its way out. Found so by code under sudo, of a row the user was not known to read,
			// it is not told to that user as gone (CellGet).
			void MarkGone(uint32_t Row)
			{
				Cache->Gone.at(Row) = Cache->KeepsFromUser(Row) ? FCache::GoneUnasked : uint8_t{1};
			}

			// A user's read: the right to read the model first; whether the rules narrow the rows as well.
			bool RulesNarrow()
			{
				RequireRight(Env, Cache->ModelClass, ST_PERM_READ);
				if (!HasRecordRules(Env, Cache->ModelClass, ST_PERM_READ))
				{
					// untested: without it, what code under sudo reads of this model later is kept until the user's next read asks: slower, the same values
					Cache->OpenEpoch = Env->Access.Epoch();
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
				const auto RowCount = NumberAs<uint32_t>(Cache->Ids.size());
				const bool bAround = Around < RowCount;
				for (uint32_t Row = bAround ? Around : 0; Row < RowCount && (!bAround || Ids.size() < PrefetchRows); ++Row)
				{
					if (Cache->States.at(Slot).at(Row) == 0 && (Cache->Gone.at(Row) == 0U) && ((StaleIds == nullptr) || (!StaleIds->contains(Cache->Ids.at(Row)))))
					{
						Ids.push_back(Cache->Ids.at(Row));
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
					Ids.push_back(Cache->Ids.at(Row));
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
					const bool bGoing = !Kept.contains(Cache->Ids.at(Row));
					if (bGoing)
					{
						MarkGone(Row);
					}
					return bGoing;
				});
				Ids = std::move(Staying);
			}

			// Values on their way to storage go first, so what is read is what was written; and links that wait to be worked
			// out, for the list they make.
			void SendWhatWaits()
			{
				Link = Field.Type == ST_F_ONE2MANY ? &InverseOf(Field) : nullptr;  // a list without one is refused here, not read at no place (481)
				const bool bLinkWorkedOut = (Link != nullptr) && Link->Computed(); // untested (without "Link->Computed()"): what waits is then written earlier than it has to be
				if (!Env->Computed.IsEmpty() || bLinkWorkedOut)                    // untested (always so): with nothing waiting there is nothing to do
				{
					bLinkWorkedOut ? Flush(Env) : WriteComputed(Env);
				}
			}

			// One store call lists the related records of every waiting row.
			void ReadLists()
			{
				// access: the rows were narrowed to what the user may read above; the list itself is narrowed when it is followed (ReadLinked)
				FIdPairs const Pairs = (Link != nullptr) ? Env->Store().Children(Field.LinkedModel->Table, Link->Column, Ids)
				                                         : Env->Store().RelRead(FRelSpec{.Table = Field.RelationTableName, .HolderColumn = Field.RelationColumn1, .LinkedColumn = Field.RelationColumn2}, Ids);
				std::unordered_map<st_id, std::vector<st_id>> Found;
				for (const auto& [Mine, Other] : Pairs)
				{
					Found[Mine].push_back(Other);
				}
				for (size_t Index = 0; Index < Rows.size(); ++Index)
				{
					SetList(Cache, Rows.at(Index), Slot, Found[Ids.at(Index)]);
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
				std::vector<std::atomic<bool>>& ReadBefore = *Cache->ModelClass->ReadBefore;
				ReadBefore.at(Slot) = true;
				for (const FField& Other : Cache->ModelClass->Fields)
				{
					if (Other.Slot != Slot && ReadBefore.at(Other.Slot) && (Env->Outdated.Find(Cache->ModelClass->Abi.index, Other.Slot) == nullptr)) // untested (without "Other.Slot != Slot"): the same column twice, with the same value
					{
						Slots.push_back(Other.Slot);
						Columns.push_back(Other.Column);
					}
				}
			}

			// The waiting rows with all but those whose texts are long, which stay as they are until their turn comes: however much
			// text a thousand records hold, no more than PrefetchText of it is brought at a time (376). The first row is the one
			// that is wanted: when it is one of the long, it is read after all, with as many of the others as fit.
			std::vector<std::vector<FVal>> ReadWithoutLongTexts()
			{
				IStore::FLongTexts Long;
				for (size_t At = 0; At < Slots.size(); ++At)
				{
					if (MayBeLong(Cache->ModelClass->Fields.at(Slots.at(At))))
					{
						Long.Columns.emplace_back(Columns.at(At), Cache->ModelClass->Fields.at(Slots.at(At)).Type);
					}
				}
				Long.Longest = PrefetchText / Ids.size();
				std::vector<std::vector<FVal>> Data = Env->Store().Read(Cache->ModelClass->Table, Ids, Columns, Long.Columns.empty() ? nullptr : &Long); // access: as ReadColumns says
				if (Long.Left.empty())
				{
					return Data;
				}
				std::vector<size_t> Places; // of the long ones that are read now
				uint64_t Bytes = 0;
				for (const auto& [Place, Size] : Long.Left)
				{
					const bool bFits = Places.empty() ? Place == 0 : Bytes + Size <= PrefetchText;
					if (!bFits) // untested (<= as <): to the byte
					{
						break;
					}
					Places.push_back(Place);
					Bytes += Size;
				}
				std::vector<st_id> Now;
				std::ranges::transform(Places, std::back_inserter(Now), [&](size_t Place)
				{ return Ids.at(Place); });
				std::vector<std::vector<FVal>> Read = Env->Store().Read(Cache->ModelClass->Table, Now, Columns); // access: as above
				for (size_t At = 0; At < Places.size(); ++At)
				{
					Data.at(Places.at(At)) = std::move(Read.at(At));
				}
				std::set<size_t> Later;
				for (size_t At = Places.size(); At < Long.Left.size(); ++At)
				{
					Later.insert(Long.Left.at(At).first);
				}
				KeepPlaces(Later, Data);
				return Data;
			}

			// Leaves out what is to be read later.
			void KeepPlaces(const std::set<size_t>& Later, std::vector<std::vector<FVal>>& Data)
			{
				size_t Kept = 0;
				for (size_t At = 0; At < Ids.size(); ++At)
				{
					if (!Later.contains(At))
					{
						Ids.at(Kept) = Ids.at(At);
						Rows.at(Kept) = Rows.at(At);
						std::swap(Data.at(Kept), Data.at(At));
						++Kept;
					}
				}
				Ids.resize(Kept);
				Rows.resize(Kept);
				Data.resize(Kept);
			}

			void ReadColumns()
			{
				ChooseColumns();
				Columns.emplace_back(RowStampColumn); // which version of each row this is
				// access: the rows were narrowed to what the user may read above. Code under sudo reads every row it names, and what it
				// reads of rows the user is not known to be allowed to read is kept from them where it is put (FCache::Set; 406, 519).
				std::vector<std::vector<FVal>> Data = bWhole || Ids.size() == 1 ? Env->Store().Read(Cache->ModelClass->Table, Ids, Columns) : ReadWithoutLongTexts();
				LayKeptOver(Env, Cache->ModelClass, Ids, Columns, Data);
				for (size_t Index = 0; Index < Rows.size(); ++Index)
				{
					if (!Data.at(Index).empty())
					{
						Cache->NoteStamp(Rows.at(Index), Data.at(Index).back(), Env->Transaction.LatestSavepoint());
						Data.at(Index).pop_back(); // untested: a value after the last column asked for is never looked at
					}
				}
				EmptyLinksOnTheirWayOut(Env, Cache->ModelClass, Slots, Data);
				for (size_t Index = 0; Index < Rows.size(); ++Index)
				{
					if (Data.at(Index).empty())
					{
						MarkGone(Rows.at(Index));
						Cache->States.at(Slot).at(Rows.at(Index)) = Cache->StateOfNew(Rows.at(Index), Slot, 2);
						continue;
					}
					for (size_t At = 0; At < Slots.size(); ++At)
					{
						if (At > 0 && Cache->States.at(Slots.at(At)).at(Rows.at(Index)) != 0) // untested: what was written goes out before anything is read, so both are the same value; kept for a value that cannot go out yet
						{
							// untested: as above
							continue; // known already, maybe newer than what is stored
						}
						SetStored(Cache, Rows.at(Index), Slots.at(At), Data.at(Index).at(At));
					}
				}
			}

			FEnv* Env;
			FCache* Cache;
			uint32_t Slot;
			const FField& Field;
			bool bWhole = false;          // the whole column is wanted, not one row with its neighbours
			const FField* Link = nullptr; // of a one2many: the field its lines link back with
			std::vector<st_id> Ids{};     // of the records to load, and beside them the rows they have
			std::vector<uint32_t> Rows{};
			std::vector<uint32_t> Slots{}; // the fields read together, and beside them their columns
			std::vector<std::string> Columns{};
		};

	} // namespace

	namespace
	{
		// Loads a field for the rows that wait for it. False with the environment's error set.
		bool Prefetch(FEnv* Env, FCache* Cache, uint32_t Slot, uint32_t Around = UINT32_MAX)
		{
			try
			{
				FLoading(Env, Cache, Slot).Run(Around);
				return true;
			}
			catch (const std::exception& Exception)
			{
				RequirePointed(Env).Fail(Exception);
				return false;
			}
		}

		// A user's read met a value that code under sudo put in the cache (KeptFromUser). It is theirs when they may read its
		// record: asked for every such row of the column at once. What they may not read is forgotten, and loaded again by
		// whoever may, so that no direct read of an app finds it either. False with the refusal pending: no right to read the model.
		// review: whether every way an app or a request reads a column passes this first, also when working out values puts new ones in
		bool ReleaseKept(FEnv* Env, FCache* Cache, uint32_t Slot)
		{
			try
			{
				RequireRight(Env, Cache->ModelClass, ST_PERM_READ);
				const bool bRuled = HasRecordRules(Env, Cache->ModelClass, ST_PERM_READ);
				if (bRuled)
				{
					Flush(Env); // a rule may read a stored value that is out of date; what it works out may be kept as well, so they are listed after it
				}
				else
				{
					Cache->OpenEpoch = RequirePointed(Env).Access.Epoch();
				}
				std::vector<uint32_t> Kept;
				for (uint32_t Row = 0; Row < Cache->Ids.size(); ++Row)
				{
					if ((Cache->States.at(Slot).at(Row) & KeptFromUser) != 0)
					{
						Kept.push_back(Row);
					}
				}
				if (bRuled)
				{
					std::vector<uint32_t> Asked = Kept;
					KeepReadable(Env, Cache, Asked);
				}
				uint8_t Left = 0;
				for (const uint32_t Row : Kept)
				{
					const bool bTheirs = !bRuled || Cache->Seen.at(Row) == 1;
					if (bTheirs && (Cache->Gone.at(Row) != 0U || Cache->Unasked.at(Row) != 0U))
					{ // theirs as far as the rules go, but it is gone, or they wrote it unseen: CellGet() says so at every read (596)
						Left = 1;
						continue;
					}
					uint8_t& State = Cache->States.at(Slot).at(Row);
					State = bTheirs ? StateItself(State) : uint8_t{0};
				}
				Cache->HoldsKept.at(Slot) = Left;
				return true;
			}
			catch (const std::exception& Exception)
			{
				RequirePointed(Env).Fail(Exception);
				return false;
			}
		}
	} // namespace

	bool EnsureLoaded(FEnv* Env, FCache* Cache, uint32_t Slot)
	{
		if (!(Cache->ModelClass->Fields.at(Slot).Computed() ? ComputeColumn(Env, Cache, Slot) : Prefetch(Env, Cache, Slot)))
		{
			return false;
		}
		// An app that asked for the whole column reads its cells directly: none that is kept from the user stays in it.
		return Env->bAsSystem || (Cache->HoldsKept.at(Slot) == 0U) || ReleaseKept(Env, Cache, Slot);
	}

	void ForgetValuesOfAnotherReader(const FEnv* Env, FCache* Cache, uint32_t Slot)
	{
		const uint64_t Reader = (Env->Access.Epoch() * 2) + (Env->bAsSystem ? 1 : 0);
		// untested: forgetting them every time works them out again each read: slower, the same values
		if (Cache->ReaderOf.at(Slot) != Reader)
		{
			for (uint8_t& State : Cache->States.at(Slot))
			{
				State = State == 3 ? State : uint8_t{0};
			}
			Cache->ReaderOf.at(Slot) = Reader; // untested: as above
		}
	}

	bool IsReadableBy(FEnv* Env, FCache* Cache, uint32_t Row)
	{
		if (!IsOperationAllowed(Env, Cache->ModelClass, ST_PERM_READ))
		{
			return false;
		}
		if (!HasRecordRules(Env, Cache->ModelClass, ST_PERM_READ))
		{
			return true;
		}
		Flush(Env);
		SyncSeen(Env, Cache);
		// untested (always so): only faster: what was answered already is not asked again, nor its neighbours looked through
		if (Cache->Seen.at(Row) == 0 || Cache->SeenChanges != RequirePointed(Env).ChangeCount())
		{
			std::vector<uint32_t> Rows{Row};
			for (uint32_t Next = Row + 1; Next < Cache->Ids.size() && Rows.size() < PrefetchRows; ++Next)
			{
				Rows.push_back(Next); // untested: only fewer questions to storage; each row is asked about when its turn comes
			}
			KeepReadable(Env, Cache, Rows);
		}
		return Cache->Seen.at(Row) == 1;
	}

	namespace
	{
		// Puts what a link or a list of this record leads to in the cache of `Linked`, and with it what those read along with it
		// lead to, so that one question to storage answers for all of them, as in Odoo.
		// review: only their numbers are put there; whether the user may read them is asked when they are read
		void BringLinked(const FCache& Cache, uint32_t Row, const FField& Field, FCache& Linked)
		{
			size_t Brought = 0;
			const auto End = NumberAs<uint32_t>(Cache.Ids.size());
			for (uint32_t Other = Row; Other < End && Brought < LinkedAtOnce; ++Other)
			{
				if (StateItself(Cache.States.at(Field.Slot).at(Other)) != 1)
				{
					continue;
				}
				const st_cell Cell = Cache.Cells.at(Field.Slot).at(Other);
				const std::vector<st_id> Ids = IsMany(Field.Type) ? IdsIn(CellValue(Field, Cell, 1)) : std::vector<st_id>{Detail::WholeOf(Cell)};
				for (const st_id Id : Ids)
				{
					Linked.Row(Id);
				}
				Brought += Ids.size();
			}
		}

		// The row of the record that a record delegates to and that keeps `Field` (a user's contact). False when it has none, or
		// one the user may not read: that record is one of its own, with rules of its own, and what it keeps is read under them
		// (490). A hidden one gives nothing, as an empty one does, so that a list of records is not refused for one of them.
		bool DelegateRow(FEnv* InEnv, FCache* InCache, uint32_t Row, const FField& Field, FCache*& ParentCache, uint32_t& ParentRow)
		{
			FEnv& Env = RequirePointed(InEnv);
			FCache& Cache = RequirePointed(InCache);
			const uint32_t LinkSlot = Cache.ModelClass->RequireSlot(Field.ViaLink);
			st_value Link = Detail::NoValue();
			if (!CellGet(&Env, &Cache, Row, LinkSlot, &Link))
			{
				Env.Rethrow();
			}
			ParentCache = Env.Cache(Env.ModelRegistry->Get(Field.ParentModel));
			if (Link.type == ST_NULL)
			{
				return false;
			}
			const st_id Parent = Detail::WholeIn(Link);
			if (!ParentCache->RowOf.contains(Parent))
			{
				BringLinked(Cache, Row, Cache.ModelClass->Fields.at(LinkSlot), *ParentCache);
			}
			ParentRow = ParentCache->Row(Parent);
			return Env.bAsSystem || IsReadableBy(&Env, ParentCache, ParentRow);
		}

		// A field kept on the record its own delegates to: read there.
		bool DelegatedCellGet(FEnv* Env, FCache* Cache, uint32_t Row, const FField& Field, st_value* Out)
		{
			try
			{
				FCache* ParentCache = nullptr;
				uint32_t ParentRow = 0;
				*Out = Detail::NoValue();
				return !DelegateRow(Env, Cache, Row, Field, ParentCache, ParentRow) || CellGet(Env, ParentCache, ParentRow, RequirePointed(ParentCache).ModelClass->RequireSlot(Field.Name), Out);
			}
			catch (const std::exception& Exception)
			{
				RequirePointed(Env).Fail(Exception);
				return false;
			}
		}

		// Reads or works out a value that is not in the cache yet. False with the refusal pending.
		bool FillCell(FEnv* Env, FCache* Cache, uint32_t Row, uint32_t Slot)
		{
			if (Cache->States.at(Slot).at(Row) != 0)
			{
				return true;
			}
			if (!Cache->ModelClass->Fields.at(Slot).Computed())
			{
				return Prefetch(Env, Cache, Slot, Row);
			}
			// nothing is worked out for a record the user may not read
			return (Env->bAsSystem || MayRead(Env, Cache, Row)) && ComputeCell(Env, Cache, Row, Slot);
		}
	} // namespace

	bool CellGet(FEnv* InEnv, FCache* Cache, uint32_t Row, uint32_t Slot, st_value* Out)
	{
		FEnv& Env = RequirePointed(InEnv);
		const FField& Field = Cache->ModelClass->Fields.at(Slot);
		if (Field.HeldForItsReader())
		{
			ForgetValuesOfAnotherReader(&Env, Cache, Slot);
		}
		if (Field.bInherited)
		{
			return DelegatedCellGet(&Env, Cache, Row, Field, Out);
		}
		if (!FillCell(&Env, Cache, Row, Slot))
		{
			return false;
		}
		if (!Env.bAsSystem && ((Cache->States.at(Slot).at(Row) & KeptFromUser) != 0) && !(ReleaseKept(&Env, Cache, Slot) && FillCell(&Env, Cache, Row, Slot)))
		{ // put there by code under sudo: the user's once they may read the record, asked now (519). What was worked out first, for
			// the rules to be asked, may have put this very value out of date: it is then worked out anew
			return false;
		}
		if (Cache->Gone.at(Row) != 0U)
		{
			if (Cache->Gone.at(Row) == FCache::GoneUnasked && !Env.bAsSystem && !MayRead(&Env, Cache, Row))
			{ // found gone by code under sudo: to a user the rules choose for, it reads as a record kept from them does
				return false;
			}
			Env.SetError("record " + Cache->ModelClass->NameText + "(" + std::to_string(Cache->Ids.at(Row)) + ") does not exist", ST_ERROR_MISSING);
			return false;
		}
		if (Cache->States.at(Slot).at(Row) == 0 && !Env.bAsSystem)
		{ // not loaded: the rules keep the record from this user, or it is gone, which reads the same
			Env.SetError(OutOfReach(Cache->ModelClass, ST_PERM_READ, {Cache->Ids.at(Row)}), ST_ERROR_ACCESS);
			return false;
		}
		if ((Cache->Unasked.at(Row) != 0U) && !Env.bAsSystem)
		{ // written or made by a user who may not read the model: what the write loaded is not theirs to see
			Env.SetError(OutOfReach(Cache->ModelClass, ST_PERM_READ, {Cache->Ids.at(Row)}), ST_ERROR_ACCESS);
			return false;
		}
		*Out = CellValue(Field, Cache->Cells.at(Slot).at(Row), Cache->States.at(Slot).at(Row));
		return true;
	}

	namespace
	{
		// The records of a list, those a user's search would show them.
		st_rs ReadListed(FEnv* Env, const FField& Field, const std::vector<st_id>& All)
		{
			try
			{
				if (RulesMayHideRecords(Env, Field.LinkedModel)) // untested (always so): of a model without rules, and without archived records, everything is shown: asked for nothing
				{
					const std::vector<st_id> Mine = ShownOf(Env, Field.LinkedModel, All);
					return Browse(Env, RequirePointed(Env).Cache(Field.LinkedModel), Mine.data(), NumberAs<uint32_t>(Mine.size()));
				}
			}
			catch (const std::exception& Exception)
			{
				RequirePointed(Env).Fail(Exception);
				return st_rs{};
			}
			return Browse(Env, RequirePointed(Env).Cache(Field.LinkedModel), All.data(), NumberAs<uint32_t>(All.size()));
		}

		// The record a reference names; none when it is gone, or its model with the app that had it.
		st_rs ReadReferred(FEnv* InEnv, FCache* Cache, uint32_t Row, uint32_t Slot)
		{
			FEnv& Env = RequirePointed(InEnv);
			st_value Value = Detail::NoValue();
			FReferred To;
			if (!CellGet(&Env, Cache, Row, Slot, &Value) || !FReferred::Parse(FVal::From(Value).StringValue, To))
			{
				return st_rs{};
			}
			FModelClass* Model = Env.ModelRegistry->Get(FindPermanentName(To.Model));
			if (Model == nullptr)
			{
				return st_rs{};
			}
			try
			{
				const FRecordset Named(Env.Raw(), Browse(&Env, Env.Cache(Model), &To.Id, 1));
				return Named.Sudo().Exists().IsEmpty() ? Named.Browse(nullptr, 0).Raw() : Named.Raw();
			}
			catch (const std::exception& Exception)
			{
				Env.Fail(Exception); // untested: only after a failure of the database
				return st_rs{};
			}
		}

		// The records a field of one record links to; the caller has seen to it that it is a link the record keeps itself.
		st_rs ReadOwnLinked(FEnv* Env, FCache* Cache, uint32_t Row, const FField& Field)
		{
			if (Field.Type == ST_F_REFERENCE)
			{
				return ReadReferred(Env, Cache, Row, Field.Slot);
			}
			const FCache& Holder = RequirePointed(Cache);
			const std::string Where = "field '" + Holder.ModelClass->NameText + "." + NameToText(Field.Name) + "'";
			if (Field.Type != ST_F_MANY2ONE && !IsMany(Field.Type))
			{
				RequirePointed(Env).SetError(Where + " does not refer to other records");
				return st_rs{};
			}
			if (Field.LinkedModel == nullptr)
			{
				RequirePointed(Env).SetError(Where + " refers to model '" + NameToText(Field.Comodel) + "', which no installed app defines");
				return st_rs{};
			}
			st_value Value = Detail::NoValue();
			if (!CellGet(Env, Cache, Row, Field.Slot, &Value))
			{
				return st_rs{};
			}
			FCache& LinkedCache = RequirePointed(RequirePointed(Env).Cache(Field.LinkedModel));
			if (Value.type == ST_REF)
			{
				const st_id Id = Detail::WholeIn(Value);
				if (!LinkedCache.RowOf.contains(Id))
				{
					BringLinked(Holder, Row, Field, LinkedCache);
				}
				return Browse(Env, &LinkedCache, &Id, 1);
			}
			if (Value.type == ST_IDS)
			{
				const auto All = IdsIn(Value);
				if (!All.empty() && !LinkedCache.RowOf.contains(All.at(0)))
				{
					BringLinked(Holder, Row, Field, LinkedCache);
				}
				return ReadListed(Env, Field, All);
			}
			return st_rs{.cache = &LinkedCache.Abi, .rows = nullptr, .n = 0, .reserved = 0};
		}
	} // namespace

	st_rs ReadLinked(FEnv* Env, FCache* Cache, uint32_t Row, uint32_t Slot)
	{
		const FField& Field = Cache->ModelClass->Fields.at(Slot);
		try
		{
			if (!Field.bInherited)
			{
				return ReadOwnLinked(Env, Cache, Row, Field);
			}
			// The field lives on the delegated parent record; of one that is not there, or not the user's to read, it links to nothing.
			FCache* ParentCache = nullptr;
			uint32_t ParentRow = 0;
			const bool bThere = DelegateRow(Env, Cache, Row, Field, ParentCache, ParentRow);
			const FField& ParentField = RequirePointed(ParentCache).ModelClass->RequireField(Field.Name);
			if (bThere)
			{
				return ReadLinked(Env, ParentCache, ParentRow, ParentField.Slot);
			}
			return (ParentField.LinkedModel != nullptr) ? st_rs{.cache = &RequirePointed(Env).Cache(ParentField.LinkedModel)->Abi, .rows = nullptr, .n = 0, .reserved = 0} : st_rs{};
		}
		catch (const std::exception& Exception)
		{
			RequirePointed(Env).Fail(Exception);
			return st_rs{};
		}
	}

	st_rs Browse(FEnv* Env, FCache* Cache, const st_id* Ids, uint32_t Count)
	{
		// An abstract model has no records and no table: a name of one kept in the database (a file's model, a timed
		// job's, a reference) leads to nothing, as one of a record that is gone does
		const uint32_t Named = RequirePointed(Cache).ModelClass->bAbstract ? 0 : Count;
		std::vector<uint32_t> Rows;
		Rows.reserve(Named);
		for (const st_id Id : Detail::ListOf(Ids, Named))
		{
			if (Id > 0)
			{
				Rows.push_back(RequirePointed(Cache).Row(Id));
			}
		}
		return RequirePointed(Env).Rows(Cache, Rows);
	}

	namespace
	{
		// The record of the row and those after it in memory that have no value of the field either and that the user may read, as
		// many as Odoo works out together: whoever reads the field of one record goes on, mostly, to read it of the next.
		std::vector<st_id> WithThoseAfter(FEnv* Env, FCache* Cache, uint32_t Row, uint32_t Slot)
		{
			std::vector<uint32_t> Rows;
			for (uint32_t Next = Row + 1; !RequirePointed(Env).bDraft && Next < Cache->Ids.size() && Rows.size() + 1 < ComputedTogether; ++Next)
			{
				if (Cache->States.at(Slot).at(Next) == 0 && Cache->Gone.at(Next) == 0U)
				{
					Rows.push_back(Next);
				}
			}
			if (!Rows.empty() && !RequirePointed(Env).bAsSystem && HasRecordRules(Env, Cache->ModelClass, ST_PERM_READ))
			{
				KeepReadable(Env, Cache, Rows);
			}
			std::vector<st_id> Ids{Cache->Ids.at(Row)};
			for (const uint32_t Next : Rows)
			{
				Ids.push_back(Cache->Ids.at(Next));
			}
			return Ids;
		}

		// Works out a value nobody keeps for a record, and for those after it along with it. Where it is refused for one of
		// those, it is worked out for this record alone: what is wrong with another is not this one's fault. The same where
		// working out another made this one's be forgotten: by asking storage, which first sends what waits, or in another company.
		void WorkOutUnstored(FEnv* Env, FCache* Cache, uint32_t Row, uint32_t Slot)
		{
			const std::vector<st_id> Together = Cache->OneByOne.contains(Slot) ? std::vector<st_id>{Cache->Ids.at(Row)} : WithThoseAfter(Env, Cache, Row, Slot);
			if (Together.size() > 1)
			{
				try
				{
					Recompute(Env, Cache->ModelClass, Slot, Together);
					if (Cache->States.at(Slot).at(Row) != 0)
					{
						return;
					}
					Cache->OneByOne.insert(Slot); // untested: only saves working all of them out again for each
				}
				catch (const std::exception& Exception)
				{
					if (Detail::IsFault(&Exception) || IsClash(Exception.what()) || IsOtherClasses(Exception.what())) // a bug, or a request that is to be done again as a whole
					{
						throw;
					}
				}
			}
			Recompute(Env, Cache->ModelClass, Slot, {Together.front()});
		}

		bool ComputeCell(FEnv* Env, FCache* Cache, uint32_t Row, uint32_t Slot)
		{
			const FField& Field = Cache->ModelClass->Fields.at(Slot);
			try
			{
				if (!Field.Stored())
				{
					WorkOutUnstored(Env, Cache, Row, Slot);
					return true;
				}
				if (RequirePointed(Env).Outdated.Has(Cache->ModelClass->Abi.index, Slot, Cache->Ids.at(Row)))
				{ // settle every record that is waiting
					Recompute(Env, Cache->ModelClass, Slot, RequirePointed(Env).Outdated.Take(Cache->ModelClass->Abi.index, Slot));
					return true;
				}
			}
			catch (const std::exception& Exception)
			{
				RequirePointed(Env).Fail(Exception);
				return false;
			}
			// Up to date in storage: read with its neighbours, as many as a plain field brings along (O4).
			// untested: only how many rows come along changes, which a test sees in memory used and nowhere else
			return Prefetch(Env, Cache, Slot, Row);
		}

		bool ComputeColumn(FEnv* Env, FCache* Cache, uint32_t Slot)
		{
			const FField& Field = Cache->ModelClass->Fields.at(Slot);
			try
			{
				std::vector<st_id> Ids;
				if (Field.Stored())
				{
					Ids = RequirePointed(Env).Outdated.Take(Cache->ModelClass->Abi.index, Slot);
				}
				else
				{
					bool bRuled = false;
					if (!RequirePointed(Env).bAsSystem)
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
						if (Cache->States.at(Slot).at(Row) == 0 && (Cache->Gone.at(Row) == 0U))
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
						Ids.push_back(Cache->Ids.at(Row));
					}
				}
				Recompute(Env, Cache->ModelClass, Slot, Ids);
			}
			catch (const std::exception& Exception)
			{
				RequirePointed(Env).Fail(Exception);
				return false;
			}
			return Field.Stored() ? Prefetch(Env, Cache, Slot) : true;
		}
	} // namespace

} // namespace Strata::Core
