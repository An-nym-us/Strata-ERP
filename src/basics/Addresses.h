// Strata: what an address of the network says about who comes from it.
#pragma once

#include <string>

namespace Strata::Core
{
	// The network an address is one computer's share of, as text, to count those who come from it together: the /64 of an
	// IPv6 address (what one connection is given), the IPv4 address of an IPv4 one written as IPv6 (::ffff:a.b.c.d), and
	// an IPv4 address, or anything that is no address, as it is.
	std::string NetworkOfAddress(const std::string& Address);
} // namespace Strata::Core
