// Strata: where people are logged in: the session behind a request's cookie, the list of a user's logins and of the
// browsers they trust, and ending them. Only the SHA-256 of a token is kept.
#pragma once
#include "login/Auth.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core::Auth
{
	// A user's session ends this long after its last use, in seconds: the fewest days one of their roles says, else
	// what the settings say (the owner's choice: 7 days, like Odoo).
	int64_t SessionLife(st_id Uid);
	// last_seen is written at most this often, so a busy session does not write on every request.
	inline constexpr int64_t TouchSeconds = 300;
	// How long a browser that logged in once is known (its device cookie).
	inline constexpr int64_t DeviceSeconds = int64_t{180} * 24 * 3600;

	// The user of a session token (the cookie's value), if the session is alive and its user
	// active. Notes the use, at most every TouchSeconds.
	FWho BySession(std::string_view Token, bool bUse = true);
	// Ends a session.
	void Logout(std::string_view Token);

	// A login that is still good, and where it was made.
	struct FOpenLogin
	{
		st_id Id = 0;
		std::string Browser, System, Address;
		int64_t Begun = 0, Seen = 0; // microseconds since 1970
		int64_t Trusted = 0;         // until when its browser is asked for no code
		bool bThis = false;          // the one of the token given
		bool bEnded = false;         // logged out there: only the browser is trusted still
	};
	// Keeps where a login was made, for its owner to know it by. `Agent`: how the browser describes itself.
	void NoteWhere(std::string_view Token, std::string_view Agent, std::string_view Address);
	// A user's logins, the last used first; and browsers they logged out in that are still trusted to come back without a code.
	std::vector<FOpenLogin> OpenLogins(st_id Uid, std::string_view Token);
	// Ends a login, or the trust in a browser: the user's own, or with bAny that of a user they may change. The
	// browser is then trusted no longer. False when there is no such login for them.
	bool EndLogin(st_id Uid, st_id LoginId, bool bAny);
	// Ends every login of a user but the one of this token, and trusts no other browser. How many logins there were.
	size_t EndOtherLogins(st_id Uid, std::string_view Token);
	// Keeps with a session the companies its user chose to work in, the current one first.
	void KeepCompanies(std::string_view Token, const std::vector<st_id>& Companies);
	// Removes the logins and known browsers whose end has come, EndedAtOnce to a transaction, as Odoo's hourly vacuum of
	// sessions does (its own written anew): nothing that ended stays to be counted or read through.
	void ForgetEndedLogins();
	inline constexpr int64_t EndedAtOnce = 1000;
} // namespace Strata::Core::Auth
