// Open screens that follow what others save: the questions a screen goes on asking, and what became different.
#pragma once
#include "login/Auth.h"
#include "server/ServerReply.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace Strata::Core
{
	struct FEnv;
} // namespace Strata::Core

namespace Strata::Server
{
	// Whether an action is a question whose answer a screen can follow. A method is one when it turns out to change nothing.
	bool CanBeLive(const std::string& Action) noexcept;
	// How to see that whoever asked has left, for an action that only reads: it may be broken off then (Core::FAskedFor).
	// Empty for every other: what somebody saves is saved, also when they close the page right after.
	std::function<bool()> AskerOfReading(const std::string& Action);
	// The answer to such a question asked with {"live": true}: with "live", a sealed note of what it was made from. Nothing: it is none.
	std::optional<FReply> AnswerAsLive(const Core::Auth::FWho& Who, const std::vector<std::string>& Parts, const std::string& Body);
	// POST /api/live {"open": {"model", "id"}, "questions": [{"model", "action", "body", "basis"}], "screens"?: a mark}: what is
	// different now. Answers {"wait": milliseconds, "others": [{"id", "name"}], "answers": [...]}, {"later": true, "wait"}
	// when too many look at once, or {"off": true}. With "screens" also "screens", the mark to ask with next, and "screens_new":
	// whether the XML of any screen, or the models and their fields, were changed since the mark given. `Looker`: by whom looks are counted (PersonsHolder).
	FReply AnswerLive(const Core::Auth::FWho& Who, const std::string& Body, int64_t Looker);
	// The mark of the screens as they are now, which GET /api gives a client to begin with; empty when live screens are off.
	std::string MarkOfScreens(Core::FEnv* Env);
} // namespace Strata::Server
