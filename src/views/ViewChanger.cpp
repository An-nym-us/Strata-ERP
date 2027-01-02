// Changing a view's XML (ViewChanger.h): what a change holds is put inside, before, after or in place of the element it
// names, or changes its attributes; in a replace, "$0" stands for a copy of the element replaced.
#include "views/ViewChanger.h"
#include "basics/Text.h"
#include "views/ElementSearch.h"
#include "views/InheritedViews.h"
#include "views/ViewMarks.h"
#include "views/WholeXml.h"
#include "views/XmlShape.h"

#include <Strata/Sdk.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <iterator>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		// A name an element or attribute may have, kept to plain letters: a letter, _ or : first,
		// then those, digits, - and . (XML allows more; no view needs them).
		bool IsXmlName(std::string_view Name)
		{
			const auto Starts = [](char Character) noexcept
			{ return std::isalpha(NumberCutTo<unsigned char>(Character)) || Character == '_' || Character == ':'; };
			return !Name.empty() && Starts(Name.front()) && std::ranges::all_of(Name.substr(1), [&](char Character) noexcept
			{ return Starts(Character) || std::isdigit(NumberCutTo<unsigned char>(Character)) || Character == '-' || Character == '.'; });
		}

		// The words of a list like class="a b", parted by `Separator`, without the spaces around them.
		// An empty separator parts nothing (Odoo's Python refuses it too), and would never move on.
		std::vector<std::string> WordsOfList(std::string_view Text, std::string_view Separator)
		{
			if (Separator.empty())
			{
				throw FError("<attribute separator=\"\"> is empty; leave it out for ',' or write the one the words are parted by");
			}
			std::vector<std::string> Out;
			for (size_t At = 0; At <= Text.size();)
			{
				const size_t End = std::min(Text.find(Separator, At), Text.size());
				std::string_view One = Text.substr(At, End - At);
				while (!One.empty() && One.front() == ' ')
				{
					One.remove_prefix(1);
				}
				while (!One.empty() && One.back() == ' ')
				{
					One.remove_suffix(1);
				}
				if (!One.empty())
				{
					Out.emplace_back(One);
				}
				At = End + Separator.size();
			}
			return Out;
		}

		// A list of words, like class="a b", after a change that takes some out and puts some in.
		std::string ChangedList(const pugi::xml_attribute& Had, const pugi::xml_node& Change)
		{
			const std::string Separator = Change.attribute("separator").as_string(",");
			const std::vector<std::string> Removed = WordsOfList(Change.attribute("remove").value(), Separator);
			const std::set<std::string_view> Gone(Removed.begin(), Removed.end());
			std::vector<std::string> Items = WordsOfList(Had.value(), Separator);
			std::erase_if(Items, [&](const std::string& Item)
			{ return Gone.contains(Item); });
			std::set<std::string> There(Items.begin(), Items.end());
			for (const std::string& Added : WordsOfList(Change.attribute("add").value(), Separator))
			{
				if (There.insert(Added).second)
				{
					Items.push_back(Added);
				}
			}
			std::string Value;
			for (const std::string& Item : Items)
			{
				Value += (Value.empty() ? "" : Separator) + Item;
			}
			return Value;
		}

		constexpr const char* NoOne = "|"; // a list that asks for a role nobody has: what an empty one means

		// The lists of roles in what and_groups says. One that names no role is for nobody, as groups="" is.
		std::vector<std::string> ListsWritten(std::string_view Written)
		{
			std::vector<std::string> Lists = Split(Written, ';');
			if (Lists.empty())
			{
				Lists.emplace_back(NoOne);
			}
			for (std::string& List : Lists)
			{
				if (Split(List, ',').empty())
				{
					List = NoOne;
				}
			}
			return Lists;
		}

		// The lists of roles an element asks for (RoleLists), counted: each role in them is kept by itself.
		std::vector<std::string> CountedRoleLists(const pugi::xml_node& Node, FViewWork& Work)
		{
			Work.CountWords(std::string_view(Node.attribute("groups").value()).size() + std::string_view(Node.attribute("and_groups").value()).size());
			return RoleLists(Node);
		}

		// Asks for more roles on an element, beside those it asks for already: each list is one more its reader has to pass.
		void AddRoleLists(const pugi::xml_node& Node, const std::vector<std::string>& Lists, FViewWork& Work)
		{
			const std::vector<std::string> Held = CountedRoleLists(Node, Work);
			std::set<std::string_view> There(Held.begin(), Held.end());
			std::string Written = Node.attribute("and_groups").value();
			for (const std::string& List : Lists)
			{
				if (There.insert(List).second)
				{
					Written += (Written.empty() ? "" : ";") + List;
				}
			}
			Work.CountWords(Written.size());
			if (!Written.empty())
			{
				WriteAttribute(Node, "and_groups", Written);
			}
		}

		// Whether an element is there for whom a field of the model is: the field itself, and its label.
		bool IsOfField(const pugi::xml_node& Node)
		{
			return std::string_view(Node.name()) == "field" || std::string_view(Node.name()) == "label";
		}

		// The elements around one, inside the outermost, whose roles are never asked: whoever may read the records may have
		// their view.
		std::vector<pugi::xml_node> Around(const pugi::xml_node& Node)
		{
			std::vector<pugi::xml_node> Out;
			for (pugi::xml_node Holder = Node.parent(); (Holder != nullptr) && Holder.parent().type() == pugi::node_element; Holder = Holder.parent())
			{
				Out.push_back(Holder);
			}
			return Out;
		}

		// A layer's change of which field an element is for: what the element says would go to those the first is hidden from.
		void RefuseOtherField(const pugi::xml_node& Target, std::string_view Name)
		{
			if (IsOfField(Target) && (Name == "name" || Name == "for"))
			{
				throw FError("a layer cannot change which field " + DescribeElement(Target) + " is for; it puts another element in its place");
			}
		}

		// Whether a layer's change of an attribute is of the roles, and made: it may ask for more roles, never for fewer or for
		// others instead.
		bool NarrowRoles(const pugi::xml_node& Target, std::string_view Name, const pugi::xml_node& Change, FViewWork& Work)
		{
			if (Name == "groups")
			{
				throw FError("a layer cannot change the roles an element is for (groups); it asks for more of them with and_groups");
			}
			if (Name != "and_groups")
			{
				return false;
			}
			if ((Change.attribute("add") != nullptr) || (Change.attribute("remove") != nullptr))
			{
				throw FError("a layer writes and_groups as a whole list, which is asked beside those there are; add and remove would change one of those");
			}
			AddRoleLists(Target, ListsWritten(Change.text().get()), Work);
			return true;
		}

		// <attribute name="class" add="wide"/>: one attribute of an element set, changed or, where nothing is left of it, taken out.
		void ChangeAttribute(pugi::xml_node Target, const pugi::xml_node& Change, FViewWork& Work)
		{
			const char* Name = Change.attribute("name").value();
			if (!IsXmlName(Name))
			{ // written as it is given, a name like 'x="1" readonly' would add attributes of its own to what a client is sent
				throw FError("<attribute name=\"" + std::string(Name) + "\"> is not a name an attribute can have");
			}
			std::string Value = Change.text().get();
			if ((Change.attribute("add") != nullptr) || (Change.attribute("remove") != nullptr))
			{
				const pugi::xml_attribute Had = Target.attribute(Name);
				Work.CountWords(std::string_view(Had.value()).size());
				Value = ChangedList(Had, Change);
			}
			if (Value.empty())
			{
				Target.remove_attribute(Name);
			}
			else
			{
				WriteAttribute(Target, Name, Value);
			}
		}

		// The elements under a change whose whole text is "$0": each gets a copy of the element being replaced there.
		struct FReplacedCopies : pugi::xml_tree_walker
		{
			std::vector<pugi::xml_node> Found{};

			bool for_each(pugi::xml_node& Node) override
			{
				if (Node.type() == pugi::node_element && std::string_view(Node.text().get()) == "$0")
				{
					Found.push_back(Node);
				}
				return true;
			}
		};

	} // namespace

	std::string DescribeElement(const pugi::xml_node& Node)
	{
		constexpr size_t Longest = 500; // bytes: one attribute may hold as much as a view does, and is said of every change left out
		std::string Out = std::string("<") + Node.name();
		for (const pugi::xml_attribute& Attribute : Node.attributes())
		{
			if (IsMark(Attribute.name()))
			{
				continue;
			}
			Out += std::string(" ") + Attribute.name() + "=\"" + Attribute.value() + "\"";
		}
		return Out.size() > Longest ? std::string(CutAtLetter(Out, Longest)) + "...>" : Out + ">";
	}

	void RemoveElement(const pugi::xml_node& Node)
	{
		const pugi::xml_node Holder = Node.parent(); // none: it is the document, and stays
		for (pugi::xml_node At = (Holder != nullptr) ? Node : Holder; At != Holder;)
		{
			if (const pugi::xml_node Inner = At.first_child())
			{
				At = Inner;
				continue;
			}
			pugi::xml_node Around = At.parent();
			Around.remove_child(At);
			At = Around;
		}
	}

	std::vector<std::string> RoleLists(const pugi::xml_node& Node)
	{
		std::vector<std::string> Lists;
		if (const pugi::xml_attribute Beside = Node.attribute("and_groups"))
		{
			Lists = ListsWritten(Beside.value());
		}
		if (const pugi::xml_attribute Own = Node.attribute("groups"))
		{
			std::string Written = Split(Own.value(), ',').empty() ? NoOne : Own.value();
			std::ranges::replace(Written, ';', '|'); // no role has either in its name; kept, it would part this list in two that ask for less
			Lists.insert(Lists.begin(), std::move(Written));
		}
		return Lists;
	}

	// In position="replace", an element whose text is exactly "$0" gets a deep copy of the element being replaced
	// where that text was: how a change wraps what it replaces. A copy is counted against what the changes may cost,
	// and the change is checked after each one, so that many "$0", or a chain of views that each double an element,
	// runs into the limits instead of taking memory without end.
	// A copy is charged its nodes and characters before it is made, and the rest of the shape once after.
	// MostViewWork alone would let the change grow to tens of millions of nodes before it stopped,
	// while the view placed from it would be refused only after all of it was copied. It is the change that is
	// measured, before its copies are placed, so replacing the root with a wrapper is not counted twice.
	void FViewChanger::CopyReplaced(const pugi::xml_node& Target, const pugi::xml_node& Spec)
	{
		pugi::xml_node Change = Spec;
		FReplacedCopies Copies;
		Change.traverse(Copies);
		pugi::xml_node Whole = Spec;
		while ((Whole.parent() != nullptr) && Whole.parent().type() != pugi::node_document)
		{
			Whole = Whole.parent();
		}
		// Nodes and characters only add up, so they are counted before each copy; how deep and how wide it went, and what
		// reading every element's text copies, are measured once, after the copies. Measuring all of it after each copy took
		// a time that grew with the square of the copies.
		// untested: the counting before each copy changes only how soon a change too big is stopped, not whether; a test of
		// how soon would fail on a busy computer. What is refused is seen by the check after the copies.
		const FXmlShape Copied = XmlShape(Target);
		FXmlShape Growing = XmlShape(Whole);
		// untested: as above
		Growing.DeepText = 0;
		Work.CountLook(Growing); // it may be far larger than the view, and is gone through for each replace
		const char* const What = "the changes, with their copies, are";
		for (pugi::xml_node& Node : Copies.Found)
		{
			Work.CountCopy(Target);
			// untested: as above
			Growing.Nodes += Copied.Nodes;
			// untested: as above
			Growing.Characters += Copied.Characters;
			// untested: as above
			if (const std::string Problem = ShapeProblem(Growing, What); !Problem.empty())
			{
				// untested: as above
				throw FError(Problem);
			}
			Node.text().set("");
			AppendWholeCopy(Node, Target);
		}
		if (const std::string Problem = ShapeProblem(XmlShape(Whole), What); !Problem.empty())
		{
			throw FError(Problem);
		}
	}

	// The element of the view a change names, unless it is kept from whoever asks (HideFrom).
	pugi::xml_node FViewChanger::Find(const pugi::xml_node& Spec, const FXmlShape& Shape)
	{
		const pugi::xml_node Found = FindElement(Document, Shape, Spec, Work);
		return (Found != nullptr) && IsKept && IsKept(Found) ? pugi::xml_node() : Found;
	}

	// The element a child written <xpath expr="..." position="move"/> takes from where it is; none for any other child.
	pugi::xml_node FViewChanger::FindMoved(const pugi::xml_node& Child, EChangedBy By)
	{
		if (Child.type() != pugi::node_element || std::string_view(Child.attribute("position").value()) != "move")
		{
			return {};
		}
		const pugi::xml_node Moved = Find(Child, XmlShape(Document));
		if (!Moved)
		{
			throw FMissingPart("the element to move, " + DescribeElement(Child) + ", was not found");
		}
		if (By == EChangedBy::Layer && Moved.type() != pugi::node_element)
		{
			throw FError("a layer moves elements only, and " + DescribeElement(Child) + " names a text: it cannot say for whom it is");
		}
		return Moved;
	}

	// A layer took an element out of the ones in `Was`: the roles of each it is no longer inside go with it, all at once.
	// Out of a field or its label it cannot: those may be hidden by the roles of the field itself, which the view does not hold.
	void FViewChanger::KeepRolesOf(const std::vector<pugi::xml_node>& Was, const pugi::xml_node& Moved)
	{
		const std::vector<pugi::xml_node> Now = Around(Moved);
		std::vector<std::string> Lists;
		for (const pugi::xml_node& Holder : Was)
		{
			if (std::ranges::find(Now, Holder) == Now.end())
			{
				if (IsOfField(Holder))
				{
					throw FError("a layer cannot move " + DescribeElement(Moved) + " out of " + DescribeElement(Holder) + ": it would be shown to those the field is hidden from");
				}
				std::ranges::move(CountedRoleLists(Holder, Work), std::back_inserter(Lists));
			}
		}
		AddRoleLists(Moved, Lists, Work);
	}

	// Puts one child of a change, or the element it moves, inside or beside another. Beside itself an element is already.
	// None where there is no place for a copy: beside the document itself, or inside a text. Anywhere else a copy is whole,
	// its roles above all, or none is made.
	pugi::xml_node FViewChanger::PlaceOne(pugi::xml_node Beside, const pugi::xml_node& Child, const pugi::xml_node& Moved, EWhere Where)
	{
		if (Moved == Beside && (Where == EWhere::Before || Where == EWhere::After))
		{
			return Beside;
		}
		pugi::xml_node Holder = Where == EWhere::Inside ? Beside : Beside.parent();
		pugi::xml_node Placed;
		if (Where == EWhere::Inside)
		{
			Placed = (Moved != nullptr) ? Holder.append_move(Moved) : Holder.append_copy(Child);
		}
		else if (Where == EWhere::After)
		{
			Placed = (Moved != nullptr) ? Holder.insert_move_after(Moved, Beside) : Holder.insert_copy_after(Child, Beside);
		}
		else
		{
			Placed = (Moved != nullptr) ? Holder.insert_move_before(Moved, Beside) : Holder.insert_copy_before(Child, Beside);
		}
		if ((Moved != nullptr) && !Placed)
		{
			throw FError(DescribeElement(Child) + " cannot be moved there: an element goes neither into itself nor in its own place");
		}
		if (!Moved && (Holder.type() == pugi::node_element || Holder.type() == pugi::node_document))
		{
			RequireWholeCopy(Placed, Child);
		}
		return Placed;
	}

	// Puts what a change holds at a place in the view: a copy of each child, or the element it moves (FindMoved). Each asks
	// for `Roles` beside its own.
	void FViewChanger::Place(const pugi::xml_node& Target, const pugi::xml_node& Spec, EWhere Where, const std::vector<std::string>& Roles, EChangedBy By)
	{
		pugi::xml_node Last = Target; // what the next goes behind (After); the element itself for every other place
		size_t RolesWritten = 0;
		for (const pugi::xml_node& Child : Spec.children())
		{
			const pugi::xml_node Moved = FindMoved(Child, By);
			const std::vector<pugi::xml_node> Was = (Moved != nullptr) && By == EChangedBy::Layer ? Around(Moved) : std::vector<pugi::xml_node>();
			const pugi::xml_node Placed = PlaceOne(Last, Child, Moved, Where);
			if (Where == EWhere::After && (Placed != nullptr))
			{
				Last = Placed;
			}
			if (Placed.type() == pugi::node_element)
			{
				if (Moved != nullptr)
				{
					NoteChange(Placed, Child);
				}
				KeepRolesOf(Was, Placed);
				AddRoleLists(Placed, Roles, Work);
				// One long list of roles goes with each of a thousand elements: asked as they are written, not once all are.
				RolesWritten += std::string_view(Placed.attribute("and_groups").value()).size();
				if (RolesWritten > LongestView)
				{
					throw FError("the roles that go with what is put in place of an element, or moved, take more than " + std::to_string(LongestView) + " characters");
				}
			}
		}
		if (Where == EWhere::Instead)
		{
			RemoveElement(Target);
		}
	}

	FXmlShape FViewChanger::ShapeWithinLimits() const
	{
		FXmlShape Shape = XmlShape(Document);
		if (const std::string Problem = ShapeProblem(Shape, "with the changes made to it so far, the elements of the view are"); !Problem.empty())
		{
			throw FError(Problem);
		}
		return Shape;
	}

	void FViewChanger::ChangeAttributes(const pugi::xml_node& Target, const pugi::xml_node& Spec, EChangedBy By)
	{
		for (const pugi::xml_node& Change : Spec.children("attribute"))
		{
			if (By == EChangedBy::Layer)
			{
				RefuseOtherField(Target, Change.attribute("name").value());
			}
			if (By == EChangedBy::App || !NarrowRoles(Target, Change.attribute("name").value(), Change, Work))
			{
				ChangeAttribute(Target, Change, Work);
			}
			NoteChange(Target, Change);
		}
	}

	void FViewChanger::ApplySpec(const pugi::xml_node& Spec, EChangedBy By)
	{
		// Between two changes too the view stays as small as a view is: each could make it a little deeper than the last, and
		// what is run on it calls itself once per level or costs what its size does.
		const FXmlShape Shape = ShapeWithinLimits();
		const pugi::xml_node Target = Find(Spec, Shape);
		if (!Target)
		{
			throw FMissingPart("the element " + DescribeElement(Spec) + " was not found in the view it changes");
		}
		const std::string_view Position = Spec.attribute("position").as_string("inside");
		if (Target.type() == pugi::node_document && Position != "inside")
		{ // it stands beside nothing, has no attributes, and nothing can take its place
			throw FError(R"(the view as a whole, which "/" is, cannot be changed so: name its top element, as in expr="/form")");
		}
		if (Position == "inside")
		{
			Place(Target, Spec, EWhere::Inside, {}, By);
		}
		else if (Position == "after")
		{
			Place(Target, Spec, EWhere::After, {}, By);
		}
		else if (Position == "before")
		{
			Place(Target, Spec, EWhere::Before, {}, By);
		}
		else if (Position == "replace")
		{
			CopyReplaced(Target, Spec);
			// what a layer puts in an element's place is for no one the element was not for
			Place(Target, Spec, EWhere::Instead, By == EChangedBy::Layer ? CountedRoleLists(Target, Work) : std::vector<std::string>(), By);
		}
		else if (Position == "attributes")
		{
			ChangeAttributes(Target, Spec, By);
		}
		else
		{
			throw FError("position=\"" + std::string(Position) + "\" is not known; it can be inside, after, before, replace or attributes");
		}
	}

} // namespace Strata::Core
