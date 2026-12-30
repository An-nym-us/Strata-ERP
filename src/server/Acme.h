// Certificates by themselves (ACME, RFC 8555): asked for at a certificate authority such as Let's Encrypt, which first
// checks that this server answers under the names asked for (the http-01 challenge), and renewed in time. All of the
// cryptography is OpenSSL's; this says what is sent, and checks every answer before it is believed.
#pragma once

#include "server/Certificate.h"

#include <Strata/sdk/SdkText.h>

#include <cstdint>
#include <string>
#include <vector>

namespace Strata::Server::Acme
{
	// Where and for what certificates are asked, from strata.conf (acme_*). Off while `Directory` is empty.
	struct FAcmePlace
	{
		std::string Directory{};          // https://acme-v02.api.letsencrypt.org/directory, or the address of another
		std::vector<std::string> Names{}; // what the certificate is for: names of the internet, never addresses
		std::string Email{};              // whom the authority tells when something is wrong; may be empty
		std::string AgreedTerms{};        // the address of the authority's terms, which whoever runs the server agreed to
		std::string TrustedFile{};        // a PEM file with who signed the authority's own certificate; empty: the system's
		int ChallengePort = 80;           // where the authority asks: plain HTTP, as http-01 has it

		[[nodiscard]] bool IsOn() const noexcept
		{
			return !Directory.empty();
		}
	};

	// An account at the authority: its key (PEM), and its address there once it has one.
	struct FAccount
	{
		std::string Key;
		std::string Address;
	};

	// Where the answers to the authority's questions are put, for every server of the database to give: a token and
	// what it asks to be shown for it.
	class IChallenges
	{
	public:
		IChallenges() = default;
		virtual ~IChallenges();
		IChallenges(const IChallenges&) = delete;
		IChallenges& operator=(const IChallenges&) = delete;
		IChallenges(IChallenges&&) = delete;
		IChallenges& operator=(IChallenges&&) = delete;
		virtual void Publish(const std::string& Token, const std::string& Answer) = 0;
		virtual void Withdraw(const std::string& Token) = 0;
	};

	// The authority said no for now and when to ask again (rateLimited, RFC 8555 6.6, with Retry-After in seconds).
	struct FAcmeRefusal : FError
	{
		FAcmeRefusal(const std::string& Text, int64_t InSeconds)
			: FError(Text), Seconds(InSeconds)
		{
		}
		[[nodiscard]] const char* what() const noexcept override;
		int64_t Seconds;
	};

	// A new key for an account or a certificate (P-256), as PEM.
	std::string NewAcmeKey();
	// The key's public half as a JSON Web Key, with its members in the order RFC 7638 sorts them.
	std::string PublicKeyJson(const std::string& Key);
	// What names the key to the authority in an answer: base64url of the SHA-256 of PublicKeyJson (RFC 7638).
	std::string KeyThumbprint(const std::string& Key);
	// A text signed with ES256 as JSON Web Signatures want it: r and s, 32 bytes each, not DER.
	std::string SignForAcme(const std::string& Key, const std::string& Text);
	// A request for a certificate for the names (DER), signed by the certificate's own key.
	std::string CertificateRequest(const std::vector<std::string>& Names, const std::string& Key);
	// The part of an address before its path ("https://host:port"), lowercase; empty when it is not an https address.
	std::string OriginOf(const std::string& Address);

	// Asks for a certificate for `Place.Names`, making the account first when it has no address (which is then filled in).
	// Takes up to a few minutes; throws an FError that says in plain words what went wrong. The certificate is checked
	// against its key and its names before it is given back.
	Core::FCertificate AskForCertificate(const FAcmePlace& Place, FAccount& Account, IChallenges& Challenges);
} // namespace Strata::Server::Acme
