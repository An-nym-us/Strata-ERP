// Who is told that a visitor sent something, and telling them. A form names colleagues by their numbers ("tell"); each message
// keeps those of its form, and some minutes later whoever may read it then gets one entry in the bell and one letter for all that
// came. Neither says a word of what the visitor wrote.
#pragma once

#include <Strata/Sdk.h>
#include <studio/Documents.h>

#include <vector>

namespace Website
{
	// Who can be told of what a form brings: the active people who read messages, or, of a page that is for some people alone, its
	// editors. Neither the system nor the public user.
	Strata::FRecordset PeopleToTell(const Strata::FEnv& Env, bool bForEverybody);

	// Refuses to publish where a form names somebody who can no longer be told. Who stood in what is published already (`Before`)
	// keeps nobody from publishing something else: they are told nothing anyway.
	void RequirePeopleToTell(const Strata::FEnv& Env, const Studio::FDocument& Content, const Studio::FDocument& Before, bool bForEverybody);

	// Those a form names who are still among the users.
	std::vector<st_id> PeopleOfForm(const Strata::FEnv& Env, const Studio::FDocument& Form);

	// Has colleagues told of a message that was just kept: now, or a quarter of an hour after they were told last. If that fails, it
	// is logged, and the message is taken all the same.
	void TellSoon(const Strata::FEnv& Env);

	// Whether letters can be sent at all from the company at work.
	bool CanSendLetters(const Strata::FEnv& Env);
} // namespace Website
