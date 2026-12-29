// The website's side of Studio, for those who may arrange pages.
#include "EditorSide.h"
#include "Strata/Model.h"

#include <string>

#include <studio/Documents.h>

#define LOCTEXT_NAMESPACE "Website"

std::string FWebsiteSide::OnSides_Implementation(Strata::FSuper Super)
{
	Studio::FDocument Sides = Studio::Parsed(Super());
	if (Env().HasGroup("website.group_website_editor"))
	{
		const std::string Prefix(Website::EditorPrefix);
		Sides.push_back({{"key", "website"}, {"label", LOCTEXT("Website", "Website").ToString()}, {"icon", "site"}, {"module", Prefix + "/side.js"}, {"style", Prefix + "/side.css"}});
	}
	return Sides.dump();
}

#undef LOCTEXT_NAMESPACE
