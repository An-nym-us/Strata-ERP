// The AI agents of a person (Agents.h): /api/session/agents. What they connect with is in ServerMcp.cpp.
#include "Strata/Host.h"
#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "access/Access.h"
#include "basics/OutsideJson.h"
#include "basics/Values.h"
#include "login/Agents.h"
#include "login/Auth.h"
#include "models/ModelClass.h"
#include "models/Registry.h"
#include "records/Environment.h"
#include "server/SessionParts.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Server::Session
{

	namespace
	{

		FJson AgentsJson(st_id Uid)
		{
			FJson Out = FJson::array();
			for (const Auth::Agents::FAgent& One : Auth::Agents::Of(Uid))
			{
				FJson Apps = FJson::array();
				for (const Auth::Agents::FTick& Tick : One.Ticks)
				{
					Apps.push_back({{"app", Tick.App}, {"look", Tick.bLook}, {"change", Tick.bChange}, {"delete", Tick.bDelete}});
				}
				Out.push_back({{"id", One.Id}, {"name", One.Name}, {"create_date", MomentJson(One.Made)}, {"expiration_date", MomentJson(One.Expires)}, {"last_used", MomentJson(One.Used)}, {"stopped", MomentJson(One.Stopped)}, {"apps", std::move(Apps)}});
			}
			return Out;
		}

		// One's own agents, and the apps there are to tick for one.
		FReply OwnAgents(const FAsked& Asked)
		{
			FJson Apps = FJson::array();
			for (const auto& [App, Holds] : Auth::Agents::AppsFor(Asked.Who.Uid))
			{
				Apps.push_back({{"app", App}, {"holds", Holds}});
			}
			return Answer({{"agents", AgentsJson(Asked.Who.Uid)}, {"apps", std::move(Apps)}});
		}

		// What was ticked: [{"app": "sale", "look": true, "change": true, "delete": false}, ...]. `Why` says what is wrong with it.
		std::vector<Auth::Agents::FTick> TicksOf(const FAsked& Asked, std::string& Why)
		{
			const FJson Given = Asked.Given.value("apps", FJson::array());
			const std::map<std::string, std::vector<std::string>> There = Auth::Agents::AppsFor(Asked.Who.Uid);
			std::vector<Auth::Agents::FTick> Out;
			for (const FJson& One : Given.is_array() ? Given : FJson::array())
			{
				const auto Ticked = [&](const char* Name)
				{ return One.is_object() && One.value(Name, FJson()) == true; };
				const Auth::Agents::FTick Tick{.App = One.is_object() ? TextOf(One, "app") : std::string(), .bLook = Ticked("look"), .bChange = Ticked("change"), .bDelete = Ticked("delete")};
				const bool bTwice = std::ranges::any_of(Out, [&](const Auth::Agents::FTick& Before) noexcept
				{ return Before.App == Tick.App; });
				if (bTwice || (!There.contains(Tick.App)))
				{
					Why = "\"apps\" names each app once, of those GET /api/session/agents lists";
				}
				else if (!Tick.bLook)
				{
					Why = "an agent may at least look at what is ticked for it: \"look\" is true, or the app is left out";
				}
				Out.push_back(Tick);
			}
			Why = Out.empty() ? R"(say what it may touch: {"apps": [{"app": "sale", "look": true}]})" : Why;
			return Out;
		}

		// POST /api/session/agents, for whoever is logged in, with their password again: makes an AI agent of their own that
		// may touch the apps ticked, and answers its key, shown this once.
		FReply MakeAgent(const FAsked& Asked)
		{
			const std::string Name = TextOf(Asked.Given, "name");
			const std::optional<int64_t> Until = UntilOf(Asked.Given);
			std::string Why;
			const std::vector<Auth::Agents::FTick> Ticks = TicksOf(Asked, Why);
			if (Name.empty())
			{
				return Refuse(422, "give the agent a name, to know it by later");
			}
			if (!Until || !Why.empty())
			{
				return Refuse(422, !Until ? NoMoment : Why);
			}
			const Auth::Agents::FMade Made = Auth::Agents::Make(Asked.By(), TextOf(Asked.Given, "password"), Name, *Until, Ticks);
			if (Made.Result == Auth::EResult::Refused)
			{
				return Refuse(422, "you have " + std::to_string(Auth::Agents::MostAgents) + " agents running: stop one first", "too_many_agents");
			}
			const std::optional<FReply> Refused = RefusedFor(Made.Result);
			return Refused ? *Refused : Answer({{"id", Made.Id}, {"key", Made.Key}}); // shown this once
		}

		// POST /api/session/agents/of, for who manages users (Access Rights): the AI agents of the user {"id"} names.
		FReply AgentsOfAnother(const FAsked& Asked)
		{
			return OfAnother(Asked, [](st_id Uid)
			{ return Answer({{"agents", AgentsJson(Uid)}}); });
		}

		// What a request about one agent names, or the refusal when it names none or does not find it.
		FReply AboutAgent(const FAsked& Asked, const std::function<std::optional<FReply>(st_id)>& Answering)
		{
			const std::optional<st_id> Which = IdOf(Asked.Given);
			return Which ? Answering(*Which).value_or(Refuse(404, "there is no such agent of yours")) : Refuse(422, "say which agent: {\"id\": <number>}");
		}

		// POST /api/session/agents/change, for whoever is logged in, with their password again: changes which apps an agent of
		// theirs may look at, change or delete in.
		FReply ChangeAgent(const FAsked& Asked)
		{
			return AboutAgent(Asked, [&](st_id Which) -> std::optional<FReply>
			{
				std::string Why;
				const std::vector<Auth::Agents::FTick> Ticks = TicksOf(Asked, Why);
				if (!Why.empty())
				{
					return Refuse(422, Why);
				}
				const Auth::EResult Result = Auth::Agents::Change(Asked.By(), TextOf(Asked.Given, "password"), Which, Ticks);
				if (Result == Auth::EResult::Refused)
				{
					return std::nullopt;
				}
				const std::optional<FReply> Refused = RefusedFor(Result);
				return Refused ? *Refused : Answer(FJson::object());
			});
		}

		// No password is asked: stopping takes nothing but the agent away, and must be quick.
		FReply StopAgent(const FAsked& Asked)
		{
			return AboutAgent(Asked, [&](st_id Which)
			{ return Auth::Agents::Stop(Asked.Who.Uid, Which, Asked.bManages) ? std::optional(Answer(FJson::object())) : std::nullopt; });
		}

		// What a model is called to somebody, where it is there for them.
		FJson NameOfModel(Core::FEnv* Env, const std::string& Name)
		{
			const st_name Known = Core::FindPermanentName(Name);
			const Core::FModelClass* const Model = (Known != 0U) ? Env->ModelRegistry->Get(Known) : nullptr;
			return (Model != nullptr) && Core::KnowsModel(Env, Model) ? FJson(Core::DeclaredText(Model, "model", Model->Description)) : FJson();
		}

		// What an agent of one's own did.
		FReply DeedsOfAgent(const FAsked& Asked)
		{
			return AboutAgent(Asked, [&](st_id Which) -> std::optional<FReply>
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(Asked.Who.Uid);
				Core::FEnv* const Env = Core::Owner(Handle.get());
				FJson Out = FJson::array();
				const int64_t Before = Core::WholeNumberIn(Asked.Given.value("before", FJson(0))).value_or(0);
				for (const Auth::Agents::FDeed& One : Auth::Agents::DeedsOf(Asked.Who.Uid, Which, Before))
				{
					// An agent may ask for anything: its person is not told that it is there. What it changed they know, also
					// of an app that is gone.
					const FJson Name = NameOfModel(Env, One.Model);
					const bool bHidden = Name.is_null() && (One.bRefused || One.Ids.empty());
					Out.push_back({{"id", One.Id}, {"when", MomentJson(One.At)}, {"tool", One.Tool}, {"model", bHidden ? "" : One.Model}, {"name", Name}, {"ids", One.Ids}, {"fields", One.Fields}, {"records", One.Records}, {"times", One.Times}, {"refused", One.bRefused}});
				}
				return Answer(Out);
			});
		}

	} // namespace

	void AddAgentRoutes(FRoutes& Routes)
	{
		Routes["agents"] = {.Get = OwnAgents, .Post = MakeAgent};
		Routes["agents/change"] = {.Get = nullptr, .Post = ChangeAgent};
		Routes["agents/stop"] = {.Get = nullptr, .Post = StopAgent};
		Routes["agents/did"] = {.Get = nullptr, .Post = DeedsOfAgent, .bPostOnlyReads = true};
		Routes["agents/of"] = {.Get = nullptr, .Post = AgentsOfAnother, .bPostOnlyReads = true};
	}

} // namespace Strata::Server::Session
