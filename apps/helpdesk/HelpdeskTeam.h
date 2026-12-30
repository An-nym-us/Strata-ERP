// The Help Desk's teams and what each of them chooses: the stages its tickets go through, who works in it, how tickets are
// handed out, the address customers write to, when silent tickets are closed, and the promises it makes (HelpdeskSla.h).
#pragma once
#include <mail/MailIn.h>
#include <resource/Resource.h>

#include <map>
#include <string>
#include <utility>
#include <vector>

#define LOCTEXT_NAMESPACE "Helpdesk"

namespace Helpdesk
{
	// For the record rules of what belongs to a team: those open to every Help Desk user, and those the user is a member of.
	inline Strata::FDomain OfSeenTeam()
	{
		return Strata::FDomain{{.Field = "team_id.privacy_visibility", .OperatorCode = ST_EQ, .Value = "internal"}} || Strata::FDomain{{.Field = "team_id.member_ids", .OperatorCode = ST_EQ, .Value = Strata::UserId}};
	}
} // namespace Helpdesk

struct FHelpdeskTag : Strata::TModel<FHelpdeskTag>
{
	STRATA_MODEL_CLASS(FHelpdeskTag)
	static constexpr auto _name = "helpdesk.tag";
	static constexpr auto _description = "Ticket Tags";
	static constexpr auto _order = "name";

	Strata::FChar Name = Char("name").Required();
	Strata::FInteger Color = Integer("color").String("Color").Default(0);
};

// A column of the board of every team it belongs to. A ticket in a folded one is closed.
struct FHelpdeskStage : Strata::TModel<FHelpdeskStage>
{
	STRATA_MODEL_CLASS(FHelpdeskStage)
	static constexpr auto _name = "helpdesk.stage";
	static constexpr auto _description = "Ticket Stage";
	static constexpr auto _order = "sequence, id";

	Strata::FChar Name = Char("name").Required();
	Strata::FInteger Sequence = Integer("sequence").Default(10);
	Strata::FBoolean Fold = Boolean("fold").String("Folded in Kanban").Default(false).Help("Tickets in this stage are closed, and its column starts folded.");
	Strata::FBoolean Active = Boolean("active").Default(true);
	Strata::FMany2many TeamIds = Many2many("team_ids", "helpdesk.team").String("Teams");
	Strata::FMany2one TemplateId = Many2one("template_id", "mail.template").String("Email to the customer").OnDelete(Strata::SetNull).Help("Sent by itself when a ticket comes into this stage.");
	Strata::FBoolean AsksRating = Boolean("asks_rating").String("Asks for a rating").Default(false).Help("The email ends with three faces the customer chooses from. It is only sent for teams with customer ratings, and only until the customer has answered.");

	STRATA_CONSTRAINS("_check_template", CheckTemplate, "template_id")
	void CheckTemplate_Implementation()
	{
		for (const FHelpdeskStage& Stage : *this)
		{
			const Strata::FRecordset Template = Stage.Sudo().Related("template_id");
			if (!Template.IsEmpty() && Template.Get("model").AsStr() != "helpdesk.ticket")
			{
				throw Strata::FError(LOCTEXT("OtherText", "That text is for other records than tickets."));
			}
		}
	}
};

// Who takes the tickets with a tag, for a team that hands them out by what people know.
struct FHelpdeskTagAssignment : Strata::TModel<FHelpdeskTagAssignment>
{
	STRATA_MODEL_CLASS(FHelpdeskTagAssignment)
	static constexpr auto _name = "helpdesk.tag.assignment";
	static constexpr auto _description = "Who takes a Tag";
	static constexpr auto _rec_name = "tag_id";

	Strata::FMany2one TeamId = Many2one("team_id", "helpdesk.team").String("Team").Required().Index().OnDelete(Strata::Cascade);
	Strata::FMany2one TagId = Many2one("tag_id", "helpdesk.tag").String("Tag").Required().OnDelete(Strata::Cascade);
	Strata::FMany2many UserIds = Many2many("user_ids", "res.users").String("Taken by");

	Strata::FConstraint OneEach = Unique("tag_team_unique", {"team_id", "tag_id"}, "This tag is there already: add the people to it.");

	Strata::FRecordRule CompanyRule = Rule("helpdesk_tag_assignment_comp_rule", LOCTEXT("RuleTagCompany", "Who takes which tag, in teams of the user's companies"), Strata::FDomain{{.Field = "team_id.company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();
	Strata::FRecordRule VisibleRule = Rule("helpdesk_tag_assignment_visibility_rule", LOCTEXT("RuleTagVisible", "Who takes which tag, in the teams the user sees"), Helpdesk::OfSeenTeam()).OnFor({"helpdesk.group_helpdesk_user"});
	Strata::FRecordRule AllRule = Rule("helpdesk_tag_assignment_manager_rule", LOCTEXT("RuleTagAll", "Who takes which tag, in every team"), Strata::FDomain()).OnFor({"helpdesk.group_helpdesk_manager"});
};

struct FHelpdeskTeam : Strata::TModel<FHelpdeskTeam>
{
	STRATA_MODEL_CLASS(FHelpdeskTeam)
	static constexpr auto _name = "helpdesk.team";
	static constexpr auto _inherit = "mail.thread";
	static constexpr auto _description = "Helpdesk Team";
	static constexpr auto _order = "sequence, name, id";

	Strata::FChar Name = Char("name").Required().Tracking();
	Strata::FText Description = Text("description");
	Strata::FBoolean Active = Boolean("active").Default(true);
	Strata::FInteger Sequence = Integer("sequence").Default(10);
	Strata::FInteger Color = Integer("color").Default(0);
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Required().DefaultFrom("_default_company");
	Strata::FSelection PrivacyVisibility = Selection("privacy_visibility", {{"invited_internal", "Members of the team only"}, {"internal", "Every Help Desk user"}})
	                                           .String("Visibility")
	                                           .Required()
	                                           .Default("internal")
	                                           .Tracking()
	                                           .Help("Who sees the team and its tickets. Whoever a ticket is assigned to always sees that ticket.");
	Strata::FMany2many MemberIds = Many2many("member_ids", "res.users").String("Members").Help("Who works in the team. Empty: everybody who uses the Help Desk.");
	Strata::FMany2many StageIds = Many2many("stage_ids", "helpdesk.stage").String("Stages").Help("A new team starts with the stages the app came with.");
	Strata::FOne2many TicketIds = One2many("ticket_ids", "helpdesk.ticket", "team_id").String("Tickets");

	// Handing out.
	Strata::FBoolean AutoAssignment = Boolean("auto_assignment").String("Hand out new tickets").Default(false);
	Strata::FSelection AssignMethod = Selection("assign_method", {{"randomly", "Everybody gets as many tickets"}, {"balanced", "Everybody has as many open tickets"}, {"tags", "By tag"}}).String("How").Required().Default("balanced");
	Strata::FOne2many TagAssignmentIds = One2many("tag_assignment_ids", "helpdesk.tag.assignment", "team_id").String("Who takes which tag");

	// The address that makes a ticket of each letter.
	Strata::FChar AliasName = Char("alias_name").String("Email Address").Copy(false).Help("Each email to this address becomes a ticket, such as support@example.com. Its letters have to reach the mailbox Strata fetches from.");
	Strata::FMany2one AliasId = Many2one("alias_id", "mail.alias").Copy(false).Secret().OnDelete(Strata::SetNull);

	Strata::FMany2one ResourceCalendarId = Many2one("resource_calendar_id", "resource.calendar").String("Working Hours").DefaultFrom("_default_calendar").OnDelete(Strata::Restrict).Help("The hours that count for the team's promises and times. Empty: every hour of every day.");
	Strata::FBoolean UseSla = Boolean("use_sla").String("Time Promises").Default(false).Help("Tickets must reach a stage within so many working hours.");
	Strata::FOne2many SlaIds = One2many("sla_ids", "helpdesk.sla", "team_id").String("Promises");
	Strata::FBoolean UseRating = Boolean("use_rating").String("Customer Ratings").Default(false);

	// Silent tickets.
	Strata::FBoolean AutoCloseTicket = Boolean("auto_close_ticket").String("Close silent tickets").Default(false);
	Strata::FInteger AutoCloseDay = Integer("auto_close_day").String("After days without a word").Default(7);
	Strata::FMany2many FromStageIds = Many2many("from_stage_ids", "helpdesk.stage").Relation("helpdesk_team_from_stage_rel", "team_id", "stage_id").String("In stages").Help("Empty: every stage that is not closed.");
	Strata::FMany2one ToStageId = Many2one("to_stage_id", "helpdesk.stage").String("Move to").OnDelete(Strata::SetNull).Help("Empty: the first closed stage.");

	// What the overview shows.
	Strata::FInteger OpenTicketCount = Integer("open_ticket_count").String("Open").Compute("_compute_counts");
	Strata::FInteger UnassignedTickets = Integer("unassigned_tickets").String("Unassigned").Compute("_compute_counts");
	Strata::FInteger UrgentTicket = Integer("urgent_ticket").String("Urgent").Compute("_compute_counts");
	Strata::FInteger SlaFailed = Integer("sla_failed").String("Late").Compute("_compute_counts");
	Strata::FInteger TicketClosed = Integer("ticket_closed").String("Closed in 7 days").Compute("_compute_counts");
	Strata::FInteger SuccessRate = Integer("success_rate").String("Promises kept (%)").Compute("_compute_counts").Help("Of the promises that ended in the last 30 days.");
	Strata::FInteger RatingPercentage = Integer("rating_percentage").String("Satisfied (%)").Compute("_compute_counts").Help("Of the ratings of the last 30 days.");

	Strata::FConstraint SomeDays = Check("check_auto_close_day", Strata::FDomain{{.Field = "auto_close_day", .OperatorCode = ST_GT, .Value = 0}}, "A ticket is silent for one day at the least.");

	Strata::FRecordRule CompanyRule = Rule("helpdesk_team_comp_rule", LOCTEXT("RuleTeamCompany", "Teams of the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();
	Strata::FRecordRule VisibleRule = Rule("helpdesk_team_visibility_rule", LOCTEXT("RuleTeamVisible", "Teams open to every Help Desk user, and those the user is a member of"),
	                                       Strata::FDomain{{.Field = "privacy_visibility", .OperatorCode = ST_EQ, .Value = "internal"}} || Strata::FDomain{{.Field = "member_ids", .OperatorCode = ST_EQ, .Value = Strata::UserId}})
	                                      .OnFor({"helpdesk.group_helpdesk_user"});
	Strata::FRecordRule AllRule = Rule("helpdesk_team_manager_rule", LOCTEXT("RuleTeamAll", "Every team"), Strata::FDomain()).OnFor({"helpdesk.group_helpdesk_manager"});

	STRATA_METHOD("_default_company", DefaultCompany)
	Strata::FValue DefaultCompany_Implementation()
	{
		return Strata::FValue::Ref(Env().Company().Id());
	}
	STRATA_METHOD("_default_calendar", DefaultCalendar)
	Strata::FValue DefaultCalendar_Implementation()
	{
		const Strata::FRecordset Hours = Env().Sudo().Company().Related("resource_calendar_id");
		return Hours.IsEmpty() ? Strata::FValue() : Strata::FValue::Ref(Hours.Id());
	}
	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals)
	{
		if (!Vals.Has("stage_ids"))
		{
			Vals.Set("stage_ids", Strata::FValue::Ids(Env().Sudo()["helpdesk.stage"].Browse(FirstStages())));
		}
		const Strata::FRecordset Made = Super(Vals);
		KeepAddress(Made);
		return Made;
	}
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals)
	{
		const bool bDone = Super(Vals);
		if (Vals.Has("alias_name") || Vals.Has("company_id"))
		{
			for (const Strata::FRecordset& Team : *this)
			{
				KeepAddress(Team);
			}
		}
		return bDone;
	}
	STRATA_METHOD("unlink", OnUnlink)
	bool OnUnlink_Implementation(Strata::FSuper Super)
	{
		Strata::FRecordset Addresses = Env().Sudo()["mail.alias"];
		for (const Strata::FRecordset& Team : *this)
		{
			Addresses = Addresses | OwnAddress(Team);
		}
		const bool bDone = Super();
		Strata::Base::Unlink(Addresses);
		return bDone;
	}

	STRATA_METHOD("_compute_counts", ComputeCounts)
	void ComputeCounts_Implementation()
	{
		const Strata::FDomain Open{{.Field = "stage_id.fold", .OperatorCode = ST_EQ, .Value = false}};
		const Strata::FDatetimeValue Week = Strata::Now().AddSeconds(-7.0 * 86400);
		const Strata::FDatetimeValue Month = Strata::Now().AddSeconds(-30.0 * 86400);
		const FCounts All = CountBy("helpdesk.ticket", Open);
		const FCounts Nobody = CountBy("helpdesk.ticket", Open && Strata::FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = Strata::FValue()}});
		const FCounts Urgent = CountBy("helpdesk.ticket", Open && Strata::FDomain{{.Field = "priority", .OperatorCode = ST_EQ, .Value = "3"}});
		const FCounts Late = CountBy("helpdesk.ticket", Open && Strata::FDomain{{.Field = "sla_state", .OperatorCode = ST_EQ, .Value = "failed"}});
		const FCounts Closed = CountBy("helpdesk.ticket", Strata::FDomain{{.Field = "close_date", .OperatorCode = ST_GE, .Value = Week}});
		const FCounts Rated = CountBy("helpdesk.ticket", Strata::FDomain{{.Field = "rating_date", .OperatorCode = ST_GE, .Value = Month}});
		const FCounts Happy = CountBy("helpdesk.ticket", Strata::FDomain{{.Field = "rating_date", .OperatorCode = ST_GE, .Value = Month}, {.Field = "rating", .OperatorCode = ST_EQ, .Value = "good"}});
		const FCounts Kept = CountBy("helpdesk.sla.status", Strata::FDomain{{.Field = "status", .OperatorCode = ST_EQ, .Value = "reached"}, {.Field = "reached_datetime", .OperatorCode = ST_GE, .Value = Month}});
		const FCounts Broken = CountBy("helpdesk.sla.status", Strata::FDomain{{.Field = "status", .OperatorCode = ST_EQ, .Value = "failed"}, {.Field = "deadline", .OperatorCode = ST_GE, .Value = Month}});
		for (const FHelpdeskTeam& Team : *this)
		{
			const st_id Id = Team.Id();
			Team.OpenTicketCount = Of(All, Id);
			Team.UnassignedTickets = Of(Nobody, Id);
			Team.UrgentTicket = Of(Urgent, Id);
			Team.SlaFailed = Of(Late, Id);
			Team.TicketClosed = Of(Closed, Id);
			Team.SuccessRate = PercentOf(Of(Kept, Id), Of(Kept, Id) + Of(Broken, Id));
			Team.RatingPercentage = PercentOf(Of(Happy, Id), Of(Rated, Id));
		}
	}

private:
	// The stages the app came with, those that are still there.
	[[nodiscard]] std::vector<st_id> FirstStages() const
	{
		std::vector<st_id> Found;
		for (const char* Known : {"helpdesk.stage_new", "helpdesk.stage_in_progress", "helpdesk.stage_on_hold", "helpdesk.stage_solved", "helpdesk.stage_cancelled"})
		{
			Found.push_back(Env().Sudo().Ref(Known, false).Exists().Id()); // 0 for one that was deleted: no record
		}
		return Found;
	}

	using FCounts = std::map<st_id, int64_t>;

	static int64_t Of(const FCounts& Counts, st_id Team)
	{
		const auto Found = Counts.find(Team);
		return Found == Counts.end() ? 0 : Found->second;
	}
	static constexpr int64_t PercentOf(int64_t Part, int64_t Whole) noexcept
	{
		return (Whole != 0) ? ((Part * 100) + (Whole / 2)) / Whole : 0;
	}
	// How many records there are of each of these teams, of those the user may see.
	FCounts CountBy(const char* Model, const Strata::FDomain& Which) const
	{
		FCounts Out;
		for (const std::vector<Strata::FValue>& Row : Env()[Model].ReadGroup(Which && Strata::FDomain{{.Field = "team_id", .OperatorCode = ST_IN, .Value = Strata::FValue::Ids(*this)}}, {"team_id"}, {"__count"}))
		{
			Out[Row.at(0).AsInt()] = Row.at(1).AsInt();
		}
		return Out;
	}

	// The values its address has for new tickets.
	static std::string DefaultsOf(const Strata::FRecordset& Team)
	{
		return "{\"team_id\": " + std::to_string(Team.Id()) + "}";
	}
	// The address that was made for this team. A link somebody gave it to another address is no reason to change that one.
	static Strata::FRecordset OwnAddress(const Strata::FRecordset& Team)
	{
		return Team.Sudo().Related("alias_id").Filtered([&](const Strata::FRecordset& Alias)
		{ return Alias.Get("alias_defaults").AsStr() == DefaultsOf(Team); });
	}
	// The address among those that make records (mail.alias), as the team has it now.
	static void KeepAddress(const Strata::FRecordset& Team)
	{
		const Strata::FRecordset Own = Team.Sudo();
		const Strata::FRecordset Kept = OwnAddress(Own);
		const std::string Address(Mail::Trimmed(Own.Get("alias_name").AsStr()));
		const std::string Defaults = DefaultsOf(Team);
		const Strata::FEnv Root = Own.Env();
		if (Address.empty())
		{
			Strata::Base::Unlink(Kept);
			return;
		}
		Strata::FVals Vals = Root.Vals({{"alias_name", Address}, {"company_id", Own.Get("company_id")}});
		if (!Kept.IsEmpty())
		{
			Strata::Base::Write(Kept, Vals);
			return;
		}
		Vals.Set("alias_model", "helpdesk.ticket");
		Vals.Set("alias_defaults", Root.Hold(Defaults));
		Strata::Base::Write(Own, Root.Vals({{"alias_id", Strata::FValue::Ref(Strata::Base::Create(Root["mail.alias"], Vals).Id())}}));
	}
};

#undef LOCTEXT_NAMESPACE
