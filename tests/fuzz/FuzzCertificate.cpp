// Fuzz target: the files given for a certificate on the Settings screen. The input is the certificate file, the key file and
// the password, apart by a zero byte each (the key and the password may be left out); what opens is then looked at as the
// screen does: its names, issuer, end and what keeps it from being used.
#include "Fuzz.h"
#include "Strata/Sdk.h"

#include <cstddef>
#include <string>

#include <server/Certificate.h>

STRATA_FUZZ_TARGET(Certificate)
{
	using namespace Strata::Core;
	const size_t KeyAt = Input.find('\0');
	const size_t PasswordAt = KeyAt == std::string_view::npos ? KeyAt : Input.find('\0', KeyAt + 1);
	const std::string First(Input.substr(0, KeyAt));
	const std::string Second = KeyAt == std::string_view::npos ? "" : std::string(Input.substr(KeyAt + 1, PasswordAt == std::string_view::npos ? std::string_view::npos : PasswordAt - KeyAt - 1));
	const std::string Password = PasswordAt == std::string_view::npos ? "" : std::string(Input.substr(PasswordAt + 1));
	const FCertificate Opened = OpenCertificateFiles(First, Second, Password);
	Strata::Fuzz::Expect(Opened.Certificate.starts_with("-----BEGIN CERTIFICATE-----") && !Opened.Key.empty(), "what opened is a certificate and a key");
	Strata::Fuzz::Expect(!Strata::HasPart(Opened.Key, "ENCRYPTED"), "the key is kept without its password");
	CertificateIssuer(Opened.Certificate);
	CertificateEndsAt(Opened.Certificate);
	NamesOfCertificateText(Opened.Certificate);
	CertificateProblems(Opened, "erp.example.com");
}
