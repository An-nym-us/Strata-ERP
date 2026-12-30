// What somebody arranged and keeps for every editor: a section to put on other pages, and a whole page for new ones to begin
// with. What is made of it is a copy: changing that, or deleting what was kept, changes no page.
#pragma once

#include "Content.h"

#include <Strata/Model.h>

struct FWebsiteKeptSection : Strata::TModel<FWebsiteKeptSection>
{
	STRATA_MODEL_CLASS(FWebsiteKeptSection)
	static constexpr auto _name = "website.section";
	static constexpr auto _description = "Kept section of the website";
	static constexpr auto _order = "name, id";

	Strata::FChar Name = Char("name").Required();
	Strata::FJson Content = Json("content").Required().Help("The section, as it stands among those of a page.");

	// Not with a picture that is not there (any more).
	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// Kept is only what a page can hold.
	STRATA_CONSTRAINS("_check_section", CheckSection, "content")
	void CheckSection_Implementation();
};

struct FWebsiteTemplate : Strata::TModel<FWebsiteTemplate>
{
	STRATA_MODEL_CLASS(FWebsiteTemplate)
	static constexpr auto _name = "website.template";
	static constexpr auto _description = "Page template of the website";
	static constexpr auto _order = "name, id";

	Strata::FChar Name = Char("name").Required();
	Strata::FJson Content = Json("content").Required().Default(Website::EmptyContent).Help("What a new page begins with.");

	// As for a kept section.
	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_CONSTRAINS("_check_template", CheckTemplate, "content")
	void CheckTemplate_Implementation();
};
