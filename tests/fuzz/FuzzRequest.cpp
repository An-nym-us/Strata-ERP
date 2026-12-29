// Fuzz target: a whole request of somebody who is logged in, as the server gets it. The first line is the action
// on the model fuzz.thing ("search", "create", "call/copy"), the rest the JSON body. Whatever is asked, the answer is JSON
// and never a fault of the server's own; what would be saved is refused at the end, so that each input finds the
// same database.
#include "Fuzz.h"
#include "Strata/Sdk.h"

#include <algorithm>
#include <cstddef>
#include <string>

#include <Strata/Server.h>

#include <json.hpp>

using namespace Strata;

STRATA_FUZZ_TARGET(Request)
{
	const size_t End = std::min(Input.find('\n'), Input.size());
	const std::string Action(Input.substr(0, End));
	if (Strata::HasPart(Action, "unlink"))
	{
		return; // the record the other inputs start from stays
	}
	const Fuzz::FTakenBack TakenBack;
	const Server::FReply Reply = Server::Handle("POST", "/api/models/fuzz.thing/" + Action, std::string(Input.substr(std::min(End + 1, Input.size()))), {{"Cookie", Fuzz::AdministratorsCookie()}});
	Fuzz::Expect(Reply.Status != 401, "the session was lost");
	Fuzz::Expect(Reply.Status < 500, "the server failed to answer");
	Fuzz::Expect(nlohmann::json::accept(Reply.Body), "the answer is not JSON");
}
