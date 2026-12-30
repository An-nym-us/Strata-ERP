// Strata: changing a password: one's own, the first one of somebody new, and somebody else's.
#pragma once
#include "login/Auth.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace Strata::Core::Auth
{
	// The fewest characters a password may have.
	inline constexpr size_t MinPassword = 8;

	struct FChange
	{
		EResult Result = EResult::Wrong;
		std::string Why{};   // for Refused
		std::string Token{}; // Ok: the session's new token; the user's other sessions are gone
	};
	// A user changes their own password: the old one is checked and slowed like a login.
	FChange ChangePassword(const FAsker& By, std::string_view Old, std::string_view New);
	// A user who must choose a new password does. The old one is not asked: they logged in with it
	// to get this far, and their session reaches nothing else. Refused for anyone who need not.
	FChange ChooseFirstPassword(st_id Uid, std::string_view Token, std::string_view New);
	// Someone who manages users gives another user a password (a first one, or after it was
	// forgotten). They give their own password again, and the user must choose a new one at
	// their next login.
	FChange GivePassword(const FAsker& By, std::string_view OwnPassword, st_id ToUid, std::string_view New);
	// A password made up to give to a user: 8 random bytes written as 16 characters. It is said once
	// to whoever gives it, and the user has to choose their own at the next login.
	std::string MadeUpPassword();
	// Sets a user's password from the console (strata passwd). False, with Err, when there is
	// no such user or the password is not acceptable.
	bool SetPassword(std::string_view Login, std::string_view New, std::string& ErrorText);

	// Makes the kept password nobody has, which unknown logins are checked against, before anyone logs in. Made at the
	// first login that needs it, that login ran the hash twice: after every start one login could be told by the clock
	// to be unknown or without a password (problem 374). The server calls this before it listens.
	void MakeNobodysPassword();

	// For tests: how many password checks (real or dummy) ran since the last call.
	uint64_t PasswordChecks() noexcept;
} // namespace Strata::Core::Auth
