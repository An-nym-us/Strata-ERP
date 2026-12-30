// Whether an automation can work, for whoever it works for (FlowCheck.h).
#include "Conditions.h"
#include "FieldKinds.h"
#include "Flow.h"
#include "FlowCheck.h"
#include "FlowValues.h"
#include "Members.h"

#include <Strata/Base.h>

#include <set>

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;
using Studio::FDocument;
using Studio::MemberAt;
using Studio::TextIn;

namespace
{
	// Goes through a flow once, knowing which step it is at, so that it can be said where something is wrong.
	class FFlowCheck
	{
	public:
		explicit FFlowCheck(const FRecordset& InRecords)
			: Records(InRecords), Env(InRecords.Env()), bMessages(Studio::HasMessages(InRecords))
		{
		}
		FFlowCheck(const FFlowCheck&) = delete;
		FFlowCheck& operator=(const FFlowCheck&) = delete;
		FFlowCheck(FFlowCheck&&) = delete;
		FFlowCheck& operator=(FFlowCheck&&) = delete;
		~FFlowCheck() = default;

		void CheckStart(const FDocument& Start)
		{
			Place = LOCTEXT("TheStart", "The start").ToString();
			CheckRules(MemberAt(Start, "only"));
			if (MemberAt(Start, "on") != "changed")
			{
				return;
			}
			const std::string Field(TextIn(MemberAt(Start, "field")));
			const bool bNamed = !MemberAt(Start, "from").is_null() || !MemberAt(Start, "to").is_null();
			if (Field.empty() ? bNamed : !IsWatched(Field, MemberAt(Start, "from")) || !IsWatched(Field, MemberAt(Start, "to")))
			{
				Refuse(LOCTEXT("NotWatched", "The field whose change starts it is not there, or it can never have that value."));
			}
		}

		void CheckStep(const FDocument& Step, size_t Nth)
		{
			Place = Studio::NameOfStep(Nth);
			const std::string_view Does = TextIn(MemberAt(Step, "do"));
			if (Does == "ask")
			{
				if (MemberAt(Step, "if").empty())
				{
					Refuse(LOCTEXT("AsksNothing", "Say what is asked."));
				}
				CheckRules(MemberAt(Step, "if"));
			}
			else if (Does == "set")
			{
				CheckSet(MemberAt(Step, "fields"));
			}
			else if (Does == "tell" || Does == "email")
			{
				if (!bMessages)
				{
					Refuse(LOCTEXT("NoMessages", "Nobody writes messages on such records, so nothing can be sent from them."));
				}
				if (Does == "tell")
				{
					CheckTell(Step);
				}
				else
				{
					CheckEmail(Step);
				}
			}
		}

	private:
		const FRecordset& Records; // none of the model, as whoever the flow works for
		const FEnv Env;
		const bool bMessages;
		std::string Place{};

		template <class... ArgumentTypes>
		[[noreturn]] void Refuse(const FLocText& Why, const ArgumentTypes&... Named) const
		{
			throw FError(FLocText::Format(LOCTEXT("WhereAndWhy", "{0}: {1}"), Place, FLocText::Format(Why, Named...)));
		}

		void CheckRules(const FDocument& Rules) const
		{
			if (!Rules.empty() && !Studio::CanBeAsked(Records, Studio::ConditionsDomain(Rules)))
			{
				Refuse(LOCTEXT("CannotBeAsked", "This cannot be asked of the records. A field may be gone, or cannot have that value."));
			}
		}

		// Whether a change of this field can be followed, from or to this value: null for any.
		bool IsWatched(const std::string& Field, const FDocument& Value) const
		{
			return Studio::ReachedBy(Records, Field).has_value() && !HasPart(Field, '.') &&
			       (Value.is_null() || Studio::CanBeAsked(Records, FDomain{{.Field = Field, .OperatorCode = ST_EQ, .Value = Studio::PlainValue(Value)}}));
		}

		void CheckSet(const FDocument& Fields) const
		{
			if (Fields.empty())
			{
				Refuse(LOCTEXT("SetsNothing", "Say which field changes."));
			}
			if (!MayWrite())
			{
				Refuse(LOCTEXT("MayNotChange", "You may not change such records yourself, so an automation of yours cannot either."));
			}
			std::set<std::string> Named;
			for (const FDocument& One : Fields)
			{
				const std::string Field(TextIn(MemberAt(One, "name")));
				if (!Studio::IsSettable(Records, Field))
				{
					Refuse(LOCTEXT("NotSettable", "One of the fields is not there, or it cannot be changed so."));
				}
				if (!Named.insert(Field).second)
				{
					Refuse(LOCTEXT("SetTwice", "The same field is changed twice in one step."));
				}
				if (!Studio::CanBecome(Records, Field, MemberAt(One, "value")))
				{
					Refuse(LOCTEXT("CannotBecome", "One of the fields cannot become what is written here."));
				}
			}
		}
		bool MayWrite() const
		{
			try
			{
				Records.CheckAccess(EPerm::Write);
				return true;
			}
			catch (const FAccessError&)
			{
				return false;
			}
		}

		void CheckTell(const FDocument& Step) const
		{
			const FDocument& People = MemberAt(Step, "who");
			if (People.empty())
			{
				Refuse(LOCTEXT("TellsNobody", "Say who is told."));
			}
			for (const FDocument& Person : People)
			{
				CheckPerson(Person);
			}
			const std::string_view Text = TextIn(MemberAt(Step, "text"));
			if (!Studio::HasLetter(Text, Studio::IsSeen))
			{
				Refuse(LOCTEXT("SaysNothing", "Write what they are told."));
			}
			Studio::Filled(Text, [&](const std::string& Path)
			{
				if (!Studio::ReachedBy(Records, Path))
				{
					Refuse(LOCTEXT("NoSuchWords", "The text names a field that is not there. Take it out and put it in again."));
				}
				return std::string();
			});
		}

		// A colleague by number is one who may see such records at all; whom a field names is known only with the record.
		void CheckPerson(const FDocument& Person) const
		{
			const FRecordset Colleague = Person.contains("user") ? Base::Search(Env["res.users"], FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = Person["user"].get<int64_t>()}, {.Field = "share", .OperatorCode = ST_EQ, .Value = false}}) : Env["res.users"];
			if (Person.contains("user") ? Colleague.IsEmpty() : !Studio::LinksTo(Records, TextIn(MemberAt(Person, "field")), "res.users"))
			{
				Refuse(LOCTEXT("NoSuchPerson", "Somebody who is to be told is not there."));
			}
			if (!Colleague.IsEmpty() && !Studio::MayEverRead(Records, Colleague.Id()))
			{
				Refuse(LOCTEXT("NeverTold", "{0} may not see such records, so nothing would ever be said to them. Choose somebody else."), Base::DisplayName(Colleague));
			}
		}

		void CheckEmail(const FDocument& Step) const
		{
			if (!Studio::LinksTo(Records, TextIn(MemberAt(MemberAt(Step, "to"), "field")), "res.partner"))
			{
				Refuse(LOCTEXT("EmailsNobody", "Say which contact gets the email."));
			}
			const FRecordset Template = Base::Search(Env["mail.template"], FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = MemberAt(Step, "template").get<int64_t>()}, {.Field = "model", .OperatorCode = ST_EQ, .Value = Records.Model()}});
			if (Template.IsEmpty())
			{
				Refuse(LOCTEXT("NoEmailText", "Choose the text of the email."));
			}
			CheckWords(Template, Template);
			for (const FRecordset&& Other : Base::Search(Env["mail.template.other"], FDomain{{.Field = "template_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Template.Id())}}))
			{
				CheckWords(Template, Other);
			}
		}
		// What a text of mail's says in one language: a field that is gone since, or kept from them, would be a gap in every letter.
		void CheckWords(const FRecordset& Template, const FRecordset& InLanguage) const
		{
			for (const char* Part : {"subject", "body"})
			{
				Studio::Filled(InLanguage.Get(Part).AsStr(), [&](const std::string& Path)
				{
					if (!Studio::CanBeWrittenOut(Records, Studio::Trimmed(Path)))
					{
						Refuse(LOCTEXT("GapInEmail", "The email \"{0}\" names a field that is not there, so every letter would have a gap. Mend it in the settings, under Email Texts, or choose another one."), Base::DisplayName(Template));
					}
					return std::string();
				});
			}
		}
	};

	// Refuses a step that is never reached, as it stands after one at which everything ends.
	void RequireReached(const FDocument& Steps)
	{
		for (size_t At = 0; At < Steps.size(); ++At)
		{
			const FDocument& Step = Steps[At];
			if (MemberAt(Step, "do") == "stop" && At + 1 < Steps.size())
			{
				throw FError(LOCTEXT("AfterStop", "What stands after \"Stop here\" is never done. Take it out, or put it before."));
			}
			if (MemberAt(Step, "do") == "ask")
			{
				RequireReached(MemberAt(Step, "yes"));
				RequireReached(MemberAt(Step, "no"));
			}
		}
	}
} // namespace

void Studio::RequireDoable(const FEnv& Env, const FDocument& Flow)
{
	const FDocument& Start = MemberAt(Flow, "start");
	const std::string Model(TextIn(MemberAt(Start, "model")));
	if (!ModelsForFlows(Env).contains(Model))
	{
		throw FError(LOCTEXT("NoFlowModel", "The records this automation is about are not there."));
	}
	if (MemberAt(Flow, "steps").empty())
	{
		throw FError(LOCTEXT("NoSteps", "Nothing happens yet. Add a step first."));
	}
	const FRecordset Records = Env[Model];
	FFlowCheck Check(Records);
	Check.CheckStart(Start);
	ForEachStep(Flow, [&](const FDocument& Step, size_t Nth)
	{ Check.CheckStep(Step, Nth); });
	RequireReached(MemberAt(Flow, "steps"));
}

#undef LOCTEXT_NAMESPACE
