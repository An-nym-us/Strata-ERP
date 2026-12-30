// Strata: finding, locking and writing down for the files that check who somebody is (AuthParts.h).
#include "login/AuthParts.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "access/Access.h"
#include "access/AccessPlan.h"
#include "login/TwoFactor.h"
#include "records/Environment.h"
#include "storage/Store.h"

#include <atomic>
#include <memory>

#include <Strata/BaseModels.h>
#include <algorithm>

namespace Strata::Core::Auth
{
	constinit std::atomic<int> GLongestWaitForUser{10'000};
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
		Base::Create(System["res.users.history"], System.Vals({{"user_id", FValue::Ref(Uid)}, {"what", What}, {"by_id", (By != 0) ? FValue::Ref(By) : FValue()}}));
	}

	void LockUser(const Strata::FEnv& System, st_id Uid)
	{
		// Another request may hold the row for as long as it likes (its person writes the user, and then goes on), and whoever
		// waits holds a connection of the server's: not for long.
		IStore& Store = Core::Owner(System.Raw())->Store();
		Store.LimitLockWait(GLongestWaitForUser);
		// access: the system's own lookup, and nothing is read by it
		Store.LockRow("res_users", Uid);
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
		return Login.empty() ? Env["res.users"] : Base::Search(Env["res.users"], FDomain{{.Field = "login", .OperatorCode = ST_EQ, .Value = Login}});
	}

	FRecordset UserToChange(const Strata::FEnv& System, st_id By, st_id Uid)
	{
		FRecordset User = System["res.users"].Browse({Uid}).Exists();
		if (!User.IsEmpty() && Uid != By)
		{
			const Host::FEnvPtr Asker = Host::NewEnvAs(By);
			try
			{
				Strata::FEnv(Asker.get())["res.users"].Browse({Uid}).CheckAccess(EPerm::Write);
			}
			catch (const FAccessError&)
			{
				User = System["res.users"];
			}
		}
		return User;
	}

	bool MayTakeFrom(const Strata::FEnv& System, st_id By, st_id Whose, bool bAsManager)
	{
		// review: this line alone decides who ends another's logins, keys and two-factor login: every caller, and what it says as bAsManager
		return Whose == By || (bAsManager && !UserToChange(System, By, Whose).IsEmpty());
	}

	bool MaySeeUser(st_id By, st_id Uid)
	{
		const Host::FEnvPtr Handle = Host::NewEnvAs(By); // access: whoever manages users reads as themself
		return !Base::Search(Strata::FEnv(Handle.get())["res.users"], FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Uid)}}.WithArchived()).IsEmpty();
	}

	FUserAsChecked::FUserAsChecked(const FRecordset& User)
		: Uid(User.Id()), Was(ReadNow(User))
	{
	}

	std::string FUserAsChecked::ReadNow(const FRecordset& User)
	{
		FSystem const SystemLogin;
		const bool bTwoSteps = TwoFactor::IsOn(SystemLogin.Env, User.Id());
		return std::string(User.Get("password").AsStr()) + (User.Get("active").AsBool() ? " active" : " archived") + (User.Get("must_change_password").AsBool() ? " given" : " own") + (bTwoSteps ? " two steps" : " one step");
	}

	bool FUserAsChecked::StillHolds(const Strata::FEnv& System) const
	{
		LockUser(System, Uid);
		FSystem const Now;
		// review: a second connection while the first keeps the user's row: many logins at once with few connections, and what this one sees
		return ReadNow(Now.Env["res.users"].Browse({Uid})) == Was;
	}
} // namespace Strata::Core::Auth
