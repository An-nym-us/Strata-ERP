// Strata: what an address of the network says about who comes from it (Addresses.h).
#ifdef _WIN32
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	include <winsock2.h>
#	include <ws2tcpip.h>
#else
#	include <arpa/inet.h>
#	include <netinet/in.h>
#	include <sys/socket.h>
#endif

#include "basics/Addresses.h"

#include <cstring>

namespace Strata::Core
{
	std::string NetworkOfAddress(const std::string& Address)
	{
		in6_addr Parsed{};
		if (inet_pton(AF_INET6, Address.c_str(), &Parsed) != 1)
		{
			return Address;
		}
		auto* const Bytes = reinterpret_cast<unsigned char*>(&Parsed);
		char Text[INET6_ADDRSTRLEN] = {};
		if (IN6_IS_ADDR_V4MAPPED(&Parsed))
		{
			in_addr Four{};
			std::memcpy(&Four, Bytes + sizeof(in6_addr) - sizeof(in_addr), sizeof(in_addr)); // the IPv4 address ends it
			return inet_ntop(AF_INET, &Four, Text, sizeof(Text)) ? std::string(Text) : Address;
		}
		std::memset(Bytes + sizeof(in6_addr) / 2, 0, sizeof(in6_addr) / 2); // the half that tells one computer's apart
		return inet_ntop(AF_INET6, &Parsed, Text, sizeof(Text)) ? std::string(Text) + "/64" : Address;
	}
} // namespace Strata::Core
