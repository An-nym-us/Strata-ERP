// What an app draws of its pieces on the website (Part.h): a tree, never HTML. A node is a list: its tag, its attributes where
// it has any, and what is in it, texts and nodes.
//
//   ["div", {"class": "shop-card"}, ["a", {"href": "/site/shop/city-bike"}, "City bike"]]
//
// The website writes it (Drawn.cpp) with closed lists of tags, of attributes and of what may stand in what. What is on none of
// them is left out and logged; every text is escaped there and nowhere else. Two tags are no HTML:
//
//   picture  {"of": a picture as pages name it, or "/site/assets/picture/<key>" of the app's own, "alt": what it shows}
//   swatch   {"colours": ["#1f5c4a", "#f2b441"], "label": what it shows}: one colour or two
//
// A class is one of a few of the website's own ("button", "line", "full", "form", "question", "table" ...; Drawn.cpp has them all)
// or begins with the name of the app, "shop-card", as every id does: "shop-list". Addresses are those of the first language.
//
// Marks for the website's script (ScriptParts.h), which does the same for every app and knows none of them:
//
//   data-anew   (true) on an element with an id: a link in it to the page it stands on, or a form that only asks, brings a new one
//               of it, and the rest of the page stays. A choice in such a form asks at once. What has role="status" is read out.
//               Without the script they are links and forms like any other, so a form has a button too.
//   data-adds   on a form, "shop", the name of the app: its fields "key" and "amount" (1 where there is none) go into the list
//               the browser keeps, 30 lines of 100 letters at the most. An <output hidden> in the form is shown then, and what has
//               role="alert" and is hidden where the list is full. With data-sets in its place the amount stands in for the
//               one there is, and 0 takes the line away.
//   data-kept   on an element, "shop": this element is drawn anew from that list, whenever it changes (its kind says
//               "from_kept"). It has to be in what is drawn every time, for an empty list as well.
//   data-counts on an element with nothing in it, "shop": how many things are in the list
//   data-to     on a form, "shop.order": it is sent to the app (`_take`). With data-with, "shop", the list goes along, and is
//               emptied once the app took it.
#pragma once

#include <studio/Documents.h>

#include <cstddef>
#include <string>
#include <string_view>

namespace Website
{
	inline constexpr int DeepestTree = 15;         // nodes within nodes
	inline constexpr int MostNodes = 5000;         // and texts, in one tree
	inline constexpr size_t LongestDrawn = 500000; // bytes written for one tree

	// A node with this in it: Node("p", {{"class", "shop-price"}}, "129 €").
	template <class... InsideTypes>
	Studio::FDocument Node(std::string_view Tag, const Studio::FDocument& Attributes, const InsideTypes&... Inside)
	{
		Studio::FDocument Out = Studio::FDocument::array({Tag, Attributes.is_object() ? Attributes : Studio::FDocument::object()});
		(Out.push_back(Inside), ...);
		return Out;
	}

	// A document as the methods of Part.h give it. Bytes that are no text become the sign for that, so that nothing is lost for them.
	inline std::string Written(const Studio::FDocument& Document)
	{
		return Document.dump(-1, ' ', false, Studio::FDocument::error_handler_t::replace);
	}

	// A list as text with these behind what is in it already: what an app adds to what Super gives (`_apps`).
	inline std::string Joined(std::string_view Before, const Studio::FDocument& More)
	{
		Studio::FDocument Out = Studio::Parsed(Before);
		Out.insert(Out.end(), More.begin(), More.end());
		return Written(Out);
	}
} // namespace Website
