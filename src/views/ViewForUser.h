// What is taken out of a view before a user gets it: elements for other roles, fields that are not there for them, and
// every mention of those.
#pragma once

#include <Strata/Sdk.h>

#include <string>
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
	// The same for who changes the view: the fields that are not there for them, while an element for other roles stays, and
	// says which roles those are.
	void RemoveHiddenFields(FEnv* Env, pugi::xml_node Root, const FModelClass* Model);
	// Whether that takes this element out of its view, or one it is inside: to a change they make it is not there. `Model`:
	// the view's, null when there is none.
	bool IsKeptFrom(FEnv* Env, const FModelClass* Model, const pugi::xml_node& Node);

	// A domain or context written for records of `Model`, without the names of fields that are not there for the user of `Env`.
	// `Asked`: the model whose records it chooses, where that is another, as for the domain of a link; null: the same.
	std::string ConditionFor(FEnv* Env, const FModelClass* Model, std::string_view Text, const FModelClass* Asked = nullptr);
	// The model whose records the window action `Id` opens, where that window is there for the user of `Env`. Null for one that
	// is gone, that opens what they may not read, or whose domain names a field that is not there for them.
	const FModelClass* ModelOfWindow(FEnv* Env, st_id Id);
	// Whether a button's action, as a view names it, is a window that is not there for the user. The system knows every one, and
	// a name that is no number names none yet.
	bool IsHiddenWindow(FEnv* Env, std::string_view Name);

} // namespace Strata::Core
