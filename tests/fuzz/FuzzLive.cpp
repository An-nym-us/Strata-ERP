// Fuzz target: what an open screen asks again and again (POST /api/live). An input starting with "{" is the whole message, in
// which the text NOTE stands for a true note of this server's. In any other the first line is an action on the model fuzz.thing
// and the rest its body: it is asked as a screen does, and looked at again after something was saved. Whatever is sent, the
// answer is JSON and never a fault of the server's own, and what was answered once is answered again.
#include "Fuzz.h"
#include "worlds/OfTest.h"

#include <Strata/Server.h>

#include <json.hpp>

#include "Strata/Sdk.h"
#include "live/ChangeLog.h"

#include <algorithm>
#include <cstddef>
#include <string>

using namespace Strata;

namespace
{
	nlohmann::json Asked(const std::string& Path, const std::string& Body)
	{
		const Server::FReply Reply = Server::Handle("POST", Path, Body, {{"Cookie", Fuzz::AdministratorsCookie()}});
		Fuzz::Expect(Reply.Status != 401, "the session was lost");
		Fuzz::Expect(Reply.Status < 500, "the server failed to answer");
		Fuzz::Expect(nlohmann::json::accept(Reply.Body), "the answer is not JSON");
		return Reply.Status == 200 ? nlohmann::json::parse(Reply.Body) : nlohmann::json::object();
	}

	std::string MakeNote()
	{
		return Asked("/api/models/fuzz.thing/search", R"({"domain": [], "live": true})").at("live").get<std::string>();
	}
} // namespace

STRATA_FUZZ_TARGET(Live)
{
	const Fuzz::FTakenBack TakenBack;
	if (Input.starts_with("{"))
	{
		static constinit TOfTest<std::string> Made;
		if (Made->empty())
		{
			*Made = MakeNote();
		}
		const std::string& Note = *Made;
		std::string Message(Input);
		for (size_t At = Message.find("NOTE"); At != std::string::npos; At = Message.find("NOTE", At + Note.size()))
		{
			Message.replace(At, 4, Note);
		}
		Asked("/api/live", Message);
		return;
	}
	const size_t End = std::min(Input.find('\n'), Input.size());
	const std::string Action(Input.substr(0, End));
	nlohmann::json Body = nlohmann::json::parse(Input.substr(std::min(End + 1, Input.size())), nullptr, false);
	if (!Body.is_object() || Strata::HasPart(Action, "unlink"))
	{
		return;
	}
	nlohmann::json Followed = Body;
	Followed["live"] = true;
	const nlohmann::json First = Asked("/api/models/fuzz.thing/" + Action, Followed.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
	if (!First.contains("live"))
	{
		return;
	}
	Body.erase("live");
	Live::Changes().Add({{"fuzz.thing", {0}}});
	const nlohmann::json Question{{"model", "fuzz.thing"}, {"action", Action}, {"body", Body}, {"basis", First["live"]}};
	const nlohmann::json Again = Asked("/api/live", nlohmann::json{{"questions", {Question}}}.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
	Fuzz::Expect(Again.contains("answers") && Again["answers"][0].contains("basis"), "what was answered once is not answered again");
}
