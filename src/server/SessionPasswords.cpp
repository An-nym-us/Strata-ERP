// Changing one's own password, giving one to somebody else, the links to choose one, and the address these go to: /api/session/password.
#include "login/PasswordLinks.h"
#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "login/Auth.h"
#include "login/Passwords.h"
#include "login/Sessions.h"
#include "basics/Text.h"
#include "records/Connections.h"
#include "server/HttpEdge.h"
#include "server/SenderCounts.h"
#include "server/SessionParts.h"

#include <optional>
#include <string>
#include <utility>

namespace Strata::Server::Session
{

	namespace
	{

		// POST /api/session/password, for whoever is logged in: changes their own password, the old one given ({"old", "new"});
		// one who must choose a new password gives only the new. Every other login of theirs ends.
		FReply ChangePassword(const FAsked& Asked)
		{
			FReply Out;
			const Auth::FWho& Who = Asked.Who;
			const std::string New = TextOf(Asked.Given, "new");
			const Auth::FChange Changed = Who.bMustChange ? Auth::ChooseFirstPassword(Who.Uid, Asked.Token(), New) : Auth::ChangePassword(Asked.By(), TextOf(Asked.Given, "old"), New);
			if (const std::optional<FReply> Refused = RefusedFor(Changed.Result, "the old password is wrong", Changed.Why))
			{
				Out = *Refused;
				return Out;
			}
			const Core::FWithoutHurry Kept; // the new password is kept: "come again" would be answered that the old one is wrong
			Auth::FWho Now = Who;
			Now.bMustChange = false;
			NoteBeside("the companies of a login", [&]
			{ Auth::KeepCompanies(Changed.Token, Who.Companies); }); // the session goes on where it was, under its new token
			NoteWhere(Changed.Token, Asked.Headers);
			Out = Answer(Describe(Now));
			Out.Headers.emplace_back("Set-Cookie", Asked.Headers.SessionCookie(Changed.Token, Auth::SessionLife(Who.Uid)));
			return Out;
		}

		// A first password for a new user, or a new one for someone who forgot theirs.
		FReply GivePassword(const FAsked& Asked)
		{
			if (!Asked.bManages)
			{
				return Refuse(403, "only someone who manages users (Access Rights) gives another user a password");
			}
			const std::optional<st_id> Whose = IdOf(Asked.Given);
			if (!Whose)
			{
				return Refuse(422, R"(say whose: {"id": <the user's id>, "new": ..., "password": <your own>})");
			}
			// With no "new" the server makes the password up and says it this once, to pass on; the
			// user has to choose their own at the next login either way.
			const bool bMade = !Asked.Given.contains("new");
			const std::string New = bMade ? Auth::MadeUpPassword() : TextOf(Asked.Given, "new");
			const Auth::FChange Done = Auth::GivePassword(Asked.By(), TextOf(Asked.Given, "password"), *Whose, New);
			if (const std::optional<FReply> Refused = RefusedFor(Done.Result, "your own password is wrong", Done.Why))
			{
				return *Refused;
			}
			FJson Out = FJson::object();
			if (bMade)
			{
				Out["password"] = New;
			}
			return Answer(Out);
		}

		// A link for another user to choose their password with: {"id", "password": <your own>}. The answer says where it was
		// mailed, or gives its key to pass on when no mail can go out (the owner, 2026-12-15).
		FReply MakePasswordLink(const FAsked& Asked)
		{
			if (!Asked.bManages)
			{
				return Refuse(403, "only someone who manages users (Access Rights) sends another user a link to choose a password");
			}
			const std::optional<st_id> Whose = IdOf(Asked.Given);
			if (!Whose)
			{
				return Refuse(422, R"(say whose: {"id": <the user's id>, "password": <your own>})");
			}
			const Auth::FPasswordLink Made = Auth::MakePasswordLink(Asked.By(), TextOf(Asked.Given, "password"), *Whose);
			if (const std::optional<FReply> Refused = RefusedFor(Made.Result, "your own password is wrong", Made.Why))
			{
				return *Refused;
			}
			return Answer(Made.Key.empty() ? FJson{{"sent", Made.Email}} : FJson{{"key", Made.Key}});
		}

		// POST /api/session/password/link/end, for who manages users (Access Rights): takes back the link to choose a password
		// of the user {"id"} names, and writes it down; the same answer whether there was one or not.
		FReply EndPasswordLink(const FAsked& Asked)
		{
			if (!Asked.bManages)
			{
				return Refuse(403, "only someone who manages users (Access Rights) takes back another user's link to choose a password");
			}
			const std::optional<st_id> Whose = IdOf(Asked.Given);
			if (!Whose)
			{
				return Refuse(422, "say whose: {\"id\": <the user's id>}");
			}
			Auth::EndPasswordLink(Asked.Who.Uid, *Whose);
			return Answer(FJson::object());
		}

		// POST /api/session/password/address, for who manages users (Access Rights): confirms the e-mail address of the user
		// {"id"} as it was shown to them ({"email"}), with their own {"password"}.
		FReply ConfirmAddress(const FAsked& Asked)
		{
			if (!Asked.bManages)
			{
				return Refuse(403, "only someone who manages users (Access Rights) confirms a user's e-mail address");
			}
			const std::optional<st_id> Whose = IdOf(Asked.Given);
			if (!Whose)
			{
				return Refuse(422, R"(say whose: {"id": <the user's id>, "email": <the address shown>, "password": <your own>})");
			}
			const Auth::FChange Done = Auth::ConfirmAddress(Asked.By(), TextOf(Asked.Given, "password"), *Whose, TextOf(Asked.Given, "email"));
			return RefusedFor(Done.Result, "your own password is wrong", Done.Why).value_or(Answer(FJson::object()));
		}

		// GET /api/session/password/address, for whoever is logged in: where their own links to choose a password go while a
		// new address of theirs is not confirmed: {"until": <address, or "" for nowhere>}, or {}. It answers about nobody else.
		FReply OwnAddress(const FAsked& Asked)
		{
			const std::optional<std::string> Until = Auth::AddressUntilConfirmed(Asked.Who.Uid);
			return Answer(Until ? FJson{{"until", *Until}} : FJson::object());
		}

		// Whether the login page offers a link to who forgot their password (GET), and asking for one by login (POST). The
		// answer to a POST is the same whoever the login is, or none: nothing tells who has an account here.
		FReply ForgotOffered(const FAsked& /*unused*/)
		{
			return Answer(FJson{{"offered", Auth::OffersForgotLinks()}});
		}
		// How many may be asked for from one place: a single one would else fill the list of those that wait (MostForgotten, 543).
		constexpr FSenderCounts::FLimit MostForgottenFrom{.Most = 20, .Seconds = 600};
		// POST /api/session/password/forgot, open to anyone: a moment later the active user of {"login"} is mailed a link to
		// choose a password, if the database offers such links; the answer is the same, and as quick, whoever is named.
		FReply SendForgotLink(const FAsked& Asked)
		{
			if (std::optional<FReply> Refused = RefusedForMany("/api/session/password/forgot", Asked.Headers.Of(Core::Lower(RemoteAddress).c_str()), MostForgottenFrom))
			{
				return std::move(*Refused);
			}
			Auth::NoteForgotten(TextOf(Asked.Given, "login")); // nothing here may look at whose login it is: the time would tell
			return Answer(FJson::object());
		}

		// The password chosen with a link: {"key", "new"}. The answer has the login to log in with.
		FReply ChooseWithLink(const FAsked& Asked)
		{
			const Auth::FPasswordLink Chosen = Auth::ChooseWithLink(TextOf(Asked.Given, "key"), TextOf(Asked.Given, "new"));
			if (Chosen.Result == Auth::EResult::Wrong)
			{
				return Refuse(410, Chosen.Why, "link_gone");
			}
			if (const std::optional<FReply> Refused = RefusedFor(Chosen.Result, "", Chosen.Why))
			{
				return *Refused;
			}
			return Answer(FJson{{"login", Chosen.Login}});
		}

	} // namespace

	void AddPasswordRoutes(FRoutes& Routes)
	{
		Routes["password"] = {.Get = nullptr, .Post = ChangePassword};
		Routes["password/give"] = {.Get = nullptr, .Post = GivePassword};
		Routes["password/link"] = {.Get = nullptr, .Post = MakePasswordLink};
		Routes["password/address"] = {.Get = OwnAddress, .Post = ConfirmAddress};
		Routes["password/link/end"] = {.Get = nullptr, .Post = EndPasswordLink};
		Routes["password/forgot"] = {.Get = ForgotOffered, .Post = SendForgotLink, .Who = FRoute::EWho::Anyone, .WhoGets = FRoute::EWho::Anyone};
		Routes["password/choose"] = {.Get = nullptr, .Post = ChooseWithLink, .Who = FRoute::EWho::Anyone};
	}

} // namespace Strata::Server::Session
