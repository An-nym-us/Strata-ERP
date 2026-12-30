// Making a form's smart buttons out of the links other models have to its own (LinkedButtons.h).
#include "views/LinkedButtons.h"
#include "access/Access.h"
#include "basics/Text.h"
#include "basics/Texts.h"
#include "basics/Values.h"
#include "models/ModelClass.h"
#include "models/Registry.h"
#include "records/Environment.h"
#include "views/ViewForUser.h"

#include <Strata/BaseModels.h>
#include <pugixml.hpp>

#include <algorithm>
#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{
	std::string TextOf(const FRecordset& Record, std::string_view Field)
	{
		const FValue Value = Record.Get(Field);
		return Value.IsNull() ? std::string() : std::string(Value.AsStr());
	}

	namespace
	{
		// Calls `See` for every element of a form that is about its own records: not what stands inside a field, which is
		// about the records the field lists.
		template <typename FSee>
		void EachOwnElement(const pugi::xml_node& Node, const FSee& See)
		{
			for (const pugi::xml_node& Child : Node.children())
			{
				if (Child.type() == pugi::node_element)
				{
					See(Child);
					if (std::string_view(Child.name()) != "field")
					{
						EachOwnElement(Child, See);
					}
				}
			}
		}

		bool IsLinkedButton(const pugi::xml_node& Node)
		{
			return std::string_view(Node.name()) == "button" && std::string_view(Node.attribute("type").value()) == "linked";
		}

		// How the records of a model are opened: the window action there is for all of them, and what it is called.
		struct FOpened
		{
			st_id Action = 0;  // none: its only actions show some of them
			std::string Label; // in the language of the work
		};

		// What the text of a window action is called in the language of the work. Its name is kept for translators under the
		// name its app gave it.
		std::string NameOfAction(const Strata::FEnv& System, const FRecordset& Action)
		{
			const std::string Source = TextOf(Action, "name");
			const FRecordset Given = GLang.IsEmpty() ? FRecordset() : Base::Search(System["ir.model.data"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = "ir.actions.act_window"}, {.Field = "res_id", .OperatorCode = ST_EQ, .Value = Action.Id()}}.Limit(1));
			const std::string* const Text = Given.IsEmpty() ? nullptr : TextFor(GLang, "ir.actions.act_window", TextOf(Given, "module") + "." + TextOf(Given, "name"), Source);
			return Text != nullptr ? *Text : Source;
		}

		// How the records of each of these models are opened; a model no window action opens is not among them. An action
		// made for one record (its domain asks for active_id) or for a window over a screen does not count.
		std::map<const FModelClass*, FOpened> HowOpened(const Strata::FEnv& System, const std::set<const FModelClass*>& Models)
		{
			std::map<const FModelClass*, FOpened> Out;
			std::optional<FDomain> OfThese;
			for (const FModelClass* const Model : Models)
			{
				const FDomain OfOne{{.Field = "res_model", .OperatorCode = ST_EQ, .Value = Model->NameText}};
				OfThese = OfThese ? *OfThese || OfOne : OfOne;
			}
			if (!OfThese) // untested (never so): a search for nothing
			{
				return Out;
			}
			for (const FRecordset&& Action : Base::Search(System["ir.actions.act_window"], OfThese->OrderBy("id")))
			{
				const std::string Domain = TextOf(Action, "domain");
				if (TextOf(Action, "target") == "new" || HasPart(Domain, "active_id"))
				{
					continue;
				}
				const auto Of = std::ranges::find(Models, TextOf(Action, "res_model"), &FModelClass::NameText);
				FOpened& Opened = Out.try_emplace(*Of, FOpened{.Action = 0, .Label = DeclaredText(*Of, "model", (*Of)->Description)}).first->second;
				if (Opened.Action == 0 && (Domain.empty() || Domain == "[]"))
				{
					Opened = {.Action = Action.Id(), .Label = NameOfAction(System, Action)};
				}
			}
			return Out;
		}

		// Whether a field keeps links to other records: in its own column, or in a table of pairs. Either is asked by an index.
		bool KeepsLinks(const FField& Field) noexcept
		{
			return (Field.Type == ST_F_MANY2ONE && Field.Stored()) || (Field.Type == ST_F_MANY2MANY && !Field.Computed());
		}

		// Whether a link makes its model's button by itself. Not the company a record is of, nor one that is only taken over
		// from a record between the two, nor the link a record keeps part of itself behind (a user's contact).
		bool IsLinkOfItsOwn(const FModelClass* Owner, const FField& Link)
		{
			static const st_name Company = MakePermanentName("company_id");
			const FModelClass& Its = RequirePointed(Owner);
			return Link.Related.empty() && Link.Name != Company && !Its.IsKeptByHost(NumberAs<int>(Link.Slot)) &&
			       std::ranges::none_of(Its.Delegates, [&](const auto& Delegate)
			{ return Delegate.second == Link.Name; });
		}

		// Whether a model's records are lines of another record than one of `Of`'s: deleted with it, never without one. They are
		// looked at there, and a button for them on whatever else a line names would only be in the way.
		bool IsPartOfAnother(const FModelClass* Owner, const FModelClass* Of)
		{
			return std::ranges::any_of(Owner->Fields, [&](const FField& One)
			{ return One.Type == ST_F_MANY2ONE && One.Stored() && One.Required() && One.Related.empty() && One.Ondelete == ST_OD_CASCADE && One.LinkedModel != Of; });
		}

		// The links that get a button by themselves: of every other model a person can look at, its first link to this one.
		std::vector<FLinkFrom> LinksByThemselves(FEnv* Reader, const FModelClass* Model, const std::set<const FModelClass*>& Shown)
		{
			std::vector<FLinkFrom> Out;
			FField::FTargets Links = Model->Referrers;
			Links.insert(Links.end(), Model->RelDependents.begin(), Model->RelDependents.end());
			for (const auto& [Owner, Slot] : Links)
			{
				const FLinkFrom Link{.Owner = Owner, .Field = &Owner->Fields.at(Slot)};
				const bool bRecords = Owner != Model && !Owner->bAbstract && !Owner->bTransient && Owner->Through == 0U;
				const bool bHasOne = Shown.contains(Owner) || std::ranges::find(Out, Owner, &FLinkFrom::Owner) != Out.end();
				if (bRecords && !bHasOne && IsLinkOfItsOwn(Owner, *Link.Field) && !IsPartOfAnother(Owner, Model) && IsLinkShown(Reader, Link))
				{
					Out.push_back(Link);
				}
			}
			return Out;
		}

		// Whether the records of a model stand in a tree that this link can be followed down.
		bool CountsBelow(const FModelClass* Model, const FField& Link)
		{
			const FModelClass& Tree = RequirePointed(Model);
			const FField* const Above = Tree.FieldNamed(Tree.TreeParent());
			return Link.Type == ST_F_MANY2ONE && Above != nullptr && Above->Type == ST_F_MANY2ONE && Above->Stored() && Above->LinkedModel == Model;
		}

		void SetWhereEmpty(pugi::xml_node Button, const char* Attribute, const std::string& Value)
		{
			if (std::string_view(Button.attribute(Attribute).value()).empty())
			{
				Button.remove_attribute(Attribute);
				Button.append_attribute(Attribute).set_value(Value.c_str());
			}
		}

		// Puts into a button what a client draws and opens it by, where the view does not say it: what it is called, and, for one
		// with no action of its own (action="%(...)d", made for one record), the action for all of the model's records, what the link
		// itself is called ("Customer"), and how it is followed (RecordsBehind).
		void Describe(pugi::xml_node Button, const FModelClass* Model, const FLinkFrom& Link, const FOpened* Opened)
		{
			SetWhereEmpty(Button, "string", Opened != nullptr ? Opened->Label : DeclaredText(Link.Owner, "model", Link.Owner->Description));
			if (!Button.attribute("action").empty())
			{
				return;
			}
			if (Opened != nullptr && Opened->Action != 0)
			{
				SetWhereEmpty(Button, "opens", std::to_string(Opened->Action));
			}
			SetWhereEmpty(Button, "link-string", DeclaredText(Link.Owner, "field." + NameToText(Link.Field->Name), Link.Field->Label));
			const char* const ByLink = Link.Field->Type == ST_F_MANY2ONE ? "=" : "in";
			SetWhereEmpty(Button, "follows", CountsBelow(Model, *Link.Field) ? "child_of" : ByLink);
		}

		// The buttons the view names that this user gets; the others are taken out. "invisible" that always holds is how an app
		// takes one away for everybody; the system is given it all the same, for whoever arranges the view (Studio).
		std::vector<std::pair<pugi::xml_node, FLinkFrom>> NamedButtons(FEnv* Reader, const pugi::xml_node& Form, const FModelClass* Model)
		{
			std::vector<pugi::xml_node> Found;
			EachOwnElement(Form, [&](const pugi::xml_node& Node)
			{
				if (IsLinkedButton(Node))
				{
					Found.push_back(Node);
				}
			});
			std::vector<std::pair<pugi::xml_node, FLinkFrom>> Out;
			for (pugi::xml_node Button : Found)
			{
				const std::string_view Hidden = Button.attribute("invisible").value();
				const FLinkFrom Link = LinkNamed(*RequirePointed(Model).ModelRegistry, Model, Button.attribute("name").value());
				const bool bTakenAway = !Reader->bAsSystem && (Hidden == "1" || Hidden == "True");
				if (Link.Owner != nullptr && !bTakenAway && IsLinkShown(Reader, Link))
				{
					if (IsHiddenWindow(Reader, Button.attribute("action").value()))
					{ // it opens the usual window then
						Button.remove_attribute("action");
					}
					Out.emplace_back(Button, Link);
				}
				else
				{
					Button.parent().remove_child(Button);
				}
			}
			return Out;
		}

		// The form's button box, made where it has none: at the top of its sheet, or under its header.
		pugi::xml_node BoxFor(pugi::xml_node Form)
		{
			pugi::xml_node Box = ButtonBoxOf(Form);
			if (!Box.empty())
			{
				return Box;
			}
			pugi::xml_node Sheet = Form.child("sheet");
			const pugi::xml_node Header = Form.child("header");
			if (!Sheet.empty())
			{
				Box = Sheet.prepend_child("div");
			}
			else
			{
				Box = Header.empty() ? Form.prepend_child("div") : Form.insert_child_after("div", Header);
			}
			Box.append_attribute("name").set_value("button_box");
			Box.append_attribute("class").set_value("oe_button_box");
			return Box;
		}
	} // namespace

	FLinkFrom LinkNamed(const FRegistry& Registry, const FModelClass* To, std::string_view Name)
	{
		const size_t DotAt = Name.rfind('.');
		const st_name Named = DotAt == std::string_view::npos ? 0 : FindPermanentName(Name.substr(0, DotAt));
		FModelClass* const Owner = Named != 0U ? Registry.Get(Named) : nullptr;
		const FField* const Field = Owner != nullptr ? Owner->FieldNamed(FindPermanentName(Name.substr(DotAt + 1))) : nullptr;
		const bool bLink = Field != nullptr && KeepsLinks(*Field) && Field->LinkedModel == To;
		// Who made a record and who changed it last is asked of no index: counting it would read the whole table.
		return bLink && !Owner->bAbstract && !Owner->IsKeptByHost(NumberAs<int>(Field->Slot)) ? FLinkFrom{.Owner = Owner, .Field = Field} : FLinkFrom();
	}

	bool IsLinkShown(FEnv* Env, const FLinkFrom& Link)
	{
		return IsOperationAllowed(Env, Link.Owner, ST_PERM_READ) && FieldShown(Env, Link.Owner, *Link.Field);
	}

	FDomain RecordsBehind(const FModelClass* Model, const FLinkFrom& Link, st_id Id)
	{
		const std::string Name = NameToText(Link.Field->Name);
		const std::vector<st_id> One{Id};
		return CountsBelow(Model, *Link.Field) ? FDomain{{.Field = Name, .OperatorCode = ST_CHILD_OF, .Value = Id}} : FDomain{{.Field = Name, .OperatorCode = ST_IN, .Value = FValue::Ids(One)}};
	}

	pugi::xml_node ButtonBoxOf(const pugi::xml_node& Form)
	{
		pugi::xml_node Out;
		EachOwnElement(Form, [&](const pugi::xml_node& Node)
		{
			if (Out.empty() && std::string_view(Node.name()) == "div" && std::string_view(Node.attribute("name").value()) == "button_box")
			{
				Out = Node;
			}
		});
		return Out;
	}

	std::set<const FModelClass*> ModelsWithButtons(const Strata::FEnv& System, const pugi::xml_node& Form, const FModelClass* Model)
	{
		const FModelClass& Its = RequirePointed(Model);
		std::set<const FModelClass*> Out;
		std::vector<st_id> Actions;
		EachOwnElement(Form, [&](const pugi::xml_node& Node)
		{
			const std::string_view Tag = Node.name();
			const std::string_view Type = Node.attribute("type").value();
			const char* const Name = Node.attribute("name").value();
			if (Tag == "field")
			{
				const FField* const Field = Its.FieldNamed(FindPermanentName(Name));
				if (Field != nullptr && (Field->Type == ST_F_ONE2MANY || Field->Type == ST_F_MANY2MANY))
				{
					Out.insert(Field->LinkedModel);
				}
			}
			else if (IsLinkedButton(Node))
			{
				Out.insert(LinkNamed(*Its.ModelRegistry, Model, Name).Owner);
			}
			else if (Tag == "button" && Type == "action")
			{
				Actions.push_back(WholeNumber(Name).value_or(0));
			}
		});
		for (const FRecordset&& Action : System["ir.actions.act_window"].Browse(Actions).Exists())
		{
			Out.insert(Its.ModelRegistry->Get(FindPermanentName(TextOf(Action, "res_model"))));
		}
		return Out;
	}

	void PutLinkedButtons(FEnv* Reader, const Strata::FEnv& System, pugi::xml_node Form, const FModelClass* Model, const std::set<const FModelClass*>& Shown)
	{
		std::vector<std::pair<pugi::xml_node, FLinkFrom>> const Buttons = NamedButtons(Reader, Form, Model);
		const bool bNamedAlone = Model->bTransient || Model->bAbstract || std::string_view(Form.attribute("smart_buttons").value()) == "0";
		const std::vector<FLinkFrom> Others = bNamedAlone ? std::vector<FLinkFrom>() : LinksByThemselves(Reader, Model, Shown);
		std::set<const FModelClass*> Owners;
		for (const auto& [Button, Link] : Buttons)
		{
			Owners.insert(Link.Owner);
		}
		for (const FLinkFrom& Link : Others)
		{
			Owners.insert(Link.Owner);
		}
		const std::map<const FModelClass*, FOpened> Opened = HowOpened(System, Owners);
		for (const auto& [Button, Link] : Buttons)
		{
			const auto How = Opened.find(Link.Owner);
			Describe(Button, Model, Link, How == Opened.end() ? nullptr : &How->second);
		}
		for (const FLinkFrom& Link : Others)
		{
			if (const auto How = Opened.find(Link.Owner); How != Opened.end()) // what no window action opens is nobody's to look through
			{
				pugi::xml_node Button = BoxFor(Form).append_child("button");
				Button.append_attribute("type").set_value("linked");
				Button.append_attribute("made").set_value("1"); // in no view: what changes views (Studio) leaves it out
				Button.append_attribute("name").set_value((Link.Owner->NameText + "." + NameToText(Link.Field->Name)).c_str());
				Describe(Button, Model, Link, &How->second);
			}
		}
	}

} // namespace Strata::Core
