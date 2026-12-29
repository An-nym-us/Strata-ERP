// Strata: what an address of the network says about who comes from it.
#pragma once

#include <cstdint>
#include <string>

namespace Strata::Core
{
	// The network an address is one computer's share of, as text, to count those who come from it together: the /64 of an
	// IPv6 address (what one connection is given), the IPv4 address of an IPv4 one written as IPv6 (::ffff:a.b.c.d), and
	// an IPv4 address, or anything that is no address, as it is.
	std::string NetworkOfAddress(const std::string& Address);
	// The networks around that one, each as text: the /48 of an IPv6 address, which one customer may have to themselves
	// (65,536 networks of the kind above), and an IPv4 address's /24; and the /32 and the /16, a provider's.
	std::string SiteOfAddress(const std::string& Address);
	std::string ProviderOfAddress(const std::string& Address);
	// All that one customer may have to themselves of the networks around an address: the /48 of an IPv6 address, and an IPv4
	// address, or anything that is no address, as it is.
	std::string CustomerOfAddress(const std::string& Address);
	// A name for whoever comes from an address's network that says nothing else of them: 32 hex digits, made with the servers'
	// key (NameByKey) and others on every day (the days since 1970, UTC), so that what one day's names are of is not told by
	// another's. Whoever has the key file could still try every address on one: it is kept apart from the database.
	std::string SenderOnDay(const std::string& Address, int64_t Day);
} // namespace Strata::Core
