// The paper of a company as Studio arranges it: the look, the colours and the letters of everything it prints, the size of its sheets, and
// the lines under its name and at the foot of each page. All of it stands in the company itself, where its own form changes it too.
#pragma once

#include "Version.h"

#include <Strata/Sdk.h>

#include <cstdint>
#include <string>
#include <string_view>

// The thing that is arranged is the company. The content is always whole: {"look", "primary", "secondary", "font", "format", "width" and
// "height" (millimetres, with the format "custom" alone), "tagline", "footer"}.
struct FStudioCompanyPaper : Strata::TModel<FStudioCompanyPaper>
{
	STRATA_MODEL_CLASS(FStudioCompanyPaper)
	static constexpr auto _name = "studio.paper";
	static constexpr auto _description = "Version of the paper of a company";
	static constexpr auto _inherit = "studio.version";
	static constexpr auto _order = "number desc, id desc";
	static constexpr auto _rec_name = "number";
	static constexpr bool _by_code = true;

	Strata::TMany2one<Strata::FResCompany> CompanyId = Many2one("company_id", "res.company").String("Company").Required().OnDelete(Strata::Cascade).Index();

	Strata::FRecordRule CompanyRule = Rule("studio_paper_company_rule", NSLOCTEXT("Studio", "RulePapers", "The paper of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();
	Strata::FRecordRule OwnDraftsRule = Rule("studio_paper_own_drafts_rule", NSLOCTEXT("Studio", "RuleOwnDrafts", "What is published, and one's own drafts"), Strata::FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "draft"}} || Strata::FDomain{{.Field = "author_id", .OperatorCode = ST_EQ, .Value = ::Strata::UserId}}).OnFor({"base.group_system"});

	STRATA_METHOD("_thing_field", ThingField)
	std::string_view ThingField_Implementation();
	// A company that is not one of theirs is refused as one that is not there.
	STRATA_METHOD("_require_editor", RequireEditor)
	void RequireEditor_Implementation(int64_t Company);
	STRATA_METHOD("_check_content", CheckContent)
	void CheckContent_Implementation(int64_t Company, std::string_view Arrangement);
	STRATA_METHOD("_put_in_place", PutInPlace)
	void PutInPlace_Implementation(int64_t Company, std::string_view Arrangement);
	STRATA_METHOD("_starting_content", StartingContent)
	std::string StartingContent_Implementation(int64_t Company);

	// As everywhere, but what somebody changed on the form of the company since is a version of its own first: whoever publishes over that
	// is told, as of any other.
	STRATA_METHOD("work_on", WorkOn)
	std::string WorkOn_Implementation(Strata::FSuper Super, int64_t Company);
	STRATA_METHOD("publish", Publish)
	int64_t Publish_Implementation(Strata::FSuper Super, int64_t Company, std::string_view Reason, int64_t Based);

private:
	// Notes the paper as it is now, where that is not what was noted last. Takes the turn of the company.
	void NoteChangesOutside(int64_t Company);
};
