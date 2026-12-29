// A certificate given on the Settings screen: the files read, what is wrong with them said in plain words, and the route that
// keeps one for Settings administrators alone and has the server show it at once.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "basics/OpenSslLists.h"
#include "server/OpenSslParts.h"
#include "worlds/KeyFolder.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <openssl/asn1.h>
#include <openssl/bio.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/obj_mac.h>
#include <openssl/safestack.h>
#include <openssl/x509.h>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <basics/Crypto.h>
#include <basics/Secrets.h>
#include <server/Acme.h>
#include <server/AcmeRenewal.h>
#include <server/Certificate.h>
#include <server/ServerCertificate.h>

#include <openssl/pem.h>
#include <openssl/pkcs12.h>
#include <openssl/x509v3.h>

using namespace Strata;

namespace
{
	using FKey = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
	using FX509 = std::unique_ptr<X509, decltype(&X509_free)>;

	// A certificate and its key made here, as PEM.
	struct FMade
	{
		std::string Certificate, Key;
	};

	template <typename Write>
	std::string Written(const Write& Into)
	{
		BIO* const Memory = BIO_new(BIO_s_mem());
		Into(Memory);
		char* Bytes = nullptr;
		const auto Size = BIO_get_mem_data(Memory, &Bytes);
		std::string Out(Bytes, NumberAs<size_t>(Size));
		BIO_free(Memory);
		return Out;
	}
	std::string PemOf(X509* Certificate)
	{
		return Written([&](BIO* Memory) noexcept
		{ PEM_write_bio_X509(Memory, Certificate); });
	}
	std::string PemOf(EVP_PKEY* Key, const char* Password = nullptr)
	{
		return Written([&](BIO* Memory)
		{ PEM_write_bio_PrivateKey(Memory, Key, Password ? EVP_aes_256_cbc() : nullptr, Password ? Detail::BytesOf(Password).data() : nullptr, Password ? NumberAs<int>(std::string_view(Password).size()) : 0, nullptr, nullptr); });
	}
	FX509 Read(const std::string& Text)
	{
		BIO* const Memory = BIO_new_mem_buf(Text.data(), NumberAs<int>(Text.size()));
		FX509 Out(PEM_read_bio_X509(Memory, nullptr, nullptr, nullptr), X509_free);
		BIO_free(Memory);
		return Out;
	}
	FKey ReadKey(const std::string& Text)
	{
		BIO* const Memory = BIO_new_mem_buf(Text.data(), NumberAs<int>(Text.size()));
		FKey Out(PEM_read_bio_PrivateKey(Memory, nullptr, nullptr, nullptr), EVP_PKEY_free);
		BIO_free(Memory);
		return Out;
	}

	// What one made here is: an authority signs others; a server's is for names, and for `Use` ("serverAuth").
	struct FAsked
	{
		std::string Name;
		std::string Names = {}; // "DNS:erp.example.com,IP:127.0.0.1"; empty for an authority
		const FMade* Signer = nullptr;
		int From = -1, To = 30; // days from now
		std::string Use = "serverAuth";
		bool bShortKey = false;
	};
	FMade Make(const FAsked& Asked)
	{
		const Core::OpenSsl::FPrivateKey Key = Asked.bShortKey ? Core::OpenSsl::NewKeyOf("RSA", nullptr, 1024) : Core::OpenSsl::NewKey();
		FX509 Made(X509_new(), X509_free);
		X509_set_version(Made.get(), 2);
		static int32_t Serial = 100;
		++Serial;
		ASN1_INTEGER_set(X509_get_serialNumber(Made.get()), Serial);
		X509_NAME* const Subject = X509_get_subject_name(Made.get());
		X509_NAME_add_entry_by_txt(Subject, "CN", MBSTRING_UTF8, Detail::BytesOf(Asked.Name).data(), NumberAs<int>(Asked.Name.size()), -1, 0);
		const FX509 Signer = (Asked.Signer != nullptr) ? Read(Asked.Signer->Certificate) : FX509(nullptr, X509_free);
		X509_set_issuer_name(Made.get(), Signer ? X509_get_subject_name(Signer.get()) : Subject);
		X509_time_adj_ex(X509_getm_notBefore(Made.get()), Asked.From, 0, nullptr);
		// Half a day more than asked: days left are counted in whole days, and one made to end in exactly 20 would read 19 a
		// second later, on a busy computer between two checks of the same test.
		X509_time_adj_ex(X509_getm_notAfter(Made.get()), Asked.To, 43200, nullptr);
		X509_set_pubkey(Made.get(), Key.get());
		X509V3_CTX Context{};
		X509V3_set_ctx(&Context, Signer ? Signer.get() : Made.get(), Made.get(), nullptr, nullptr, 0);
		const auto Add = [&](int Kind, const std::string& Value) noexcept
		{
			X509_EXTENSION* const Extension = X509V3_EXT_conf_nid(nullptr, &Context, Kind, Value.c_str());
			X509_add_ext(Made.get(), Extension, -1);
			X509_EXTENSION_free(Extension);
		};
		Add(NID_basic_constraints, Asked.Names.empty() ? "critical,CA:TRUE" : "CA:FALSE");
		if (!Asked.Names.empty())
		{
			Add(NID_subject_alt_name, Asked.Names);
			Add(NID_ext_key_usage, Asked.Use);
		}
		const FKey SignerKey = (Asked.Signer != nullptr) ? ReadKey(Asked.Signer->Key) : FKey(nullptr, EVP_PKEY_free);
		X509_sign(Made.get(), SignerKey ? SignerKey.get() : Key.get(), EVP_sha256());
		return {.Certificate = PemOf(Made.get()), .Key = PemOf(Key.get())};
	}

	// A .pfx of a certificate, its key and those it was signed by.
	std::string PfxOf(const FMade& Own, const std::vector<std::string>& Signers, const char* Password)
	{
		const FX509 Certificate = Read(Own.Certificate);
		const FKey Key = ReadKey(Own.Key);
		STACK_OF(X509)* const Others = sk_X509_new_null();
		for (const std::string& One : Signers)
		{
			Core::OpenSsl::AddToList<X509>(Others, Read(One).release());
		}
		PKCS12* const File = PKCS12_create(Password, "strata", Key.get(), Certificate.get(), Others, 0, 0, 0, 0, 0);
		Core::OpenSsl::FreeList<X509, X509_free>(Others);
		unsigned char* Bytes = nullptr;
		const int Size = i2d_PKCS12(File, &Bytes);
		std::string Out(Detail::TextFrom(Bytes, NumberAs<size_t>(Size)));
		OPENSSL_free(Bytes);
		PKCS12_free(File);
		return Out;
	}

	size_t CertificatesIn(const std::string& Text) noexcept
	{
		size_t Count = 0;
		for (size_t At = Text.find("BEGIN CERTIFICATE"); At != std::string::npos; At = Text.find("BEGIN CERTIFICATE", At + 1))
		{
			++Count;
		}
		return Count;
	}

	// An authority, one in between, and a server's certificate for erp.example.com and 127.0.0.1 that the second signed.
	struct FAuthorities
	{
		FMade Root = Make({.Name = "Test Root", .To = 3650});
		FMade Between = Make({.Name = "Test Between", .Signer = &Root, .To = 365});
		FMade Server = Make({.Name = "erp.example.com", .Names = "DNS:erp.example.com,IP:127.0.0.1", .Signer = &Between});
		[[nodiscard]] std::string Chain() const
		{
			return Server.Certificate + Between.Certificate;
		}
	};

	void ReadingTests()
	{
		Run("certificate: files are read as PEM, the key apart or in the same file, or as a .pfx; a password opens them and nothing else", []
		{
			const FAuthorities Made;
			const std::string Fingerprint = Core::CertificateFingerprint(Made.Server.Certificate);
			const Core::FCertificate Apart = Core::OpenCertificateFiles(Made.Chain(), Made.Server.Key, "");
			CHECK_EQ(Core::CertificateFingerprint(Apart.Certificate), Fingerprint);
			CHECK_EQ(CertificatesIn(Apart.Certificate), size_t{2});
			CHECK_EQ(Core::OpenCertificateFiles(Made.Chain() + Made.Server.Key, "", "").Certificate, Apart.Certificate);
			// Those it was signed by come in order after it, whatever order they were given in; one that signed nothing is left out.
			const Core::FCertificate Shuffled = Core::OpenCertificateFiles(Made.Server.Certificate + Made.Root.Certificate + Make({.Name = "Stranger"}).Certificate + Made.Between.Certificate, Made.Server.Key, "");
			CHECK_EQ(Shuffled.Certificate, Made.Chain() + Made.Root.Certificate);
			// A key with a password: opened with it, and kept without one.
			const std::string Locked = PemOf(ReadKey(Made.Server.Key).get(), "sesame");
			CHECK(Strata::HasPart(Locked, "ENCRYPTED"));
			CHECK_ERROR("the key is protected by a password: type it in", Core::OpenCertificateFiles(Made.Chain(), Locked, ""));
			CHECK_ERROR("the password does not open the key", Core::OpenCertificateFiles(Made.Chain(), Locked, "open up"));
			const Core::FCertificate Opened = Core::OpenCertificateFiles(Made.Chain(), Locked, "sesame");
			CHECK_EQ(Opened.Key, Apart.Key);
			// A .pfx holds both.
			const std::string Pfx = PfxOf(Made.Server, {Made.Root.Certificate, Made.Between.Certificate}, "sesame");
			const Core::FCertificate FromPfx = Core::OpenCertificateFiles(Pfx, "", "sesame");
			CHECK_EQ(FromPfx.Certificate, Shuffled.Certificate);
			CHECK_EQ(FromPfx.Key, Apart.Key);
			CHECK_ERROR("the file is protected by a password: type it in", Core::OpenCertificateFiles(Pfx, "", ""));
			CHECK_ERROR("the password does not open the file", Core::OpenCertificateFiles(Pfx, "", "sesame!"));
			CHECK_ERROR("a .pfx or .p12 file holds the key itself", Core::OpenCertificateFiles(Pfx, Made.Server.Key, "sesame"));
			// What is no certificate, or wants more.
			CHECK_ERROR("the key is missing: give its file too", Core::OpenCertificateFiles(Made.Chain(), "", ""));
			CHECK_ERROR("there is no key in the key file", Core::OpenCertificateFiles(Made.Chain(), Made.Between.Certificate, ""));
			CHECK_ERROR("the key cannot be read", Core::OpenCertificateFiles(Made.Chain(), "-----BEGIN PRIVATE KEY-----\nbroken\n-----END PRIVATE KEY-----\n", ""));
			CHECK_ERROR("there is no certificate in the file", Core::OpenCertificateFiles("-----BEGIN NOTHING-----", Made.Server.Key, ""));
			CHECK_ERROR("this is neither a certificate (PEM) nor a .pfx or .p12 file", Core::OpenCertificateFiles(std::string("\x30\x03\x02\x01\x00", 5), "", ""));
			CHECK_ERROR("no certificate was given", Core::OpenCertificateFiles("", Made.Server.Key, ""));
			CHECK_ERROR("256 KB at the most", Core::OpenCertificateFiles(std::string(Core::MostCertificateBytes + 1, 'x'), "", ""));
			CHECK_ERROR("256 KB at the most", Core::OpenCertificateFiles(Made.Chain(), std::string(Core::MostCertificateBytes + 1, 'x'), ""));
			std::string Many = Made.Server.Certificate;
			for (size_t Index = 0; Index < Core::MostChainedCertificates; ++Index)
			{
				Many += Made.Between.Certificate;
			}
			CHECK_ERROR("the file holds more than 10 certificates", Core::OpenCertificateFiles(Many, Made.Server.Key, ""));
			CHECK_EQ(CertificatesIn(Core::OpenCertificateFiles(Many.substr(0, Many.size() - Made.Between.Certificate.size()), Made.Server.Key, "").Certificate), size_t{2});
		});
	}

	void ProblemTests()
	{
		Run("certificate: what keeps one from being used is said in plain words: another's key, its days, a name, one missing in between, who gave it out, its use, a short key", []
		{
			const FAuthorities Made;
			Core::TrustAlsoForTests(Made.Root.Certificate);
			const auto Problems = [](const std::string& Certificate, const std::string& Key, const std::string& Name = "erp.example.com")
			{
				std::string Out;
				for (const std::string& One : Core::CertificateProblems({.Certificate = Certificate, .Key = Key}, Name))
				{
					Out += One + "\n";
				}
				return Out;
			};
			CHECK_EQ(Problems(Made.Chain(), Made.Server.Key), std::string());
			CHECK_EQ(Problems(Made.Chain(), Made.Server.Key, "127.0.0.1"), std::string());
			CHECK_EQ(Problems(Made.Chain(), Made.Between.Key), std::string("the key is not the one this certificate was made for\n"));
			CHECK_EQ(Problems(Made.Chain(), "no key"), std::string("the key is not the one this certificate was made for\n"));
			CHECK_EQ(Problems(Made.Chain(), Made.Server.Key, "other.example.com"), std::string("it is not made for other.example.com, the address this screen was opened under, but for erp.example.com, 127.0.0.1\n"));
			const FMade Ended = Make({.Name = "ended", .Names = "DNS:erp.example.com", .Signer = &Made.Between, .From = -20, .To = -1});
			CHECK(Has(Problems(Ended.Certificate + Made.Between.Certificate, Ended.Key), "it ended on "));
			const FMade Later = Make({.Name = "later", .Names = "DNS:erp.example.com", .Signer = &Made.Between, .From = 5, .To = 50});
			CHECK(Has(Problems(Later.Certificate + Made.Between.Certificate, Later.Key), "it is good only from "));
			const FMade OldBetween = Make({.Name = "Old Between", .Signer = &Made.Root, .From = -20, .To = -1});
			const FMade UnderOld = Make({.Name = "under old", .Names = "DNS:erp.example.com", .Signer = &OldBetween});
			CHECK(Has(Problems(UnderOld.Certificate + OldBetween.Certificate, UnderOld.Key), "a certificate it was signed by (Old Between) ended on "));
			CHECK(Has(Problems(Made.Server.Certificate, Made.Server.Key), "one in between is missing: put the certificates it was signed by (the chain or bundle file of Test Between) after it"));
			const Core::FCertificate Own = Core::MakeCertificate({"erp.example.com"});
			CHECK(Has(Problems(Own.Certificate, Own.Key), "it is signed by itself, so every browser warns about it"));
			const FMade ForPeople = Make({.Name = "people", .Names = "DNS:erp.example.com", .Signer = &Made.Between, .Use = "clientAuth"});
			CHECK_EQ(Problems(ForPeople.Certificate + Made.Between.Certificate, ForPeople.Key), std::string("it is not made for web servers (TLS Web Server Authentication)\n"));
			const FMade Short = Make({.Name = "short", .Names = "DNS:erp.example.com", .Signer = &Made.Between, .bShortKey = true});
			CHECK_EQ(Problems(Short.Certificate + Made.Between.Certificate, Short.Key), std::string("its key is too short (1024 bits): browsers want 2048 at least\n"));
			CHECK_EQ(Problems("no certificate", Made.Server.Key), std::string("this is not a certificate\n"));
			Core::TrustAlsoForTests("");
			CHECK_EQ(Problems(Made.Chain() + Made.Root.Certificate, Made.Server.Key), std::string("it is given out by an authority this computer does not trust (Test Root)\n"));
			CHECK_EQ(Core::CertificateIssuer(Made.Server.Certificate), std::string("Test Between"));
			CHECK(Core::CertificateEndsAt(Made.Server.Certificate) > FDatetimeValue::Now().Micros + (int64_t{29} * 86400 * 1000000));
		});
	}

	void ScreenTests()
	{
		Run("certificate: browsers are told to come encrypted only by the names an authority's certificate is shown for, and not where Strata's own is", []
		{
			const FLoginWorld World;
			const FAuthorities Made;
			const Core::FCertificate Own = Core::MakeCertificate({"127.0.0.1"});
			const FMade Office = Make({.Name = "office.localhost", .Names = "DNS:office.localhost", .Signer = &Made.Between});
			Server::FServer Http;
			std::string ErrorText;
			CHECK(Http.Encrypt(Own.Certificate, Own.Key, ErrorText));
			Http.RenewDatabaseCertificatesFrom([&]
			{ return std::vector<std::tuple<std::string, std::string, std::string>>{{"", Office.Certificate + Made.Between.Certificate, Office.Key}}; }, [](const std::string&) noexcept
			{ return std::string(); });
			Http.RenewCertificate();
			CHECK(Http.Start("127.0.0.1", 0, ErrorText));
			const auto Told = [&](const char* Name, const std::string& Trusted)
			{
				const Server::FReply Got = Server::Request(Name, Http.Port(), "GET", "/api/session", "", {}, "application/json", Trusted);
				CHECK_EQ(Got.Status, 401);
				return Got.Header("Strict-Transport-Security");
			};
			CHECK(Has(Told("office.localhost", Made.Root.Certificate), "max-age="));
			CHECK_EQ(Told("127.0.0.1", Own.Certificate), "");
			// Whoever looks after them is told of each: the server's own and those given for names of their own.
			Core::FServedCertificate Served;
			Served.Take(Own);
			CHECK_EQ(Served.Certificates(), FStrings{Own.Certificate});
			CHECK(Served.TakeForDatabases({{"one", {Office.Certificate, Office.Key}}}, [](const std::string&)
			{ return std::string("one"); })
			          .empty());
			CHECK_EQ(Served.Certificates(), (FStrings{Own.Certificate, Office.Certificate}));
		});

		Run("certificate: one that ends within 30 days, or has ended, is a notice for the operator once an hour, counted again; Strata's own is not", []
		{
			const FLoginWorld World(true, {"sale"});
			const FAuthorities Made;
			const auto Notices = []
			{
				FStrings Out;
				AsSystem([&](FEnv& Env)
				{
					for (const FRecordset&& Notice : Base::Search(Env["ir.notice"], FDomain().OrderBy("id")))
					{
						Out.push_back(std::string(Notice.Get("kind").AsStr()) + " " + std::to_string(Notice.Get("times").AsInt()) + ": " + std::string(Notice.Get("name").AsStr()));
					}
				});
				return Out;
			};
			Server::NoteIfCertificateEnds(Make({.Name = "long.example.com", .Names = "DNS:long.example.com", .Signer = &Made.Between, .To = 31}).Certificate);
			Server::NoteIfCertificateEnds(Core::MakeCertificate({"127.0.0.1"}, 5).Certificate);
			const std::string Thirty = Make({.Name = "thirty.example.com", .Names = "DNS:thirty.example.com", .Signer = &Made.Between, .To = 30}).Certificate;
			CHECK_EQ(Core::CertificateDaysLeft(Thirty), Core::RenewDays);
			Server::NoteIfCertificateEnds(Thirty); // a new one is made 30 days before: told only past that
			CHECK(Notices().empty());
			const std::string Ending = Make({.Name = "erp.example.com", .Names = "DNS:erp.example.com", .Signer = &Made.Between, .To = 20}).Certificate;
			Server::NoteIfCertificateEnds(Ending);
			Server::NoteIfCertificateEnds(Ending);
			const std::string Days = std::to_string(Core::CertificateDaysLeft(Ending));
			CHECK_EQ(Notices(), (FStrings{"certificate 2: The certificate for erp.example.com ends in " + Days + " days. Give a new one on the Settings screen before then."}));
			Server::NoteIfCertificateEnds(Make({.Name = "old.example.com", .Names = "DNS:old.example.com", .Signer = &Made.Between, .From = -30, .To = -1}).Certificate);
			CHECK_EQ(Notices().back(), "certificate 1: The certificate for old.example.com has ended: browsers refuse it. Give a new one on the Settings screen.");
		});

		Run("certificate: a Settings administrator gives one; it is checked, kept with its key sealed, shown at once, and out of everyone else's reach", []
		{
			const FLoginWorld World(true, {"sale"});
			const FAuthorities Made;
			Core::TrustAlsoForTests(Made.Root.Certificate);
			const Core::FCertificate Old = Core::MakeCertificate({"127.0.0.1"});
			Server::FServer Http;
			std::string ErrorText;
			CHECK(Http.Encrypt(Old.Certificate, Old.Key, ErrorText));
			Http.RenewCertificateFrom([&]
			{
				Core::FCertificate Out = Old;
				AsSystem([&](FEnv& Env)
				{ Out = Server::StoredCertificate(Env).value_or(Old); });
				return std::pair(Out.Certificate, Out.Key);
			});
			CHECK(Http.Start("127.0.0.1", 0, ErrorText));
			const auto Here = [](Server::FHeaders Who)
			{
				Who.emplace_back(Server::HostName, "127.0.0.1");
				return Who;
			};
			const Server::FHeaders Admin = Here(LogIn("admin", AdminPw));
			const Server::FHeaders Sal = Here(LogIn("sal", SalPw));
			const Server::FHeaders Nia = Here(LogIn("nia", NiaPw));
			const auto Given = [](const std::string& Certificate, const std::string& Key, const std::string& Password = "")
			{
				FJsonDoc Out{{"certificate", Core::Crypto::ToBase64(Certificate, Core::Crypto::EBase64::Standard)}};
				if (!Key.empty())
				{
					Out["key"] = Core::Crypto::ToBase64(Key, Core::Crypto::EBase64::Standard);
				}
				if (!Password.empty())
				{
					Out["password"] = Password;
				}
				return Out;
			};
			// Nobody but a Settings administrator knows the path is there.
			for (const Server::FHeaders& Who : {Sal, Nia})
			{
				CHECK_EQ(AskAs(Who, "GET", "/api/certificate").Status, 404);
				CHECK_EQ(AskAs(Who, "POST", "/api/certificate", Given(Made.Chain(), Made.Server.Key)).Status, 404);
				CHECK_EQ(AskAs(Who, "POST", "/api/certificate/forget").Status, 404);
			}
			CHECK_EQ(AskAs(Admin, "GET", "/api/certificate").Body, FJsonDoc({{"stored", false}}));
			// What is wrong is said, a line each, and nothing is kept.
			const FMade Elsewhere = Make({.Name = "elsewhere", .Names = "DNS:erp.example.com", .Signer = &Made.Between, .From = -20, .To = -1});
			const FRemote Wrong = AskAs(Admin, "POST", "/api/certificate", Given(Elsewhere.Certificate + Made.Between.Certificate, Elsewhere.Key));
			CHECK_EQ(Wrong.Status, 422);
			CHECK(Has(Wrong.Error(), "\nit is not made for 127.0.0.1, the address this screen was opened under, but for erp.example.com"));
			CHECK_EQ(AskAs(Admin, "POST", "/api/certificate", Given(Made.Chain(), Made.Server.Key, "sesame")).Status, 200); // a password nothing needs
			CHECK_EQ(AskAs(Admin, "POST", "/api/certificate/forget").Status, 200);
			CHECK_EQ(AskAs(Admin, "POST", "/api/certificate", Given(PfxOf(Made.Server, {Made.Between.Certificate}, "sesame"), "")).Error(), std::string("the file is protected by a password: type it in"));
			CHECK_EQ(AskAs(Admin, "POST", "/api/certificate", {{"certificate", "not base64!"}}).Status, 400);
			CHECK_EQ(AskAs(Admin, "POST", "/api/certificate", {{"certificate", 5}}).Status, 400);
			CHECK_EQ(AskAs(Admin, "POST", "/api/certificate", {{"certificate", std::string((Core::MostCertificateBytes / 3 * 4) + 5, 'A')}}).Status, 400);
			CHECK_EQ(AskAs(Admin, "POST", "/api/certificate", {{"certificate", "QQ=="}, {"keep", true}}).Status, 400);
			CHECK_EQ(AskAs(Admin, "POST", "/api/certificate", {{"certificate", "QQ=="}, {"password", 1}}).Status, 400);
			CHECK_EQ(AskAs(LogIn("admin", AdminPw), "POST", "/api/certificate", Given(Made.Chain(), Made.Server.Key)).Status, 400); // which name, unsaid
			CHECK_EQ(AskAs(Admin, "GET", "/api/certificate/forget").Status, 405);
			CHECK_EQ(AskAs(Admin, "GET", "/api/certificate/other").Status, 404);
			CHECK_EQ(AskAs(Admin, "GET", "/api/certificate").Body, FJsonDoc({{"stored", false}}));
			// Given over the network, the server shows it from the next connection on (a browser trusts the authority that signed it).
			std::string const Token = TokenOf(Admin);
			const Server::FHeaders Cookie{{"Cookie", "__Secure-session_id=" + Token}};
			const Server::FReply Kept = Server::Request("127.0.0.1", Http.Port(), "POST", "/api/certificate", Given(PfxOf(Made.Server, {Made.Between.Certificate}, "sesame"), "", "sesame").dump(), Cookie, "application/json", Old.Certificate);
			CHECK_EQ(Kept.Status, 200);
			CHECK_EQ(Server::Request("127.0.0.1", Http.Port(), "GET", "/api/certificate", "", Cookie, "application/json", Made.Root.Certificate).Status, 200);
			CHECK_EQ(Server::Request("127.0.0.1", Http.Port(), "GET", "/api/certificate", "", Cookie, "application/json", Old.Certificate).Status, 0);
			const FJsonDoc Shown = AskAs(Admin, "GET", "/api/certificate").Body;
			CHECK_EQ(Shown.value("fingerprint", std::string()), Core::CertificateFingerprint(Made.Server.Certificate));
			CHECK_EQ(Shown["names"], FJsonDoc({"erp.example.com", "127.0.0.1"}));
			CHECK_EQ(Shown.value("issuer", std::string()), std::string("Test Between"));
			CHECK(Shown.value("days_left", 0) >= 29 && Shown.value("ends_at", std::string()).size() >= 10);
			// The key is kept sealed, for this purpose alone, and never sent; nobody writes the record from outside.
			std::string Sealed;
			st_id Row = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Found = Base::Search(Env["ir.certificate"], FDomain{});
				Sealed = std::string(Found.Sudo().Get("sealed_key").AsStr());
				Row = Found.Id();
			});
			CHECK(!Strata::HasPart(Sealed, "PRIVATE KEY") && Core::OpenSecret("certificate key", Sealed) == Core::OpenCertificateFiles(Made.Chain(), Made.Server.Key, "").Key);
			CHECK_ERROR("another key file", Core::OpenSecret("mailbox password", Sealed));
			const FRemote Listed = On(Admin, "ir.certificate", "search_read", {{"fields", FJsonDoc::array()}});
			CHECK_EQ(Listed.Status, 200);
			CHECK(Listed.Body.dump().find(Sealed.substr(0, 24)) == std::string::npos && !Strata::HasPart(Listed.Body.dump(), "sealed_key"));
			CHECK_EQ(On(Sal, "ir.certificate", "search_read").Status, 404); // a model one may not read is not there for them
			CHECK_EQ(On(Admin, "ir.certificate", "create", {{"values", {{"name", "x"}}}}).Status, 403);
			CHECK_EQ(On(Admin, "ir.certificate", "unlink", {{"ids", {Row}}}).Status, 403);
			// Nor do they make what the server shows the certificate authority, or move a file to a record they may open.
			CHECK_EQ(On(Admin, "ir.acme.challenge", "create", {{"values", {{"token", "t"}, {"answer", "t.x"}, {"until", "2100-01-01 00:00:00"}}}}).Status, 403);
			CHECK_EQ(On(Admin, "ir.acme.account", "create", {{"values", {{"directory", "https://ca.example/dir"}}}}).Status, 403);
			CHECK_EQ(On(Admin, "ir.attachment", "create", {{"values", {{"name", "x"}, {"res_model", "res.partner"}}}}).Status, 403);
			CHECK_EQ(On(Admin, "ir.attachment.going", "create", {{"values", FJsonDoc::object()}}).Status, 403);
			// Forgotten: back to the one the server was started with.
			CHECK_EQ(Server::Request("127.0.0.1", Http.Port(), "POST", "/api/certificate/forget", "{}", Cookie, "application/json", Made.Root.Certificate).Status, 200);
			CHECK_EQ(Server::Request("127.0.0.1", Http.Port(), "GET", "/api/session", "", {}, "application/json", Old.Certificate).Status, 401);
			CHECK_EQ(AskAs(Admin, "GET", "/api/certificate").Body, FJsonDoc({{"stored", false}}));
			Http.Stop();
			Core::TrustAlsoForTests("");
		});
	}

	// More than one kept: given at the same moment, or left by a server before 733.
	void TwiceTests()
	{
		Run("certificate: of two given at the same moment one is kept, and of several left behind the last given counts and all are forgotten (733)", []
		{
			const FLoginWorld World(true, {"sale"});
			const Core::FCertificate Old = Core::MakeCertificate({"old.example.com"});
			const Core::FCertificate New = Core::MakeCertificate({"new.example.com"});
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const auto Shown = [&]
			{ return AskAs(Admin, "GET", "/api/certificate"); };
			AsSystem([&](FEnv& Env)
			{
				for (const Core::FCertificate* One : {&Old, &New})
				{
					const std::string Sealed = Core::SealSecret("certificate key", One->Key);
					const std::string Fingerprint = Core::CertificateFingerprint(One->Certificate);
					Base::Create(Env["ir.certificate"], Env.Vals({{"name", "left"}, {"names", "left"}, {"certificate", One->Certificate}, {"sealed_key", Sealed}, {"fingerprint", Fingerprint}, {"ends_at", FDatetimeValue::Now()}}));
				}
				Env.Commit();
				CHECK(MustBeThere(Server::StoredCertificate(Env)).Certificate == New.Certificate);
			});
			CHECK_EQ(Shown().Text("fingerprint"), Core::CertificateFingerprint(New.Certificate));
			CHECK_EQ(AskAs(Admin, "POST", "/api/certificate/forget").Status, 200);
			CHECK_EQ(Shown().Body, FJsonDoc({{"stored", false}}));
			if (OnPostgres())
			{
				CHECK_EQ(InTheSameMoment([&](const FEnv& Env)
				{ Server::KeepCertificate(Env, Old); }, [&](const FEnv& Env)
				{ Server::KeepCertificate(Env, New); }),
				         "");
				AsSystem([&](FEnv& Env)
				{ CHECK_EQ(Base::SearchCount(Env["ir.certificate"], FDomain()), 1); });
				CHECK_EQ(Shown().Text("fingerprint"), Core::CertificateFingerprint(New.Certificate)); // the one that waited came last
			}
		});
	}

	// A server whose key file is not the one of the server that kept the certificate.
	void OtherKeyTests()
	{
		Run("certificate: one an administrator gave is not replaced by one asked for, also by a server that cannot open its key (606)", []
		{
			const FLoginWorld World(true, {"sale"});
			const FMade Authority = Make({.Name = "Test Authority", .Names = ""});
			const FMade Given = Make({.Name = "erp.example.com", .Names = "DNS:erp.example.com", .Signer = &Authority});
			Server::Acme::FAcmePlace Place;
			Place.Directory = "https://127.0.0.1:1/directory"; // nobody answers there
			Place.Names = {"erp.example.com"};
			{
				const FKeyFolder First("certificate");
				AsSystem([&](FEnv& Env)
				{
					Server::KeepCertificate(Env, {.Certificate = Given.Certificate, .Key = Given.Key});
					Env.Commit();
				});
			}
			AsSystem([&](FEnv& Env)
			{ CHECK_ERROR("another key file", Server::StoredCertificate(Env)); });
			CHECK(!Server::RenewByAcme(Place));
			Place.Names = {"other.example.com"}; // it does not do for this one
			CHECK_ERROR("cannot be reached", Server::RenewByAcme(Place));
		});
	}

	void ServerCertificateTestsEach()
	{
		OtherKeyTests();
		TwiceTests();
		ReadingTests();
		ProblemTests();
		ScreenTests();
	}
} // namespace

extern const FArea ServerCertificateTests;
constinit const FArea ServerCertificateTests("certificate", {}, ServerCertificateTestsEach);
