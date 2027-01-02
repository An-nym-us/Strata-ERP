// Strata: who a request is for, and the way to the routes under /api/session (log in, log out, who am I, change my
// password, my API keys ...). The routes are in the Session*.cpp files beside this one, the checking itself is src/login's.
#include "server/Session.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "basics/FairTurns.h"
#include "basics/KeptToTheEnd.h"
#include "basics/Values.h"
#include "live/ChangeLog.h"
#include "login/ApiKeys.h"
#include "login/Auth.h"
#include "login/Sessions.h"
#include "server/PersonsShare.h"
#include "server/ServerInput.h"
#include "server/SessionHeaders.h"
#include "server/SessionParts.h"

#include <Strata/Sdk.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Server::Session
{

	Auth::FWho Identify(const FHeaders& In, bool bUse)
	{
		const FSentHeaders Sent(In);
		const std::string Token = Sent.SessionToken();
		if (!Token.empty())
		{
			Auth::FWho Who = Auth::BySession(Token, bUse);
			Who.bJustSaved = Sent.HasJustSaved();
			return Who;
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
		if (Who.Uid == 0)
		{
			return LoginFirst();
		}
		if (Who.bMustChange)
		{
			return ChangeFirst();
		}
		return Who.bMustSetUp ? SetUpFirst() : RefusedForSomebodyElse(In, Who.Uid);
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
		const bool bShort = Given.size() < LongestSecret; // untested (never so; < as <=): a longer one is no key either; this only saves hashing it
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
			FJson const In = ReadBody(Body);
			return In.is_object() ? In : FJson::object();
		}

		// Why a person, or nobody, is not let through to a route; nothing when they are. `Needed`: who may ask it.
		std::optional<FReply> RefusedTo(const Auth::FWho& Who, const std::string& What, FRoute::EWho Needed, bool bSettingUp)
		{
			if (Who.Uid == 0)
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
			if (Who.bKey && Needed == FRoute::EWho::Session)
			{
				return Refuse(403, "an API key cannot change the password, the keys or the agents, nor see where its owner is logged in: log in with the password", "session_required");
			}
			return std::nullopt;
		}

		const FRoutes& Routes()
		{
			static const Core::TKeptToTheEnd<FRoutes> All([]
			{
				FRoutes Made;
				AddLoginRoutes(Made);
				AddPasswordRoutes(Made);
				AddKeyRoutes(Made);
				AddOpenLoginRoutes(Made);
				AddTwoFactorRoutes(Made);
				AddPasskeyRoutes(Made);
				AddAgentRoutes(Made);
				return Made;
			}());
			return *All; // the routes there are, and what answers each
		}

		// Who asks for a route that is not open to anyone, or why they are not let through to it.
		std::optional<FReply> FindWho(FAsked& Asked, const std::string& What, const FRoute& Path, FRoute::EWho Needed, const FHeaders& In)
		{
			Asked.Who = Identify(In);
			std::optional<FReply> Refused = RefusedTo(Asked.Who, What, Needed, Path.bSettingUp);
			if (!Refused && (Asked.Who.Uid != 0))
			{ // a password, companies or keys changed from a tab still showing somebody else would be the new person's (364)
				Refused = RefusedForSomebodyElse(In, Asked.Who.Uid);
			}
			return Refused;
		}

		// Whose turn a request to these routes takes: the person's, or, where nobody has to be logged in, that of the login it
		// came with, which it may end. 0 for one without: a login is slowed down by itself (LoginSlowdown.h).
		Core::FTurnHolder HolderOf(const FAsked& Asked, const FHeaders& In)
		{
			const std::string Token = (Asked.Who.Uid != 0) ? std::string() : Asked.Token();
			return Token.empty() ? PersonsHolder(Asked.Who.Uid, In) : -1 - NumberCutTo<int64_t>(std::hash<std::string>{}(Token) >> 1U);
		}

		// What to use in place of a method a path does not take.
		const char* MethodsTaken(const FRoute& Path) noexcept
		{
			if (Path.Get == nullptr)
			{
				return "use POST";
			}
			return (Path.Post == nullptr) ? "use GET" : "use GET or POST";
		}

		// Answers, and notes that the person asking saved something where that changed something (`bChanges`): the routes work as the
		// system, so that nobody else would know whose change it was.
		FReply AnswerAndNote(FAnswer Does, const FAsked& Asked, bool bChanges)
		{
			FReply Out = RequirePointed(Does)(Asked);
			if (bChanges && Asked.Who.Uid != 0 && Out.Status == 200)
			{
				Live::Changes().NoteSaver(Asked.Who.Uid);
			}
			return Out;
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
			What += (What.empty() ? "" : "/") + Parts.at(Index);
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
		const bool bGet = Method == "GET";
		const bool bPost = Method == "POST";
		const FAnswer Posted = bPost ? Path.Post : nullptr;
		const FAnswer Does = bGet ? Path.Get : Posted;
		if (Does == nullptr)
		{
			return Refuse(405, MethodsTaken(Path));
		}
		if (Body.size() > MostBody)
		{ // FEdge refuses it before it has come
			return Refuse(413, TooLargeBody);
		}
		FAsked Asked(FJson::object(), In);
		const FRoute::EWho Who = bGet ? Path.WhoGets : Path.Who;
		const bool bAnyone = Who == FRoute::EWho::Anyone;
		if (std::optional<FReply> Refused = bAnyone ? std::nullopt : FindWho(Asked, What, Path, Who, In))
		{
			return std::move(*Refused);
		}
		// review: these are not counted with what the person does otherwise, and what they wait for (a row another request of
		// theirs holds) they wait for with a connection taken: so only a few of them get that far.
		const Core::FTurnHolder Holder = HolderOf(Asked, In);
		bool bWaited = false;
		const FHeldTurn Turn = (Holder.Number != 0) ? TakeTurn(SessionTurns(), Holder, EWhenFull::Wait, &bWaited) : nullptr;
		if ((Holder.Number != 0) && !Turn)
		{
			return Busy();
		}
		if (!bAnyone)
		{
			if (std::optional<FReply> Refused = bWaited ? FindWho(Asked, What, Path, Who, In) : std::nullopt)
			{ // their login ended while they waited
				return std::move(*Refused);
			}
			Asked.bManages = Strata::FEnv(Host::NewEnvAs(Asked.Who.Uid).get()).HasGroup("base.group_erp_manager"); // nothing stays open while a wrong password is waited out
		}
		// Now that it is their turn: all that one person sends at once would otherwise be read beside each other (840).
		// untested: read sooner it is answered the same, and its memory only taken sooner
		Asked.Given = bPost ? BodyOf(Body) : FJson::object();
		return AnswerAndNote(Does, Asked, bPost && !Path.bPostOnlyReads);
	}
} // namespace Strata::Server::Session
