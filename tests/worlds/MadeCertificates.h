// Certificates and their authorities, made here for tests.
#pragma once

#include "Strata/Sdk.h"
#include "server/OpenSslParts.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <openssl/asn1.h>
#include <openssl/bio.h>
#include <openssl/evp.h>
#include <openssl/obj_mac.h>
#include <openssl/x509.h>
#include <random>
#include <string>
#include <string_view>

#include <openssl/pem.h>
#include <openssl/x509v3.h>

namespace MadeCertificates
{
	using Strata::NumberAs;

	using FKey = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
	using FX509 = std::unique_ptr<X509, decltype(&X509_free)>;

	// A certificate and its key made here, as PEM.
	struct FMade
	{
		std::string Certificate, Key;
	};

	template <typename Write>
	inline std::string Written(const Write& Into)
	{
		BIO* const Memory = BIO_new(BIO_s_mem());
		Into(Memory);
		char* Bytes = nullptr;
		const auto Size = BIO_get_mem_data(Memory, &Bytes);
		std::string Out(Bytes, NumberAs<size_t>(Size));
		BIO_free(Memory);
		return Out;
	}
	inline std::string PemOf(X509* Certificate)
	{
		return Written([&](BIO* Memory) noexcept
		{ PEM_write_bio_X509(Memory, Certificate); });
	}
	inline std::string PemOf(EVP_PKEY* Key, const char* Password = nullptr)
	{
		return Written([&](BIO* Memory)
		{ PEM_write_bio_PrivateKey(Memory, Key, Password ? EVP_aes_256_cbc() : nullptr, Password ? Strata::Detail::BytesOf(Password).data() : nullptr, Password ? NumberAs<int>(std::string_view(Password).size()) : 0, nullptr, nullptr); });
	}
	inline FX509 Read(const std::string& Text)
	{
		BIO* const Memory = BIO_new_mem_buf(Text.data(), NumberAs<int>(Text.size()));
		FX509 Out(PEM_read_bio_X509(Memory, nullptr, nullptr, nullptr), X509_free);
		BIO_free(Memory);
		return Out;
	}
	inline FKey ReadKey(const std::string& Text)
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
	inline FMade Make(const FAsked& Asked)
	{
		const Strata::Core::OpenSsl::FPrivateKey Key = Asked.bShortKey ? Strata::Core::OpenSsl::NewKeyOf("RSA", nullptr, 1024) : Strata::Core::OpenSsl::NewKey();
		FX509 Made(X509_new(), X509_free);
		X509_set_version(Made.get(), 2);
		ASN1_INTEGER_set(X509_get_serialNumber(Made.get()), NumberAs<int32_t>(std::random_device{}() >> 1U)); // no two alike
		X509_NAME* const Subject = X509_get_subject_name(Made.get());
		X509_NAME_add_entry_by_txt(Subject, "CN", MBSTRING_UTF8, Strata::Detail::BytesOf(Asked.Name).data(), NumberAs<int>(Asked.Name.size()), -1, 0);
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

} // namespace MadeCertificates
