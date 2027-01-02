// Who may reach a model's records, as far as the apps' code says it: the record rules it declares, and which tables and
// fields everyone's access is worked out from.
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "models/Registry.h"
#include "models/RegistryParts.h"

#include <array>
#include <cstdint>
#include <exception>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{

	void SetupWatchedSlots(const FRegistry& Registry)
	{
		// The tables a user's access is worked out from; ir.deletion, which says of which models records are on their way out (src/access/RecordsOnTheirWayOut.cpp),
		// and ir.follow, of which models apps are told (src/access/FollowedNames.cpp), are kept in memory the same way. Of a user only these fields count, so that
		// a login or a changed name does not make everyone's access be worked out again.
		static constexpr auto AccessTables = FixedSet<std::string_view>({"res.users", "res.company", "res.groups", "res.groups.limit", "ir.model.access", "ir.rule", "ir.model", "ir.model.data", "ir.deletion", "ir.follow"});
		static constexpr auto OfUsers = std::to_array<std::string_view>({"active", "partner_id", "company_id", "company_ids", "group_ids"});
		static constexpr auto OfCompanies = std::to_array<std::string_view>({"user_ids", "parent_id", "active"}); // who works in it (the same links as a user's company_ids); whose settings a branch uses
		for (const auto& Model : Registry.AllModels())
		{
			Model->bAccessTable = AccessTables.contains(Model->NameText);
			Model->bFiles = Model->NameText == "ir.attachment";
			for (const FField& Field : Model->Fields)
			{
				if (!Model->bFiles && !Field.bInherited && !Field.Computed() && (Field.LinkedModel != nullptr) && Field.LinkedModel->NameText == "ir.attachment" && Field.Type != ST_F_ONE2MANY)
				{
					Model->FileSlots.push_back(Field.Slot);
				}
			}
			const bool bUsers = Model->NameText == "res.users";
			const bool bCompanies = Model->NameText == "res.company";
			TListView<const std::string_view> Counting{}; // of any other model none
			if (bUsers)
			{
				Counting = OfUsers;
			}
			else if (bCompanies)
			{
				Counting = OfCompanies;
			}
			for (const std::string_view Name : Counting)
			{
				if (const int Slot = Model->Find(MakePermanentName(Name)); Slot != -1) // untested (always so): base declares every one of them
				{
					Model->AccessSlots.push_back(static_cast<uint32_t>(Slot));
				}
			}
		}
	}

	namespace
	{

		// What a rule has to say before it is looked at as a search. `Where` names it.
		void RequireWholeRule(const FModelClass* Model, const FRecordRuleDef& Rule, const std::string& Where)
		{
			if (Model->bAbstract)
			{
				throw FError(Where + ": an abstract model has no records for a rule to choose from");
			}
			if (Rule.Sentence.empty())
			{
				throw FError(Where + " has no sentence: administrators switch rules on by what they say");
			}
			if (Rule.Perms == 0 || ((Rule.Perms & ~static_cast<uint32_t>(ST_PERM_ALL)) != 0U) || ((Rule.Flags & ~static_cast<uint32_t>(ST_RULE_GLOBAL)) != 0U)) // untested (without "(Rule.Flags & ~static_cast<uint32_t>(ST_RULE_GLOBAL))"): the SDK gives no other flag, only an app written in C could
			{
				throw FError(Where + " applies to unknown operations or has unknown flags");
			}
		}

		// The rule's domain with a value of the right shape for each stand-in for the user, so that it can be checked as a search.
		std::vector<FConstraintDef::FCondition> ShapedDomain(const FRecordRuleDef& Rule, const std::string& Where)
		{
			std::vector<FConstraintDef::FCondition> Shaped = Rule.Domain;
			for (FConstraintDef::FCondition& Condition : Shaped)
			{
				if (Condition.OperatorCode == ST_WITH_ARCHIVED)
				{
					throw FError(Where + " asks for archived records: a rule only narrows what a search finds");
				}
				if (Condition.Value.Type != ST_ENVREF)
				{
					continue;
				}
				const int64_t Which = Condition.Value.IntValue;
				const bool bList = Condition.OperatorCode == ST_IN || Condition.OperatorCode == ST_NOT_IN || Condition.OperatorCode == ST_PARENT_OF;
				if (Which < ST_ENVREF_USER || Which > ST_ENVREF_COMPANIES || (Which == ST_ENVREF_COMPANIES) != bList)
				{
					throw FError(Where + " compares '" + NameToText(Condition.Field) + "' with a stand-in for the user it cannot take: UserCompanies goes with in, not in and parent_of, the others with the rest");
				}
				// A list stand-in becomes a list of one id; the others one id, as `id = 1` takes it: a field that holds no
				// record id is refused here, not at every search the rule is used in.
				Condition.Value = FVal{};
				Condition.Value.Type = ST_REF;
				Condition.Value.IntValue = 1;
				if (bList) // untested (always so): one id in a list fits as one id does
				{
					Condition.Ids = {1};
					Condition.OperatorCode = ST_IN; // parent_of is worked out when the rule is used (Compiled)
				}
			}
			return Shaped;
		}

		// Checks one rule and adds it to its model. `Taken`: external id -> the model that declares it.
		void AddRecordRule(FModelClass* Model, const std::string& App, const FRecordRuleDef& Rule, std::map<std::string, std::string>& Taken)
		{
			const std::string Key = NameToText(Rule.Key);
			const std::string Id = App + "." + Key;
			const std::string Where = "record rule '" + Id + "' of model '" + Model->NameText + "'";
			if (Key.empty() || Strata::HasPart(Key, '.'))
			{
				throw FError("a record rule of model '" + Model->NameText + "' (app '" + App + "') is named '" + Key + "': a rule's key is its external id without the app, with no dot");
			}
			if (const auto [FoundEntry, bNew] = Taken.emplace(Id, Model->NameText); !bNew)
			{
				throw FError(Where + " is declared twice (also on '" + FoundEntry->second + "'): each rule of an app needs a key of its own");
			}
			RequireWholeRule(Model, Rule, Where);
			const std::vector<FConstraintDef::FCondition> Shaped = ShapedDomain(Rule, Where);
			try
			{
				const std::vector<st_term> Terms = TermsOf(Shaped);
				StoreTerms(Model, st_domain{.terms = Terms.data(), .n = NumberAs<uint32_t>(Terms.size()), .limit = 0, .offset = 0, .norder = 0, .order = nullptr});
			}
			catch (const std::exception& Problem)
			{
				throw FError(Where + ": " + Problem.what());
			}
			Model->RecordRules.push_back({.Id = Id, .Definition = &Rule});
		}

	} // namespace

	// Not a mixin's: a rule names its model's records. Each is checked the way a search on the model would be, with a stand-in
	// for the user, so a field, a path or a stand-in that does not fit fails the install, naming the rule.
	void SetupRecordRules(const FRegistry& Registry)
	{
		std::map<std::string, std::string> Taken;
		for (const auto& Model : Registry.AllModels())
		{
			for (const FModelDef* Definition : Model->Defs)
			{
				if (Definition->Name != Model->Name)
				{
					continue;
				}
				for (const FRecordRuleDef& Rule : Definition->RecordRules)
				{
					AddRecordRule(Model.get(), (Definition->App != nullptr) ? Definition->App->Name : std::string("?"), Rule, Taken);
				}
			}
		}
	}

} // namespace Strata::Core
