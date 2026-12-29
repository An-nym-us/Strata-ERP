// Fuzz target: what Redis answers (ReadRedisReply), which another program sends. Whatever it is, it is read within the limits or
// refused as a wire error, and never read past its end.
#include "Fuzz.h"
#include "ServerConnection.h"

#include "wire/RedisTalk.h"

#include <string>

STRATA_FUZZ_TARGET(RedisReply)
{
	using namespace Strata;
	Network::FRedisTextSource Source{std::string(Input)};
	Fuzz::WasTaken<Network::FWireError>([&]
	{
		const Network::FRedisReply Reply = Network::ReadRedisReply(Source);
		Fuzz::Expect(Reply.Items.size() <= Network::RedisMostItems, "a list longer than the limit was read");
		Fuzz::Expect(Reply.Text.size() <= Network::RedisMostBytes, "a value bigger than the limit was read");
	});
}
