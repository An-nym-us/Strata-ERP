// The rows for what an app's code declares: its models, its record rules, and the roles those are switched on for.
#include "Strata/Sdk.h"
#include "Strata/Base.h"
#include "base/models/ir_model.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "models/Registry.h"
#include "mounting/AppRules.h"
#include "mounting/AppsTurn.h"
#include "mounting/DataLoad.h"
#include "mounting/Runtime.h"
#include "records/Environment.h"
#include "storage/Store.h"

#include <Strata/BaseModels.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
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
		// Whether an app is one of those that run.
		bool Runs(const FEnv& Env, const FAppDef* App)
		{
			const auto& Running = Env.ModelRegistry->AllApps();
			return std::ranges::find(Running, App) != Running.end();
		}
		// The switch's rule under the id it has now, where it was another one's when the app's code was written (RuleFormerly); also
		// where the app that has it now is switched off. As it is given where neither is there: whoever switches it on is told so.
		std::string RuleNow(const FDataLoad& Load, const std::string& Rule)
		{
			if (!Load.AppEnv().Ref(Rule, false).IsEmpty())
			{
				return Rule;
			}
			for (const FAppDef* const App : TheRuntime().Apps.Mounted())
			{
				for (const auto& [Key, Former] : FormerRules(RequirePointed(App)))
				{
					if (std::string Now = App->Name + "." + Key; Former == Rule && !Load.AppEnv().Ref(Now, false).IsEmpty())
					{
						return Now;
					}
				}
			}
			return Rule;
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
					Out.push_back({.Rule = RuleNow(Load, !Strata::HasPart(Switch.Rule, '.') ? App.Name + "." + Switch.Rule : Switch.Rule), .Role = Switch.Role, .Mode = Switch.Mode});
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

		// Writes only what is not so already: the rows are gone over at every start, and a change of them is a change of access.
		void WriteWhatDiffers(const FRecordset& Row, const std::vector<std::pair<const char*, FValue>>& Values)
		{
			FVals Changed = Row.Env().Vals();
			for (const auto& [Field, Value] : Values)
			{
				if (Compare(FVal::From(Row.Get(Field).Raw), FVal::From(Value.Raw)) != 0)
				{
					Changed.Set(Field, Value);
				}
			}
			if (Changed.Num() != 0) // untested (never so): a write of nothing changes nothing
			{
				Base::Write(Row, Changed);
			}
		}

		FVals AllOf(const FDataLoad& Load, const std::vector<std::pair<const char*, FValue>>& Values)
		{
			FVals Out = Load.AppEnv().Vals();
			for (const auto& [Field, Value] : Values)
			{
				Out.Set(Field, Value);
			}
			return Out;
		}
		// Gives a record its external id, unless it has it.
		void NameRecord(const FDataLoad& Load, const std::string& Id, const FRecordset& Record)
		{
			const FRecordset Had = Load.AppEnv().Ref(Id, false);
			if (Had.IsEmpty() || Had.Model() != Record.Model() || Had.Id() != Record.Id())
			{
				FIrModelData::Assign(Load.AppEnv(), Id, Record);
			}
		}

		// One record rule as a row of ir.rule.
		void ReflectRule(const FDataLoad& Load, const FModelDef& Definition, const FRecordRuleDef& Rule)
		{
			const FRecordset Rules = Load.AppEnv()["ir.rule"];
			const std::string Id = Load.AppName() + "." + NameToText(Rule.Key);
			const FRecordset Model = Base::Search(Load.AppEnv()["ir.model"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = NameToText(Definition.Name)}});
			const std::string Domain = DomainText(Rule.Domain);
			const std::vector<std::pair<const char*, FValue>> Values{{"name", Rule.Sentence},
			                                                         {"model_id", FValue::Ref(Model.Id())},
			                                                         {"domain_force", Domain},
			                                                         {"global", HasFlag(Rule.Flags, ST_RULE_GLOBAL)},
			                                                         {"perm_read", HasFlag(Rule.Perms, ST_PERM_READ)},
			                                                         {"perm_write", HasFlag(Rule.Perms, ST_PERM_WRITE)},
			                                                         {"perm_create", HasFlag(Rule.Perms, ST_PERM_CREATE)},
			                                                         {"perm_unlink", HasFlag(Rule.Perms, ST_PERM_UNLINK)}};
			const FRecordset Row = Load.AppEnv().Ref(Id, false).Exists(); // a rule goes with its model, and its id stays: it is made again
			if (Row.IsEmpty())
			{
				FIrModelData::Assign(Load.AppEnv(), Id, Base::Create(Rules, AllOf(Load, Values)));
			}
			else
			{
				WriteWhatDiffers(Row, Values);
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
			const std::vector<std::pair<const char*, FValue>> Values{{"model", Model->NameText}, {"name", Model->Description.empty() ? Model->NameText : Model->Description}, {"transient", Model->bTransient}};
			FRecordset Row = Base::Search(Rows, FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Model->NameText}});
			if (Row.IsEmpty())
			{
				Row = Base::Create(Rows, AllOf(Load, Values));
			}
			else
			{
				WriteWhatDiffers(Row, Values);
			}
			NameRecord(Load, Load.AppName() + "." + ModelIdName(Model->NameText), Row);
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

	namespace
	{
		// Deletes the rows of rules that a model declared in records has no more: a rule nobody declares would close the model to
		// everybody. Those of a model that waits stay, for its records do.
		void DropRulesNotDeclared(const FDataLoad& Load, const FAppDef& Parts)
		{
			std::set<std::string> Declared;
			for (const FModelDef& Definition : Parts.Models)
			{
				for (const FRecordRuleDef& Rule : Definition.RecordRules)
				{
					Declared.insert(NameToText(Rule.Key));
				}
			}
			const FRecordset Ids = Base::Search(Load.AppEnv()["ir.model.data"], FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = Parts.Name}, {.Field = "model", .OperatorCode = ST_EQ, .Value = "ir.rule"}});
			for (uint32_t Index = 0; Index < Ids.Num(); ++Index)
			{
				const FRecordset Rule = Load.AppEnv()["ir.rule"].Browse({Ids[Index].Get("res_id").AsInt()}).Exists();
				if (Rule.IsEmpty() || Declared.contains(std::string(Ids[Index].Get("name").AsStr())))
				{
					continue;
				}
				const FRecordset About = Load.AppEnv()["ir.model"].Browse({Rule.Get("model_id").AsInt()});
				const FModelClass* const Model = Load.HostEnv().ModelRegistry->Get(FindPermanentName(std::string(About.Get("model").AsStr())));
				if (Model != nullptr && Model->bFromRecords)
				{
					Base::Unlink(Rule);
					Base::Unlink(Ids[Index]);
				}
			}
		}
	} // namespace

	// review: that no model declared in records comes into use before the rows of its rules are there, on this server or another
	void ReflectDeclared(FEnv& Env)
	{
		for (const std::shared_ptr<const FAppDef>& Each : Env.ModelRegistry->AllFromRecords())
		{
			const FAppDef& Parts = RequirePointed(Each.get());
			const FDataLoad Load(Env, Parts.Name);
			ReflectModels(Load);
			for (const FModelDef& Definition : Parts.Models)
			{
				for (const FRecordRuleDef& Rule : Definition.RecordRules)
				{
					ReflectRule(Load, Definition, Rule);
				}
			}
			DropRulesNotDeclared(Load, Parts);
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

	bool DeclaresRule(const FAppDef& App, const std::string& Key)
	{
		return std::ranges::any_of(App.Models, [&](const FModelDef& Definition)
		{ return std::ranges::any_of(Definition.RecordRules, [&](const FRecordRuleDef& Rule)
		  { return NameToText(Rule.Key) == Key; }); });
	}

	std::vector<std::pair<std::string, std::string>> FormerRules(const FAppDef& App)
	{
		static const st_name Mark = MakePermanentName("rule_formerly");
		std::vector<std::pair<std::string, std::string>> Out;
		for (const FModelDef& Definition : App.Models)
		{
			for (const auto& [Name, Value] : Definition.Attributes)
			{
				if (Name == Mark)
				{ // "key=app.key"
					const size_t Equals = Value.StringValue.find('=');
					Out.emplace_back(Value.StringValue.substr(0, Equals), Value.StringValue.substr(Equals + 1));
				}
			}
		}
		return Out;
	}

	namespace
	{
		// Whether any role has a rule, in whatever way.
		bool IsHeld(FEnv& Env, st_id Rule)
		{
			const FModelClass& Roles = RequirePointed(Env.ModelRegistry->Get(MakePermanentName("res.groups")));
			return std::ranges::any_of(std::to_array({"rule_groups", "forbid_rule_ids", "remove_rule_ids"}), [&](const char* Way)
			{
				const FField& Field = Roles.RequireField(MakePermanentName(Way));
				// access: none, the system asks for the roles of every app, also of those that are switched off, which no search finds
				return !Env.Store().RelRead(FRelSpec{.Table = Field.RelationTableName, .HolderColumn = Field.RelationColumn2, .LinkedColumn = Field.RelationColumn1}, {Rule}).empty();
			});
		}
	} // namespace

	bool IsStillDeclared(const std::string& Id)
	{
		const size_t DotAt = Id.find('.');
		const FAppDef* const Owner = TheRuntime().Apps.Find(Id.substr(0, DotAt));
		return Owner != nullptr && DeclaresRule(*Owner, Id.substr(DotAt + 1));
	}

	void TakeOverRules(FEnv& Env, const FAppDef& App)
	{
		FDataLoad Load(Env, App.Name);
		for (const auto& [Key, Former] : FormerRules(App))
		{
			const size_t DotAt = Former.find('.');
			if (!DeclaresRule(App, Key))
			{
				Load.Fail("the record rule '" + Key + "', which was '" + Former + "', is not one the app declares");
			}
			if (IsStillDeclared(Former))
			{
				continue;
			}
			Load.TakeOver(Env.ModelRegistry->Get(MakePermanentName("ir.rule")), Key, Former);
			const FRecordset Rule = Load.AppEnv().Ref(Former, false).Exists();
			if (!Rule.IsEmpty() && !IsHeld(Env, Rule.Id()))
			{ // both are there already, and nobody has chosen the older one
				// review: the one place where a rule row goes without its app
				Base::Unlink(Rule);
				Base::Unlink(Base::Search(Load.AppEnv()["ir.model.data"], FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = Former.substr(0, DotAt)}, {.Field = "name", .OperatorCode = ST_EQ, .Value = Former.substr(DotAt + 1)}}));
			}
		}
	}

	void NameShutRules(FEnv& Env)
	{
		const Strata::FEnv AppEnv(&Env.Abi);
		const FRecordset Names = Base::Search(AppEnv["ir.model.data"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = "ir.rule"}});
		for (uint32_t Index = 0; Index < Names.Num(); ++Index)
		{
			const std::string App(Names[Index].Get("module").AsStr());
			const std::string Key(Names[Index].Get("name").AsStr());
			const FAppDef* const Owner = TheRuntime().Apps.Find(App);
			if (Owner != nullptr && Runs(Env, Owner) && !DeclaresRule(*Owner, Key))
			{
				WriteToServerLog("the record rule '" + App + "." + Key + "' is in no app's code: whoever it holds for gets none of the records it is about");
			}
		}
	}

	void DropRules(const FDataLoad& Load, const FAppDef& App)
	{
		const std::vector<FSwitch> Given = SwitchesOf(Load, App); // while its own rules are there: none is looked for under a later id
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
		for (const FSwitch& Switch : Given)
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
