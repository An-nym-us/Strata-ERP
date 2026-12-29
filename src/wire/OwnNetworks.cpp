// The networks this computer is on, as its system knows them: which addresses are its neighbours'. See OutgoingRule.h.
#include "Strata/Sdk.h"
#ifdef _WIN32
#	include <WinSock2.h>

#	include "basics/WindowsNames.h"

#	include <IPTypes.h>
#	include <iphlpapi.h>
#else
#	include "SocketParts.h"

#	include <bit>
#	include <ifaddrs.h>
#	include <memory>
#endif

#include "OutgoingRule.h"

#include <Strata/sdk/SdkChecks.h>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <vector>

namespace Strata::Network
{
	namespace
	{

		// The network of an address this computer has, from how many of its bits all addresses there share. An interface that
		// names no such number, or every address there is (some tunnels do), has only the address itself.
		FNetwork NetworkOf(const FAddressNumbers& Own, int Bits) noexcept
		{
			const int Most = NumberCutTo<int>(Own.Count) * 8;
			// review: only networks an interface stands in count as own: those reached by a route or a tunnel, and addresses that change meanwhile
			return {.First = Own, .Bits = Bits > 0 && Bits <= Most ? Bits : Most}; // untested (without either): only a tunnel's interface names such a number
		}

	} // namespace

#ifdef _WIN32
	std::optional<std::vector<FNetwork>> OwnNetworks()
	{
		constexpr ULONG Wanted = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_SKIP_FRIENDLY_NAME;
		std::vector<IP_ADAPTER_ADDRESSES> Room(64);
		ULONG Size = 0;
		ULONG Said = ERROR_BUFFER_OVERFLOW;
		for (int Try = 0; Try < 5 && Said == ERROR_BUFFER_OVERFLOW; ++Try) // an interface may come between two tries
		{
			Room.resize(std::max<size_t>(Room.size(), (Size / sizeof(IP_ADAPTER_ADDRESSES)) + 1)); // untested: most computers' interfaces fit the first time
			Size = NumberAs<ULONG>(Room.size() * sizeof(IP_ADAPTER_ADDRESSES));
			Said = GetAdaptersAddresses(AF_UNSPEC, Wanted, nullptr, Room.data(), &Size);
		}
		if (Said != NO_ERROR)
		{
			return std::nullopt; // untested: Windows always says; that nobody is then connected to is tested (WhyRefused)
		}
		std::vector<FNetwork> Out;
		for (const IP_ADAPTER_ADDRESSES* Adapter = Room.data(); Adapter != nullptr; Adapter = Adapter->Next)
		{
			for (const IP_ADAPTER_UNICAST_ADDRESS* One = Adapter->FirstUnicastAddress; One != nullptr; One = One->Next)
			{
				Out.push_back(NetworkOf(NumbersOf(*One->Address.lpSockaddr), One->OnLinkPrefixLength));
			}
		}
		return Out;
	}
#else
	std::optional<std::vector<FNetwork>> OwnNetworks()
	{
		ifaddrs* First = nullptr;
		if (getifaddrs(&First) != 0)
		{
			return std::nullopt; // untested: the system always says; that nobody is then connected to is tested (WhyRefused)
		}
		const std::unique_ptr<ifaddrs, decltype(&freeifaddrs)> Free(First, &freeifaddrs);
		std::vector<FNetwork> Out;
		for (const ifaddrs* One = First; One; One = One->ifa_next)
		{
			const FAddressNumbers Own = One->ifa_addr ? NumbersOf(*One->ifa_addr) : FAddressNumbers();
			if (Own.Count == 0)
			{ // an interface has entries that are no address of either kind
				continue;
			}
			const FAddressNumbers Mask = One->ifa_netmask ? NumbersOf(*One->ifa_netmask) : FAddressNumbers(); // its bits are the first ones
			int Bits = 0;
			for (const unsigned char Byte : Mask.Bytes)
			{
				Bits += std::popcount(Byte);
			}
			Out.push_back(NetworkOf(Own, Bits));
		}
		return Out;
	}
#endif

} // namespace Strata::Network
