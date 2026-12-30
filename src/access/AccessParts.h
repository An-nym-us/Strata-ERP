// What the files about rights share with each other and nobody else: how the rights of the companies worked in are asked
// (WorkingCompanies.cpp, AccessCompanies.cpp) and how rights and rules become conditions for the store (RecordRules.cpp).
#pragma once

#include "access/Access.h"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace Strata::Core
{

	// The public user, as whom whoever is not logged in reads what is published. It is archived only so
	// that nobody ever logs in as it, and still holds its one role (base.group_public) and that role's rights; every other
	// archived user holds no role and is allowed nothing (S14).
	inline bool IsPublicUser(const Strata::FEnv& SystemEnv, const FRecordset& User)
	{
		return !User.IsEmpty() && User.Id() == SystemEnv.Ref("base.user_public", false).Id();
	}

	// ---- roles that count in chosen companies only (AccessCompanies.cpp) ----

	// The roles a person holds in chosen companies only, and those companies.
	class FRoleLimits
	{
	public:
		explicit FRoleLimits(const FRecordset& User);
		[[nodiscard]] bool IsEmpty() const noexcept
		{
			return CompaniesOf.empty();
		}
		[[nodiscard]] bool Has(st_id Role) const
		{
			return CompaniesOf.contains(Role);
		}
		// Those of `Held` that count in the company; 0: those that count in every company.
		[[nodiscard]] std::vector<st_id> RolesCountingIn(const std::vector<st_id>& Held, st_id Company) const;

	private:
		std::map<st_id, std::set<st_id>> CompaniesOf{};
	};
	// Whether one of these roles (with their bases) manages users, or may change who may do what.
	bool DecidesAccess(const Strata::FEnv& SystemEnv, const std::set<st_id>& Roles);

	// The functions here that take a plan answer from that one and never ask for it anew (PlanOf): when somebody else's
	// change of rights is committed in between, asking again frees the one the caller is still reading.

	// What the user holds in the companies they are working in, the one the context names with them, each different set
	// of rights once; with `bParents`, also in the companies those are branches of, whose shared records they see.
	std::vector<const FRights*> RightsAtWork(FEnv* Env, const FAccessPlan& Plan, bool bParents = false);
	// Whether something holds in every company the user is working in.
	template <class FHolds>
	bool HoldsAtWork(FEnv* Env, const FHolds& Holds, bool bParents = false)
	{
		const std::shared_ptr<const FAccessPlan> HeldPlan = PlanOf(Env); // held: a later lookup may replace the one kept
		const FAccessPlan& Plan = *HeldPlan;
		if (Plan.InCompany.empty())
		{
			return Holds(*Plan.Everywhere);
		}
		const std::vector<const FRights*> All = RightsAtWork(Env, Plan, bParents);
		return std::all_of(All.begin(), All.end(), [&](const FRights* Rights)
		{ return Holds(RequirePointed(Rights)); });
	}
	// Whether the model's records are each some company's, so that the rights on them can differ from one to the next.
	bool IsOfCompanies(const FAccessPlan& Plan, const FModelClass* Model);
	// Whether what the user may do with the model differs from company to company.
	bool DiffersByCompany(const FAccessPlan& Plan, const FModelClass* Model, uint32_t Perm);

	// ---- companies (WorkingCompanies.cpp) ----

	// The companies the user is working in, as their plan says which are theirs.
	std::vector<st_id> WorkingIn(FEnv* Env, const FAccessPlan& Plan);
	// The company the context names to work for, whether or not it is the user's: 0 for none, nothing when it names none.
	std::optional<st_id> CompanyGiven(const FEnv* Env);
	// The field that says which companies a model's records belong to: company_ids (several)
	// or company_id (one), a link to res.company. Null: its records are every company's.
	const FField* CompanyField(const FModelClass* Model);

	// ---- conditions for the store (RecordRules.cpp) ----

	// What must be allowed on the record that one of a model belongs to (FModelClass::Through), for
	// `Perm` to be allowed on its own: reading for reading, changing for anything else.
	constexpr uint32_t ThroughPerm(uint32_t Perm) noexcept
	{
		return (HasFlag(Perm, ST_PERM_READ) ? uint32_t{ST_PERM_READ} : 0U) | (HasFlag(Perm, ~uint32_t{ST_PERM_READ}) ? uint32_t{ST_PERM_WRITE} : 0U);
	}
	// Several conditions as one: all of them, any of them, or not all of them.
	FStoreTerm Together(FStoreTerm::EGroup How, std::vector<FStoreTerm> Parts) noexcept;
	// A condition no record meets.
	FStoreTerm Never() noexcept;
	// Conditions as a rule declares them, for the store. `RuleFor`: the rule is asked for there, and a link of it leads to no
	// record that a big delete has marked.
	std::vector<FStoreTerm> StoreTermsOf(FModelClass* Model, const std::vector<FConstraintDef::FCondition>& Conditions, FEnv* RuleFor = nullptr);
	// The rules some roles switch on, those that hold for everyone apart: one that allows must hold, and none that
	// forbids. Nothing to ask: empty.
	std::vector<FStoreTerm> TermsOfRights(FEnv* Env, const FAccessPlan& Plan, FModelClass* Model, uint32_t Perm, const FRights& Rights);
	// The same where rights differ by company: each record is held to the rights in its own company (of several, in each
	// that is the user's; a company that is not theirs is asked about only where none is: otherwise a refusal would
	// tell that there is such a company), and one of no company to those in every company worked in. Without `bRules` only the
	// operation itself is asked for.
	std::vector<FStoreTerm> TermsByCompany(FEnv* Env, const FAccessPlan& Plan, FModelClass* Model, uint32_t Perm, bool bRules = true);
} // namespace Strata::Core
