// Roles that count in chosen companies only (res.groups.limit): which of a person's roles count where, and how the
// records of a model are held each to the rights its own company gives. Where nobody's role is limited none of this is
// asked (FAccessPlan::InCompany is empty).
#include "access/Access.h"
#include "Strata/Base.h"
#include "access/AccessParts.h"
#include "access/AccessPlan.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "storage/Store.h"

#include <Strata/BaseModels.h>

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace Strata::Core
{
	FRoleLimits::FRoleLimits(const FRecordset& User)
	{
		const FContextScope Archived = User.Env().WithContext({{"active_test", false}}); // a role goes on counting in a company put away
		const FRecordset Limits = User.Related("role_limit_ids");
		for (uint32_t Index = 0; Index < Limits.Num(); ++Index)
		{
			const std::vector<st_id> Companies = Limits[Index].Related("company_ids").Ids();
			CompaniesOf[Limits[Index].Related("group_id").Id()] = std::set<st_id>(Companies.begin(), Companies.end()); // none left: it counts nowhere
		}
	}

	std::vector<st_id> FRoleLimits::RolesCountingIn(const std::vector<st_id>& Held, st_id Company) const
	{
		std::vector<st_id> Out;
		std::ranges::copy_if(Held, std::back_inserter(Out), [&](st_id Role)
		{
			const auto Limit = CompaniesOf.find(Role);
			return Limit == CompaniesOf.end() || Limit->second.contains(Company);
		});
		return Out;
	}

	namespace
	{
		// Whether one of the roles may change who may do what: whoever can, could free themselves of any limit.
		bool ChangesAccess(const Strata::FEnv& SystemEnv, const std::set<st_id>& Roles)
		{
			static constexpr auto Deciding = FixedSet<std::string_view>({"res.users", "res.groups", "res.groups.limit", "ir.model.access", "ir.rule"});
			const std::vector<st_id> Held(Roles.begin(), Roles.end()); // the condition points into it
			const FDomain Theirs{{.Field = "group_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Held)}};
			const FDomain Everybodys{{.Field = "group_id", .OperatorCode = ST_EQ, .Value = FValue()}};
			const FRecordset Rows = Base::Search(SystemEnv["ir.model.access"], (Theirs || Everybodys) && FDomain{{.Field = "mode", .OperatorCode = ST_EQ, .Value = "allow"}});
			for (uint32_t Index = 0; Index < Rows.Num(); ++Index)
			{
				const FRecordset Row = Rows[Index];
				if ((Row.Get("perm_write").AsBool() || Row.Get("perm_create").AsBool() || Row.Get("perm_unlink").AsBool()) && Deciding.contains(Row.Related("model_id").Get("model").AsStr()))
				{
					return true;
				}
			}
			return false;
		}
	} // namespace

	bool DecidesAccess(const Strata::FEnv& SystemEnv, const std::set<st_id>& Roles)
	{
		const FRecordset Managers = SystemEnv.Ref("base.group_erp_manager", false);
		return (!Managers.IsEmpty() && (Roles.contains(Managers.Id()))) || ChangesAccess(SystemEnv, Roles);
	}

	std::vector<const FRights*> RightsAtWork(FEnv* Env, const FAccessPlan& Plan, bool bParents)
	{
		std::vector<st_id> Working = WorkingIn(Env, Plan);
		if (const std::optional<st_id> Given = CompanyGiven(Env); Given && ((*Given) != 0))
		{ // what is done for a company is asked of the roles that count there
			Working.push_back(*Given);
		}
		std::vector<const FRights*> Out;
		for (const st_id Company : bParents ? WithParents(Env, Working) : Working)
		{
			const FRights* const Rights = Plan.RightsIn(Company);
			// untested (always so): the same rights would be asked twice, which only takes longer
			if (std::ranges::find(Out, Rights) == Out.end())
			{
				Out.push_back(Rights);
			}
		}
		return Out.empty() ? std::vector<const FRights*>{Plan.Everywhere.get()} : Out;
	}

	namespace
	{
		// How a record's company is found, as a search names it: the field that says it, or what the rule that keeps the
		// model's records apart by company looks at ("order_id.company_id"). Null: the model says nothing of companies.
		st_name PathToCompany(const FAccessPlan& Plan, const FModelClass* Model)
		{
			if (Model->NameText == "res.company")
			{
				return MakePermanentName("id");
			}
			const FField* const Own = CompanyField(Model);
			if ((Own != nullptr) && (Own->Stored() || !Own->Computed()))
			{
				return Own->Name;
			}
			for (const FRights::FRule& Rule : Plan.Everywhere->RulesOf(Model))
			{
				if (Rule.How != FRights::FRule::EHow::Global || (Rule.Definition == nullptr))
				{
					continue;
				}
				for (const FConstraintDef::FCondition& Condition : Rule.Definition->Domain)
				{
					if (Condition.Value.Type == ST_ENVREF && Condition.Value.IntValue == ST_ENVREF_COMPANIES)
					{
						return Condition.Field;
					}
				}
			}
			return 0;
		}

		// The rules for `Perm`: those of everybody are the same in every company.
		std::vector<std::pair<st_id, FRights::FRule::EHow>> RulesFor(const FRights& Rights, const FModelClass* Model, uint32_t Perm)
		{
			std::vector<std::pair<st_id, FRights::FRule::EHow>> Out;
			for (const FRights::FRule& Rule : Rights.RulesOf(Model))
			{
				// untested (without "(Rule.Perms & Perm)"; always so): a difference in another operation would be looked into for nothing
				if ((Rule.Perms & Perm) != 0U)
				{
					Out.emplace_back(Rule.Id, Rule.How);
				}
			}
			return Out;
		}

		// "The record belongs to one of these companies." One whose company cannot be told belongs to none.
		std::vector<FStoreTerm> BelongsTo(FModelClass* Model, st_name Path, const std::vector<st_id>& Companies)
		{
			return StoreTermsOf(Model, {{.Field = Path, .OperatorCode = ST_IN, .Value = FVal{}, .Ids = Companies}});
		}

		// What some rights ask of a record for `Perm`; nothing: every record is theirs.
		std::vector<FStoreTerm> AskedBy(FEnv* Env, const FAccessPlan& Plan, FModelClass* Model, uint32_t Perm, const FRights& Rights, bool bRules)
		{
			if (!Rights.MayDo(Model, Perm))
			{
				return {Never()};
			}
			return bRules ? TermsOfRights(Env, Plan, Model, Perm, Rights) : std::vector<FStoreTerm>();
		}
	} // namespace

	bool IsOfCompanies(const FAccessPlan& Plan, const FModelClass* Model)
	{
		return PathToCompany(Plan, Model) != 0;
	}

	bool DiffersByCompany(const FAccessPlan& Plan, const FModelClass* Model, uint32_t Perm)
	{
		const FRights& Usual = *Plan.Everywhere;
		return std::ranges::any_of(Plan.InCompany, [&](const auto& One)
		{ return One.second->MayDo(Model, Perm) != Usual.MayDo(Model, Perm) || RulesFor(*One.second, Model, Perm) != RulesFor(Usual, Model, Perm); }); // untested (always so): where the rights are the same the records are held to the same, which only takes longer
	}

	std::vector<FStoreTerm> TermsByCompany(FEnv* Env, const FAccessPlan& Plan, FModelClass* Model, uint32_t Perm, bool bRules)
	{
		const st_name Path = PathToCompany(Plan, Model);
		std::vector<FStoreTerm> Out;
		std::map<std::pair<bool, const FRights*>, std::vector<st_id>> Companies; // where the same is held; the user's own apart
		std::vector<st_id> All;
		for (const auto& [Company, Rights] : Plan.InCompany)
		{
			Companies[{Plan.MayWorkIn(Company), Rights.get()}].push_back(Company);
			All.push_back(Company);
		}
		for (const auto& [Which, Where] : Companies)
		{
			const auto& [bOwn, Rights] = Which;
			std::vector<FStoreTerm> Asked = (Path != 0U) ? AskedBy(Env, Plan, Model, Perm, *Rights, bRules) : std::vector<FStoreTerm>();
			// untested (always so): of nothing asked every record is let through
			if (!Asked.empty())
			{
				std::vector<FStoreTerm> Ways{Together(FStoreTerm::Not, BelongsTo(Model, Path, Where)), Together(FStoreTerm::All, std::move(Asked))};
				if (!bOwn)
				{
					Ways.push_back(Together(FStoreTerm::All, BelongsTo(Model, Path, Plan.Companies)));
				}
				Out.push_back(Together(FStoreTerm::Any, std::move(Ways)));
			}
		}
		for (const FRights* Rights : RightsAtWork(Env, Plan))
		{ // what is no company's, or every one's
			std::vector<FStoreTerm> Asked = AskedBy(Env, Plan, Model, Perm, *Rights, bRules);
			if (Path == 0U)
			{
				Out.insert(Out.end(), std::make_move_iterator(Asked.begin()), std::make_move_iterator(Asked.end()));
			}
			// untested (always so): of nothing asked every record is let through
			else if (!Asked.empty())
			{
				Out.push_back(Together(FStoreTerm::Any, {Together(FStoreTerm::All, BelongsTo(Model, Path, All)), Together(FStoreTerm::All, std::move(Asked))}));
			}
		}
		return Out;
	}
} // namespace Strata::Core
