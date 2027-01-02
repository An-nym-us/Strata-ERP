// Certificates by themselves (ACME): the signatures and requests checked with OpenSSL and against a key whose thumbprint
// another program worked out, the challenge server, the turn one server of several takes, and a whole conversation with
// Pebble, the test certificate authority of Let's Encrypt (where STRATA_PEBBLE names its program).
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "basics/OpenSslLists.h"
#include "server/OpenSslParts.h"
#include "worlds/LoginWorld.h"
#include "worlds/PretendMail.h"

#include <basics/ChildProcess.h>
#include <basics/Crypto.h>
#include <basics/Text.h>
#include <server/Acme.h>
#include <server/AcmeRenewal.h>
#include <server/Certificate.h>
#include <server/ServerCertificate.h>

#include <openssl/pem.h>
#include <openssl/x509v3.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <memory>
#include <openssl/asn1.h>
#include <openssl/bio.h>
#include <openssl/bn.h>
#include <openssl/crypto.h>
#include <openssl/ec.h>
#include <openssl/evp.h>
#include <openssl/obj_mac.h>
#include <openssl/safestack.h>
#include <openssl/x509.h>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using namespace Strata;
using namespace Strata::Server::Acme;
using namespace Strata::Core::OpenSsl;

namespace
{
	// A key made by Node's crypto, with the thumbprint Node gave for it (RFC 7638): another program's work to compare with.
	constexpr const char* NodeKey = "-----BEGIN PRIVATE KEY-----\n"
									"MIGHAgEAMBMGByqGSM49AgEGCCqGSM49AwEHBG0wawIBAQQg7ad4ZV5tAKSwqgfC\n"
									"inqoKg9jT50HDfIS9S/6qrRbequhRANCAAT541fYB1sbcMWDGA+o2WB1TJonbpUv\n"
									"YDClk0Shjte26GJvy+n4pBQwxHjS6o/O/hAlymd8REdOAouVcY5DofzT\n"
									"-----END PRIVATE KEY-----\n";
	constexpr const char* NodeJwk = R"({"crv":"P-256","kty":"EC","x":"-eNX2AdbG3DFgxgPqNlgdUyaJ26VL2AwpZNEoY7Xtug","y":"Ym_L6fikFDDEeNLqj87-ECXKZ3xER04Ci5VxjkOh_NM"})";
	constexpr const char* NodeThumbprint = "zaWW4fi6Pj130l4PWyFVKc7trrWlaBwt4345WTt7f-M";

	using FKey = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;

	FKey ReadKey(const std::string& Text)
	{
		BIO* const Memory = BIO_new_mem_buf(Text.data(), NumberAs<int>(Text.size()));
		FKey Out(PEM_read_bio_PrivateKey(Memory, nullptr, nullptr, nullptr), EVP_PKEY_free);
		BIO_free(Memory);
		return Out;
	}

	// Whether r and s, 32 bytes each, are the key's signature of the text: made into DER again and checked by OpenSSL.
	bool IsSigned(const std::string& Key, const std::string& Text, const std::string& Signature)
	{
		if (Signature.size() != 64)
		{
			return false;
		}
		ECDSA_SIG* const Parts = ECDSA_SIG_new();
		const auto Number = [&](size_t From)
		{ return BN_bin2bn(Detail::BytesOf(Signature).subspan(From).data(), 32, nullptr); };
		ECDSA_SIG_set0(Parts, Number(0), Number(32));
		unsigned char* Der = nullptr;
		const int Size = i2d_ECDSA_SIG(Parts, &Der);
		ECDSA_SIG_free(Parts);
		const FKey Held = ReadKey(Key);
		EVP_MD_CTX* const Context = EVP_MD_CTX_new();
		const bool bGood = EVP_DigestVerifyInit(Context, nullptr, EVP_sha256(), nullptr, Held.get()) == 1 &&
		                   EVP_DigestVerify(Context, Der, NumberAs<size_t>(Size), Detail::BytesOf(Text).data(), Text.size()) == 1;
		EVP_MD_CTX_free(Context);
		OPENSSL_free(Der);
		return bGood;
	}

	// A key of another kind than ES256 takes: RSA, or EC on another curve than P-256.
	std::string OtherKey(bool bRsa = true)
	{
		return Core::OpenSsl::PemOf((bRsa ? Core::OpenSsl::NewKeyOf("RSA", nullptr, 2048) : Core::OpenSsl::NewKeyOf("EC", "P-384")).get());
	}

	// The names in a request for a certificate, as OpenSSL reads them, when its signature is its own key's.
	FStrings NamesOfRequest(const std::string& Der, const std::string& Key)
	{
		const unsigned char* Reading = Detail::BytesOf(Der).data();
		X509_REQ* const Request = d2i_X509_REQ(nullptr, &Reading, NumberAs<long>(Der.size()));
		const FKey Held = ReadKey(Key);
		FStrings Out;
		if ((Request != nullptr) && X509_REQ_verify(Request, Held.get()) == 1)
		{
			STACK_OF(X509_EXTENSION)* const Extensions = X509_REQ_get_extensions(Request);
			const int At = X509v3_get_ext_by_NID(Extensions, NID_subject_alt_name, -1);
			auto* const Names = static_cast<GENERAL_NAMES*>(X509V3_EXT_d2i(X509v3_get_ext(Extensions, At)));
			for (int Index = 0; Index < CountInList<GENERAL_NAME>(Names); ++Index)
			{
				const GENERAL_NAME* const Name = InList<GENERAL_NAME>(Names, Index);
				int Kind = 0;
				const auto* const Text = static_cast<const ASN1_STRING*>(GENERAL_NAME_get0_value(Name, &Kind));
				CHECK_EQ(Kind, GEN_DNS);
				Out.emplace_back(Detail::TextFrom(ASN1_STRING_get0_data(Text), NumberAs<size_t>(ASN1_STRING_length(Text))));
			}
			GENERAL_NAMES_free(Names);
			FreeList<X509_EXTENSION, X509_EXTENSION_free>(Extensions);
		}
		X509_REQ_free(Request);
		return Out;
	}

	FStrings Rows(const char* Model, const char* Field)
	{
		FStrings Out;
		AsSystem([&](FEnv& Env)
		{
			for (const FRecordset&& Row : Base::Search(Env[Model], FDomain().OrderBy("id")))
			{
				Out.emplace_back(Row.Sudo().Get(Field).AsStr());
			}
		});
		return Out;
	}

	void Challenge(const std::string& Token, const std::string& Answer, int64_t Minutes)
	{
		AsSystem([&](FEnv& Env)
		{
			Base::Create(Env["ir.acme.challenge"], Env.Vals({{"token", Token}, {"answer", Answer}, {"until", FDatetimeValue{Now().Micros + (Minutes * int64_t{60000000})}}}));
			Env.Commit();
		});
	}

	void KeyTests()
	{
		Run("acme: the key's public half and its thumbprint are what another program makes of it (RFC 7638)", []
		{
			CHECK_EQ(PublicKeyJson(NodeKey), std::string(NodeJwk));
			CHECK_EQ(KeyThumbprint(NodeKey), std::string(NodeThumbprint));
			const std::string Made = NewAcmeKey();
			CHECK(Made != NewAcmeKey());
			CHECK_EQ(KeyThumbprint(Made).size(), size_t{43});
			CHECK_ERROR("not one of the P-256 curve", PublicKeyJson(OtherKey()));
			CHECK_ERROR("the key cannot be read", PublicKeyJson("no key"));
		});
		Run("acme: a signature is r and s, 32 bytes each, which OpenSSL checks with the key; another text or key is not signed so", []
		{
			const std::string Key = NewAcmeKey();
			const std::string Other = NewAcmeKey();
			for (const std::string& Text : FStrings{"", "eyJhbGciOiJFUzI1NiJ9.e30", std::string(5000, 'x')})
			{
				const std::string Signature = SignForAcme(Key, Text);
				CHECK_EQ(Signature.size(), size_t{64});
				CHECK(IsSigned(Key, Text, Signature));
				CHECK(!IsSigned(Key, Text + "!", Signature));
				CHECK(!IsSigned(Other, Text, Signature));
			}
			CHECK_ERROR("not one of the P-256 curve", SignForAcme(OtherKey(), "x"));
			CHECK_ERROR("not one of the P-256 curve", SignForAcme(OtherKey(false), "x"));
		});
		Run("acme: a request for a certificate names every name, signed by the certificate's own key; no name, or one that is none, is refused", []
		{
			const std::string Key = NewAcmeKey();
			const std::string Der = CertificateRequest({"erp.example.com", "shop.example.com"}, Key);
			CHECK_EQ(NamesOfRequest(Der, Key), (FStrings{"erp.example.com", "shop.example.com"}));
			CHECK(NamesOfRequest(Der, NewAcmeKey()).empty());
			CHECK_ERROR("at least one name", CertificateRequest({}, Key));
			CHECK_ERROR("is not a name a certificate is asked for", CertificateRequest({"erp.example.com", "a,DNS:evil.com"}, Key));
			CHECK_ERROR("is not a name a certificate is asked for", CertificateRequest({""}, Key));
			CHECK_EQ(NamesOfRequest(CertificateRequest({"my-erp.example.com", "*.example.com"}, Key), Key), (FStrings{"my-erp.example.com", "*.example.com"}));
		});
		Run("acme: an address's origin is its https scheme and place, and nothing is sent to one with a login or of another scheme", []
		{
			CHECK_EQ(OriginOf("https://ACME.example.org:14000/dir?x#y"), std::string("https://acme.example.org:14000"));
			CHECK_EQ(OriginOf("HTTPS://a.example.org"), std::string("https://a.example.org"));
			CHECK_EQ(OriginOf("https://a.example.org?x"), std::string("https://a.example.org"));
			CHECK_EQ(OriginOf("https://a.example.org#x"), std::string("https://a.example.org"));
			for (const std::string Address : {"http://a.example.org/", "https://", "https:///dir", "https://me@evil.example/", "https://a b/", "ftp://a/", "", "https:/a.example.org"})
			{
				CHECK_EQ(OriginOf(Address), std::string());
			}
		});
	}

	void ServerTests()
	{
		Run("acme: after a failure none asks for an hour, doubled with each in a row up to a day; what the authority asks for counts, up to a month", []
		{
			CHECK_EQ(Server::MinutesToWaitAfter(1, 0), int64_t{60});
			CHECK_EQ(Server::MinutesToWaitAfter(2, 0), int64_t{120});
			CHECK_EQ(Server::MinutesToWaitAfter(5, 0), int64_t{960});
			CHECK_EQ(Server::MinutesToWaitAfter(6, 0), int64_t{1440});
			CHECK_EQ(Server::MinutesToWaitAfter(64, 0), int64_t{1440});
			CHECK_EQ(Server::MinutesToWaitAfter(0, 0), int64_t{60});
			CHECK_EQ(Server::MinutesToWaitAfter(1, int64_t{3} * 3600), int64_t{180});
			CHECK_EQ(Server::MinutesToWaitAfter(1, (3 * 3600) + 1), int64_t{181});
			CHECK_EQ(Server::MinutesToWaitAfter(6, 3600), int64_t{1440});
			CHECK_EQ(Server::MinutesToWaitAfter(1, int64_t{1024} * 1024 * 1024 * 1024), int64_t{30} * 24 * 60);
		});
		Run("acme: the challenge server shows a token's answer while it lasts, sends others to the names' encrypted address, and nothing more", []
		{
			const FLoginWorld World(true, {"sale"});
			Challenge("good-Token_1", "good-Token_1.thumb", 5);
			Challenge("old", "old.thumb", -1);
			FAcmePlace Place;
			Place.Directory = "https://acme.example.org/directory";
			Place.Names = {"erp.example.com"};
			Place.ChallengePort = 0;
			Server::FChallengeServer Answers;
			std::string ErrorText;
			CHECK(Answers.Start("127.0.0.1", Place, 8443, ErrorText));
			const auto Get = [&](const std::string& Path, const std::string& Name = "erp.example.com")
			{ return Server::Request("127.0.0.1", Answers.Port(), "GET", Path, "", {{"Host", Name}}, ""); };
			const Server::FReply Good = Get("/.well-known/acme-challenge/good-Token_1");
			CHECK_EQ(Good.Status, 200);
			CHECK_EQ(Good.Body, std::string("good-Token_1.thumb"));
			CHECK_EQ(Get("/.well-known/acme-challenge/old").Status, 404);
			CHECK_EQ(Get("/.well-known/acme-challenge/nobody").Status, 404);
			CHECK_EQ(Get("/.well-known/acme-challenge/good-Token_1", "other.example.com").Body, std::string("good-Token_1.thumb")); // the authority may come under any name asked for
			const Server::FReply Sent = Get("/web?x=1", "ERP.example.com:80");
			CHECK_EQ(Sent.Status, 301);
			CHECK_EQ(Sent.Header("Location"), std::string("https://erp.example.com:8443/"));
			CHECK_EQ(Get("/", "evil.example.com").Status, 404);
			CHECK_EQ(Get("/.well-known/acme-challenge/a.b", "evil.example.com").Status, 404);
			CHECK_EQ(Server::Request("127.0.0.1", Answers.Port(), "POST", "/.well-known/acme-challenge/good-Token_1", "x", {{"Host", "erp.example.com"}}, "text/plain").Status, 404); // only GET is answered
			// A body is never kept, however big: a request on the open port could otherwise fill the memory.
			const std::string Big = Pretend::SentAsWritten(Answers.Port(), {"GET /.well-known/acme-challenge/good-Token_1 HTTP/1.1\r\nHost: erp.example.com\r\nConnection: close\r\nContent-Length: 1048576\r\n\r\n", std::string(size_t{1} << 20U, 'x')});
			CHECK(Big.starts_with("HTTP/1.1 413"));
			// Nobody holds a thread by sending slowly: a whole request has five seconds, not each piece of it (560).
			std::vector<std::string> Slowly{"GET /.well-known/acme-challenge/good-Token_1 HTTP/1.1\r\nHost: erp.example.com\r\nX-Slow: "};
			Slowly.insert(Slowly.end(), 7, "a");
			Slowly.emplace_back("\r\n\r\n");
			CHECK(!Has(Pretend::SentAsWritten(Answers.Port(), Slowly, std::chrono::seconds(1)), " 200 "));
			const std::string Once = Pretend::SentAsWritten(Answers.Port(), {"GET /.well-known/acme-challenge/good-Token_1 HTTP/1.1\r\nHost: erp.example.com\r\n\r\n"});
			CHECK(Has(Once, " 200 ") && Has(Once, "Connection: close"));
			// Many at once are all told the same, and what was kept a moment before is there.
			Challenge("just-now", "just-now.thumb", 5);
			std::atomic<int> Told{0};
			{
				std::vector<std::jthread> Many;
				for (int At = 0; At < 12; ++At)
				{
					Many.emplace_back([&]
					{ Told += Get("/.well-known/acme-challenge/just-now").Body == "just-now.thumb" ? 1 : 0; });
				}
			}
			CHECK_EQ(Told.load(), 12);
			Place.ChallengePort = Answers.Port();
			Server::FChallengeServer Second;
			CHECK(!Second.Start("127.0.0.1", Place, 8443, ErrorText));
			CHECK(Strata::HasPart(ErrorText, "acme_http_port"));
		}); // it stops as it goes
		Run("acme: a certificate that does for every name and a month is not asked for again; one server has the turn, and after a failure none for an hour", []
		{
			const FLoginWorld World(true, {"sale"});
			FAcmePlace Place;
			Place.Directory = "https://127.0.0.1:1/directory"; // nobody answers there
			Place.Names = {"erp.example.com"};
			const auto Give = [](const Core::FCertificate& Pair)
			{
				AsSystem([&](FEnv& Env)
				{
					Server::KeepCertificate(Env, Pair);
					Env.Commit();
				});
			};
			CHECK_ERROR("cannot be reached", Server::RenewByAcme(Place)); // none kept: asked for, and failed
			CHECK_EQ(Rows("ir.acme.account", "directory"), (FStrings{Place.Directory}));
			CHECK(Strata::HasPart(Rows("ir.acme.account", "last_problem").front(), "cannot be reached"));
			CHECK(!Server::RenewByAcme(Place)); // within the hour: not again
			const auto Rest = [] {              // how many failures in a row, and how many minutes from now none asks
				std::string Out;
				AsSystem([&](FEnv& Env)
				{
					const FRecordset Account = Base::Search(Env["ir.acme.account"], FDomain{}).Sudo();
					Out = std::to_string(Account.Get("failures").AsInt()) + " failed, " + std::to_string(std::lround((Account.Get("asking_until").AsDatetime() - Now()) / 60)) + " minutes";
					Base::Write(Account, Env.Vals({{"asking_until", FValue()}}));
					Env.Commit();
				});
				return Out;
			};
			CHECK_EQ(Rest(), std::string("1 failed, 60 minutes"));
			Give(Core::MakeCertificate({"erp.example.com"}));
			CHECK_ERROR("cannot be reached", Server::RenewByAcme(Place)); // Strata's own does not do
			CHECK_EQ(Rest(), std::string("2 failed, 120 minutes"));
			CHECK_EQ(Rows("ir.acme.account", "directory").size(), size_t{1});
			bool bNoticed = false;
			AsSystem([&](FEnv& Env)
			{ bNoticed = !Base::Search(Env["ir.notice"], FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = "certificate"}}).IsEmpty(); });
			CHECK(bNoticed);
		});
	}

	// Pebble, on ports of its own, with a certificate made here that the conversation trusts. It refuses half of the nonces,
	// as an authority may, and checks at once.
	class FPebble
	{
	public:
		explicit FPebble(int ChallengePort) : Port(FreePort())
		{
			std::filesystem::create_directories(Folder);
			const Core::FCertificate Own = Core::MakeCertificate({"127.0.0.1", "localhost"});
			std::ofstream(Folder / "cert.pem", std::ios::binary) << Own.Certificate;
			std::ofstream(Folder / "key.pem", std::ios::binary) << Own.Key;

			const int SecondPort = FreePort(); // once the first is known, so that they differ
			Management = SecondPort;
			const std::string Config = R"({"pebble":{"listenAddress":"127.0.0.1:)" + std::to_string(Port) + R"(","managementListenAddress":"127.0.0.1:)" + std::to_string(Management) +
			                           R"(","certificate":")" + Path("cert.pem") + R"(","privateKey":")" + Path("key.pem") + R"(","httpPort":)" + std::to_string(ChallengePort) +
			                           R"(,"tlsPort":)" + std::to_string(FreePort()) + R"(,"ocspResponderURL":"","externalAccountBindingRequired":false}})";
			std::ofstream(Folder / "pebble.json", std::ios::binary) << Config;
			Process = std::make_unique<Core::FChildProcess>(Core::EnvironmentValue("STRATA_PEBBLE"), std::vector<std::string>{"-config", Path("pebble.json")}, [](const std::string&) noexcept {},
			                                                Core::FEnvironment{{"PEBBLE_VA_NOSLEEP", "1"}, {"PEBBLE_WFE_NONCEREJECT", "50"}});
			CHECK(Becomes([&]
			{ return Server::Request("127.0.0.1", Port, "GET", "/dir", "", {}, "", Own.Certificate).Status == 200; }));
			// What it signs with is new at each start: trusted as a browser trusts Let's Encrypt's, for these tests alone.
			Core::TrustAlsoForTests(Server::Request("127.0.0.1", Management, "GET", "/roots/0", "", {}, "", Own.Certificate).Body);
		}
		~FPebble()
		{
			TakeDown("ending Pebble", [this]
			{
				Core::TrustAlsoForTests("");
				Process->Stop(0);
			});
			DropFolder(Folder);
		}
		FPebble(const FPebble&) = delete;
		FPebble& operator=(const FPebble&) = delete;
		FPebble(FPebble&&) = delete;
		FPebble& operator=(FPebble&&) = delete;

		[[nodiscard]] std::string Directory() const
		{
			return "https://127.0.0.1:" + std::to_string(Port) + "/dir";
		}
		std::string Path(const char* Name) const
		{
			return (Folder / Name).generic_string();
		}

	private:
		std::filesystem::path Folder = std::filesystem::temp_directory_path() / ("strata-pebble-" + Core::Crypto::Hex(Core::Crypto::RandomBytes(8)));
		int Port = 0, Management = 0;
		std::unique_ptr<Core::FChildProcess> Process{};

		// A port nobody listens on now: one the system gave, let go again.
		static int FreePort()
		{
			Server::FChallengeServer Probe;
			FAcmePlace Any;
			Any.ChallengePort = 0;
			std::string Ignored;
			Probe.Start("127.0.0.1", Any, 443, Ignored);
			const int Found = Probe.Port();
			Probe.Stop();
			return Found;
		}
	};

	void PebbleTests()
	{
		Run("acme: Pebble gives out a certificate once it reached this server under its name; it is kept for every server, and the turn is given back", []
		{
			if (Core::EnvironmentValue("STRATA_PEBBLE").empty())
			{
				Skip("STRATA_PEBBLE does not name Pebble's program (pebble.exe)", "Pebble");
				return;
			}
			const FLoginWorld World(true, {"sale"});
			FAcmePlace Place;
			Place.Names = {"localhost"};
			Place.ChallengePort = 0;
			Server::FChallengeServer Answers;
			Server::FChallengeServer AnswersOld; // localhost may be either, as the system that Pebble asks says
			std::string ErrorText;
			CHECK(Answers.Start("::1", Place, 443, ErrorText));
			Place.ChallengePort = Answers.Port();
			AnswersOld.Start("127.0.0.1", Place, 443, ErrorText);
			const FPebble Pebble(Answers.Port());
			Place.Directory = Pebble.Directory();
			Place.TrustedFile = Pebble.Path("cert.pem");
			Place.Email = "it@example.com";
			CHECK_ERROR("the certificate authority's terms are at data:text/plain,Do%20what%20thou%20wilt: read them", Server::RenewByAcme(Place));
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Base::Search(Env["ir.acme.account"], FDomain{}), Env.Vals({{"asking_until", FValue()}}));
				Env.Commit();
			});
			Place.AgreedTerms = "data:text/plain,Do%20what%20thou%20wilt";
			CHECK(Server::RenewByAcme(Place));
			std::optional<Core::FCertificate> Stored;
			AsSystem([&](FEnv& Env)
			{ Stored = Server::StoredCertificate(Env); });
			CHECK(Stored.has_value());
			const Core::FCertificate Kept = MustBeThere(Stored);
			CHECK(!Core::IsOwnCertificate(Kept.Certificate));
			CHECK(Core::IsCertificateFor(Kept.Certificate, "localhost"));
			CHECK(Strata::HasPart(Core::CertificateIssuer(Kept.Certificate), "Pebble"));
			CHECK(Rows("ir.acme.account", "address").front().starts_with(Place.Directory.substr(0, Place.Directory.size() - 4)));
			CHECK_EQ(Rows("ir.acme.account", "asking_until"), (FStrings{""}));
			CHECK(Rows("ir.acme.challenge", "token").empty()); // shown only while asked
			CHECK(!Server::RenewByAcme(Place));                // it does: not asked for again
			Place.Names = {"localhost", "127.0.0.2.nip.invalid"};
			CHECK_ERROR("the certificate authority could not reach this server under its name", Server::RenewByAcme(Place));
			CHECK(Rows("ir.acme.challenge", "token").empty());
			AnswersOld.Stop();
			Answers.Stop();
		});
	}

	void ServerAcmeTestsEach()
	{
		KeyTests();
		ServerTests();
		PebbleTests();
	}
} // namespace

extern const FArea ServerAcmeTests;
constinit const FArea ServerAcmeTests("acme", {}, ServerAcmeTestsEach);
