// Putting values aside when a value of the context changes, and bringing them back when it ends (ContextSwitch.h).
#include "records/ContextSwitch.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "models/Registry.h"
#include "records/Cache.h"
#include "records/ContextValues.h"
#include "records/Environment.h"

#include <ranges>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{
		// Whether a value given now is the one that was in force before.
		bool IsAsBefore(const FEnv& Env, st_name Key, const FVal& Now, bool bCompany, st_id CompanyBefore)
		{
			const FVal* const Before = Env.Context.FindBelowNewest(Key);
			if (bCompany && Before == nullptr)
			{
				return CompanyBefore != 0 && (Now.Type == ST_INT || Now.Type == ST_REF) && Now.IntValue == CompanyBefore;
			}
			return Before != nullptr && Before->Type == Now.Type && Before->IntValue == Now.IntValue && Before->StringValue == Now.StringValue;
		}
	} // namespace

	void FContextSwitches::Begin(FEnv& Env, st_id CompanyBefore)
	{
		static const st_name Company = MakePermanentName("company_id");
		Switches.emplace_back();
		FSwitch& Switch = Switches.back();
		for (const auto& [Key, Value] : Env.Context.Newest())
		{
			const bool bCompany = IsSameName(Key, Company);
			if (IsAsBefore(Env, Key, Value, bCompany, CompanyBefore))
			{
				continue;
			}
			if (bCompany)
			{ // rules that name the user's company now choose other records
				Switch.AccessBefore = Env.Access.Epoch();
				Env.Access.AskAgain();
				Switch.AccessSince = Env.Access.Epoch();
			}
			const FField::FTargets* const Found = RequirePointed(Env.ModelRegistry.get()).WorkedOutFromContext(Key);
			if (Found == nullptr)
			{
				continue;
			}
			Switch.Columns.reserve(Switch.Columns.size() + Found->size()); // so that what is put aside is noted without fail
			for (const auto& [Model, Slot] : *Found)
			{
				FCache& Cache = RequirePointed(Env.Caches.Of(&Env, Model));
				Cache.PutAside(Slot);
				Switch.Columns.emplace_back(Cache, Slot);
			}
		}
	}

	void FContextSwitches::End(FEnv& Env) noexcept
	{
		const FSwitch Switch = std::move(Switches.back());
		Switches.pop_back();
		for (const FColumn& Column : std::views::reverse(Switch.Columns))
		{
			Column.Cache.get().TakeBack(Column.Slot);
		}
		if (Switch.AccessBefore != 0)
		{
			Env.Access.GoBackTo(Switch.AccessBefore, Switch.AccessSince);
		}
	}

} // namespace Strata::Core
