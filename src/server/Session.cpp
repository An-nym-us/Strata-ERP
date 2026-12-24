// Strata: who a request is for, and the way to the routes under /api/session (log in, log out, who am I, change my
// password, my API keys ...). The routes are in the Session*.cpp files beside this one, the checking itself is src/login's.
#include "server/Session.h"
#include "Strata/Host.h"
#include "basics/OutsideJson.h"
#include "basics/Values.h"
#include "login/ApiKeys.h"
#include "login/Sessions.h"
#include "server/BodyMemory.h"
#include "server/SessionParts.h"

#include <Strata/Sdk.h>

#include <optional>

namespace Strata::Server::Session
{

	Auth::FWho Identify(const FHeaders& In, bool bUse)
	{
		const std::string Token = FSentHeaders(In).SessionToken();
		if (!Token.empty())
		{
			return Auth::BySession(Token, bUse);
		}
		const std::string Key = BearerOf(In);
		return Key.empty() ? Auth::FWho() : Auth::ByKey(Key);
	}

	bool IsAskedByItself(const FHeaders& In)
	{
		return FSentHeaders(In).Of("asked-by-itself") == "1";
	}

	std::optional<FReply> RefusedBeforeAnything(const Core::Auth::FWho& Who, const FHeaders& In)
	{
		if (!Who.Uid || Who.bMustChange || Who.bMustSetUp)
		{
			return !Who.Uid ? LoginFirst() : Who.bMustChange ? ChangeFirst()
			                                                 : SetUpFirst();
		}
		return RefusedForSomebodyElse(In, Who.Uid);
	}

	std::optional<FReply> RefusedForSomebodyElse(const FHeaders& In, st_id Uid)
	{
		const std::string Meant = FSentHeaders(In).Of("asked-for-user");
		if (!Meant.empty() && Meant != std::to_string(Uid))
		{
			return Refuse(409, "this page was showing somebody else, and another person has logged in in this browser since: it loads again as them, and nothing was done", "user_changed");
		}
		return std::nullopt;
	}

	std::string BearerOf(const FHeaders& In)
	{
		const std::string Given = FSentHeaders(In).Of("authorization");
		const bool bShort = Given.size() < LongestSecret; // untested: a longer one is no key either; this only saves hashing it
		return bShort && Core::Lower(Given.substr(0, 7)) == "bearer " ? Given.substr(7) : std::string();
	}

	void Renew(FReply& Out, const Auth::FWho& Who, const FHeaders& In)
	{
		RenewCookie(Out, Who, FSentHeaders(In));
	}

	FReply LoginFirst()
	{
		return Refuse(401, "log in first: POST /api/session/login with a login and a password, or send an API key as 'Authorization: Bearer <key>'", "login_required");
	}

	FReply ChangeFirst()
	{
		return Refuse(403, "choose a new password first: POST /api/session/password with {\"new\": ...}", "password_change_required");
	}

	FReply SetUpFirst()
	{
		return Refuse(403, "set up two-factor login first: POST /api/session/twofactor/begin with {\"password\": ...}", "two_factor_required");
	}

	namespace
	{

		// The body as JSON; an empty object when it is not JSON (the routes then find nothing in it).
		FJson BodyOf(const std::string& Body)
		{
			if (Core::NestedDeeperThan(Body, 8))
			{
				return FJson::object();
			}
			FJson In = Core::ReadOutsideJson(Body);
			return In.is_object() ? In : FJson::object();
		}

		// Why a person, or nobody, is not let through to a route; nothing when they are. `Needed`: who may ask it.
		std::optional<FReply> RefusedTo(const Auth::FWho& Who, const std::string& What, FRoute::EWho Needed, bool bSettingUp)
		{
			if (!Who.Uid)
			{
				return LoginFirst();
			}
			if (Who.bMustChange && !What.empty() && What != "password")
			{ // one gate for every route here, so a new one cannot be forgotten
				return ChangeFirst();
			}
			if (Who.bMustSetUp && !Who.bMustChange && !bSettingUp)
			{
				return SetUpFirst();
			}
			if (Who.bKey && Needed == FRoute::Session)
			{
				return Refuse(403, "an API key cannot change the password, the keys or the agents, nor see where its owner is logged in: log in with the password", "session_required");
			}
			return std::nullopt;
		}

		const FRoutes& Routes()
		{
			static const FRoutes All = []
			{
				FRoutes Made;
				for (const auto Add : {AddLoginRoutes, AddPasswordRoutes, AddKeyRoutes, AddOpenLoginRoutes, AddTwoFactorRoutes, AddPasskeyRoutes, AddAgentRoutes})
				{
					Add(Made);
				}
				return Made;
			}();
			return All;
		}

	} // namespace

	std::vector<std::string> Known()
	{
		std::vector<std::string> Out;
		for (const auto& [Path, Each] : Routes())
		{
			Out.push_back(Path);
		}
		return Out;
	}

	FReply Route(const std::string& Method, const std::vector<std::string>& Parts, const std::string& Body, const FHeaders& In)
	{
		std::string What;
		for (size_t Index = 2; Index < Parts.size(); ++Index)
		{
			What += (What.empty() ? "" : "/") + Parts[Index];
		}
		const auto Found = Routes().find(What);
		if (Found == Routes().end())
		{
			std::string All;
			for (const std::string& Each : Known())
			{
				All += (All.empty() || Each.empty() ? "" : ", ") + Each;
			}
			return Refuse(404, "under /api/session there are: " + All);
		}
		const FRoute& Path = Found->second;
		const bool bGet = Method == "GET", bPost = Method == "POST";
		const FAnswer Does = bGet ? Path.Get : bPost ? Path.Post
		                                             : nullptr;
		if (!Does)
		{
			return Refuse(405, !Path.Get ? "use POST" : !Path.Post ? "use GET"
			                                                       : "use GET or POST");
		}
		if (Body.size() > SmallBody)
		{ // FEdge refuses it before it has come
			return Refuse(413, TooLargeBody);
		}
		FAsked Asked{{}, FJson::object(), FSentHeaders(In)};
		const FRoute::EWho Who = bGet ? Path.WhoGets : Path.Who;
		if (Who != FRoute::Anyone)
		{
			Asked.Who = Identify(In);
			std::optional<FReply> Refused = RefusedTo(Asked.Who, What, Who, Path.bSettingUp);
			if (!Refused && Asked.Who.Uid)
			{ // a password, companies or keys changed from a tab still showing somebody else would be the new person's (364)
				Refused = RefusedForSomebodyElse(In, Asked.Who.Uid);
			}
			if (Refused)
			{
				return *Refused;
			}
			Asked.bManages = Strata::FEnv(Host::NewEnvAs(Asked.Who.Uid).get()).HasGroup("base.group_erp_manager"); // nothing stays open while a wrong password is waited out
		}
		if (bPost)
		{ // only now: nothing is made of what somebody sent who may not ask this
			Asked.Given = BodyOf(Body);
		}
		return Does(Asked);
	}
} // namespace Strata::Server::Session
