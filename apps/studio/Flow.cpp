// Reading an automation (Flow.h).
#include "Conditions.h"
#include "Flow.h"
#include "Members.h"

#include <algorithm>
#include <array>
#include <limits>

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;
using Studio::FDocument;

namespace
{
	using enum Studio::EMember;
	using Studio::FMember;
	using Studio::MemberAt;
	using Studio::TextIn;

	constexpr size_t LongestPlain = 5000; // bytes of a text a field becomes
	constexpr int64_t MostQuestion = 200; // characters

	constexpr std::array<std::string_view, 3> OfFlow{{"version", "start", "steps"}};
	constexpr std::array<std::string_view, 3> OfMade{{"on", "model", "only"}};
	constexpr std::array<std::string_view, 6> OfChanged{{"on", "model", "only", "field", "from", "to"}};
	constexpr std::array<std::string_view, 2> OfSetField{{"name", "value"}};

	constexpr std::array<std::string_view, 6> OfAsk{{"id", "do", "name", "if", "yes", "no"}};
	constexpr std::array<std::string_view, 3> OfSet{{"id", "do", "fields"}};
	constexpr std::array<std::string_view, 4> OfTell{{"id", "do", "who", "text"}};
	constexpr std::array<std::string_view, 4> OfEmail{{"id", "do", "to", "template"}};
	constexpr std::array<std::string_view, 2> OfStop{{"id", "do"}};

	constexpr std::array<FMember, 1> TextsOfAsk{{{"name", Label, 0, MostQuestion}}};
	constexpr std::array<FMember, 1> TextsOfTell{{{"text", Long}}};

	// A kind of step: all it says, each of which has to be there.
	struct FStepKind
	{
		std::string_view Does;
		Studio::FChoices Said;
		TListView<const FMember> Texts;
	};
	constexpr std::array<FStepKind, 5> StepKinds{{{"ask", OfAsk, TextsOfAsk}, {"set", OfSet, {}}, {"tell", OfTell, TextsOfTell}, {"email", OfEmail, {}}, {"stop", OfStop, {}}}};

	// Whether a value can be put into a field or compared with one: nothing nested, and no text without an end.
	bool IsPlainValue(const FDocument& Value)
	{
		const std::string_view Text = TextIn(Value);
		return Value.is_primitive() && !Studio::IsTooGreat(Value) && Text.size() <= LongestPlain && !HasPart(Text, '\0');
	}

	// Goes through a flow with the walk that is shared with everything Studio arranges.
	class FFlowReading : public Studio::TMemberCheck<FFlowReading>
	{
	public:
		void CheckFlow(const FDocument& Flow)
		{
			Place = LOCTEXT("TheAutomation", "The automation").ToString();
			RequireKeys(Flow, OfFlow, {});
			NumberAt(Flow, "version", 1, 1);
			CheckSteps(Flow, "steps", 0);
			CheckStart(MemberAt(Flow, "start"));
		}

		// No text of a flow is of a kind that is this app's own.
		static bool FitsOwn(std::string_view, Studio::EMember)
		{
			return false; // untested: the walk asks it of no member there is above
		}
		static void CheckOwn(const FDocument&, const FMember&)
		{
		}

	private:
		size_t Count = 0; // of the steps met so far

		void CheckStart(const FDocument& Start)
		{
			Place = LOCTEXT("TheStart", "The start").ToString();
			const bool bChanged = Start.is_object() && MemberAt(Start, "on") == "changed";
			RequireKeys(Start, bChanged ? Studio::FChoices(OfChanged) : Studio::FChoices(OfMade), {});
			if (!bChanged && MemberAt(Start, "on") != "made")
			{
				RefuseValue("on", TextIn(MemberAt(Start, "on")));
			}
			RequireName(Start, "model", Studio::IsPlainName);
			CheckRules(Start, "only");
			if (bChanged)
			{
				RequireName(Start, "field", Studio::IsPlainName);
				RequirePlain(Start, "from");
				RequirePlain(Start, "to");
			}
		}

		void CheckSteps(const FDocument& Holder, std::string_view Key, int Depth)
		{
			for (const FDocument& Step : ListAt(Holder, Key, Studio::MostSteps))
			{
				CheckStep(Step, Depth);
			}
		}

		void CheckStep(const FDocument& Step, int Depth)
		{
			const std::string Name = Studio::NameOfStep(Count);
			Place = Name;
			if (++Count > Studio::MostSteps)
			{
				throw FError(FLocText::Format(LOCTEXT("StepsMost", "An automation has at most {0} steps."), Studio::MostSteps));
			}
			const std::string_view Does = Step.is_object() ? TextIn(MemberAt(Step, "do")) : std::string_view();
			const auto Kind = std::ranges::find(StepKinds, Does, &FStepKind::Does);
			if (Kind == StepKinds.end())
			{
				RefuseValue("do", Does);
			}
			RequireKeys(Step, Kind->Said, {});
			TakeId(Step);
			CheckMembers(Step, Kind->Texts, {});
			if (Does == "ask")
			{
				CheckRules(Step, "if");
				if (Depth == Studio::DeepestQuestion)
				{
					throw FError(FLocText::Format(LOCTEXT("QuestionsDeep", "{0}: at most {1} questions can stand within each other."), Name, Studio::DeepestQuestion));
				}
				CheckSteps(Step, "yes", Depth + 1);
				Place = Name;
				CheckSteps(Step, "no", Depth + 1);
			}
			else if (Does == "set")
			{
				for (const FDocument& Field : ListAt(Step, "fields", Studio::MostSetFields))
				{
					RequireKeys(Field, OfSetField, {});
					RequireName(Field, "name", Studio::IsPlainName);
					CheckValue(MemberAt(Field, "value"));
				}
			}
			else if (Does == "tell")
			{
				for (const FDocument& Person : ListAt(Step, "who", Studio::MostPeopleTold))
				{
					CheckPerson(Person);
				}
			}
			else if (Does == "email")
			{
				RequireOneOf(MemberAt(Step, "to"), std::array<std::string_view, 1>{{"field"}}, "to");
				RequireName(MemberAt(Step, "to"), "field", Studio::IsPlainName);
				NumberAt(Step, "template", 0, std::numeric_limits<int64_t>::max());
			}
		}

		// A person who is told: a user by their number, or whoever a field of the record names.
		void CheckPerson(const FDocument& Person) const
		{
			RequireOneOf(Person, std::array<std::string_view, 2>{{"field", "user"}}, "who");
			if (Person.contains("user"))
			{
				NumberAt(Person, "user", 1, std::numeric_limits<int64_t>::max());
			}
			else
			{
				RequireName(Person, "field", Studio::IsPlainName);
			}
		}

		void CheckValue(const FDocument& Value) const
		{
			RequireOneOf(Value, std::array<std::string_view, 4>{{"is", "field", "today", "owner"}}, "value");
			if (Value.contains("is"))
			{
				RequirePlain(Value, "is");
			}
			else if (Value.contains("field"))
			{
				RequireName(Value, "field", Studio::IsFieldPath);
			}
			else if (Value.contains("today"))
			{
				NumberAt(Value, "today", -Studio::MostDaysAway, Studio::MostDaysAway);
			}
			else if (MemberAt(Value, "owner") != true)
			{
				RefuseKind("owner");
			}
		}

		// An object that says one thing alone, by one of these names.
		void RequireOneOf(const FDocument& Object, Studio::FChoices Names, std::string_view Key) const
		{
			if (!Object.is_object() || Object.size() != 1 || !Studio::IsAmong(Names, Object.begin().key()))
			{
				RefuseKind(Key);
			}
		}

		// A name, or none yet.
		void RequireName(const FDocument& Object, std::string_view Key, bool (*IsName)(std::string_view Text)) const
		{
			const std::string_view Name = TextAt(Object, Key);
			if (!Name.empty() && !IsName(Name))
			{
				RefuseValue(Key, Name);
			}
		}

		void RequirePlain(const FDocument& Object, std::string_view Key) const
		{
			if (!IsPlainValue(MemberAt(Object, Key)))
			{
				RefuseKind(Key);
			}
		}

		// Conditions, or none yet.
		void CheckRules(const FDocument& Object, std::string_view Key) const
		{
			const FDocument& Rules = ListAt(Object, Key, Studio::MostFlowRules);
			if (!Rules.empty())
			{
				Studio::ConditionsText(Rules); // refuses what are none
			}
		}
	};

	void VisitSteps(const FDocument& Steps, size_t& Nth, const std::function<void(const FDocument& Step, size_t Nth)>& Body)
	{
		for (const FDocument& Step : Steps)
		{
			Body(Step, Nth++);
			if (MemberAt(Step, "do") == "ask")
			{
				VisitSteps(MemberAt(Step, "yes"), Nth, Body);
				VisitSteps(MemberAt(Step, "no"), Nth, Body);
			}
		}
	}
} // namespace

FDocument Studio::FlowIn(std::string_view Content)
{
	FDocument Read = Parsed(Content);
	FFlowReading().CheckFlow(Read);
	if (Read.dump().size() > LongestFlow) // as it is written here: the database writes it with more spaces than it came with
	{
		throw FError(LOCTEXT("FlowFull", "This automation holds too much. Take something out of it first."));
	}
	return Read;
}

std::string Studio::NameOfStep(size_t Nth)
{
	return FLocText::Format(LOCTEXT("Step", "Step {0}"), Nth + 1);
}

void Studio::ForEachStep(const FDocument& Flow, const std::function<void(const FDocument& Step, size_t Nth)>& Body)
{
	size_t Nth = 0;
	VisitSteps(MemberAt(Flow, "steps"), Nth, Body);
}

bool Studio::IsFieldPath(std::string_view Text)
{
	const size_t Dot = Text.find('.');
	const std::string_view Last = Dot == std::string_view::npos ? Text : Text.substr(Dot + 1);
	return IsPlainName(Text) && Dot != 0 && !Last.empty() && !HasPart(Last, '.');
}

std::string Studio::Filled(std::string_view Text, const std::function<std::string(const std::string& Path)>& Worded)
{
	std::string Out;
	for (size_t From = Text.find("{{"); From != std::string_view::npos; From = Text.find("{{"))
	{
		const size_t To = Text.find("}}", From);
		if (To == std::string_view::npos)
		{
			break; // it is a text with two brackets in it
		}
		Out += Text.substr(0, From);
		Out += Worded(std::string(Text.substr(From + 2, To - From - 2)));
		Text.remove_prefix(To + 2);
	}
	Out += Text;
	return Out;
}

#undef LOCTEXT_NAMESPACE
