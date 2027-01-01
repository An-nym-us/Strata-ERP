// The API keys of a person: /api/session/apikeys.
#include "login/ApiKeys.h"
#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "server/SessionParts.h"

#include <cstdint>
#include <optional>
#include <string>

namespace Strata::Server::Session
{

	namespace
	{

		FJson KeyJson(const Auth::FKey& Key)
		{
			FJson Out = FJson::object();
			Out["id"] = Key.Id;
			Out["name"] = Key.Name;
			Out["create_date"] = MomentJson(Key.Created);
			Out["expiration_date"] = MomentJson(Key.Expires);
			return Out;
		}

		// A user's keys, never the keys themselves.
		FReply KeysOf(st_id Uid)
		{
			FJson Out = FJson::array();
			for (const Auth::FKey& Key : Auth::Keys(Uid))
			{
				Out.push_back(KeyJson(Key));
			}
			return Answer(Out);
		}

		// GET /api/session/apikeys, for whoever is logged in or comes with an API key: their own keys, never the keys themselves.
		FReply OwnKeys(const FAsked& Asked)
		{
			return KeysOf(Asked.Who.Uid);
		}

		// POST /api/session/apikeys, for whoever is logged in (not with a key), with their password again: makes an API key of
		// their own and answers it, shown this once.
		FReply MakeKey(const FAsked& Asked)
		{
			const std::string Name = TextOf(Asked.Given, "name");
			if (Name.empty())
			{
				return Refuse(422, "give the key a name, to know it by later");
			}
			const std::optional<int64_t> Until = UntilOf(Asked.Given);
			if (!Until)
			{
				return Refuse(422, NoMoment);
			}
			const Auth::FKey Made = Auth::NewKey(Asked.By(), TextOf(Asked.Given, "password"), Name, *Until);
			if (const std::optional<FReply> Refused = RefusedFor(Made.Result))
			{
				return *Refused;
			}
			FJson Out = FJson::object();
			Out["id"] = Made.Id;
			Out["key"] = Made.Key; // shown this once
			return Answer(Out);
		}

		// POST /api/session/apikeys/revoke, for whoever is logged in: takes away a key of their own, or anyone's for who manages
		// users (Access Rights); it is written down in the user's login history.
		FReply RevokeKey(const FAsked& Asked)
		{
			const std::optional<st_id> Which = IdOf(Asked.Given);
			if (!Which)
			{
				return Refuse(422, "say which key: {\"id\": <number>}");
			}
			return Auth::RevokeKey(Asked.Who.Uid, *Which, Asked.bManages) ? Answer(FJson::object()) : Refuse(404, "there is no such key of yours");
		}

		// POST /api/session/apikeys/of, for who manages users (Access Rights): the API keys of the user {"id"} names.
		FReply KeysOfAnother(const FAsked& Asked)
		{
			return OfAnother(Asked, KeysOf);
		}

	} // namespace

	void AddKeyRoutes(FRoutes& Routes)
	{
		Routes["apikeys"] = {.Get = OwnKeys, .Post = MakeKey, .Who = FRoute::EWho::Session, .WhoGets = FRoute::EWho::AnyWay};
		Routes["apikeys/of"] = {.Get = nullptr, .Post = KeysOfAnother, .bPostOnlyReads = true};
		Routes["apikeys/revoke"] = {.Get = nullptr, .Post = RevokeKey};
	}

} // namespace Strata::Server::Session
