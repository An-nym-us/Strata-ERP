// Open screens that follow what others save: the questions a screen goes on asking, and what became different.
#pragma once
#include "login/Auth.h"
#include "server/ServerReply.h"

#include <optional>
#include <string>
#include <vector>

namespace Strata::Server
{
	// Whether an action is a question whose answer a screen can follow. A method is one when it turns out to change nothing.
	bool CanBeLive(const std::string& Action) noexcept;
	// The answer to such a question asked with {"live": true}: with "live", a sealed note of what it was made from. Nothing: it is none.
	std::optional<FReply> AnswerAsLive(const Core::Auth::FWho& Who, const std::vector<std::string>& Parts, const std::string& Body);
	// POST /api/live {"open": {"model", "id"}, "questions": [{"model", "action", "body", "basis"}]}: what is different now.
	// Answers {"wait": milliseconds, "others": [{"id", "name"}], "answers": [...]}, {"later": true, "wait"} when too
	// many look at once, or {"off": true}.
	FReply AnswerLive(const Core::Auth::FWho& Who, const std::string& Body);
} // namespace Strata::Server
