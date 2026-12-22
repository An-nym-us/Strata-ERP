// The registry itself: the apps' models taken in one after another, then each worked out step by step, and what is asked of it
// afterwards. What a step does is in the file of its subject, Registry*.cpp beside this one.
#include "models/RegistryParts.h"

namespace Strata::Core
{

	// ---- taking the models in ----

	// Whether an app may add to this model; throws otherwise. `Model`: null when there is none of that name.
	static void RequireExtendable(const FModelClass* Model, const FModelDef& Definition, const std::string& App)
	{
		const std::string NameText = NameToText(Definition.Name);
		if (!Model)
		{
			throw FError("app '" + App + "' extends model '" + NameText +
			             "', which no installed app defines (add the defining app to this app's depends)");
		}
		if (Definition.Attr(AttributeNames().Table))
		{
			throw FError("app '" + App + "' cannot change the table of model '" + NameText + "' while extending it");
		}
	}

	FModelClass* FRegistry::MakeModel(const FModelDef& Definition, const std::string& App)
	{
		auto Owned = std::make_unique<FModelClass>();
		FModelClass* ModelClass = Owned.get();
		ModelClass->ModelRegistry = this;
		ModelClass->Name = Definition.Name;
		ModelClass->NameText = NameToText(Definition.Name);
		ModelClass->OriginApp = App;
		ModelClass->Abi.index = static_cast<uint32_t>(Models.size());
		const FVal* Abs = Definition.Attr(AttributeNames().Abstract);
		ModelClass->bAbstract = Abs && IsTrue(*Abs);
		const FVal* Passing = Definition.Attr(AttributeNames().Transient);
		ModelClass->bTransient = Passing && IsTrue(*Passing);
		Models.push_back(std::move(Owned));
		ByName[Definition.Name] = ModelClass;
		return ModelClass;
	}

	// "add" of an ordered set that moves an existing element to the end.
	static void AddLast(std::vector<FNode>& Other, const FNode& Node)
	{
		Other.erase(std::remove(Other.begin(), Other.end(), Node), Other.end());
		Other.push_back(Node);
	}

	// The bases a model has with one more definition: that one first, and the ones it had in their order after it.
	std::vector<FNode> FRegistry::BasesOf(const FModelDef& Definition, const FModelClass& Model, const std::string& App) const
	{
		// Parents: mixins first, then the model itself (the bases it had; a new one has none yet), then 'base' (itself, for base).
		std::vector<st_name> Parents = Definition.Inherit;
		Parents.push_back(Definition.Name);
		Parents.push_back(AttributeNames().Base);
		std::vector<FNode> Bases{FNode{nullptr, &Definition}};
		for (st_name Parent : Parents)
		{
			FModelClass* ParentModelClass = Get(Parent);
			if (!ParentModelClass)
			{
				throw FError("model '" + Model.NameText + "' (app '" + App + "') inherits from unknown model '" + NameToText(Parent) + "'");
			}
			if (Parent == Definition.Name)
			{
				for (const FNode& Other : Model.Bases)
				{
					AddLast(Bases, Other);
				}
				continue;
			}
			if (Model.bAbstract && !ParentModelClass->bAbstract)
			{
				throw FError("abstract model '" + Model.NameText + "' cannot inherit from non-abstract model '" + ParentModelClass->NameText + "'");
			}
			AddLast(Bases, FNode{ParentModelClass, nullptr});
		}
		return Bases;
	}

	void FRegistry::Add(const FModelDef& Definition)
	{
		const std::string App = Definition.App ? Definition.App->Name : "?";
		FModelClass* ModelClass = Get(Definition.Name);
		if (Definition.bExtends)
		{
			RequireExtendable(ModelClass, Definition, App);
		}
		else if (ModelClass)
		{
			throw FError("model '" + ModelClass->NameText + "' is defined by both '" + ModelClass->OriginApp + "' and '" + App +
			             "' (use extend() to add to an existing model)");
		}
		else
		{
			ModelClass = MakeModel(Definition, App);
		}
		ModelClass->Bases = BasesOf(Definition, *ModelClass, App);
	}

	void FRegistry::AddApp(const FAppDef& App)
	{
		Apps.push_back(&App);
		for (const FModelDef& Definition : App.Models)
		{
			Add(Definition);
		}
	}

	// ---- working them out ----

	// What a definition says of who makes a model's records and through what they are reached.
	static void TakeAccessOptions(FModelClass& Model, const FModelDef& Definition)
	{
		if (const FVal* Value = Definition.Attr(AttributeNames().LogAccess))
		{
			Model.bLogAccess = IsTrue(*Value);
		}
		if (const FVal* Value = Definition.Attr(AttributeNames().ParentStore))
		{
			Model.bParentStore = IsTrue(*Value);
		}
		if (const FVal* Value = Definition.Attr(AttributeNames().ByCode))
		{
			Model.bByCode = IsTrue(*Value);
		}
		if (const FVal* Value = Definition.Attr(AttributeNames().Through))
		{
			Model.Through = MakePermanentName(Value->StringValue);
		}
		if (const FVal* Value = Definition.Attr(AttributeNames().AboutField))
		{
			Model.AboutField = MakePermanentName(Value->StringValue);
		}
	}

	// What a model says of itself and what it delegates to: from its own definitions, oldest first.
	static void TakeAttributes(FModelClass* Model)
	{
		Model->Description = Model->NameText;
		Model->Table = Model->NameText;
		std::replace(Model->Table.begin(), Model->Table.end(), '.', '_');
		for (auto FoundEntry = Model->Defs.rbegin(); FoundEntry != Model->Defs.rend(); ++FoundEntry)
		{
			const FModelDef* ModelDef = *FoundEntry;
			if (ModelDef->Name == Model->Name)
			{
				if (const FVal* Value = ModelDef->Attr(AttributeNames().Description))
				{
					Model->Description = Value->StringValue;
				}
				if (const FVal* Value = ModelDef->Attr(AttributeNames().Table))
				{
					Model->Table = Value->StringValue;
				}
				if (const FVal* Value = ModelDef->Attr(AttributeNames().RecName))
				{
					Model->RecName = MakePermanentName(Value->StringValue);
				}
				if (const FVal* Value = ModelDef->Attr(AttributeNames().ParentName))
				{
					Model->TreeParentName = MakePermanentName(Value->StringValue);
				}
				if (const FVal* Value = ModelDef->Attr(AttributeNames().Order))
				{
					Model->OrderSpec = Value->StringValue;
				}
				TakeAccessOptions(*Model, *ModelDef);
			}
			for (const auto& DeclaredDelegate : ModelDef->Delegates)
			{
				auto Found = std::find_if(Model->Delegates.begin(), Model->Delegates.end(), [&](const auto& Delegate)
				{ return Delegate.first == DeclaredDelegate.first; });
				if (Found == Model->Delegates.end())
				{
					Model->Delegates.push_back(DeclaredDelegate);
				}
				else
				{
					Found->second = DeclaredDelegate.second;
				}
			}
		}
	}

	// What a model has from its definitions before any field is looked at: where it stands among them, its options and its methods.
	static void Compose(FModelClass* Model, FInheritance& Inheritance, uint32_t MethodNumbers)
	{
		Model->InheritanceOrder = Inheritance.OrderOf(Model);
		for (const FNode& Node : Model->InheritanceOrder)
		{
			if (Node.Definition)
			{
				Model->Defs.push_back(Node.Definition);
			}
		}
		TakeAttributes(Model);
		Model->Chains.Link(Model->Defs, MethodNumbers);
	}

	// Puts what apps read of a model where they read it.
	static void ShowToApps(FModelClass& Model)
	{
		Model.Abi.name = Model.Name;
		Model.Abi.nfields = static_cast<uint32_t>(Model.Fields.size()); // untested: only an app written in C reads these two
		Model.Abi.flags = Model.bAbstract ? ST_MF_ABSTRACT : 0;         // untested: as above
		Model.Chains.Show(Model.Abi);
		Model.Places.Show(Model.Abi);
	}

	void FRegistry::Setup()
	{
		FInheritance Inheritance;
		MakeOwnTables(Inheritance);
		const uint32_t MethodNumbers = MethodCount() + 1;
		for (const auto& Model : Models)
		{
			Compose(Model.get(), Inheritance, MethodNumbers);
		}
		SetupFields(*this);
		for (const auto& Model : Models)
		{
			Model->Places.MakeTable(Model->Fields);
		}
		SetupRelations(*this);
		for (const auto& Model : Models)
		{ // the order of a link is that of the model it leads to
			Model->Order = ParseOrder(Model.get(), Model->OrderSpec);
		}
		CheckThroughLinks(*this);
		ContextDependents = SetupComputed(*this, Warnings);
		SetupConstraints(*this);
		SetupWatchedSlots(*this);
		SetupRecordRules(*this);
		SetupSettings();
		for (const auto& Model : Models)
		{
			ShowToApps(*Model);
		}
	}

	// ---- what the apps offer each other ----

	void FRegistry::ConnectApps()
	{
		for (const FAppDef* App : Apps)
		{
			for (const FSubDef& Sub : App->Subs)
			{
				Subs[Sub.Event].push_back(Sub);
			}
			for (const FServiceDef& Declared : App->Services)
			{
				Services.emplace(Declared.Name, &Declared);
			}
		}
	}

	const std::vector<FSubDef>* FRegistry::SubscribersOf(st_name Event) const
	{
		const auto Found = Subs.find(Event);
		return Found == Subs.end() ? nullptr : &Found->second;
	}

	const FServiceDef* FRegistry::ServiceOf(st_name Name) const
	{
		const auto Found = Services.find(Name);
		return Found == Services.end() ? nullptr : Found->second;
	}

	std::set<const FServiceDef*> FRegistry::AllServices() const
	{
		std::set<const FServiceDef*> All;
		for (const auto& [Name, Service] : Services)
		{
			All.insert(Service);
		}
		return All;
	}

	const FField::FTargets* FRegistry::WorkedOutFromContext(st_name Key) const
	{
		const auto Found = ContextDependents.find(Key);
		return Found == ContextDependents.end() ? nullptr : &Found->second;
	}

} // namespace Strata::Core
