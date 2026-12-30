// What the program that embeds Strata asks about the models of its database: how each was put together from what the apps declare.
#include "mounting/AppOrder.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "mounting/Runtime.h"

#include "Strata/Host.h"

#include <cstdint>
#include <mutex>
#include <shared_mutex>
#include <sstream>
#include <string>
#include <vector>

namespace Strata::Host
{

	using namespace Strata::Core;

	namespace
	{
		// The caller holds the runtime lock.
		FModelClass* ModelOrNull(const std::string& Model)
		{
			return TheRuntime().OwningDatabase().ModelRegistry->Get(MakePermanentName(Model));
		}
	} // namespace

	std::vector<std::string> InheritanceOrder(const std::string& Model)
	{
		std::unique_lock<std::shared_mutex> const Lock(TheRuntime().Mutex);
		std::vector<std::string> Out;
		if (const FModelClass* const ModelClass = ModelOrNull(Model))
		{
			for (const FNode& Node : ModelClass->InheritanceOrder)
			{
				Out.push_back((Node.ModelClass != nullptr) ? Node.ModelClass->NameText : Node.Definition->App->Name + ":" + NameToText(Node.Definition->Name));
			}
		}
		return Out;
	}

	std::vector<std::string> Chain(const std::string& Model, const std::string& Method)
	{
		std::unique_lock<std::shared_mutex> const Lock(TheRuntime().Mutex);
		const FModelClass* const ModelClass = ModelOrNull(Model);
		const uint32_t MethodNumber = MethodFind(MakePermanentName(Method));
		if ((ModelClass == nullptr) || !ModelClass->Chains.Has(MethodNumber))
		{
			return {};
		}
		return ModelClass->Chains.AppsOf(MethodNumber);
	}

	FFieldInfo Field(const std::string& Model, const std::string& Name)
	{
		std::unique_lock<std::shared_mutex> const Lock(TheRuntime().Mutex);
		FFieldInfo Info;
		const FModelClass* const ModelClass = ModelOrNull(Model);
		const Core::FField* const Described = (ModelClass != nullptr) ? ModelClass->FieldNamed(MakePermanentName(Name)) : nullptr;
		if (Described == nullptr)
		{
			return Info;
		}
		const Core::FField& Field = *Described;
		Info.bFound = true;
		Info.Type = TypeName(Field.Type);
		Info.Label = Field.Label;
		Info.DefaultValue = Field.bHasDefault ? Field.DefaultValue.Text() : "";
		for (const auto& NameAndValue : Field.Selection)
		{
			Info.Selection += (Info.Selection.empty() ? "" : ",") + NameAndValue.first;
		}
		for (const auto& AppName : Field.Apps)
		{
			Info.Apps += (Info.Apps.empty() ? "" : ",") + AppName;
		}
		Info.bRequired = Field.Required();
		Info.bReadonly = HasFlag(Field.Flags, ST_FF_READONLY);
		Info.bInherited = Field.bInherited;
		Info.bComputed = Field.Computed();
		Info.bStored = Field.Stored();
		for (const auto& Dependency : Field.Depends)
		{
			Info.Depends += (Info.Depends.empty() ? "" : ",") + Dependency;
		}
		Info.Comodel = NameToText(Field.Comodel);
		Info.Relation = Field.RelationTableName;
		Info.Column1 = Field.RelationColumn1;
		Info.Column2 = Field.RelationColumn2;
		return Info;
	}

	namespace
	{
		// What a computed field is worked out by.
		std::string WorkedOutBy(const Core::FField& Field)
		{
			if (!Field.Related.empty())
			{
				return ", related";
			}
			return Field.SumOf.empty() ? ", computed by " + Field.ComputeName : ", a total";
		}

		// One field of a model in Describe(), on a line of its own.
		void DescribeField(const Core::FField& Field, std::ostringstream& Out)
		{
			Out << "  field " << Field.Column << ": " << TypeName(Field.Type);
			if (Field.Comodel != 0U)
			{
				Out << " -> " << NameToText(Field.Comodel);
			}
			if (Field.Required())
			{
				Out << ", required";
			}
			if (Field.bHasDefault)
			{
				Out << ", default " << Field.DefaultValue.Text();
			}
			if (Field.Computed())
			{
				Out << WorkedOutBy(Field) << (Field.Stored() ? " (stored)" : "") << " from";
				for (const auto& Dependency : Field.Depends)
				{
					Out << ' ' << Dependency;
				}
			}
			if (Field.bInherited)
			{
				Out << ", stored on " << NameToText(Field.ParentModel);
			}
			if (Field.Apps.size() > 1)
			{
				Out << ", merged from";
				for (const auto& AppName : Field.Apps)
				{
					Out << ' ' << AppName;
				}
			}
			Out << '\n';
		}

		void DescribeModel(const FModelClass& Model, std::ostringstream& Out)
		{
			Out << "\nmodel " << Model.NameText << (Model.bAbstract ? " (abstract)" : "  table " + Model.Table) << "\n  order:";
			for (const FNode& Node : Model.InheritanceOrder)
			{
				Out << ' ' << ((Node.ModelClass != nullptr) ? Node.ModelClass->NameText : "[" + Node.Definition->App->Name + "]");
			}
			Out << '\n';
			for (const Core::FField& Field : Model.Fields)
			{
				DescribeField(Field, Out);
			}
			for (uint32_t Index = 1; Index < Model.Chains.Num(); ++Index)
			{
				if (!Model.Chains.Has(Index))
				{
					continue;
				}
				Out << "  method " << NameToText(MethodName(Index)) << ":";
				for (const auto& Owner : Model.Chains.AppsOf(Index))
				{
					Out << ' ' << Owner;
				}
				Out << '\n';
			}
		}
	} // namespace

	std::string Describe()
	{
		FRuntime& Runtime = TheRuntime();
		std::unique_lock<std::shared_mutex> const Lock(Runtime.Mutex);
		const FDatabase& Database = Runtime.OwningDatabase();
		std::ostringstream Out;
		Out << "installed apps:";
		for (const FAppDef* AppDef : SetUpOrder(Runtime, Database.Installed))
		{
			Out << ' ' << AppDef->Name;
		}
		Out << '\n';
		for (const auto& Model : Database.ModelRegistry->AllModels())
		{
			DescribeModel(*Model, Out);
		}
		return Out.str();
	}

} // namespace Strata::Host
