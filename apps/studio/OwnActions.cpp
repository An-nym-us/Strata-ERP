// Studio's own entries in the menu "Actions" (OwnActions.h): reading what is arranged, looking it over as whoever publishes it, and
// writing the engine's rows from it.
#include "Changes.h"
#include "Checks.h"
#include "Conditions.h"
#include "Documents.h"
#include "FieldKinds.h"
#include "FlowValues.h"
#include "OwnActions.h"
#include "ScreenFields.h"
#include "Windows.h"

#include <Strata/Base.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;
using Studio::FDocument;

namespace
{
	constexpr size_t MostActions = 20;  // for the records of one model
	constexpr size_t MostSet = 5;       // fields of one action
	constexpr size_t LongestWords = 60; // characters of what people see
	constexpr int64_t FirstTurn = 1000; // in the menu: behind the actions of the apps
	constexpr std::string_view ServerModel = "ir.actions.server", OwnModel = "studio.action", VersionModel = "studio.action.version";

	// One field and what it becomes, {"is": ...}.
	struct FSetField
	{
		std::string Field{};
		FDocument Value{};
	};

	struct FOwnAction
	{
		std::string Name{};
		std::string Label{};
		std::vector<FSetField> Set{};
		std::vector<std::string> Roles{};
		std::string Views{}; // as the engine writes them: "list,form"
	};

	// ---- reading what is arranged ----

	std::vector<FSetField> SetIn(const FDocument& Said)
	{
		const FDocument None = FDocument::array();
		std::vector<FSetField> Out;
		std::set<std::string> Named;
		for (const FDocument& One : Studio::ListOf(Said, "set", None))
		{
			Studio::RequireOnly(One, {"field", "value"});
			const std::string Field = Studio::TextOf(One, "field");
			const FDocument* const Value = Studio::MemberOf(One, "value");
			if (!Studio::IsPlainName(Field) || (Value == nullptr))
			{
				Studio::RefuseChange();
			}
			Studio::RequireOnly(*Value, {"is"}); // a fixed value and nothing else: no other field, no day that is counted, nobody at the screen
			const FDocument* const Is = Studio::MemberOf(*Value, "is");
			if ((Is == nullptr) || Is->is_structured() || Studio::IsTooGreat(*Is))
			{
				Studio::RefuseChange();
			}
			if (!Named.insert(Field).second)
			{
				throw FError(LOCTEXT("ActionSetsTwice", "An action sets each field once."));
			}
			Out.push_back({.Field = Field, .Value = *Value});
		}
		if (Out.empty() || Out.size() > MostSet)
		{
			throw FError(FLocText::Format(LOCTEXT("ActionSets", "An action sets one to {0} fields."), MostSet));
		}
		return Out;
	}

	// Where an action is offered: in lists, on forms, or in both, which is so where nothing is said.
	std::string ViewsIn(const FDocument& Said)
	{
		const FDocument* const Places = Studio::MemberOf(Said, "on");
		if (Places == nullptr)
		{
			return "list,form";
		}
		const size_t Lists = Places->is_array() ? NumberAs<size_t>(std::ranges::count(*Places, "list")) : 0;
		const size_t Forms = Places->is_array() ? NumberAs<size_t>(std::ranges::count(*Places, "form")) : 0;
		if (Lists > 1 || Forms > 1 || Lists + Forms == 0 || Places->size() != Lists + Forms)
		{
			Studio::RefuseChange();
		}
		if (Lists != Forms)
		{
			return Lists == 1 ? "list" : "form";
		}
		return "list,form";
	}

	std::vector<std::string> RolesIn(const FDocument& Said)
	{
		const FDocument None = FDocument::array();
		const FDocument& Roles = Studio::ListOf(Said, "roles", None);
		std::set<std::string> Named;
		for (const FDocument& Role : Roles)
		{
			if (!Role.is_string() || !Named.insert(Role.get<std::string>()).second)
			{
				Studio::RefuseChange();
			}
		}
		if (Named.size() > Studio::MostRoles)
		{
			Studio::RefuseChange();
		}
		return {Named.begin(), Named.end()};
	}

	FOwnAction ActionIn(const FDocument& Said)
	{
		constexpr std::string_view Beginning = "studio_a";
		Studio::RequireOnly(Said, {"name", "label", "set", "roles", "on"});
		FOwnAction Out;
		Out.Name = Studio::TextOf(Said, "name");
		Out.Label = Studio::TextOf(Said, "label");
		if (!Studio::IsPlainName(Out.Name) || !Out.Name.starts_with(Beginning) || Out.Name.size() > Studio::LongestName)
		{
			Studio::RefuseChange();
		}
		if (!Studio::IsOneLine(Out.Label, LongestWords) || !Studio::HasLetter(Out.Label, Studio::IsSeen))
		{
			throw FError(FLocText::Format(LOCTEXT("ActionLabel", "Say what people see, on one line and in {0} letters at the most."), LongestWords));
		}
		Out.Set = SetIn(Said);
		Out.Roles = RolesIn(Said);
		Out.Views = ViewsIn(Said);
		return Out;
	}

	std::vector<FOwnAction> ActionsIn(std::string_view Content)
	{
		const FDocument Read = Studio::Parsed(Content);
		if (!Read.is_array())
		{
			Studio::RefuseChange();
		}
		if (Read.size() > MostActions)
		{
			throw FError(FLocText::Format(LOCTEXT("ActionsMost", "At most {0} actions can be made for the same records."), MostActions));
		}
		std::vector<FOwnAction> Out;
		std::set<std::string> Names;
		std::set<std::string> Labels;
		for (const FDocument& Said : Read)
		{
			const FOwnAction Action = ActionIn(Said);
			if (!Names.insert(Action.Name).second)
			{
				Studio::RefuseChange();
			}
			if (!Labels.insert(Action.Label).second)
			{
				throw FError(FLocText::Format(LOCTEXT("ActionsAlike", "Two actions are called \"{0}\"."), Action.Label));
			}
			Out.push_back(Action);
		}
		return Out;
	}

	// ---- whether it can be done ----

	// review: that no action can be a way to give somebody a right: which fields can be set is the closed list of the automations
	// (IsSettable), and which records, that of ModelsForFlows, in which no user, role, setting or company is
	void RequireSettable(const FRecordset& Records, const FOwnAction& Action)
	{
		for (const FSetField& One : Action.Set)
		{
			if (!Studio::IsSettable(Records, One.Field))
			{
				throw FError(FLocText::Format(LOCTEXT("WhereAndWhy", "{0}: {1}"), Action.Label, LOCTEXT("NotSettable", "One of the fields is not there, or it cannot be changed so.")));
			}
			if (!Studio::CanBecome(Records, One.Field, One.Value))
			{
				throw FError(FLocText::Format(LOCTEXT("WhereAndWhy", "{0}: {1}"), Action.Label, LOCTEXT("CannotBecome", "One of the fields cannot become what is written here.")));
			}
		}
	}

	// Whether every field it sets is there and can become that, whoever asks. `Records`: under Sudo.
	bool IsWholeNow(const FRecordset& Records, const FOwnAction& Action)
	{
		return std::ranges::all_of(Action.Set, [&](const FSetField& One)
		{ return Studio::IsSettable(Records, One.Field) && Studio::CanBecome(Records, One.Field, One.Value); });
	}

	// The records of a model, for whoever `Env` works for.
	FRecordset RecordsOf(const FEnv& Env, const FRecordset& Model)
	{
		const std::string Name = Studio::TextIn(Model, "model"); // first: which of the two is asked before the other must not be open
		return Env[Name];
	}

	// ---- the engine's rows ----

	// The rows Studio made for one model, by the names it finds them again by. What was written before and is not written again goes with
	// DropOthers.
	class FActionRows
	{
	public:
		explicit FActionRows(const FRecordset& InModel) // under Sudo
			: Model(InModel), System(InModel.Env())
		{
			for (const FRecordset&& Row : Base::Search(System[OwnModel], FDomain{{.Field = "model_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Model.Id())}}))
			{
				Known.emplace(Studio::TextIn(Row, "name"), Row);
			}
		}
		FActionRows(const FActionRows&) = delete;
		FActionRows& operator=(const FActionRows&) = delete;
		FActionRows(FActionRows&&) = delete;
		FActionRows& operator=(FActionRows&&) = delete;
		~FActionRows() = default;

		// review: the roles stand on the row people see and on each below it, as the engine asks each of them when it runs
		void Write(const FOwnAction& Action, int64_t Turn, const std::vector<st_id>& Roles)
		{
			const FRecordset Records = RecordsOf(System, Model);
			std::vector<st_id> Steps;
			for (size_t Nth = 0; Action.Set.size() > 1 && Nth < Action.Set.size(); ++Nth)
			{
				const FVals Step = Setting(Records, Action.Set.at(Nth), Action.Label, NumberAs<int64_t>(Nth));
				Steps.push_back(Keep(Action.Name + "." + std::to_string(Nth + 1), Step, {}, Roles));
			}
			FVals Wanted = Steps.empty() ? Setting(Records, Action.Set.front(), Action.Label, Turn) : Running(Action.Label, Turn);
			Wanted.Set("binding_model_id", FValue::Ref(Model.Id()));
			Wanted.Set("binding_view_types", Action.Views);
			Keep(Action.Name, Wanted, Steps, Roles);
		}

		void DropOthers()
		{
			for (const auto& [Name, Row] : Known)
			{
				if (!Written.contains(Name))
				{
					Base::Unlink(System[ServerModel].Browse({Row.Get("action_id").AsInt()}).Exists());
					Base::Unlink(Row);
				}
			}
		}

	private:
		const FRecordset Model;
		const FEnv System;
		std::map<std::string, FRecordset> Known{};
		std::set<std::string> Written{};

		// What every row says, whatever it does.
		FVals Common(const std::string& Label, int64_t Turn, const char* State) const
		{
			return System.Vals({{"name", Label}, {"sequence", Turn}, {"model_id", FValue::Ref(Model.Id())}, {"state", State}, {"binding_type", "action"}, {"binding_view_types", "list,form"}, {"binding_model_id", FValue()}, {"update_path", FValue()}, {"value", FValue()}});
		}
		FVals Running(const std::string& Label, int64_t Turn) const
		{
			return Common(Label, Turn, "multi");
		}
		// A row that sets one field. Nothing written in a text, and no for what is neither yes nor no, is no value.
		FVals Setting(const FRecordset& Records, const FSetField& One, const std::string& Label, int64_t Turn) const
		{
			const FDocument& Is = One.Value.at("is");
			const bool bNothing = Is == "" || (Is == false && Studio::SlotOf(Records, One.Field)->type != ST_F_BOOL);
			FVals Out = Common(Label, Turn, "object_write");
			Out.Set("update_path", One.Field);
			Out.Set("value", bNothing ? std::string("null") : Is.dump());
			return Out;
		}

		// Writes a row where it is not as wanted, and makes it where it is not there. `Steps`: the rows it runs. Gives its number.
		st_id Keep(const std::string& Name, const FVals& Saying, const std::vector<st_id>& Steps, const std::vector<st_id>& Roles)
		{
			static constexpr std::array<std::string_view, 9> Fields{{"name", "sequence", "model_id", "state", "update_path", "value", "binding_model_id", "binding_type", "binding_view_types"}};
			const auto Found = Known.find(Name);
			const FRecordset Kept = Found == Known.end() ? System[OwnModel] : Found->second;
			const FRecordset Row = Kept.IsEmpty() ? System[ServerModel] : System[ServerModel].Browse({Kept.Get("action_id").AsInt()}).Exists();
			FVals Wanted = Saying;
			Wanted.Set("child_ids", FValue::Ids(Steps));
			if (!Row.IsEmpty() && !AreBelow(Row, Steps))
			{
				Base::Write(Row, Wanted); // all at once: a row that runs others has some, and one that sets a field has none
			}
			const st_id Number = Studio::KeepWithRoles(Row, Wanted, Fields, Roles);
			Studio::KeepRecord(Kept, System.Vals({{"model_id", FValue::Ref(Model.Id())}, {"name", Name}, {"action_id", Number}}), std::array<std::string_view, 1>{{"action_id"}});
			Written.insert(Name);
			return Number;
		}
		static bool AreBelow(const FRecordset& Row, const std::vector<st_id>& Steps)
		{
			const std::vector<st_id> Had = Row.Related("child_ids").Ids();
			return Had.size() == Steps.size() && std::ranges::all_of(Steps, [&](st_id One)
			{ return std::ranges::find(Had, One) != Had.end(); });
		}
	};

	// Writes what is arranged for the records of one model, as far as it can be done now. An action whose roles are all gone is not there:
	// a row without roles is for everybody. `Model`: under Sudo.
	void WriteActions(const FRecordset& Model, const std::vector<FOwnAction>& Actions)
	{
		const FRecordset Records = RecordsOf(Model.Env(), Model);
		FActionRows Rows(Model);
		int64_t Turn = FirstTurn;
		for (const FOwnAction& Action : Actions)
		{
			const std::vector<st_id> Roles = Studio::RolesThere(Model.Env(), Action.Roles);
			if (Action.Roles.empty() == Roles.empty() && IsWholeNow(Records, Action))
			{
				Rows.Write(Action, Turn, Roles);
			}
			++Turn;
		}
		Rows.DropOthers();
	}

	FRecordset ModelOf(const FEnv& System, int64_t Model)
	{
		return System["ir.model"].Browse({Model}).Exists();
	}
} // namespace

std::string FStudioAction::ActionsFor_Implementation(std::string_view Model)
{
	Studio::RequireSettings(Env());
	const std::string Asked(Model);
	if (!Studio::ModelsForFlows(Env()).contains(Asked))
	{
		return FDocument{{"id", 0}, {"settable", FDocument::array()}}.dump();
	}
	const FRecordset Found = Base::Search(Env().Sudo()["ir.model"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Asked}}); // access: ModelsForFlows says that the caller reads such records; told is a number
	const std::vector<std::string> Settable = Studio::SettableFields(Env()[Asked]);
	return FDocument{{"id", Found.Id()}, {"settable", Settable}}.dump();
}

std::string_view FStudioActionVersion::ThingField_Implementation()
{
	return "model_id";
}

void FStudioActionVersion::RequireEditor_Implementation(int64_t Model)
{
	Studio::RequireSettings(Env());
	const FRecordset Found = ModelOf(Env().Sudo(), Model); // access: whoever may not arrange it is told the same of one that is not there
	if (Found.IsEmpty() || !Studio::ModelsForFlows(Env()).contains(Studio::TextIn(Found, "model")))
	{
		throw FError(LOCTEXT("NoActionsHere", "Actions cannot be made for these records."));
	}
}

void FStudioActionVersion::CheckContent_Implementation(int64_t Model, std::string_view Content)
{
	RequireEditor(Model);
	const FRecordset Records = RecordsOf(Env(), ModelOf(Env().Sudo(), Model)); // access: as above; the records are asked as whoever publishes
	for (const FOwnAction& Action : ActionsIn(Content))
	{
		Studio::RequireRoles(Env(), Action.Roles);
		RequireSettable(Records, Action);
	}
}

void FStudioActionVersion::PutInPlace_Implementation(int64_t Model, std::string_view Content)
{
	const std::vector<FOwnAction> Actions = ActionsIn(Content);
	try
	{
		Env().Atomic([&]
		{ WriteActions(ModelOf(Env().Sudo(), Model), Actions); }); // access: RequireEditor and CheckContent were asked before this
	}
	catch (const FFault&)
	{
		throw; // a mistake of the program's own
	}
	catch (const FError&)
	{ // untested: what the engine refuses and CheckContent did not
		throw FError(LOCTEXT("CannotBecome", "One of the fields cannot become what is written here."));
	}
}

// review: the database takes a role that is deleted out of the rows itself, and one without roles is for everybody: so those that are kept
// to nobody else go before it does, and the rest is fitted after
bool FStudioActionRole::OnUnlink_Implementation(FSuper Super)
{
	CheckAccess(EPerm::Unlink); // first: what follows is done as the system
	const FEnv System = Env().Sudo();
	const std::vector<st_id> Going = Ids();
	for (const FRecordset&& Kept : Base::Search(System[OwnModel], FDomain()))
	{
		const FRecordset Row = System[ServerModel].Browse({Kept.Get("action_id").AsInt()}).Exists();
		const std::vector<st_id> Held = Row.Related("group_ids").Ids();
		if (!Held.empty() && std::ranges::all_of(Held, [&](st_id Role)
		{ return std::ranges::find(Going, Role) != Going.end(); }))
		{
			Base::Unlink(Row);
			Base::Unlink(Kept);
		}
	}
	const bool bGone = Super();
	Studio::FitActions(System);
	return bGone;
}

void Studio::FitActions(const FEnv& System)
{
	for (const FRecordset&& Version : Base::Search(System[VersionModel], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "published"}}))
	{
		try
		{
			System.Atomic([&]
			{
				const FRecordset Model = Version.Related("model_id");
				const std::string Name = TextIn(Model, "model");
				WriteActions(Model, System.HasModel(Name) && IsOpenToFlows(Name) ? ActionsIn(Version.Get("content").AsStr()) : std::vector<FOwnAction>());
			});
		}
		catch (const FError&)
		{ // untested: whatever is wrong with one action, no app is kept from being installed or uninstalled for it
		}
	}
}

void Studio::DropActions(const FEnv& Env)
{
	const FEnv System = Env.Sudo(); // access: Studio is going, and only what it made itself goes with it
	const FRecordset Rows = Base::Search(System[OwnModel], FDomain());
	std::vector<st_id> Numbers;
	for (const FRecordset&& Row : Rows)
	{
		Numbers.push_back(Row.Get("action_id").AsInt());
	}
	Base::Unlink(System[ServerModel].Browse(Numbers).Exists());
	Base::Unlink(Rows);
}

#undef LOCTEXT_NAMESPACE
