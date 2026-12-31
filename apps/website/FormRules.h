// What makes a form more than a list of questions: steps, and questions that are asked only after a certain answer to an
// earlier one. A step is a line of the form's list as well, so that nothing is nested. The website's script (ScriptForms.h)
// shows and hides by the same rules, but what counts is decided here, from what was sent (Messages.cpp).
#pragma once

#include <studio/Documents.h>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Website
{
	inline constexpr size_t MostSteps = 10;

	// Every form of a page, or of the footer all pages share, in the order they stand there.
	std::vector<const Studio::FDocument*> FormsIn(const Studio::FDocument& Content);

	// The questions and steps of a form, an empty list where it has none.
	const Studio::FDocument& LinesOfForm(const Studio::FDocument& Form);

	// Whether a line of a form begins a step. Every other line is a question.
	bool IsStep(const Studio::FDocument& Line);

	// What a question waits for: an answer to an earlier one.
	struct FRule
	{
		size_t Line = 0;        // where the earlier one stands among the lines of the form
		size_t Question = 0;    // the same without the steps, as answers are counted
		std::string_view How{}; // one of AskedWhen
		size_t Choice = 0;      // "is" and "not": which of its choices
		std::string Words{};    // that choice as it is answered; none where the earlier one is a tick, or any answer will do
	};
	// The rule of a line. None where the question is always asked, and none where the rule cannot be followed (the earlier
	// question or its choice is gone): a question too many does no harm, one that never comes does.
	std::optional<FRule> RuleOf(const Studio::FDocument& Form, size_t Line);

	// An answer as it is kept, empty where nothing was said; none at all where the question was not asked.
	using FGivenAnswer = std::optional<std::string>;
	// Whether a question with this rule is asked, by the answers to the questions before it.
	bool IsAsked(const FRule& Rule, const std::vector<FGivenAnswer>& Before);

	// Tells a form from what it was: another one as soon as a question, its choices or its rule is. A page sends it along with
	// the answers, so that none is taken for that of another question.
	std::string FormEdition(const Studio::FDocument& Form);

	// Lets the rules of translated forms lead to the translated choices: `First` is the same content in its first language. A
	// choice is found by its place, and that is what "if_what" says from then on; where there are more or fewer of them in this
	// language, the question is always asked.
	void TranslateRules(const Studio::FDocument& First, Studio::FDocument& Translated);

	// Refuses to publish a form that nobody could answer: one of steps alone, or with a question whose rule points nowhere.
	// A draft may have them, since people move things about.
	void RequireWorkingForms(const Studio::FDocument& Content);
} // namespace Website
