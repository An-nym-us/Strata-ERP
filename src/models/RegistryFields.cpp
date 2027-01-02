// The fields each model has: its own, the ones every model has, and those of the parent models it delegates to; and what can
// only be said of them once every model has its fields.
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <ranges>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

#include "models/RegistryParts.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "models/Registry.h"

namespace Strata::Core
{

	namespace
	{

		// The fields that say when each record was created and last changed, and by which user: every model has them, as in Odoo.
		void AddLogFields(FModelClass* Model)
		{
			if (Model->bAbstract || !Model->bLogAccess)
			{
				return;
			}
			const auto Magic = [&](st_name Name, uint32_t Type, st_name Comodel, const char* Label)
			{
				if (Model->Find(Name) == -1)
				{ // a user who goes leaves the records they made, as a link that may be empty does; a copy is made anew, as every record is
					FField Field;
					Field.Name = Name;
					Field.Type = Type;
					Field.Comodel = Comodel;
					Field.Column = NameToText(Name);
					Field.Label = Label;
					Field.Flags = uint32_t{ST_FF_STORED} | uint32_t{ST_FF_READONLY};
					Field.Apps = {"base"};
					Model->AddField(std::move(Field));
				}
				const FField& Found = Model->RequireField(Name);
				return Found.Type == Type && Found.Comodel == Comodel && Found.Stored() && !Found.Computed() ? static_cast<int>(Found.Slot) : -1;
			};
			Model->CreateDateSlot = Magic(AttributeNames().CreateDate, ST_F_DATETIME, 0, "Created on");
			Model->WriteDateSlot = Magic(AttributeNames().WriteDate, ST_F_DATETIME, 0, "Last Updated on");
			Model->CreateUidSlot = Magic(AttributeNames().CreateUid, ST_F_MANY2ONE, AttributeNames().ResUsers, "Created by"); // base declares the users, and every registry has base
			Model->WriteUidSlot = Magic(AttributeNames().WriteUid, ST_F_MANY2ONE, AttributeNames().ResUsers, "Last Updated by");
		}

		// parent_path, where a model with _parent_store keeps each record's place in its tree; its parent_id must make one.
		void AddParentPath(FModelClass& Model)
		{
			if (!Model.bParentStore)
			{
				return;
			}
			const int Parent = Model.Find(Model.TreeParent());
			const FField* Link = Parent < 0 ? nullptr : &Model.Fields.at(static_cast<size_t>(Parent));
			// untested (without "Link->Type != ST_F_MANY2ONE"): of the fields that lead to records, a many2one alone is stored
			if ((Link == nullptr) || Link->Type != ST_F_MANY2ONE || Link->Comodel != Model.Name || !Link->Stored() || Link->Computed())
			{
				throw FError("model '" + Model.NameText + "' keeps _parent_store, so it needs a stored '" + NameToText(Model.TreeParent()) + "' that leads to its own records");
			}
			if (Model.Find(AttributeNames().ParentPath) == -1)
			{
				FField Field;
				Field.Name = AttributeNames().ParentPath;
				Field.Type = ST_F_CHAR;
				Field.Column = "parent_path";
				Field.Flags = uint32_t{ST_FF_STORED} | uint32_t{ST_FF_READONLY}; // never shown, so with no label; and never copied: the host keeps it
				// untested: an index changes how quickly records are found, never which
				Field.bIndex = true; // speed: PostgreSQL answers "LIKE '1/5/%'" from it only with text_pattern_ops, or where the database sorts as "C"
				Field.Apps = {Model.OriginApp};
				Model.AddField(std::move(Field));
			}
			const FField& Path = Model.RequireField(AttributeNames().ParentPath);
			if (Path.Type != ST_F_CHAR || !Path.Stored() || Path.Computed())
			{
				throw FError("model '" + Model.NameText + "' keeps _parent_store, and its own 'parent_path' is not a stored text field the host can keep");
			}
			// The ids of every record above it, readable or not: a user is never sent it, nor searches by it
			Model.Fields.at(Path.Slot).Flags |= uint32_t{ST_FF_SECRET};
			Model.ParentPathSlot = NumberAs<int>(Path.Slot);
			Model.TreeParentSlot = Parent;
		}

		// What is known once the model has all its fields.
		void FinishModel(FModelClass& Model)
		{
			const int Active = Model.Find(AttributeNames().Active);
			const bool bArchives = Active >= 0 && Model.Fields.at(static_cast<size_t>(Active)).Type == ST_F_BOOL && Model.Fields.at(static_cast<size_t>(Active)).Stored();
			Model.ActiveSlot = bArchives ? Active : -1; // records with it off are archived: searches leave them out
			Model.Defaults.assign(Model.Fields.size(), FVal{});
			Model.ReadBefore = std::make_unique<std::vector<std::atomic<bool>>>(Model.Fields.size());
			for (const FField& Field : Model.Fields)
			{
				Model.Defaults.at(Field.Slot) = Field.DefaultValue;
				if (Model.Find(Field.CurrencyName) != -1)
				{ // a Monetary field with its currency beside it; one kept elsewhere or worked out has no value here to round when the record is made
					Model.MonetarySlots.push_back(Field.Slot);
				}
				if (!Field.ContextKeys.empty() && (!Field.Computed() || Field.Stored()))
				{
					throw FError("field '" + Model.NameText + "." + NameToText(Field.Name) + "': DependsContext() belongs on a computed field that is not stored");
				}
				if (!Field.AddsUp.empty() && (!Field.Computed() || Field.Stored()))
				{
					throw FError("field '" + Model.NameText + "." + NameToText(Field.Name) + "': DependsOnModels() belongs on a computed field that is not stored");
				}
			}

			if ((Model.RecName != 0U) && Model.Find(Model.RecName) < 0)
			{
				throw FError("model '" + Model.NameText + "' names '" + NameToText(Model.RecName) + "' as its record name, but has no such field");
			}
			if ((Model.RecName == 0U) && Model.Find(AttributeNames().Name) >= 0)
			{
				Model.RecName = AttributeNames().Name;
			}
		}

		// Gives every model its fields. A model that delegates needs its parent's first, so one may be done before its turn.
		class FFieldsSetup
		{
		public:
			explicit FFieldsSetup(const FRegistry& Models)
				: Registry(Models)
			{
			}
			FFieldsSetup(const FFieldsSetup&) = delete;
			FFieldsSetup& operator=(const FFieldsSetup&) = delete;
			FFieldsSetup(FFieldsSetup&&) = delete;
			FFieldsSetup& operator=(FFieldsSetup&&) = delete;
			~FFieldsSetup() = default;
			void Setup(FModelClass* Model)
			{
				if (Done.contains(Model))
				{
					return;
				}
				if (!Busy.insert(Model).second)
				{
					throw FError("model '" + Model->NameText + "' delegates to itself");
				}
				FModelClass& Its = RequirePointed(Model);
				AddOwnFields(Its);
				AddLogFields(Model);
				AddParentPath(Its);
				if (!Its.bAbstract)
				{
					AddParentFields(Its);
				}
				FinishModel(Its);
				Done.insert(Model);
			}

		private:
			const FRegistry& Registry;
			std::set<const FModelClass*> Busy{}, Done{};

			// The fields the model's definitions declare, the oldest first.
			static void AddOwnFields(FModelClass& Model)
			{
				std::vector<st_name> Order;
				std::unordered_map<st_name, std::vector<FFieldPiece>> Pieces;
				for (auto& ModelDefinition : std::views::reverse(Model.Defs))
				{
					for (const FFieldDef& FieldDefinition : ModelDefinition->Fields)
					{
						std::vector<FFieldPiece>& Known = Pieces[FieldDefinition.Name];
						if (Known.empty())
						{
							Order.push_back(FieldDefinition.Name);
						}
						Known.push_back(FFieldPiece{.Definition = ModelDefinition, .FieldDefinition = &FieldDefinition});
					}
				}
				for (const st_name Name : Order)
				{
					Model.AddField(ReadField(Model, Name, Pieces[Name]));
				}
			}

			// Delegation: the fields of the parent models, stored on the linked parent record.
			void AddParentFields(FModelClass& Model)
			{
				for (const auto& [Parent, Link] : Model.Delegates)
				{
					const int LinkPosition = Model.Find(Link);
					if (LinkPosition < 0 || Model.Fields.at(static_cast<size_t>(LinkPosition)).Type != ST_F_MANY2ONE)
					{
						throw FError("model '" + Model.NameText + "' delegates to '" + NameToText(Parent) + "' through '" + NameToText(Link) +
						             "', but has no many2one field with that name");
					}
					Model.Fields.at(static_cast<size_t>(LinkPosition)).Flags |= uint32_t{ST_FF_REQUIRED};
					FModelClass* ParentModelClass = Registry.Get(Parent);
					if (ParentModelClass == nullptr)
					{
						throw FError("model '" + Model.NameText + "' delegates to unknown model '" + NameToText(Parent) + "'");
					}
					Setup(ParentModelClass);
					for (const FField& ParentField : ParentModelClass->Fields)
					{
						if (Model.Find(ParentField.Name) != -1)
						{
							continue; // redefined locally
						}
						FField Field = ParentField;
						Field.Flags = uint32_t{ST_FF_INDIRECT} | (ParentField.Flags & (uint32_t{ST_FF_READONLY} | uint32_t{ST_FF_SECRET})); // what watches it is tied later, to each
						Field.bInherited = true;
						Field.ViaLink = Link;
						Field.ParentModel = Parent;
						Field.bHasDefault = false;
						Field.ContextKeys.clear(); // the parent holds the value, and works it out again itself
						Field.AddsUp.clear();
						Model.AddField(std::move(Field));
					}
				}
			}
		};

		// The field a related one reads, at the end of its path, or the first one on the way that is related itself.
		const FField& EndOf(const FRegistry& Registry, const FModelClass* Model, const FField& Field)
		{
			if (Field.bInherited)
			{ // a copy of a delegated parent's field
				return RequirePointed(Registry.Get(Field.ParentModel)).RequireField(Field.Name);
			}
			const std::string Where = WhereOf(RequirePointed(Model), Field);
			const FModelClass* CurrentModel = Model;
			for (size_t Index = 0;; ++Index)
			{
				const FModelClass& Holder = RequirePointed(CurrentModel);
				const FField* const Found = Holder.FieldNamed(Field.Related.at(Index));
				if (Found == nullptr)
				{
					throw FError(Where + " reads '" + NameToText(Field.Related.at(Index)) + "', but model '" + Holder.NameText + "' has no such field");
				}
				const FField& Other = *Found;
				if (Other.Type == ST_F_RELATED || Index + 1 == Field.Related.size())
				{
					return Other;
				}
				if (Other.Type != ST_F_MANY2ONE)
				{
					throw FError(Where + " goes through '" + Holder.NameText + "." + NameToText(Other.Name) + "', which is not a many2one link");
				}
				CurrentModel = Registry.Get(Other.Comodel);
				if (CurrentModel == nullptr)
				{
					throw FError(Where + " goes through model '" + NameToText(Other.Comodel) + "', which no installed app defines");
				}
			}
		}

		// A related field is what the field it reads is.
		void TakeAfter(FField& Field, const FField& End)
		{
			Field.Type = End.Type;
			Field.Comodel = End.Comodel;
			Field.Selection = End.Selection;
			Field.ModelsWith = End.ModelsWith;
			Field.Flags |= End.Flags & uint32_t{ST_FF_SECRET}; // a secret read through a link is as secret
			Field.bEndsReadOnly = Field.bWriteThrough && End.IsReadOnly();
			if (Field.Groups.empty())
			{
				Field.Groups = End.Groups; // and a field kept for some roles is kept for them here too
			}
		}

		// A related field takes the type of the field its path ends at. That field may
		// be on any model, and may itself be related, so this runs once every model has
		// its fields, and goes round until nothing is left to settle.
		void ResolveRelated(const FRegistry& Registry)
		{
			for (;;)
			{
				bool bProgress = false;
				std::string Waiting;
				for (const auto& Up : Registry.AllModels())
				{
					for (FField& Field : Up->Fields)
					{
						if (Field.Type != ST_F_RELATED)
						{
							continue;
						}
						const FField& End = EndOf(Registry, Up.get(), Field);
						if (End.Type == ST_F_RELATED)
						{
							Waiting = WhereOf(*Up, Field);
							continue;
						}
						if (IsMany(End.Type))
						{
							throw FError(WhereOf(*Up, Field) + " ends at a list of records, which a related field cannot hold");
						}
						TakeAfter(Field, End);
						bProgress = true;
					}
				}
				if (Waiting.empty())
				{
					return;
				}
				if (!bProgress)
				{
					throw FError(Waiting + " is a related field that, through other related fields, reads itself");
				}
			}
		}

		// A field declared ModelsWith() offers every model with records of its own that takes the mixin.
		void FillModelChoices(const FRegistry& Registry)
		{
			for (const auto& Model : Registry.AllModels())
			{
				for (FField& Field : Model->Fields)
				{
					const st_name Mixin = Field.ModelsWith;
					for (const auto& One : Registry.AllModels())
					{
						const bool bTakes = (Mixin != 0U) && !One->bAbstract && std::any_of(One->InheritanceOrder.begin(), One->InheritanceOrder.end(), [Mixin](const FNode& Node)
						{ return Node.ModelClass && Node.ModelClass->Name == Mixin; });
						if (bTakes)
						{
							Field.Selection.emplace_back(One->NameText, One->Description);
						}
					}
				}
			}
		}

	} // namespace

	void SetupFields(const FRegistry& Registry)
	{
		FFieldsSetup Fields(Registry);
		for (const auto& Model : Registry.AllModels())
		{
			Fields.Setup(Model.get());
		}
		ResolveRelated(Registry);
		FillModelChoices(Registry);
	}

} // namespace Strata::Core
