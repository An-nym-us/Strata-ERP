// What apps declare, put down and read again: a definition's options and fields, and conditions that outlive the call they came with.
#include "models/Definitions.h"
#include "Strata/Sdk.h"
#include "basics/AppHandles.h"
#include "basics/Values.h"

#include <cstdint>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{

	const FVal* FModelDef::Attr(st_name Key) const noexcept
	{
		for (const auto& Attribute : std::views::reverse(Attributes))
		{
			if (Attribute.first == Key)
			{
				return &Attribute.second;
			}
		}
		return nullptr;
	}

	FFieldDef& FModelDef::Field(st_name Wanted)
	{
		for (FFieldDef& FieldDef : Fields)
		{
			if (FieldDef.Name == Wanted) // untested: several definitions of one field are put together later all the same
			{
				return FieldDef;
			}
		}
		Fields.emplace_back();
		Fields.back().Name = Wanted;
		return Fields.back();
	}

	st_modeldef* ModelDefOf(FAppDef& App, std::string_view Model)
	{
		for (FModelDef& ModelDef : App.Models)
		{
			if (ModelDef.Name == MakePermanentName(Model))
			{
				return AppSide<st_modeldef>(&ModelDef);
			}
		}
		throw FError("app '" + App.Name + "' has no model '" + std::string(Model) + "'");
	}

	std::vector<FConstraintDef::FCondition> KeepConditions(const st_domain* Domain)
	{
		std::vector<FConstraintDef::FCondition> Out;
		for (const st_term& Term : Domain ? Detail::ListOf(Domain->terms, Domain->n) : std::span<const st_term>())
		{
			FConstraintDef::FCondition Condition{.Field = Term.field, .OperatorCode = Term.op, .Value = FVal::From(Term.value), .Ids = {}};
			if (Term.value.type == ST_IDS)
			{
				Condition.Ids = IdsIn(Term.value);
			}
			Out.push_back(std::move(Condition));
		}
		return Out;
	}

	std::vector<st_term> TermsOf(const std::vector<FConstraintDef::FCondition>& Conditions)
	{
		std::vector<st_term> Terms;
		for (const FConstraintDef::FCondition& Condition : Conditions)
		{
			st_term Term{.field = Condition.Field, .op = Condition.OperatorCode, .value = Condition.Value.View()};
			const bool bList = Condition.OperatorCode == ST_IN || Condition.OperatorCode == ST_NOT_IN;
			if (Condition.Value.Type != ST_ENVREF && (!Condition.Ids.empty() || bList))
			{
				Term.value = Detail::IdsValue(Condition.Ids.data(), NumberAs<uint32_t>(Condition.Ids.size()));
			}
			Terms.push_back(Term);
		}
		return Terms;
	}

} // namespace Strata::Core
