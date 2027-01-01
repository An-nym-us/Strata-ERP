// What the routes under /api/session share: what a request to one of them says, the words they refuse with, and the
// table they are found in. Each subject has a file of its own (SessionLogin.cpp and the others beside it).
#pragma once
#include "login/Auth.h"
#include "server/Session.h"
#include "server/SessionHeaders.h"

#include <json.hpp>

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>

namespace Strata::Server::Session
{
	namespace Auth = Core::Auth;
	using FJson = nlohmann::ordered_json;

	// A request to one of the routes: who it is for, what was sent with it, and whether they manage users.
	struct FAsked
	{
		Auth::FWho Who{};
		FJson Given;
		FSentHeaders Headers;
		bool bManages = false;

		FAsked(FJson InGiven, const FHeaders& In) noexcept
			: Given(std::move(InGiven)), Headers(In)
		{
		}
		FAsked(const FAsked&) = delete;
		FAsked& operator=(const FAsked&) = delete;
		FAsked(FAsked&&) = delete;
		FAsked& operator=(FAsked&&) = delete;
		~FAsked() = default;

		[[nodiscard]] std::string Token() const
		{
			return Headers.SessionToken();
		}
		// Who gives their own password with it. `bAsManager`: it is for whoever manages users.
		[[nodiscard]] Auth::FAsker By(bool bAsManager = false) const
		{
			return {.Uid = Who.Uid, .Token = Token(), .bAsManager = bAsManager};
		}
	};

	// ---- reading a request

	// A text field of the request's body; empty when it is missing, not text, or too long to be one.
	std::string TextOf(const FJson& In, const char* Name, size_t Longest = LongestSecret);

	// The record a request names with {"id": <number>}.
	std::optional<st_id> IdOf(const FJson& Given);

	// Until when something is to work, "expiration", in microseconds: 0 for no end, nothing when it is no moment to come.
	std::optional<int64_t> UntilOf(const FJson& Given);
	inline constexpr const char* NoMoment = "'expiration' is a date and time still to come, as 2027-01-31 00:00:00";

	// ---- answering it

	FReply Answer(const FJson& Json, int Status = 200);
	FReply Refuse(int Status, const std::string& Message, const char* Code = nullptr);

	// The answer to what needed the person's own password, or a code; nothing when it went well.
	// `Wrong`: what to say of a wrong password. `Why`: why a new password was not taken.
	std::optional<FReply> RefusedFor(Auth::EResult Result, const char* Wrong = "the password is wrong", const std::string& Why = {});

	// Too many wait out a wrong password.
	FReply Busy();

	// A moment as a person reads it, or null for none.
	FJson MomentJson(int64_t Micros);

	// What another user has, for who manages users and sees this one: whoever may take it away may see what there is.
	FReply OfAnother(const FAsked& Asked, const std::function<FReply(st_id)>& Show);

	// ---- logins (SessionLogin.cpp)

	// What a client is told about the user it works for. Read under sudo: a user may always
	// know who they are, whatever their roles let them read.
	FJson Describe(const Auth::FWho& Who);

	// Notes something beside a request whose work is done and saved: a clash is tried again here, by itself, and what cannot be
	// noted is said to the operator alone. The request must not fail for it, nor be done a second time (728).
	void NoteBeside(const char* What, const std::function<void()>& Note);

	// Keeps with a login what its request says of where it was made, for its owner to know it by.
	void NoteWhere(const std::string& Token, const FSentHeaders& Headers);

	// Sends the session's cookie again where its use was just noted, so that the browser keeps it for as long as the server does.
	void RenewCookie(FReply& Out, const Auth::FWho& Who, const FSentHeaders& Headers);

	// The answer to a login that went well: who they are, and the cookies that say so from now on.
	FReply LetIn(const Auth::FLogin& Made, const FAsked& Asked);
	// For tests: what runs once the address an administrator logged in under is found new, before it is written down.
	void RunBeforeLearningAddress(std::function<void()> Run);

	// ---- the table

	using FAnswer = FReply (*)(const FAsked&);
	// One path under /api/session: what answers GET and POST, and who may ask.
	struct FRoute
	{
		enum class EWho : uint8_t
		{
			Anyone,  // without being logged in
			AnyWay,  // logged in, or with an API key
			Session, // logged in: a key that leaked cannot make itself permanent, so it changes nothing here
		};
		FAnswer Get = nullptr, Post = nullptr;
		EWho Who = EWho::Session;
		EWho WhoGets = EWho::Session;
		bool bSettingUp = false;     // open to who must set up two-factor login before anything else
		bool bPostOnlyReads = false; // a POST to it changes nothing either
	};

	using FRoutes = std::map<std::string, FRoute>; // by what follows /api/session/

	// Each subject adds its own.
	void AddLoginRoutes(FRoutes& Routes);
	void AddPasswordRoutes(FRoutes& Routes);
	void AddKeyRoutes(FRoutes& Routes);
	void AddOpenLoginRoutes(FRoutes& Routes);
	void AddTwoFactorRoutes(FRoutes& Routes);
	void AddPasskeyRoutes(FRoutes& Routes);
	void AddAgentRoutes(FRoutes& Routes);
} // namespace Strata::Server::Session
