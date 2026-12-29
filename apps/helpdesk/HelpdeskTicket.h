// A ticket: what a customer asks of a Help Desk team, from the email that made it to the rating at its end.
#pragma once
#include "HelpdeskSla.h"
#include <base/models/ir_open_page.h>

#include <set>

#define LOCTEXT_NAMESPACE "Helpdesk"

struct FHelpdeskTicket : Strata::TModel<FHelpdeskTicket>
{
	STRATA_MODEL_CLASS(FHelpdeskTicket)
	static constexpr auto _name = "helpdesk.ticket";
	static constexpr auto _inherit = "mail.thread, mail.activity.mixin, mail.alias.mixin, ir.open.page";
	static constexpr auto _description = "Helpdesk Ticket";
	static constexpr auto _order = "priority desc, id desc";

	Strata::FChar Name = Char("name").String("Subject").Required().Index().TextIndex().Tracking();
	Strata::FChar TicketRef = Char("ticket_ref").String("Number").Readonly().Copy(false).Index();
	Strata::FHtml Description = Html("description");
	Strata::FBoolean Active = Boolean("active").Default(true);
	Strata::FMany2one TeamId = Many2one("team_id", "helpdesk.team").String("Helpdesk Team").Required().Index().OnDelete(Strata::Restrict).DefaultFrom("_default_team").Tracking();
	// speed: the rules below read the team's row; company_id is kept on the ticket for the first.
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Related("team_id.company_id").Store().Index();
	Strata::FMany2one UserId = Many2one("user_id", "res.users").String("Assigned to").Index().Tracking().Assigns();
	Strata::FMany2one StageId = Many2one("stage_id", "helpdesk.stage").String("Stage").Index().OnDelete(Strata::Restrict).GroupExpand("_read_group_stage_ids").Copy(false).Tracking();
	Strata::FSelection Priority = Selection("priority", HELPDESK_PRIORITIES).Required().Default("0").Index().Tracking();
	Strata::FMany2many TagIds = Many2many("tag_ids", "helpdesk.tag").String("Tags");
	Strata::FInteger Color = Integer("color").Default(0);

	// Who asks: a contact, or somebody only their email is known of.
	Strata::FMany2one PartnerId = Many2one("partner_id", "res.partner").String("Customer").Index().Tracking().CheckCompany();
	Strata::FChar PartnerName = Char("partner_name").String("Customer Name");
	Strata::FChar PartnerEmail = Char("partner_email").String("Customer Email").Index();

	// When things happened, and how many of the team's working hours that took.
	Strata::FDatetime OpenedOn = Datetime("opened_on").String("Came on").Readonly().Copy(false).Index();
	Strata::FDatetime AssignDate = Datetime("assign_date").String("First assigned").Readonly().Copy(false);
	Strata::FDatetime FirstResponseDate = Datetime("first_response_date").String("First answered").Readonly().Copy(false);
	Strata::FDatetime CloseDate = Datetime("close_date").String("Closed on").Readonly().Copy(false).Index();
	Strata::FDatetime DateLastStageUpdate = Datetime("date_last_stage_update").String("In this stage since").Readonly().Copy(false).Index();
	Strata::FFloat AssignHours = Float("assign_hours").String("Hours to assign").Readonly().Copy(false);
	Strata::FFloat FirstResponseHours = Float("first_response_hours").String("Hours to first answer").Readonly().Copy(false);
	Strata::FFloat CloseHours = Float("close_hours").String("Hours to close").Readonly().Copy(false);

	// How it stands with the team's promises (HelpdeskSla.h).
	Strata::FOne2many SlaStatusIds = One2many("sla_status_ids", "helpdesk.sla.status", "ticket_id").String("Promises");
	Strata::FDatetime SlaDeadline = Datetime("sla_deadline").String("Promised until").Readonly().Copy(false).Index().Help("The earliest moment one of the team's open promises ends.");
	Strata::FSelection SlaState = Selection("sla_state", {{"ongoing", "In Time"}, {"reached", "Kept"}, {"failed", "Late"}}).String("Promise").Readonly().Copy(false).Index();

	Strata::FSelection Rating = Selection("rating", {{"good", "Satisfied"}, {"okay", "Okay"}, {"bad", "Dissatisfied"}}).String("Rating").Readonly().Copy(false).Index().Tracking();
	Strata::FText RatingText = Text("rating_text").String("What they said").Readonly().Copy(false);
	Strata::FDatetime RatingDate = Datetime("rating_date").String("Rated on").Readonly().Copy(false).Index();

	Strata::FRecordRule CompanyRule = Rule("helpdesk_ticket_comp_rule", LOCTEXT("RuleTicketCompany", "Tickets of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();
	Strata::FRecordRule VisibleRule = Rule("helpdesk_ticket_visibility_rule", LOCTEXT("RuleTicketVisible", "Tickets of the teams the user sees, and those assigned to them"),
	                                       Helpdesk::OfSeenTeam() || Strata::FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = Strata::UserId}})
	                                      .OnFor({"helpdesk.group_helpdesk_user"});
	Strata::FRecordRule AllRule = Rule("helpdesk_ticket_manager_rule", LOCTEXT("RuleTicketAll", "Every ticket of every team"), Strata::FDomain()).OnFor({"helpdesk.group_helpdesk_manager"});

	// The team the maker works in, else the first they see.
	STRATA_METHOD("_default_team", DefaultTeam)
	Strata::FValue DefaultTeam_Implementation()
	{
		const Strata::FRecordset Teams = Env()["helpdesk.team"];
		const Strata::FRecordset Own = Strata::Base::Search(Teams, Strata::FDomain{{.Field = "member_ids", .OperatorCode = ST_EQ, .Value = Strata::FValue::Ref(Env().Uid())}}.Limit(1));
		const Strata::FRecordset First = Own.IsEmpty() ? Strata::Base::Search(Teams, Strata::FDomain().Limit(1)) : Own;
		return First.IsEmpty() ? Strata::FValue() : Strata::FValue::Ref(First.Id());
	}

	// The columns of one team's board: its stages. A board of many teams has every stage of every team
	// the user may read, once each, in their order; a stage of no team is left to its tickets.
	STRATA_METHOD("_read_group_stage_ids", ReadGroupStageIds)
	Strata::FRecordset ReadGroupStageIds_Implementation(Strata::FDomain Domain)
	{
		const Strata::FValue Team = Domain.Fixed("team_id");
		if (!Team.IsNull())
		{
			return Strata::Base::Search(Env()["helpdesk.stage"], Strata::FDomain{{.Field = "team_ids", .OperatorCode = ST_EQ, .Value = Team}});
		}
		return Strata::Base::Search(Env()["helpdesk.stage"], Strata::FDomain{{.Field = "team_ids", .OperatorCode = ST_NE, .Value = Strata::FValue()}});
	}

	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals); // Helpdesk.cpp, as all that follows
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);

	// Whatever changed it: its times, whom it is given to, its promises, and the stage's email. Tags, which are kept in a table of
	// their own, are looked after by `write`.
	STRATA_AFTER_CHANGE("_after_ticket", AfterChange, "stage_id", "team_id", "user_id", "priority", "partner_id")
	void AfterChange_Implementation();

	// The letter that made a ticket is thanked for once it stands on it, and a machine's never.
	STRATA_METHOD("_message_new", MadeOfLetter)
	int64_t MadeOfLetter_Implementation(Strata::FSuper Super, std::string_view Letter, std::string_view Defaults);
	STRATA_METHOD("_message_made", ThankFor)
	void ThankFor_Implementation(Strata::FSuper Super, std::string_view Letter);

	// The first time a colleague writes to the customer is the first answer.
	STRATA_METHOD("message_send", NoteFirstAnswer)
	std::string NoteFirstAnswer_Implementation(Strata::FSuper Super, std::string_view Letter);

	STRATA_METHOD("assign_to_me", AssignToMe)
	bool AssignToMe_Implementation();

	// The rating page (base/models/ir_open_page.h).
	STRATA_METHOD("_open_page", ShowRatingPage)
	std::string ShowRatingPage_Implementation(Strata::FSuper Super);
	STRATA_METHOD("_open_answer", TakeRating)
	void TakeRating_Implementation(Strata::FSuper Super, std::string_view Choice, std::string_view Comment);

	// Closes the tickets nobody said a word on for as long as their team allows. Run by "Close silent tickets".
	STRATA_METHOD("_cron_close_silent", CloseSilent)
	void CloseSilent_Implementation();

private:
	// The stage tickets of a team start in; none for a team without stages.
	[[nodiscard]] Strata::FValue FirstStageOf(st_id Team) const;
	// Hands the ticket out, and brings its times and promises in line with what it is now.
	void Settle(const Strata::FRecordset& Ticket, bool bStageChanged) const;
	void UpdateTimes(const Strata::FRecordset& Ticket, bool bStageChanged) const;
	// Gives a ticket to somebody of its team, as the team wants it done.
	void HandOut(const Strata::FRecordset& Ticket) const;
	// Sends the email of the stage the ticket is in, if it has one. `Answers`: the name of the letter it answers.
	void TellCustomer(std::string_view Answers) const;
};

#undef LOCTEXT_NAMESPACE
