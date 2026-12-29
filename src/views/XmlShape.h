// How large and how deep an XML node or document is, and how large a view or a data file may be.
#pragma once

#include <cstddef>
#include <string>

namespace pugi
{
	class xml_node;
} // namespace pugi

namespace Strata::Core
{

	// How an XML document is built, found without one call per level: how deep it goes, how many
	// nodes it has, the most children or attributes one node has, and the characters of its names, its
	// text and its attributes. What goes through a view or a data file
	// calls itself once per level, so one nested without end would run the program out of stack:
	// no screen or data file needs more than DeepestXml. What an XPath expression costs grows
	// with the nodes and their children, so a view, with every change made to it, is kept to
	// LargestView nodes, WidestView children or attributes of one node and LongestView characters
	// (no screen needs more either).
	struct FXmlShape
	{
		int Depth = 0;
		int Nodes = 0;
		int Widest = 0;
		size_t Attributes = 0;
		size_t Characters = 0;
		// Each text's characters times the elements it is inside: what reading the text of every
		// element (an XPath condition like [field='x'] does) copies.
		size_t DeepText = 0;
		// "<filter> has the attribute 'domain' twice" for the first element that does, or empty.
		// XML does not allow it; the reader used here does, and a reader of the element would then
		// see one of the two and a writer change the other.
		std::string Repeated{};
	};
	FXmlShape XmlShape(const pugi::xml_node& Node);
	inline constexpr int DeepestXml = 100;
	inline constexpr int LargestView = 10000;
	inline constexpr int WidestView = 1000;
	inline constexpr size_t LongestView = 1000000;

	// What is over the bounds a view has, after `What` ("its elements are": "its elements are more than ..."), or empty.
	std::string ShapeProblem(const FXmlShape& Shape, const std::string& What);

} // namespace Strata::Core
