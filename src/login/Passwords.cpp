// Strata: checking and changing passwords.
#include "login/Passwords.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "basics/FixedLetters.h"
#include "basics/Values.h"
#include "login/Auth.h"
#include "login/SessionRows.h"

#include "basics/Crypto.h"
#include "login/AuthParts.h"
#include "login/LoginSlowdown.h"
#include "login/PasswordLine.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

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
		std::string NobodysPassword()
		{
			static const TFixedLetters<200> Kept(Crypto::HashPassword(Crypto::NewToken()));
			return std::string(std::string_view(Kept));
		}

		// One run of the password hash, counted (tests see that every refusal ran one).
		bool IsPasswordRight(std::string_view Password, const std::string& Kept, bool& bReplace)
		{
			++GChecks;
			return Crypto::CheckPassword(Password, Kept, bReplace);
		}

		// Keeps a password the user chose. Writing it ends every session of theirs (res.users'
		// write), so the one at work, of `Token`, starts anew under the token this leaves in Out.
		void Renew(const Strata::FEnv& Env, const FRecordset& User, std::string_view Token, std::string_view New, FChange& Out)
		{
			const FSessionRows Sessions(Env);
			const FRecordset Passkey = Sessions.Login(Token).Related("passkey_id");
			Base::Write(User, Env.Vals({{"password", New}, {"must_change_password", false}}));
			Out.Token = Sessions.AddLogin(User.Id(), {.Seconds = Sessions.LifeOf(User.Id()), .Device = 0, .Passkey = Passkey.IsEmpty() ? 0 : Passkey.Id(), .Where = {}}).Token;
			Note(Env, User.Id(), "password_changed", User.Id());
			Env.Commit();
		}
	} // namespace

	FChange Settled(FChange Out) noexcept
	{
		if (!Out.Why.empty())
		{
			Out.Result = EResult::Refused;
		}
		return Out;
	}

	std::string PasswordProblem(const Strata::FEnv& Env, std::string_view Login, std::string_view New)
	{
		// What the settings ask for, and never under MinPassword whatever is kept there.
		const auto Least = NumberAs<size_t>(std::max<int64_t>(MinPassword, Env.Setting("password_minlength").AsInt()));
		const auto Characters = NumberAs<size_t>(std::ranges::count_if(New, [](char Character) noexcept
		{
			return (NumberCutTo<unsigned char>(Character) & 0xC0U) != 0x80; // a UTF-8 character's first byte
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

	uint64_t PasswordChecks() noexcept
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

	namespace
	{
		// Whether `Password` is the user's own: then `Right` is what the user was as it was read. Read in a transaction that
		// ends before the hash, which runs with a turn of the line for it (PasswordLine.h) and nothing open, as a login's
		// does. `ToHash`, when there is one, is hashed in the same turn after a right one, into `Ahead`. Gives whether it had a turn.
		bool CheckOwnPassword(st_id Uid, std::string_view Password, std::string_view ToHash, std::optional<FUserAsChecked>& Right, std::optional<Crypto::FHashedAhead>& Ahead)
		{
			std::optional<FUserAsChecked> Checked;
			std::string Kept;
			{
				FSystem const Before;
				const FRecordset User = Before.Env["res.users"].Browse({Uid}).Exists();
				Kept = KeptPasswordOf(User);
				if (!User.IsEmpty())
				{
					Checked.emplace(User);
				}
			}
			const FPasswordTurn Turn({.Known = Uid, .From = {}}, nullptr);
			if (Turn.Got != ETurn::Mine)
			{
				return false;
			}
			bool bReplace = false;
			// untested (without "Checked"): no password is right for a user who is not there (KeptPasswordOf); kept should that change
			if (IsPasswordKept(Password, Kept, bReplace) && Checked)
			{
				Right.emplace(*Checked);
				if (!ToHash.empty()) // untested (always so): a hash more that nobody uses
				{
					Ahead.emplace(ToHash);
				}
			}
			return true;
		}
	} // namespace

	EResult WithOwnPassword(const FAsker& By, std::string_view Password, const std::function<void(Strata::FEnv&, const FRecordset&)>& Then, std::string_view ToHash)
	{
		EResult Right = EResult::Ok;                                                                               // what comes of a right password
		const std::optional<EOutcome> Outcome = Slowdown().Check("own\n" + std::to_string(By.Uid), By.Uid, {}, [&] // a logged-in person waits in places of their own, wherever they are
		{
			std::optional<FUserAsChecked> Checked;
			std::optional<Crypto::FHashedAhead> Ahead; // of ToHash, for Then
			if (!CheckOwnPassword(By.Uid, Password, ToHash, Checked, Ahead))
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
		if (!Outcome)
		{
			return EResult::Busy;
		}
		return *Outcome == EOutcome::Wrong ? EResult::Wrong : Right;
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
		}, New == Old ? std::string_view() : New); // untested (always so): the old one again is refused, hashed or not
		return Settled(Out);
	}

	namespace
	{
		// Somebody who must choose a password, read before the hash in a transaction of its own: nothing is open while it runs.
		struct FChoosing
		{
			FChoosing() = default;
			FChoosing(FChoosing&&) = default;
			FChoosing(const FChoosing&) = delete;
			FChoosing& operator=(const FChoosing&) = delete;
			FChoosing& operator=(FChoosing&&) = delete;
			~FChoosing() = default;

			std::optional<FUserAsChecked> Checked{};
			std::string Kept{}, Why{}; // the password they came with, as kept; why the new one is refused already
		};

		FChoosing ReadChoosing(st_id Uid, std::string_view New)
		{
			FChoosing Out;
			FSystem const Before;
			const FRecordset User = Before.Env["res.users"].Browse({Uid}).Exists();
			if (User.IsEmpty() || !User.Get("must_change_password").AsBool())
			{ // read here, not taken from the request: without the old password nobody else's is changed
				Out.Why = "this password was chosen already: log in with it";
				return Out;
			}
			Out.Why = PasswordProblem(Before.Env, User.Get("login").AsStr(), New);
			Out.Kept = KeptPasswordOf(User);
			Out.Checked.emplace(User);
			return Out;
		}
	} // namespace

	FChange ChooseFirstPassword(st_id Uid, std::string_view Token, std::string_view New)
	{
		FChange Out;
		Out.Result = EResult::Refused;
		const FChoosing Before = ReadChoosing(Uid, New);
		if (!Before.Why.empty() || !Before.Checked) // untested (without "!Before.Checked"): what was not read says why
		{
			Out.Why = Before.Why;
			return Out;
		}
		std::optional<Crypto::FHashedAhead> Ahead;
		{
			const FPasswordTurn Turn({.Known = Uid, .From = {}}, nullptr);
			if (Turn.Got != ETurn::Mine)
			{
				Out.Result = EResult::Busy;
				return Out;
			}
			bool bReplace = false;
			if (IsPasswordKept(New, Before.Kept, bReplace))
			{
				Out.Why = SameAsBefore;
				return Out;
			}
			Ahead.emplace(New);
		}
		// Their login ended with the password it was made with: only whoever came in by the one that counts now goes on.
		FSystem const SystemLogin;
		if (!Before.Checked->StillHolds(SystemLogin.Env) || FSessionRows(SystemLogin.Env).Login(Token).IsEmpty())
		{
			Out.Why = "this password was changed meanwhile: log in again";
			return Out;
		}
		Renew(SystemLogin.Env, SystemLogin.Env["res.users"].Browse({Uid}), Token, New, Out);
		Out.Result = EResult::Ok;
		return Out;
	}

	FChange GivePassword(const FAsker& By, std::string_view OwnPassword, st_id ToUid, std::string_view New)
	{
		FChange Out;
		Out.Result = WithOwnPassword({.Uid = By.Uid, .Token = By.Token, .bAsManager = true, .About = ToUid}, OwnPassword, [&](Strata::FEnv& Env, const FRecordset&)
		{
			const FRecordset User = UserToChange(Env, By.Uid, ToUid);
			const bool bNobodys = ToUid == 1 || ToUid == Env.Ref("base.user_public", false).Id(); // the system's and the stranger's
			const bool bPutAway = !User.IsEmpty() && !User.Get("active").AsBool();                // who comes back later would have it still (506)
			Out.Why = User.IsEmpty() || bNobodys || bPutAway ? NoSuchUser : PasswordProblem(Env, User.Get("login").AsStr(), New);
			if (Out.Why.empty())
			{
				Base::Write(User, Env.Vals({{"password", New}, {"must_change_password", true}}));
				Note(Env, ToUid, "password_given", By.Uid);
				Env.Commit();
			}
		}, New);
		return Settled(Out);
	}

	std::string MadeUpPassword()
	{
		return Crypto::Hex(Crypto::RandomBytes(8));
	}

	namespace
	{
		// The user of this login, when they may be given this password from the console; none otherwise, and why.
		FRecordset UserToSet(const Strata::FEnv& System, std::string_view Login, std::string_view New, std::string& Why)
		{
			const FRecordset User = UserByLogin(System, Login);
			Why = User.IsEmpty() || User.Id() == 1 ? "there is no user with the login '" + std::string(Login) + "' who can log in" : PasswordProblem(System, Login, New);
			return Why.empty() ? User : System["res.users"];
		}
	} // namespace

	bool SetPassword(std::string_view Login, std::string_view New, std::string& ErrorText)
	{
		{
			const FSystem Before;
			if (UserToSet(Before.Env, Login, New, ErrorText).IsEmpty())
			{
				return false;
			}
		}
		const Crypto::FHashedAhead Ahead(New); // with nothing open: a server may be at work on the same database
		FSystem const SystemLogin;
		const FRecordset User = UserToSet(SystemLogin.Env, Login, New, ErrorText);
		if (User.IsEmpty())
		{
			return false; // untested: renamed or taken away in the tenth of a second the hash took
		}
		LockUser(SystemLogin.Env, User.Id());
		Base::Write(User, SystemLogin.Env.Vals({{"password", New}, {"must_change_password", false}}));
		Note(SystemLogin.Env, User.Id(), "password_set", 0);
		SystemLogin.Env.Commit();
		return true;
	}
} // namespace Strata::Core::Auth
