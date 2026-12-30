// What is taken out of a view before a user gets it: elements for other roles, fields that are not there for them, and
// every mention of those.
#pragma once

#include <string_view>

namespace pugi
{
	class xml_node;
} // namespace pugi

namespace Strata::Core
{

	struct FEnv;
	struct FModelClass;

	// Whether an element is a view of its own, as a list written inside a field is.
	bool IsSubview(std::string_view Tag) noexcept;
	// Takes the roles an element asks for off it.
	void ForgetRoles(pugi::xml_node Node);
	// Takes out of a view of `Model`, whose outermost element `Root` is, what is not there for the user of `Env`.
	void RemoveHidden(FEnv* Env, pugi::xml_node Root, const FModelClass* Model);

} // namespace Strata::Core
