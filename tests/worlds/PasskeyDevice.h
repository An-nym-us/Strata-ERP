// A phone or a security key as far as Strata knows one: it makes passkeys and answers questions with them.
#pragma once

#include "Harness.h"
#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "basics/Crypto.h"
#include "server/OpenSslParts.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
#include <cstdint>
#include <openssl/crypto.h>
#include <string>
#include <string_view>
#include <utility>

#include <openssl/evp.h>
#include <openssl/x509.h>

namespace Passkey
{
	using namespace Strata;
	using Core::OpenSsl::FPrivateKey, Core::OpenSsl::NewKey, Core::OpenSsl::NewKeyOf;

	inline constexpr const char* Site = "erp.example.com";

	inline std::string InUrl(std::string_view Bytes)
	{
		return Core::Crypto::ToBase64(Bytes, Core::Crypto::EBase64::Url);
	}
	inline Server::FHeaders At(Server::FHeaders Who, const char* Host = Site)
	{
		Who.emplace_back("Host-Name", Host);
		Who.emplace_back("Page-Address", std::string(Host) == "localhost" ? "" : "https://" + std::string(Host));
		return Who;
	}
	inline FRemote Ask(const Server::FHeaders& Who, const std::string& Path, const FJsonDoc& Body)
	{
		return AskAs(Who, "POST", "/api/session/passkeys" + Path, Body);
	}

	// A device that keeps one passkey, as a phone does. Each part of what it says can be put wrong.
	struct FDevice
	{
		const FPrivateKey Key;
		std::string Id = Core::Crypto::RandomBytes(32);
		std::string Host = Site, Origin = std::string("https://") + Site;
		unsigned char Marks = 5; // touched, and the person known
		uint32_t Uses = 0;
		FJsonDoc More = FJsonDoc::object(); // added to what the browser says
		bool bSaysFrame = true;             // whether the page was in another one's: older browsers do not say

		explicit FDevice(FPrivateKey InKey = NewKey()) noexcept(false)
			: Key(std::move(InKey))
		{
		}
		FDevice(const FDevice&) = delete;
		FDevice& operator=(const FDevice&) = delete;
		FDevice(FDevice&&) = delete;
		FDevice& operator=(FDevice&&) = delete;
		~FDevice() = default;

		[[nodiscard]] std::string PublicKey() const
		{
			unsigned char* Bytes = nullptr;
			const int Length = i2d_PUBKEY(Key.get(), &Bytes);
			const std::string Out(Detail::TextFrom(Bytes, NumberAs<size_t>(Length)));
			OPENSSL_free(Bytes);
			return Out;
		}
		[[nodiscard]] std::string Sign(const std::string& Text) const
		{
			EVP_MD_CTX* const Context = EVP_MD_CTX_new();
			size_t Length = 512;
			std::string Out(Length, '\0');
			EVP_DigestSignInit(Context, nullptr, (EVP_PKEY_is_a(Key.get(), "ED25519") != 0) ? nullptr : EVP_sha256(), nullptr, Key.get());
			CHECK(EVP_DigestSign(Context, Detail::RoomIn(Out).data(), &Length, Detail::BytesOf(Text).data(), Text.size()) == 1);
			EVP_MD_CTX_free(Context);
			return Out.substr(0, Length);
		}
		// What the device says: the server's name, the marks and the count, and for a new passkey its id.
		[[nodiscard]] std::string Says(bool bNew) const
		{
			std::string Out = Core::Crypto::Sha256(Host) + NumberCutTo<char>(Marks | (bNew ? 64U : 0U));
			for (const unsigned Shift : {24U, 16U, 8U, 0U})
			{
				Out += NumberCutTo<char>(Uses >> Shift);
			}
			return bNew ? Out + std::string(16, '\0') + NumberCutTo<char>(Id.size() >> 8U) + NumberCutTo<char>(Id.size()) + Id + "the key, as the device writes it" : Out;
		}
		// The whole answer to a question, as a browser sends it.
		FJsonDoc Answer(const std::string& Challenge, bool bNew, const char* From = nullptr) const
		{
			FJsonDoc Said{{"type", bNew ? "webauthn.create" : "webauthn.get"}, {"challenge", Challenge}, {"origin", (From != nullptr) ? std::string(From) : Origin}, {"crossOrigin", false}};
			Said.update(More);
			if (!bSaysFrame)
			{
				Said.erase("crossOrigin");
			}
			const std::string Client = Said.dump();
			const std::string Bytes = Says(bNew);
			FJsonDoc Out{{"id", InUrl(Id)}, {"client_data", InUrl(Client)}, {"authenticator_data", InUrl(Bytes)}};
			Out[bNew ? "public_key" : "signature"] = InUrl(bNew ? PublicKey() : Sign(Bytes + Core::Crypto::Sha256(Client)));
			return Out;
		}

		FRemote Make(const Server::FHeaders& Who, const char* Password, const char* Name = "My phone") const
		{
			FJsonDoc Body = Answer(Ask(Who, "/begin", {{"password", Password}}).Text("challenge"), true);
			Body["name"] = Name;
			return Ask(Who, "", Body);
		}
		[[nodiscard]] FRemote LogIn(const Server::FHeaders& From = At({})) const
		{
			return Ask(From, "/login", Answer(Ask(From, "/question", FJsonDoc::object()).Body.at("challenge"), false));
		}
	};

} // namespace Passkey
