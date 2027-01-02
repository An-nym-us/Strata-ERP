// Strata: links that let somebody choose a password: an invitation for someone new, and one for who forgot theirs. Each works
// once and for a day (the owner, 2026-12-15); a user has one at a time, and the one before until the letter with the next went out. The mail app sends them when it has a server to.
#pragma once
#include "login/Auth.h"
#include "login/Passwords.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Strata::Core::Auth
{
	// How long a link works, and how long a person waits for the next one asked from the login page.
	inline constexpr int64_t PasswordLinkSeconds = int64_t{24} * 60 * 60;
	inline constexpr int64_t ForgotLinkSeconds = int64_t{10} * 60;

	struct FPasswordLink
	{
		EResult Result = EResult::Wrong;
		std::string Why{};   // Refused: why not
		std::string Key{};   // the link's key, for whoever asked to pass on; empty when it went out by mail
		std::string Email{}; // where it is on its way to
		std::string Login{}; // ChooseWithLink: the login to log in with now
	};

	// Someone who manages users has a link made for another user, giving their own password again. It goes out by mail
	// if it can, else its key is in the answer.
	FPasswordLink MakePasswordLink(const FAsker& By, std::string_view OwnPassword, st_id ToUid);
	// Someone who manages users says, with their own password, that the e-mail address of this user counts: the links to
	// choose a password go to it from now on, those made before open nothing, and the address before is told. `Shown` is the
	// address as they saw it; is the user's another one by now, nothing is confirmed. Refused for a user they may not change.
	FChange ConfirmAddress(const FAsker& By, std::string_view OwnPassword, st_id Uid, std::string_view Shown);
	// Where the links of this user go while a new address of theirs awaits that (empty: nowhere); nothing when none waits.
	std::optional<std::string> AddressUntilConfirmed(st_id Uid);
	// Someone who manages users takes back the user's link, if there is one and they may see the user, and it is written
	// down. Nothing to tell either way: the answer is the same whether there was one or not.
	void EndPasswordLink(st_id ByUid, st_id ToUid);
	// Whether the login page offers a link to who forgot their password: only when one can go out by mail.
	bool OffersForgotLinks();
	// Somebody at the login page forgot the password of this login. It is only written down, whoever it is or is not, and the
	// server looks at it once it has answered (SendForgotLinks): how long the answer takes tells nobody who has an account.
	// Kept in memory: after a restart the person asks again. Beyond MostForgotten at a time they are dropped.
	inline constexpr size_t MostForgotten = 100;
	void NoteForgotten(std::string_view Login);
	// Sends the links asked for since the last time, until it was called.
	void SendForgotLinks();
	// Sends a link to the user with this login. Nothing, and nothing to tell, when there is no
	// such user who can log in, when no mail can go out, or when one went to them within ForgotLinkSeconds: a stranger
	// cannot fill somebody's mailbox.
	void SendForgotLink(std::string_view Login);
	// Chooses a password with a link's key. The link is used up and every login of the user ends; they log in anew, with
	// their second step if they have one. Wrong: no such link, or it is old. Refused: the password is not acceptable, and
	// the link still works.
	FPasswordLink ChooseWithLink(std::string_view Key, std::string_view New);
} // namespace Strata::Core::Auth
