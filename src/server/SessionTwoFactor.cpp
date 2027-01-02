// Two-factor login, as its owner and whoever manages users see and change it: /api/session/twofactor.
#include "Strata/Host.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "login/Auth.h"
#include "login/TwoFactor.h"
#include "server/SessionParts.h"

#include <optional>
#include <string>
#include <utility>

#include <Strata/Sdk.h>

namespace Strata::Server::Session
{

	namespace
	{

		// A user's two-factor login as it stands, for themselves or whoever manages users. Who did
		// something to it is named where the one asking may know that person.
		FReply TwoFactorOf(st_id Uid, const FAsked& Asked)
		{
			const Auth::TwoFactor::FState State = Auth::TwoFactor::StateOf(Uid);
			const Host::FEnvPtr Handle = Host::NewEnvAs(Asked.Who.Uid);
			const FRecordset Users = Strata::FEnv(Handle.get())["res.users"];
			FJson Lately = FJson::array();
			for (const Auth::TwoFactor::FEvent& One : State.Lately)
			{
				const bool bNamed = (One.By != 0) && One.By != Uid && Base::SearchCount(Users, FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = FValue(One.By)}}) > 0;
				Lately.push_back({{"what", One.What}, {"when", FDatetimeValue{One.When}.ToString()}, {"own", One.By == Uid}, {"by", bNamed ? FJson(std::string(Base::DisplayName(Users.Browse({One.By})))) : FJson()}, {"at_server", One.By == 0}});
			}
			return Answer({{"on", State.bOn}, {"required", State.bRequired}, {"codes_left", State.CodesLeft}, {"lately", std::move(Lately)}});
		}

		// POST /api/session/twofactor/begin, for whoever is logged in, with their password again: a new secret for their phone's
		// app, which counts once a code from it is confirmed.
		FReply BeginTwoFactor(const FAsked& Asked)
		{
			const Auth::TwoFactor::FSetUp Made = Auth::TwoFactor::Begin(Asked.By(), TextOf(Asked.Given, "password"));
			const std::optional<FReply> Refused = RefusedFor(Made.Result);
			return Refused ? *Refused : Answer({{"secret", Made.Secret}});
		}

		// The codes to write down, said this once.
		FReply CodesOf(const Auth::TwoFactor::FSetUp& Made)
		{
			const std::optional<FReply> Refused = RefusedFor(Made.Result);
			return Refused ? *Refused : Answer({{"codes", Made.Codes}});
		}

		// POST /api/session/twofactor/confirm, for whoever is logged in: switches two-factor login on with a code from the
		// secret just begun, and answers the backup codes, said this once.
		FReply ConfirmTwoFactor(const FAsked& Asked)
		{
			return CodesOf(Auth::TwoFactor::Confirm(Asked.Who.Uid, Asked.Token(), TextOf(Asked.Given, "code")));
		}

		// New backup codes in place of the old; with two-factor login off there are none to make, and it says so (F20).
		FReply NewCodes(const FAsked& Asked)
		{
			const Auth::TwoFactor::FSetUp Made = Auth::TwoFactor::NewCodes(Asked.By(), TextOf(Asked.Given, "password"));
			if (Made.Result == Auth::EResult::Ok && Made.Codes.empty())
			{
				return Refuse(409, "two-factor login is off: there are no backup codes to make anew");
			}
			return CodesOf(Made);
		}

		// Switches it off: one's own, or with an id another's, for someone whose phone is lost.
		FReply EndTwoFactor(const FAsked& Asked)
		{
			const st_id Whose = IdOf(Asked.Given).value_or(Asked.Who.Uid);
			if (Whose != Asked.Who.Uid && !Asked.bManages)
			{
				return Refuse(403, "only someone who manages users (Access Rights) switches another user's two-factor login off");
			}
			const std::optional<FReply> Refused = RefusedFor(Auth::TwoFactor::TurnOff(Asked.By(), TextOf(Asked.Given, "password"), Whose), "the password is wrong", Auth::NoSuchUser);
			return Refused ? *Refused : Answer(FJson::object());
		}

		// GET /api/session/twofactor, for whoever is logged in, also before setting it up: whether their two-factor login is on
		// or required, the backup codes left, and what was done to it lately.
		FReply OwnTwoFactor(const FAsked& Asked)
		{
			return TwoFactorOf(Asked.Who.Uid, Asked);
		}

		// POST /api/session/twofactor/of, for who manages users (Access Rights): the same of the user {"id"} names.
		FReply TwoFactorOfAnother(const FAsked& Asked)
		{
			return OfAnother(Asked, [&](st_id Uid)
			{ return TwoFactorOf(Uid, Asked); });
		}

	} // namespace

	void AddTwoFactorRoutes(FRoutes& Routes)
	{
		Routes["twofactor"] = {.Get = OwnTwoFactor, .Post = nullptr, .Who = FRoute::EWho::Session, .WhoGets = FRoute::EWho::Session, .bSettingUp = true};
		Routes["twofactor/begin"] = {.Get = nullptr, .Post = BeginTwoFactor, .Who = FRoute::EWho::Session, .WhoGets = FRoute::EWho::Session, .bSettingUp = true};
		Routes["twofactor/confirm"] = {.Get = nullptr, .Post = ConfirmTwoFactor, .Who = FRoute::EWho::Session, .WhoGets = FRoute::EWho::Session, .bSettingUp = true};
		Routes["twofactor/codes"] = {.Get = nullptr, .Post = NewCodes};
		Routes["twofactor/off"] = {.Get = nullptr, .Post = EndTwoFactor};
		Routes["twofactor/of"] = {.Get = nullptr, .Post = TwoFactorOfAnother, .bPostOnlyReads = true};
	}

} // namespace Strata::Server::Session
