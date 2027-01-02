// Fuzz target: a message another server published through Redis (OpenedFrom, ChangesInMessage, IsFromAnother). Whatever
// it is, what is taken from it keeps within the limits: model names as Strata writes them, no negative ids.
#include "Fuzz.h"

#include "server/RedisBridge.h"

#include <algorithm>
#include <cstdint>
#include <string>

STRATA_FUZZ_TARGET(RedisMessages)
{
	using namespace Strata;
	const std::string Text(Input);
	Fuzz::Expect(Server::OpenedFrom("a key", "a channel", Text).empty(), "a message nobody sealed is taken for one of ours");
	Fuzz::Expect(Server::OpenedFrom("a key", "a channel", Server::SealedFor("a key", "a channel", Text)) == Text, "a sealed message comes out as another");
	const bool bAnother = Server::IsFromAnother(Text, "me");
	if (const auto Changes = Server::ChangesInMessage(Text, "me"))
	{
		Fuzz::Expect(bAnother, "changes were taken from a message of this server's own");
		Fuzz::Expect(Changes->first.size() <= 256, "more models were taken than a message may name");
		for (const auto& [Model, Ids] : Changes->first)
		{
			Fuzz::Expect(!Model.empty() && Model.size() <= 64, "a model name of a length Strata never writes");
			Fuzz::Expect(std::ranges::all_of(Ids, [](int64_t Id) noexcept
			{ return Id >= 0; }),
			             "a negative id was taken");
		}
	}
}
