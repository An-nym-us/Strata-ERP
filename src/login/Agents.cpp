// AI agents: their keys, what their person lets them touch, stopping them, and the list of what they did. Who asks for
// what over the wire is in SessionAgents.cpp (the person) and ServerMcp.cpp (the agent).
#include "login/Agents.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "access/Access.h"
#include "access/AgentLimits.h"
#include "basics/Crypto.h"
#include "login/Auth.h"
#include "login/AuthParts.h"
#include "models/ModelClass.h"
#include "records/Environment.h"
#include "records/SavedWork.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core::Auth::Agents
{
	namespace
	{
		constexpr std::string_view KeyStart = "agent_"; // so that a key found lying about says what it is
		constexpr size_t IndexLength = 8;               // of the random part: to find the row by
		constexpr uint32_t MostDeeds = 200;             // shown at once

		int64_t MomentOf(const FRecordset& Record, const char* Field)
		{
			const FValue Moment = Record.Get(Field);
			return Moment.IsNull() ? 0 : Moment.AsDatetime().Micros;
		}

		bool IsRunning(const FRecordset& Agent)
		{
			const int64_t Expires = MomentOf(Agent, "expiration_date");
			// untested (> as >=): to the microsecond
			return MomentOf(Agent, "stopped") == 0 && (Expires == 0 || Expires > FDatetimeValue::Now().Micros);
		}

		void KeepTicks(const Strata::FEnv& System, st_id Agent, const std::vector<FTick>& Ticks)
		{
			const FRecordset Row = System["res.users.agent"].Browse({Agent});
			Base::Unlink(Row.Related("app_ids"));
			const auto There = AppsFor(Row.Related("user_id").Id());
			for (const FTick& One : Ticks)
			{
				if (There.contains(One.App)) // the app may have been uninstalled while the password was waited for
				{
					MakeKeyRow(System, "res.users.agent.app", System.Vals({{"agent_id", FValue::Ref(Agent)}, {"app", One.App}, {"may_look", One.bLook}, {"may_change", One.bChange}, {"may_delete", One.bDelete}}));
				}
			}
		}

		std::vector<FTick> TicksOf(const FRecordset& Agent)
		{
			const FRecordset Rows = Agent.Related("app_ids");
			std::vector<FTick> Out;
			Out.reserve(Rows.Num());
			for (uint32_t Index = 0; Index < Rows.Num(); ++Index)
			{
				Out.push_back({.App = std::string(Rows[Index].Get("app").AsStr()), .bLook = Rows[Index].Get("may_look").AsBool(), .bChange = Rows[Index].Get("may_change").AsBool(), .bDelete = Rows[Index].Get("may_delete").AsBool()});
			}
			return Out;
		}

		std::shared_ptr<const FAgentLimits> LimitsOf(const FRecordset& Agent)
		{
			const auto Out = std::make_shared<FAgentLimits>();
			Out->Agent = Agent.Id();
			for (const FTick& One : TicksOf(Agent))
			{ // what it may not look at it may not change either
				const uint32_t Change = One.bChange ? uint32_t{ST_PERM_WRITE} | uint32_t{ST_PERM_CREATE} : 0U;
				const uint32_t Delete = One.bDelete ? uint32_t{ST_PERM_UNLINK} : 0U;
				Out->Apps[One.App] = One.bLook ? uint32_t{ST_PERM_READ} | Change | Delete : 0U;
			}
			return Out;
		}

		void LockAgent(const Strata::FEnv& System, st_id Agent)
		{
			// access: the system's own lookup, and nothing is read by it
			Core::Owner(System.Raw())->Store().LockRow("res_users_agent", Agent);
		}

		// The rows of what was done, the latest first.
		FRecordset DeedRows(const Strata::FEnv& System, const FDomain& Which, uint32_t Most)
		{
			return Base::Search(System["res.users.agent.deed"], FDomain(Which).OrderBy("write_date desc, id desc").Limit(Most));
		}

		// `bChanged`: something was changed by it.
		void Write(const Strata::FEnv& System, st_id Agent, const FDeed& Deed, bool bChanged)
		{
			Base::Create(System["res.users.agent.deed"], System.Vals({{"agent_id", FValue::Ref(Agent)}, {"tool", Deed.Tool}, {"model", Deed.Model.empty() ? FValue() : FValue(Deed.Model)}, {"record_ids", Deed.Ids}, {"fields", Deed.Fields}, {"records", Deed.Records}, {"refused", Deed.bRefused}, {"changed", bChanged}}));
		}

		// Counts a look or a refusal on the line of today's like it. What the two do not share is left out of it.
		void CountOnto(const FRecordset& Line, const FDeed& Deed)
		{
			const auto Shared = [&](const char* Field, const std::string& Text)
			{ return Line.Get(Field).AsStr() == Text ? Text : std::string(); };
			const std::string Ids = Shared("record_ids", Deed.Ids);
			const std::string Fields = Shared("fields", Deed.Fields);
			Base::Write(Line, Line.Env().Vals({{"times", Line.Get("times").AsInt() + 1}, {"records", Line.Get("records").AsInt() + Deed.Records}, {"record_ids", Ids}, {"fields", Fields}}));
		}

		void RequireRunning(const FRecordset& Agent, const FAgentLimits& Limits)
		{
			// untested (without "Agent.IsEmpty()"): an agent goes only with its person
			if (Agent.IsEmpty() || !IsRunning(Agent) || LimitsOf(Agent)->Apps != Limits.Apps)
			{
				throw FAccessError("this agent was stopped, or may touch other things now: nothing of this was done");
			}
		}

		// What the store has of an agent, which nobody changes before `System` has saved what it does.
		FRecordset KeptAgent(const Strata::FEnv& System, const FSystem& Now, st_id Agent)
		{
			LockAgent(System, Agent);
			return Now.Env["res.users.agent"].Browse({Agent}).Exists();
		}
	} // namespace

	FMade Make(const FAsker& By, std::string_view Password, std::string_view Name, int64_t Expires, const std::vector<FTick>& Ticks)
	{
		FMade Out;
		bool bRoom = false;
		Out.Result = WithOwnPassword(By, Password, [&](Strata::FEnv& System, const FRecordset&)
		{
			const FDomain Endless{{.Field = "expiration_date", .OperatorCode = ST_EQ, .Value = FValue()}};
			const FDomain ToCome{{.Field = "expiration_date", .OperatorCode = ST_GT, .Value = FValue(FDatetimeValue::Now())}};
			bRoom = Base::SearchCount(System["res.users.agent"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(By.Uid)}, {.Field = "stopped", .OperatorCode = ST_EQ, .Value = FValue()}} && (Endless || ToCome)) < int64_t{MostAgents};
			if (!bRoom)
			{
				return;
			}
			// As long as an API key: its plain SHA-256 cannot be guessed back.
			const std::string Random = Crypto::Hex(Crypto::RandomBytes(20));
			Out.Key = std::string(KeyStart) + Random;
			Out.Id = MakeKeyRow(System, "res.users.agent", System.Vals({{"name", Name}, {"user_id", FValue::Ref(By.Uid)}, {"index", std::string_view(Random).substr(0, IndexLength)}, {"key_hash", Crypto::Sha256Hex(Out.Key)}, {"expiration_date", Expires ? FValue(FDatetimeValue{Expires}) : FValue()}})).Id();
			KeepTicks(System, Out.Id, Ticks);
			Note(System, By.Uid, "agent_made", By.Uid);
			System.Commit();
		});
		Out.Result = Out.Result == EResult::Ok && !bRoom ? EResult::Refused : Out.Result;
		return Out;
	}

	EResult Change(const FAsker& By, std::string_view Password, st_id AgentId, const std::vector<FTick>& Ticks)
	{
		bool bFound = false;
		const EResult Result = WithOwnPassword(By, Password, [&](Strata::FEnv& System, const FRecordset&)
		{
			const FSystem Now;
			const FRecordset Agent = KeptAgent(System, Now, AgentId);
			bFound = !Agent.IsEmpty() && Agent.Related("user_id").Id() == By.Uid && IsRunning(Agent); // none: as another's
			if (bFound)
			{
				KeepTicks(System, AgentId, Ticks);
				Note(System, By.Uid, "agent_changed", By.Uid);
				System.Commit();
			}
		});
		return Result == EResult::Ok && !bFound ? EResult::Refused : Result;
	}

	bool Stop(st_id ByUid, st_id AgentId, bool bAny)
	{
		FSystem const SystemLogin;
		const FRecordset Agent = KeptAgent(SystemLogin.Env, SystemLogin, AgentId); // what it was doing is saved by now, or never
		const st_id Whose = Agent.IsEmpty() ? 0 : Agent.Related("user_id").Id();
		if ((Whose == 0) || !MayTakeFrom(SystemLogin.Env, ByUid, Whose, bAny))
		{
			return false;
		}
		if (MomentOf(Agent, "stopped") == 0)
		{
			ChangeKeyRows(Agent, SystemLogin.Env.Vals({{"stopped", FValue(FDatetimeValue::Now())}}));
			Note(SystemLogin.Env, Whose, "agent_stopped", ByUid);
			SystemLogin.Env.Commit();
		}
		return true;
	}

	std::map<std::string, std::vector<std::string>> AppsFor(st_id Uid)
	{
		const Host::FEnvPtr Handle = Host::NewEnvAs(Uid);
		FEnv* const Env = Core::Owner(Handle.get());
		std::map<std::string, std::vector<std::string>> Out;
		for (const auto& Model : Env->ModelRegistry->AllModels())
		{
			const std::string& App = AppOf(Model.get());
			if (!Model->bAbstract && !Model->bTransient && (Model->ThroughLink() == nullptr) && (AgentMay({.Agent = 0, .Apps = {{App, ST_PERM_ALL}}}, Model.get()) != 0U) && KnowsModel(Env, Model.get()))
			{
				Out[App].push_back(DeclaredText(Model.get(), "model", Model->Description));
			}
		}
		return Out;
	}

	std::vector<FAgent> Of(st_id Uid)
	{
		const FSystem SystemLogin;
		const FRecordset Rows = Base::Search(SystemLogin.Env["res.users.agent"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Uid)}}.OrderBy("id desc"));
		std::vector<FAgent> Out;
		for (uint32_t Index = 0; Index < Rows.Num(); ++Index)
		{
			const FRecordset One = Rows[Index];
			const FRecordset Last = DeedRows(SystemLogin.Env, {{.Field = "agent_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(One.Id())}}, 1);
			Out.push_back({.Id = One.Id(), .Name = std::string(One.Get("name").AsStr()), .Made = MomentOf(One, "create_date"), .Expires = MomentOf(One, "expiration_date"), .Used = Last.IsEmpty() ? 0 : MomentOf(Last, "write_date"), .Stopped = MomentOf(One, "stopped"), .Ticks = TicksOf(One)});
		}
		std::ranges::stable_partition(Out, [](const FAgent& One) noexcept
		{ return One.Stopped == 0; });
		return Out;
	}

	std::vector<FDeed> DeedsOf(st_id Uid, st_id AgentId, st_id Before)
	{
		const FSystem SystemLogin;
		std::map<std::pair<int64_t, st_id>, FDeed, std::greater<>> NewestFirst;
		for (const bool bChanged : {true, false})
		{
			FDomain Which{{.Field = "agent_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(AgentId)}, {.Field = "agent_id.user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Uid)}, {.Field = "changed", .OperatorCode = ST_EQ, .Value = bChanged}};
			if (Before != 0)
			{
				Which = Which && FDomain{{.Field = "id", .OperatorCode = ST_LT, .Value = Before}, {.Field = "changed", .OperatorCode = ST_EQ, .Value = true}};
			}
			const FRecordset Rows = DeedRows(SystemLogin.Env, Which, MostDeeds);
			for (uint32_t Index = 0; Index < Rows.Num(); ++Index)
			{
				const FRecordset One = Rows[Index];
				const auto Text = [&](const char* Field)
				{ return std::string(One.Get(Field).AsStr()); };
				const int64_t At = MomentOf(One, "write_date");
				NewestFirst.emplace(std::pair(At, One.Id()), FDeed{.Tool = Text("tool"), .Model = Text("model"), .Ids = Text("record_ids"), .Fields = Text("fields"), .Records = One.Get("records").AsInt(), .Times = One.Get("times").AsInt(), .bRefused = One.Get("refused").AsBool(), .At = At, .Id = One.Id()});
			}
		}
		std::vector<FDeed> Out;
		std::ranges::copy(NewestFirst | std::views::values, std::back_inserter(Out));
		return Out;
	}

	FWho ByKey(std::string_view Key)
	{
		FWho Who; // nobody, until a key is found that counts
		if (!Key.starts_with(KeyStart))
		{
			return Who;
		}
		const FSystem SystemLogin;
		const FRecordset Rows = Base::Search(SystemLogin.Env["res.users.agent"], FDomain{{.Field = "index", .OperatorCode = ST_EQ, .Value = Key.substr(KeyStart.size(), IndexLength)}});
		const std::string Hash = Crypto::Sha256Hex(Key);
		for (uint32_t Index = 0; Index < Rows.Num(); ++Index)
		{
			const FRecordset Agent = Rows[Index];
			const FRecordset User = Agent.Related("user_id");
			if (!Crypto::SameSecret(Agent.Get("key_hash").AsStr(), Hash))
			{
				continue;
			}
			if (!IsRunning(Agent) || !User.Get("active").AsBool() || User.Get("must_change_password").AsBool())
			{
				return Who;
			}
			Who.Uid = User.Id();
			Who.bKey = true;
			Who.Agent = LimitsOf(Agent);
			return Who;
		}
		return Who;
	}

	void NoteDeed(const Strata::FEnv& System, const FAgentLimits& Agent, const FDeed& Deed)
	{
		// What it changed is sent to the database before the agent is held: two calls of one agent then wait for each other
		// in one order, and not each for the other.
		// untested: two calls that wait for each other at one moment, which no test brings about for certain
		Flush(Core::Owner(System.Raw()));
		const FSystem Now;
		RequireRunning(KeptAgent(System, Now, Agent.Agent), Agent);
		Write(System, Agent.Agent, Deed, true);
	}

	void NoteLook(const FAgentLimits& Agent, const FDeed& Deed)
	{
		FSystem const SystemLogin;
		const Strata::FEnv& System = SystemLogin.Env;
		const FRecordset Row = KeptAgent(System, SystemLogin, Agent.Agent);
		if (!Deed.bRefused)
		{
			RequireRunning(Row, Agent);
		}
		// untested (never so): an agent goes only with its person
		if (Row.IsEmpty())
		{
			return; // untested: an agent goes only with its person
		}
		constexpr int64_t Day = int64_t{24} * 60 * 60 * 1000000;
		const FDatetimeValue Today{FDatetimeValue::Now().Micros / Day * Day};
		const FRecordset Line = DeedRows(System, {{.Field = "agent_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Agent.Agent)}, {.Field = "tool", .OperatorCode = ST_EQ, .Value = Deed.Tool}, {.Field = "model", .OperatorCode = ST_EQ, .Value = Deed.Model.empty() ? FValue() : FValue(Deed.Model)}, {.Field = "refused", .OperatorCode = ST_EQ, .Value = Deed.bRefused}, {.Field = "changed", .OperatorCode = ST_EQ, .Value = false}, {.Field = "create_date", .OperatorCode = ST_GE, .Value = FValue(Today)}}, 1);
		if (Line.IsEmpty())
		{
			Write(System, Agent.Agent, Deed, false);
		}
		else
		{
			CountOnto(Line, Deed);
		}
		const FBesideWork Beside; // it is counted that it looked, no more
		SystemLogin.Env.Commit();
	}
} // namespace Strata::Core::Auth::Agents
