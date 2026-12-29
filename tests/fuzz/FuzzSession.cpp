// Fuzz target: a request anybody can send before logging in, headers and all (314). The first line is "METHOD /path", the
// lines after it headers ("Cookie: ...", "Authorization: Bearer ...", "User-Agent: ..."), up to an empty line; the rest is
// the body. It reaches the routes open to anyone (login, passwords forgotten, passkeys), the reading of cookies and keys, and
// every other route's refusal of somebody unknown. Whatever is asked, the server answers, never with a fault of its own,
// and in JSON under /api/. Failed logins are not waited for here (the slowdown's clock sleeps not at all), and each input
// starts with none counted.
#include "Fuzz.h"
#include "Strata/Sdk.h"

#include <Strata/Server.h>

#include <basics/WithoutThrowing.h>
#include <login/LoginSlowdown.h>

#include <json.hpp>

using namespace Strata;

namespace
{
	// While it lives, a failed login waits for nothing, and those before it are forgotten.
	struct FNoWaiting
	{
		FNoWaiting() noexcept(false)
		{
			Core::Auth::Slowdown().SetClock(nullptr, [](double) noexcept {});
		}
		~FNoWaiting()
		{
			Core::WithoutThrowing("giving the waiting after a failed login its clock back", []
			{ Core::Auth::Slowdown().SetClock(nullptr, nullptr); });
		}
		FNoWaiting(const FNoWaiting&) = delete;
		FNoWaiting& operator=(const FNoWaiting&) = delete;
		FNoWaiting(FNoWaiting&&) = delete;
		FNoWaiting& operator=(FNoWaiting&&) = delete;
	};
} // namespace

STRATA_FUZZ_TARGET(Session)
{
	const Fuzz::FWrittenRequest Asked = Fuzz::ReadRequest(Input);
	if (!Asked.Path.starts_with('/') || Strata::HasPart(Asked.Path, "logout"))
	{
		return; // a path of none; ending a login could end the administrator's, which the other targets use
	}
	const FNoWaiting NoWaiting;
	const Fuzz::FTakenBack TakenBack;
	const Server::FReply Reply = Server::Handle(Asked.Method, Asked.Path, Asked.Body, Asked.Headers);
	Fuzz::Expect(Reply.Status < 500, "the server failed to answer");
	Fuzz::Expect(!Asked.Path.starts_with("/api/") || Reply.Read || Reply.Body.empty() || nlohmann::json::accept(Reply.Body), "the answer is not JSON");
}
