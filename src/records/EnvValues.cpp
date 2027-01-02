// What create and write both ask of values: whether a field takes one, who changes a record and for which company, how money
// is rounded, and the methods that check a record.
#include "Strata/Sdk.h"
#include "access/Access.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "records/EnvParts.h"
#include "records/Environment.h"
#include "records/Files.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	FRecordset ModelOf(FEnv* Env, st_name Name)
	{
		FCache* ParentModelClass = RequirePointed(Env).Cache(RequirePointed(Env).ModelRegistry->Get(Name));
		return FRecordset(RequirePointed(Env).Raw(), st_rs{.cache = &ParentModelClass->Abi, .rows = nullptr, .n = 0, .reserved = 0});
	}

	std::string NotSettable(const FModelClass* Model, const FField& Field)
	{
		return "'" + Field.Label + "' on " + Model->Description + " is worked out from other fields and cannot be set directly";
	}

	namespace
	{
		// A link to a record that is not there. Of a file no more is said than of one that is another's (496).
		[[noreturn]] void RefuseLink(const FField& Field)
		{
			if (Field.LinkedModel->bFiles)
			{
				RefuseFile();
			}
			throw FError("'" + Field.Label + "' links to a record that does not exist");
		}
	} // namespace

	void RequireLinkStays(FEnv* Env, const FField& Field, const FVal& Value)
	{
		if (Value.Type != ST_REF || NotOnTheirWayOut(Env, Field.LinkedModel).empty()) // untested (without "NotOnTheirWayOut(Env, Field.LinkedModel).empty()"): asked for nothing, with every link written
		{
			return;
		}
		std::vector<st_id> Linked{Value.IntValue};
		DropOnTheirWayOut(Env, Field.LinkedModel, Linked);
		if (Linked.empty())
		{
			RefuseLink(Field);
		}
	}

	bool IsCertain(const FEnv* Env, const FField& Field, const FVal& Value)
	{
		constexpr size_t LongestIndexed = 2000;
		return Value.IsNull() || (Field.Type == ST_F_MANY2ONE ? Env->Transaction.IsThere(Field.LinkedModel, Value.IntValue) : !Field.bIndex || Value.StringValue.size() <= LongestIndexed);
	}

	void RoundMoney(FEnv* Env, st_id Currency, FVal& Amount)
	{
		static const st_name ModelName = MakePermanentName("res.currency");
		static const st_name PlacesName = MakePermanentName("decimal_places");
		FModelClass* Currencies = RequirePointed(Env).ModelRegistry->Get(ModelName);
		const int Places = (Currencies != nullptr) ? Currencies->Find(PlacesName) : -1;
		if (Places < 0 || Currency <= 0 || Amount.Type != ST_FLOAT)
		{
			return;
		}
		FCache* Cache = RequirePointed(Env).Cache(Currencies);
		st_value Decimals = Detail::NoValue();
		if (!CellGet(Env, Cache, RequirePointed(Cache).Row(Currency), NumberAs<uint32_t>(Places), &Decimals))
		{
			RequirePointed(Env).Abi.error = 0; // no such currency: the amount stays as given
			return;
		}
		if (Decimals.type == ST_INT)
		{
			Amount.FloatValue = RoundDigits(Amount.FloatValue, NumberAs<int>(Detail::WholeIn(Decimals)));
		}
	}

	void RunChecks(FEnv* Env, const FCache* Cache, st_rs Records, const std::vector<uint32_t>* Slots)
	{
		FModelClass const* Model = Cache->ModelClass;
		if (Env->bDraft)
		{
			return; // a form being filled in is checked when it is saved
		}
		for (const FModelClass::FCheck& Check : Model->Checks)
		{
			bool bWanted = Slots == nullptr;
			for (size_t Index = 0; !bWanted && Index < Slots->size(); ++Index)
			{
				bWanted = std::ranges::find(Check.Slots, Slots->at(Index)) != Check.Slots.end();
			}
			if (!bWanted)
			{
				continue;
			}
			RunMethod(Env, Model, Check.Method, Records);
		}
	}

	FVal ActingUser(const FEnv* Env) noexcept
	{
		FVal Who;
		if (Env->Who.Uid != 0)
		{
			Who.Type = ST_REF;
			Who.IntValue = Env->Who.Uid;
		}
		return Who;
	}

	FVals MakeVals(FEnv* Env, const std::vector<std::pair<st_name, st_value>>& Items)
	{
		FVals Vals(GApi->vals_new(RequirePointed(Env).Raw()));
		for (const auto& NameAndValue : Items)
		{
			GApi->vals_set(Vals.Raw(), NameAndValue.first, NameAndValue.second);
		}
		return Vals;
	}

	void RequireValue(const FEnv* Env, const FModelClass* Model, const FField& Field, const FVal& Value)
	{
		if (Field.Required() && Value.IsNull() && !Env->bDraft)
		{
			throw FValidationError("'" + Field.Label + "' is required on " + Model->Description);
		}
	}

	FVal Checked(const FModelClass* Model, const FField& Field, const st_value& Raw)
	{
		FVal Value;
		std::string ErrorText;
		if (!ConvertToFieldType(Field, FVal::From(Raw), Value, ErrorText))
		{
			throw FError("field '" + Model->NameText + "." + NameToText(Field.Name) + "' " + ErrorText);
		}
		RequireKeepable(Model, Field, Value);
		return Value;
	}

	void RequireKeepable(const FModelClass* Model, const FField& Field, const FVal& Value)
	{
		if (Value.Type == ST_STR && (Strata::HasPart(Value.StringValue, '\0') || !IsUtf8(Value.StringValue)))
		{ // neither can be kept by PostgreSQL, nor sent to a client
			throw FError("field '" + Model->NameText + "." + NameToText(Field.Name) + "' takes UTF-8 text without zero bytes");
		}
	}

	// The company the work is being done for: the one in the context, else the first there is. 0: there is none.
	st_id CompanyOf(FEnv* InEnv)
	{
		FEnv& Env = RequirePointed(InEnv);
		static const st_name Key = MakePermanentName("company_id");
		static const st_name ModelName = MakePermanentName("res.company");
		if (!Env.Who.bSystem && !Env.Access.IsPlanning())
		{                                                                     // a user: a company the context names must be one of theirs, and without one it is their own
			const std::shared_ptr<const FAccessPlan> HeldPlan = PlanOf(&Env); // held: a later lookup may replace the one kept
			const FAccessPlan& Plan = *HeldPlan;
			if (!Env.bAsSystem && (Env.ContextValue(Key) != nullptr))
			{
				return UserCompany(&Env, Plan);
			}
			if ((Env.ContextValue(Key) == nullptr) && ((Plan.Company != 0) || !Env.Access.Companies().empty()))
			{
				return UserCompany(&Env, Plan); // the first of those they are working in, or their own
			}
		}
		if (const FVal* Set = Env.ContextValue(Key))
		{
			return Set->Type == ST_INT || Set->Type == ST_REF ? Set->IntValue : 0;
		}
		if (Env.DefaultCompany == 0)
		{
			WriteComputed(&Env);
			if (const FModelClass* const Companies = Env.ModelRegistry->Get(ModelName))
			{
				FStoreTerm Active;
				Active.Column = "active";
				Active.OperatorCode = ST_EQ;
				Active.Value.Type = ST_BOOL;
				Active.Value.IntValue = 1;
				FStorePage Page;
				Page.Order = {{.Column = "sequence", .bDescending = false, .Through = {}}, {.Column = "id", .bDescending = false, .Through = {}}};
				Page.Limit = 1;
				// access: none, the framework's own lookup of the first company, for the system
				const std::vector<st_id> Found = Env.Store().Search(Companies->Table, {Active}, Page);
				Env.DefaultCompany = Found.empty() ? 0 : Found.at(0);
			}
		}
		return Env.DefaultCompany;
	}

	namespace
	{
		// What a method that gives a default answers with; what goes wrong is the environment's error.
		template <class WorkType>
		st_value DefaultFrom(const TCall<FValue()>& Self, WorkType Work) noexcept
		{
			const FEntry Env = Enter(Self.RawEnv());
			try
			{
				return Work(Env);
			}
			catch (const std::exception& Exception)
			{
				Env->Fail(Exception);
			}
			return Detail::NoValue();
		}
	} // namespace

	st_value STRATA_CALL BaseDefaultToday(st_call* Call) noexcept
	{
		return DefaultFrom(TCall<FValue()>(Call), [](FEnv*) noexcept
		{ return FValue(Today()).Raw; });
	}

	st_value STRATA_CALL BaseDefaultNow(st_call* Call) noexcept
	{
		return DefaultFrom(TCall<FValue()>(Call), [](FEnv*) noexcept
		{ return FValue(Now()).Raw; });
	}

	st_value STRATA_CALL BaseDefaultCompany(st_call* Call) noexcept
	{
		return DefaultFrom(TCall<FValue()>(Call), [](FEnv* Env)
		{
			const st_id Company = CompanyOf(Env);
			return Company ? FValue::Ref(Company).Raw : Detail::NoValue();
		});
	}

	// A change the store refused: if it broke one of the model's rules, the rule's own message is given.
	[[noreturn]] void ExplainRefusal(const FModelClass* Model, const std::exception& Problem)
	{
		const std::string What = Problem.what();
		const auto* const Refusal = dynamic_cast<const FStoreRefusal*>(&Problem);
		for (const FModelClass::FRule& Rule : Model->Rules)
		{
			if ((Refusal != nullptr) && Refusal->Rule == Rule.Store.Name)
			{
				throw FValidationError(DeclaredText(Model, Rule.TextKey, Rule.Message));
			}
		}
		for (const FField& Field : Model->Fields)
		{ // a link to a record that is not there: the field is named, in the words a search for it uses
			if ((Refusal != nullptr) && Refusal->Kind == "23503" && Refusal->Rule == ReferenceName(Model->Table, Field.Column))
			{
				RefuseLink(Field);
			}
		}
		if (Detail::IsFault(&Problem))
		{
			throw FFault(What);
		}
		throw FError(What);
	}

} // namespace Strata::Core
