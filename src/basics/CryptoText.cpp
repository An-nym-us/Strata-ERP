// Bytes written as text and read back: base64, base32 and hexadecimal. See Crypto.h.
#include "basics/Crypto.h"

#include <Strata/Sdk.h>

#include <openssl/crypto.h>
#include <openssl/evp.h>

#include <algorithm>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace Strata::Core::Crypto
{
	std::string ToBase64(std::string_view Bytes, EBase64 Kind)
	{
		std::string Out;
		if (Bytes.empty())
		{
			return Out;
		}
		constexpr size_t Most = size_t{INT_MAX} / 2;
		const size_t Size = Bytes.size();
		if (Size > Most)
		{
			throw FError("too many bytes to write as base64 in one piece");
		}
		// OpenSSL writes the standard form, padded with '='. The other forms are the same text
		// without the padding and with the two characters that differ between them swapped:
		// "-_" fits a URL or a cookie, "./" is passlib's (Odoo's kept passwords).
		Out.assign(((Size + 2) / 3 * 4) + 1, '\0'); // and the zero OpenSSL ends it with
		const int Wrote = EVP_EncodeBlock(Detail::RoomIn(Out).data(), Detail::BytesOf(Bytes).data(), NumberAs<int>(Size));
		Out.resize(NumberAs<size_t>(std::max(Wrote, 0)));
		if (Kind == EBase64::Standard)
		{
			return Out;
		}
		while (!Out.empty() && Out.back() == '=')
		{
			Out.pop_back();
		}
		if (Kind != EBase64::Plain)
		{
			std::ranges::replace(Out, '+', Kind == EBase64::Url ? '-' : '.');
		}
		if (Kind == EBase64::Url)
		{
			std::ranges::replace(Out, '/', '_');
		}
		return Out;
	}

	bool FromBase64(std::string_view Text, EBase64 Kind, std::string& Out)
	{
		Out.clear();
		// OpenSSL reads the standard form, padded, on one line. The text is brought to that first:
		// line ends go, and the two characters a form writes differently are swapped back.
		std::string Standard(Text);
		if (Kind == EBase64::Passlib)
		{
			if (Standard.find_first_of("+=") != std::string::npos)
			{
				return false; // passlib writes '.' for '+' and never pads
			}
			std::ranges::replace(Standard, '.', '+');
		}
		else
		{
			std::erase_if(Standard, [](char Character) noexcept
			{
				return Character == '\n' || Character == '\r';
			});
			if (Kind == EBase64::Url)
			{
				if (Standard.find_first_of("+/") != std::string::npos)
				{
					return false; // each form has its own two signs
				}
				std::ranges::replace(Standard, '-', '+');
				std::ranges::replace(Standard, '_', '/');
			}
		}
		size_t Given = 0;
		for (; !Standard.empty() && Standard.back() == '='; ++Given)
		{
			Standard.pop_back();
		}
		// OpenSSL lets some other characters pass as line ends; nothing but the 64 does here.
		const bool bOnlyThe64 = Ascii::AreLettersDigitsOr(Standard, "+/");
		if (Given > 2 || !bOnlyThe64 || Standard.size() % 4 == 1 || Standard.size() > size_t{INT_MAX} - 4)
		{
			return false;
		}
		if (Standard.empty())
		{
			return true;
		}
		const size_t Pad = (4 - (Standard.size() % 4)) % 4;
		Standard.append(Pad, '=');
		Out.resize(Standard.size() / 4 * 3);
		const int Read = EVP_DecodeBlock(Detail::RoomIn(Out).data(), Detail::BytesOf(Standard).data(), NumberAs<int>(Standard.size()));
		if (Read < 0 || NumberAs<size_t>(Read) < Pad)
		{
			Out.clear();
			return false;
		}
		Out.resize(NumberAs<size_t>(Read) - Pad); // OpenSSL counts the padding as bytes
		return true;
	}

	std::string ToBase32(std::string_view Bytes)
	{
		std::string Out;
		uint32_t Held = 0;
		uint32_t Bits = 0;
		const auto Put = [&](uint32_t Value)
		{ Out += NumberCutTo<char>(Value < 26 ? 'A' + Value : '2' + (Value - 26)); };
		for (const char Byte : Bytes)
		{
			Held = (Held << 8U) | NumberCutTo<unsigned char>(Byte);
			for (Bits += 8; Bits >= 5; Bits -= 5)
			{
				Put((Held >> (Bits - 5)) & 31U);
			}
		}
		if (Bits != 0U)
		{
			Put((Held << (5 - Bits)) & 31U);
		}
		return Out;
	}

	std::string FromBase32(std::string_view Text)
	{
		std::string Out;
		uint32_t Held = 0;
		uint32_t Bits = 0;
		for (const char Letter : Text)
		{
			const bool bLetter = Letter >= 'A' && Letter <= 'Z';
			const bool bDigit = Letter >= '2' && Letter <= '7';
			if (!bLetter && !bDigit)
			{
				Out.clear();
				break;
			}
			Held = (Held << 5U) | NumberCutTo<uint32_t>(bLetter ? Letter - 'A' : Letter - '2' + 26);
			Bits += 5;
			if (Bits >= 8)
			{
				Bits -= 8;
				Out += NumberCutTo<char>(Held >> Bits);
			}
		}
		return Out;
	}

	std::string Hex(std::string_view Bytes)
	{
		if (Bytes.empty())
		{
			return {};
		}
		// OpenSSL's own writer; it gives capital letters, and hashes are kept and compared in small ones.
		std::string Out((Bytes.size() * 2) + 1, '\0');
		size_t Wrote = 0;
		if (OPENSSL_buf2hexstr_ex(Out.data(), Out.size(), &Wrote, Detail::BytesOf(Bytes).data(), Bytes.size(), '\0') == 0)
		{
			throw FError("bytes could not be written as hexadecimal");
		}
		Out.resize(Bytes.size() * 2);
		return Ascii::Lower(Out);
	}
} // namespace Strata::Core::Crypto
