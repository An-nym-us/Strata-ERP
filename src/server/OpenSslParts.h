// What the files of src/server that call OpenSSL for keys and certificates share: owners that give OpenSSL's objects back,
// and reading and writing them as PEM texts.
#pragma once

#include <Strata/sdk/SdkChecks.h>
#include <Strata/sdk/SdkText.h>

#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>

#include <memory>
#include <string>

namespace Strata::Core::OpenSsl
{
	template <auto Free>
	struct TFree
	{
		template <typename Type>
		void operator()(Type* Held) const noexcept
		{
			// untested: what is left out gives memory back, which no test sees
			Free(Held);
		}
	};
	using FX509 = std::unique_ptr<X509, TFree<X509_free>>;
	using FPrivateKey = std::unique_ptr<EVP_PKEY, TFree<EVP_PKEY_free>>;
	using FMemory = std::unique_ptr<BIO, TFree<BIO_free_all>>;

	// Stops with OpenSSL's own reason when one of its steps did not work.
	inline void Require(bool bWorked, const char* What)
	{
		if (bWorked)
		{
			return;
		}
		const char* Reason = ERR_reason_error_string(ERR_get_error());
		ERR_clear_error();
		throw FError(std::string(What) + ((Reason != nullptr) ? std::string(": ") + Reason : std::string()));
	}

	// A text for OpenSSL to read, which has to stay where it is meanwhile.
	inline FMemory MemoryOver(const std::string& Text)
	{
		return FMemory(BIO_new_mem_buf(Text.data(), NumberAs<int>(Text.size())));
	}

	inline std::string TextOf(BIO* Memory)
	{
		char* Text = nullptr;
		const auto Size = BIO_get_mem_data(Memory, &Text);
		return {Text, static_cast<size_t>(Size)};
	}

	// A key file that itself wants a password is refused: nobody sits at a server to type one.
	inline int NoPassword(char* /*unused*/, int /*unused*/, int /*unused*/, void* /*unused*/) noexcept
	{
		return -1;
	}

	inline FPrivateKey ParseKey(const std::string& Text)
	{
		const FMemory Memory = MemoryOver(Text);
		FPrivateKey Out(PEM_read_bio_PrivateKey(Memory.get(), nullptr, NoPassword, nullptr));
		Require(Out != nullptr, "the key cannot be read (it has to be a PEM text that is not protected by a password)");
		return Out;
	}

	inline std::string PemOf(const EVP_PKEY* Key)
	{
		const FMemory Memory(BIO_new(BIO_s_mem()));
		Require(Memory && PEM_write_bio_PrivateKey(Memory.get(), Key, nullptr, nullptr, 0, nullptr, nullptr) == 1, "the key cannot be written");
		return TextOf(Memory.get());
	}

	// A new key of a kind OpenSSL knows by its name: "EC" on a curve ("P-256"), "RSA" of so many bits, or one that has
	// neither ("ED25519"). Its own short way (EVP_PKEY_Q_keygen) takes what the kind needs after "...", unchecked.
	inline FPrivateKey NewKeyOf(const char* Kind, const char* Curve = nullptr, int Bits = 0)
	{
		const std::unique_ptr<EVP_PKEY_CTX, TFree<EVP_PKEY_CTX_free>> Maker(EVP_PKEY_CTX_new_from_name(nullptr, Kind, nullptr));
		const bool bTold = Maker && EVP_PKEY_keygen_init(Maker.get()) == 1 && ((Curve == nullptr) || EVP_PKEY_CTX_set_group_name(Maker.get(), Curve) == 1) &&
		                   (Bits == 0 || EVP_PKEY_CTX_set_rsa_keygen_bits(Maker.get(), Bits) == 1);
		EVP_PKEY* Made = nullptr;
		Require(bTold && EVP_PKEY_generate(Maker.get(), &Made) == 1, "a key cannot be made");
		return FPrivateKey(Made);
	}
	// A new key as browsers and certificate authorities take it.
	inline FPrivateKey NewKey()
	{
		return NewKeyOf("EC", "P-256");
	}
} // namespace Strata::Core::OpenSsl
