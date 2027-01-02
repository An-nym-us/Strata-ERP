// Everything that was made in Studio, whoever made it: what there is, and taking all of it back at once, so that every screen, document
// and menu of an app is as the app ships it again. The kinds of things there are stand in one list in Shipped.cpp; whatever can be made
// later adds its line there.
#pragma once

#include <Strata/BaseModels.h>
#include <Strata/Model.h>

#include <string>
#include <string_view>

struct FStudioMade : Strata::TModel<FStudioMade>
{
	STRATA_MODEL_CLASS(FStudioMade)
	static constexpr auto _name = "studio.made";
	static constexpr auto _description = "What was made in Studio";
	static constexpr bool _abstract = true;

	// All there is, as JSON: {"mark": tells this list from a later one,
	//  "kinds": [{"kind": "screens", "documents", "menus", "apps", "dashboards", "automations" or "actions", one for each model,
	//             "things": [{"view", or "id" of what is no screen, "name", "type": the kind of a screen, "author" and "on" of what is published,
	//                         "versions": how many were published, "state": empty, or "draft", "taken_down" or "off", "opens": where the editor
	//                         opens it, "screens/47.list", empty for nowhere}], 200 at the most, "more": how many are left out}],
	//  "others": how many things somebody else has begun and not published,
	//  "before": [{"why": "built_on", "menu", "seen", "forbidden" or "many", "name", "on", "stops": whether nothing can be taken back}]}.
	// A screen on which nothing is arranged any more is as its app ships it, and is not listed.
	STRATA_METHOD("made_here", MadeHere)
	std::string MadeHere_Implementation();

	// Takes all back that is published, or nothing where one thing is in the way; drafts stay. `Mark`: of the list the caller was shown,
	// refused where something has changed since. Gives what was taken back, as the "kinds" above, {"kinds", "count"}; what got a new
	// version has the number of that as "versions".
	STRATA_METHOD("take_all_back", TakeAllBack)
	std::string TakeAllBack_Implementation(std::string_view Mark);
};
