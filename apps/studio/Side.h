// What can be arranged in Studio. An app with things of its own to arrange adds a side: it extends this model and puts its own
// line after what the others said, and Studio shows a tab for it and loads its editor from the app's own address.
#pragma once

#include "Documents.h"
#include "Editor.h"

#include <Strata/BaseModels.h>
#include <Strata/Model.h>

#include <string>

struct FStudioSide : Strata::TModel<FStudioSide>
{
	STRATA_MODEL_CLASS(FStudioSide)
	static constexpr auto _name = "studio.side";
	static constexpr auto _description = "Side of Studio";
	static constexpr bool _abstract = true;

	// The sides the user may work on, as a JSON list: {"key": "screens", "label": "Screens", "icon": "form"}, and for
	// another app's {"module": the address of its editor (kit.js says what is in it), "style": the address of its stylesheet} as well.
	STRATA_METHOD("_sides", Sides)
	std::string Sides_Implementation() // here, not in a .cpp: an app that extends this is a library of its own
	{
		Studio::FDocument Sides = Studio::FDocument::array();
		if (Env().HasGroup("base.group_system"))
		{
			Sides.push_back({{"key", "screens"}, {"label", NSLOCTEXT("Studio", "Screens", "Screens").ToString()}, {"icon", "form"}});
			Sides.push_back({{"key", "apps"}, {"label", NSLOCTEXT("Studio", "Apps", "Apps").ToString()}, {"icon", "menu"}});
			Sides.push_back({{"key", "dashboards"}, {"label", NSLOCTEXT("Studio", "Dashboards", "Dashboards").ToString()}, {"icon", "bars"}});
		}
		return Sides.dump();
	}
};

// The files of Studio's own editor, written by the build.
Strata::TListView<const Studio::FPackedFile> StudioEditorFiles();
