// What each step of an automation does, tried for one record (FlowSteps.h).
#include "Conditions.h"
#include "Flow.h"
#include "FlowSteps.h"
#include "FlowValues.h"
#include "Layer.h"
#include "Members.h"

#include <Strata/Base.h>
#include <base/models/ir_wording.h>

#include <set>

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;
using Studio::FDocument;
using Studio::MemberAt;
using Studio::TextIn;

namespace
{
	// A text of mail's, filled in for a record with the rights of whoever asks: Studio does without mail, and knows its method by name.
	TMethod<std::string_view(int64_t, FValue)> MessageText{"message_text"};

	class FTrying
	{
	public:
		explicit FTrying(const FRecordset& InRecord)
			: Record(InRecord), Env(InRecord.Env())
		{
		}
		FTrying(const FTrying&) = delete;
		FTrying& operator=(const FTrying&) = delete;
		FTrying(FTrying&&) = delete;
		FTrying& operator=(FTrying&&) = delete;
		~FTrying() = default;

		FDocument Path = FDocument::object(), Said = FDocument::array(), Trouble{};

		// Whether the record is one of those these conditions are about; without any, every record is.
		bool Meets(const FDocument& Rules) const
		{
			const FDomain Itself{{.Field = "id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Record.Id())}};
			return Rules.empty() || !Base::Search(Record, (Itself && Studio::ConditionsDomain(Rules)).WithArchived()).IsEmpty();
		}

		// Does these steps; false where everything ends at one of them.
		bool GoThrough(const FDocument& Steps)
		{
			for (const FDocument& Step : Steps)
			{
				if (!DoStep(Step))
				{
					return false;
				}
			}
			return true;
		}

	private:
		const FRecordset& Record;
		const FEnv Env;

		// ---- the steps ----

		bool DoStep(const FDocument& Step)
		{
			const std::string_view Does = TextIn(MemberAt(Step, "do"));
			try
			{
				if (Does == "ask")
				{
					const bool bYes = Meets(MemberAt(Step, "if"));
					const std::string Asked = IdOf(Step);
					const FDocument Went{{"yes", bYes ? 1 : 0}, {"no", bYes ? 0 : 1}};
					Path[std::string_view(Asked)] = Went;
					return GoThrough(MemberAt(Step, bYes ? "yes" : "no"));
				}
				if (Does == "set")
				{
					Set(Step);
				}
				else if (Does == "tell")
				{
					Tell(Step);
				}
				else if (Does == "email")
				{
					Email(Step);
				}
				const std::string Done = IdOf(Step);
				const char* const How = HasReachedNobody(Step) ? "left" : "done";
				Path[std::string_view(Done)].emplace(How, 1);
				return Does != "stop";
			}
			catch (const FFault&) // a mistake of ours or of an app's, not a refusal
			{
				throw;
			}
			catch (const FError& Refused)
			{
				Trouble = {{"step", IdOf(Step)}, {"why", Refused.what()}};
				return false;
			}
		}

		void Set(const FDocument& Step)
		{
			const FDocument& Fields = MemberAt(Step, "fields");
			FVals Values = Env.Vals();
			for (const FDocument& One : Fields)
			{
				const std::string Field(TextIn(MemberAt(One, "name")));
				Values.Set(Field, Studio::ValueFor(Record, Field, MemberAt(One, "value")));
			}
			Env.Atomic([&] // so that what an app does after such a change belongs to this step, and its refusal too
			{ Base::Write(Record, Values); });
			if (Record.Seen().IsEmpty())
			{
				throw FError(LOCTEXT("OutOfSight", "After this change you may not see the record any more, so the rest is not done."));
			}
			FDocument Changed = FDocument::array();
			for (const FDocument& One : Fields)
			{
				const std::string Field(TextIn(MemberAt(One, "name")));
				Changed.push_back({{"name", Field}, {"value", Base::Worded(Record, Field)}});
			}
			Say(Step, {{"fields", Changed}});
		}

		void Tell(const FDocument& Step)
		{
			FDocument People = FDocument::array();
			std::set<st_id> Met;
			for (const FDocument& Person : MemberAt(Step, "who"))
			{
				const FRecordset User = UserMeant(Person);
				if (User.IsEmpty())
				{
					People.push_back({{"name", ""}, {"told", false}});
				}
				else if (Met.insert(User.Id()).second) // once, however often they are named
				{
					People.push_back({{"name", Base::DisplayName(User)}, {"told", !Record.AllowedFor(User.Id()).IsEmpty()}});
				}
			}
			const std::string Text = Studio::Filled(TextIn(MemberAt(Step, "text")), [&](const std::string& Field)
			{ return std::string(Base::Worded(Record, Field)); });
			Say(Step, {{"people", People}, {"text", Text}});
		}
		// The colleague who is meant, none where there is none, or none whoever tries it is shown.
		FRecordset UserMeant(const FDocument& Person) const
		{
			const int64_t User = Person.contains("user") ? Person["user"].get<int64_t>() : Record.Get(TextIn(MemberAt(Person, "field"))).AsInt();
			return Base::Search(Env["res.users"], FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = User}, {.Field = "share", .OperatorCode = ST_EQ, .Value = false}});
		}

		// The letter as it would read. Nothing is written for the post: mail is asked for its words alone.
		void Email(const FDocument& Step)
		{
			const FRecordset Contact = Record.Related(TextIn(MemberAt(MemberAt(Step, "to"), "field"))).Seen();
			const std::string Address(Contact.IsEmpty() ? std::string_view() : Base::Worded(Contact, "email"));
			FDocument Letter{{"to", Contact.IsEmpty() ? std::string_view() : Base::DisplayName(Contact)}, {"address", Address}, {"subject", ""}, {"text", ""}};
			if (!Address.empty())
			{
				const std::vector<st_id> To{Contact.Id()};
				Letter.update(Studio::Parsed(MessageText(Record, MemberAt(Step, "template").get<int64_t>(), FValue::Ids(To))));
			}
			Say(Step, Letter);
		}

		// ---- what came of it ----

		static std::string IdOf(const FDocument& Step)
		{
			return std::string(TextIn(MemberAt(Step, "id")));
		}

		void Say(const FDocument& Step, const FDocument& What)
		{
			Said.push_back({{"step", IdOf(Step)}});
			Said.back().update(What);
		}

		// Whether the step was one that somebody was to hear of, and nobody would.
		bool HasReachedNobody(const FDocument& Step) const
		{
			if (Said.empty() || MemberAt(Said.back(), "step") != MemberAt(Step, "id"))
			{
				return false;
			}
			const FDocument& People = MemberAt(Said.back(), "people");
			return MemberAt(Said.back(), "address") == "" || (People.is_array() && std::ranges::none_of(People, [](const FDocument& One)
			{ return One["told"] == true; }));
		}
	};
} // namespace

FDocument Studio::TriedOn(const FRecordset& Record, const FDocument& Flow)
{
	FDocument Out;
	OnlyTry(Record.Env(), [&]
	{
		FTrying Trying(Record);
		const bool bStarts = Trying.Meets(MemberAt(MemberAt(Flow, "start"), "only"));
		Trying.GoThrough(MemberAt(Flow, "steps"));
		Out = {{"starts", bStarts}, {"path", Trying.Path}, {"said", Trying.Said}, {"trouble", Trying.Trouble}};
	});
	return Out;
}

#undef LOCTEXT_NAMESPACE
