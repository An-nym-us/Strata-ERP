// The host functions an app calls on an environment (the st_host_api table). Those for groups of records are in EnvGroup.cpp,
// those that work on many records or for another user in EnvBatch.cpp.
#include "access/Access.h"
#include "Strata/Base.h"
#include "basics/AppHandles.h"
#include "basics/Texts.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "records/ContextValues.h"
#include "records/Database.h"
#include "records/Environment.h"
#include "records/RunningMethods.h"

#include "records/EnvParts.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <exception>
#include <new>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		st_cache* STRATA_CALL ApiEnvCache(st_env* RawEnv, st_name Model)
		{
			const FEntry Env = Enter(RawEnv);
			FModelClass* ModelClass = Env->ModelRegistry->Get(Model);
			if (ModelClass == nullptr)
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
		bool IsPlace(const FCache* Cache, uint32_t Row, uint32_t Slot) noexcept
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
				const FField& Field = Cache->ModelClass->Fields.at(Slot);
				const st_value& Read = RequirePointed(Out);
				if (Read.type != ST_IDS || Read.len == 0 || !IsMany(Field.Type) || (Field.LinkedModel == nullptr))
				{
					return 1;
				}
				// a list read as ids shows what following it shows (ReadLinked)
				if (RulesMayHideRecords(Env, Field.LinkedModel)) // untested (always so): of a model without rules, and without archived records, everything is shown: asked for nothing
				{
					const std::vector<st_id> Mine = ShownOf(Env, Field.LinkedModel, IdsIn(Read));
					RequirePointed(Out) = Detail::IdsValue(Env->Arena.KeepCopy<st_id>(Mine).data(), NumberAs<uint32_t>(Mine.size()));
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
			const FEntry Env = Enter(RawEnv);
			const FCache* Cache = (RawCache != nullptr) ? CacheOf(RawCache) : nullptr;
			if ((Cache == nullptr) || !IsPlace(Cache, Row, 0))
			{
				Env->SetError(NoPlace);
				return 0;
			}
			return Env->Changes.IsMade(Cache->ModelClass->Abi.index, Cache->Ids.at(Row)) ? 1 : 0;
		}

		int STRATA_CALL ApiValueBefore(st_env* RawEnv, st_cache* RawCache, uint32_t Row, uint32_t Slot, st_value* Out)
		{
			const FEntry Env = Enter(RawEnv);
			FCache* Cache = (RawCache != nullptr) ? CacheOf(RawCache) : nullptr;
			if ((Cache == nullptr) || !IsPlace(Cache, Row, Slot))
			{
				Env->SetError(NoPlace);
				return 0;
			}
			if (!Env->Changes.IsTelling())
			{
				Env->SetError("Before() is for a method that is told of changes (AfterChange), while it runs");
				return 0;
			}
			if (const FVal* const Was = Env->Changes.Before(Cache->ModelClass->Abi.index, Slot, Cache->Ids.at(Row)))
			{
				*Out = Was->View();
				return 1;
			}
			return ApiCellGet(RawEnv, RawCache, Row, Slot, Out); // it has not changed, or nobody follows it
		}

		// The model a link field leads to (one kept on a delegated parent is a copy of the parent's, its model too).
		FModelClass* LinkedModelOf(const FField& Field) noexcept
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
				FModelClass* const Linked = LinkedModelOf(CacheOf(Cache)->ModelClass->Fields.at(Slot));
				if (Linked == nullptr)
				{
					throw FError("field '" + NameToText(CacheOf(Cache)->ModelClass->Fields.at(Slot).Name) + "' does not lead to the records of one model");
				}
				return &Env->Cache(Linked)->Abi;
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
			const FEntry Owning = Enter(Env);
			try
			{
				return Owning->Arena.Alloc(Bytes);
			}
			catch (const std::bad_alloc&)
			{
				return nullptr;
			}
			catch (const std::exception& Refusal) // more than this work may hold: the app throws it again in these words
			{
				Owning->Fail(Refusal);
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
				const FField& Field = Cache->ModelClass->Fields.at(Slot);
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
				Base::Write(FRecordset(RawEnv, Env->Rows(Cache, {Row})), MakeVals(Env, {{Cache->ModelClass->Fields.at(Slot).Name, Value}}));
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
				if (Env->Who.Agent || Env->bSavedAsWhole || Env->bChangesClasses)
				{ // what an agent does is saved together with the line that says so (Auth::Agents::NoteDeed), a batch with all its calls, other classes with what declares them
					throw FError("what was asked for is saved as a whole: an app cannot save half of it");
				}
				if (Env->bSavesNothing)
				{
					throw FError("an app that is asked what it declares saves nothing");
				}
				Env->Commit();
				Env->KeepAskedOn();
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
				if (Env->bChangesClasses)
				{
					throw FError("the models change with this work, in one transaction: an app takes it back by answering with a status of 400 or more");
				}
				Env->Transaction.RequireUnshared(); // here, not in Rollback(): an environment that goes takes its own back
				Env->Rollback();
				Env->KeepAskedOn();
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
				Env->SavepointEnd(Savepoint, KeepChanges != 0, true);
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
			return AppSide<st_vals>(&Env->Vals.back());
		}

		void STRATA_CALL ApiValsSet(st_vals* Vals, st_name Field, st_value Value)
		{
			FValsObj& Given = RequirePointed(HostSide(Vals));
			FArena& Arena = Given.Env->Arena; // what the values point at is copied: they may be used after the app has let go of its own
			const uint32_t Kind = Value.type;
			Value = WithTextKept(Given.Env, Value);
			if (Detail::IsOneOf(Kind, Detail::IdKinds) && (Value.len != 0U))
			{
				Value = Detail::IdsValue(Arena.KeepCopy<st_id>(Detail::IdsIn(Value)).data(), Value.len);
				Value.type = Kind;
			}
			if (Kind == ST_COMMANDS && (Value.len != 0U))
			{
				const TListView<st_command> Commands = Arena.KeepCopy<st_command>(Detail::CommandsIn(Value));
				for (st_command& One : Commands)
				{
					if ((One.ids != nullptr) && (One.n != 0U))
					{
						One.ids = Arena.KeepCopy<st_id>(Detail::ListOf(One.ids, One.n)).data();
					}
				}
				Value = Detail::PointerValue<ST_COMMANDS>(Commands.data(), Value.len);
			}
			for (auto& NameAndValue : Given.Items)
			{
				if (NameAndValue.first == Field)
				{
					NameAndValue.second = Value;
					return;
				}
			}
			Given.Items.emplace_back(Field, Value);
		}

		int STRATA_CALL ApiValsGet(const st_vals* Vals, st_name Field, st_value* Out) noexcept
		{
			const FValsObj* const ValsObj = HostSide(Vals);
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
			return NumberAs<uint32_t>(HostSide(Vals)->Items.size());
		}

		void STRATA_CALL ApiValsAt(const st_vals* Vals, uint32_t Index, st_name* Field, st_value* Value)
		{
			const auto& NameAndValue = HostSide(Vals)->Items.at(Index);
			RequirePointed(Field) = NameAndValue.first;
			RequirePointed(Value) = NameAndValue.second;
		}

		void STRATA_CALL ApiSetError(st_env* Env, uint32_t Kind, const char* MessageText, uint64_t TextLength) noexcept
		{
			const FEntry Host = Enter(Env);
			Host->SetError(std::string_view(MessageText, TextLength), Kind);
		}

		st_str STRATA_CALL ApiGetError(st_env* Env) noexcept
		{
			const FEntry Host = Enter(Env);
			return st_str{.ptr = Host->Error.data(), .len = Host->Error.size()};
		}

		void STRATA_CALL ApiClearError(st_env* Env) noexcept
		{
			const FEntry Host = Enter(Env);
			Host->Abi.error = 0;
		}

		// Values of the context begin or end: the texts of this thread are in the language in force now.
		void SpeakAsAsked(const FEnv* Env, const FContextValues::FFrame& Frame)
		{
			static const st_name Lang = MakePermanentName("lang");
			for (const auto& [Key, Value] : Frame)
			{
				if (Key == Lang)
				{
					const FVal* Now = RequirePointed(Env).ContextValue(Lang);
					SetLanguage((Now != nullptr) && Now->IsText() ? std::string_view(Now->StringValue) : std::string_view());
				}
			}
		}

		// The company a user works in while the context names none; 0 where it does, or where the system works.
		st_id CompanyWithoutContext(FEnv* InEnv, const FContextValues::FFrame& Given)
		{
			static const st_name Company = MakePermanentName("company_id");
			const FEnv& Env = RequirePointed(InEnv);
			const bool bNamed = std::ranges::any_of(Given, [](const auto& One)
			{ return One.first == Company; });
			return bNamed && !Env.Who.bSystem && !Env.Access.IsPlanning() && Env.ContextValue(Company) == nullptr ? CompanyOf(InEnv) : 0;
		}

		int STRATA_CALL ApiContextGet(st_env* RawEnv, st_name Key, st_value* Out)
		{
			const FEntry Env = Enter(RawEnv);
			static const st_name Company = MakePermanentName("company_id");
			try
			{
				if (Key == Company && !Env->bAsSystem && (Env->ContextValue(Key) != nullptr))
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
						*Out = FValue(Id).Raw;
						return 1;
					}
				}
			}
			catch (const std::exception& Problem)
			{ // a company that is not the user's, or a database that did not answer: the caller is told, not given an empty answer
				Env->Fail(Problem);
			}
			*Out = Detail::NoValue();
			return 0;
		}

		void STRATA_CALL ApiContextPop(st_env* RawEnv, uint32_t Pushed)
		{
			const FEntry Env = Enter(RawEnv);
			while (const std::optional<FContextValues::FFrame> Frame = Env->Context.Pop(Pushed))
			{
				Env->ContextSwitches.End(*Env.operator->());
				try
				{
					SpeakAsAsked(Env, *Frame);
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
			static const st_name Lang = MakePermanentName("lang");
			FContextValues::FFrame Frame;
			if (Values != nullptr)
			{
				for (const auto& [Key, Value] : HostSide(Values)->Items)
				{
					FVal Given = FVal::From(Value);
					const bool bNoLanguage = Key == Lang && !IsLanguageName(Given.StringValue);
					Frame.emplace_back(Key, bNoLanguage ? FVal() : std::move(Given));
				}
			}
			const st_id CompanyBefore = CompanyWithoutContext(Env, Frame);
			Env->ContextSwitches.MakeRoom();
			const uint32_t Pushed = Env->Context.Push(std::move(Frame));
			try
			{
				Env->ContextSwitches.Begin(*Env.operator->(), CompanyBefore);
				SpeakAsAsked(Env, Env->Context.Newest());
			}
			catch (...) // untested: only memory that runs out just here stops it
			{
				// the app is given no number to end these values with: they would hold for the rest of the request, a company among them
				ApiContextPop(RawEnv, Pushed);
				throw;
			}
			return Pushed;
		}

		st_env* STRATA_CALL ApiEnvSudo(st_env* RawEnv, int On) noexcept
		{
			const FEntry Env = Enter(RawEnv);
			return (On != 0) ? &Env->SudoAbi : &Env->Abi;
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
				if (Records.cache == nullptr)
				{
					throw FError("an access check needs records of a model");
				}
				RequireRowsThere(Records);
				FCache const* const Cache = CacheOf(Records.cache);
				RequireRight(Env, Cache->ModelClass, Perm);
				std::vector<st_id> Ids;
				Ids.reserve(Records.n);
				for (uint32_t Index = 0; Index < Records.n; ++Index)
				{
					Ids.push_back(Detail::IdAt(Records, Index));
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
				RequirePointed(Names) = Env->Arena.KeepCopy<st_name>(Found).data();
				RequirePointed(Count) = NumberAs<uint32_t>(Found.size());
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
			if (Self.cache == nullptr)
			{
				Env->SetError("name-based call on a null recordset");
				return 0;
			}
			const FModelClass* const Model = CacheOf(Self.cache)->ModelClass;
			const uint32_t MethodNumber = MethodFind(Method);
			if (!Model->Chains.Has(MethodNumber))
			{
				Env->SetError("model '" + Model->NameText + "' has no method '" + NameToText(Method) + "'");
				return 0;
			}
			st_call Call{.env = RawEnv, .self = Self, .chain = &Model->Chains.Of(MethodNumber), .pos = 0, .method = MethodNumber};
			return Model->Chains.CallWithValues(Call, Args, Count, Returned);
		}

	} // namespace

	void RequireRowsThere(const st_rs& Records)
	{
		if (Records.n == 0)
		{
			return;
		}
		const FCache* Cache = (Records.cache != nullptr) && (Records.rows != nullptr) ? CacheOf(Records.cache) : nullptr;
		for (uint32_t Index = 0; (Cache != nullptr) && Index < Records.n; ++Index)
		{
			Cache = Detail::RowsOf(Records).at(Index) < Cache->Ids.size() ? Cache : nullptr;
		}
		if (Cache == nullptr)
		{
			throw FError(NoPlace);
		}
	}

	std::string ZoneOf(const FEnv* Env)
	{
		static const st_name TimeZone = MakePermanentName("tz");
		const FVal* Given = RequirePointed(Env).ContextValue(TimeZone);
		const std::string Zone = (Given != nullptr) && Given->Type == ST_STR ? Given->StringValue : std::string();
		try
		{
			return Zone.empty() ? Zone : std::string(std::chrono::locate_zone(Zone)->name());
		}
		catch (const std::runtime_error&)
		{
			throw FError("there is no time zone '" + Zone + "'");
		}
	}

	void FillEnvApi(st_host_api& Api) noexcept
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
