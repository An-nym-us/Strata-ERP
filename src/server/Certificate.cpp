// Certificates for encrypted connections. See Certificate.h.
#ifdef _WIN32
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	include <WinSock2.h>

#	include "basics/WindowsNames.h"
#	include <WS2tcpip.h>
#else
#	include <ifaddrs.h>
#	include <netdb.h>
#	include <sys/socket.h>
#	include <unistd.h>
#endif

#include "Strata/Sdk.h"
#include "basics/KeptToTheEnd.h"
#include "basics/OpenSslLists.h"
#include "basics/Values.h"
#include "server/Certificate.h"
#include "server/OpenSslParts.h"

#include "basics/Secrets.h"
#include "basics/Text.h"
#include "basics/WithoutThrowing.h"
#include "wire/ServerConnection.h"

#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/pkcs12.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <ios>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <openssl/asn1.h>
#include <openssl/bn.h>
#include <openssl/crypto.h>
#include <openssl/obj_mac.h>
#include <openssl/tls1.h>
#include <openssl/x509.h>
#include <openssl/x509_vfy.h>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{
	using namespace OpenSsl;

	std::string ReadWholeFile(const std::filesystem::path& File)
	{
		std::ifstream In(File, std::ios::binary);
		std::string Whole(std::istreambuf_iterator<char>(In), {});
		return Whole;
	}

	namespace
	{
		using FCertificateList = TListOf<X509>::Type;
		using FChain = std::unique_ptr<FCertificateList, TFree<FreeList<X509, X509_free>>>;

		FX509 ParseCertificate(const std::string& Text)
		{
			const FMemory Memory = MemoryOver(Text);
			FX509 Out(PEM_read_bio_X509(Memory.get(), nullptr, nullptr, nullptr));
			Require(Out != nullptr, "the certificate cannot be read");
			return Out;
		}

		bool IsAddress(const std::string& Name) noexcept
		{
			ASN1_OCTET_STRING* const Bytes = a2i_IPADDRESS(Name.c_str());
			// untested: what is left out gives memory back, which no test sees
			ASN1_OCTET_STRING_free(Bytes);
			return Bytes != nullptr;
		}

		void AddExtension(X509* Certificate, int Kind, const std::string& Value)
		{
			X509V3_CTX Context;
			// untested: none of the extensions made here looks at it, but OpenSSL wants one
			X509V3_set_ctx(&Context, Certificate, Certificate, nullptr, nullptr, 0);
			const std::unique_ptr<X509_EXTENSION, TFree<X509_EXTENSION_free>> Extension(X509V3_EXT_conf_nid(nullptr, &Context, Kind, Value.c_str()));
			Require(Extension && X509_add_ext(Certificate, Extension.get(), -1) == 1, "the certificate cannot be made");
		}

		// Whether the key is the one the certificate was made for.
		bool BelongTogether(const FCertificate& Pair)
		{
			const bool bSame = X509_check_private_key(ParseCertificate(Pair.Certificate).get(), ParseKey(Pair.Key).get()) == 1;
			ERR_clear_error();
			return bSame;
		}

		// Whether a certificate that was kept still does: for every name, and not about to end. Throws when there is none.
		bool IsStillGood(const FCertificate& Kept, const std::vector<std::string>& Names)
		{
			if (!BelongTogether(Kept))
			{
				return false;
			}
			return CertificateDaysLeft(Kept.Certificate) >= RenewDays &&
			       std::ranges::all_of(Names, [&](const std::string& Name)
			{ return IsCertificateFor(Kept.Certificate, Name); });
		}
	} // namespace

	FCertificate MakeCertificate(const std::vector<std::string>& Names, int Days)
	{
		const FPrivateKey Key = NewKey();
		const FX509 Certificate(X509_new());
		// untested: only a computer out of memory comes here
		Require(Certificate != nullptr, "the certificate cannot be made");
		X509* const Made = Certificate.get();
		// A number nobody can guess, as browsers ask: 127 random bits, so that it is never negative.
		const std::unique_ptr<BIGNUM, TFree<BN_free>> Serial(BN_new());
		// untested: only a computer out of memory comes here
		Require(Serial && BN_rand(Serial.get(), 127, BN_RAND_TOP_ONE, BN_RAND_BOTTOM_ANY) == 1 && (BN_to_ASN1_INTEGER(Serial.get(), X509_get_serialNumber(Made)) != nullptr), "the certificate cannot be made");
		X509_set_version(Made, X509_VERSION_3);
		X509_gmtime_adj(X509_getm_notBefore(Made), -60 * 60); // the other computer's clock may be a little behind
		X509_time_adj_ex(X509_getm_notAfter(Made), Days, 0, nullptr);
		X509_set_pubkey(Made, Key.get());
		X509_NAME* const Subject = X509_get_subject_name(Made);
		// untested (left out): the name is for people who look at it
		Require(X509_NAME_add_entry_by_txt(Subject, "CN", MBSTRING_UTF8, Detail::BytesOf("Strata").data(), -1, -1, 0) == 1, "the certificate cannot be made");
		X509_set_issuer_name(Made, Subject);
		std::string For;
		for (const std::string& Name : Names)
		{
			if (Name.find_first_of(",:\n") != std::string::npos && !IsAddress(Name))
			{ // these would be read as the beginning of another entry
				throw FError("'" + Name + "' is not a name or an address of a computer");
			}
			For += (For.empty() ? "" : ",") + std::string(IsAddress(Name) ? "IP:" : "DNS:") + Name;
		}
		AddExtension(Made, NID_subject_alt_name, For);
		AddExtension(Made, NID_basic_constraints, "critical,CA:FALSE"); // trusting it trusts this server, and no other
		AddExtension(Made, NID_key_usage, "critical,digitalSignature");
		AddExtension(Made, NID_ext_key_usage, "serverAuth");
		Require(X509_sign(Made, Key.get(), EVP_sha256()) > 0, "the certificate cannot be signed");

		const FMemory CertificateText(BIO_new(BIO_s_mem()));
		const FMemory KeyText(BIO_new(BIO_s_mem()));
		Require(PEM_write_bio_X509(CertificateText.get(), Made) == 1 && PEM_write_bio_PrivateKey(KeyText.get(), Key.get(), nullptr, nullptr, 0, nullptr, nullptr) == 1, "the certificate cannot be written");
		return {.Certificate = TextOf(CertificateText.get()), .Key = TextOf(KeyText.get())};
	}

	namespace
	{
		bool IsMadeFor(X509* Certificate, const std::string& Name) noexcept
		{
			return X509_check_host(Certificate, Name.data(), Name.size(), 0, nullptr) == 1 || X509_check_ip_asc(Certificate, Name.c_str(), 0) == 1;
		}
	} // namespace

	bool IsCertificateFor(const std::string& Certificate, const std::string& Name)
	{
		return IsMadeFor(ParseCertificate(Certificate).get(), Name);
	}

	std::vector<std::string> NamesOfCertificate(const std::string& Certificate)
	{
		const std::unique_ptr<GENERAL_NAMES, TFree<GENERAL_NAMES_free>> Names(static_cast<GENERAL_NAMES*>(X509_get_ext_d2i(ParseCertificate(Certificate).get(), NID_subject_alt_name, nullptr, nullptr)));
		std::vector<std::string> Out;
		for (int Index = 0; Index < CountInList<GENERAL_NAME>(Names.get()); ++Index)
		{
			const FMemory Memory(BIO_new(BIO_s_mem()));
			GENERAL_NAME_print(Memory.get(), InList<GENERAL_NAME>(Names.get(), Index)); // "DNS:localhost", "IP Address:127.0.0.1"
			const std::string Text = TextOf(Memory.get());
			for (const std::string_view Kind : {"DNS:", "IP Address:"})
			{
				if (Text.starts_with(Kind))
				{
					Out.push_back(Text.substr(Kind.size()));
				}
			}
		}
		return Out;
	}

	std::string NamesOfCertificateText(const std::string& Certificate)
	{
		std::string Out;
		for (const std::string& One : NamesOfCertificate(Certificate))
		{
			Out += (Out.empty() ? "" : ", ") + One;
		}
		return Out.empty() ? "no name" : Out;
	}

	int CertificateDaysLeft(const std::string& Certificate)
	{
		int Days = 0;
		int Seconds = 0;
		Require(ASN1_TIME_diff(&Days, &Seconds, nullptr, X509_get0_notAfter(ParseCertificate(Certificate).get())) == 1, "the certificate cannot be read");
		return Seconds < 0 ? Days - 1 : Days;
	}

	int CertificateLifetimeDays(const std::string& Certificate)
	{
		const FX509 Parsed = ParseCertificate(Certificate);
		int Days = 0;
		int Seconds = 0;
		Require(ASN1_TIME_diff(&Days, &Seconds, X509_get0_notBefore(Parsed.get()), X509_get0_notAfter(Parsed.get())) == 1, "the certificate cannot be read");
		return Days;
	}

	bool IsOwnCertificate(const std::string& Certificate)
	{
		return X509_self_signed(ParseCertificate(Certificate).get(), 1) == 1;
	}

	std::string CertificateFingerprint(const std::string& Certificate)
	{
		std::array<unsigned char, EVP_MAX_MD_SIZE> Digest{};
		unsigned int Size = 0;
		Require(X509_digest(ParseCertificate(Certificate).get(), EVP_sha256(), Digest.data(), &Size) == 1, "the certificate cannot be read");
		const std::unique_ptr<char, decltype([](char* Text) noexcept
		{ OPENSSL_free(Text); })> // untested: what is left out gives memory back, which no test sees
			Text(OPENSSL_buf2hexstr(Digest.data(), NumberAs<int32_t>(Size)));
		return Text ? Text.get() : "";
	}

	FCertificate ReadCertificate(const std::string& CertificateFile, const std::string& KeyFile)
	{
		const FCertificate Out{.Certificate = ReadWholeFile(PathFrom(CertificateFile)), .Key = ReadWholeFile(PathFrom(KeyFile))};
		for (const auto& [Text, File] : {std::pair(&Out.Certificate, &CertificateFile), std::pair(&Out.Key, &KeyFile)})
		{
			if (Text->empty())
			{
				throw FError("there is nothing to read in " + *File);
			}
		}
		if (!BelongTogether(Out))
		{
			throw FError("the key in " + KeyFile + " is not the one the certificate in " + CertificateFile + " was made for");
		}
		return Out;
	}

	namespace
	{
		using FPfx = std::unique_ptr<PKCS12, TFree<PKCS12_free>>;
		using FStore = std::unique_ptr<X509_STORE, TFree<X509_STORE_free>>;
		using FStoreContext = std::unique_ptr<X509_STORE_CTX, TFree<X509_STORE_CTX_free>>;

		std::mutex GTrustedForTests;
		std::string& TrustedForTests() noexcept
		{
			static Core::TKeptToTheEnd<std::string> const Trusted;
			return *Trusted; // certificates, which are no secret
		}

		// The password a key was given with, as OpenSSL hands it on to GivePassword.
		struct FGivenPassword
		{
			std::string_view Text;
		};

		// Hands OpenSSL the password a key was given with.
		int GivePassword(char* Buffer, int Size, int /*unused*/, void* Given) noexcept
		{
			const std::string_view Password = static_cast<const FGivenPassword*>(Given)->Text;
			if (Password.empty() || std::cmp_greater(Password.size(), Size))
			{
				return -1;
			}
			return NumberCutTo<int>(Password.copy(Buffer, Password.size()));
		}

		std::string PemOf(const X509* Certificate)
		{
			const FMemory Memory(BIO_new(BIO_s_mem()));
			Require(Memory && PEM_write_bio_X509(Memory.get(), Certificate) == 1, "the certificate cannot be written");
			return TextOf(Memory.get());
		}
		using OpenSsl::PemOf;

		// The key in a PEM text, opened with the password where it has one.
		FPrivateKey OpenKey(const std::string& Text, const std::string& Password)
		{
			const FMemory Memory = MemoryOver(Text);
			FGivenPassword Given{Password};
			FPrivateKey Out(PEM_read_bio_PrivateKey(Memory.get(), nullptr, GivePassword, &Given));
			ERR_clear_error();
			if (!Out && Strata::HasPart(Text, "ENCRYPTED"))
			{
				throw FError(Password.empty() ? "the key is protected by a password: type it in" : "the password does not open the key");
			}
			if (!Out)
			{
				throw FError("the key cannot be read: it has to be a PEM text (BEGIN PRIVATE KEY)");
			}
			return Out;
		}

		// The certificate, then the one it was signed by, and so on, as a browser wants them; the others are left out.
		std::string ChainText(X509* Own, std::vector<FX509> Others)
		{
			if (Others.size() + 1 > MostChainedCertificates)
			{
				throw FError("the file holds more than " + std::to_string(MostChainedCertificates) + " certificates");
			}
			std::string Out = PemOf(Own);
			std::vector<FX509> Placed;
			for (X509* Last = Own; X509_self_signed(Last, 0) != 1;)
			{
				const auto Signer = std::ranges::find_if(Others, [Last](const FX509& One) noexcept
				{ return X509_check_issued(One.get(), Last) == X509_V_OK; });
				if (Signer == Others.end())
				{
					break;
				}
				Placed.push_back(std::move(*Signer));
				Others.erase(Signer);
				Last = Placed.back().get();
				Out += PemOf(Last);
			}
			ERR_clear_error();
			return Out;
		}

		// The certificates in a PEM text, one more than may be chained at the most.
		std::vector<FX509> ReadChain(const std::string& Text)
		{
			const FMemory Memory = MemoryOver(Text);
			std::vector<FX509> Out;
			while (Out.size() <= MostChainedCertificates)
			{
				FX509 One(PEM_read_bio_X509(Memory.get(), nullptr, nullptr, nullptr));
				if (!One)
				{
					break;
				}
				Out.push_back(std::move(One));
			}
			ERR_clear_error();
			return Out;
		}

		FCertificate FromPem(const std::string& First, const std::string& Second, const std::string& Password)
		{
			std::vector<FX509> All = ReadChain(First);
			if (All.empty())
			{
				throw FError("there is no certificate in the file: it has to be a PEM text (BEGIN CERTIFICATE) or a .pfx file");
			}
			const std::string& KeyFrom = Second.empty() ? First : Second;
			if (!Strata::HasPart(KeyFrom, "PRIVATE KEY"))
			{
				throw FError(Second.empty() ? "the key is missing: give its file too" : "there is no key in the key file");
			}
			FX509 const Own = std::move(All.front());
			All.erase(All.begin());
			return {.Certificate = ChainText(Own.get(), std::move(All)), .Key = PemOf(OpenKey(KeyFrom, Password).get())};
		}

		FCertificate FromPfx(const std::string& Bytes, const std::string& Password)
		{
			const unsigned char* At = Detail::BytesOf(Bytes).data();
			const FPfx File(d2i_PKCS12(nullptr, &At, NumberAs<int32_t>(Bytes.size())));
			EVP_PKEY* Key = nullptr;
			X509* Own = nullptr;
			FCertificateList* Others = nullptr;
			const bool bOpened = File && PKCS12_parse(File.get(), Password.c_str(), &Key, &Own, &Others) == 1;
			const FPrivateKey HeldKey(Key);
			const FX509 HeldOwn(Own);
			const FChain HeldOthers(Others);
			const bool bRightPassword = bOpened || (File && PKCS12_verify_mac(File.get(), Password.c_str(), -1) == 1);
			ERR_clear_error();
			if (!File)
			{
				throw FError("this is neither a certificate (PEM) nor a .pfx or .p12 file");
			}
			if (!bRightPassword)
			{
				throw FError(Password.empty() ? "the file is protected by a password: type it in" : "the password does not open the file");
			}
			if (!bOpened) // Note: an old .pfx (RC2) wants OpenSSL's legacy provider, which is left off
			{
				throw FError("the file is protected in an old way this server does not read: export it again with AES (AES256-SHA256)");
			}
			if ((Own == nullptr) || (Key == nullptr))
			{
				throw FError("the file holds no certificate with its key");
			}
			std::vector<FX509> Signers;
			for (int Index = 0; (Others != nullptr) && Index < CountInList<X509>(Others); ++Index)
			{
				X509* const One = InList<X509>(Others, Index);
				Require(X509_up_ref(One) == 1, "the certificate cannot be read");
				Signers.emplace_back(One);
			}
			return {.Certificate = ChainText(Own, std::move(Signers)), .Key = PemOf(Key)};
		}

		// "2026-12-31": a day of a certificate's, as people read it.
		std::string DayOf(const ASN1_TIME* Time)
		{
			std::tm Parts{};
			Require(ASN1_TIME_to_tm(Time, &Parts) == 1, "the certificate cannot be read");
			return std::format("{:04}-{:02}-{:02}", Parts.tm_year + 1900, Parts.tm_mon + 1, Parts.tm_mday);
		}

		std::string NameIn(const X509_NAME* Name, int Kind)
		{
			std::array<char, 256> Text{};
			return X509_NAME_get_text_by_NID(Name, Kind, Text.data(), NumberAs<int>(Text.size())) > 0 ? Text.data() : "";
		}

		// What this computer trusts, as its browsers do: the system's own authorities, and what a test adds.
		// review: of a root Windows trusts only up to a date the date is not read. A certificate from before it is good and has to
		// be taken; one signed after it is taken too, although browsers on Windows refuse it.
		FStore TrustedStore()
		{
			FStore Out(X509_STORE_new());
			Require(Out != nullptr, "the certificate cannot be checked");
			Network::AddRootsOfThisComputer(Out.get(), Network::ELimitedRoots::TakeToo);
			const std::scoped_lock<std::mutex> Lock(GTrustedForTests);
			const FMemory Memory = MemoryOver(TrustedForTests());
			while (const FX509 One{PEM_read_bio_X509(Memory.get(), nullptr, nullptr, nullptr)})
			{
				X509_STORE_add_cert(Out.get(), One.get());
			}
			ERR_clear_error();
			return Out;
		}

		// Its days, and those of each certificate it was signed by: one that has ended, or has not begun, is refused by browsers.
		void AddDateProblems(const std::vector<FX509>& Chain, std::vector<std::string>& Out)
		{
			for (size_t Index = 0; Index < Chain.size(); ++Index)
			{
				const X509* const One = Chain.at(Index).get();
				const std::string Whose = Index == 0 ? "it" : "a certificate it was signed by (" + NameIn(X509_get_subject_name(One), NID_commonName) + ")";
				if (X509_cmp_current_time(X509_get0_notBefore(One)) > 0)
				{
					Out.push_back(Whose + " is good only from " + DayOf(X509_get0_notBefore(One)));
				}
				if (X509_cmp_current_time(X509_get0_notAfter(One)) < 0)
				{
					Out.push_back(Whose + " ended on " + DayOf(X509_get0_notAfter(One)));
				}
			}
		}

		// Whether a browser on this computer can follow it to an authority it trusts, and is to use it for a web server.
		void AddChainProblem(std::vector<FX509>& Chain, std::vector<std::string>& Out)
		{
			const FStore Trusted = TrustedStore();
			const FChain Others(sk_X509_new_null());
			for (size_t Index = 1; Others && Index < Chain.size(); ++Index)
			{
				X509* const One = Chain.at(Index).get();
				Require(AddToList<X509>(Others.get(), One) && X509_up_ref(One) == 1, "the certificate cannot be checked");
			}
			const FStoreContext Context(X509_STORE_CTX_new());
			Require(Others && Context && X509_STORE_CTX_init(Context.get(), Trusted.get(), Chain.front().get(), Others.get()) == 1, "the certificate cannot be checked");
			X509_STORE_CTX_set_purpose(Context.get(), X509_PURPOSE_SSL_SERVER);
			X509_STORE_CTX_set_flags(Context.get(), X509_V_FLAG_NO_CHECK_TIME); // the days are told one by one, above
			const bool bFollowed = X509_verify_cert(Context.get()) == 1;
			const int Error = X509_STORE_CTX_get_error(Context.get());
			ERR_clear_error();
			if (bFollowed)
			{
				return;
			}
			const X509* const Top = Chain.back().get();
			switch (Error)
			{
				case X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT_LOCALLY:
				case X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT:
					Out.push_back("one in between is missing: put the certificates it was signed by (the chain or bundle file of " + NameIn(X509_get_issuer_name(Top), NID_commonName) + ") after it");
					break;
				case X509_V_ERR_DEPTH_ZERO_SELF_SIGNED_CERT:
					Out.emplace_back("it is signed by itself, so every browser warns about it: without a file, Strata's own does the same");
					break;
				case X509_V_ERR_SELF_SIGNED_CERT_IN_CHAIN:
					Out.push_back("it is given out by an authority this computer does not trust (" + NameIn(X509_get_subject_name(Top), NID_commonName) + ")");
					break;
				case X509_V_ERR_INVALID_PURPOSE:
					Out.emplace_back("it is not made for web servers (TLS Web Server Authentication)");
					break;
				default:
					Out.push_back(std::string("it cannot be followed to an authority: ") + X509_verify_cert_error_string(Error));
			}
		}

	} // namespace

	FCertificate OpenCertificateFiles(const std::string& First, const std::string& Second, const std::string& Password)
	{
		if (First.size() > MostCertificateBytes || Second.size() > MostCertificateBytes)
		{
			throw FError("a certificate file is not that large: " + std::to_string(MostCertificateBytes / 1024) + " KB at the most");
		}
		if (First.empty())
		{
			throw FError("no certificate was given");
		}
		if (Strata::HasPart(First, "-----BEGIN"))
		{
			return FromPem(First, Second, Password);
		}
		if (!Second.empty())
		{
			throw FError("a .pfx or .p12 file holds the key itself: give no key file with it");
		}
		return FromPfx(First, Password);
	}

	namespace
	{
		// The key in the text, or none when it holds none that opens without a password.
		FPrivateKey KeyIfItIsOne(const std::string& Text)
		{
			try
			{
				return OpenKey(Text, "");
			}
			catch (const FError&)
			{
				return {};
			}
		}
	} // namespace

	std::vector<std::string> CertificateProblems(const FCertificate& Pair, const std::string& Name)
	{
		std::vector<std::string> Out;
		std::vector<FX509> Chain = ReadChain(Pair.Certificate);
		if (Chain.empty())
		{
			Out.emplace_back("this is not a certificate");
			return Out;
		}
		const FPrivateKey Key = KeyIfItIsOne(Pair.Key);
		if (!Key || X509_check_private_key(Chain.front().get(), Key.get()) != 1)
		{
			Out.emplace_back("the key is not the one this certificate was made for");
		}
		else if (EVP_PKEY_get_base_id(Key.get()) == EVP_PKEY_RSA && EVP_PKEY_get_bits(Key.get()) < 2048)
		{
			Out.push_back("its key is too short (" + std::to_string(EVP_PKEY_get_bits(Key.get())) + " bits): browsers want 2048 at least");
		}
		AddDateProblems(Chain, Out);
		if (!IsMadeFor(Chain.front().get(), Name))
		{
			Out.push_back("it is not made for " + Name + ", the address this screen was opened under, but for " + NamesOfCertificateText(Pair.Certificate));
		}
		AddChainProblem(Chain, Out);
		ERR_clear_error();
		return Out;
	}

	std::string CertificateIssuer(const std::string& Certificate)
	{
		const auto Parsed = ParseCertificate(Certificate); // the name lives inside it: it is kept until the name was read
		const X509_NAME* const Issuer = X509_get_issuer_name(Parsed.get());
		const std::string Organisation = NameIn(Issuer, NID_organizationName);
		return Organisation.empty() ? NameIn(Issuer, NID_commonName) : Organisation;
	}

	int64_t CertificateEndsAt(const std::string& Certificate)
	{
		int Days = 0;
		int Seconds = 0;
		Require(ASN1_TIME_diff(&Days, &Seconds, nullptr, X509_get0_notAfter(ParseCertificate(Certificate).get())) == 1, "the certificate cannot be read");
		const int64_t Now = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
		return Now + (((NumberAs<int64_t>(Days) * 86400) + Seconds) * 1000000);
	}

	void TrustAlsoForTests(const std::string& Authorities)
	{
		const std::scoped_lock<std::mutex> Lock(GTrustedForTests);
		TrustedForTests() = Authorities;
	}

	FCertificate OwnCertificate(const std::string& Folder, const std::vector<std::string>& Names)
	{
		if (Folder.empty())
		{
			throw FError("there is no folder to keep Strata's own certificate in: this user has no data folder (LOCALAPPDATA on Windows, HOME on Linux). Set it, or name a certificate with --certificate and --key");
		}
		const std::filesystem::path In = PathFrom(Folder);
		const std::filesystem::path CertificateFile = In / "strata.crt";
		const std::filesystem::path KeyFile = In / "strata.key";
		FCertificate Kept{.Certificate = ReadWholeFile(CertificateFile), .Key = ReadWholeFile(KeyFile)};
		std::vector<std::string> All = Names;
		try
		{
			if (IsStillGood(Kept, Names))
			{
				return Kept;
			}
			const std::vector<std::string> Known = NamesOfCertificate(MakeCertificate(Names).Certificate); // as a certificate writes them
			for (const std::string& Name : NamesOfCertificate(Kept.Certificate))
			{
				if (All.size() < MostCertificateNames && std::ranges::find(Known, Name) == Known.end())
				{
					All.push_back(Name);
				}
			}
		}
		catch (const FError&)
		{ // what is kept there is no certificate: a new one takes its place
			if (!Kept.Certificate.empty())
			{
				TellInLog("reading Strata's own certificate, which is made anew,");
			}
		}
		Kept = MakeCertificate(All);
		MakePrivateFolder(In);
		WritePrivateFile(KeyFile, Kept.Key);
		WritePrivateFile(CertificateFile, Kept.Certificate);
		return Kept;
	}

	std::string OwnCertificateFolder()
	{
#ifdef _WIN32
		const std::string Home = EnvironmentValue("LOCALAPPDATA");
		return Home.empty() ? std::string() : Home + "\\Strata";
#else
		const std::string Home = EnvironmentValue("HOME");
		return Home.empty() ? std::string() : Home + "/.local/share/strata";
#endif
	}

	namespace
	{
		std::string AddressText(const sockaddr* Address, size_t Size)
		{
			std::array<char, NI_MAXHOST> Text{};
			return getnameinfo(Address, NumberAs<socklen_t>(Size), Text.data(), NI_MAXHOST, nullptr, 0, NI_NUMERICHOST) == 0 ? Text.data() : "";
		}

		// The computer's name, and then the addresses of its network cards.
		std::vector<std::string> NameAndAddresses()
		{
			constexpr int LongestName = 255;
			std::array<char, LongestName + 1> Called{}; // one more than is asked for: the last stays a zero
			std::vector<std::string> Out;
#ifdef _WIN32
			WSADATA Unused;
			// untested (never so): only a Windows without a network at all refuses
			if (WSAStartup(MAKEWORD(2, 2), &Unused) != 0)
			{
				return Out;
			}
			gethostname(Called.data(), LongestName);
			Out.emplace_back(Called.data());
			addrinfo* All = nullptr;
			// untested (always so; never so): a computer that cannot find its own name has no network, and so no address
			if (getaddrinfo(Called.data(), nullptr, nullptr, &All) == 0)
			{
				for (const addrinfo* One = All; One != nullptr; One = One->ai_next)
				{
					// untested: which addresses there are is the computer's, and may be none
					Out.push_back(One->ai_family == AF_INET ? AddressText(One->ai_addr, One->ai_addrlen) : "");
				}
				// untested: what is left out gives memory back, which no test sees
				freeaddrinfo(All);
			}
			// untested: what is left out gives memory back, which no test sees
			WSACleanup();
#else
			gethostname(Called.data(), LongestName);
			Out.emplace_back(Called.data());
			ifaddrs* All = nullptr;
			if (getifaddrs(&All) == 0)
			{
				for (const ifaddrs* One = All; One; One = One->ifa_next)
				{
					Out.push_back(One->ifa_addr && One->ifa_addr->sa_family == AF_INET ? AddressText(One->ifa_addr, sizeof(sockaddr_in)) : "");
				}
				freeifaddrs(All);
			}
#endif
			return Out;
		}
	} // namespace

	std::vector<std::string> NamesOfThisComputer()
	{
		std::vector<std::string> Out{"localhost", "127.0.0.1", "::1"};
		for (const std::string& Found : NameAndAddresses())
		{
			const std::string Name = Lower(Found);
			// untested (without "std::find(Out.begin(), Out.end(), Name) == Out.end()"): a name said twice is the same name
			if (!Name.empty() && std::ranges::find(Out, Name) == Out.end())
			{
				Out.push_back(Name);
			}
		}
		return Out;
	}

	// A certificate as OpenSSL holds it: read once, shown many times.
	struct FServedCertificate::FLoaded
	{
		FLoaded() = default;
		FLoaded(const FLoaded&) = delete;
		FLoaded& operator=(const FLoaded&) = delete;
		FLoaded(FLoaded&&) = default;
		FLoaded& operator=(FLoaded&&) = default;
		~FLoaded() = default;

		std::string Text{};
		FX509 Own{};
		bool bSignedByItself = false;
		FChain SignedBy{}; // the ones it was signed by, as they follow it in the text: a browser wants to see them too
		FPrivateKey Key{};
	};

	struct FServedCertificate::FByDatabase
	{
		std::map<std::string, std::shared_ptr<const FLoaded>> Loaded{};
		std::function<std::string(const std::string&)> DatabaseOf{};
	};

	void FServedCertificate::Take(const FCertificate& Pair)
	{
		std::shared_ptr<const FLoaded> Loaded = Load(Pair);
		const std::scoped_lock<std::mutex> Lock(Mutex);
		Held = std::move(Loaded);
	}

	std::vector<std::string> FServedCertificate::TakeForDatabases(const std::map<std::string, FCertificate>& ByDatabase, std::function<std::string(const std::string&)> DatabaseOf)
	{
		auto Made = std::make_shared<FByDatabase>();
		Made->DatabaseOf = std::move(DatabaseOf);
		std::vector<std::string> Problems;
		for (const auto& [Database, Pair] : ByDatabase)
		{
			try
			{
				Made->Loaded[Database] = Load(Pair);
			}
			catch (const FError& Problem)
			{
				Problems.push_back(Database + ": " + Problem.what());
			}
		}
		const std::scoped_lock<std::mutex> Lock(Mutex);
		Databases = std::move(Made);
		return Problems;
	}

	std::shared_ptr<const FServedCertificate::FLoaded> FServedCertificate::For(const std::string& Name) const
	{
		std::shared_ptr<const FByDatabase> Known;
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			Known = Databases;
		}
		if (Known && !Name.empty())
		{
			const auto Found = Known->Loaded.find(Known->DatabaseOf(Name));
			if (Found != Known->Loaded.end() && IsMadeFor(Found->second->Own.get(), Name))
			{
				return Found->second;
			}
		}
		return Now();
	}

	std::shared_ptr<const FServedCertificate::FLoaded> FServedCertificate::Load(const FCertificate& Pair)
	{
		auto Loaded = std::make_shared<FLoaded>();
		Loaded->Text = Pair.Certificate;
		const FMemory Memory = MemoryOver(Pair.Certificate);
		Loaded->Own.reset(PEM_read_bio_X509(Memory.get(), nullptr, nullptr, nullptr));
		Loaded->Key = ParseKey(Pair.Key);
		Loaded->SignedBy.reset(sk_X509_new_null());
		Require(Loaded->Own && Loaded->SignedBy && X509_check_private_key(Loaded->Own.get(), Loaded->Key.get()) == 1, "the key is not the one the certificate was made for");
		while (X509* const Next = PEM_read_bio_X509(Memory.get(), nullptr, nullptr, nullptr))
		{
			Require(AddToList<X509>(Loaded->SignedBy.get(), Next), "the certificate cannot be read");
		}
		Loaded->bSignedByItself = IsOwnCertificate(Pair.Certificate);
		ERR_clear_error(); // the end of the text
		return Loaded;
	}

	std::shared_ptr<const FServedCertificate::FLoaded> FServedCertificate::Now() const
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		return Held;
	}

	std::string FServedCertificate::Certificate() const
	{
		return Now()->Text;
	}

	std::vector<std::string> FServedCertificate::Certificates() const
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		std::vector<std::string> Out{Held->Text};
		if (Databases)
		{
			for (const auto& [Database, Loaded] : Databases->Loaded)
			{
				Out.push_back(Loaded->Text);
			}
		}
		return Out;
	}

	bool FServedCertificate::IsSignedByOthers(const std::string& Name) const
	{
		return !For(Lower(Name))->bSignedByItself;
	}

	bool FServedCertificate::IsFor(const std::string& Name) const
	{
		return IsMadeFor(For(Lower(Name))->Own.get(), Name);
	}

	int FServedCertificate::Show(void* Ssl, void* Self) noexcept
	{
		const char* const Asked = SSL_get_servername(static_cast<SSL*>(Ssl), TLSEXT_NAMETYPE_host_name);
		int Shown = 0;
		WithoutThrowing("showing the certificate", [&] // untested (always so): only memory running out; the handshake must not throw
		{
			const std::shared_ptr<const FLoaded> Loaded = RequirePointed(static_cast<const FServedCertificate*>(Self)).For(Asked ? Lower(Asked) : std::string());
			Shown = SSL_use_cert_and_key(static_cast<SSL*>(Ssl), Loaded->Own.get(), Loaded->Key.get(), Loaded->SignedBy.get(), 1);
		});
		return Shown;
	}

	void FServedCertificate::ServeWith(void* SslContext) noexcept
	{
		SSL_CTX_set_cert_cb(static_cast<SSL_CTX*>(SslContext), [](SSL* Ssl, void* Self) noexcept
		{ return Show(Ssl, Self); }, this);
	}
} // namespace Strata::Core
