// A section somebody arranged and keeps, for every editor to put on other pages. What is put there is a copy: changing it, or
// deleting what was kept, changes no page.
#pragma once

#include <Strata/Model.h>

struct FWebsiteKeptSection : Strata::TModel<FWebsiteKeptSection>
{
	STRATA_MODEL_CLASS(FWebsiteKeptSection)
	static constexpr auto _name = "website.section";
	static constexpr auto _description = "Kept section of the website";
	static constexpr auto _order = "name, id";

	Strata::FChar Name = Char("name").Required();
	Strata::FJson Content = Json("content").Required().Help("The section, as it stands among those of a page.");

	// Kept is only what a page can hold.
	STRATA_CONSTRAINS("_check_section", CheckSection, "content")
	void CheckSection_Implementation();
};
