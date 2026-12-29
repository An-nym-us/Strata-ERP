// Strata: passkeys (WebAuthn). Instead of a password a person uses a key their phone, computer or security
// key keeps and gives nobody; it signs a question of the server's, after it saw the person (a finger, a face, a
// PIN). The server keeps the public half alone, so nothing read from the database logs anyone in. A passkey
// works on the server name it was made for only: a look-alike site gets nothing it could use.
#pragma once
#include "login/Auth.h"

#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core::Auth::Passkeys
{
	// How long a question may take to be answered.
	inline constexpr int64_t AskedSeconds = 300;
	// How many a person may have.
	inline constexpr size_t MostPasskeys = 20;

	// What a browser answers, as bytes (its own words: clientDataJSON, authenticatorData).
	struct FAnswer
	{
		std::string Id;         // which passkey answers
		std::string ClientData; // what was asked, and by which page
		std::string AuthenticatorData;
		std::string Signature;
	};

	// The server as a browser sees it: the name passkeys are made for, and the address of its pages
	// ("https://erp.example.com:8443"), which is empty when the connection is not encrypted.
	struct FSite
	{
		std::string Name, Page;
	};

	// A question for who wants to log in. It is good once, for AskedSeconds; nothing is kept of it before it was answered.
	std::string AskToLogIn();
	// Logs in who answered it. Ok only for a passkey of a user who may log in, made for the server's name;
	// Refused while its user must choose a new password, which only the password leads to. No code is asked: the key is
	// one thing and the finger another. `Device`: the device token the browser sent.
	FLogin Login(const FAnswer& Answer, const FSite& Site, std::string_view Device);

	// What a browser is told to make a passkey with.
	struct FOffer
	{
		EResult Result = EResult::Wrong;
		std::string Question{};
		std::vector<std::string> Known{}; // the passkeys the user has: their device makes no second one
	};
	// For a user who gives their password.
	FOffer Offer(const FAsker& By, std::string_view Password);
	// Keeps a passkey made for that offer: `PublicKey` is how OpenSSL and browsers write one (SubjectPublicKeyInfo).
	// Why it is not taken, or empty. `Token`: the session it is made in, which must still be open.
	std::string Keep(st_id Uid, std::string_view Token, const FAnswer& Answer, const std::string& PublicKey, std::string_view Name, const FSite& Site);

	struct FPasskey
	{
		st_id Id = 0;
		std::string Name, Host;
		int64_t Made = 0, Used = 0; // microseconds since 1970; 0: never
	};
	std::vector<FPasskey> Of(st_id Uid);
	// Takes one away, by its user or (bAsManager) who manages users and may change this one, who gives their own password, and ends the logins it
	// opened but for the one at work. Refused when there is none such.
	EResult Remove(const FAsker& By, std::string_view Password, st_id PasskeyId);
} // namespace Strata::Core::Auth::Passkeys
