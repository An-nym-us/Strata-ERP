// Automations (Automation.h): making, publishing, switching and taking them away, and trying one.
#include "Automation.h"
#include "Checks.h"
#include "Entries.h"
#include "FieldKinds.h"
#include "Flow.h"
#include "FlowCheck.h"
#include "FlowSteps.h"
#include "FlowValues.h"
#include "Members.h"
#include "Windows.h"

#include <Strata/Base.h>

#include <set>

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;

namespace
{
	constexpr int64_t MostAutomations = 500;
	constexpr int64_t MostSwitchedOn = 200; // of the whole database: each of them is looked at when something is saved
	constexpr uint32_t MostEmailTexts = 200;

	constexpr const char* AutomationModel = "studio.automation";

	// The automation somebody arranges, under Sudo; refused where they may not, and where it is not there for them.
	FRecordset AutomationToArrange(const FEnv& Env, int64_t Automation)
	{
		Studio::RequireSettings(Env);
		const FRecordset Found = Base::Search(Env[AutomationModel], FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Automation)}}); // as they are, so that the rule of their companies holds
		if (Found.IsEmpty())
		{
			throw FMissingError(LOCTEXT("NoAutomation", "This automation is not there."));
		}
		return Found.Sudo();
	}

	// The same for one that is about to be switched, renamed or deleted: whoever publishes it meanwhile waits.
	FRecordset AutomationToChange(const FEnv& Env, int64_t Automation)
	{
		Studio::RequireSettings(Env); // first: nobody else makes them wait who arrange it
		Cast<FStudioVersion>(Env["studio.automation.version"]).KeepToOneself(Automation);
		return AutomationToArrange(Env, Automation);
	}

	void RequireName(std::string_view Called)
	{
		if (!Studio::IsOneLine(Called, Studio::LongestEntry) || !Studio::HasLetter(Called, Studio::IsSeen))
		{
			throw FError(FLocText::Format(LOCTEXT("AutomationName", "An automation has a name of at most {0} characters, on one line."), Studio::LongestEntry));
		}
	}

	// Refuses one more that is switched on, where there are as many as the server looks at.
	void RequireRoomForOne(const FRecordset& Automation)
	{
		Automation.Env().LockKey("switching an automation on");
		if (Base::SearchCount(Automation, FDomain{{.Field = "is_on", .OperatorCode = ST_EQ, .Value = true}, {.Field = "id", .OperatorCode = ST_NE, .Value = FValue::Ref(Automation.Id())}}) >= MostSwitchedOn)
		{
			throw FError(FLocText::Format(LOCTEXT("SwitchedOnMost", "At most {0} automations can be switched on. Switch one off first."), MostSwitchedOn));
		}
	}

	// Reads a flow that is about the records of this automation.
	Studio::FDocument FlowOf(const FRecordset& Automation, std::string_view Content)
	{
		Studio::FDocument Read = Studio::FlowIn(Content);
		if (Studio::TextIn(Studio::MemberAt(Studio::MemberAt(Read, "start"), "model")) != Automation.Get("model").AsStr())
		{
			throw FError(LOCTEXT("OtherRecords", "What an automation is about cannot be changed. Make a new one."));
		}
		return Read;
	}

	// The record somebody tries an automation on, as they are themselves; refused in the same words whether it is not there, is not
	// for them or is another company's.
	FRecordset RecordToTry(const FEnv& Env, const FRecordset& Automation, int64_t Record)
	{
		const std::string Model = Studio::TextIn(Automation, "model");
		const FRecordset Records = Env[Model];
		const FRecordset Found = Base::Search(Records, (FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Record)}} && Studio::InCompany(Records, Automation.Related("company_id").Id())).WithArchived());
		if (Found.IsEmpty())
		{
			throw FMissingError(LOCTEXT("NoRecordToTry", "This record is not there. Pick another one."));
		}
		return Found;
	}
} // namespace

std::string FStudioAutomation::Automations_Implementation()
{
	Studio::RequireSettings(Env());
	const std::set<std::string> Models = Studio::ModelsForFlows(Env());
	Studio::FDocument Out = Studio::FDocument::array();
	for (const FRecordset&& One : Base::Search(Env()[AutomationModel], FDomain()).Sudo()) // access: found as the caller; the name of a colleague it works as is told to every administrator
	{
		const FRecordset Owner = One.Related("owner_id");
		const std::string Model = Studio::TextIn(One, "model");
		Out.push_back({{"id", One.Id()},
		               {"name", Studio::TextIn(One, "name")},
		               {"model", Model},
		               {"on", One.Get("is_on").AsBool()},
		               {"published", One.Get("published").AsInt()},
		               {"owner", Owner.IsEmpty() ? std::string() : Studio::TextIn(Owner, "name")},
		               {"mine", !Owner.IsEmpty() && Owner.Id() == Env().Uid()},
		               {"there", Models.contains(Model)}});
	}
	return Out.dump();
}

std::string FStudioAutomation::Startable_Implementation()
{
	Studio::RequireSettings(Env());
	return Studio::FDocument(Studio::ModelsForFlows(Env())).dump();
}

std::string FStudioAutomation::Offered_Implementation(int64_t Automation)
{
	const std::string Model = Studio::TextIn(AutomationToArrange(Env(), Automation), "model");
	Studio::FDocument Out{{"steps", {"ask", "stop"}}, {"settable", Studio::FDocument::array()}, {"templates", Studio::FDocument::array()}};
	if (!Studio::ModelsForFlows(Env()).contains(Model))
	{
		return Out.dump(); // its app is gone, or they may not see such records any more
	}
	const FRecordset Records = Env()[Model];
	Out["settable"] = Studio::SettableFields(Records);
	if (!Out["settable"].empty())
	{
		Out["steps"].push_back("set");
	}
	if (Studio::HasMessages(Records))
	{
		Out["steps"].push_back("tell");
		for (const FRecordset&& Template : Base::Search(Env()["mail.template"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Model}}.OrderBy("name, id").Limit(MostEmailTexts)))
		{
			Out["templates"].push_back({{"id", Template.Id()}, {"name", Studio::TextIn(Template, "name")}});
		}
		Out["steps"].push_back("email");
	}
	return Out.dump();
}

int64_t FStudioAutomation::NewFlow_Implementation(std::string_view Called, std::string_view Model)
{
	Studio::RequireSettings(Env());
	RequireName(Called);
	if (!Studio::ModelsForFlows(Env()).contains(std::string(Model)))
	{
		throw FError(LOCTEXT("NotStartable", "An automation cannot be about such records."));
	}
	const FEnv System = Env().Sudo();
	Env().LockKey("making an automation");
	if (Base::SearchCount(System[AutomationModel], FDomain()) >= MostAutomations)
	{
		throw FError(FLocText::Format(LOCTEXT("AutomationsMost", "At most {0} automations can be made. Delete one first."), MostAutomations));
	}
	return Base::Create(System[AutomationModel], System.Vals({{"name", Called}, {"model", Model}, {"company_id", FValue::Ref(Env().Company().Id())}})).Id();
}

void FStudioAutomation::Rename_Implementation(int64_t Automation, std::string_view Called)
{
	RequireName(Called);
	const FRecordset Found = AutomationToChange(Env(), Automation);
	Base::Write(Found, Found.Env().Vals({{"name", Called}}));
}

void FStudioAutomation::Switch_Implementation(int64_t Automation, bool bOn)
{
	const FRecordset Found = AutomationToChange(Env(), Automation);
	if (bOn)
	{
		if (Found.Get("published").AsInt() == 0)
		{
			throw FError(LOCTEXT("NotPublishedYet", "Publish it first."));
		}
		if (Found.Related("owner_id").Id() != Env().Uid())
		{
			throw FError(LOCTEXT("WorksAsAnother", "It works with the rights of a colleague, who alone can switch it on. Publish it yourself, and it works with yours."));
		}
		RequireRoomForOne(Found);
	}
	Base::Write(Found, Found.Env().Vals({{"is_on", bOn}}));
}

void FStudioAutomation::Remove_Implementation(int64_t Automation, std::string_view Called)
{
	const FRecordset Going = AutomationToChange(Env(), Automation);
	if (Going.Get("name").AsStr() != Called)
	{
		throw FError(LOCTEXT("OtherAutomation", "The automation is called something else. Nothing was deleted."));
	}
	Base::Unlink(Going);
}

std::string FStudioAutomation::TryOn_Implementation(int64_t Automation, std::string_view Content, int64_t Record)
{
	const FRecordset Found = AutomationToArrange(Env(), Automation);
	Studio::Received(Content);
	const Studio::FDocument Flow = FlowOf(Found, Content);
	const FContextScope Company = Env().WithCompany(Found.Related("company_id"));
	Studio::RequireDoable(Env(), Flow);
	return Studio::TriedOn(RecordToTry(Env(), Found, Record), Flow).dump();
}

std::string_view FStudioAutomationVersion::ThingField_Implementation()
{
	return "automation_id";
}

void FStudioAutomationVersion::RequireEditor_Implementation(int64_t Automation)
{
	AutomationToArrange(Env(), Automation);
}

void FStudioAutomationVersion::CheckContent_Implementation(int64_t Automation, std::string_view Content)
{
	FlowOf(AutomationToArrange(Env(), Automation), Content);
}

void FStudioAutomationVersion::PutInPlace_Implementation(int64_t Automation, std::string_view Content)
{
	const FRecordset Found = AutomationToArrange(Env(), Automation);
	const FContextScope Company = Env().WithCompany(Found.Related("company_id"));
	Studio::RequireDoable(Env(), FlowOf(Found, Content));
	const int64_t Last = Found.Get("published").AsInt();
	const bool bOn = Last == 0 || Found.Get("is_on").AsBool(); // one that somebody switched off stays so
	if (bOn)
	{
		RequireRoomForOne(Found);
	}
	Base::Write(Found, Found.Env().Vals({{"owner_id", FValue::Ref(Env().Uid())}, {"published", Last + 1}, {"is_on", bOn}}));
}

std::string FStudioAutomationVersion::StartingContent_Implementation(int64_t Automation)
{
	const std::string Model = Studio::TextIn(AutomationToArrange(Env(), Automation), "model");
	return Studio::FDocument{{"version", 1}, {"start", {{"on", "made"}, {"model", Model}, {"only", Studio::FDocument::array()}}}, {"steps", Studio::FDocument::array()}}.dump();
}

#undef LOCTEXT_NAMESPACE
