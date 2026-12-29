// What an AI agent may touch: never more than the person it works for, and less where they say so.
#pragma once

#include <Strata/Abi.h>

#include <cstdint>
#include <map>
#include <string>

namespace Strata::Core
{
	struct FModelClass;

	// What an agent's person lets it touch: the operations (st_perm bits) on the records of each app ticked.
	struct FAgentLimits
	{
		st_id Agent = 0;
		std::map<std::string, uint32_t> Apps{};
	};

	// The app whose records a model's are: the one that declares it.
	const std::string& AppOf(const FModelClass* Model) noexcept;
	// What an agent with these limits may do with a model, whatever its person may. Of base it reaches contacts, currencies
	// and (to look at) companies alone: never users, roles, keys, settings or apps.
	uint32_t AgentMay(const FAgentLimits& Limits, const FModelClass* Model);
	// Whether an agent with these limits may call a method the model has: one that every model has, or one declared by an app
	// ticked for changes. An app adds methods to the models of others (the mail app's message_send, to a contact), and what
	// they do under sudo no right of the agent's stops (484).
	bool AgentMayCall(const FAgentLimits& Limits, const FModelClass* Model, uint32_t Method);
} // namespace Strata::Core
