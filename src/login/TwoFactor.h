// Strata: two-factor login. After the password a person types the code their phone shows (an
// authenticator app, RFC 6238), or one of ten codes they wrote down. Each person switches it on for
// themselves; a setting may require it. An API key is asked for no code: it was made by someone who
// had logged in.
#pragma once
#include "login/Auth.h"
#include "records/Environment.h"

#include <Strata/Sdk.h>

#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core::Auth::TwoFactor
{
	// How many codes to write down are made at once. Each works one time.
	inline constexpr size_t BackupCodes = 10;
	// After so many wrong codes in a row the next one has to wait a minute, then two, four, up to an
	// hour. Not in a browser the person logged in with before.
	inline constexpr int64_t FreeTries = 5;
	// How long setting it up may take from the password to the first code. FreeTries wrong ones end it as well.
	inline constexpr int64_t SetUpSeconds = 600;
	// How long a browser may be let off the code, when the person says so (Odoo's 90 days).
	inline constexpr int64_t TrustSeconds = int64_t{90} * 24 * 3600;

	// Whether a user has switched it on.
	bool IsOn(const Strata::FEnv& System, st_id Uid);
	// Whether the settings ask it of a user who has not switched it on.
	bool MustSetUp(const Strata::FEnv& System, st_id Uid);
	// Checks the code typed at a login whose password was right, the user kept to the transaction of `System` already
	// (LockUser): one code is taken by one login, on any server. Ok also for a user without two-factor login. What it
	// counts is written there, for the caller to commit whatever the answer.
	EResult Check(const Strata::FEnv& System, st_id Uid, std::string_view Code, bool bKnownBrowser);

	// Something done to the way a user logs in.
	struct FEvent
	{
		std::string What;
		st_id By = 0;     // 0: nobody in particular
		int64_t When = 0; // microseconds since 1970
	};
	struct FState
	{
		bool bOn = false, bRequired = false;
		size_t CodesLeft = 0;
		std::vector<FEvent> Lately{}; // the newest first, twenty at the most
	};
	FState StateOf(st_id Uid);

	struct FSetUp
	{
		EResult Result = EResult::Wrong;
		std::string Secret{};             // for the phone, in base32
		std::vector<std::string> Codes{}; // the codes to write down: said this once
	};
	// Makes a secret for a user, who gives their password. It counts once Confirm took a code made from it.
	FSetUp Begin(const FAsker& By, std::string_view Password);
	// Switches it on; BeginAgain when nothing waits for a code (any longer). The user's other logins end; the one of `Token` stays.
	FSetUp Confirm(st_id Uid, std::string_view Token, std::string_view Code);
	// Ten new codes to write down; those there were no longer work.
	FSetUp NewCodes(const FAsker& By, std::string_view Password);
	// Switches it off for a user, by themselves or by who manages users (the caller checks that),
	// who gives their own password. Refused for a user they may not change, as for one who is not there.
	EResult TurnOff(const FAsker& By, std::string_view Password, st_id Uid);
	// The same from the console, for who has neither phone nor codes and nobody to ask. False when it was not on.
	bool TurnOffAtConsole(std::string_view Login);

	// Seals the seeds kept before they were sealed (476). A server asks for it as it starts.
	void SealOldSeeds();

	// The seconds since 1970 that codes, and the questions passkeys answer, are counted by. For tests: whose clock that is.
	int64_t NowSeconds();
	void SetClock(std::function<int64_t()> Seconds) noexcept;
} // namespace Strata::Core::Auth::TwoFactor
