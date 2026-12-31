// Checking what the attributes of a view say of how its screen behaves: what a list and a form offer, how a column looks and adds
// up, how a link searches, how records are ordered and grouped at first. They are about the screen alone and give nobody a right.
#pragma once

#include <string_view>

namespace pugi
{
	class xml_node;
} // namespace pugi

namespace Strata::Core
{

	class FChecking;
	struct FField;
	struct FModelClass;

	// Whether records can be grouped by this part of a field ("month"): of a date a day or more, of a moment an hour as well.
	bool IsPartOf(const FField& Field, std::string_view Part);
	// Whether the text of a view may hold any of the attributes checked here. Only what a view being saved or tried wrote itself is
	// (FChecking::Wrote).
	bool SaysHowScreensBehave(std::string_view Arch);
	// What the outermost element of a view says of it: a list, a form, a board or a timeline, also a list inside a field.
	void CheckScreenAttributes(const FChecking& Of, const pugi::xml_node& Screen, const FModelClass& Model);
	// What a <field> says of how it is typed in, or of its column.
	void CheckFieldAttributes(const FChecking& Of, const pugi::xml_node& Node, const FModelClass& Model, const FField& Field);

} // namespace Strata::Core
