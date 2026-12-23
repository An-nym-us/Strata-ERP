// Strata: checking and changing passwords.
#include "login/Passwords.h"

#include "basics/Crypto.h"
#include "login/AuthParts.h"
#include "login/LoginSlowdown.h"
#include "login/PasswordLine.h"

#include <Strata/BaseModels.h>
#include <algorithm>
#include <atomic>

namespace Strata::Core::Auth
{
	namespace
	{
		constexpr const char* SameAsBefore = "the new password is the old one";
		std::atomic<uint64_t> GChecks{0};

		// A kept password nobody has: checking against it takes as long as checking a real one,
		// so an unknown login cannot be told from a wrong password by the clock.
		const std::string& NobodysPassword()
		{
			static const std::string Kept = Crypto::HashPassword(Crypto::NewToken());
			return Kept;
		}

		// One run of the password hash, counted (tests see that every refusal ran one).
		bool IsPasswordRight(std::string_view Password, const std::string& Kept, bool& bReplace)
		{
			++GChecks;
			return Crypto::CheckPassword(Password, Kept, bReplace);
		}

		// The password was right, but what was asked was not acceptable: Why says so.
		FChange Settled(FChange Out)
		{
			if (!Out.Why.empty())
			{
				Out.Result = EResult::Refused;
			}
			return Out;
		}

		// Keeps a password the user chose. Writing it ends every session of theirs (res.users'
		// write), so the one at work, of `Token`, starts anew under the token this leaves in Out.
		void Renew(Strata::FEnv& Env, const FRecordset& User, std::string_view Token, std::string_view New, FChange& Out)
		{
			const FSessionRows Sessions(Env);
			const FRecordset Passkey = Sessions.Login(Token).Related("passkey_id");
			Base::Write(User, Env.Vals({{"password", New}, {"must_change_password", false}}));
			Out.Token = Sessions.AddLogin(User.Id(), {Sessions.LifeOf(User.Id()), 0, Passkey.IsEmpty() ? 0 : Passkey.Id(), {}}).Token;
			Note(Env, User.Id(), "password_changed", User.Id());
			Env.Commit();
		}
	} // namespace

	std::string PasswordProblem(const Strata::FEnv& Env, std::string_view Login, std::string_view New)
	{
		// What the settings ask for, and never under MinPassword whatever is kept there.
		const size_t Least = static_cast<size_t>(std::max<int64_t>(MinPassword, Env.Setting("password_minlength").AsInt()));
		const size_t Characters = static_cast<size_t>(std::count_if(New.begin(), New.end(), [](unsigned char Character)
		{
			return (Character & 0xC0) != 0x80; // a UTF-8 character's first byte
		}));
		if (Characters < Least)
		{
			return "a password has " + std::to_string(Least) + " characters or more";
		}
		if (Lower(New) == Lower(Login))
		{
			return "the password may not be the login";
		}
		return {};
	}

	void MakeNobodysPassword()
	{
		NobodysPassword();
	}

	uint64_t PasswordChecks()
	{
		return GChecks.exchange(0);
	}

	std::string KeptPasswordOf(const FRecordset& User)
	{
		// untested (without "User.Id() != 1"): the system user stays archived (res.users refuses otherwise); kept should that change
		const bool bMay = !User.IsEmpty() && User.Id() != 1 && User.Get("active").AsBool();
		return std::string(bMay ? User.Get("password").AsStr() : std::string_view());
	}

	bool IsPasswordKept(std::string_view Password, const std::string& Kept, bool& bReplace)
	{
		return IsPasswordRight(Password, Kept.empty() || Password.empty() ? NobodysPassword() : Kept, bReplace);
	}

	bool IsPasswordOf(const FRecordset& User, std::string_view Password, bool& bReplace)
	{
		return IsPasswordKept(Password, KeptPasswordOf(User), bReplace);
	}

	namespace
	{
		// Whether `Password` is the user's own: then `Right` is what the user was as it was read. Read in a transaction that
		// ends before the hash, which runs with a turn of the line for it (PasswordLine.h) and nothing open, as a login's
		// does. Gives whether it had a turn.
		bool CheckOwnPassword(st_id Uid, std::string_view Password, std::optional<FUserAsChecked>& Right)
		{
			std::optional<FUserAsChecked> Checked;
			std::string Kept;
			{
				FSystem Before;
				const FRecordset User = Before.Env["res.users"].Browse({Uid}).Exists();
				Kept = KeptPasswordOf(User);
				if (!User.IsEmpty())
				{
					Checked.emplace(User);
				}
			}
			const FPasswordTurn Turn({Uid, {}}, nullptr);
			if (Turn.Got != ETurn::Mine)
			{
				return false;
			}
			bool bReplace = false;
			// untested (without "Checked"): no password is right for a user who is not there (KeptPasswordOf); kept should that change
			if (IsPasswordKept(Password, Kept, bReplace) && Checked)
			{
				Right.emplace(*Checked);
			}
			return true;
		}
	} // namespace

	EResult WithOwnPassword(const FAsker& By, std::string_view Password, const std::function<void(Strata::FEnv&, const FRecordset&)>& Then)
	{
		EResult Right = EResult::Ok;                                                                               // what comes of a right password
		const std::optional<EOutcome> Outcome = Slowdown().Check("own\n" + std::to_string(By.Uid), By.Uid, {}, [&] // a logged-in person waits in places of their own, wherever they are
		{
			std::optional<FUserAsChecked> Checked;
			if (!CheckOwnPassword(By.Uid, Password, Checked))
			{
				Right = EResult::Busy;
				return EOutcome::Half; // nothing was checked: no failure
			}
			if (!Checked)
			{
				return EOutcome::Wrong;
			}
			// Checking takes a while, and the password may be another by now: whoever knew the old one is too late.
			FSystem SystemLogin;
			LockUsers(SystemLogin.Env, By.Uid, By.About ? By.About : By.Uid);
			const FRecordset User = SystemLogin.Env["res.users"].Browse({By.Uid}).Exists();
			if (!Checked->StillHolds(SystemLogin.Env))
			{
				return EOutcome::Wrong;
			}
			if (FSessionRows(SystemLogin.Env).Login(By.Token).IsEmpty())
			{
				Right = EResult::LoggedOut;
			}
			else if (By.bAsManager && !Strata::FEnv(Host::NewEnvAs(By.Uid).get()).HasGroup("base.group_erp_manager"))
			{
				Right = EResult::NotAllowed;
			}
			else
			{
				Then(SystemLogin.Env, User);
			}
			return EOutcome::Right;
		});
		return !Outcome ? EResult::Busy : *Outcome == EOutcome::Wrong ? EResult::Wrong
		                                                              : Right;
	}

	FChange ChangePassword(const FAsker& By, std::string_view Old, std::string_view New)
	{
		FChange Out;
		Out.Result = WithOwnPassword(By, Old, [&](Strata::FEnv& Env, const FRecordset& User)
		{
			Out.Why = New == Old ? SameAsBefore : PasswordProblem(Env, User.Get("login").AsStr(), New);
			if (Out.Why.empty())
			{
				Renew(Env, User, By.Token, New, Out);
			}
		});
		return Settled(Out);
	}

	FChange ChooseFirstPassword(st_id Uid, std::string_view Token, std::string_view New)
	{
		FChange Out;
		Out.Result = EResult::Refused;
		FSystem SystemLogin;
		const FRecordset User = SystemLogin.Env["res.users"].Browse({Uid}).Exists();
		if (User.IsEmpty() || !User.Get("must_change_password").AsBool())
		{ // read here, not taken from the request: without the old password nobody else's is changed
			Out.Why = "this password was chosen already: log in with it";
			return Out;
		}
		Out.Why = PasswordProblem(SystemLogin.Env, User.Get("login").AsStr(), New);
		bool bReplace = false;
		if (Out.Why.empty() && IsPasswordOf(User, New, bReplace))
		{
			Out.Why = SameAsBefore;
		}
		// Their login ended with the password it was made with: only whoever came in by the one that counts now goes on.
		// untested (without "Out.Why.empty()"): it is refused for either reason
		if (Out.Why.empty() && (!FUserAsChecked(User).StillHolds(SystemLogin.Env) || FSessionRows(SystemLogin.Env).Login(Token).IsEmpty()))
		{
			Out.Why = "this password was changed meanwhile: log in again";
		}
		if (Out.Why.empty())
		{
			Renew(SystemLogin.Env, User, Token, New, Out);
			Out.Result = EResult::Ok;
		}
		return Out;
	}

	FChange GivePassword(const FAsker& By, std::string_view OwnPassword, st_id ToUid, std::string_view New)
	{
		FChange Out;
		Out.Result = WithOwnPassword({By.Uid, By.Token, true, ToUid}, OwnPassword, [&](Strata::FEnv& Env, const FRecordset&)
		{
			const FRecordset User = Env["res.users"].Browse({ToUid}).Exists();
			const bool bNobodys = ToUid == 1 || ToUid == Env.Ref("base.user_public", false).Id(); // the system's and the stranger's
			Out.Why = User.IsEmpty() || bNobodys ? "there is no such user who can log in" : PasswordProblem(Env, User.Get("login").AsStr(), New);
			if (Out.Why.empty())
			{
				Base::Write(User, Env.Vals({{"password", New}, {"must_change_password", true}}));
				Note(Env, ToUid, "password_given", By.Uid);
				Env.Commit();
			}
		});
		return Settled(Out);
	}

	std::string MadeUpPassword()
	{
		return Crypto::Hex(Crypto::RandomBytes(8));
	}

	bool SetPassword(std::string_view Login, std::string_view New, std::string& ErrorText)
	{
		FSystem SystemLogin;
		const FRecordset User = UserByLogin(SystemLogin.Env, Login);
		if (User.IsEmpty() || User.Id() == 1)
		{
			ErrorText = "there is no user with the login '" + std::string(Login) + "' who can log in";
			return false;
		}
		ErrorText = PasswordProblem(SystemLogin.Env, Login, New);
		if (!ErrorText.empty())
		{
			return false;
		}
		LockUser(SystemLogin.Env, User.Id());
		Base::Write(User, SystemLogin.Env.Vals({{"password", New}, {"must_change_password", false}}));
		Note(SystemLogin.Env, User.Id(), "password_set", 0);
		SystemLogin.Env.Commit();
		return true;
	}
} // namespace Strata::Core::Auth
