// A person's changes to a screen, turned into the view that inherits from it.
#pragma once

#include "Documents.h"

#include <string>
#include <string_view>

namespace Studio
{
	// Changes are a list, applied in order, each to the screen as those before it left it:
	//   {"do": "move", "what": <place>, "where": "before" | "after" | "inside", "at": <place>}
	//   {"do": "add", "new": {"tag": "group", "name": "studio_k3f9"}, "where": ..., "at": <place>}
	//       a field of the screen's model, or an empty group, tabs, tab or heading, whose name begins with studio_. A new filter of a search says
	//       more: "conditions": [["state", "=", "sale"]] (Conditions.h) or "group_by": "date_order:month"
	//   {"do": "set", "what": <place>, "attribute": "string", "value": "Our words"}     an empty value takes the attribute away
	//   {"do": "remove", "what": <place>}      a field or a filter: a chart is not drawn from it, a search does not offer it. On
	//       other screens the editor hides it instead, so that what an app hangs on it still finds it
	//   {"do": "roles", "what": <place>, "roles": ["sale.group_sale_manager"]}           one at least, beside those the app
	//       asks for. Whatever is moved out of the element afterwards keeps them, so an arrangement says its roles last
	// A <place> names an element: {"tag": "field", "name": "email", "nth": 1}, the nth such element, counted from 1; one
	// without a name is the nth of its kind. Counted is every one there is, also inside a field (a list of lines). What is kept to
	// roles or hidden can be an app's own HTML too, which nobody picks: Studio does so after an app moved it (KeptThings.h).

	inline constexpr size_t MostChanges = 1000; // an element of a view holds no more than this, and each change is one within <data>

	// The XML of the inheriting view that makes these changes, empty for none. A change that is not one of the above is refused.
	std::string LayerOf(const FDocument& Changes);

	// The place a change names under `Key`; a change without one is refused.
	FDocument PlaceOf(const FDocument& Change, const char* Key);

	// Whether something can be put into an element of this kind.
	bool CanHold(std::string_view Tag);

	// Whether an element of this kind can be kept to roles: all but those a screen, or the list inside a field, begins with.
	bool CanBeKept(std::string_view Tag);

	// Every role a change names.
	std::vector<std::string> RolesNamed(const FDocument& Change);

	// Every field that new filters search or group by.
	std::vector<std::string> FieldsSearched(const FDocument& Changes);

	// The field a model built on studio.version named; refused when it named none. It is not in Version.cpp: there a compiler
	// sees that the method that names none never returns, and another refuses a method that says so and gives a text.
	std::string_view NamedField(std::string_view Field);
} // namespace Studio
