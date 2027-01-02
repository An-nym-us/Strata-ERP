// Strata: logging in: the password, the second step, and the session that is opened. An attempt waits for a turn at the
// hash in the line of PasswordLine.h with nothing open; with the turn, the kept password is read in a transaction that ends
// before the hash runs; and the user is kept (LockUser) only in the last, short transaction, which reads again what decides
// and writes the session. Before the hash a known login reads its user's row as well, which an unknown one has not: a
// statement, far less than the hash's own time varies by. All the rest is read only for a right password.
#include "login/Auth.h"
#include "Strata/Base.h"
#include "basics/KeptToTheEnd.h"
#include "basics/Values.h"
#include "login/SessionRows.h"
#include "records/Environment.h"
#include "records/SavedWork.h"

#include "basics/Crypto.h"
#include "login/AuthParts.h"
#include "login/FirstLogin.h"
#include "login/LoginSlowdown.h"
#include "login/PasswordLine.h"
#include "login/Passwords.h"
#include "login/TwoFactor.h"

#include <Strata/BaseModels.h>

#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <utility>

namespace Strata::Core::Auth
{
	namespace
	{
		// What a session is opened with, besides its user and browser.
		struct FOpening
		{
			int64_t TrustedUntil = 0; // until when its browser is let off the second step; 0: it is not
			st_id Passkey = 0;        // the passkey it was opened by; 0: a password
			FWhere Where;
		};

		// Opens a session for a user who said everything that was asked of them, kept to this transaction (LockUser), and
		// makes the browser known by a new token. What the session's user must do first and how long it lasts are read here.
		void LetIn(const Strata::FEnv& Env, const FRecordset& User, const FKnownBrowser& Browser, const FOpening& Opening, FLogin& Out)
		{
			if (Browser.Id != 0) // untested (always so): deleting the row of no browser (0) deletes nothing
			{                    // read in this transaction, the user kept: no other login of theirs takes it away meanwhile
				Base::Unlink(Env["res.users.session"].Browse({Browser.Id}));
			}
			const FSessionRows Sessions(Env);
			Out.Life = Sessions.LifeOf(User.Id());
			Out.Who = FWho{.Uid = User.Id(), .bMustChange = User.Get("must_change_password").AsBool(), .bMustSetUp = (Opening.Passkey == 0) && TwoFactor::MustSetUp(Env, User.Id()), .bKey = false, .bNoted = false, .bJustSaved = false, .Companies = {}};
			const FAddedRow Device = Sessions.AddBrowser(User.Id(), Opening.TrustedUntil, Opening.Where);
			Out.Device = Device.Token;
			Out.Token = Sessions.AddLogin(User.Id(), {.Seconds = Out.Life, .Device = Device.Id, .Passkey = Opening.Passkey, .Where = Opening.Where}).Token;
		}

		// Whose login this is, when the browser of a device token is one it was used in before; else 0.
		st_id KnownIn(std::string_view Device, std::string_view Login)
		{
			FSystem const SystemLogin;
			const FKnownBrowser Browser = KnownBrowser(SystemLogin.Env, Device);
			if (Browser.Id == 0) // untested (never so): no user is the user of no browser, as below; this spares the look
			{
				return 0;
			}
			const FRecordset User = UserByLogin(SystemLogin.Env, Login);
			return !User.IsEmpty() && User.Id() == Browser.Uid ? Browser.Uid : 0;
		}

		// What came of checking a password: whose it was, as it was kept, and whether it was right.
		struct FChecked
		{
			st_id Uid = 0;      // 0: no user who may log in has the login, and nobody's password was checked against
			std::string Kept{}; // the password as it was kept
			bool bRight = false;
			bool bByCode = false;   // right as the code of the first login (FirstLogin.h), not as the password
			std::string Rehashed{}; // a right one kept the way Odoo keeps it, or with older costs: kept anew, hashed now
		};

		// The password the login's user may log in with, read in a transaction that ends here: nothing is open while the
		// hash runs.
		void ReadKept(std::string_view Login, FChecked& Out)
		{
			FSystem const Before;
			const FRecordset User = UserByLogin(Before.Env, Login);
			Out.Kept = KeptPasswordOf(User);
			Out.Uid = Out.Kept.empty() ? 0 : User.Id();
		}

		// Checks the password with a turn in the line for the hash, the kept one read once the turn is there: an attempt
		// turned away, or whose asker went, costs the database nothing. Nothing, with `Why`, when it was not checked.
		std::optional<FChecked> CheckInLine(const FAttempt& Attempt, st_id Known, EResult& Why)
		{
			const FPasswordTurn Turn({.Known = Known, .From = Attempt.From}, Attempt.HasGone);
			if (Turn.Got != ETurn::Mine)
			{
				Why = Turn.Got == ETurn::Full ? EResult::Busy : EResult::Gone;
				return std::nullopt;
			}
			FChecked Out;
			ReadKept(Attempt.Login, Out);
			bool bReplace = false;
			Out.bRight = IsPasswordKept(Attempt.Password, Out.Kept, bReplace);
			if (IsFirstLoginCode(Attempt.Password, Out.Kept))
			{
				// review: the code counts as right before it is known whose login this is: that every way on from here asks IsNewAdministrator
				Out.bRight = Out.bByCode = true;
			}
			if (bReplace)
			{
				Out.Rehashed = Crypto::HashPassword(Attempt.Password);
			}
			return Out;
		}

		// Keeps a right password anew in the transaction that keeps its user: not a change of password, so no login ends
		// (res.users' write would end them all, and run the hash again with the user kept).
		void KeepRehashed(const Strata::FEnv& Env, st_id Uid, const std::string& Rehashed)
		{
			// Written past res.users' write, to keep the hash out of the time the user is kept and the user's other
			// logins open; nothing of the write but the hash and the ending of logins applies to a password that stays the same
			// access: the system's own login, the user kept (LockUser) and the password just read again as the one checked
			Owner(Env.Raw())->StoreToChange().Update("res_users", {Uid}, {{"password", FVal::OfStr(Rehashed)}});
		}

		// The last transaction of a login whose password was right: the user kept from its first statement on, what decides
		// read as it is now, the code checked, the session opened. Nothing when the password kept is another than the one
		// checked: changed, kept anew by another login of the user, or the user archived. What the code check counts is kept
		// whatever it says.
		std::optional<EOutcome> LetInChecked(const FAttempt& Attempt, const FChecked& Checked, FLogin& Out)
		{
			const st_id Uid = Checked.Uid;
			FSystem const Last;
			LockUser(Last.Env, Uid);
			const FRecordset User = Last.Env["res.users"].Browse({Uid});
			if (KeptPasswordOf(User) != Checked.Kept)
			{
				return std::nullopt;
			}
			if (Checked.bByCode && !IsNewAdministrator(User))
			{
				return EOutcome::Wrong;
			}
			// Looked up here, the user kept: the browser may have been forgotten, or given a new token, meanwhile.
			const FKnownBrowser Browser = KnownBrowserOf(Last.Env, Attempt.Device, Uid);
			Out.Result = (Browser.TrustedUntil != 0) ? EResult::Ok : TwoFactor::Check(Last.Env, Uid, Attempt.Code, Browser.Id != 0);
			if (Out.Result != EResult::Ok)
			{
				if (Out.Result == EResult::CodeWrong && Browser.Id != 0)
				{
					FSessionRows(Last.Env).CountWrongCode(Browser.Id);
				}
				const FBesideWork Beside;
				Last.Env.Commit(); // what the checks counted
				return Out.Result == EResult::CodeWrong ? EOutcome::Wrong : EOutcome::Half;
			}
			// The password a new database begins with, which everybody knows: no other can be so short. It lets nobody in, wherever
			// they seem to be: behind a tunnel every stranger seems to be at this computer (375, 462).
			if (User.Get("must_change_password").AsBool() && Attempt.Password.size() < MinPassword)
			{
				Out.Result = EResult::FirstPassword;
				return EOutcome::Half;
			}
			// Only a code that was looked at begins the ninety days: a trusted browser is asked for none.
			const bool bTrustNow = Attempt.bTrust && (Browser.TrustedUntil == 0) && TwoFactor::IsOn(Last.Env, Uid);
			const int64_t TrustedUntil = bTrustNow ? FDatetimeValue::Now().Micros + (TwoFactor::TrustSeconds * Second) : Browser.TrustedUntil;
			if (!Checked.Rehashed.empty())
			{
				KeepRehashed(Last.Env, Uid, Checked.Rehashed);
			}
			LetIn(Last.Env, User, Browser, {.TrustedUntil = TrustedUntil, .Passkey = 0, .Where = WhereFrom(Attempt.Agent, Attempt.From)}, Out);
			Last.Env.Commit();
			return EOutcome::Right;
		}

		std::mutex MeanwhileMutex; // of Meanwhile
		std::function<void(int Try)>& Meanwhile() noexcept
		{
			static TKeptToTheEnd<std::function<void(int Try)>> const Work;
			return *Work; // a test's, which takes it back
		}

		// What a test runs between the hash and letting the user in (RunBetweenHashAndLetIn).
		void RunMeanwhile(int Try)
		{
			std::function<void(int)> Run;
			{
				const std::scoped_lock<std::mutex> Lock(MeanwhileMutex);
				Run = Meanwhile();
			}
			if (Run)
			{
				Run(Try);
			}
		}

		// One attempt, once its delay is over: what Slowdown().Check runs. A password that is kept otherwise by the time the
		// user is kept is checked once more against what is kept now, which is right again only when it stayed the same.
		EOutcome CheckAndLetIn(const FAttempt& Attempt, st_id Known, FLogin& Out)
		{
			for (int Tries = 1;; ++Tries)
			{
				const std::optional<FChecked> Checked = CheckInLine(Attempt, Known, Out.Result);
				if (!Checked)
				{
					return EOutcome::Half; // nothing was checked: no failure, and none forgotten
				}
				if (!Checked->bRight)
				{
					return EOutcome::Wrong;
				}
				RunMeanwhile(Tries);
				const std::optional<EOutcome> Done = LetInChecked(Attempt, *Checked, Out);
				if (Done || Tries == 2)
				{
					return Done.value_or(EOutcome::Wrong);
				}
			}
		}
	} // namespace

	void LetInByPasskey(const Strata::FEnv& System, const FRecordset& User, std::string_view Device, st_id PasskeyId, FLogin& Out)
	{
		const FKnownBrowser Browser = KnownBrowserOf(System, Device, User.Id());
		LetIn(System, User, Browser, {.TrustedUntil = Browser.TrustedUntil, .Passkey = PasskeyId, .Where = {}}, Out);
		System.Commit();
	}

	void RunBetweenHashAndLetIn(std::function<void(int Try)> Run)
	{
		const std::scoped_lock<std::mutex> Lock(MeanwhileMutex);
		Meanwhile() = std::move(Run);
	}

	FLogin Login(const FAttempt& Attempt)
	{
		FLogin Out;
		// A browser that logged in as this user before has a counter of its own, so a flood of
		// wrong guesses from elsewhere does not delay the user at their own browser.
		const st_id Known = KnownIn(Attempt.Device, Attempt.Login);
		// untested: any text that tells logins apart does; this one is as short for a name of any length
		const std::string Key = (Known != 0) ? "device\n" + Crypto::Sha256Hex(Attempt.Device) : "login\n" + Crypto::Sha256Hex(Attempt.Login); // as the login is looked up: case and all (F18)
		const std::optional<EOutcome> Outcome = Slowdown().Check(Key, Known, Attempt.From, [&]
		{ return CheckAndLetIn(Attempt, Known, Out); });
		Out.Result = Outcome ? Out.Result : EResult::Busy;
		return Out;
	}
} // namespace Strata::Core::Auth
