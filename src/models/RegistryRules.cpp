// The rules a model's records must keep, from every definition of the model: those the database keeps, and the methods that
// are run or told when some fields change.
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "models/Registry.h"
#include "models/RegistryParts.h"
#include "storage/DatabaseNames.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		// The methods of a model that are run as those of this kind are: at a write, at a form's change, or once it is done.
		std::vector<FModelClass::FCheck>& WatchersOf(FModelClass& Model, uint32_t Kind) noexcept
		{
			if (Kind == ST_C_METHOD)
			{
				return Model.Checks;
			}
			return Kind == ST_C_ONCHANGE ? Model.Onchanges : Model.AfterChanges;
		}

		// Adds a method that is run when one of some fields changes: the ones it names are the model's own.
		void AddWatch(FModelClass& Model, const FConstraintDef& Declared)
		{
			const std::string MethodNamed = NameToText(Declared.Name);
			const char* Does = Declared.Kind == ST_C_CHANGED ? "is told of changes" : "is checked";
			FModelClass::FCheck Watch;
			if (Declared.Kind == ST_C_ONCHANGE)
			{ // a form's change: its method answers nothing, or FVals with a warning
				Watch.Method = MethodFor(Model, MethodNamed, {Detail::Signature<void>(), Detail::Signature<FVals>()}, "model '" + Model.NameText + "' has onchange",
				                         "take and return nothing, or take nothing and return FVals (title, message and type)");
			}
			else
			{
				Watch.Method = MethodFor(Model, MethodNamed, {Detail::Signature<void>()}, "model '" + Model.NameText + "' " + Does + " by", "take and return nothing");
			}
			for (const st_name Name : Declared.Fields)
			{
				if (NameToText(Name).starts_with('@'))
				{ // whichever fields of this model are declared so; there may be none
					for (FField& Field : Model.Fields)
					{
						if (IsMarked(Field, Name))
						{
							Field.bFollowed = true;
							Watch.Slots.push_back(Field.Slot);
						}
					}
					continue;
				}
				const int Index = Model.Find(Name);
				if (Index < 0)
				{
					throw FError("method '" + MethodNamed + "' " + (Declared.Kind == ST_C_CHANGED ? "follows" : "checks") + " the field '" + NameToText(Name) + "', which model '" + Model.NameText + "' does not have");
				}
				FField& Field = Model.Fields.at(static_cast<size_t>(Index));
				if (Declared.Kind == ST_C_CHANGED)
				{
					if (!Field.Stored())
					{
						throw FError("method '" + MethodNamed + "' follows " + WhereOf(Model, Field) + ", which is not one value stored with the record");
					}
					Field.bFollowed = true;
				}
				Watch.Slots.push_back(static_cast<uint32_t>(Index));
			}
			if (Watch.Slots.empty()) // untested: a method that follows nothing is never told of anything
			{
				return;
			}
			std::vector<FModelClass::FCheck>& List = WatchersOf(Model, Declared.Kind);
			const auto Known = std::ranges::find_if(List, [&](const FModelClass::FCheck& Each) noexcept
			{ return Each.Method == Watch.Method; });
			if (Known != List.end())
			{ // declared again by another app: it watches those fields as well
				Known->Slots.insert(Known->Slots.end(), Watch.Slots.begin(), Watch.Slots.end());
				return;
			}
			List.push_back(std::move(Watch));
		}

		// The column of a field a rule of the store names: one of the model itself, kept with the record.
		const std::string& OwnColumn(const FModelClass& Model, st_name Name, const std::string& Rule)
		{
			const FField* const Field = Model.FieldNamed(Name);
			if (Field == nullptr)
			{
				throw FError("rule '" + Rule + "' of model '" + Model.NameText + "' names the field '" + NameToText(Name) + "', which the model does not have");
			}
			if (!Field->Stored())
			{
				throw FError("rule '" + Rule + "' of model '" + Model.NameText + "' names the field '" + NameToText(Name) + "', which is not stored with the record");
			}
			return Field->Column;
		}

		// The conditions of a check, for the store.
		std::vector<FStoreTerm> CheckOf(FModelClass& Model, const FConstraintDef& Declared, const std::string& RuleName)
		{
			const std::vector<st_term> Terms = TermsOf(Declared.Check);
			for (const st_term& Term : Terms)
			{
				if (Term.op < ST_AND)
				{
					if (Strata::HasPart(NameToText(Term.field), '.') || Term.op == ST_ANY || Term.op == ST_NOT_ANY)
					{
						throw FError("rule '" + RuleName + "' of model '" + Model.NameText + "' can only look at the record's own fields");
					}
					OwnColumn(Model, Term.field, RuleName);
				}
			}
			return StoreTerms(&Model, st_domain{.terms = Terms.data(), .n = NumberAs<uint32_t>(Terms.size()), .limit = 0, .offset = 0, .norder = 0, .order = nullptr});
		}

		// The next column of an index: "date", or "date desc" where it is kept from the highest down. The record's own number, "id",
		// is no field, and an index in the order of a list ends with it.
		void AddToIndex(FStoreConstraint& Made, const FModelClass& Model, std::string_view Field, const std::string& RuleName)
		{
			constexpr std::string_view FromHighest = " desc";
			const bool bFalling = Field.ends_with(FromHighest);
			if (bFalling)
			{
				Field.remove_suffix(FromHighest.size());
			}
			Made.Columns.push_back(Field == "id" ? "id" : OwnColumn(Model, MakePermanentName(Field), RuleName));
			if (bFalling)
			{
				Made.Falling.push_back(Made.Columns.back());
			}
		}

		// A rule the store keeps, as an app declared it.
		FModelClass::FRule StoreRuleOf(FModelClass& Model, const FConstraintDef& Declared)
		{
			const std::string RuleName = NameToText(Declared.Name);
			FModelClass::FRule Rule;
			Rule.Store.Name = OdooRuleName(Model.Table, RuleName);
			Rule.TextKey = "rule." + RuleName;
			Rule.Message = Declared.Message.empty() ? "a rule of " + Model.Description + " (" + RuleName + ") does not allow this" : Declared.Message;
			if (Declared.Kind == ST_C_CHECK)
			{
				Rule.Store.Check = CheckOf(Model, Declared, RuleName);
				return Rule;
			}
			if (Declared.Fields.empty())
			{
				throw FError("rule '" + RuleName + "' of model '" + Model.NameText + "' names no fields");
			}
			for (const st_name Name : Declared.Fields)
			{
				if (Declared.Kind == ST_C_INDEX)
				{
					AddToIndex(Rule.Store, Model, NameToText(Name), RuleName);
				}
				else
				{
					Rule.Store.Columns.push_back(OwnColumn(Model, Name, RuleName));
				}
			}
			Rule.Store.bEmptyIsValue = Declared.Kind == ST_C_UNIQUE_KEY;
			Rule.Store.bIndexOnly = Declared.Kind == ST_C_INDEX;
			Rule.Store.Among = CheckOf(Model, Declared, RuleName); // none but an index's: an app is refused one of another
			return Rule;
		}

		// Takes a rule of the store; a later definition replaces the rule.
		void KeepRule(FModelClass* Model, FModelClass::FRule Rule)
		{
			const auto Earlier = std::ranges::find_if(Model->Rules, [&](const FModelClass::FRule& One) noexcept
			{ return One.Store.Name == Rule.Store.Name; });
			if (Earlier != Model->Rules.end())
			{
				*Earlier = std::move(Rule);
			}
			else
			{
				Model->Rules.push_back(std::move(Rule));
			}
		}

	} // namespace

	void SetupConstraints(const FRegistry& Registry)
	{
		for (const auto& Model : Registry.AllModels())
		{
			if (Model->bAbstract)
			{
				continue;
			}
			for (auto Definition = Model->Defs.rbegin(); Definition != Model->Defs.rend(); ++Definition)
			{
				for (const FConstraintDef& Declared : (*Definition)->Constraints)
				{
					if (Declared.Kind == ST_C_METHOD || Declared.Kind == ST_C_ONCHANGE || Declared.Kind == ST_C_CHANGED)
					{
						AddWatch(*Model, Declared);
					}
					else
					{
						KeepRule(Model.get(), StoreRuleOf(*Model, Declared));
					}
				}
			}
		}
	}

} // namespace Strata::Core
