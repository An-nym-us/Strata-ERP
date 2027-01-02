// What the routes under /api/session share (SessionParts.h).
#include "server/SessionParts.h"
#include "Strata/Server.h"
#include "basics/OutsideJson.h"
#include "login/Auth.h"
#include "server/Session.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>

#include <Strata/Sdk.h>

namespace Strata::Server::Session
{

	FReply Answer(const FJson& Json, int Status)
	{
		FReply Out;
		Out.Status = Status;
		Out.Body = Json.dump();
		return Out;
	}

	FReply Refuse(int Status, const std::string& Message, const char* Code)
	{
		FJson Error = FJson::object();
		Error["message"] = Message;
		if (Code != nullptr)
		{
			Error["code"] = Code;
		}
		FJson Json = FJson::object();
		Json["error"] = std::move(Error);
		return Answer(Json, Status);
	}

	FReply Busy()
	{
		FReply Out = Refuse(503, "too many attempts are waiting: try again in a moment", "busy");
		Out.Headers.emplace_back("Retry-After", "1");
		return Out;
	}

	std::string TextOf(const FJson& In, const char* Name, size_t Longest)
	{
		if (!In.contains(Name) || !In[Name].is_string())
		{
			return {};
		}
		const auto& Text = In[Name].get_ref<const std::string&>();
		return Text.size() > Longest ? std::string() : Text;
	}

	std::optional<st_id> IdOf(const FJson& Given)
	{
		return Given.contains("id") ? Core::WholeNumberIn(Given["id"]) : std::nullopt;
	}

	std::optional<int64_t> UntilOf(const FJson& Given)
	{
		FDatetimeValue Expires{0};
		const std::string Until = TextOf(Given, "expiration");
		// untested (>= as >): whether a key that expires this very microsecond is made; it is no one's either way
		const bool bGood = Until.empty() || (FDatetimeValue::Parse(Until, Expires) && Expires.Micros >= FDatetimeValue::Now().Micros);
		return bGood ? std::optional(Expires.Micros) : std::nullopt;
	}

	std::optional<FReply> RefusedFor(Auth::EResult Result, const char* Wrong, const std::string& Why)
	{
		if (Result == Auth::EResult::Ok)
		{
			return std::nullopt;
		}
		if (Result == Auth::EResult::Busy)
		{
			return Busy();
		}
		if (Result == Auth::EResult::CodeWrong)
		{
			return Refuse(422, "that is not the code your phone shows now", "wrong_code");
		}
		if (Result == Auth::EResult::BeginAgain)
		{
			return Refuse(422, "begin again: nothing waits for a code, or it took too long, or too many were wrong", "begin_again");
		}
		if (Result == Auth::EResult::LoggedOut)
		{
			return LoginFirst();
		}
		if (Result == Auth::EResult::NotAllowed)
		{
			return Refuse(403, "only someone who manages users (Access Rights) does this for another user");
		}
		return Result == Auth::EResult::Refused ? Refuse(422, Why, "weak_password") : Refuse(422, Wrong, "wrong_password");
	}

	FJson MomentJson(int64_t Micros)
	{
		return (Micros != 0) ? FJson(FDatetimeValue{Micros}.ToString()) : FJson();
	}

	FReply OfAnother(const FAsked& Asked, const std::function<FReply(st_id)>& Show)
	{
		if (!Asked.bManages)
		{
			return Refuse(403, "only someone who manages users (Access Rights) sees another user's keys and logins");
		}
		const std::optional<st_id> Whose = IdOf(Asked.Given);
		if (!Whose)
		{
			return Refuse(422, "say whose: {\"id\": <the user's id>}");
		}
		return Show(Auth::MaySeeUser(Asked.Who.Uid, *Whose) ? *Whose : 0); // a user hidden from them has what nobody has
	}

} // namespace Strata::Server::Session
