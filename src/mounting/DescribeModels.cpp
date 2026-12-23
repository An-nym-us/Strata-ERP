// What the program that embeds Strata asks about the models of its database: how each was put together from what the apps declare.
#include "mounting/AppOrder.h"
#include "mounting/Runtime.h"

#include "Strata/Host.h"

#include <mutex>
#include <sstream>

namespace Strata::Host
{

	using namespace Strata::Core;

	// The caller holds the runtime lock.
	static FModelClass* ModelOrNull(const std::string& Model)
	{
		return TheRuntime().OwningDatabase().ModelRegistry->Get(MakePermanentName(Model));
	}

	std::vector<std::string> InheritanceOrder(const std::string& Model)
	{
		std::unique_lock Lock(TheRuntime().Mutex);
		std::vector<std::string> Out;
		if (FModelClass* ModelClass = ModelOrNull(Model))
		{
			for (const FNode& Node : ModelClass->InheritanceOrder)
			{
				Out.push_back(Node.ModelClass ? Node.ModelClass->NameText : Node.Definition->App->Name + ":" + NameToText(Node.Definition->Name));
			}
		}
		return Out;
	}

	std::vector<std::string> Chain(const std::string& Model, const std::string& Method)
	{
		std::unique_lock Lock(TheRuntime().Mutex);
		FModelClass* ModelClass = ModelOrNull(Model);
		uint32_t MethodNumber = MethodFind(MakePermanentName(Method));
		if (!ModelClass || !ModelClass->Chains.Has(MethodNumber))
		{
			return {};
		}
		return ModelClass->Chains.AppsOf(MethodNumber);
	}

	FFieldInfo Field(const std::string& Model, const std::string& Name)
	{
		std::unique_lock Lock(TheRuntime().Mutex);
		FFieldInfo Info;
		FModelClass* ModelClass = ModelOrNull(Model);
		int FieldPosition = ModelClass ? ModelClass->Find(MakePermanentName(Name)) : -1;
		if (FieldPosition < 0)
		{
			return Info;
		}
		const Core::FField& Field = ModelClass->Fields[static_cast<size_t>(FieldPosition)];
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
		Info.bReadonly = (Field.Flags & ST_FF_READONLY) != 0;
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

	// One field of a model in Describe(), on a line of its own.
	static void DescribeField(const Core::FField& Field, std::ostringstream& Out)
	{
		Out << "  field " << Field.Column << ": " << TypeName(Field.Type);
		if (Field.Comodel)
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
			Out << (!Field.Related.empty() ? std::string(", related") : !Field.SumOf.empty() ? std::string(", a total")
			                                                                                 : ", computed by " + Field.ComputeName)
				<< (Field.Stored() ? " (stored)" : "") << " from";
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

	static void DescribeModel(const FModelClass& Model, std::ostringstream& Out)
	{
		Out << "\nmodel " << Model.NameText << (Model.bAbstract ? " (abstract)" : "  table " + Model.Table) << "\n  order:";
		for (const FNode& Node : Model.InheritanceOrder)
		{
			Out << ' ' << (Node.ModelClass ? Node.ModelClass->NameText : "[" + Node.Definition->App->Name + "]");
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

	std::string Describe()
	{
		FRuntime& Runtime = TheRuntime();
		std::unique_lock Lock(Runtime.Mutex);
		FDatabase& Database = Runtime.OwningDatabase();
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
