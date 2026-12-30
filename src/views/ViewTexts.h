// The texts of a view that people read: given to translators, and shown in the language of the request.
#pragma once

#include <array>
#include <string>
#include <vector>

namespace pugi
{
	class xml_node;
} // namespace pugi

namespace Strata::Core
{

	struct FDatabase;
	struct FModelClass;

	// The texts an app's menus, window actions, screens of its own and views show, as (namespace, key, source): for translators.
	void ScreenTexts(FDatabase& Database, const std::string& App, std::vector<std::array<std::string, 3>>& Out);
	// Puts the texts of one node of a view, not of those inside it, in the language of the work, where there are translations.
	void TranslateNode(pugi::xml_node Node, const FModelClass* Model);

} // namespace Strata::Core
