// Strata: finding, locking and writing down for the files that check who somebody is (AuthParts.h).
#include "login/AuthParts.h"
#include "access/Access.h"
#include "access/AccessPlan.h"
#include "login/TwoFactor.h"

#include <Strata/BaseModels.h>
#include <algorithm>

namespace Strata::Core::Auth
{
	FRecordset MakeKeyRow(const Strata::FEnv& System, const char* Model, const FVals& Values)
	{
		const FMakingKeysToLogIn Making;
		return Base::Create(System[Model], Values);
	}

	void ChangeKeyRows(const FRecordset& Rows, const FVals& Values)
	{
		const FMakingKeysToLogIn Making;
		Base::Write(Rows, Values);
	}

	void Note(const Strata::FEnv& System, st_id Uid, const char* What, st_id By)
	{
		Base::Create(System["res.users.history"], System.Vals({{"user_id", FValue::Ref(Uid)}, {"what", What}, {"by_id", By ? FValue::Ref(By) : FValue()}}));
	}

	void LockUser(const Strata::FEnv& System, st_id Uid)
	{
		// access: the system's own lookup, and nothing is read by it
		Core::Owner(System.Raw())->Store().LockRow("res_users", Uid);
	}

	void LockUsers(const Strata::FEnv& System, st_id One, st_id Other)
	{
		LockUser(System, std::min(One, Other));
		LockUser(System, std::max(One, Other));
	}

	std::shared_ptr<const FAccessPlan> PlanOfUser(const Strata::FEnv& System, st_id Uid)
	{
		std::shared_ptr<const FAccessPlan> Plan;
		WorkAsUser(*Owner(System.Raw()), Uid, [&](FEnv& AsUser)
		{ Plan = PlanOf(&AsUser); });
		return Plan;
	}

	FRecordset UserByLogin(const Strata::FEnv& Env, std::string_view Login)
	{
		return Login.empty() ? Env["res.users"] : Base::Search(Env["res.users"], FDomain{{"login", ST_EQ, Login}});
	}

	FUserAsChecked::FUserAsChecked(const FRecordset& User)
		: Uid(User.Id()), Was(ReadNow(User))
	{
	}

	std::string FUserAsChecked::ReadNow(const FRecordset& User)
	{
		FSystem SystemLogin;
		const bool bTwoSteps = TwoFactor::IsOn(SystemLogin.Env, User.Id());
		return std::string(User.Get("password").AsStr()) + (User.Get("active").AsBool() ? " active" : " archived") + (User.Get("must_change_password").AsBool() ? " given" : " own") + (bTwoSteps ? " two steps" : " one step");
	}

	bool FUserAsChecked::StillHolds(const Strata::FEnv& System) const
	{
		LockUser(System, Uid);
		FSystem Now;
		return ReadNow(Now.Env["res.users"].Browse({Uid})) == Was;
	}
} // namespace Strata::Core::Auth
