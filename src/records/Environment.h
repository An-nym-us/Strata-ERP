// The environment: one request's working state, with the records it read and changed, and the ways from an app into it.
#pragma once

#include "basics/AppHandles.h"
#include "basics/ProcessorLimit.h"
#include "basics/WorkMeasure.h"
#include "models/Registry.h"
#include "records/AfterCommit.h"
#include "records/Cache.h"
#include "records/ContextSwitch.h"
#include "records/ContextValues.h"
#include "records/FilledFields.h"
#include "records/FollowedChanges.h"
#include "records/GivenValues.h"
#include "records/InputsRead.h"
#include "records/KeptOut.h"
#include "records/KnownAccess.h"
#include "records/NamedChanges.h"
#include "records/MadeTogether.h"
#include "records/OutdatedValues.h"
#include "records/RouteCall.h"
#include "records/RunningMethods.h"
#include "records/Transaction.h"
#include "records/WaitingValues.h"

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Strata::Core
{

	struct FAgentLimits;
	struct FCascade;
	struct FAskedToDelete;
	struct FDatabase;
	struct FEnv;
	struct FField;
	struct FModelClass;
	class FRegistry;

	struct FValsObj
	{
		FEnv* Env = nullptr;
		std::vector<std::pair<st_name, st_value>> Items{};
	};
	// Who an environment does its work for. The host reads this, never the st_env fields an app
	// can reach. The system (the command line, installs, scheduled jobs, base's own records) skips
	// every check; anyone else is checked unless working through the sudo twin.
	struct FPrincipal
	{
		st_id Uid = 1;       // res.users id; 0 while base makes the records that come before any user
		bool bSystem = true; // the system's environment: everything is allowed (Odoo's uid 1, always su)
		// The AI agent of that user the work is for, and what it may touch (Agents.h); none: the user's own work.
		std::shared_ptr<const FAgentLimits> Agent = nullptr;
	};
	// A warning an onchange method gave a form being filled in: text for the person, and whether it is
	// shown as a dialog or as a notification. It decides nothing: the values are applied either way.
	struct FOnchangeWarning
	{
		std::string Title{};
		std::string Message{};
		bool bDialog = true;
	};
	// A view that did not fit when it was saved, and the app and file it came from.
	struct FUnfitView
	{
		st_id View;
		std::string From;
	};
	// The id for the next record made of a model, handed out before it (Server::DoNewId). All of a save is one transaction, so
	// whoever finds a record with this id knows that the whole save was kept.
	struct FSaveId
	{
		const FModelClass* Model = nullptr;
		st_id Id = 0;
		std::optional<uint32_t> UsedAfter{}; // the savepoint set last when a record got it; none: it is free
	};
	// The records a request is asked on, with the version of each that whoever asks had read (RowStampColumn).
	struct FAskedOn
	{
		const FModelClass* Model = nullptr;
		std::vector<st_id> Ids{};
		std::vector<int64_t> Stamps{};
		bool bSettles = false; // a save of nothing, which asks that an earlier try of it is done no more
	};
	struct FEnv
	{
		st_env Abi{}; // must stay first
		// The same environment as sudo() gives it to apps: the same caches and user, flagged
		// ST_ENV_SU, with `main` pointing at Abi. Which of the two an app's call came through
		// decides whether checks apply while the host answers it (see Enter).
		st_env SudoAbi{};
		FPrincipal Who{};
		bool bAsSystem = true; // checks are skipped for the call being answered: set by Enter, else bSystem
		// The work of the job that removes records on their way out: it alone still finds them (src/access/RecordsOnTheirWayOut.cpp).
		bool bRemovesInSteps = false;
		bool bTriedMarks = false;   // whether UnlinkTried came to marking them
		bool bDraft = false;        // a form is being filled in: required fields may be empty, checking methods and the tables' rules wait
		bool bOnlyLooks = false;    // an open screen asks again by itself (ServerLive.cpp): nothing is done that would last once this is taken back
		bool bSavesNothing = false; // it only says something out of the database (an app what it declares): it may not commit
		FKnownAccess Access{};
		// The records made by the batch create that is under way, whose create rules are checked once at its end; null: none is.
		FMadeTogether* CreatedInBatch = nullptr;
		// Where the next search of this model starts, set by the search route of a list that comes back to a place deep in it
		// (243): the record that was on top, and whether the page ends before it. Taken by that search; apps' searches have no way to it.
		struct FSearchStart
		{
			const FModelClass* Model = nullptr;
			st_id Id = 0;
			bool bBefore = false;
		} SearchStart{};
		FSaveId SaveId{}; // of the record a request makes
		// Each of these gets a new stamp with the first commit that keeps a change, whatever else the work wrote: asked again with
		// the old one, the same request is out of date.
		std::vector<FAskedOn> AskedOn{};
		bool bSavedAsWhole = false; // no app may save half of it
		// The classes change with this work, in its one transaction (src/mounting/ClassesChange.h): no app ends that, either way.
		bool bChangesClasses = false;
		bool bHasKept = false; // a commit kept a change: the work cannot be done again from its start
		// Set while apps are set up: a view that does not fit is noted here and asked about again once every app has loaded
		// its files, as what it changes, or what changes it, may be of the version before until then.
		std::vector<FUnfitView>* UnfitViews = nullptr;
		// The request a public app route answers in this environment, which outlives it; null: it is no such route's.
		const FRouteCall* RouteCall = nullptr;
		FDatabase* OwningDatabase;
		std::shared_ptr<FRegistry> ModelRegistry;
		FArena Arena{};
		FCaches Caches;
		std::deque<FValsObj> Vals{};
		std::string Error{};
		std::unordered_map<st_name, std::pair<void*, st_service_free>> Services{};
		std::set<std::pair<uint32_t, st_id>> Deleting{}; // (model index, id) of records being deleted right now
		FCascade* DeepCascade = nullptr;                 // what a delete still has to do below the levels the stack has room for (EnvDelete.cpp, 520)
		// The records a person asked to delete, while that runs: what a refusal names when they may not know why (EnvDelete.cpp, 509).
		// Null: the framework's own work, or an app's under sudo.
		const FAskedToDelete* AskedToDelete = nullptr;
		FTransaction Transaction; // of its own, or lent by another environment
		FInputsRead InputsRead{}; // what stored values were worked out from in this transaction (EnvInputs.cpp)
		FAfterCommit AfterCommit{};
		FContextValues Context{};
		FContextSwitches ContextSwitches{}; // one for each frame of the context
		st_id DefaultCompany = 0;           // the first company there is, once looked up
		// The job that goes on with the first unlink here of too many records to delete in one go (BaseUnlink); 0: there was
		// none. The first, as an app's own unlink may delete something else once the records it was asked for are gone.
		st_id DeletionJob = 0;
		// An unlink of too many records that is tried once before it goes on in steps (FirstUnlink).
		const st_call* UnlinkTried = nullptr;
		FKeptOut KeptOut{}; // what the form holds that a rule of a table refuses
		[[nodiscard]] size_t MemoryUsed() const noexcept;
		void CheckMemory(size_t More = 0); // throws when over the limit of one environment, or of all of them together
		[[nodiscard]] const FVal* ContextValue(st_name Key) const
		{
			return Context.Find(Key);
		}
		FOutdatedValues Outdated{};
		FFilledFields* Filling = nullptr; // set while whole tables get new fields, a batch at a time (WorkOutInBatches)
		// The fields, by model index and slot, that an upgrade fills in for records that were there already. Whoever follows them is
		// told with `tracking_disable`, as in those batches: nobody gets a note about a value that was never another one.
		std::set<std::pair<uint32_t, uint32_t>> FilledAnew{};
		FWaitingValues Computed{};
		FRunningMethods Running{};
		FGivenValues Given{};
		FCarriedValue* Carried = nullptr; // the innermost one
		FFollowedChanges Changes{};
		FNamedChanges Named{}; // what apps that follow models by name are told of at the commit
		// What the form's onchange methods warned, for the server to take after the onchange method key has
		// answered: the key's signature (FVals(FVals, std::string_view)) is what apps build against and cannot
		// carry it. FormChanged clears it as it starts and sets it only when the whole answer succeeded, so a
		// method that throws leaves none, and the next call has its own. DoOnchange takes it once.
		std::optional<FOnchangeWarning> OnchangeWarning{};
		// The warning the form's onchange methods gave, if any, taken so that the next answer has none.
		std::optional<FOnchangeWarning> TakeOnchangeWarning() noexcept
		{
			return std::exchange(OnchangeWarning, std::nullopt);
		}

		explicit FEnv(FDatabase* Database); // the system's, until SetWho says otherwise
		// One that works with these classes, not the database's newest: what an environment opens
		// beside itself (a batch, another user's access) sees the models it sees, also after an app change.
		FEnv(FDatabase* Database, std::shared_ptr<FRegistry> Classes);
		FEnv(const FEnv&) = delete; // Abi.main and SudoAbi.main point into the object itself
		FEnv(FEnv&&) = delete;
		FEnv& operator=(const FEnv&) = delete;
		FEnv& operator=(FEnv&&) = delete;
		~FEnv(); // changes that were not committed are thrown away
		// Works for `Principal` from now on; what apps read of it (uid, flags) follows.
		void SetWho(const FPrincipal& Principal) noexcept;
		// The environment to hand to app code: the sudo twin while checks are skipped for a user,
		// else the plain one (a system environment's plain one is flagged ST_ENV_SU already).
		st_env* Raw() noexcept
		{
			return bAsSystem && !Who.bSystem ? &SudoAbi : &Abi;
		}
		IStore& Store()
		{
			FProcessorLimit::Check();
			FWorkMeasure::CheckTime();
			FHeldMemory::Check();
			return Transaction.Store();
		}
		// The same, for a change of records or links: what the user may read is asked again where a rule looks at other records.
		IStore& StoreToChange()
		{
			++Changed;
			return Store();
		}
		// The same for these records of a model, which screens that show them hear of once the change is committed.
		// Refused when somebody else changed one of them since this environment read it: see RequireUnchanged.
		IStore& StoreToChange(const FModelClass* Model, const std::vector<st_id>& Ids)
		{
			RequireUnchanged(Model, Ids);
			NoteTouched(Model, Ids);
			return StoreToChange();
		}
		// What this environment holds of records is a copy of the versions it read. Before any of them is changed, those
		// versions are asked for again and kept to the transaction: a record that somebody else changed or deleted in between
		// would be changed from values that are no longer true, so the work is refused as a clash (the request is then done
		// again, from what is stored now). Records it has read nothing of are changed as they are.
		void RequireUnchanged(const FModelClass* Model, const std::vector<st_id>& Ids);
		// Goes up with every change of records or links.
		[[nodiscard]] uint64_t ChangeCount() const noexcept
		{
			return Changed;
		}
		// Counts what another environment changed in this one's transaction.
		void CountChangesOf(const FEnv& Borrower) noexcept
		{
			Changed += Borrower.Changed;
		}
		// Screens hear of these records once the change is committed; not of what a form being filled in does.
		void NoteTouched(const FModelClass* Model, TListView<const st_id> Ids)
		{
			if (!bDraft) // untested: only the memory and the time this takes
			{
				AfterCommit.NoteTouched(Model, Ids);
			}
			if (CreatedInBatch != nullptr)
			{
				CreatedInBatch->ForgetAllowed(Model);
			}
		}
		void Commit();
		void Rollback();
		// After either, in the middle of the work: keeps the records of AskedOn to the transaction that begins. Changed meanwhile: a clash.
		void KeepAskedOn();
		uint32_t Savepoint();
		// Ends the step that began at the savepoint. Kept, what still waits from it is sent, worked out and told of first, and
		// if any of that is refused the step is taken back and the refusal thrown; not kept, everything since is taken back.
		// `bGoesOn`: whoever set it goes on by themselves when it is taken back, also after a clash in it, as an app's step does.
		void SavepointEnd(uint32_t Savepoint, bool bKeep, bool bGoesOn = false);
		// Takes everything back since the savepoint after something went wrong. When that goes wrong too the transaction itself
		// is lost: the log says so, and the caller learns the first reason.
		void SavepointGiveUp(uint32_t Savepoint) noexcept;
		// Drops every cached value, so the next read asks storage again. `ReadBefore`: as in FCache::ForgetValues.
		void Forget(uint32_t ReadBefore = 0);
		void ForgetWork() noexcept; // what waits to be worked out, stored or told of came from changes that were taken back
		FCache* Cache(FModelClass* ModelClass)
		{
			return Caches.Of(this, ModelClass);
		}
		const st_blob* Blob(std::string_view Text);
		// An error is left pending for the caller: its text, and its kind (st_error_kind).
		// What cannot be kept for want of memory is noted as "out of memory".
		void SetError(std::string_view MessageText, uint32_t Kind = ST_ERROR_REFUSAL) noexcept;
		// The same from an exception caught in host code, with its kind: an FAccessError stays one,
		// and one that is not an FError is kept as a fault (Detail::KindOf).
		void Fail(const std::exception& Problem) noexcept;
		// The pending error is taken off and thrown, as the kind it was left as.
		[[noreturn]] void Rethrow();
		// Whether an error left for an app was a clash with somebody else's work (RefusalWords("40001")): what the app did
		// with it, caught or not, the work is to be done again from the start, which only the host can do.
		[[nodiscard]] bool HasClashed() const noexcept
		{
			return bClashed;
		}
		// Whether the work met classes that are not the database's any more, here or in an environment whose error came to an app
		// through this one (OtherClassesWords()). It commits nothing from then on: all of it is done again with the new ones.
		[[nodiscard]] bool HasOtherClasses() const noexcept
		{
			return bOtherClasses || Transaction.HasOtherClasses();
		}
		st_rs Rows(FCache* Cache, const std::vector<uint32_t>& Rows);

	private:
		// Everything since the savepoint with this number and name is undone, in the database and in what is held of it.
		void TakeBackTo(uint32_t Savepoint, const std::string& Name, bool bGoesOn);
		void EndStep(bool bKeep);
		// Refuses to end the work while CreateMany makes its records.
		void RequireNotMakingTogether() const;
		void KeepForGood();

		uint64_t Changed = 0;
		uint64_t ChangedBefore = 0; // as the last transaction ended, kept or taken back
		FMemoryShare Share{};       // what it holds of the memory all have together, as it was last asked for
		bool bClashed = false;      // a clash was met: it stays when the app clears the error or meets another
		bool bOtherClasses = false; // as was an error that says the classes are others
		// Something read here was found to be out of date, when the savepoint with this number was the last one set. Whoever
		// caught that and went on worked from the old copy: only a step of theirs that is taken back ends it (TakeBackTo).
		std::optional<uint32_t> StaleSince{};
	};
	// The host's environment behind an st_env, the plain one or its sudo twin. It is not an entry
	// (see Enter): the sudo flag is not set by it. For the few places that only need the object.
	inline FEnv* Owner(const st_env* Raw) noexcept
	{
		return HostSide(Raw->main);
	}
	// Whether checks are skipped for work that comes through `Raw`: the sudo twin, or the system's environment.
	inline bool IsSuperuser(const st_env* Raw) noexcept
	{
		const FEnv* Env = Owner(Raw);
		return Raw == &Env->SudoAbi || Env->Who.bSystem;
	}
	// A call from an app into the host, for as long as it runs: the environment it came through
	// decides whether checks apply (bSu), and the earlier answer is put back at the end, so a call
	// made by code the host itself called keeps its own. Every host function that takes an st_env
	// starts with one; there is no other way from an st_env to its FEnv that sets the flag.
	class FEntry
	{
		FEnv* Env;
		bool bWas;

	public:
		explicit FEntry(st_env* Raw) noexcept
			: Env(Owner(Raw)), bWas(Env->bAsSystem)
		{
			Env->bAsSystem = IsSuperuser(Raw);
		}
		~FEntry()
		{
			Env->bAsSystem = bWas;
		}
		FEntry(const FEntry&) = delete;
		FEntry(FEntry&&) = delete;
		FEntry& operator=(const FEntry&) = delete;
		FEntry& operator=(FEntry&&) = delete;
		FEnv* operator->() const noexcept
		{
			return Env;
		}
		operator FEnv*() const& noexcept
		{
			return Env;
		}
		operator FEnv*() const&& = delete; // it would end with the line, and what follows run with the checks of before
	};
	[[nodiscard]] inline FEntry Enter(st_env* Raw) noexcept
	{
		return FEntry(Raw);
	}
	// The host's environment behind an app-side recordset, entered as those records say (Enter): a typed method is called
	// directly, by no function of the host, so a method of the host's own enters by itself. Without it, one called on records
	// under Sudo() left out what the person may not see, and one called on the person's own records from within something
	// done under Sudo() asked nothing of their rights.
	// review: a method the host gives a model (TCall) that asks for rights without this
	[[nodiscard]] inline FEntry HostEnv(const Strata::FRecordset& Records) noexcept
	{
		return Enter(Records.RawEnv());
	}
	// The host's side of an app's records. A record set always has a model, also when it holds none: one that has not is
	// refused here, where every way in meets, so no app can make the host read through nothing.
	inline FCache* CacheOf(st_cache* Cache)
	{
		if (Cache == nullptr)
		{
			throw FError("records of no model: a record set always has one, also when it holds none");
		}
		return HostSide(Cache);
	}
	// The model class of an app-side recordset.
	inline FModelClass* ClassOf(const Strata::FRecordset& Records)
	{
		return CacheOf(Records.Raw().cache)->ModelClass;
	}
	bool CellGet(FEnv* Env, FCache* Cache, uint32_t Row, uint32_t Slot, st_value* Out);
	bool EnsureLoaded(FEnv* Env, FCache* Cache, uint32_t Slot);
	st_rs Browse(FEnv* Env, FCache* Cache, const st_id* Ids, uint32_t Count);
	// Refused when this many more records of a model, each with a place for every field, are more than the environment may hold.
	inline void RequireRoomFor(FEnv* Env, const FCache* Cache, size_t Records)
	{
		RequirePointed(Env).CheckMemory(Records * ((RequirePointed(Cache).Cells.size() * (sizeof(st_cell) + 1)) + 64));
	}
	st_rs ReadLinked(FEnv* Env, FCache* Cache, uint32_t Row, uint32_t Slot);
	// Refuses a record a request names in a reference field unless it is there, the user may read it and
	// the field links to its model. What the user may not read is refused as what is not there.
	void RequireReferable(FEnv* Env, const FField& Field, const FReferred& To);
	FDatetimeValue DatabaseNow(const Strata::FEnv& Env); // by the database's clock, which is one for every server
	void Flush(FEnv* Env);                               // works out every stored computed value that is out of date; throws Strata::FError
	// What a search finds, by number alone, before anything is held of the records themselves.
	struct FFoundIds
	{
		std::vector<st_id> Ids;
		std::optional<uint64_t> AskedIn; // the access it was asked under (FKnownAccess::Epoch), when it was asked as the user
	};
	// The ids a search finds among the records the user may see, as the framework's own `search` has it: a model whose apps
	// have a say in `search` is asked through it instead (Base::Search).
	FFoundIds SearchIds(FEnv* Env, FModelClass* Model, const st_domain& Domain);
	// Those records. Reading them asks nothing more of the user's access while that is what it was when they were found.
	st_rs RecordsFound(FEnv* Env, FModelClass* Model, const FFoundIds& Found);
	// The records of a search as the user may see them, from `Start` (the search route's) when it is of this model;
	// `bTakeFree`: kept to the transaction as they are found, passing over those somebody else keeps (FStorePage).
	st_rs FoundRecords(FEnv* Env, FCache* Cache, const st_domain& Domain, const FEnv::FSearchStart& Start, bool bTakeFree);
	// The ids of records that only live until a form's question is answered start here.
	inline constexpr st_id FirstDraftId = NumberAs<st_id>(uint64_t{1} << 62U);
	// What a form being filled in does instead of create and write: the framework's own part
	// only, without the apps' overrides, on a record that is taken back afterwards. An app's
	// create may number a document or tell another system; none of that is for a form that
	// is still being typed in. On failure the environment holds the error and nothing is returned.
	st_rs DraftCreate(FEnv* Env, st_rs Model, st_vals* Values);
	bool DraftWrite(FEnv* Env, st_rs Records, st_vals* Values);
	// A form changed this field: what is worked out from it on that record is out of date, also what was typed in.
	void MarkWorkedOutFrom(FEnv* Env, FModelClass* Model, uint32_t Slot, st_id Id);
	// Runs `Work` as user `Uid`, with that user's own access, on `Owner`'s connection and inside its transaction: what another
	// user may read or receive.
	void WorkAsUser(FEnv& Owner, st_id Uid, const std::function<void(FEnv&)>& Work);
	// Runs `Work` with `Borrower` on `Owner`'s connection, inside its transaction: what both did is
	// committed, or undone, as one. The two may see different classes (an app being removed: its
	// own hook works with its models, what follows without them): then the owner only commits afterwards.
	void WorkInTransactionOf(FEnv& Owner, FEnv& Borrower, const std::function<void()>& Work);
	// The same as the system, with nothing of the person `Owner` works for: neither their companies nor their context or access.
	void WorkAsSystemIn(FEnv& Owner, FEnv& Borrower, const std::function<void()>& Work);
	// The time zone of the work ("tz" in the context, as in Odoo), by its name: whose clock says what
	// a day is. Empty: UTC. Throws for a name there is no time zone of.
	std::string ZoneOf(const FEnv* Env);
	// What the context gives a field as its default ({"default_<field>": value}, as in Odoo), or
	// null. One that came with a request (FContextValues::MarkAsked) counts only for what its user does
	// themself: not for records made for them under sudo or by code alone (a note in the chatter,
	// an inbox entry), not for a field they are not shown, and a link only to a record they may
	// read, which is refused as the same link given as a value would be.
	const FVal* ContextDefault(FEnv* Env, const FModelClass* Model, const FField& Field);
	// What every model can do with its records (create, write, unlink, search, ...), given to the model they all extend.
	void AddRecordMethods(FModelDef& ModelDef);
	// The kind of an `ST_IN` condition's value that is a list of values of any kind, as a request gives it (["name", "in", ["a",
	// "b", false]]): `u.p` is the first of `len` st_values, which stay where they are for as long as the search. The host's
	// own, beside those of the app interface: no request can give a value of it, and no search method of an app is handed one.
	// review: its pointer is followed as a list: whether such a value can come from an app's library, and whether every operator knows it
	inline constexpr uint32_t ListOfValues = 1000;

	// The fields a search path may name one behind the other ("order_id.partner_id.name" names three). Each is a search within
	// the search, so a path of any length would take more stack than a thread has.
	inline constexpr size_t MostPathFields = 8;
	// Refuses a search of more conditions than one takes, the "and", "or" and "not" between them counted. Each may bring a
	// value to the statement, and PostgreSQL takes 65,535 of them (FParams::RequireFewEnough): so many no longer fit.
	void RequireFewConditions(size_t Count);
	// read_group, with grouping sets read in one pass when `Sets` has any (FStorePage::Sets): a line then starts with its
	// set's place, and a grouping outside its set has no value. 0: see the environment's error.
	int ReadGroupingSets(st_env* RawEnv, st_rs ModelRs, const st_domain* Domain, const st_name* GroupBy, uint32_t GroupCount, const st_name* Aggregates, uint32_t AggregateCount,
	                     const std::vector<uint64_t>& Sets, const st_value** Cells, uint32_t* RowCount);
} // namespace Strata::Core
