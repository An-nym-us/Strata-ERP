// Strata: who a request is, and logging in. Everything here works as the system (it runs before there is a user) and
// keeps no secret as it is: tokens and keys are stored as SHA-256, passwords as Argon2id. Sessions.h has the logins that
// are open, Passwords.h and ApiKeys.h what their names say, LoginSlowdown.h the waiting after wrong passwords.
#pragma once
#include <Strata/Abi.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Strata::Core
{
	struct FAgentLimits;
} // namespace Strata::Core

namespace Strata::Core::Auth
{
	// Who a request is. Uid 0: no one.
	struct FWho
	{
		st_id Uid = 0;
		bool bMustChange = false; // the password must be changed before anything else is allowed
		bool bMustSetUp = false;  // the settings ask two-factor login of them and it is not on: they set it up before anything else
		bool bKey = false;        // came with an API key, not a session
		bool bNoted = false;      // the session's use was noted with this request: it lasts longer from here
		bool bJustSaved = false;  // their browser says so, from whichever server it heard it: a database only read from may not have it yet
		// The companies the session's user chose to work in, the current one first, as kept; they
		// are checked against the user's own when used (Core::WorkIn). None: nothing was chosen.
		std::vector<st_id> Companies{};
		// An AI agent of the user's, and what it may touch (Agents.h); none: the user, or a script of theirs.
		std::shared_ptr<const FAgentLimits> Agent = nullptr;
	};

	enum class EResult : uint8_t
	{
		Ok,
		Wrong,      // wrong login or password: one answer for every reason, so none can be told apart
		Busy,       // too many attempts are waiting: try again in a moment
		Refused,    // the new password is not acceptable; Why says so
		CodeNeeded, // the password was right and two-factor login is on: say the code too
		CodeWrong,  // a code that is not right, or was used before
		CodeLocked, // too many wrong codes came before this one: it was not looked at
		BeginAgain, // two-factor login was not begun, or too long ago, or too many wrong codes were typed since
		LoggedOut,  // the login this was asked from was ended meanwhile
		NotAllowed, // it is for whoever manages users, and they do so no longer
		// The password every new database begins with (FirstLogin.h): nothing was made.
		FirstPassword,
		Gone, // whoever asked went away before the password was checked: it was not, and nothing was done
	};

	// Somebody logged in who gives their own password again: from which login they ask, and whether what they ask is for
	// whoever manages users alone. Both are looked at once more after the password was, which may have had to wait.
	struct FAsker
	{
		st_id Uid = 0;
		std::string Token;
		bool bAsManager = false;
		st_id About = 0; // whose way of logging in is changed, when it is another's
	};

	// What is said of a user who is not there, who never logs in, or whom whoever asks may not see or change: the same of all.
	inline constexpr const char* NoSuchUser = "there is no such user who can log in";
	// Whether the roles and rules show `By` this user, archived or not.
	bool MaySeeUser(st_id By, st_id Uid);

	// What is sent to log in with.
	struct FAttempt
	{
		std::string Login{}, Password{};
		std::string Device{}; // the device token the browser sent, if any
		std::string Code{};   // the second step, for who has switched it on
		bool bTrust = false;  // the browser is not asked for a code again for a while
		std::string From{};   // the address the attempt came from
		std::string Agent{};  // how the browser describes itself (User-Agent), for its owner to know the login by
		// Whether whoever asked has gone away meanwhile; none: they never do. An attempt whose asker goes while it waits for
		// the hash is not checked (Gone), and counts neither way.
		std::function<bool()> HasGone{};
	};
	struct FLogin
	{
		EResult Result = EResult::Wrong;
		FWho Who{};
		std::string Token{};  // the new session's token: given to the browser, never stored
		std::string Device{}; // the browser's new device token
		int64_t Life = 0;     // how long the session lasts unused, in seconds (SessionLife)
	};
	// For tests: runs in each login whose password was right, between the hash and the transaction that lets its user in,
	// with which try it is (2 when what was kept changed meanwhile). Empty: nothing runs.
	void RunBetweenHashAndLetIn(std::function<void(int Try)> Run);
	// Checks a login and password, and the code of who has two-factor login, and opens a session. A
	// wrong password or code delays the next attempt on that login (doubling up to LongestWait),
	// and so does an attempt that is not answered yet; the right one is never refused, only
	// answered after the delay already running, or "busy" when there is no place for it in the line for the hash
	// (PasswordLine.h): strangers, by network, are kept to their places there, and known browsers to theirs.
	FLogin Login(const FAttempt& Attempt);
} // namespace Strata::Core::Auth
