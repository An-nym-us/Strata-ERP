// What the files of the environment and the base model share with each other and nobody else:
// the files Env*.cpp beside it, and Access.cpp and AccessPlan.cpp, which settle what a user may do in
// the middle of their reads. The host at large uses Environment.h.
#pragma once

#include "records/Environment.h"

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	// Counts what a change of these many records to the same values is about to write (FWorkMeasure).
	inline void CountWritten(size_t Records, const FRow& Values)
	{
		size_t Texts = 0;
		for (const auto& [Column, Value] : Values)
		{
			Texts += Value.StringValue.size();
		}
		FWorkMeasure::CountWritten(Records, Texts);
	}

	// Whether a field's value may be a text of any length. The keys of choices, and texts with a length of their own, are short.
	inline bool MayBeLong(const FField& Field) noexcept
	{
		return Field.Type == ST_F_TEXT || Field.Type == ST_F_HTML || Field.Type == ST_F_JSON || Field.Type == ST_F_BINARY || (Field.Type == ST_F_CHAR && Field.Size == 0);
	}

	// The page of a search or a grouping of any size: what it finds counts against what the environment may hold while it is read
	// (FStorePage::Held). `Beside`: the bytes its caller holds already and the environment does not know of.
	inline FStorePage CountedPage(FEnv* Env, size_t Beside = 0)
	{
		FStorePage Page;
		Page.Held = [Env, Beside](size_t Bytes)
		{ RequirePointed(Env).CheckMemory(Beside + Bytes); };
		return Page;
	}

	// The value, a text or bytes in it copied into the environment's memory, where they stay as long as it does.
	inline st_value WithTextKept(FEnv* Env, const st_value& Value)
	{
		if (!Detail::IsOneOf(Value.type, Detail::TextKinds))
		{
			return Value;
		}
		const std::string_view Text = Detail::TextIn(Value);
		st_value Kept = Detail::TextValue(std::string_view(std::data(RequirePointed(Env).Blob(Text)->data), Text.size()));
		Kept.type = Value.type;
		return Kept;
	}

	void SetList(FCache* Cache, uint32_t Row, uint32_t Slot, const std::vector<st_id>& Ids);

	// What storage holds for a field goes into the cache; a value that is not of the field's kind any more counts as none.
	void SetStored(FCache* Cache, uint32_t Row, uint32_t Slot, const FVal& Stored);

	// Storage's changes of records in an environment that may be filling in a form (FEnv::bDraft), whose values no rule of a
	// table refuses (KeptOut.h). What another reason refuses, or anything that is saved, throws as the store does.
	// Makes a record of a form, under an id of its own.
	void InsertDraft(FEnv* Env, const FModelClass* Model, st_id Id, const FRow& Values);
	// Gives these records these values: every change of plain columns of records that are there goes this way.
	void ChangeRows(FEnv* Env, const FModelClass* Model, const std::vector<st_id>& Ids, const FRow& Values);
	// Puts the values the tables' rules kept out in the place of what was read of these records (FKeptOut::LayOver).
	void LayKeptOver(const FEnv* Env, const FModelClass* Model, const std::vector<st_id>& Ids, const std::vector<std::string>& Columns, std::vector<std::vector<FVal>>& Rows);

	// The records a list names, each once.
	std::vector<st_id> DistinctIds(const st_value& List);

	// Marks cached to-many values as not loaded, so the next read asks the store again.
	void Invalidate(const FEnv* Env, const FField::FTargets& Targets);

	// A record's link is now `Value`: the lists of linked records it may stand in are read again, and open screens hear of
	// the record it leads to.
	void ParentListChanged(FEnv* Env, const FField& Link, const FVal& Value);
	// Puts records of a model with _parent_store under `Parent` (0: at the top) in its tree, with all those below them, and
	// keeps the paths the cache holds in step. Refuses to put a record below itself.
	void MoveInTree(FEnv* Env, const FModelClass* Model, const std::vector<st_id>& Ids, st_id Parent);

	st_value CellValue(const FField& Field, st_cell Cell, uint8_t State);

	// Checks are skipped while one of these lives: the framework's own work for a request (settling
	// stored values, deleting what goes with a record), which is not the user's to be refused. With `bSkipChecks` false the
	// checks are made again for as long: what the user themself may do, asked in the middle of code under sudo.
	struct FAsSystem
	{
		FEnv* Env;
		bool bWas;
		explicit FAsSystem(FEnv* InEnv, bool bSkipChecks = true) noexcept
			: Env(InEnv), bWas(InEnv->bAsSystem)
		{
			Env->bAsSystem = bSkipChecks;
		}
		~FAsSystem()
		{
			Env->bAsSystem = bWas;
		}
		FAsSystem(const FAsSystem&) = delete;
		FAsSystem(FAsSystem&&) = delete;
		FAsSystem& operator=(const FAsSystem&) = delete;
		FAsSystem& operator=(FAsSystem&&) = delete;
	};

	// A savepoint around work that is all kept or all taken back: a checked create, kept once the new record passes its
	// check, or batches, kept after the last one. Otherwise everything since goes, so what is refused leaves nothing behind.
	struct FUndo
	{
		FEnv* Env;
		uint32_t Mark;
		FUndo(FEnv* InEnv, bool bNeeded)
			: Env(InEnv), Mark(bNeeded ? RequirePointed(InEnv).Savepoint() : 0)
		{
		}
		void KeepChanges()
		{
			if (Mark != 0U)
			{
				const uint32_t Mine = Mark;
				Mark = 0;
				Env->SavepointEnd(Mine, true);
			}
		}
		~FUndo()
		{
			if (Mark != 0U)
			{
				Env->SavepointGiveUp(Mark);
			}
		}
		FUndo(const FUndo&) = delete;
		FUndo(FUndo&&) = delete;
		FUndo& operator=(const FUndo&) = delete;
		FUndo& operator=(FUndo&&) = delete;
	};

	// Records a search under the rules found are known to be readable: reading them asks nothing more.
	void MarkSeen(FEnv* Env, FCache* Cache, const st_rs& Records, uint64_t AskedIn);
	// After a user's write or create: what it loaded of these records is read again only by who may read them. A role may
	// write a model and not read it (problem 75): the write answers that it is done, and the new id, nothing else.
	void AskBeforeReadingAgain(FEnv* Env, FCache* Cache, const st_rs& Records);

	// Whether a checked user may read a row, with no refusal left pending when they may not. Asked of storage for every row
	// of the cache from this one on that was not asked about yet, as a load brings its neighbours along.
	bool IsReadableBy(FEnv* Env, FCache* Cache, uint32_t Row);

	// How many of these the user may read: what a message may say there are. For the framework's own work on their behalf.
	size_t KnownTo(FEnv* Env, FModelClass* LinkedModel, const std::vector<st_id>& Ids);

	// The records of a list a user under record rules may read, in the list's order.
	std::vector<st_id> ReadableOf(FEnv* Env, FModelClass* LinkedModel, const std::vector<st_id>& Ids);
	// The records of a list that following the link shows: those the user may read and, as in Odoo,
	// that are not archived, unless the context has `active_test` off.
	std::vector<st_id> ShownOf(FEnv* Env, FModelClass* LinkedModel, std::vector<st_id> Ids);
	// A link to a record on its way out reads as empty: nothing tells that the record is still there. `Rows`: what storage
	// gave of some records, the fields `Slots` of `Model` beside each other.
	void EmptyLinksOnTheirWayOut(FEnv* Env, const FModelClass* Model, const std::vector<uint32_t>& Slots, std::vector<std::vector<FVal>>& Rows);

	// Computed values wait here on their way to storage, so a batch goes out as one statement.
	void WriteComputed(FEnv* Env);

	enum class EWhen : uint8_t
	{
		Before, // the links of these records are about to change: only what depends on where they point now
		After,  // these fields have changed
		Gone    // these records are about to be deleted
	};

	// Fields of some records of `Model` change: marks every computed value that depends on them as out of date.
	void MarkDependentsOutOfDate(FEnv* Env, const FModelClass* Model, const std::vector<uint32_t>& Slots, const std::vector<st_id>& Ids, EWhen When);

	void MarkOutOfDate(FEnv* Env, FModelClass* ModelClass, uint32_t Slot, const std::vector<st_id>& Ids);

	// Works stored fields out for every record of their tables, then what depends on them: a batch at a time, each in an
	// environment of its own and written before the next. What waited in this one is written first. No change is told to anybody.
	void WorkOutInBatches(FEnv& Env, FFilledFields::FByModel Fields);
	// These records were changed here, so they are kept to the transaction: what the cache has of one it read nothing of is no copy that may be old.
	void NoteKept(const FEnv& Env, const FModelClass* Model, const std::vector<st_id>& Ids);
	// Before a stored value that comes from other records is worked out: keeps the records it is of, and has what it comes from
	// read again, as whoever kept them before has left it.
	void KeepWithInputs(FEnv* Env, FModelClass* Model, const FField& Field, const std::vector<st_id>& Ids);
	// After it: notes what it was worked out from where nobody else could see that it depends on that.
	void NoteInputs(FEnv* Env, FModelClass* Model, const FField& Field, const std::vector<st_id>& Ids);
	// This field of these records was given another value here: a link that nobody else sees until the commit.
	void NoteNewLinks(FEnv* Env, const FModelClass* Model, uint32_t Slot, const std::vector<st_id>& Ids);
	// Before the commit: throws a clash when somebody else has changed any of what was noted.
	void RequireInputsUnchanged(FEnv* Env);
	// Tells an environment with other classes which records have links nobody else sees yet; those of models it has not are left out.
	void CarryNewLinks(const FEnv& From, FEnv& To);

	// A compute method sets a value.
	void Assign(FEnv* Env, FRunningMethods::FRun& Method, FCache* Cache, uint32_t Row, const FField& Field, const st_value& Raw);

	// Runs a method that takes and gives nothing (a check, a compute method, one that is told of changes) on these records.
	void RunMethod(FEnv* Env, const FModelClass* Model, uint32_t Method, st_rs Records);
	// The value of one field of one record, worked out or read when it is not in memory. A failure is thrown.
	st_value ReadCell(FEnv* Env, FCache* Cache, uint32_t Row, uint32_t Slot);

	// While one of these lives, only what `Method`, a compute method of `Model`, may read can be read by an app; without
	// a method, everything can: the host's own work, in the middle of a compute method, reads what it needs.
	class FWatch
	{
	public:
		explicit FWatch(FEnv* Env, const FModelClass* Model = nullptr, uint32_t Method = 0);
		~FWatch();
		FWatch(const FWatch&) = delete;
		FWatch(FWatch&&) = delete;
		FWatch& operator=(const FWatch&) = delete;
		FWatch& operator=(FWatch&&) = delete;

	private:
		FRunningMethods& Running;
		FRunningMethods::FMarks Before;
	};

	// Throws when a compute method is running and reads a field that nothing it works out says it depends on.
	void RequireDeclared(const FEnv* Env, const FCache* Cache, uint32_t Slot);

	// Notes what a followed field held before it changed on a record. Only the first note until the methods are told counts.
	void NoteChange(FEnv* Env, const FModelClass* Model, const FField& Field, st_id Id, FVal Before);
	// Whether a condition looks at other records than the one it is asked of.
	bool LooksAtOthers(const std::vector<FStoreTerm>& Terms);

	// Tells the methods that follow fields (AfterChange) of every record on which one of them has changed.
	void TellOfChanges(FEnv* Env);

	// Works one computed field out for these records, by calling its method once for all of them.
	void Recompute(FEnv* Env, FModelClass* ModelClass, uint32_t Slot, const std::vector<st_id>& Ids);

	// Values for records of other models, by model: what a record passes on to the parents it delegates to.
	using FPassed = std::map<st_name, std::vector<std::pair<st_name, st_value>>>;

	// The model itself, with no records.
	FRecordset ModelOf(FEnv* Env, st_name Name);

	std::string NotSettable(const FModelClass* Model, const FField& Field);

	// Whether nothing the database checks can refuse this value in this field: it may then wait
	// and go out with others, and no error is put off to a later line. What can be refused: a link
	// to a record that may be gone, and a text too long for the field's index (a third of a page).
	bool IsCertain(const FEnv* Env, const FField& Field, const FVal& Value);

	// Whether the context asks for archived records too: only active_test set to false does, so that a
	// search and the lists of a record read it alike (F14).
	bool AsksForArchived(const FEnv* Env);

	// Refuses a link to a record on its way out, as the database refuses one to a record that is not there: the delete would
	// empty it later, or be stopped by it.
	void RequireLinkStays(FEnv* Env, const FField& Field, const FVal& Value);

	// Records that were on their way out are there again: what was worked out meanwhile left them out, and is worked out anew.
	void NoteBackAgain(FEnv* Env, const FModelClass* Model, const std::vector<st_id>& Ids);

	// An amount of money is kept to the decimals of its currency.
	void RoundMoney(FEnv* Env, st_id Currency, FVal& Amount);

	// A value worked out as its reader holds what that reader may see: values worked out for another (code under sudo, or the
	// user before what they may read changed) are worked out again, the whole column at once. One being worked out stays.
	void ForgetValuesOfAnotherReader(const FEnv* Env, FCache* Cache, uint32_t Slot);

	// Runs the methods that check records; `Slots` are the fields written, or null for a new record.
	void RunChecks(FEnv* Env, const FCache* Cache, st_rs Records, const std::vector<uint32_t>* Slots);

	// What create_uid and write_uid get: the environment's user, the real one also under sudo
	// (Odoo). Empty while base makes its first records, before there is any user (uid 0).
	FVal ActingUser(const FEnv* Env) noexcept;

	FVals MakeVals(FEnv* Env, const std::vector<std::pair<st_name, st_value>>& Items);

	FVal Checked(const FModelClass* Model, const FField& Field, const st_value& Raw);

	// Refuses a text that no database keeps: one with a zero byte, or that is not UTF-8.
	void RequireKeepable(const FModelClass* Model, const FField& Field, const FVal& Value);

	// Refuses an empty value for a required field, except in a form still being filled in.
	void RequireValue(const FEnv* Env, const FModelClass* Model, const FField& Field, const FVal& Value);

	// Applies a value written to a to-many field of one record: replace, add or remove links.
	// A record just made has none yet, so there is nothing to take away from it first.
	void WriteMany(FEnv* Env, FCache* Cache, uint32_t Row, const FField& Field, const st_value& Value, bool bNew = false);

	// The company the work is being done for: the one in the context, else the first there is. 0: there is none.
	st_id CompanyOf(FEnv* Env);

	st_value STRATA_CALL BaseDefaultToday(st_call* Call) noexcept;

	st_value STRATA_CALL BaseDefaultNow(st_call* Call) noexcept;

	st_value STRATA_CALL BaseDefaultCompany(st_call* Call) noexcept;

	// A change the store refused: if it broke one of the model's rules, the rule's own message is given.
	[[noreturn]] void ExplainRefusal(const FModelClass* Model, const std::exception& Problem);

	st_rs STRATA_CALL BaseCreate(st_call* Call, st_vals* RawValues) noexcept;

	uint8_t STRATA_CALL BaseWrite(st_call* Call, st_vals* RawValues) noexcept;

	uint8_t STRATA_CALL BaseUnlink(st_call* Call) noexcept;
	// What every unlink begins with, before the apps' own versions: too many records to delete in one go are only marked, and
	// what the apps' versions do waits for the job that removes them.
	uint8_t STRATA_CALL FirstUnlink(st_call* Call) noexcept;
	// The rows of a recordset an app hands over are rows of its cache: an app is trusted code, but a wrong row would read or
	// write memory that is not a record's (273). One look at each row; methods that read no rows do not ask.
	void RequireRowsThere(const st_rs& Records);

	// Turns one search condition on `Model` into what the store understands. `Path` is a
	// field name, "id", or a walk through relational fields ("line_ids.price").
	FStoreTerm SearchTerm(FModelClass* Model, std::string_view Path, uint32_t OperatorCode, const st_value& Value);

	// What the environment's user may see of the records that links lead to: for what orders, groups or adds up by a field of
	// one (a user's name, on their contact).
	FForReader ForReader(FEnv* Env);

	// The conditions of a search, as the store understands them: all must hold.
	// An "and", "or" or "not" stands before the conditions it applies to, so the
	// list is read from its end: what each one applies to is then already known.
	std::vector<FStoreTerm> SearchTerms(FEnv* Env, FModelClass* Model, const st_domain& Domain);

	st_rs STRATA_CALL BaseSearch(st_call* Call, st_domain Domain) noexcept;

	int64_t STRATA_CALL BaseSearchCount(st_call* Call, st_domain Domain) noexcept;

	st_str STRATA_CALL BaseDisplayName(st_call* Call) noexcept;

	// The host functions of EnvGroup.cpp, EnvBatch.cpp and EnvHold.cpp go into the table an app calls.
	void FillGroupApi(st_host_api& Api) noexcept;
	void FillBatchApi(st_host_api& Api) noexcept;
	void FillHoldApi(st_host_api& Api) noexcept;

} // namespace Strata::Core
