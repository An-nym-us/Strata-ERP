// Strata: AI agents. An agent works for a person, over the Model Context Protocol (ServerMcp.cpp), with a key of its
// own. It never does more than its person may, and less where they say so: per app whether it may look, change or
// delete. What it did is written down, and stopping it makes its key worthless at once.
#pragma once
#include "access/AgentLimits.h"
#include "login/Auth.h"
#include "records/Environment.h"

#include <Strata/Sdk.h>

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core::Auth::Agents
{
	// What an agent may do with the records of one app.
	struct FTick
	{
		std::string App;
		bool bLook = false, bChange = false, bDelete = false;
	};
	struct FAgent
	{
		st_id Id = 0;
		std::string Name;
		int64_t Made = 0, Expires = 0, Used = 0, Stopped = 0; // microseconds since 1970; 0: never
		std::vector<FTick> Ticks;
	};
	struct FMade
	{
		EResult Result = EResult::Wrong;
		st_id Id = 0;
		std::string Key{}; // shown this once: only its SHA-256 is kept
	};
	// Something an agent did, or was refused.
	struct FDeed
	{
		std::string Tool{}, Model{}, Ids{}, Fields{}; // `Ids`: "5, 7"; `Fields`: the names it gave values for, or the method it called
		int64_t Records = 0, Times = 1;               // how many records it was about; how often it was done that day
		bool bRefused = false;
		int64_t At = 0;
		st_id Id = 0;
	};
	// How many agents a user may have running.
	inline constexpr size_t MostAgents = 20;

	// The apps a user can tick for an agent, each with what its kinds of records are called: those with records the user
	// may touch themselves and an agent ever may.
	std::map<std::string, std::vector<std::string>> AppsFor(st_id Uid);
	// Makes an agent for a user who gives their password. `Expires`: 0 for no end. Refused: they have MostAgents running.
	FMade Make(const FAsker& By, std::string_view Password, std::string_view Name, int64_t Expires, const std::vector<FTick>& Ticks);
	// Gives one of the user's agents other ticks. Refused: they have no such agent running.
	EResult Change(const FAsker& By, std::string_view Password, st_id AgentId, const std::vector<FTick>& Ticks);
	// Stops an agent for good: the user's own, or with bAny that of a user they may change. What it was doing is not kept.
	// False when there is no such agent for them.
	bool Stop(st_id ByUid, st_id AgentId, bool bAny);
	// A user's agents, those running first.
	std::vector<FAgent> Of(st_id Uid);
	// The last things one of the user's own agents did, the latest first: what it changed, and beside that what it looked at
	// or was refused, so that many looks push no change out of sight. With `Before` the changes written down before that one.
	std::vector<FDeed> DeedsOf(st_id Uid, st_id AgentId, st_id Before = 0);

	// Who an agent's key works for, with its limits. A key of an agent that was stopped or is over, or of a user who is
	// archived or must change their password, is no one's.
	FWho ByKey(std::string_view Key);
	// Writes down what an agent does, in the transaction that does it: neither is kept without the other. Throws when the
	// agent was stopped meanwhile, or its ticks changed; from here to the commit neither can happen.
	void NoteDeed(const Strata::FEnv& System, const FAgentLimits& Agent, const FDeed& Deed);
	// Writes down what an agent looked at, or was refused: nothing else was done. What it did to one kind of record with one
	// tool is one line a day, so that no agent fills the list. Throws as NoteDeed does, but for a refusal.
	void NoteLook(const FAgentLimits& Agent, const FDeed& Deed);
} // namespace Strata::Core::Auth::Agents
