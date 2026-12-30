// Fuzz target: the changes Studio's editor sends for a screen (apps/studio), as the administrator sends them for the form of
// fuzz.thing, or for its search where the input starts with "search:". The rest is the list of changes. Whatever it says, the server answers, never with a fault of its own, and the
// changes it says fit are ones it can show the screen with. Nothing is kept.
#include "Fuzz.h"
#include "Strata/Host.h"

#include <Strata/Base.h>
#include <Strata/Server.h>

#include <json.hpp>

#include <cstdint>
#include <string>
#include <utility>

using namespace Strata;

namespace
{
	// The screens the changes are for: the form, then the search.
	std::pair<int64_t, int64_t> FindScreens()
	{
		std::string Why;
		Fuzz::Expect(Host::Install({"studio"}, Why), "Studio cannot be installed");
		const Fuzz::FScope Scope;
		return {Scope.Env().Ref("fuzz.thing_form").Id(), Scope.Env().Ref("fuzz.thing_search").Id()};
	}

	Server::FReply AskScreen(const char* Method, int64_t Screen, const std::string& Changes)
	{
		const nlohmann::json Body = {{"args", {Screen, Changes}}};
		const std::string Sent = Body.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace); // a browser sends no broken letters
		Server::FReply Reply = Server::Handle("POST", std::string("/api/models/studio.screen/call/") + Method, Sent, {{"Cookie", Fuzz::AdministratorsCookie()}});
		Fuzz::Expect(Reply.Status != 401 && Reply.Status != 403, "the administrator was not let in");
		if (Reply.Status >= 500)
		{
			Fuzz::Found("the server failed to answer: " + std::to_string(Reply.Status) + " " + Reply.Body.substr(0, 300));
		}
		return Reply;
	}
} // namespace

STRATA_FUZZ_TARGET(StudioChanges)
{
	static const std::pair<int64_t, int64_t> Screens = FindScreens();
	constexpr std::string_view Search = "search:";
	const bool bSearch = Input.starts_with(Search);
	const int64_t Screen = bSearch ? Screens.second : Screens.first;
	const Server::FReply Fitting = AskScreen("fitting", Screen, std::string(Input.substr(bSearch ? Search.size() : 0)));
	if (Fitting.Status == 200)
	{
		const std::string Kept = nlohmann::json::parse(Fitting.Body).at("result").get<std::string>();
		const Server::FReply Look = AskScreen("look", Screen, Kept);
		if (Look.Status != 200)
		{
			Fuzz::Found("changes that fit cannot be shown: " + Look.Body.substr(0, 300));
		}
	}
}
