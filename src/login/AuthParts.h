// Strata: what the files that check who somebody is share (Auth.cpp, Sessions.cpp, Passwords.cpp, TwoFactor.cpp, Passkeys.cpp
// and the others beside them).
#pragma once
#include "login/Auth.h"
#include "login/Passwords.h"
#include "login/SessionRows.h"
#include "records/Environment.h"

#include <Strata/Host.h>
#include <atomic>

#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace Strata::Core
{
	struct FAccessPlan;
} // namespace Strata::Core

namespace Strata::Core::Auth
{
	inline constexpr int64_t Second = 1000000; // microseconds

	// An environment of the system's, for the lookups that come before there is a user.
	struct FSystem
	{
		FSystem() = default;
		FSystem(const FSystem&) = delete;
		FSystem& operator=(const FSystem&) = delete;
		FSystem(FSystem&&) = default;
		FSystem& operator=(FSystem&&) = default;
		~FSystem() = default;

		Host::FEnvPtr Handle = Host::NewEnv();
		Strata::FEnv Env{Handle.get()};
	};

	// Keeps a user to this transaction until it ends: what decides whether somebody is let in (the password, the
	// second step, the logins) is changed and used by one at a time.
	void LockUser(const Strata::FEnv& System, st_id Uid);
	// How long it waits, in milliseconds, for another request that has the user's row, before it is refused; changed by tests.
	extern std::atomic<int> GLongestWaitForUser;
	// Keeps two, always in the same order: each of them may be doing the same to the other at this moment.
	void LockUsers(const Strata::FEnv& System, st_id One, st_id Other);

	// The user with a login, archived ones apart; empty when there is none.
	FRecordset UserByLogin(const Strata::FEnv& Env, std::string_view Login);

	// The user whose way of logging in `By` may change: themself, or one the roles and the record rules let them write. None
	// for anybody else, as for a user who is not there: who is hidden from them is told apart from nobody.
	FRecordset UserToChange(const Strata::FEnv& System, st_id By, st_id Uid);
	// Whether `By` may take away what the user `Whose` logs in with (a key, a login, a passkey, the second step): their own
	// always, and as who manages users (`bAsManager`) that of a user they may change.
	bool MayTakeFrom(const Strata::FEnv& System, st_id By, st_id Whose, bool bAsManager);

	// The password was right, but what was asked was not acceptable: `Why` says so.
	FChange Settled(FChange Out) noexcept;

	// Makes a row that lets somebody in (access/Access.h: IsKeyToLogIn): the login code does, through here, and nothing else.
	FRecordset MakeKeyRow(const Strata::FEnv& System, const char* Model, const FVals& Values);
	// Changes such rows.
	void ChangeKeyRows(const FRecordset& Rows, const FVals& Values);

	// Writes down what was done to the way a user logs in, and by whom (0: nobody in particular).
	void Note(const Strata::FEnv& System, st_id Uid, const char* What, st_id By);

	// What a check of a user rested on: the password kept, whether they may log in and must choose a password, as
	// `User` was read; and, read anew, their second step. Checking takes a while, and any of it may be another by the time
	// it is acted on.
	class FUserAsChecked
	{
	public:
		explicit FUserAsChecked(const FRecordset& User);
		FUserAsChecked(const FUserAsChecked&) = default;
		FUserAsChecked& operator=(const FUserAsChecked&) = delete;
		FUserAsChecked(FUserAsChecked&&) = default;
		FUserAsChecked& operator=(FUserAsChecked&&) = delete;
		~FUserAsChecked() = default;
		// Keeps the user to this transaction, and says whether all of it is still so.
		[[nodiscard]] bool StillHolds(const Strata::FEnv& System) const;

	private:
		static std::string ReadNow(const FRecordset& User);
		st_id Uid;
		std::string Was; // last: it is read with the one above
	};

	// Why a text is not acceptable as a user's new password; empty when it is.
	std::string PasswordProblem(const Strata::FEnv& Env, std::string_view Login, std::string_view New);

	// Whether a password is a user's, in two steps, so that nothing is open while it is hashed: the password a user may log in with as kept (empty: nobody's, for no user, the system, an
	// archived one or one with none), then the check against it, which costs the same either way.
	std::string KeptPasswordOf(const FRecordset& User);
	// `bReplace`: it is right, and kept in a way that is to be replaced.
	bool IsPasswordKept(std::string_view Password, const std::string& Kept, bool& bReplace);

	// What a user may do, worked out in the transaction of `System` (kept for the next who asks, until the tables change).
	std::shared_ptr<const FAccessPlan> PlanOfUser(const Strata::FEnv& System, st_id Uid);
	// A check of a user's own password once they are logged in (to change it, to make a key, to
	// give someone else a password), counted apart from the login's, so that wrong guesses from
	// outside do not delay them. `Then` runs, as the system, when the password was right and still is: nobody
	// changes it before `Then` has saved what it does (LockUser). Nor does it run for a login that was ended while it waited.
	// `ToHash`: a new password `Then` keeps, hashed before it, in the same turn and with nothing open (Crypto::FHashedAhead).
	EResult WithOwnPassword(const FAsker& By, std::string_view Password, const std::function<void(Strata::FEnv&, const FRecordset&)>& Then, std::string_view ToHash = {});

	// Opens a session for a user whose passkey was right, kept with LockUser before that was looked at. `Device`: the
	// device token their browser sent.
	void LetInByPasskey(const Strata::FEnv& System, const FRecordset& User, std::string_view Device, st_id PasskeyId, FLogin& Out);
	// Logs out whoever came in by a passkey, and makes their browsers strangers again; the session of `Token` stays, as
	// one that gave no second step.
	void EndLoginsBy(const Strata::FEnv& System, st_id PasskeyId, std::string_view Token);
	// Keeps the user to this transaction (LockUser), and says whether the session of `Token` is still open: what is
	// added to the ways a user logs in does not outlive a password that was changed meanwhile.
	bool IsStillLoggedIn(const Strata::FEnv& System, st_id Uid, std::string_view Token);
} // namespace Strata::Core::Auth
