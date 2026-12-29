// Fuzz target: the network an address belongs to (NetworkOfAddress), read from what a connection says it came from.
#include "Fuzz.h"

#include "basics/Addresses.h"

#include <string>

STRATA_FUZZ_TARGET(Networks)
{
	const std::string Given(Input);
	const std::string Network = Strata::Core::NetworkOfAddress(Given);
	const std::string Bare = Network.substr(0, Network.ends_with("/64") ? Network.size() - 3 : Network.size());
	Strata::Fuzz::Expect(Network == Given || Strata::Core::SiteOfAddress(Bare) == Strata::Core::SiteOfAddress(Given), "a network is in the site its addresses are in");
	Strata::Fuzz::Expect(Network == Given || Strata::Core::ProviderOfAddress(Bare) == Strata::Core::ProviderOfAddress(Given), "a network is in the provider's its addresses are in");
	if (Network == Given)
	{
		return; // no address, or an IPv4 one: kept as it is
	}
	// The network of an address is a network again: read once more, it is the same.
	Strata::Fuzz::Expect(Strata::Core::NetworkOfAddress(Bare) == Network, "the network of a network is itself");
}
