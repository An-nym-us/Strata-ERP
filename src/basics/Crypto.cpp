// Strata: tokens, hashes, seals and signatures, through OpenSSL. See Crypto.h.
#include "basics/Crypto.h"

#include "basics/CryptoParts.h"
#include "basics/FixedLetters.h"

#include <Strata/Sdk.h>

#include <openssl/crypto.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/x509.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <ctime>
#include <iomanip>
#include <memory>
#include <ranges>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

namespace Strata::Core::Crypto
{
	void Fail(const char* What)
	{
		throw FFault(std::string("the password functions failed: ") + What); // not a refusal: the login is answered 500 and the reason goes to the log
	}

	namespace
	{
		// The last sum an app asked for on this thread.
		thread_local TFixedLetters<64> GLastDigest; // no constinit: Visual Studio 2022 refuses it for a thread's own object with a constructor
	} // namespace

	std::string_view DigestForApp(std::string_view Text)
	{
		GLastDigest.Set(Sha256Hex(Text));
		return GLastDigest;
	}

	void ForgetLastDigest() noexcept
	{
		GLastDigest.Wipe();
	}

	std::string RandomBytes(size_t Count)
	{
		std::string Out(Count, '\0');
		if ((Count != 0U) && RAND_bytes(Detail::RoomIn(Out).data(), NumberAs<int>(Count)) != 1)
		{
			Fail("no random bytes could be had");
		}
		return Out;
	}

	std::string NewToken()
	{
		return ToBase64(RandomBytes(32), EBase64::Url);
	}

	bool IsTokenShaped(std::string_view Text) noexcept
	{
		return Text.size() == 43 && Ascii::AreLettersDigitsOr(Text, "-_");
	}

	bool IsHexOf(std::string_view Text, size_t Size)
	{
		return Text.size() == Size && std::ranges::all_of(Text, Ascii::IsSmallHexDigit);
	}

	std::string Sha256(std::string_view Text)
	{
		std::string Digest(32, '\0');
		unsigned int Length = 0;
		if (EVP_Digest(Text.data(), Text.size(), Detail::RoomIn(Digest).data(), &Length, EVP_sha256(), nullptr) != 1 || Length != Digest.size())
		{
			Fail("SHA-256");
		}
		return Digest;
	}

	std::string Sha256Hex(std::string_view Text)
	{
		return Hex(Sha256(Text));
	}

	std::string NameForDatabase(std::string_view Full)
	{
		constexpr size_t Longest = 63;
		constexpr size_t Kept = 54;
		constexpr size_t Tag = 8; // PostgreSQL's NAMEDATALEN less one; 54 + "_" + 8 is 63
		return Full.size() <= Longest ? std::string(Full) : std::string(Full.substr(0, Kept)) + "_" + Sha256Hex(Full).substr(0, Tag);
	}

	std::string SealBytes(std::string_view Key, std::string_view Text)
	{
		std::string Digest(32, '\0');
		if (EVP_Q_mac(nullptr, "HMAC", nullptr, "SHA256", nullptr, Key.data(), Key.size(), Detail::BytesOf(Text).data(), Text.size(), Detail::RoomIn(Digest).data(), Digest.size(), nullptr) == nullptr)
		{
			Fail("HMAC-SHA-256"); // untested: every OpenSSL the server starts with has it
		}
		return Digest;
	}

	std::string Sealed(std::string_view Key, std::string_view Text)
	{
		return Hex(SealBytes(Key, Text));
	}

	namespace
	{
		struct FKeyFree
		{
			void operator()(EVP_PKEY* Key) const noexcept
			{
				// untested: what is left out gives memory back, which no test sees
				EVP_PKEY_free(Key);
			}
			void operator()(EVP_MD_CTX* Context) const noexcept
			{
				// untested: what is left out gives memory back, which no test sees
				EVP_MD_CTX_free(Context);
			}
		};
		using FPublicKey = std::unique_ptr<EVP_PKEY, FKeyFree>;

		// A public key read; nothing when it is not one, or of a kind that is not taken.
		FPublicKey SigningKey(const std::string& PublicKey)
		{
			const unsigned char* At = Detail::BytesOf(PublicKey).data();
			FPublicKey Key(d2i_PUBKEY(nullptr, &At, NumberAs<long>(PublicKey.size())));
			std::array<char, 32> Curve{};
			// untested (without "Key"): no key is of no kind
			const bool bTaken = Key && ((EVP_PKEY_is_a(Key.get(), "ED25519") != 0) ||
			                            // untested (without "EVP_PKEY_is_a(Key.get(), "EC")"): no other kind has a curve of that name
			                            ((EVP_PKEY_is_a(Key.get(), "EC") != 0) && EVP_PKEY_get_group_name(Key.get(), Curve.data(), Curve.size(), nullptr) == 1 && std::string_view(Curve.data()) == "prime256v1") ||
			                            ((EVP_PKEY_is_a(Key.get(), "RSA") != 0) && EVP_PKEY_get_bits(Key.get()) >= 2048));
			ERR_clear_error(); // a key that could not be read leaves its reason behind, which is nobody else's
			return bTaken ? std::move(Key) : nullptr;
		}
	} // namespace

	bool IsSigningKey(const std::string& PublicKey)
	{
		return SigningKey(PublicKey) != nullptr;
	}

	bool IsSignedBy(const std::string& PublicKey, std::string_view Text, std::string_view Signature)
	{
		const FPublicKey Key = SigningKey(PublicKey);
		const std::unique_ptr<EVP_MD_CTX, FKeyFree> Context(EVP_MD_CTX_new());
		// Ed25519 makes the digest itself.
		// untested (without "Key"): without one it does not begin
		const bool bBegun = Key && EVP_DigestVerifyInit(Context.get(), nullptr, (EVP_PKEY_is_a(Key.get(), "ED25519") != 0) ? nullptr : EVP_sha256(), nullptr, Key.get()) == 1;
		// untested (without "bBegun"): what did not begin does not end well
		const bool bRight = bBegun && EVP_DigestVerify(Context.get(), Detail::BytesOf(Signature).data(), Signature.size(), Detail::BytesOf(Text).data(), Text.size()) == 1;
		ERR_clear_error();
		return bRight;
	}

	std::string TimeCode(std::string_view Secret, int64_t Step)
	{
		auto Left = NumberCutTo<uint64_t>(Step);
		std::array<unsigned char, 8> Counter{};
		std::array<unsigned char, 20> Digest{};
		for (unsigned char& Byte : std::views::reverse(Counter))
		{
			Byte = NumberCutTo<unsigned char>(Left);
			Left >>= 8U;
		}
		if (EVP_Q_mac(nullptr, "HMAC", nullptr, "SHA1", nullptr, Secret.data(), Secret.size(), Counter.data(), Counter.size(), Digest.data(), Digest.size(), nullptr) == nullptr)
		{
			Fail("HMAC-SHA1"); // untested: every OpenSSL the server starts with has it
		}
		const size_t From = Digest.back() & 15U; // the last half byte says which four bytes make the number
		uint32_t Number = 0;
		for (const unsigned char Byte : TListView<const unsigned char>(Digest).subspan(From).first(4))
		{
			Number = (Number << 8U) | Byte;
		}
		const std::string Text = std::to_string(1000000 + ((Number & 0x7FFFFFFFU) % 1000000)); // a 1 in front keeps the noughts
		return Text.substr(1);
	}

	bool SameSecret(std::string_view Left, std::string_view Right) noexcept
	{
		return Left.size() == Right.size() && CRYPTO_memcmp(Left.data(), Right.data(), Left.size()) == 0;
	}

	std::string LibraryVersion()
	{
		return OpenSSL_version(OPENSSL_VERSION);
	}

	std::string OldLibraryWarning(const std::string& Version, FDateValue Today)
	{
		std::istringstream Words(Version);
		std::string Name;
		std::string Number;
		std::tm Released{};
		Words >> Name >> Number >> std::get_time(&Released, "%d %b %Y");
		if (!Words || Today - FDateValue::Of(Released.tm_year + 1900, Released.tm_mon + 1, Released.tm_mday) <= 365)
		{
			return "";
		}
		return Version + " is more than a year old: what was found unsafe in it since is not fixed here. Install the newest OpenSSL 3 (on Windows it comes with PostgreSQL).";
	}
} // namespace Strata::Core::Crypto
