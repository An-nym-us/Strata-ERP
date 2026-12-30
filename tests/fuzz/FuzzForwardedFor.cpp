// Fuzz target: the X-Forwarded-For line a trusted proxy passes on (Server::AddressBehind, 371). Whatever it says, the
// address taken is the proxy's own or one written in it, and never holds what would end a line or name another field.
#include "Fuzz.h"
#include "Strata/Sdk.h"

#include <string>
#include <vector>

#include <server/HttpEdge.h>

STRATA_FUZZ_TARGET(ForwardedFor)
{
	const std::vector<std::string> Trusted = {"127.0.0.1", "10.0.0.2"};
	const std::string Taken = Strata::Server::AddressBehind("127.0.0.1", std::string(Input), Trusted);
	Strata::Fuzz::Expect(Taken.size() <= 45, "an address longer than any address");
	Strata::Fuzz::Expect(Taken.find_first_not_of("0123456789abcdefABCDEF.:") == std::string::npos, "an address holds what no address holds");
	Strata::Fuzz::Expect(Taken == "127.0.0.1" || Strata::HasPart(Input, Taken), "an address that was not written");
}
