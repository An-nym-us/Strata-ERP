// The registry itself: the apps' models taken in one after another, then each worked out step by step, and what is asked of it
// afterwards. What a step does is in the file of its subject, Registry*.cpp beside this one.
#include "models/RegistryParts.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "models/Registry.h"

#include "basics/KeptToTheEnd.h"
#include "basics/Text.h"
#include "basics/Version.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{
	const FKeys& AttributeNames()
	{
		static const TKeptToTheEnd<FKeys> Keys;
		return *Keys; // the numbers of names
	}

	// ---- taking the models in ----

	namespace
	{
		// Whether an app may add to this model; throws otherwise. `Model`: null when there is none of that name.
		void RequireExtendable(const FModelClass* Model, const FModelDef& Definition, const std::string& App)
		{
			const std::string NameText = NameToText(Definition.Name);
			if (Model == nullptr)
			{
				throw FError("app '" + App + "' extends model '" + NameText +
				             "', which no installed app defines (add the defining app to this app's depends)");
			}
			if (Definition.Attr(AttributeNames().Table) != nullptr)
			{
				throw FError("app '" + App + "' cannot change the table of model '" + NameText + "' while extending it");
			}
		}
	} // namespace

	FModelClass* FRegistry::MakeModel(const FModelDef& Definition, const std::string& App)
	{
		auto Owned = std::make_unique<FModelClass>();
		FModelClass* ModelClass = Owned.get();
		ModelClass->ModelRegistry = this;
		ModelClass->Name = Definition.Name;
		ModelClass->NameText = NameToText(Definition.Name);
		ModelClass->OriginApp = App;
		ModelClass->bFromRecords = Definition.bFromRecords;
		ModelClass->Abi.index = NumberAs<uint32_t>(Models.size());
		const FVal* Abs = Definition.Attr(AttributeNames().Abstract);
		ModelClass->bAbstract = (Abs != nullptr) && IsTrue(*Abs);
		const FVal* Passing = Definition.Attr(AttributeNames().Transient);
		ModelClass->bTransient = (Passing != nullptr) && IsTrue(*Passing);
		Models.push_back(std::move(Owned));
		ByName[Definition.Name] = ModelClass;
		return ModelClass;
	}

	namespace
	{
		// "add" of an ordered set that moves an existing element to the end.
		void AddLast(std::vector<FNode>& Other, const FNode& Node)
		{
			std::erase(Other, Node);
			Other.push_back(Node);
		}
	} // namespace

	// The bases a model has with one more definition: that one first, and the ones it had in their order after it.
	std::vector<FNode> FRegistry::BasesOf(const FModelDef& Definition, const FModelClass& Model, const std::string& App) const
	{
		// Parents: mixins first, then the model itself (the bases it had; a new one has none yet), then 'base' (itself, for base).
		std::vector<st_name> Parents = Definition.Inherit;
		Parents.push_back(Definition.Name);
		Parents.push_back(AttributeNames().Base);
		std::vector<FNode> Bases{FNode{.ModelClass = nullptr, .Definition = &Definition}};
		for (const st_name Parent : Parents)
		{
			FModelClass* ParentModelClass = Get(Parent);
			if (ParentModelClass == nullptr)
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
			AddLast(Bases, FNode{.ModelClass = ParentModelClass, .Definition = nullptr});
		}
		return Bases;
	}

	bool IsOptional(const FModelDef& Definition)
	{
		const FVal* const Said = Definition.bExtends ? Definition.Attr(AttributeNames().Optional) : nullptr;
		return (Said != nullptr) && IsTrue(*Said);
	}

	// The optional definitions that waited for this model, in the order of their apps: right after the model itself, so
	// that whatever an app built on theirs adds to it still comes after what they add.
	void FRegistry::AddWaiting(st_name Model)
	{
		const auto IsOfIt = [Model](const FModelDef* Definition) noexcept
		{ return Definition->Name == Model; };
		std::vector<const FModelDef*> Found;
		std::ranges::copy_if(Waiting, std::back_inserter(Found), IsOfIt);
		std::erase_if(Waiting, IsOfIt);
		for (const FModelDef* Definition : Found)
		{
			Add(RequirePointed(Definition));
		}
	}

	// Says which optional definitions are part of nothing, as no installed app has their model.
	void FRegistry::NoteLeftOut()
	{
		for (const FModelDef* Definition : Waiting)
		{
			const std::string App = (Definition->App != nullptr) ? Definition->App->Name : "?";
			Notes.push_back({.App = App, .Text = "app '" + App + "' adds to model '" + NameToText(Definition->Name) + "', which no installed app defines: that part of it is left out until one that does is installed"});
		}
	}

	void FRegistry::Add(const FModelDef& Definition)
	{
		const std::string App = (Definition.App != nullptr) ? Definition.App->Name : "?";
		FModelClass* ModelClass = Get(Definition.Name);
		if ((ModelClass == nullptr) && IsOptional(Definition))
		{
			Waiting.push_back(&Definition);
			return;
		}
		if (Definition.bExtends)
		{
			RequireExtendable(ModelClass, Definition, App);
		}
		else if (ModelClass != nullptr)
		{
			throw FError("model '" + ModelClass->NameText + "' is defined by both '" + ModelClass->OriginApp + "' and '" + App +
			             "' (use extend() to add to an existing model)");
		}
		else
		{
			ModelClass = MakeModel(Definition, App);
		}
		FModelClass& Changed = RequirePointed(ModelClass);
		Changed.Bases = BasesOf(Definition, Changed, App);
		if (!Definition.bExtends)
		{
			AddWaiting(Definition.Name);
		}
	}

	uint64_t FRegistry::NextSerialNumber() noexcept
	{
		static constinit std::atomic<uint64_t> Last{0};
		return ++Last;
	}

	void FRegistry::AddApp(const FAppDef& App)
	{
		Apps.push_back(&App);
		for (const FModelDef& Definition : App.Models)
		{
			Add(Definition);
		}
	}

	void FRegistry::AddDeclared(std::shared_ptr<const FAppDef> Parts)
	{
		for (const FModelDef& Definition : RequirePointed(FromRecords.emplace_back(std::move(Parts)).get()).Models)
		{
			Add(Definition);
		}
	}

	// ---- working them out ----

	namespace
	{
		// What a definition says of who makes a model's records and through what they are reached.
		void TakeAccessOptions(FModelClass& Model, const FModelDef& Definition)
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
			// review: whether models that inherit, are extended or delegate keep these closed on every way a client can call a method
			if (const FVal* Value = Definition.Attr(AttributeNames().CodeMethods))
			{
				for (const std::string& Method : Split(Value->StringValue, ','))
				{
					Model.CodeMethods.insert(MakePermanentName(Method));
				}
			}
			if (const FVal* Value = Definition.Attr(AttributeNames().Through))
			{
				Model.Through = MakePermanentName(Value->StringValue);
			}
			if (const FVal* Value = Definition.Attr(AttributeNames().AboutField))
			{
				Model.AboutField = MakePermanentName(Value->StringValue);
			}
			if (const FVal* Value = Definition.Attr(AttributeNames().InsidersOnly))
			{ // "kind=note"
				const size_t Equals = Value->StringValue.find('=');
				Model.InsidersField = MakePermanentName(Value->StringValue.substr(0, Equals));
				Model.InsidersValue = Equals == std::string::npos ? std::string() : Value->StringValue.substr(Equals + 1);
			}
		}

		// What a model says of itself and what it delegates to: from its own definitions, oldest first.
		void TakeAttributes(FModelClass& Model)
		{
			Model.Description = Model.NameText;
			Model.Table = Model.NameText;
			std::ranges::replace(Model.Table, '.', '_');
			for (auto FoundEntry = Model.Defs.rbegin(); FoundEntry != Model.Defs.rend(); ++FoundEntry)
			{
				const FModelDef& ModelDef = RequirePointed(*FoundEntry);
				if (ModelDef.Name == Model.Name)
				{
					if (const FVal* Value = ModelDef.Attr(AttributeNames().Description))
					{
						Model.Description = Value->StringValue;
					}
					if (const FVal* Value = ModelDef.Attr(AttributeNames().Table))
					{
						Model.Table = Value->StringValue;
					}
					if (const FVal* Value = ModelDef.Attr(AttributeNames().RecName))
					{
						Model.RecName = MakePermanentName(Value->StringValue);
					}
					if (const FVal* Value = ModelDef.Attr(AttributeNames().ParentName))
					{
						Model.TreeParentName = MakePermanentName(Value->StringValue);
					}
					if (const FVal* Value = ModelDef.Attr(AttributeNames().Order))
					{
						Model.OrderSpec = Value->StringValue;
					}
					TakeAccessOptions(Model, ModelDef);
				}
				for (const auto& DeclaredDelegate : ModelDef.Delegates)
				{
					const auto Found = std::ranges::find_if(Model.Delegates, [&](const auto& Delegate) noexcept
					{ return Delegate.first == DeclaredDelegate.first; });
					if (Found == Model.Delegates.end())
					{
						Model.Delegates.push_back(DeclaredDelegate);
					}
					else
					{
						Found->second = DeclaredDelegate.second;
					}
				}
			}
		}

		// What a model has from its definitions before any field is looked at: where it stands among them, its options and its methods.
		void Compose(FModelClass& Model, FInheritance& Inheritance, uint32_t MethodNumbers)
		{
			Model.InheritanceOrder = Inheritance.OrderOf(&Model);
			for (const FNode& Node : Model.InheritanceOrder)
			{
				if (Node.Definition != nullptr)
				{
					Model.Defs.push_back(Node.Definition);
				}
			}
			TakeAttributes(Model);
			Model.Chains.Link(Model.Defs, MethodNumbers);
		}

		// Puts what apps read of a model where they read it.
		void ShowToApps(FModelClass& Model)
		{
			Model.Abi.name = Model.Name;
			Model.Abi.nfields = NumberAs<uint32_t>(Model.Fields.size());      // untested: how many places of a cache an app may look at; it looks at none past them
			Model.Abi.flags = Model.bAbstract ? uint32_t{ST_MF_ABSTRACT} : 0; // untested: only an app written in C reads it
			Model.Chains.Show(Model.Abi);
			Model.Places.Show(Model.Abi);
		}
	} // namespace

	void FRegistry::Setup()
	{
		NoteLeftOut();
		FInheritance Inheritance;
		MakeOwnTables(Inheritance);
		const uint32_t MethodNumbers = MethodCount() + 1;
		for (const auto& Model : Models)
		{
			Compose(*Model, Inheritance, MethodNumbers);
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
		ContextDependents = SetupComputed(*this);
		SetupConstraints(*this);
		SetupWatchedSlots(*this);
		SetupRecordRules(*this);
		SetupSettings();
		WarnOfDeprecated();
		for (const auto& Model : Models)
		{
			ShowToApps(*Model);
		}
	}

	// Says which apps build on something a later Strata no longer has: they override it, or work a field out from it. What an
	// app only reads or calls inside its code is not seen here.
	void FRegistry::WarnOfDeprecated()
	{
		for (const FDeprecated& One : Deprecations())
		{
			const size_t Space = One.What.find(' ');
			const size_t DotAt = One.What.rfind('.');
			const std::string Kind = One.What.substr(0, Space);
			const FModelClass* const Model = Kind == "field" || Kind == "method" ? Get(FindPermanentName(One.What.substr(Space + 1, DotAt - Space - 1))) : nullptr;
			if (Model == nullptr)
			{
				continue;
			}
			const st_name Name = FindPermanentName(One.What.substr(DotAt + 1));
			std::set<std::string> Users;
			std::string Origin;
			if (const FField* const Field = Kind == "field" ? Model->FieldNamed(Name) : nullptr)
			{
				Origin = Field->Apps.front();
				Users.insert(Field->Apps.begin(), Field->Apps.end());
				for (const FField::FTrigger& After : Field->Triggers)
				{
					Users.insert(After.Target->Fields.at(After.Slot).Apps.back());
				}
			}
			else if (const uint32_t Id = Kind == "method" ? MethodFind(Name) : 0; Model->Chains.Has(Id))
			{
				const std::vector<std::string>& Versions = Model->Chains.AppsOf(Id); // the newest first
				Origin = Versions.back();
				Users.insert(Versions.begin(), Versions.end());
			}
			Users.erase(Origin);
			for (const std::string& App : Users)
			{
				Notes.push_back({.App = App, .Text = "app '" + App + "' builds on " + DeprecationOf(Kind, One.What.substr(Space + 1)) + ". Ask whoever made it for a version that does so", .bGoes = true});
			}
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

	const std::string& FRegistry::TableOf(const char* Name) const
	{
		const FModelClass* const Model = Get(FindPermanentName(Name));
		if (Model == nullptr)
		{
			throw FError("no installed app has the model '" + std::string(Name) + "'");
		}
		return Model->Table;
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
