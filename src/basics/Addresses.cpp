// Strata: what an address of the network says about who comes from it (Addresses.h).
#ifdef _WIN32
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	include <WinSock2.h>

#	include <WS2tcpip.h>
#	include <in6addr.h>
#	include <inaddr.h>
#	include <ws2ipdef.h>
#else
#	include <arpa/inet.h>
#	include <netinet/in.h>
#	include <sys/socket.h>
#endif

#include "basics/Addresses.h"
#include "basics/Secrets.h"

#include <Strata/sdk/SdkChecks.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace Strata::Core
{
	namespace
	{
		// Whether an IPv6 address is an IPv4 one written so: ::ffff:192.0.2.1.
		bool IsFourInSix(const std::array<unsigned char, sizeof(in6_addr)>& Six)
		{
			static constexpr std::array<unsigned char, 12> Before{{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF}};
			return std::equal(Before.begin(), Before.end(), Six.begin());
		}

		// The network an address is in, by its first bytes: so many of an IPv4 one, also when it is written as IPv6, and of an IPv6 one.
		std::string NetworkOfBytes(const std::string& Address, size_t OfFour, size_t OfSix)
		{
			std::array<unsigned char, sizeof(in6_addr)> Six{};
			std::array<unsigned char, sizeof(in_addr)> Four{};
			std::array<char, INET6_ADDRSTRLEN> Text{};
			const bool bSix = inet_pton(AF_INET6, Address.c_str(), Six.data()) == 1;
			if (bSix && !IsFourInSix(Six))
			{
				std::ranges::fill(TListView<unsigned char>(Six).subspan(OfSix), uint8_t{0});
				return (inet_ntop(AF_INET6, Six.data(), Text.data(), Text.size()) != nullptr) ? std::string(Text.data()) + "/" + std::to_string(OfSix * 8) : Address;
			}
			if (bSix)
			{
				std::ranges::copy(TListView<unsigned char>(Six).subspan(Six.size() - Four.size()), Four.begin()); // the IPv4 address ends it
			}
			else if (inet_pton(AF_INET, Address.c_str(), Four.data()) != 1)
			{
				return Address;
			}
			std::ranges::fill(TListView<unsigned char>(Four).subspan(OfFour), uint8_t{0});
			const std::string Bits = OfFour == Four.size() ? "" : "/" + std::to_string(OfFour * 8);
			return (inet_ntop(AF_INET, Four.data(), Text.data(), Text.size()) != nullptr) ? Text.data() + Bits : Address;
		}
	} // namespace

	std::string NetworkOfAddress(const std::string& Address)
	{
		return NetworkOfBytes(Address, 4, 8);
	}

	std::string SiteOfAddress(const std::string& Address)
	{
		return NetworkOfBytes(Address, 3, 6);
	}

	std::string CustomerOfAddress(const std::string& Address)
	{
		return NetworkOfBytes(Address, 4, 6);
	}

	std::string ProviderOfAddress(const std::string& Address)
	{
		return NetworkOfBytes(Address, 2, 4);
	}

	std::string SenderOnDay(const std::string& Address, int64_t Day)
	{
		return NameByKey("sender on day " + std::to_string(Day), NetworkOfAddress(Address)).substr(0, 32);
	}
} // namespace Strata::Core
