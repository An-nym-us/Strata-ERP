// The record rules: which of a model's records a user may read, change, create or delete, as conditions for the store,
// and the check of records against them. A record that belongs to another (FModelClass::Through) goes by that one's rules.
#include "access/Access.h"
#include "Strata/Base.h"
#include "access/AccessParts.h"
#include "access/AccessPlan.h"
#include "basics/Texts.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "models/ModelClass.h"
#include "records/Environment.h"
#include "storage/Store.h"

#include <Strata/BaseModels.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		// The sentence an app declared a rule with, in the language asked for; none when it has none there.
		const std::string* TranslatedSentence(const FEnv* Env, const std::string& App, const std::string& Key)
		{
			for (const FAppDef* Definition : Env->ModelRegistry->AllApps())
			{
				if (Definition->Name != App)
				{
					continue;
				}
				for (const FModelDef& Model : Definition->Models)
				{
					for (const FRecordRuleDef& Declared : Model.RecordRules)
					{
						const size_t Comma = Declared.TextKey.find(',');
						if (NameToText(Declared.Key) == Key && Comma != std::string::npos)
						{
							return TextFor(GLang, Declared.TextKey.substr(0, Comma), Declared.TextKey.substr(Comma + 1), Declared.Sentence);
						}
					}
				}
			}
			return nullptr;
		}
	} // namespace

	std::string RuleSentence(FEnv* Env, st_id Rule)
	{
		const Strata::FEnv SystemEnv(&Env->SudoAbi);
		const FRecordset Row = SystemEnv["ir.rule"].Browse({Rule}).Exists();
		std::string Stored = Row.IsEmpty() ? std::string() : std::string(Row.Get("name").AsStr());
		const FRecordset Id = Base::Search(SystemEnv["ir.model.data"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = "ir.rule"}, {.Field = "res_id", .OperatorCode = ST_EQ, .Value = Rule}});
		if (!Id.IsEmpty() && !GLang.IsEmpty())
		{
			if (const std::string* Text = TranslatedSentence(Env, std::string(Id[0].Get("module").AsStr()), std::string(Id[0].Get("name").AsStr())))
			{
				Stored = *Text;
			}
		}
		return Stored;
	}

	namespace
	{
		// Where each record of `Model` is about one field of the record it belongs to (FModelClass::AboutField): the names of
		// that record's fields, once this user may not see one of them; none when they see all. What a field they see was
		// called before is among them: a server of the build before still writes that. A name nothing here knows is not: a
		// server of another build may have written what it calls a field that is hidden.
		std::optional<std::vector<FVal>> SeenOfSome(FEnv* Env, const FModelClass* Model)
		{
			const FModelClass& Asked = RequirePointed(Model);
			const FField* Link = (Asked.AboutField != 0U) && !Env->bAsSystem ? Asked.ThroughLink() : nullptr;
			if (Link == nullptr)
			{
				return std::nullopt;
			}
			std::set<std::string> Seen;
			std::set<std::string> Hidden;
			for (const FField& Field : Link->LinkedModel->Fields)
			{
				std::set<std::string>& Names = FieldShown(Env, Link->LinkedModel, Field) ? Seen : Hidden;
				Names.insert(NameToText(Field.Name));
				Names.insert(Field.Formerly.begin(), Field.Formerly.end());
			}
			if (Hidden.empty())
			{
				return std::nullopt;
			}
			std::vector<FVal> Out;
			for (const std::string& Name : Seen)
			{
				if (!Hidden.contains(Name)) // two fields may say they had one name: it may tell of the hidden one
				{
					Out.push_back(FVal::OfStr(Name));
				}
			}
			return Out;
		}

		// Whether some of the model's records are kept from this user because they are not of the company's own people
		// (FModelClass::InsidersField).
		bool IsKeptFromOutsider(FEnv* Env, const FModelClass* Model)
		{
			return Model->InsidersField != 0U && !Env->bAsSystem && !HasGroup(Env, "base.group_user");
		}
	} // namespace

	bool HasRecordRules(FEnv* Env, const FModelClass* Model, uint32_t Perm)
	{
		if (const FField* Link = RequirePointed(Model).ThroughLink())
		{
			// What hides the record it belongs to, the fields it may be about, what is for insiders alone, and its own records on their way out (417): those
			// of the record it belongs to are among that one's own rules, its own are not, and without them a reader who sees
			// every field would reach the records marked to go. The rest only spares asking for rules where there are none:
			// untested (always so; without "!Env->bAsSystem"; without "!NotOnTheirWayOut(Env, Model).empty()"): rules that hide nothing are asked for
			return HasRecordRules(Env, Link->LinkedModel, ThroughPerm(Perm)) || SeenOfSome(Env, Model) || IsKeptFromOutsider(Env, Model) || (!Env->bAsSystem && !NotOnTheirWayOut(Env, Model).empty());
		}
		if (Env->bAsSystem)
		{
			return false;
		}
		const std::shared_ptr<const FAccessPlan> HeldPlan = PlanOf(Env); // held: a later lookup may replace the one kept
		const FAccessPlan& Plan = *HeldPlan;
		// Records on their way out count as kept from the user, so that the checks that end early without rules see them
		// too: a record loaded before it was marked is not read after (S15).
		// One gate for who reaches a record; asking it costs a copy of what is being deleted, kept by the environment
		// The checks say the same when they are asked for nothing; and of what is on its way out only a record loaded in the
		// instant before another server marks it reaches them.
		// untested (always so; without "!NotOnTheirWayOut): as above
		return Plan.Everywhere->IsNarrowed(Model, Perm) || DiffersByCompany(Plan, Model, Perm) || !NotOnTheirWayOut(Env, Model).empty() || !NoHostSettings(Env, Model).empty();
	}

	FStoreTerm Together(FStoreTerm::EGroup How, std::vector<FStoreTerm> Parts) noexcept
	{
		FStoreTerm Out;
		Out.Group = How;
		Out.Parts = std::move(Parts);
		return Out;
	}

	FStoreTerm Never() noexcept
	{
		return Together(FStoreTerm::Any, {}); // one of no conditions never holds
	}

	std::vector<FStoreTerm> StoreTermsOf(FModelClass* Model, const std::vector<FConstraintDef::FCondition>& Conditions, FEnv* RuleFor)
	{
		const std::vector<st_term> Terms = TermsOf(Conditions);
		const st_domain Domain{.terms = Terms.data(), .n = NumberAs<uint32_t>(Terms.size()), .limit = 0, .offset = 0, .norder = 0, .order = nullptr};
		return (RuleFor != nullptr) ? RuleStoreTerms(RuleFor, Model, Domain) : StoreTerms(Model, Domain);
	}

	namespace
	{
		// One rule as conditions for the store, with the user put in where the rule has a stand-in.
		// A rule no installed app declares chooses no record: its conditions cannot be read back. One that forbids is not asked
		// for its conditions then (TermsOfRights).
		std::vector<FStoreTerm> RuleAsConditions(FEnv* Env, const FAccessPlan& Plan, FModelClass* Model, const FRights::FRule& Rule)
		{
			if (Rule.Definition == nullptr)
			{
				return {Never()};
			}
			std::vector<FConstraintDef::FCondition> Shaped = Rule.Definition->Domain;
			for (FConstraintDef::FCondition& Condition : Shaped)
			{
				if (Condition.Value.Type != ST_ENVREF)
				{
					continue;
				}
				const int64_t Which = Condition.Value.IntValue;
				Condition.Value = FVal{};
				Condition.Value.Type = ST_REF;
				if (Which == ST_ENVREF_COMPANIES)
				{
					Condition.Ids = WorkingIn(Env, Plan);
					if (Condition.OperatorCode == ST_PARENT_OF)
					{
						Condition.Ids = WithParents(Env, Condition.Ids);
						Condition.OperatorCode = ST_IN;
					}
					continue;
				}
				if (Which == ST_ENVREF_USER)
				{
					Condition.Value.IntValue = Env->Who.Uid;
				}
				else
				{
					Condition.Value.IntValue = Which == ST_ENVREF_PARTNER ? Plan.Partner : UserCompany(Env, Plan);
				}
				if (Condition.Value.IntValue <= 0)
				{ // comparing with nothing would choose other records than the rule means
					throw FAccessError("the record rule '" + Rule.Definition->Sentence + "' needs your " + (Which == ST_ENVREF_PARTNER ? "contact" : "company") + ", and your user has none");
				}
			}
			return StoreTermsOf(Model, Shaped, Env);
		}

		// The rules for a model whose records each belong to one of another model, through `Mine`.
		std::vector<FStoreTerm> ThroughTerms(FEnv* Env, const FModelClass* Model, const FField& Mine, uint32_t Perm)
		{
			const FModelClass& Asked = RequirePointed(Model);
			std::vector<FStoreTerm> Out;
			std::vector<FStoreTerm> OfThatOne = ReachTerms(Env, Mine.LinkedModel, ThroughPerm(Perm));
			if (!OfThatOne.empty()) // untested (always so): the condition then holds for every record, and only takes longer
			{                       // "the record it belongs to is in reach"
				FStoreTerm Term;
				Term.Link = std::make_shared<FStoreLink>();
				Term.Link->Kind = FStoreLink::Parent; // untested: it is so from the start
				Term.Link->Table = Mine.LinkedModel->Table;
				Term.Link->Column = Mine.Column;
				Term.Link->Terms = std::move(OfThatOne);
				Out.push_back(std::move(Term));
			}
			// speed: the fields are gone through at every search of such records; the answer could be kept with the user's plan.
			if (std::optional<std::vector<FVal>> Seen = SeenOfSome(Env, Model))
			{ // "and it is about no field at all, or about one this user may see"
				FStoreTerm None;
				None.Column = Asked.RequireField(Asked.AboutField).Column;
				None.OperatorCode = ST_EQ;
				FStoreTerm One = None;
				One.OperatorCode = ST_IN;
				One.Values = std::move(*Seen);
				Out.push_back(Together(FStoreTerm::Any, {std::move(None), std::move(One)}));
			}
			// review: this is all that keeps an internal note from a customer who may see the record it is on.
			if (IsKeptFromOutsider(Env, Model))
			{
				FStoreTerm Inside;
				Inside.Column = Asked.RequireField(Asked.InsidersField).Column;
				Inside.OperatorCode = ST_NE;
				Inside.Value = FVal::OfStr(Asked.InsidersValue);
				Out.push_back(std::move(Inside));
			}
			return Out;
		}
	} // namespace

	std::vector<FStoreTerm> TermsOfRights(FEnv* Env, const FAccessPlan& Plan, FModelClass* Model, uint32_t Perm, const FRights& Rights)
	{
		std::vector<FStoreTerm> Out;
		FStoreTerm Allowing;
		FStoreTerm Forbidding;
		Allowing.Group = Forbidding.Group = FStoreTerm::Any;
		for (const FRights::FRule& Rule : Rights.RulesOf(Model))
		{
			if (((Rule.Perms & Perm) != 0U) && Rule.How != FRights::FRule::EHow::Global)
			{
				if (Rule.How == FRights::FRule::EHow::Forbid && (Rule.Definition == nullptr))
				{ // which records it forbids cannot be said here, so all of them: "none that it chooses" would forbid nothing (531)
					Out.push_back(Never());
					return Out;
				}
				(Rule.How == FRights::FRule::EHow::Allow ? Allowing : Forbidding).Parts.push_back(Together(FStoreTerm::All, RuleAsConditions(Env, Plan, Model, Rule)));
			}
		}
		if (!Allowing.Parts.empty())
		{ // Odoo's: with any rule switched on for the user's roles, a record must meet one of them
			Out.push_back(std::move(Allowing));
		}
		// untested (always so): "not one of none" holds for every record
		if (!Forbidding.Parts.empty())
		{
			FStoreTerm None;
			None.Group = FStoreTerm::Not;
			None.Parts.push_back(std::move(Forbidding));
			Out.push_back(std::move(None));
		}
		return Out;
	}

	namespace
	{
		// Every global rule, one of the rules switched on for the user's roles (if any is), and none of those forbidden to them.
		// Empty under sudo and where no rule covers the operation. Rules inside are compiled with rules off.
		std::vector<FStoreTerm> RuleTerms(FEnv* Env, FModelClass* Model, uint32_t Perm)
		{
			std::vector<FStoreTerm> Out;
			if (!HasRecordRules(Env, Model, Perm)) // untested (never so): what follows then finds no rule, and only takes longer
			{
				return Out;
			}
			const std::shared_ptr<const FAccessPlan> HeldPlan = PlanOf(Env); // held: a later lookup may replace the one kept
			const FAccessPlan& Plan = *HeldPlan;
			for (const FRights::FRule& Rule : Plan.Everywhere->RulesOf(Model))
			{
				if (((Rule.Perms & Perm) != 0U) && Rule.How == FRights::FRule::EHow::Global)
				{
					Out.push_back(Together(FStoreTerm::All, RuleAsConditions(Env, Plan, Model, Rule)));
				}
			}
			std::vector<FStoreTerm> OfRoles = DiffersByCompany(Plan, Model, Perm) ? TermsByCompany(Env, Plan, Model, Perm) : TermsOfRights(Env, Plan, Model, Perm, *Plan.Everywhere);
			Out.insert(Out.end(), std::make_move_iterator(OfRoles.begin()), std::make_move_iterator(OfRoles.end()));
			return Out;
		}
	} // namespace

	std::vector<FStoreTerm> ReachTerms(FEnv* Env, FModelClass* Model, uint32_t Perm)
	{
		const FField* Mine = RequirePointed(Model).ThroughLink();
		std::vector<FStoreTerm> Terms = (Mine != nullptr) ? ThroughTerms(Env, Model, *Mine, Perm) : RuleTerms(Env, Model, Perm);
		std::ranges::move(NotOnTheirWayOut(Env, Model), std::back_inserter(Terms));
		std::ranges::move(NoHostSettings(Env, Model), std::back_inserter(Terms));
		return Terms;
	}

	std::string OutOfReach(const FModelClass* Model, uint32_t Perm, const std::vector<st_id>& Ids)
	{
		if (HasFlag(Perm, ST_PERM_CREATE))
		{
			return "you may not create this " + Model->Description + " record: the record rules of your roles leave it out (" + Model->NameText + ")";
		}
		std::string List;
		for (size_t Index = 0; Index < Ids.size() && Index < 5; ++Index)
		{
			List += ((Index != 0U) ? ", " : "") + std::to_string(Ids.at(Index));
		}
		const bool bOne = Ids.size() == 1;
		const char* What = "change";
		if (!HasFlag(Perm, ST_PERM_WRITE))
		{
			What = HasFlag(Perm, ST_PERM_UNLINK) ? "delete" : "read";
		}
		return std::string(bOne ? "record " : "records ") + Model->NameText + "(" + List + (Ids.size() > 5 ? ", ..." : "") + ")" + (bOne ? " does" : " do") + " not exist, or you may not " + What +
		       (bOne ? " it" : " them");
	}

	namespace
	{
		// Throws an FAccessError unless every one of these records is there and meets the conditions.
		void RequireMeeting(FEnv* Env, const FModelClass* Model, uint32_t Perm, const std::vector<st_id>& Ids, std::vector<FStoreTerm> Terms)
		{
			FStoreTerm Among;
			Among.Column = "id";
			Among.OperatorCode = ST_IN;
			Among.Ids = Ids;
			std::ranges::stable_sort(Among.Ids);
			Among.Ids.erase(std::ranges::unique(Among.Ids).begin(), Among.Ids.end());
			const std::vector<st_id> Wanted = Among.Ids;
			Terms.push_back(std::move(Among));
			Flush(Env); // a rule may read a stored computed value
			// access: this is the check: the rules, asked of storage for exactly these records
			std::vector<st_id> Found = RequirePointed(Env).Store().Search(Model->Table, Terms, FStorePage{});
			if (Found.size() < Wanted.size())
			{
				std::ranges::stable_sort(Found);
				std::vector<st_id> Missing;
				std::ranges::set_difference(Wanted, Found, std::back_inserter(Missing));
				throw FAccessError(OutOfReach(Model, Perm, Missing));
			}
		}

		// The name of a company is its contact's, and a user's name and address are theirs: an AI agent, which may touch neither
		// companies nor users, does not change them by way of the contact either.
		void RequireNobodysContact(FEnv* Env, const FModelClass* Model, uint32_t Perm, const std::vector<st_id>& Ids)
		{
			if (Env->bAsSystem || !Env->Who.Agent || (!HasFlag(Perm, ST_PERM_WRITE) && !HasFlag(Perm, ST_PERM_UNLINK)) || Model->NameText != "res.partner")
			{
				return;
			}
			const Strata::FEnv SystemEnv(&Env->SudoAbi);
			for (const char* Whose : {"res.company", "res.users"})
			{
				if (Base::SearchCount(SystemEnv[Whose], FDomain{{.Field = "partner_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Ids)}}.WithArchived()) > 0)
				{
					throw FAccessError("the contact of a company or of a user is not changed by an AI agent");
				}
			}
		}
	} // namespace

	void RequireRows(FEnv* Env, FModelClass* Model, uint32_t Perm, const std::vector<st_id>& Ids)
	{
		RequireNobodysContact(Env, Model, Perm, Ids);
		// What the framework deletes with another record may be on its way out: the system is refused nothing.
		std::vector<FStoreTerm> Terms = Env->bAsSystem ? std::vector<FStoreTerm>() : ReachTerms(Env, Model, Perm);
		if (!Ids.empty() && !Terms.empty()) // untested (without "!Ids.empty()"): storage is then asked for none of no records
		{
			RequireMeeting(Env, Model, Perm, Ids, std::move(Terms));
		}
	}

	bool HasCompanyRights(FEnv* Env, const FModelClass* Model, uint32_t Perm)
	{
		return !Env->bAsSystem && (RequirePointed(Model).ThroughLink() == nullptr) && DiffersByCompany(*PlanOf(Env), Model, Perm);
	}

	void RequireCompanyRights(FEnv* Env, FModelClass* Model, uint32_t Perm, const std::vector<st_id>& Ids)
	{
		RequireMeeting(Env, Model, Perm, Ids, TermsByCompany(Env, *PlanOf(Env), Model, Perm, false));
	}
} // namespace Strata::Core
