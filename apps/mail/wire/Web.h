// Asking a provider's web address for a permission (OAuth 2, RFC 6749 and 7636): the little of HTTPS that takes, and the
// words made up for one sign-in. The connection is cpp-httplib's, the numbers and the sums OpenSSL's.
#pragma once

#include "Connection.h"
#include "Strata/sdk/SdkFixed.h"

#include <chrono>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Mail::Wire
{

	using FFormValues = std::vector<std::pair<std::string, std::string>>;

	struct FWebAnswer
	{
		int Status = 0;
		std::string Body;
	};

	// Sends a form to an address that begins with https://, and gives what it answers, whatever that is. `Certificate`: of
	// a server that signs its own, as PEM. `Rule`: where a connection may go (the host's, from the model ir.outgoing).
	// `Most`: how long all of it may take, from looking the name up to the last byte of the answer. Throws an FWireError:
	// NoConnection when the rule refuses the address, nobody answers in that time, or not who it should be.
	FWebAnswer PostForm(const std::string& Address, const FFormValues& Values, const std::string& Certificate = {}, const Strata::Network::FOutgoingRule& Rule = Strata::Network::RuleOfTheSettings(), std::chrono::milliseconds Most = std::chrono::seconds(60));

	// An address with these values behind it: "https://one.example/in?client_id=7&scope=a%20b".
	std::string WithValues(const std::string& Address, const FFormValues& Values);

	// The server a web address names, in small letters and without its port. Empty for one that does not begin with
	// https:// and the plain name of a server: what a browser and this program could read as two servers is none (717).
	std::string HostOfPage(std::string_view Address);

	// A provider whose own servers are known here: what it permits goes to those and to no other, whatever a form says.
	struct FKnownProvider
	{
		std::string_view Name;
		Strata::TFixedList<std::string_view, 4> Domains;     // what it is known by; strangers have pages under them too
		std::string_view SignInPage, TokenPage;              // the only pages where it signs people in and gives permissions ("*": any one name)
		Strata::TFixedList<std::string_view, 5> MailServers; // where a permission may be used
	};
	// The one this server belongs to, or none.
	const FKnownProvider* KnownProviderOf(std::string_view Host);
	// Whether an address is this page of a known provider: letter for letter, but for one name (a Microsoft tenant) where the page has "*".
	bool IsKnownPage(std::string_view Address, std::string_view Page);

	// A word of 43 letters that nobody guesses, and the sum of one by which it is known without being told (SHA-256).
	std::string MakeSecretWord();
	std::string SumOfWord(std::string_view Word);

	// What a provider says about who signed in (an ID token, RFC 7519). It is read and not proved: it has to come from the
	// provider itself over an encrypted connection. Empty when it is none.
	std::string ReadIdentity(std::string_view Token);

} // namespace Mail::Wire
