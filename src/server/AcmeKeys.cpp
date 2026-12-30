// The keys, signatures and certificate requests of ACME. See Acme.h.
#include "server/Acme.h"
#include "Strata/Sdk.h"
#include "basics/Crypto.h"
#include "basics/OpenSslLists.h"
#include "server/OpenSslParts.h"

#include <Strata/sdk/SdkLetters.h>
#include <Strata/sdk/SdkMemory.h>
#include <cstdint>
#include <openssl/core_names.h>
#include <openssl/x509v3.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <memory>
#include <openssl/bn.h>
#include <openssl/ec.h>
#include <openssl/evp.h>
#include <openssl/obj_mac.h>
#include <openssl/x509.h>
#include <string>
#include <vector>

namespace Strata::Server::Acme
{
	using namespace Core::OpenSsl;

	namespace
	{
		using FNumber = std::unique_ptr<BIGNUM, TFree<BN_free>>;
		using FSignature = std::unique_ptr<ECDSA_SIG, TFree<ECDSA_SIG_free>>;
		using FRequest = std::unique_ptr<X509_REQ, TFree<X509_REQ_free>>;
		using FExtensionList = TListOf<X509_EXTENSION>::Type;
		using FExtensions = std::unique_ptr<FExtensionList, TFree<FreeList<X509_EXTENSION, X509_EXTENSION_free>>>;
		using FDigest = std::unique_ptr<EVP_MD_CTX, TFree<EVP_MD_CTX_free>>;

		constexpr int PartBytes = 32; // of a P-256 number

		// A number as the fixed 32 bytes JSON Web Keys and Signatures want, in base64url.
		std::string FixedBytes(const BIGNUM* Number)
		{
			std::string Out(PartBytes, '\0');
			Require(BN_bn2binpad(Number, Detail::RoomIn(Out).data(), PartBytes) == PartBytes, "a number of the key is too long");
			return Out;
		}

		std::string PointPart(const EVP_PKEY* Key, const char* Which)
		{
			BIGNUM* Found = nullptr;
			Require(EVP_PKEY_get_bn_param(Key, Which, &Found) == 1, "the key is not one of the P-256 curve");
			const FNumber Held(Found);
			return Core::Crypto::ToBase64(FixedBytes(Held.get()), Core::Crypto::EBase64::Url);
		}

		// Only P-256 keys are made and taken: the one curve ES256 is for.
		FPrivateKey ParseCurveKey(const std::string& Text)
		{
			FPrivateKey Key = ParseKey(Text);
			std::array<char, 32> Curve{};
			// an RSA key has no group, and a DH key's is not a curve
			if (EVP_PKEY_get_utf8_string_param(Key.get(), OSSL_PKEY_PARAM_GROUP_NAME, Curve.data(), Curve.size(), nullptr) != 1 || std::string(Curve.data()) != "prime256v1")
			{
				throw FError("the key is not one of the P-256 curve");
			}
			return Key;
		}

		FExtensions NamesExtension(const std::vector<std::string>& Names)
		{
			std::string For;
			for (const std::string& Name : Names)
			{
				if (Name.empty() || !Ascii::AreLettersDigitsOr(Name, "-.*"))
				{
					throw FError("'" + Name + "' is not a name a certificate is asked for");
				}
				For += (For.empty() ? "DNS:" : ",DNS:") + Name;
			}
			FExtensions Out(sk_X509_EXTENSION_new_null());
			X509_EXTENSION* const Made = X509V3_EXT_conf_nid(nullptr, nullptr, NID_subject_alt_name, For.c_str());
			Require(Out && (Made != nullptr) && AddToList<X509_EXTENSION>(Out.get(), Made), "the names cannot be put in the request");
			return Out;
		}
	} // namespace

	std::string NewAcmeKey()
	{
		const FPrivateKey Key = NewKey();
		return PemOf(Key.get());
	}

	std::string PublicKeyJson(const std::string& Key)
	{
		const FPrivateKey Parsed = ParseCurveKey(Key);
		return R"({"crv":"P-256","kty":"EC","x":")" + PointPart(Parsed.get(), OSSL_PKEY_PARAM_EC_PUB_X) + R"(","y":")" + PointPart(Parsed.get(), OSSL_PKEY_PARAM_EC_PUB_Y) + R"("})";
	}

	std::string KeyThumbprint(const std::string& Key)
	{
		return Core::Crypto::ToBase64(Core::Crypto::Sha256(PublicKeyJson(Key)), Core::Crypto::EBase64::Url);
	}

	std::string SignForAcme(const std::string& Key, const std::string& Text)
	{
		const FPrivateKey Parsed = ParseCurveKey(Key);
		const FDigest Context(EVP_MD_CTX_new());
		size_t Size = 0;
		Require(Context && EVP_DigestSignInit(Context.get(), nullptr, EVP_sha256(), nullptr, Parsed.get()) == 1 &&
		            EVP_DigestSign(Context.get(), nullptr, &Size, Detail::BytesOf(Text).data(), Text.size()) == 1,
		        "the request cannot be signed");
		std::string Der(Size, '\0');
		Require(EVP_DigestSign(Context.get(), Detail::RoomIn(Der).data(), &Size, Detail::BytesOf(Text).data(), Text.size()) == 1, "the request cannot be signed");
		const unsigned char* Reading = Detail::BytesOf(Der).data();
		const FSignature Signature(d2i_ECDSA_SIG(nullptr, &Reading, NumberAs<int32_t>(Size)));
		// untested (always so): OpenSSL's own signature, just made, is always one it reads
		Require(Signature != nullptr, "the signature cannot be read");
		return FixedBytes(ECDSA_SIG_get0_r(Signature.get())) + FixedBytes(ECDSA_SIG_get0_s(Signature.get()));
	}

	std::string CertificateRequest(const std::vector<std::string>& Names, const std::string& Key)
	{
		if (Names.empty())
		{
			throw FError("a certificate is asked for at least one name");
		}
		const FPrivateKey Parsed = ParseCurveKey(Key);
		const FRequest Request(X509_REQ_new());
		const FExtensions Extensions = NamesExtension(Names);
		Require(Request && X509_REQ_set_version(Request.get(), X509_REQ_VERSION_1) == 1 && X509_REQ_set_pubkey(Request.get(), Parsed.get()) == 1 &&
		            X509_REQ_add_extensions(Request.get(), Extensions.get()) == 1 && X509_REQ_sign(Request.get(), Parsed.get(), EVP_sha256()) > 0,
		        "the request for a certificate cannot be made");
		const int Size = i2d_X509_REQ(Request.get(), nullptr);
		std::string Out(static_cast<size_t>(std::max(Size, 0)), '\0');
		unsigned char* Writing = Detail::RoomIn(Out).data();
		Require(Size > 0 && i2d_X509_REQ(Request.get(), &Writing) == Size, "the request for a certificate cannot be written");
		return Out;
	}

	std::string OriginOf(const std::string& Address)
	{
		const std::string Start = "https://";
		if (Ascii::Lower(Address.substr(0, Start.size())) != Start)
		{
			return "";
		}
		const size_t End = Address.find_first_of("/?#", Start.size());
		std::string Origin = Address.substr(0, End);
		if (Origin.size() == Start.size() || Origin.find_first_of("@\\ ") != std::string::npos)
		{ // no name, or one with somebody's login in front of it
			Origin.clear();
		}
		return Ascii::Lower(Origin);
	}
} // namespace Strata::Server::Acme
