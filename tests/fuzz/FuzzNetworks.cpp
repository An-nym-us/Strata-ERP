// Fuzz target: the network an address belongs to (NetworkOfAddress), read from what a connection says it came from.
#include "Fuzz.h"

#include "basics/Addresses.h"

STRATA_FUZZ_TARGET(Networks)
{
	const std::string Given(Input);
	const std::string Network = Strata::Core::NetworkOfAddress(Given);
	if (Network == Given)
	{
		return; // no address, or an IPv4 one: kept as it is
	}
	// The network of an address is a network again: read once more, it is the same.
	const std::string Again = Network.ends_with("/64") ? Network.substr(0, Network.size() - 3) : Network;
	Strata::Fuzz::Expect(Strata::Core::NetworkOfAddress(Again) == Network, "the network of a network is itself");
}
