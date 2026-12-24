// The host functions an app calls on an environment (the st_host_api table). Those for groups of records are in EnvGroup.cpp,
// those that work on many records or for another user in EnvBatch.cpp.
#include "access/Access.h"
#include "basics/Texts.h"
#include "records/Database.h"

#include "records/EnvParts.h"

#include <algorithm>
#include <chrono>
#include <optional>

namespace Strata::Core
{

	namespace
	{

		st_cache* STRATA_CALL ApiEnvCache(st_env* RawEnv, st_name Model)
		{
			const FEntry Env = Enter(RawEnv);
			FModelClass* ModelClass = Env->ModelRegistry->Get(Model);
			if (!ModelClass)
			{
				Env->SetError("there is no model '" + NameToText(Model) + "' (is the app that defines it installed?)");
				return nullptr;
			}
			return &Env->Cache(ModelClass)->Abi;
		}

		st_rs STRATA_CALL ApiBrowse(st_env* Env, st_cache* Cache, const st_id* Ids, uint32_t Count)
		{
			const FEntry Host = Enter(Env);
			try
			{
				return Browse(Host, CacheOf(Cache), Ids, Count);
			}
			catch (const std::exception& Exception)
			{
				Host->Fail(Exception);
			}
			return st_rs{};
		}

		// A record and a field an app names by their places are there: an app is trusted code, but a wrong place would read or
		// write memory that is not the record's (273). Two comparisons; a place of none is not asked about.
		bool IsPlace(const FCache* Cache, uint32_t Row, uint32_t Slot)
		{
			return Row < Cache->Ids.size() && Slot < Cache->ModelClass->Fields.size();
		}
		const char* const NoPlace = "an app named a record or a field that is not there";
		void RequirePlace(const FCache* Cache, uint32_t Row, uint32_t Slot)
		{
			if (!IsPlace(Cache, Row, Slot))
			{
				throw FError(NoPlace);
			}
		}

		int STRATA_CALL ApiCellGet(st_env* RawEnv, st_cache* RawCache, uint32_t Row, uint32_t Slot, st_value* Out)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				FCache* Cache = CacheOf(RawCache);
				RequirePlace(Cache, Row, Slot);
				RequireDeclared(Env, Cache, Slot);
				if (!CellGet(Env, Cache, Row, Slot, Out))
				{
					return 0;
				}
				const FField& Field = Cache->ModelClass->Fields[Slot];
				if (Out->type != ST_IDS || Out->len == 0 || !IsMany(Field.Type) || !Field.LinkedModel)
				{
					return 1;
				}
				// a list read as ids shows what following it shows (ReadLinked)
				if (RulesMayHideRecords(Env, Field.LinkedModel)) // untested (always so): of a model without rules, and without archived records, everything is shown: asked for nothing
				{
					const std::vector<st_id> Mine = ShownOf(Env, Field.LinkedModel, std::vector<st_id>(Out->u.ids, Out->u.ids + Out->len));
					auto* Kept = static_cast<st_id*>(Env->Arena.Alloc(std::max<size_t>(Mine.size(), 1) * sizeof(st_id)));
					std::copy(Mine.begin(), Mine.end(), Kept);
					Out->u.ids = Kept;
					Out->len = static_cast<uint32_t>(Mine.size());
				}
				return 1;
			}
			catch (const std::exception& Exception)
			{
				Env->Fail(Exception);
			}
			return 0;
		}

		int STRATA_CALL ApiEnsureLoaded(st_env* RawEnv, st_cache* Cache, uint32_t Slot)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				if (Slot >= CacheOf(Cache)->ModelClass->Fields.size()) // a model's records may be none yet
				{
					throw FError(NoPlace);
				}
				RequireDeclared(Env, CacheOf(Cache), Slot);
				return EnsureLoaded(Env, CacheOf(Cache), Slot) ? 1 : 0;
			}
			catch (const std::exception& Exception)
			{
				Env->Fail(Exception);
			}
			return 0;
		}

		int STRATA_CALL ApiMadeNow(st_env* RawEnv, st_cache* RawCache, uint32_t Row)
		{
			const FCache* Cache = RawCache ? CacheOf(RawCache) : nullptr;
			if (!Cache || !IsPlace(Cache, Row, 0))
			{
				Owner(RawEnv)->SetError(NoPlace);
				return 0;
			}
			return Owner(RawEnv)->Changes.IsMade(Cache->ModelClass->Abi.index, Cache->Ids[Row]) ? 1 : 0;
		}

		int STRATA_CALL ApiValueBefore(st_env* RawEnv, st_cache* RawCache, uint32_t Row, uint32_t Slot, st_value* Out)
		{
			const FEntry Env = Enter(RawEnv);
			FCache* Cache = RawCache ? CacheOf(RawCache) : nullptr;
			if (!Cache || !IsPlace(Cache, Row, Slot))
			{
				Env->SetError(NoPlace);
				return 0;
			}
			if (!Env->Changes.IsTelling())
			{
				Env->SetError("Before() is for a method that is told of changes (AfterChange), while it runs");
				return 0;
			}
			if (const FVal* const Was = Env->Changes.Before(Cache->ModelClass->Abi.index, Slot, Cache->Ids[Row]))
			{
				*Out = Was->View();
				return 1;
			}
			return ApiCellGet(RawEnv, RawCache, Row, Slot, Out); // it has not changed, or nobody follows it
		}

		// The model a link field leads to (one kept on a delegated parent is a copy of the parent's, its model too).
		const FModelClass* LinkedModelOf(const FField& Field)
		{
			return Field.Type == ST_F_MANY2ONE || IsMany(Field.Type) ? Field.LinkedModel : nullptr;
		}

		st_cache* STRATA_CALL ApiLinkedCache(st_env* RawEnv, st_cache* Cache, uint32_t Slot)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				// untested: the SDK passes only a place its Slot() looked up and checked; this keeps a wrong one from reading past
				if (Slot >= CacheOf(Cache)->ModelClass->Fields.size())
				{
					throw FError(NoPlace);
				}
				RequireDeclared(Env, CacheOf(Cache), Slot);
				const FModelClass* Linked = LinkedModelOf(CacheOf(Cache)->ModelClass->Fields[Slot]);
				if (!Linked)
				{
					throw FError("field '" + NameToText(CacheOf(Cache)->ModelClass->Fields[Slot].Name) + "' does not lead to the records of one model");
				}
				return &Env->Cache(const_cast<FModelClass*>(Linked))->Abi;
			}
			catch (const std::exception& Exception)
			{
				Env->Fail(Exception);
			}
			return nullptr;
		}

		st_rs STRATA_CALL ApiRelGet(st_env* RawEnv, st_cache* Cache, uint32_t Row, uint32_t Slot)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				RequirePlace(CacheOf(Cache), Row, Slot);
				RequireDeclared(Env, CacheOf(Cache), Slot);
				return ReadLinked(Env, CacheOf(Cache), Row, Slot);
			}
			catch (const std::exception& Exception)
			{
				Env->Fail(Exception);
			}
			return st_rs{};
		}

		// None when there is no memory left: the app's own code says so (Detail::TakeMemory), nothing is thrown across to it.
		// Memory for an app, from the environment's arena: none past the memory limit or past what the computer has.
		void* STRATA_CALL ApiAlloc(st_env* Env, uint64_t Bytes)
		{
			FEnv* const Owning = Owner(Env);
			try
			{
				Owning->CheckMemory(static_cast<size_t>(Bytes));
				return Owning->Arena.Alloc(static_cast<size_t>(Bytes));
			}
			catch (const std::bad_alloc&)
			{
				return nullptr;
			}
			catch (const FError&)
			{
				return nullptr;
			}
		}

		int STRATA_CALL ApiCellSet(st_env* RawEnv, st_cache* RawCache, uint32_t Row, uint32_t Slot, st_value Value)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				FCache* Cache = CacheOf(RawCache);
				RequirePlace(Cache, Row, Slot);
				const FField& Field = Cache->ModelClass->Fields[Slot];
				if (Field.Computed())
				{ // inside its compute method this is how the value is given
					if (FRunningMethods::FRun* const Method = Env->Running.Find(Cache->ModelClass, Slot, Field.Compute))
					{
						Assign(Env, *Method, Cache, Row, Field, Value);
						return 1;
					}
				}
				// speed: setting one field of one record goes the whole way of a write (a values object,
				// a record set, the method chain, the checks of every kind). A plain stored field no
				// method extends and nothing depends on could be set in the cache and noted for the next
				// flush directly: this is the inner step of every "for each record, set a field" loop.
				Base::Write(FRecordset(RawEnv, Env->Rows(Cache, {Row})), MakeVals(Env, {{Cache->ModelClass->Fields[Slot].Name, Value}}));
				return 1;
			}
			catch (const std::exception& CaughtError)
			{
				Env->Fail(CaughtError);
			}
			return 0;
		}

		int STRATA_CALL ApiFlush(st_env* RawEnv)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				Flush(Env);
				return 1;
			}
			catch (const std::exception& CaughtError)
			{
				Env->Fail(CaughtError);
			}
			return 0;
		}

		int STRATA_CALL ApiCommit(st_env* RawEnv)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				if (Env->Who.Agent)
				{ // what an agent does is saved together with the line that says so (Auth::Agents::NoteDeed)
					throw FError("what an AI agent asked for is saved as a whole: an app cannot save half of it");
				}
				Env->Commit();
				return 1;
			}
			catch (const std::exception& CaughtError)
			{
				Env->Fail(CaughtError);
			}
			return 0;
		}

		int STRATA_CALL ApiRollback(st_env* RawEnv)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				Env->Transaction.RequireUnshared(); // here, not in Rollback(): an environment that goes takes its own back
				Env->Rollback();
				return 1;
			}
			catch (const std::exception& CaughtError)
			{
				Env->Fail(CaughtError);
			}
			return 0;
		}

		uint32_t STRATA_CALL ApiSavepoint(st_env* RawEnv)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				return Env->Savepoint();
			}
			catch (const std::exception& CaughtError)
			{
				Env->Fail(CaughtError);
			}
			return 0;
		}

		int STRATA_CALL ApiSavepointEnd(st_env* RawEnv, uint32_t Savepoint, int KeepChanges)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				Env->SavepointEnd(Savepoint, KeepChanges != 0);
				return 1;
			}
			catch (const std::exception& CaughtError)
			{
				Env->Fail(CaughtError);
			}
			return 0;
		}

		st_vals* STRATA_CALL ApiValsNew(st_env* RawEnv)
		{
			const FEntry Env = Enter(RawEnv);
			Env->Vals.emplace_back();
			Env->Vals.back().Env = Env;
			return reinterpret_cast<st_vals*>(&Env->Vals.back());
		}

		void STRATA_CALL ApiValsSet(st_vals* Vals, st_name Field, st_value Value)
		{
			auto* Pointer = reinterpret_cast<FValsObj*>(Vals);
			if (Value.type == ST_STR || Value.type == ST_BYTES)
			{
				Value.u.s = Pointer->Env->Blob(std::string_view(Value.u.s, Value.len))->data; // keep our own copy
			}
			if ((Value.type == ST_IDS || Value.type == ST_IDS_ADD || Value.type == ST_IDS_REMOVE) && Value.len)
			{
				auto* Copy = static_cast<st_id*>(Pointer->Env->Arena.Alloc(sizeof(st_id) * Value.len));
				std::copy(Value.u.ids, Value.u.ids + Value.len, Copy);
				Value.u.ids = Copy;
			}
			if (Value.type == ST_COMMANDS && Value.len)
			{
				auto* Copy = static_cast<st_command*>(Pointer->Env->Arena.Alloc(sizeof(st_command) * Value.len));
				std::copy(static_cast<const st_command*>(Value.u.p), static_cast<const st_command*>(Value.u.p) + Value.len, Copy);
				for (uint32_t Index = 0; Index < Value.len; ++Index)
				{
					if (Copy[Index].ids && Copy[Index].n)
					{
						auto* Ids = static_cast<st_id*>(Pointer->Env->Arena.Alloc(sizeof(st_id) * Copy[Index].n));
						std::copy(Copy[Index].ids, Copy[Index].ids + Copy[Index].n, Ids);
						Copy[Index].ids = Ids;
					}
				}
				Value.u.p = Copy;
			}
			for (auto& NameAndValue : Pointer->Items)
			{
				if (NameAndValue.first == Field)
				{
					NameAndValue.second = Value;
					return;
				}
			}
			Pointer->Items.emplace_back(Field, Value);
		}

		int STRATA_CALL ApiValsGet(const st_vals* Vals, st_name Field, st_value* Out)
		{
			const auto* ValsObj = reinterpret_cast<const FValsObj*>(Vals);
			for (const auto& NameAndValue : ValsObj->Items)
			{
				if (NameAndValue.first == Field)
				{
					*Out = NameAndValue.second;
					return 1;
				}
			}
			return 0;
		}

		uint32_t STRATA_CALL ApiValsCount(const st_vals* Vals)
		{
			return static_cast<uint32_t>(reinterpret_cast<const FValsObj*>(Vals)->Items.size());
		}

		void STRATA_CALL ApiValsAt(const st_vals* Vals, uint32_t Index, st_name* Field, st_value* Value)
		{
			const auto& NameAndValue = reinterpret_cast<const FValsObj*>(Vals)->Items[Index];
			*Field = NameAndValue.first;
			*Value = NameAndValue.second;
		}

		void STRATA_CALL ApiSetError(st_env* Env, uint32_t Kind, const char* MessageText, uint64_t TextLength)
		{
			Owner(Env)->SetError(std::string_view(MessageText, static_cast<size_t>(TextLength)), Kind);
		}

		st_str STRATA_CALL ApiGetError(st_env* Env)
		{
			const FEnv* Host = Owner(Env);
			return st_str{Host->Error.data(), Host->Error.size()};
		}

		void STRATA_CALL ApiClearError(st_env* Env)
		{
			Owner(Env)->Abi.error = 0;
		}

		// A context value changes: what was worked out from it is worked out again when next read.
		void ContextChanged(FEnv* Env, const FContextValues::FFrame& Frame)
		{
			static const st_name Lang = MakePermanentName("lang"), Company = MakePermanentName("company_id");
			for (const auto& [Key, Value] : Frame)
			{
				if (Key == Lang)
				{
					const FVal* Now = Env->ContextValue(Lang);
					GLang = Now && Now->IsText() ? Now->StringValue : std::string();
				}
				if (Key == Company)
				{ // rules that name the user's company now choose other records
					Env->Access.AskAgain();
				}
				if (const FField::FTargets* const Found = Env->ModelRegistry->WorkedOutFromContext(Key))
				{
					Invalidate(Env, *Found);
				}
			}
		}

		int STRATA_CALL ApiContextGet(st_env* RawEnv, st_name Key, st_value* Out)
		{
			const FEntry Env = Enter(RawEnv);
			static const st_name Company = MakePermanentName("company_id");
			try
			{
				if (Key == Company && !Env->bAsSystem && Env->ContextValue(Key))
				{ // a company the context names must be one of the user's (throws otherwise)
					UserCompany(Env, *PlanOf(Env));
				}
				if (const FVal* Set = Env->ContextValue(Key))
				{
					*Out = Set->View();
					return 1;
				}
				if (Key == Company)
				{
					if (const st_id Id = CompanyOf(Env))
					{
						*Out = FValue(static_cast<int64_t>(Id)).Raw;
						return 1;
					}
				}
			}
			catch (const FAccessError& Refused)
			{ // a company that is not the user's: the caller is told, not given an empty answer
				Env->Fail(Refused);
			}
			catch (const std::exception&)
			{ // no storage to ask: as if not set
			}
			*Out = st_value{};
			return 0;
		}

		void STRATA_CALL ApiContextPop(st_env* RawEnv, uint32_t Pushed)
		{
			const FEntry Env = Enter(RawEnv);
			while (const std::optional<FContextValues::FFrame> Frame = Env->Context.Pop(Pushed))
			{
				try
				{
					ContextChanged(Env, *Frame);
				}
				catch (const std::exception& Problem) // untested: as in ApiContextPush
				{
					// called where the app's FContextScope ends, which may throw nothing: the request is refused at its next call
					Env->Fail(Problem);
				}
			}
		}

		uint32_t STRATA_CALL ApiContextPush(st_env* RawEnv, const st_vals* Values)
		{
			const FEntry Env = Enter(RawEnv);
			FContextValues::FFrame Frame;
			if (Values)
			{
				for (const auto& [Key, Value] : reinterpret_cast<const FValsObj*>(Values)->Items)
				{
					Frame.emplace_back(Key, FVal::From(Value));
				}
			}
			const uint32_t Pushed = Env->Context.Push(std::move(Frame));
			try
			{
				ContextChanged(Env, Env->Context.Newest());
			}
			catch (...) // untested: only memory that runs out just here stops it
			{
				// the app is given no number to end these values with: they would hold for the rest of the request, a company among them
				ApiContextPop(RawEnv, Pushed);
				throw;
			}
			return Pushed;
		}

		st_env* STRATA_CALL ApiEnvSudo(st_env* RawEnv, int On)
		{
			FEnv* Env = Owner(RawEnv);
			return On ? &Env->SudoAbi : &Env->Abi;
		}

		int STRATA_CALL ApiHasGroup(st_env* RawEnv, st_name Xmlid)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				return HasGroup(Env, NameToText(Xmlid)) ? 1 : 0;
			}
			catch (const std::exception& Exception)
			{
				Env->Fail(Exception);
			}
			return 0;
		}

		int STRATA_CALL ApiCheckAccess(st_env* RawEnv, st_rs Records, uint32_t Perm)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				if (!Records.cache)
				{
					throw FError("an access check needs records of a model");
				}
				RequireRowsThere(Records);
				FCache* const Cache = CacheOf(Records.cache);
				RequireRight(Env, Cache->ModelClass, Perm);
				std::vector<st_id> Ids;
				for (uint32_t Index = 0; Index < Records.n; ++Index)
				{
					Ids.push_back(Records.cache->ids[Records.rows[Index]]);
				}
				RequireRows(Env, Cache->ModelClass, Perm, Ids);
				return 1;
			}
			catch (const std::exception& Exception)
			{
				Env->Fail(Exception);
			}
			return 0;
		}

		// The fields of the model declared with `Attr` switched on, of those the user may see.
		int STRATA_CALL ApiFieldsWith(st_env* RawEnv, st_rs Records, st_name Attr, const st_name** Names, uint32_t* Count)
		{
			const FEntry Env = Enter(RawEnv);
			try
			{
				const FModelClass* Model = CacheOf(Records.cache)->ModelClass;
				std::vector<st_name> Found;
				for (const FField& Field : Model->Fields)
				{
					if (IsMarked(Field, Attr) && FieldShown(Env, Model, Field))
					{
						Found.push_back(Field.Name);
					}
				}
				st_name* Out = static_cast<st_name*>(Env->Arena.Alloc(Found.size() * sizeof(st_name) + 1));
				std::copy(Found.begin(), Found.end(), Out);
				*Names = Out;
				*Count = static_cast<uint32_t>(Found.size());
				return 1;
			}
			catch (const std::exception& Exception)
			{
				Env->Fail(Exception); // untested: only when there is no memory left
			}
			return 0;
		}

		int STRATA_CALL ApiCallDynamic(st_env* RawEnv, st_rs Self, st_name Method, const st_value* Args, uint32_t Count, st_value* Returned)
		{
			const FEntry Env = Enter(RawEnv);
			if (!Self.cache)
			{
				Env->SetError("name-based call on a null recordset");
				return 0;
			}
			FModelClass* Model = CacheOf(Self.cache)->ModelClass;
			uint32_t MethodNumber = MethodFind(Method);
			if (!Model->Chains.Has(MethodNumber))
			{
				Env->SetError("model '" + Model->NameText + "' has no method '" + NameToText(Method) + "'");
				return 0;
			}
			st_call Call{RawEnv, Self, &Model->Chains.Of(MethodNumber), 0, MethodNumber};
			return Model->Chains.CallWithValues(Call, Args, Count, Returned);
		}

	} // namespace

	void RequireRowsThere(const st_rs& Records)
	{
		if (Records.n == 0)
		{
			return;
		}
		const FCache* Cache = Records.cache && Records.rows ? CacheOf(Records.cache) : nullptr;
		for (uint32_t Index = 0; Cache && Index < Records.n; ++Index)
		{
			Cache = Records.rows[Index] < Cache->Ids.size() ? Cache : nullptr;
		}
		if (!Cache)
		{
			throw FError(NoPlace);
		}
	}

	std::string ZoneOf(FEnv* Env)
	{
		static const st_name TimeZone = MakePermanentName("tz");
		const FVal* Given = Env->ContextValue(TimeZone);
		const std::string Zone = Given && Given->Type == ST_STR ? Given->StringValue : std::string();
		try
		{
			return Zone.empty() ? Zone : std::string(std::chrono::locate_zone(Zone)->name());
		}
		catch (const std::runtime_error&)
		{
			throw FError("there is no time zone '" + Zone + "'");
		}
	}

	void FillEnvApi(st_host_api& Api)
	{
		Api.env_cache = &ApiEnvCache;
		Api.browse = &ApiBrowse;
		Api.cell_get = &ApiCellGet;
		Api.value_before = &ApiValueBefore;
		Api.made_now = &ApiMadeNow;
		Api.ensure_loaded = &ApiEnsureLoaded;
		Api.rel_get = &ApiRelGet;
		Api.linked_cache = &ApiLinkedCache;
		Api.cell_set = &ApiCellSet;
		Api.commit = &ApiCommit;
		Api.rollback = &ApiRollback;
		Api.savepoint = &ApiSavepoint;
		Api.savepoint_end = &ApiSavepointEnd;
		Api.flush = &ApiFlush;
		Api.alloc = &ApiAlloc;
		Api.vals_new = &ApiValsNew;
		Api.vals_set = &ApiValsSet;
		Api.vals_get = &ApiValsGet;
		Api.vals_count = &ApiValsCount;
		Api.vals_at = &ApiValsAt;
		Api.set_error = &ApiSetError;
		Api.get_error = &ApiGetError;
		Api.clear_error = &ApiClearError;
		Api.call_dynamic = &ApiCallDynamic;
		Api.context_get = &ApiContextGet;
		Api.context_push = &ApiContextPush;
		Api.context_pop = &ApiContextPop;
		Api.env_sudo = &ApiEnvSudo;
		Api.has_group = &ApiHasGroup;
		Api.check_access = &ApiCheckAccess;
		Api.fields_with = &ApiFieldsWith;
		FillGroupApi(Api);
		FillBatchApi(Api);
		FillHoldApi(Api);
	}

} // namespace Strata::Core
