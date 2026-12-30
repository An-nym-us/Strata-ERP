// Steps of forms, and questions that wait for an answer (FormRules.h).
#include "FormRules.h"
#include "Content.h"
#include "Strata/Sdk.h"
#include "Stylesheet.h"
#include "studio/Documents.h"
#include "website/Pieces.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#define LOCTEXT_NAMESPACE "Website"

using namespace Strata;
using Studio::FDocument;

namespace Website
{

	namespace
	{
		// Content that came past every check may be drawn as well, so nothing is taken for granted here.
		template <class FDocumentType>
		std::vector<FDocumentType*> EveryForm(FDocumentType& Content)
		{
			std::vector<FDocumentType*> Out;
			for (const std::string_view Key : {"sections", "footer"})
			{
				const auto Sections = Content.find(Key);
				if (Sections == Content.end())
				{
					continue;
				}
				for (auto& Section : *Sections)
				{
					const auto Items = Section.find("items");
					if (Items == Section.end())
					{
						continue;
					}
					for (auto& Item : *Items)
					{
						if (TextIn(MemberOf(Item, "type")) == "form")
						{
							Out.push_back(&Item);
						}
					}
				}
			}
			return Out;
		}

		// The rule of a question that waits for `Earlier`, none where it asks for an answer that one cannot have.
		std::optional<FRule> RuleOn(const FDocument& Earlier, const FDocument& Question, FRule Rule)
		{
			const auto How = std::ranges::find(AskedWhen, TextIn(MemberOf(Question, "if_how")));
			Rule.How = How == AskedWhen.end() ? AskedWhen.front() : *How;
			if (Rule.How == "any" || Rule.How == "none")
			{
				return Rule;
			}
			const FDocument& What = MemberOf(Question, "if_what");
			const std::string_view Kind = TextIn(MemberOf(Earlier, "kind"));
			const std::string_view Awaited = TextIn(What);
			if (Kind == "yes")
			{
				return Awaited == "yes" ? std::optional(Rule) : std::nullopt;
			}
			const std::vector<std::string> Choices = Kind == "one" || Kind == "many" ? ChoicesOf(Earlier) : std::vector<std::string>();
			Rule.Choice = What.is_number_unsigned() ? What.get<size_t>() : NumberAs<size_t>(std::ranges::find(Choices, Awaited) - Choices.begin());
			if (Rule.Choice >= Choices.size())
			{
				return std::nullopt;
			}
			Rule.Words = Choices.at(Rule.Choice);
			return Rule;
		}

		// Whether this is one of the choices somebody made: they stand one below the other, and none has a line break.
		bool HasChosen(const std::string& Answer, const std::string& Choice)
		{
			return HasPart("\n" + Answer + "\n", "\n" + Choice + "\n");
		}

		// Has a translated question wait for the same choice of `Earlier` by its number: its words can be long there, and many
		// questions can wait for it.
		void TranslateRule(const FDocument& Earlier, const FRule& Rule, FDocument& Asked, size_t Line)
		{
			if (ChoicesOf(Asked[Rule.Line]).size() == ChoicesOf(Earlier).size())
			{
				Asked[Line]["if_what"] = Rule.Choice;
			}
			else
			{
				Asked[Line].erase("if_key");
			}
		}
	} // namespace

	std::vector<const FDocument*> FormsIn(const FDocument& Content)
	{
		return EveryForm(Content);
	}

	const FDocument& LinesOfForm(const FDocument& Form)
	{
		const FDocument& List = MemberOf(Form, "list");
		return List.is_array() ? List : MemberOf(MemberOf(Form, "type"), "list"); // the type is a text, which has no members: null, where nothing stands either
	}

	bool IsStep(const FDocument& Line)
	{
		return TextIn(MemberOf(Line, "kind")) == "step";
	}

	std::optional<FRule> RuleOf(const FDocument& Form, size_t Line)
	{
		const FDocument& Asked = LinesOfForm(Form);
		const std::string_view Awaited = TextIn(MemberOf(Asked[Line], "if_key"));
		FRule Rule;
		for (; Rule.Line < Line && !Awaited.empty(); ++Rule.Line)
		{
			const FDocument& Earlier = Asked[Rule.Line];
			if (IsStep(Earlier))
			{
				continue;
			}
			if (TextIn(MemberOf(Earlier, "key")) == Awaited)
			{
				return RuleOn(Earlier, Asked[Line], Rule);
			}
			++Rule.Question;
		}
		return std::nullopt;
	}

	bool IsAsked(const FRule& Rule, const std::vector<FGivenAnswer>& Before)
	{
		const FGivenAnswer& Given = Before.at(Rule.Question);
		const std::string Answer = Given.value_or(std::string());
		if (Rule.How == "any" || Rule.How == "none")
		{
			return Answer.empty() == (Rule.How == "none");
		}
		const bool bChosen = Rule.Words.empty() ? !Answer.empty() : HasChosen(Answer, Rule.Words);
		return Rule.How == "is" ? bChosen : (Given.has_value() && !bChosen); // "not Paris" is no answer to a question nobody heard
	}

	std::string FormEdition(const FDocument& Form)
	{
		std::string Asked;
		for (const FDocument& Line : LinesOfForm(Form))
		{
			if (IsStep(Line)) // answers are not counted by them
			{
				continue;
			}
			for (const std::string_view Key : {"title", "kind", "choices", "key", "if_key", "if_how", "if_what"})
			{
				const FDocument& Said = MemberOf(Line, Key);
				Asked.append(Said.is_number() ? Said.dump() : TextIn(Said)).append(1, '\0'); // which no text of a page has
			}
		}
		return VersionOf(Asked);
	}

	void TranslateRules(const FDocument& First, FDocument& Translated)
	{
		const std::vector<const FDocument*> Before = EveryForm(First);
		const std::vector<FDocument*> After = EveryForm(Translated);
		for (size_t Nth = 0; Nth < After.size(); ++Nth)
		{
			for (size_t Line = 0; Line < LinesOfForm(*Before.at(Nth)).size(); ++Line)
			{
				if (const std::optional<FRule> Rule = RuleOf(*Before.at(Nth), Line); Rule && !Rule->Words.empty())
				{
					TranslateRule(LinesOfForm(*Before.at(Nth))[Rule->Line], *Rule, (*After.at(Nth))["list"], Line);
				}
			}
		}
	}

	void RequireWorkingForms(const FDocument& Content)
	{
		for (const FDocument* const Form : FormsIn(Content))
		{
			const FDocument& Asked = LinesOfForm(*Form);
			const std::string_view Given = TextIn(MemberOf(*Form, "name"));
			const std::string Name = Given.empty() ? LOCTEXT("Form", "Form").ToString() : std::string(Given);
			if (!Asked.empty() && std::ranges::all_of(Asked, IsStep))
			{
				throw FValidationError(FLocText::Format(LOCTEXT("OnlySteps", "\"{0}\" has steps, but asks nothing. Add a question to it."), Name));
			}
			for (size_t Line = 0; Line < Asked.size(); ++Line)
			{
				if (!TextIn(MemberOf(Asked[Line], "if_key")).empty() && !RuleOf(*Form, Line))
				{
					throw FValidationError(FLocText::Format(LOCTEXT("LostRule", "\"{0}\": the question \"{1}\" waits for an answer that nobody can give. Say again when it is asked."), Name, TextIn(MemberOf(Asked[Line], "title"))));
				}
			}
		}
	}
} // namespace Website

#undef LOCTEXT_NAMESPACE
