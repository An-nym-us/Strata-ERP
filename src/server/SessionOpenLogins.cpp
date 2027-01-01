// Where a person is logged in, and ending a login elsewhere: /api/session/logins.
#include "login/Sessions.h"
#include "Strata/Server.h"
#include "server/SessionParts.h"

#include <optional>
#include <string>

#include <Strata/Sdk.h>

namespace Strata::Server::Session
{

	namespace
	{

		// Where a user is logged in. Never the tokens: the server keeps only what checks them.
		FReply LoginsOf(st_id Uid, const std::string& Token)
		{
			FJson Out = FJson::array();
			for (const Auth::FOpenLogin& One : Auth::OpenLogins(Uid, Token))
			{
				Out.push_back({{"id", One.Id}, {"browser", One.Browser}, {"system", One.System}, {"address", One.Address}, {"begun", FDatetimeValue{One.Begun}.ToString()}, {"last_seen", FDatetimeValue{One.Seen}.ToString()}, {"this", One.bThis}, {"trusted", MomentJson(One.Trusted)}, {"ended", One.bEnded}});
			}
			return Answer(Out);
		}

		// GET /api/session/logins, for whoever is logged in: their open logins and trusted browsers, this one marked.
		FReply OwnLogins(const FAsked& Asked)
		{
			return LoginsOf(Asked.Who.Uid, Asked.Token());
		}

		// POST /api/session/logins/end, for whoever is logged in: ends a login of their own, or anyone's for who manages users
		// (Access Rights), written down in the user's login history; {"others": true} ends every other login of their own.
		FReply EndLogin(const FAsked& Asked)
		{
			if (Asked.Given.value("others", FJson()) == true)
			{
				return Answer({{"ended", Auth::EndOtherLogins(Asked.Who.Uid, Asked.Token())}});
			}
			const std::optional<st_id> Which = IdOf(Asked.Given);
			if (!Which)
			{
				return Refuse(422, R"(say which login: {"id": <number>}, or {"others": true} for every one but this)");
			}
			return Auth::EndLogin(Asked.Who.Uid, *Which, Asked.bManages) ? Answer(FJson::object()) : Refuse(404, "there is no such login of yours");
		}

		// POST /api/session/logins/of, for who manages users (Access Rights): the open logins of the user {"id"} names.
		FReply LoginsOfAnother(const FAsked& Asked)
		{
			return OfAnother(Asked, [&](st_id Uid)
			{ return LoginsOf(Uid, Asked.Token()); });
		}

	} // namespace

	void AddOpenLoginRoutes(FRoutes& Routes)
	{
		Routes["logins"] = {.Get = OwnLogins, .Post = nullptr};
		Routes["logins/of"] = {.Get = nullptr, .Post = LoginsOfAnother, .bPostOnlyReads = true};
		Routes["logins/end"] = {.Get = nullptr, .Post = EndLogin};
	}

} // namespace Strata::Server::Session
