// Environments: who they work for, their memory, their errors, and the end of their transaction.
#include "basics/WithoutThrowing.h"
#include "Strata/Base.h"
#include "basics/HeldMemory.h"
#include "basics/MemoryLimits.h"
#include "basics/Values.h"
#include "live/ChangeLog.h"
#include "models/Definitions.h"
#include "records/Cache.h"
#include "records/Database.h"
#include "records/Environment.h"
#include "records/SavedWork.h"
#include "storage/Store.h"

#include "models/ParentPaths.h"
#include "records/EnvParts.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <functional>
#include <iterator>
#include <memory>
#include <new>
#include <numeric>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Strata::Core
{

	FEnv::FEnv(FDatabase* Database)
		: FEnv(Database, Database->ModelRegistry)
	{
	}

	FEnv::FEnv(FDatabase* Database, std::shared_ptr<FRegistry> Classes)
		: OwningDatabase(Database), ModelRegistry(std::move(Classes)), Caches(ModelRegistry->AllModels().size()), Transaction(Database, ModelRegistry.get())
	{
		OwningDatabase->NoteEnvironmentOpened();
		std::vector<st_cache*>& Faces = Caches.ForApps();
		for (st_env* Face : {&Abi, &SudoAbi})
		{
			Face->caches = Faces.data();
			Face->ncaches = NumberAs<uint32_t>(Faces.size());
			Face->main = &Abi;
		}
		// Everything an environment holds for its records' texts, lists and answers is taken here, so nothing is held uncounted
		// (S6, 526): asked by the block, as a check beside each text would miss the block a small one begins.
		Arena.BeforeMore = [this](size_t More)
		{ CheckMemory(More); };
		SetWho(FPrincipal{});
	}

	void FEnv::SetWho(const FPrincipal& Principal) noexcept
	{
		Who = Principal;
		bAsSystem = Who.bSystem;
		Abi.uid = SudoAbi.uid = Who.Uid;
		Abi.flags = Who.bSystem ? uint32_t{ST_ENV_SU} : 0;
		SudoAbi.flags = ST_ENV_SU;
	}

	FEnv::~FEnv()
	{
		WithoutThrowing("the work of an environment that goes could not be taken back, its connection is dropped", [this]
		{ Rollback(); });
		for (auto& [Name, Service] : Services)
		{
			if (Service.second != nullptr) // untested (always so): an app built with the SDK always says how; one written in C may not
			{
				WithoutThrowing("what an app kept with an environment could not be let go of", [&Service]
				{ Service.second(Service.first); });
			}
		}
		OwningDatabase->NoteEnvironmentClosed();
	}

	void IStore::SearchRead(const std::string& Table, const std::vector<FStoreTerm>& Terms, const FStorePage& Page, const std::vector<std::string>& ColumnList,
	                        std::vector<st_id>& Ids, std::vector<std::vector<FVal>>& Rows)
	{
		Ids = Search(Table, Terms, Page);
		Rows = ColumnList.empty() ? std::vector<std::vector<FVal>>(Ids.size()) : Read(Table, Ids, ColumnList);
		if (Page.Held && !Ids.empty())
		{
			Page.Held(std::transform_reduce(Rows.begin(), Rows.end(), Ids.size() * sizeof(st_id), std::plus<>(), &BytesOf));
		}
	}

	size_t FEnv::MemoryUsed() const noexcept
	{
		return Arena.Total + Caches.Bytes() + Outdated.Bytes();
	}

	void FEnv::CheckMemory(size_t More)
	{
		const size_t Limit = GMemoryLimit.load(std::memory_order_relaxed);
		// So written that a request near the largest number cannot wrap round to a small one and pass
		if ((Limit != 0U) && (More > Limit || MemoryUsed() > Limit - More)) // untested (> as >=): to the byte, either way is a limit
		{
			throw FError("this work would hold more than " + std::to_string(Limit / (size_t{1024} * 1024)) +
			             " MB of records in memory; go through them a batch at a time (ForEachBatch), ask the database for totals (ReadGroup), or raise the limit");
		}
		Share.Hold(MemoryUsed() + More);
		FHeldMemory::Check();
	}

	void ParentListChanged(FEnv* Env, const FField& Link, const FVal& Value)
	{
		if (Link.Type == ST_F_MANY2ONE && !Link.Watchers.empty() && !Value.IsNull()) // untested: a parent more only has a question asked again
		{
			RequirePointed(Env).NoteTouched(Link.LinkedModel, Detail::ListOf(&Value.IntValue, 1));
		}
		Invalidate(Env, Link.Watchers);
	}

	void MoveInTree(FEnv* Env, const FModelClass* InModel, const std::vector<st_id>& Ids, st_id Parent)
	{
		const FModelClass& Model = RequirePointed(InModel);
		// access: none, the paths are the host's to keep; who may change the parent was asked before
		KeepTreeStill(RequirePointed(Env).Store(), Model); // before the rows: a move that holds the tree may need them (408)
		const std::unordered_map<st_id, std::string> Moved = MoveParentPaths(RequirePointed(Env).StoreToChange(&Model, Ids), Model, Ids, Parent, CountedPage(Env).Held);
		FCache* const Cache = RequirePointed(Env).Caches.Find(&Model);
		for (const auto& [Id, Path] : Moved)
		{
			const auto Found = RequirePointed(Cache).RowOf.find(Id); // the records moved were read, so the model has a cache
			if (Found != RequirePointed(Cache).RowOf.end())
			{
				RequirePointed(Cache).Set(Found->second, NumberAs<uint32_t>(Model.ParentPathSlot), FVal::OfStr(Path));
			}
		}
	}

	// Records made together (CreateMany) are all there or none: nothing, an app's create or the host's own code, ends the work
	// in the middle of them, which would save some and leave the rest on a connection that may be somebody else's by then (319).
	void FEnv::RequireNotMakingTogether() const
	{
		if (CreatedInBatch != nullptr)
		{
			throw FError("CreateMany makes all of its records or none: the work is committed or taken back after it, not from inside it");
		}
	}

	FDatetimeValue DatabaseNow(const Strata::FEnv& Env)
	{
		return FDatetimeValue{Owner(Env.Raw())->Store().ClockMicros()};
	}

	void FEnv::RequireUnchanged(const FModelClass* Model, const std::vector<st_id>& Ids)
	{
		FCache* const Cache = Caches.Find(Model);
		if (Cache == nullptr)
		{
			return; // nothing of the model was read here
		}
		std::vector<st_id> Read;
		std::vector<int64_t> Stamps;
		std::vector<uint32_t> Rows;
		for (const st_id Id : Ids)
		{
			const auto Row = Cache->RowOf.find(Id);
			if (Row != Cache->RowOf.end() && Cache->Stamps.at(Row->second) > 0)
			{
				Read.push_back(Id);
				Stamps.push_back(Cache->Stamps.at(Row->second));
				Rows.push_back(Row->second); // untested: a row not marked kept is asked again, and found this transaction's own
			}
		}
		if (Read.empty()) // untested: it only spares asking the database about no rows
		{
			return;
		}
		// access: the rows of records this environment has read, which it is about to change
		if (!Store().LockUnchanged(Model->Table, Read, Stamps).empty())
		{
			StaleSince = std::min(StaleSince.value_or(UINT32_MAX), Transaction.LatestSavepoint());
			throw FStoreRefusal("40001", "");
		}
		for (const uint32_t Row : Rows)
		{
			Cache->Stamps.at(Row) = FCache::StampKept; // untested: a row not marked kept is asked again, and found this transaction's own
		}
	}

	// Ends the transaction so that what it changed stays, and what was asked for is not done a second time. Called once nothing waits
	// to be written any more.
	void FEnv::KeepForGood()
	{
		const bool bHasChanges = Changed != ChangedBefore;
		const bool bKeepsSomething = bHasChanges || std::ranges::any_of(AskedOn, &FAskedOn::bSettles);
		for (const FAskedOn& One : AskedOn)
		{
			if (bHasChanges || One.bSettles) // else nothing was done that should not be done again
			{                                // access: a new stamp and nothing else, for records that were kept to this transaction as it began
				Store().RenewStamps(One.Model->Table, One.Ids, One.Stamps);
			}
		}
		try
		{
			Transaction.End(true);
		}
		catch (const FStoreRefusal&)
		{ // the database says that nothing is kept
			throw;
		}
		catch (...)
		{ // untested: the connection broke between the commit and its answer, so that it may have been kept: it is not done again
			if (bKeepsSomething)
			{
				FWholeWork::NoteSaved();
			}
			throw;
		}
		if (bKeepsSomething)
		{
			FWholeWork::NoteSaved();
		}
		std::erase_if(AskedOn, [&](const FAskedOn& One)
		{ return bHasChanges || One.bSettles; });
		if (bHasChanges)
		{
			ChangedBefore = Changed;
			bHasKept = true;
		}
		if (SaveId.UsedAfter)
		{ // it is the id of a record that stays, whatever is taken back later
			SaveId = {};
		}
	}

	void FEnv::Commit()
	{
		RequireNotMakingTogether();
		if (bDraft)
		{ // a record that is not a real one, made for the time of an answer, would stay in the table
			throw FError("a form being filled in saves nothing: its onchange methods cannot commit");
		}
		if (HasOtherClasses() || (FWholeWork::IsWithOtherClasses() && !Transaction.GoesOnWithAnyClasses()))
		{ // an app caught that, here or in another environment of the same work, and went on
			throw FError(std::string(OtherClassesWords()));
		}
		Transaction.RequireUnshared();
		Flush(this); // if a value cannot be worked out, nothing is committed and the transaction stays open
		TellNamedFollowers(this);
		RequireInputsUnchanged(this);
		if (StaleSince)
		{ // the clash was caught and the work went on: it is refused as a clash all the same, so that it is done again (758)
			throw FStoreRefusal("40001", "");
		}
		const bool bAccess = Access.TakeWritten();
		Changes.ForgetMade();
		try
		{
			KeepForGood();
		}
		catch (...)
		{                                       // only PostgreSQL refuses a commit (a row that waited, a lost connection), and is asked only what memory never reaches
			AfterCommit.LetBytesStay();         // untested: as said above
			Live::Changes().NoteSaver(Who.Uid); // untested: as said above; it may have been kept all the same: what they read next is asked of the main database
			Forget();                           // untested: as said above
			throw;                              // untested: as said above
		}
		InputsRead.Forget();
		Access.AskAgain(); // anybody may have moved a record out of the user's reach since, or into it
		// The rows are no longer kept to this environment: what it holds of them is a copy anybody may have changed since,
		// and is read again when it is next needed.
		for (const auto& Cache : Caches)
		{
			if (Cache)
			{
				Cache->ForgetValues();
			}
		}
		if (bAccess)
		{ // every user's access is worked out again, from what is stored now
			OwningDatabase->Access.NoteChange();
		}
		AfterCommit.Run(OwningDatabase, Who.Uid);
	}

	void FEnv::KeepAskedOn()
	{
		for (const FAskedOn& One : AskedOn)
		{ // access: the records the request was asked on, as they were kept to the transaction before
			if (!Store().LockUnchanged(One.Model->Table, One.Ids, One.Stamps).empty())
			{
				throw FStoreRefusal("40001", "");
			}
		}
	}

	void FEnv::Rollback()
	{
		RequireNotMakingTogether(); // never so when the environment goes: CreateMany ends before
		StaleSince.reset();
		ForgetWork();
		KeptOut.ForgetSince(0); // untested: a form's answer has taken it all back; only one whose connection was lost leaves any
		Changes.ForgetMade();   // untested: what it made is gone, and their ids are never given again: only memory is freed
		Named.ForgetSince(0);
		AfterCommit.Forget();
		InputsRead.Forget();
		ChangedBefore = Changed;
		SaveId.UsedAfter.reset(); // the record that had it is gone, and the next one gets it
		const bool bChanged = Transaction.IsOpen();
		const bool bAccess = Access.TakeWritten(); // the change to the access tables is gone with the rest: Forget() asks again
		Transaction.End(false);
		if (bAccess) // untested (always so): it tells the others to ask again, which they then do to the same end
		{            // a store that lets others read what is not committed (the one in memory) may have shown it to them
			OwningDatabase->Access.NoteChange();
		}
		if (bChanged) // untested (always so): forgets what is as stored
		{
			Forget();
		}
	}

	uint32_t FEnv::Savepoint()
	{
		Flush(this);             // so that going back to the savepoint leaves nothing half worked out
		if (Changes.IsWaiting()) // untested: only while a value is worked out; going back would forget them, and nobody would ever be told
		{
			TellOfChanges(this);
		}
		if (CreatedInBatch != nullptr && CreatedInBatch->bInOneGo)
		{
			CreatedInBatch->NoteStep();
			return Transaction.MarkStep();
		}
		return Transaction.SetSavepoint();
	}

	void FEnv::SavepointEnd(uint32_t Savepoint, bool bKeep, bool bGoesOn)
	{
		const bool bStepOnly = Transaction.IsStepOnly(Savepoint);
		const std::string Name = Transaction.CloseSavepoint(Savepoint);
		if (bStepOnly)
		{
			EndStep(bKeep);
			return;
		}
		if (bKeep)
		{
			try
			{
				Flush(this);               // what still waits came from the step that ends here: refused now, the step is taken back as a whole
				Transaction.Release(Name); // untested: a savepoint left set costs the database a little until the transaction ends
				return;
			}
			catch (...)
			{
				// when this fails too the transaction itself is lost; the caller learns the first reason
				WithoutThrowing("taking a step back", [&]
				{ TakeBackTo(Savepoint, Name, bGoesOn); });
				throw;
			}
		}
		TakeBackTo(Savepoint, Name, bGoesOn);
	}

	// The end of a step the database was not told of. One that fails cannot be taken back alone: what is in memory of it goes, and
	// whoever makes these records together takes back all of them and makes them anew (ApiCreateMany).
	void FEnv::EndStep(bool bKeep)
	{
		FMadeTogether& Together = RequirePointed(CreatedInBatch);
		if (bKeep)
		{
			try
			{
				Flush(this);
				return;
			}
			catch (...)
			{
				Together.NoteFailedStep();
				ForgetWork();
				Forget();
				throw;
			}
		}
		Together.NoteFailedStep();
		ForgetWork();
		Forget();
	}

	void FEnv::SavepointGiveUp(uint32_t Savepoint) noexcept
	{
		WithoutThrowing("taking a step back", [&]
		{ SavepointEnd(Savepoint, false); });
	}

	// review: a clash inside a step of an app's own is over once that step is taken back: the app was told, and what it reads from
	// there on is read anew. One inside a step the host set for itself (a create, a write of several) is still there after it, as
	// whoever caught it may go on from the old copy: then the commit is refused, and the work is done again from its beginning.
	void FEnv::TakeBackTo(uint32_t Savepoint, const std::string& Name, bool bGoesOn)
	{
		Transaction.RollbackTo(Name);
		if (Access.IsWritten()) // untested (always so): as in Rollback
		{
			Access.Forget(); // it may have been worked out from what was just taken back
			OwningDatabase->Access.NoteChange();
		}
		if (CreatedInBatch != nullptr)
		{
			CreatedInBatch->ForgetSince(Savepoint);
		}
		KeptOut.ForgetSince(Savepoint);
		Named.ForgetSince(Savepoint);
		const bool bFoundStale = StaleSince && *StaleSince >= Savepoint;
		if (bFoundStale)
		{
			StaleSince = bGoesOn ? std::nullopt : std::optional<uint32_t>(Savepoint - 1);
		}
		if (SaveId.UsedAfter >= Savepoint)
		{ // the record that had it is gone, and the next one gets it
			SaveId.UsedAfter.reset();
		}
		AfterCommit.TakeBackBytesSince(Savepoint);
		ForgetWork();
		Forget(bFoundStale && bGoesOn ? 0 : Savepoint); // else what was read before the step is still what is gone on from (623)
		Transaction.Release(Name);
	}

	void FEnv::ForgetWork() noexcept
	{
		Outdated.Forget();
		Changes.Forget();
		Computed.Forget();
	}

	void FEnv::Forget(uint32_t ReadBefore)
	{
		Transaction.ForgetThere(); // untested: a link to one that is gone after all is refused all the same, by the database at the commit
		Access.AskAgain();         // untested: the plan is settled anew after such an end, which asks again as well (a change taken back hides again: AccessTests, B2)
		Access.ForgetOwnSettings();
		DefaultCompany = 0;
		InputsRead.ForgetKept(); // going back to a savepoint lets go of the rows taken since
		for (const auto& Cache : Caches)
		{
			if (Cache)
			{
				Cache->ForgetValues(ReadBefore);
			}
		}
	}

	const st_blob* FEnv::Blob(std::string_view Text)
	{
		auto* Pointer = static_cast<st_blob*>(Arena.Alloc(offsetof(st_blob, data) + Text.size() + 1));
		Pointer->len = NumberAs<uint32_t>(Text.size());
		*std::ranges::copy(Text, std::data(Pointer->data)).out = 0; // untested (without the zero): for an app in C; whoever reads it is given its length, and new memory is mostly zero
		return Pointer;
	}

	void FEnv::SetError(std::string_view MessageText, uint32_t KindLetter) noexcept
	{
		// An app that is given no memory (ApiAlloc) can say no more than that: here it is known why.
		if (const char* const Why = MessageText == Detail::WordsOf(std::bad_alloc()) ? FHeldMemory::Refusal() : nullptr)
		{
			MessageText = Why;
		}
		try
		{
			Error.assign(MessageText);
		}
		catch (const std::exception&)
		{ // review: let go of here it would end the whole server, as the host functions that note an error for an app may throw nothing (835)
			Error.clear();
			Error.assign("out of memory"); // so short that it is kept in the text itself
		}
		if (IsClash(MessageText)) // asks for no memory either
		{
			bClashed = true; // and stays, whatever error comes after
		}
		bOtherClasses = bOtherClasses || IsOtherClasses(MessageText); // as above
		// To an app it was memory that ran out, a fault; it is told why, as of any refusal.
		const bool bRefusal = IsMemoryRefusal(MessageText);
		Abi.error = !bRefusal && KindLetter >= ST_ERROR_REFUSAL && KindLetter <= ST_ERROR_MISSING ? KindLetter : uint32_t{ST_ERROR_REFUSAL}; // untested (always so): a kind this host does not know, from an app built for a later one, is thrown as a refusal all the same
	}

	void FEnv::Fail(const std::exception& Problem) noexcept
	{
		SetError(Detail::WordsOf(Problem), Detail::KindOf(&Problem));
	}

	void FEnv::Rethrow()
	{
		const uint32_t KindLetter = Abi.error;
		Abi.error = 0; // untested: whoever catches it through the SDK has it cleared there as well (clear_error)
		Detail::Throw(KindLetter, Error);
	}

	st_rs FEnv::Rows(FCache* Cache, const std::vector<uint32_t>& Rows)
	{
		return st_rs{.cache = &Cache->Abi, .rows = Arena.KeepCopy<uint32_t>(Rows).data(), .n = NumberAs<uint32_t>(Rows.size()), .reserved = 0};
	}

	std::vector<FStoreTerm> StoreTerms(FModelClass* Model, const st_domain& Domain)
	{
		return SearchTerms(nullptr, Model, Domain);
	}

	void Flush(FEnv* Env)
	{
		WriteComputed(Env);
		while (const std::optional<FOutdatedValues::FWaiting> Next = Env->Outdated.TakeNext())
		{
			Recompute(Env, Env->ModelRegistry->ModelAt(Next->Model), Next->Slot, Next->Ids);
		}
		// Not while a value is being worked out, by a method that searches: whoever is told would read that value as empty. They
		// are told once it is there, by the next search or the commit.
		if (Env->Changes.IsWaiting() && !Env->Running.IsAny())
		{
			TellOfChanges(Env);
		}
	}

	st_rs DraftCreate(FEnv* Env, st_rs Model, st_vals* Values)
	{
		const FModelClass* Class = CacheOf(Model.cache)->ModelClass;
		const st_chain& Chain = Class->Chains.Of(Base::Create.Numbers().Method);
		st_call Call{.env = RequirePointed(Env).Raw(), .self = Model, .chain = &Chain, .pos = Chain.len - 1, .method = Base::Create.Numbers().Method}; // the last of the chain is the framework's own
		return BaseCreate(&Call, Values);
	}

	bool DraftWrite(FEnv* Env, st_rs Records, st_vals* Values)
	{
		const FModelClass* Class = CacheOf(Records.cache)->ModelClass;
		const st_chain& Chain = Class->Chains.Of(Base::Write.Numbers().Method);
		st_call Call{.env = RequirePointed(Env).Raw(), .self = Records, .chain = &Chain, .pos = Chain.len - 1, .method = Base::Write.Numbers().Method};
		return BaseWrite(&Call, Values) != 0;
	}

	void AddRecordMethods(FModelDef& ModelDef)
	{
		ModelDef.Methods.push_back({.Method = Base::Create.Numbers().Method, .FunctionPointer = Detail::AddressOfFunction(&BaseCreate), .Thunk = &Detail::TThunk<FRecordset, FVals>::FunctionPointer});
		ModelDef.Methods.push_back({.Method = Base::Write.Numbers().Method, .FunctionPointer = Detail::AddressOfFunction(&BaseWrite), .Thunk = &Detail::TThunk<bool, FVals>::FunctionPointer});
		ModelDef.Methods.push_back({.Method = Base::Unlink.Numbers().Method, .FunctionPointer = Detail::AddressOfFunction(&BaseUnlink), .Thunk = &Detail::TThunk<bool>::FunctionPointer});
		ModelDef.Methods.push_back({.Method = Base::Unlink.Numbers().Method, .FunctionPointer = Detail::AddressOfFunction(&FirstUnlink), .Thunk = &Detail::TThunk<bool>::FunctionPointer, .bFirst = true});
		ModelDef.Methods.push_back({.Method = Base::Search.Numbers().Method, .FunctionPointer = Detail::AddressOfFunction(&BaseSearch), .Thunk = &Detail::TThunk<FRecordset, FDomain>::FunctionPointer});
		ModelDef.Methods.push_back({.Method = Base::SearchCount.Numbers().Method, .FunctionPointer = Detail::AddressOfFunction(&BaseSearchCount), .Thunk = &Detail::TThunk<int64_t, FDomain>::FunctionPointer});
		ModelDef.Methods.push_back({.Method = Base::DisplayName.Numbers().Method, .FunctionPointer = Detail::AddressOfFunction(&BaseDisplayName), .Thunk = &Detail::TThunk<std::string_view>::FunctionPointer});
		ModelDef.Methods.push_back({.Method = Base::DefaultToday.Numbers().Method, .FunctionPointer = Detail::AddressOfFunction(&BaseDefaultToday), .Thunk = &Detail::TThunk<FValue>::FunctionPointer});
		ModelDef.Methods.push_back({.Method = Base::DefaultNow.Numbers().Method, .FunctionPointer = Detail::AddressOfFunction(&BaseDefaultNow), .Thunk = &Detail::TThunk<FValue>::FunctionPointer});
		ModelDef.Methods.push_back({.Method = Base::DefaultCompany.Numbers().Method, .FunctionPointer = Detail::AddressOfFunction(&BaseDefaultCompany), .Thunk = &Detail::TThunk<FValue>::FunctionPointer});
		for (const auto& Own : ModelDef.Methods) // as an app's: else nobody who asks by name finds them, such as a field for its default
		{
			if (!DeclareMethod(Own.Method))
			{
				throw FFault("a method every model has is already declared with a different signature"); // untested: base is declared before all apps
			}
		}
	}

} // namespace Strata::Core
