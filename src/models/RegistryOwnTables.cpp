// A mixin's list declared OwnTable() names an abstract model as the shape of its records; every
// model that takes the mixin gets such a model of its own here, with a table of its own and a
// real link (res_id) to the record, which goes with it. So one model's messages never share a
// table, an index or a lock with another's, and the database itself keeps the link true.
#include <algorithm>
#include <cstddef>
#include <iterator>
#include <ranges>
#include <string>
#include <vector>

#include "models/RegistryParts.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "models/ModelClass.h"
#include "models/Registry.h"

namespace Strata::Core
{

	namespace
	{

		// A list declared OwnTable(), on a model that has it.
		struct FOwnList
		{
			const FModelClass* Owner = nullptr;
			const std::vector<FNode>* Order = nullptr; // the owner's
			const FNode* From = nullptr;               // the definition that declares the list, as it stands there
			const FFieldDef* Field = nullptr;
		};

		// What the list was declared with under this name; null when nothing was.
		const FVal& GivenTo(const FFieldDef& Field, st_name Key)
		{
			static const FVal Nothing;
			const auto Found = std::ranges::find_if(Field.Attributes, [&](const auto& Attr) noexcept
			{ return Attr.first == Key; });
			return Found == Field.Attributes.end() ? Nothing : Found->second;
		}

		// The definition that brought the list to its owner: the oldest of the owner's own that takes from where it is declared.
		const FModelDef* BroughtBy(const FRegistry& Registry, FInheritance& Inheritance, const FOwnList& List)
		{
			const FModelDef* Taking = List.From->Definition;
			for (const FNode& Own : *List.Order)
			{
				if ((Own.Definition != nullptr) && Own.Definition->Name == List.Owner->Name &&
				    std::ranges::any_of(Own.Definition->Inherit, [&](st_name Parent)
				{
					const std::vector<FNode> Above = Inheritance.OrderOf(Registry.Get(Parent));
					return std::ranges::find(Above, *List.From) != Above.end();
				}))
				{
					Taking = Own.Definition;
				}
			}
			return Taking;
		}

		// Of two apps the one set up later. By name: what an app declared in records stands in a definition of its own.
		FAppDef* LaterOf(const FRegistry& Registry, FAppDef* One, FAppDef* Other)
		{
			const std::vector<const FAppDef*>& Apps = Registry.AllApps();
			const auto PlaceOf = [&Apps](const FAppDef* App)
			{ return std::ranges::find(Apps, RequirePointed(App).Name, [](const FAppDef* Each) noexcept -> const std::string&
			  { return Each->Name; }); };
			return PlaceOf(One) > PlaceOf(Other) ? One : Other;
		}

		// Gives the new model the options of the one it is shaped like, but for what is that one's alone.
		void TakeOptions(FModelDef& Definition, const FModelClass& Shape, const std::vector<FNode>& ShapeOrder)
		{
			for (auto FoundEntry : std::views::reverse(ShapeOrder))
			{
				if ((FoundEntry.Definition != nullptr) && FoundEntry.Definition->Name == Shape.Name)
				{
					std::ranges::copy_if(FoundEntry.Definition->Attributes, std::back_inserter(Definition.Attributes), [](const auto& Attr)
					{ return Attr.first != AttributeNames().Abstract && Attr.first != AttributeNames().Table; });
				}
			}
		}

		// The link from each of the new model's records to the one it belongs to, which is also who may reach it.
		void AddLinkToOwner(FModelDef& Definition, const FOwnList& List)
		{
			Definition.Attributes.emplace_back(AttributeNames().Through, FVal::OfStr(NameToText(AttributeNames().ResId)));
			FFieldDef& Link = Definition.Field(AttributeNames().ResId);
			Link.Type = ST_F_MANY2ONE;
			const FVal ToOwner = FVal::OfStr(List.Owner->NameText);
			Link.Attributes = {{AttributeNames().Comodel, ToOwner}, {AttributeNames().Required, FVal::OfInt(1)}, {AttributeNames().Index, FVal::OfInt(1)}, {AttributeNames().Ondelete, FVal::OfInt(ST_OD_CASCADE)}};
			for (const FNode& Own : *List.Order)
			{
				const FVal* Called = (Own.Definition != nullptr) && Own.Definition->Name == List.Owner->Name ? Own.Definition->Attr(AttributeNames().Description) : nullptr;
				if (Called != nullptr)
				{
					Link.Attributes.emplace_back(AttributeNames().Label, *Called);
					break;
				}
			}
		}

		// The model that holds the list's records.
		FModelDef ModelOfList(const FRegistry& Registry, FInheritance& Inheritance, const FOwnList& List)
		{
			const std::string& Wanted = GivenTo(*List.Field, AttributeNames().Comodel).StringValue;
			FModelClass* Shape = Registry.Get(MakePermanentName(Wanted));
			if (List.Field->Type != ST_F_ONE2MANY || (Shape == nullptr) || !Shape->bAbstract)
			{
				throw FError("field '" + NameToText(List.From->Definition->Name) + "." + NameToText(List.Field->Name) + "': OwnTable() belongs on a one2many of an abstract model, which says what its records look like");
			}
			const FModelDef& Bringing = RequirePointed(BroughtBy(Registry, Inheritance, List));
			FModelDef Definition;
			Definition.App = LaterOf(Registry, Bringing.App, List.From->Definition->App); // it comes and goes with the later of the two
			Definition.bFromRecords = Bringing.bFromRecords;
			Definition.Name = MakePermanentName(OwnTableOf(List.Owner, Wanted));
			Definition.Inherit = {Shape->Name};
			TakeOptions(Definition, *Shape, Inheritance.OrderOf(Shape));
			AddLinkToOwner(Definition, List);
			return Definition;
		}

	} // namespace

	void FRegistry::MakeOwnTables(FInheritance& Inheritance)
	{
		const size_t Declared = Models.size(); // those made here have no such list
		for (size_t Index = 0; Index < Declared; ++Index)
		{
			FModelClass* Owner = Models.at(Index).get();
			if (Owner->bAbstract)
			{
				continue;
			}
			const std::vector<FNode> Order = Inheritance.OrderOf(Owner);
			for (const FNode& Node : Order)
			{
				for (size_t At = 0; (Node.Definition != nullptr) && At < Node.Definition->Fields.size(); ++At)
				{
					const FFieldDef& Field = Node.Definition->Fields.at(At);
					if (IsTrue(GivenTo(Field, AttributeNames().OwnTable)))
					{
						const FModelDef& Definition = Made.emplace_back(ModelOfList(*this, Inheritance, {.Owner = Owner, .Order = &Order, .From = &Node, .Field = &Field}));
						Add(Definition);
						FModelClass& Table = RequirePointed(Get(Definition.Name));
						Table.ShapedLike = Definition.Inherit.front();
						Table.ListedBy = RequirePointed(Node.Definition->App).Name;
					}
				}
			}
		}
	}

} // namespace Strata::Core
