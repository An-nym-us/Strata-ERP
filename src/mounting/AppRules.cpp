// The rows for what an app's code declares: its models, its record rules, and the roles those are switched on for.
#include "Strata/Sdk.h"
#include "Strata/Base.h"
#include "base/models/ir_model.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "models/Registry.h"
#include "mounting/AppRules.h"
#include "mounting/DataLoad.h"
#include "records/Environment.h"

#include <Strata/BaseModels.h>

#include <algorithm>
#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		// A rule switch an app's code gives (RuleOn): the rule's external id (a key of the app's
		// own rules made "<app>.<key>"), the role's, and the mode (st_rule_mode).
		struct FSwitch
		{
			std::string Rule, Role;
			uint32_t Mode = 0;
			auto operator<=>(const FSwitch&) const = default;
		};
		// Whether what a class says can have rows now. What an optional one adds to a model has none while no app has that
		// model, nor until the app that does is set up (TieOptional).
		bool HasRows(const FDataLoad& Load, const FModelDef& Definition)
		{
			return !IsOptional(Definition) || ((Load.HostEnv().ModelRegistry->Get(Definition.Name) != nullptr) && !Base::Search(Load.AppEnv()["ir.model"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = NameToText(Definition.Name)}}).IsEmpty());
		}
		std::vector<FSwitch> SwitchesOf(const FDataLoad& Load, const FAppDef& App)
		{
			std::vector<FSwitch> Out;
			for (const FModelDef& Definition : App.Models)
			{
				if (!HasRows(Load, Definition))
				{
					continue;
				}
				for (const FRuleSwitchDef& Switch : Definition.RuleSwitches)
				{
					Out.push_back({.Rule = !Strata::HasPart(Switch.Rule, '.') ? App.Name + "." + Switch.Rule : Switch.Rule, .Role = Switch.Role, .Mode = Switch.Mode});
				}
			}
			return Out;
		}
		const char* SwitchField(uint32_t Mode) noexcept
		{
			return Mode == ST_RULE_ALLOW ? "rule_groups" : "forbid_rule_ids";
		}
		// What the external id of a model's row is called, after the app's name.
		std::string ModelIdName(const std::string& Model)
		{
			std::string Name = "model_" + Model;
			std::ranges::replace(Name, '.', '_');
			return Name;
		}

		// One record rule as a row of ir.rule.
		void ReflectRule(const FDataLoad& Load, const FModelDef& Definition, const FRecordRuleDef& Rule)
		{
			const FRecordset Rules = Load.AppEnv()["ir.rule"];
			const std::string Id = Load.AppName() + "." + NameToText(Rule.Key);
			const FRecordset Model = Base::Search(Load.AppEnv()["ir.model"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = NameToText(Definition.Name)}});
			const std::string Domain = DomainText(Rule.Domain);
			const FVals Values = Load.AppEnv().Vals({{"name", Rule.Sentence},
			                                         {"model_id", FValue::Ref(Model.Id())},
			                                         {"domain_force", Domain},
			                                         {"global", HasFlag(Rule.Flags, ST_RULE_GLOBAL)},
			                                         {"perm_read", HasFlag(Rule.Perms, ST_PERM_READ)},
			                                         {"perm_write", HasFlag(Rule.Perms, ST_PERM_WRITE)},
			                                         {"perm_create", HasFlag(Rule.Perms, ST_PERM_CREATE)},
			                                         {"perm_unlink", HasFlag(Rule.Perms, ST_PERM_UNLINK)}});
			const FRecordset Row = Load.AppEnv().Ref(Id, false).Exists(); // a rule goes with its model, and its id stays: it is made again
			if (Row.IsEmpty())
			{
				FIrModelData::Assign(Load.AppEnv(), Id, Base::Create(Rules, Values));
			}
			else
			{
				Base::Write(Row, Values);
			}
		}

		// The rule and the role of a switch, linked as its mode says.
		void GiveSwitch(const FDataLoad& Load, const FSwitch& Switch)
		{
			const std::string Where = "the record rule '" + Switch.Rule + "' is switched on for the role '" + Switch.Role + "'";
			const FRecordset Rule = Load.AppEnv().Ref(Switch.Rule, false);
			if (Rule.IsEmpty() || Rule.Model() != "ir.rule")
			{
				Load.Fail(Where + ", but no installed app declares that rule");
			}
			const FRecordset Role = Load.AppEnv().Ref(Switch.Role, false);
			if (Role.IsEmpty() || Role.Model() != "res.groups")
			{
				Load.Fail(Where + ", which is not a role of an installed app");
			}
			if (Switch.Mode != ST_RULE_ALLOW && Switch.Mode != ST_RULE_FORBID)
			{
				Load.Fail(Where + " in an unknown way (allow or forbid)");
			}
			Base::Write(Role, Load.AppEnv().Vals({{SwitchField(Switch.Mode), FValue::Link(Rule)}}));
		}

	} // namespace

	void ReflectModels(const FDataLoad& Load)
	{
		const FRecordset Rows = Load.AppEnv()["ir.model"];
		for (const auto& Up : Load.HostEnv().ModelRegistry->AllModels())
		{
			const FModelClass* Model = Up.get();
			const bool bTouched = std::ranges::any_of(Model->Defs, [&](const FModelDef* Definition) noexcept
			{ return Definition->Name == Model->Name && Definition->App && Definition->App->Name == Load.AppName(); });
			if (!bTouched)
			{
				continue;
			}
			const FVals Values = Load.AppEnv().Vals({{"model", Model->NameText}, {"name", Model->Description.empty() ? Model->NameText : Model->Description}, {"transient", Model->bTransient}});
			FRecordset Row = Base::Search(Rows, FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Model->NameText}});
			if (Row.IsEmpty())
			{
				Row = Base::Create(Rows, Values);
			}
			else
			{
				Base::Write(Row, Values);
			}
			FIrModelData::Assign(Load.AppEnv(), Load.AppName() + "." + ModelIdName(Model->NameText), Row);
		}
	}

	void ReflectRules(const FDataLoad& Load, const FAppDef& App)
	{
		for (const FModelDef& Definition : App.Models)
		{
			for (const FRecordRuleDef& Rule : Definition.RecordRules)
			{
				if (HasRows(Load, Definition))
				{
					ReflectRule(Load, Definition, Rule);
				}
			}
		}
		for (const FSwitch& Switch : SwitchesOf(Load, App))
		{
			GiveSwitch(Load, Switch);
		}
	}

	void TieOptional(const FDataLoad& Load, const FAppDef& App)
	{
		bool bUntied = false;
		for (const FModelDef& Definition : App.Models)
		{
			if (!IsOptional(Definition))
			{
				continue;
			}
			const std::string Name = ModelIdName(NameToText(Definition.Name));
			if (Load.HostEnv().ModelRegistry->Get(Definition.Name) != nullptr)
			{ // the row itself is asked for: the id outlives it when the model's app is uninstalled
				bUntied = bUntied || Load.AppEnv().Ref(App.Name + "." + Name, false).Exists().IsEmpty();
			}
			else
			{
				Base::Unlink(Base::Search(Load.AppEnv()["ir.model.data"], FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = App.Name}, {.Field = "name", .OperatorCode = ST_EQ, .Value = Name}}));
			}
		}
		if (bUntied)
		{
			ReflectModels(Load);
			ReflectRules(Load, App);
		}
	}

	void DropRules(const FDataLoad& Load, const FAppDef& App)
	{
		const FRecordset Ids = Base::Search(Load.AppEnv()["ir.model.data"], FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = App.Name}, {.Field = "model", .OperatorCode = ST_EQ, .Value = "ir.rule"}});
		for (uint32_t Index = 0; Index < Ids.Num(); ++Index)
		{
			Base::Unlink(Load.AppEnv()["ir.rule"].Browse({Ids[Index].Get("res_id").AsInt()}).Exists());
			Base::Unlink(Ids[Index]);
		}
		std::set<FSwitch> Staying;
		for (const FAppDef* Other : Load.HostEnv().ModelRegistry->AllApps())
		{
			if (Other != &App)
			{
				for (FSwitch& Switch : SwitchesOf(Load, RequirePointed(Other)))
				{
					Staying.insert(std::move(Switch));
				}
			}
		}
		for (const FSwitch& Switch : SwitchesOf(Load, App))
		{
			const FRecordset Rule = Load.AppEnv().Ref(Switch.Rule, false);
			const FRecordset Role = Load.AppEnv().Ref(Switch.Role, false);
			if ((!Staying.contains(Switch)) && !Rule.IsEmpty() && Rule.Model() == "ir.rule" && !Role.IsEmpty() && Role.Model() == "res.groups" &&
			    (Switch.Mode == ST_RULE_ALLOW || Switch.Mode == ST_RULE_FORBID))
			{
				Base::Write(Role, Load.AppEnv().Vals({{SwitchField(Switch.Mode), FValue::Unlink(Rule)}}));
			}
		}
	}

} // namespace Strata::Core
