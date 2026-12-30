// Measuring an XML node or document (XmlShape.h) in one walk that calls nothing once per level.
#include "views/XmlShape.h"

#include <algorithm>
#include <pugixml.hpp>

#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		// One node counted into `Shape`, at `Now` (its depth less one).
		void MeasureNode(FXmlShape& Shape, const pugi::xml_node& Node, int Now)
		{
			Shape.Depth = std::max(Shape.Depth, Now + 1);
			++Shape.Nodes;
			const size_t Text = std::string_view(Node.value()).size();
			Shape.Characters += Text + std::string_view(Node.name()).size();
			Shape.DeepText += Node.type() == pugi::node_pcdata || Node.type() == pugi::node_cdata ? Text * static_cast<size_t>(Now) : 0;
			std::vector<std::string_view> Names;
			for (const pugi::xml_attribute& Attribute : Node.attributes())
			{
				Names.emplace_back(Attribute.name());
				Shape.Characters += Names.back().size() + std::string_view(Attribute.value()).size();
			}
			Shape.Attributes += Names.size();
			Shape.Widest = std::max(Shape.Widest, static_cast<int>(Names.size()));
			if (Shape.Repeated.empty() && Names.size() > 1)
			{
				std::ranges::stable_sort(Names);
				const auto Twice = std::ranges::adjacent_find(Names);
				if (Twice != Names.end())
				{
					Shape.Repeated = "<" + std::string(Node.name()) + "> has the attribute '" + std::string(*Twice) + "' twice";
				}
			}
			int Children = 0;
			for (pugi::xml_node Child = Node.first_child(); Child != nullptr; Child = Child.next_sibling())
			{
				++Children;
			}
			Shape.Widest = std::max(Shape.Widest, Children);
		}

		// Counts what a subtree holds: pugixml does the walking, and this only measures each node. `Above`: the depth
		// of the walk's first node less one in the view.
		struct FMeasuring : pugi::xml_tree_walker
		{
			FXmlShape Shape{};
			int Above = 0;

			bool for_each(pugi::xml_node& Node) override
			{
				MeasureNode(Shape, Node, Above + depth());
				return true;
			}
		};
	} // namespace

	FXmlShape XmlShape(const pugi::xml_node& Node)
	{
		FMeasuring Measuring;
		pugi::xml_node At = Node;
		if (Node.type() == pugi::node_document)
		{ // its root, written the way a view is, is at depth zero
			At.traverse(Measuring);
			return Measuring.Shape;
		}
		MeasureNode(Measuring.Shape, Node, 0);
		Measuring.Above = 1;
		At.traverse(Measuring);
		return Measuring.Shape;
	}

	std::string ShapeProblem(const FXmlShape& Shape, const std::string& What)
	{
		if (Shape.Depth > DeepestXml)
		{
			return What + " nested more than " + std::to_string(DeepestXml) + " deep";
		}
		if (Shape.Nodes > LargestView || Shape.Widest > WidestView || Shape.Characters > LongestView)
		{
			return What + " more than " + std::to_string(LargestView) + " nodes, more than " + std::to_string(WidestView) +
			       " children or attributes of one, or more than " + std::to_string(LongestView) + " characters";
		}
		return {};
	}

} // namespace Strata::Core
