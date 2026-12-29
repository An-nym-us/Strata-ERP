// Fuzz target: what an AI agent sends to its door (POST /api/mcp). An input starting with "{" is the whole message;
// in any other the first line is the tool's name and the rest what it is given. The agent may look at the fuzz app's records and
// change them, not delete them. Whatever it sends, the answer is JSON (or nothing), and never a fault of the server's own.
#include "Fuzz.h"
#include "worlds/OfTest.h"

#include <algorithm>
#include <cstddef>
#include <string>

#include <Strata/Server.h>

#include <json.hpp>

using namespace Strata;

namespace
{
	// The key of an agent of the administrator's.
	std::string MakeAgentKey()
	{
		const nlohmann::json Asked{{"name", "Fuzzer"}, {"password", Fuzz::Password}, {"apps", {{{"app", "fuzz"}, {"look", true}, {"change", true}}}}};
		const Server::FReply Made = Server::Handle("POST", "/api/session/agents", Asked.dump(), {{"Cookie", Fuzz::AdministratorsCookie()}});
		return nlohmann::json::parse(Made.Body).at("key").get<std::string>();
	}
} // namespace

STRATA_FUZZ_TARGET(Mcp)
{
	static constinit TOfTest<std::string> Made;
	if (Made->empty())
	{
		*Made = MakeAgentKey();
	}
	const std::string& Key = *Made;
	std::string Message(Input);
	if (!Input.starts_with("{"))
	{
		const size_t End = std::min(Input.find('\n'), Input.size());
		const nlohmann::json Tool(std::string(Input.substr(0, End)));
		const std::string Given(Input.substr(std::min(End + 1, Input.size())));
		Message = R"({"jsonrpc": "2.0", "id": 1, "method": "tools/call", "params": {"name": )" + Tool.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + R"(, "arguments": )" + Given + "}}";
	}
	const Fuzz::FTakenBack TakenBack;
	const Server::FReply Reply = Server::Handle("POST", "/api/mcp", Message, {{"Authorization", "Bearer " + Key}});
	Fuzz::Expect(Reply.Status != 401, "the key was lost");
	Fuzz::Expect(Reply.Status < 500, "the server failed to answer");
	Fuzz::Expect(Reply.Body.empty() || nlohmann::json::accept(Reply.Body), "the answer is not JSON");
}
