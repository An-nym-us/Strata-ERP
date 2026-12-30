// Strata: who a request is for (its session cookie or API key), and the routes under
// /api/session a user logs in and out through and manages their password and API keys with.
#pragma once
#include "Strata/Server.h"
#include "login/Auth.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace Strata::Server::Session
{
	// Who a request is for: the session cookie's user, else the API key's. No one: Uid 0. `bUse`: the person does something,
	// so their login lasts longer from here.
	Core::Auth::FWho Identify(const FHeaders& In, bool bUse = true);
	// Whether a window asked this by itself (Strata/Server.h, AskedByItself).
	bool IsAskedByItself(const FHeaders& In);
	// Why a request is answered before anything is done: nobody logged in, a password or two-factor login to set up first, or a
	// page still showing somebody other than who is logged in now in this browser (Strata/Server.h, AskedForUser; 409,
	// user_changed: nothing it sends lands on them, problem 364). None: it goes on.
	std::optional<FReply> RefusedBeforeAnything(const Core::Auth::FWho& Who, const FHeaders& In);
	// Only the last of those: a page still showing a user other than `Uid`.
	std::optional<FReply> RefusedForSomebodyElse(const FHeaders& In, st_id Uid);
	// The key a request was sent with ("Authorization: Bearer <key>"); empty for none.
	std::string BearerOf(const FHeaders& In);
	// What follows /api/session/ in the paths there are ("" is /api/session itself).
	std::vector<std::string> Known();
	// The most bytes a request to one of them has, whoever sends it: passwords, keys, a passkey's answer, the numbers of companies.
	// A larger one is refused before it is read (840).
	inline constexpr size_t MostBody = size_t{64} * 1024;
	inline constexpr const char* TooLargeBody = "a request to this address is no larger than 64 KB";
	// Answers a request under /api/session. `Parts` are the pieces of its path.
	FReply Route(const std::string& Method, const std::vector<std::string>& Parts, const std::string& Body, const FHeaders& In);
	// Sends the session's cookie again where its use was just noted, so that the browser keeps it for as long as the server does.
	void Renew(FReply& Out, const Core::Auth::FWho& Who, const FHeaders& In);
	// The answer to a request nobody is logged in for (401, code login_required).
	FReply LoginFirst();
	// The answer to a request of a user who must choose a new password before anything else
	// (403, code password_change_required).
	FReply ChangeFirst();
	// The answer to a request of a user who must set up two-factor login before anything else
	// (403, code two_factor_required).
	FReply SetUpFirst();
} // namespace Strata::Server::Session
