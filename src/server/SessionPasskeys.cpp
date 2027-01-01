// Passkeys, logging in with one among it: /api/session/passkeys. Bytes go over the wire in base64 as URLs take it, as
// browsers write them.
#include "basics/Crypto.h"
#include "Strata/Server.h"
#include "login/Auth.h"
#include "login/Passkeys.h"
#include "server/SessionParts.h"

#include <cstddef>
#include <optional>
#include <string>

#include <Strata/Sdk.h>

namespace Strata::Server::Session
{

	namespace
	{

		std::string BytesOf(const FAsked& Asked, const char* Name)
		{
			constexpr size_t LongestAnswer = size_t{8} * 1024;
			std::string Out;
			return Core::Crypto::FromBase64(TextOf(Asked.Given, Name, LongestAnswer), Core::Crypto::EBase64::Url, Out) ? Out : std::string();
		}
		std::string InUrl(const std::string& Bytes)
		{
			return Core::Crypto::ToBase64(Bytes, Core::Crypto::EBase64::Url);
		}
		Auth::Passkeys::FAnswer AnswerOf(const FAsked& Asked)
		{
			return {.Id = BytesOf(Asked, "id"), .ClientData = BytesOf(Asked, "client_data"), .AuthenticatorData = BytesOf(Asked, "authenticator_data"), .Signature = BytesOf(Asked, "signature")};
		}
		Auth::Passkeys::FSite SiteOf(const FAsked& Asked)
		{
			return {.Name = Asked.Headers.Of("host-name"), .Page = Asked.Headers.Of("page-address")};
		}

		// POST /api/session/passkeys/question, open to anyone: a question for the browser's passkey to sign, to log in with.
		FReply AskPasskey(const FAsked& Asked)
		{
			return Answer({{"challenge", InUrl(Auth::Passkeys::AskToLogIn())}, {"host", SiteOf(Asked).Name}});
		}

		// POST /api/session/passkeys/login, open to anyone: logs in with a passkey's signed answer to a question asked here,
		// which counts as the second step too, and answers who the person is now, with the session's cookie.
		FReply LogInByPasskey(const FAsked& Asked)
		{
			const Auth::FLogin Made = Auth::Passkeys::Login(AnswerOf(Asked), SiteOf(Asked), Asked.Headers.DeviceToken());
			if (Made.Result == Auth::EResult::Refused)
			{
				return Refuse(403, "a password was given to you: log in with it and choose your own, then passkeys work again", "password_first");
			}
			if (Made.Result != Auth::EResult::Ok)
			{
				return Refuse(401, "that passkey is not known here", "wrong_passkey");
			}
			NoteWhere(Made.Token, Asked.Headers);
			return LetIn(Made, Asked);
		}

		FReply PasskeysOf(st_id Uid)
		{
			FJson Out = FJson::array();
			for (const Auth::Passkeys::FPasskey& One : Auth::Passkeys::Of(Uid))
			{
				Out.push_back({{"id", One.Id}, {"name", One.Name}, {"host", One.Host}, {"made", FDatetimeValue{One.Made}.ToString()}, {"last_used", MomentJson(One.Used)}});
			}
			return Answer(Out);
		}

		// GET /api/session/passkeys, for whoever is logged in: their own passkeys.
		FReply OwnPasskeys(const FAsked& Asked)
		{
			return PasskeysOf(Asked.Who.Uid);
		}

		// What the browser makes a passkey with. `user`: how the device tells its passkeys apart, which says nothing of the person.
		FReply BeginPasskey(const FAsked& Asked)
		{
			const Auth::Passkeys::FOffer Made = Auth::Passkeys::Offer(Asked.By(), TextOf(Asked.Given, "password"));
			const std::optional<FReply> Refused = RefusedFor(Made.Result);
			return Refused ? *Refused : Answer({{"challenge", InUrl(Made.Question)}, {"host", SiteOf(Asked).Name}, {"user", InUrl(Core::Crypto::RandomBytes(16))}, {"known", Made.Known}});
		}

		// POST /api/session/passkeys, for whoever is logged in, after passkeys/begin: keeps the passkey the browser made, under
		// a name, and answers their passkeys.
		FReply KeepPasskey(const FAsked& Asked)
		{
			const std::string Name = TextOf(Asked.Given, "name");
			if (Name.empty())
			{
				return Refuse(422, "give the passkey a name: {\"name\": ...}");
			}
			const std::string Why = Auth::Passkeys::Keep(Asked.Who.Uid, Asked.Token(), AnswerOf(Asked), BytesOf(Asked, "public_key"), Name, SiteOf(Asked));
			return Why.empty() ? PasskeysOf(Asked.Who.Uid) : Refuse(422, Why);
		}

		// POST /api/session/passkeys/remove, for whoever is logged in, with their password again: takes away a passkey of their
		// own, or anyone's for who manages users (Access Rights), and ends the logins it opened.
		FReply RemovePasskey(const FAsked& Asked)
		{
			const std::optional<st_id> Which = IdOf(Asked.Given);
			if (!Which)
			{
				return Refuse(422, "say which passkey: {\"id\": <number>}");
			}
			const Auth::EResult Result = Auth::Passkeys::Remove(Asked.By(Asked.bManages), TextOf(Asked.Given, "password"), *Which);
			if (Result == Auth::EResult::Refused)
			{
				return Refuse(404, "there is no such passkey of yours");
			}
			const std::optional<FReply> Refused = RefusedFor(Result);
			return Refused ? *Refused : Answer(FJson::object());
		}

		// POST /api/session/passkeys/of, for who manages users (Access Rights): the passkeys of the user {"id"} names.
		FReply PasskeysOfAnother(const FAsked& Asked)
		{
			return OfAnother(Asked, PasskeysOf);
		}

	} // namespace

	void AddPasskeyRoutes(FRoutes& Routes)
	{
		Routes["passkeys"] = {.Get = OwnPasskeys, .Post = KeepPasskey};
		Routes["passkeys/question"] = {.Get = nullptr, .Post = AskPasskey, .Who = FRoute::EWho::Anyone};
		Routes["passkeys/login"] = {.Get = nullptr, .Post = LogInByPasskey, .Who = FRoute::EWho::Anyone};
		Routes["passkeys/begin"] = {.Get = nullptr, .Post = BeginPasskey};
		Routes["passkeys/remove"] = {.Get = nullptr, .Post = RemovePasskey};
		Routes["passkeys/of"] = {.Get = nullptr, .Post = PasskeysOfAnother, .bPostOnlyReads = true};
	}

} // namespace Strata::Server::Session
