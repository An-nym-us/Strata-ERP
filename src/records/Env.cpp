// Environments: who they work for, their memory, their errors, and the end of their transaction.
#include "basics/Text.h"
#include "basics/Texts.h"
#include "records/Database.h"
#include "records/Environment.h"

#include "models/ParentPaths.h"
#include "records/EnvParts.h"

#include <algorithm>
#include <limits>
#include <cstdio>
#include <cstring>
#include <optional>

namespace Strata::Core
{

	FEnv::FEnv(FDatabase* Database)
		: FEnv(Database, Database->ModelRegistry)
	{
	}

	FEnv::FEnv(FDatabase* Database, std::shared_ptr<FRegistry> Classes)
		: OwningDatabase(Database), ModelRegistry(std::move(Classes)), Caches(ModelRegistry->AllModels().size()), Transaction(Database)
	{
		OwningDatabase->NoteEnvironmentOpened();
		std::vector<st_cache*>& Faces = Caches.ForApps();
		for (st_env* Face : {&Abi, &SudoAbi})
		{
			Face->caches = Faces.data();
			Face->ncaches = static_cast<uint32_t>(Faces.size());
			Face->main = &Abi;
		}
		SetWho(FPrincipal{});
	}

	void FEnv::SetWho(const FPrincipal& Principal)
	{
		Who = Principal;
		bAsSystem = Who.bSystem;
		Abi.uid = SudoAbi.uid = Who.Uid;
		Abi.flags = Who.bSystem ? ST_ENV_SU : 0;
		SudoAbi.flags = ST_ENV_SU;
	}

	FEnv::~FEnv()
	{
		Rollback();
		for (auto& [Name, Service] : Services)
		{
			if (Service.second) // untested (always so): an app built with the SDK always says how; one written in C may not
			{
				Service.second(Service.first);
			}
		}
		OwningDatabase->NoteEnvironmentClosed();
	}

	// The memory limit STRATA_MEMORY_MB sets when the program starts: a whole number of megabytes. Not set, 0 or not such a
	// number: none, and the last is said.
	// untested: read once when the program starts, before any test can set it
	static size_t StartingLimit()
	{
		const std::string Given = EnvironmentValue("STRATA_MEMORY_MB");
		const std::optional<int64_t> Megabytes = WholeNumber(Trimmed(Given));
		if (Megabytes && *Megabytes >= 0 && static_cast<uint64_t>(*Megabytes) <= (std::numeric_limits<size_t>::max() >> 20))
		{
			return static_cast<size_t>(*Megabytes) << 20;
		}
		if (!Given.empty())
		{
			std::fprintf(stderr, "strata: STRATA_MEMORY_MB is not a whole number of megabytes: memory is not limited\n");
		}
		return 0;
	}

	std::atomic<size_t> GMemoryLimit{StartingLimit()};

	void IStore::SearchRead(const std::string& Table, const std::vector<FStoreTerm>& Terms, const FStorePage& Page, const std::vector<std::string>& ColumnList,
	                        std::vector<st_id>& Ids, std::vector<std::vector<FVal>>& Rows)
	{
		Ids = Search(Table, Terms, Page);
		Rows = ColumnList.empty() ? std::vector<std::vector<FVal>>(Ids.size()) : Read(Table, Ids, ColumnList);
	}

	size_t FEnv::MemoryUsed() const
	{
		return Arena.Total + Caches.Bytes();
	}

	void FEnv::CheckMemory(size_t More) const
	{
		const size_t Limit = GMemoryLimit.load(std::memory_order_relaxed);
		// So written that a request near the largest number cannot wrap round to a small one and pass
		if (Limit && (More > Limit || MemoryUsed() > Limit - More)) // untested (> as >=): to the byte, either way is a limit
		{
			throw FError("this work would hold more than " + std::to_string(Limit / (size_t(1024) * 1024)) +
			             " MB of records in memory; go through them a batch at a time (ForEachBatch), ask the database for totals (ReadGroup), or raise the limit");
		}
	}

	void ParentListChanged(FEnv* Env, const FField& Link, const FVal& Value)
	{
		if (Link.Type == ST_F_MANY2ONE && !Link.Watchers.empty() && !Value.IsNull()) // untested: a parent more only has a question asked again
		{
			Env->NoteTouched(Link.LinkedModel, std::span(&Value.IntValue, 1));
		}
		Invalidate(Env, Link.Watchers);
	}

	void MoveInTree(FEnv* Env, FModelClass* Model, const std::vector<st_id>& Ids, st_id Parent)
	{
		// access: none, the paths are the host's to keep; who may change the parent was asked before
		const std::vector<std::pair<st_id, std::string>> Moved = MoveParentPaths(Env->StoreToChange(Model, Ids), *Model, Ids, Parent);
		FCache* Cache = Env->Caches.Find(Model);
		for (const auto& [Id, Path] : Moved)
		{
			const auto Found = Cache->RowOf.find(Id); // the records moved were read, so the model has a cache
			if (Found != Cache->RowOf.end())
			{
				Cache->Set(Found->second, static_cast<uint32_t>(Model->ParentPathSlot), FVal::OfStr(Path));
			}
		}
	}

	// Records made together (CreateMany) are all there or none: nothing, an app's create or the host's own code, ends the work
	// in the middle of them, which would save some and leave the rest on a connection that may be somebody else's by then (319).
	void FEnv::RequireNotMakingTogether() const
	{
		if (CreatedInBatch)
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
		if (!Cache)
		{
			return; // nothing of the model was read here
		}
		std::vector<st_id> Read;
		std::vector<int64_t> Stamps;
		std::vector<uint32_t> Rows;
		for (const st_id Id : Ids)
		{
			const auto Row = Cache->RowOf.find(Id);
			if (Row != Cache->RowOf.end() && Cache->Stamps[Row->second] > 0)
			{
				Read.push_back(Id);
				Stamps.push_back(Cache->Stamps[Row->second]);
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
			throw FStoreRefusal("40001", "");
		}
		for (const uint32_t Row : Rows)
		{
			Cache->Stamps[Row] = FCache::StampKept; // untested: a row not marked kept is asked again, and found this transaction's own
		}
	}

	void FEnv::Commit()
	{
		RequireNotMakingTogether();
		Transaction.RequireUnshared();
		Flush(this); // if a value cannot be worked out, nothing is committed and the transaction stays open
		const bool bAccess = Access.TakeWritten();
		Changes.ForgetMade();
		try
		{
			Transaction.End(true);
		}
		catch (...)
		{                               // only PostgreSQL refuses a commit (a row that waited, a lost connection), and is asked only what memory never reaches
			AfterCommit.LetBytesStay(); // untested: as said above
			Forget();                   // untested: as said above
			throw;                      // untested: as said above
		}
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

	void FEnv::Rollback()
	{
		RequireNotMakingTogether(); // never so when the environment goes: CreateMany ends before
		ForgetWork();
		Changes.ForgetMade(); // untested: what it made is gone, and their ids are never given again: only memory is freed
		AfterCommit.Forget();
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
		Flush(this); // so that going back to the savepoint leaves nothing half worked out
		return Transaction.SetSavepoint();
	}

	void FEnv::SavepointEnd(uint32_t Count, bool bKeep)
	{
		const std::string Name = Transaction.CloseSavepoint(Count);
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
				try
				{
					TakeBackTo(Count, Name);
				}
				catch (const std::exception&)
				{ // the transaction itself is lost; the caller learns the first reason
				}
				throw;
			}
		}
		TakeBackTo(Count, Name);
	}

	void FEnv::TakeBackTo(uint32_t Count, const std::string& Name)
	{
		Transaction.RollbackTo(Name);
		if (Access.IsWritten()) // untested (always so): as in Rollback
		{
			Access.Forget(); // it may have been worked out from what was just taken back
			OwningDatabase->Access.NoteChange();
		}
		if (CreatedInBatch)
		{
			CreatedInBatch->ForgetSince(Count);
		}
		AfterCommit.TakeBackBytesSince(Count);
		ForgetWork();
		Forget();
		Transaction.Release(Name);
	}

	void FEnv::ForgetWork()
	{
		Outdated.Forget();
		Changes.Forget();
		Computed.Forget();
	}

	void FEnv::Forget()
	{
		Transaction.ForgetThere(); // untested: a link to one that is gone after all is refused all the same, by the database at the commit
		Access.AskAgain();         // untested: the plan is settled anew after such an end, which asks again as well (a change taken back hides again: AccessTests, B2)
		Access.ForgetOwnSettings();
		DefaultCompany = 0;
		for (auto& Cache : Caches)
		{
			if (Cache)
			{
				Cache->ForgetValues();
			}
		}
	}

	const st_blob* FEnv::Blob(std::string_view Text)
	{
		// A text loaded, computed or kept counts towards the limit (S6): asked when it is a megabyte itself or takes what is
		// held past another one, so that most texts cost no more than a division.
		constexpr size_t Step = size_t(1) << 20;
		if (Text.size() >= Step || (Arena.Total + Text.size()) / Step != Arena.Total / Step)
		{
			CheckMemory(Text.size());
		}
		auto* Pointer = static_cast<st_blob*>(Arena.Alloc(offsetof(st_blob, data) + Text.size() + 1));
		Pointer->len = static_cast<uint32_t>(Text.size());
		std::memcpy(Pointer->data, Text.data(), Text.size());
		Pointer->data[Text.size()] = 0; // untested: for an app in C; whoever reads it is given its length, and new memory is mostly zero
		return Pointer;
	}

	void FEnv::SetError(std::string_view MessageText, uint32_t KindLetter) noexcept
	{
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
		Abi.error = KindLetter >= ST_ERROR_REFUSAL && KindLetter <= ST_ERROR_MISSING ? KindLetter : ST_ERROR_REFUSAL; // untested (always so): a kind this host does not know, from an app built for a later one, is thrown as a refusal all the same
	}

	void FEnv::Fail(const std::exception& Problem) noexcept
	{
		SetError(Problem.what(), Detail::KindOf(&Problem));
	}

	void FEnv::Rethrow()
	{
		const uint32_t KindLetter = Abi.error;
		Abi.error = 0; // untested: whoever catches it through the SDK has it cleared there as well (clear_error)
		Detail::Throw(KindLetter, Error);
	}

	st_rs FEnv::Rows(FCache* Cache, const std::vector<uint32_t>& Rows)
	{
		auto* Pointer = static_cast<uint32_t*>(Arena.Alloc(sizeof(uint32_t) * (Rows.size() ? Rows.size() : 1)));
		std::copy(Rows.begin(), Rows.end(), Pointer);
		return st_rs{&Cache->Abi, Pointer, static_cast<uint32_t>(Rows.size()), 0};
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
		if (Env->Changes.IsWaiting())
		{
			TellOfChanges(Env);
		}
	}

	st_rs DraftCreate(FEnv* Env, st_rs Model, st_vals* Values)
	{
		const FModelClass* Class = CacheOf(Model.cache)->ModelClass;
		const st_chain& Chain = Class->Chains.Of(Base::Create.Id);
		st_call Call{Env->Raw(), Model, &Chain, Chain.len - 1, Base::Create.Id}; // the last of the chain is the framework's own
		return BaseCreate(&Call, Values);
	}

	bool DraftWrite(FEnv* Env, st_rs Records, st_vals* Values)
	{
		const FModelClass* Class = CacheOf(Records.cache)->ModelClass;
		const st_chain& Chain = Class->Chains.Of(Base::Write.Id);
		st_call Call{Env->Raw(), Records, &Chain, Chain.len - 1, Base::Write.Id};
		return BaseWrite(&Call, Values) != 0;
	}

	void AddRecordMethods(FModelDef& ModelDef)
	{
		ModelDef.Methods.push_back({Base::Create.Id, reinterpret_cast<void*>(&BaseCreate), &Detail::TThunk<FRecordset, FVals>::FunctionPointer});
		ModelDef.Methods.push_back({Base::Write.Id, reinterpret_cast<void*>(&BaseWrite), &Detail::TThunk<bool, FVals>::FunctionPointer});
		ModelDef.Methods.push_back({Base::Unlink.Id, reinterpret_cast<void*>(&BaseUnlink), &Detail::TThunk<bool>::FunctionPointer});
		ModelDef.Methods.push_back({Base::Search.Id, reinterpret_cast<void*>(&BaseSearch), &Detail::TThunk<FRecordset, FDomain>::FunctionPointer});
		ModelDef.Methods.push_back({Base::SearchCount.Id, reinterpret_cast<void*>(&BaseSearchCount), &Detail::TThunk<int64_t, FDomain>::FunctionPointer});
		ModelDef.Methods.push_back({Base::DisplayName.Id, reinterpret_cast<void*>(&BaseDisplayName), &Detail::TThunk<std::string_view>::FunctionPointer});
		ModelDef.Methods.push_back({Base::DefaultToday.Id, reinterpret_cast<void*>(&BaseDefaultToday), &Detail::TThunk<FValue>::FunctionPointer});
		ModelDef.Methods.push_back({Base::DefaultNow.Id, reinterpret_cast<void*>(&BaseDefaultNow), &Detail::TThunk<FValue>::FunctionPointer});
		ModelDef.Methods.push_back({Base::DefaultCompany.Id, reinterpret_cast<void*>(&BaseDefaultCompany), &Detail::TThunk<FValue>::FunctionPointer});
	}

} // namespace Strata::Core
