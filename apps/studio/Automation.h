// Automations made in Studio: when a record is made or changed, ask something, then change a field, tell a colleague or send an
// email. This is who may arrange which, their drafts and versions, and trying one on a record with nothing kept.
//
// Nothing starts one by itself yet: for that the server has to be able to work as another user, and to follow changes of models
// that are named while it runs. Until then the editor does not list the side (Side.h), and only whoever calls these methods finds them.
#pragma once

#include "Version.h"

#include <Strata/Sdk.h>

#include <cstdint>
#include <string>
#include <string_view>

// It is about the records of one kind in one company. Its name is changed at once; what it does is kept as versions.
struct FStudioAutomation : Strata::TModel<FStudioAutomation>
{
	STRATA_MODEL_CLASS(FStudioAutomation)
	static constexpr auto _name = "studio.automation";
	static constexpr auto _description = "Automation";
	static constexpr auto _order = "id";
	static constexpr bool _by_code = true;

	Strata::FChar Name = Char("name").Required();
	Strata::FChar About = Char("model").String("Records").Required().Help("The technical name of the records it is about.");
	Strata::TMany2one<Strata::FResCompany> CompanyId = Many2one("company_id", "res.company").String("Company").Required().OnDelete(Strata::Cascade).Index();
	Strata::FMany2one OwnerId = Many2one("owner_id", "res.users").String("Works as").OnDelete(Strata::SetNull).Help("Whoever published it last: it may do what they may, and no more.");
	Strata::FBoolean IsOn = Boolean("is_on").String("Switched on").Default(false);
	Strata::FInteger Published = Integer("published").Default(0).Help("The number of what was published last; 0 before that.");

	Strata::FRecordRule CompanyRule = Rule("studio_automation_company_rule", NSLOCTEXT("Studio", "RuleAutomations", "Automations of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();

	// All there are for the caller, as JSON: [{"id", "name", "model", "on", "published": its number, "owner": a name, "mine": whether
	// it works as the caller, "there": whether they can still arrange it}].
	STRATA_METHOD("own_automations", Automations)
	std::string Automations_Implementation();
	// The models a new one can be about, as a JSON list of names.
	STRATA_METHOD("models_for_automations", Startable)
	std::string Startable_Implementation();
	// What one can do, as JSON: {"steps": the kinds of step, "settable": the names of the fields a step can change, "templates":
	// [{"id", "name"}] of the emails there are for such records}.
	STRATA_METHOD("steps_for_automation", Offered)
	std::string Offered_Implementation(int64_t Automation);

	// Makes one for the company the caller works in, which does nothing yet. Gives its number.
	STRATA_METHOD("make_automation", NewFlow)
	int64_t NewFlow_Implementation(std::string_view Called, std::string_view Model);
	STRATA_METHOD("rename_automation", Rename)
	void Rename_Implementation(int64_t Automation, std::string_view Called);
	// Switches one off, or on again. It is switched on by whoever it works as alone: nobody lends the rights of somebody else.
	STRATA_METHOD("switch_automation", Switch)
	void Switch_Implementation(int64_t Automation, bool bOn);
	// Deletes one, whose name was typed, with its history.
	STRATA_METHOD("remove_automation", Remove)
	void Remove_Implementation(int64_t Automation, std::string_view Called);

	// Goes through this content for a record as the caller, and takes back all of it. Gives what came of it, as JSON
	// (Studio::TriedOn). Refused where the content is not whole yet, or names what the caller may not use.
	STRATA_METHOD("try_automation", TryOn)
	std::string TryOn_Implementation(int64_t Automation, std::string_view Content, int64_t Record);
};

struct FStudioAutomationVersion : Strata::TModel<FStudioAutomationVersion>
{
	STRATA_MODEL_CLASS(FStudioAutomationVersion)
	static constexpr auto _name = "studio.automation.version";
	static constexpr auto _description = "Version of an automation";
	static constexpr auto _inherit = "studio.version";
	static constexpr auto _order = "number desc, id desc";
	static constexpr auto _rec_name = "number";
	static constexpr bool _by_code = true;

	Strata::TMany2one<FStudioAutomation> AutomationId = Many2one("automation_id", "studio.automation").String("Automation").Required().OnDelete(Strata::Cascade).Index();

	Strata::FRecordRule CompanyRule = Rule("studio_automation_version_company_rule", NSLOCTEXT("Studio", "RuleAutomations", "Automations of the companies the user works in"), Strata::FDomain{{.Field = "automation_id.company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();
	Strata::FRecordRule OwnDraftsRule = Rule("studio_automation_version_own_drafts_rule", NSLOCTEXT("Studio", "RuleOwnDrafts", "What is published, and one's own drafts"), Strata::FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "draft"}} || Strata::FDomain{{.Field = "author_id", .OperatorCode = ST_EQ, .Value = ::Strata::UserId}}).OnFor({"base.group_system"});

	STRATA_METHOD("_thing_field", ThingField)
	std::string_view ThingField_Implementation();
	STRATA_METHOD("_require_editor", RequireEditor)
	void RequireEditor_Implementation(int64_t Automation);
	// The shape alone: a draft may be unfinished.
	STRATA_METHOD("_check_content", CheckContent)
	void CheckContent_Implementation(int64_t Automation, std::string_view Content);
	// All of it, as whoever publishes: it works as them from now on.
	STRATA_METHOD("_put_in_place", PutInPlace)
	void PutInPlace_Implementation(int64_t Automation, std::string_view Content);
	STRATA_METHOD("_starting_content", StartingContent)
	std::string StartingContent_Implementation(int64_t Automation);
};
