// Time promises: a team says within how many working hours tickets of some kind reach a stage (helpdesk.sla), and each ticket
// keeps how it stands with each promise that is for it (helpdesk.sla.status): until when, kept or broken.
#pragma once
#include "HelpdeskTeam.h"

#include <algorithm>
#include <optional>
#include <string_view>

#define LOCTEXT_NAMESPACE "Helpdesk"

namespace Helpdesk
{
	// How pressing a ticket is, as Odoo numbers it.
#define HELPDESK_PRIORITIES {{"0", "Low priority"}, {"1", "Medium priority"}, {"2", "High priority"}, {"3", "Urgent"}}

	// The hours that count for a team.
	inline Resource::FWorkingTime HoursOf(const Strata::FRecordset& Team)
	{
		return Strata::Cast<FResourceCalendar>(Team.Sudo().Related("resource_calendar_id")).WorkingTime();
	}
} // namespace Helpdesk

struct FHelpdeskSla : Strata::TModel<FHelpdeskSla>
{
	STRATA_MODEL_CLASS(FHelpdeskSla)
	static constexpr auto _name = "helpdesk.sla";
	static constexpr auto _description = "Time Promise";
	static constexpr auto _order = "name, id";

	Strata::FChar Name = Char("name").Required();
	Strata::FBoolean Active = Boolean("active").Default(true);
	Strata::FMany2one TeamId = Many2one("team_id", "helpdesk.team").String("Team").Required().Index().OnDelete(Strata::Cascade);
	Strata::FSelection Priority = Selection("priority", HELPDESK_PRIORITIES).String("Priority").Required().Default("0").Help("For tickets of this priority.");
	Strata::FMany2many TagIds = Many2many("tag_ids", "helpdesk.tag").String("Tags").Help("For tickets with one of these tags. Empty: with any or none.");
	Strata::FMany2many PartnerIds = Many2many("partner_ids", "res.partner").String("Customers").Help("For tickets of these customers. Empty: of anybody.");
	Strata::FMany2one StageId = Many2one("stage_id", "helpdesk.stage").String("Reach Stage").Required().OnDelete(Strata::Cascade).Help("The stage a ticket reaches in time, or one after it.");
	Strata::FFloat Time = Float("time").String("Within").Required().Default(8.0).Help("Working hours from the moment the ticket came.");
	Strata::FMany2many ExcludeStageIds = Many2many("exclude_stage_ids", "helpdesk.stage").Relation("helpdesk_sla_exclude_stage_rel", "sla_id", "stage_id").String("Except in").Help("The time a ticket spends in these stages does not count, such as while the customer is asked something.");

	Strata::FConstraint SomeTime = Check("check_time", Strata::FDomain{{.Field = "time", .OperatorCode = ST_GT, .Value = 0.0}, {.Field = "time", .OperatorCode = ST_LE, .Value = 87600.0}}, "A promise leaves some time to keep it, and ten years at the most.");

	Strata::FRecordRule TeamRule = Rule("helpdesk_sla_comp_rule", LOCTEXT("RuleSla", "Promises of the teams of the user's companies"), Strata::FDomain{{.Field = "team_id.company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();
	Strata::FRecordRule VisibleRule = Rule("helpdesk_sla_visibility_rule", LOCTEXT("RuleSlaVisible", "Promises of the teams the user sees"), Helpdesk::OfSeenTeam()).OnFor({"helpdesk.group_helpdesk_user"});
	Strata::FRecordRule AllRule = Rule("helpdesk_sla_manager_rule", LOCTEXT("RuleSlaAll", "Every promise"), Strata::FDomain()).OnFor({"helpdesk.group_helpdesk_manager"});

	// Whether the promise is for this ticket.
	[[nodiscard]] bool IsFor(const Strata::FRecordset& Ticket) const
	{
		const Strata::FRecordset Tags = Related("tag_ids");
		const Strata::FRecordset Customers = Related("partner_ids");
		const Strata::FRecordset Customer = Ticket.Related("partner_id");
		const auto HasOneOf = [](const Strata::FRecordset& Wanted, const Strata::FRecordset& Some)
		{
			const std::vector<st_id> Ids = Some.Ids();
			return Wanted.IsEmpty() || std::ranges::any_of(Ids, [&Wanted](st_id Id)
			{ return Wanted.Contains(Id); });
		};
		return Get("priority").AsStr() == Ticket.Get("priority").AsStr() && HasOneOf(Tags, Ticket.Related("tag_ids")) && HasOneOf(Customers, Customer);
	}
};

// How a ticket stands with one promise. Only the code below writes it.
struct FHelpdeskSlaStatus : Strata::TModel<FHelpdeskSlaStatus>
{
	STRATA_MODEL_CLASS(FHelpdeskSlaStatus)
	static constexpr auto _name = "helpdesk.sla.status";
	static constexpr auto _description = "Ticket and Promise";
	static constexpr auto _order = "deadline, id";
	static constexpr auto _rec_name = "sla_id";
	static constexpr bool _by_code = true;

	Strata::FMany2one TicketId = Many2one("ticket_id", "helpdesk.ticket").String("Ticket").Required().Index().OnDelete(Strata::Cascade);
	Strata::FMany2one SlaId = Many2one("sla_id", "helpdesk.sla").String("Promise").Required().Index().OnDelete(Strata::Cascade);
	Strata::FMany2one TeamId = Many2one("team_id", "helpdesk.team").String("Team").Related("ticket_id.team_id").Store().Index();
	Strata::FMany2one UserId = Many2one("user_id", "res.users").String("Assigned to").Related("ticket_id.user_id").Store().Index();
	Strata::FDatetime Deadline = Datetime("deadline").String("Until").Index();
	Strata::FDatetime ReachedDatetime = Datetime("reached_datetime").String("Reached").Help("When the ticket came to the stage.");
	Strata::FSelection Status = Selection("status", {{"ongoing", "In Progress"}, {"reached", "Kept"}, {"failed", "Broken"}}).String("Status").Required().Default("ongoing").Index();
	// Working hours spent in the stages that do not count, and since when the ticket is in one now.
	Strata::FFloat PausedHours = Float("paused_hours").String("Hours not counted").Default(0.0);
	Strata::FDatetime PausedSince = Datetime("paused_since").String("Not counting since");

	Strata::FConstraint OneEach = Unique("ticket_sla_unique", {"ticket_id", "sla_id"}, "A ticket stands once with each promise.");

	Strata::FRecordRule CompanyRule = Rule("helpdesk_sla_status_comp_rule", LOCTEXT("RuleStatusCompany", "How tickets of the user's companies stand"), Strata::FDomain{{.Field = "team_id.company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();
	Strata::FRecordRule VisibleRule = Rule("helpdesk_sla_status_visibility_rule", LOCTEXT("RuleStatusVisible", "How the tickets stand that the user sees"),
	                                       Helpdesk::OfSeenTeam() || Strata::FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = Strata::UserId}})
	                                      .OnFor({"helpdesk.group_helpdesk_user"});
	Strata::FRecordRule AllRule = Rule("helpdesk_sla_status_manager_rule", LOCTEXT("RuleStatusAll", "How every ticket stands"), Strata::FDomain()).OnFor({"helpdesk.group_helpdesk_manager"});

	// Marks the promises whose time is over as broken. Run by "Check time promises".
	STRATA_METHOD("_cron_check_promises", CheckPromises)
	void CheckPromises_Implementation(); // Helpdesk.cpp
};

namespace Helpdesk
{
	// The promises that are for a ticket, brought up to date with where it is now.
	class FPromises
	{
		const Strata::FRecordset Ticket, Team;
		const Resource::FWorkingTime Hours;
		const Strata::FDatetimeValue At = Strata::Now();

		static bool IsThereOrPast(const Strata::FRecordset& Stage, const Strata::FRecordset& Wanted)
		{
			const auto PlaceOf = [](const Strata::FRecordset& One)
			{ return std::pair(One.Get("sequence").AsInt(), One.Id()); };
			return !Stage.IsEmpty() && PlaceOf(Stage) >= PlaceOf(Wanted);
		}

		// What was promised and is for this ticket has a row; what is not for it any more has none, unless that was settled before.
		[[nodiscard]] Strata::FRecordset Rows() const
		{
			const Strata::FRecordset All = Ticket.Env()["helpdesk.sla.status"];
			const Strata::FDomain Own{{.Field = "ticket_id", .OperatorCode = ST_EQ, .Value = Strata::FValue::Ref(Ticket.Id())}};
			std::vector<st_id> Had;
			std::vector<st_id> Over;
			for (const Strata::FRecordset&& Row : Strata::Base::Search(All, Own))
			{
				const Strata::FRecordset Policy = Row.Related("sla_id");
				const bool bStays = Row.Get("status").AsStr() != "ongoing" || (IsWanted(Policy) && Strata::Cast<FHelpdeskSla>(Policy).IsFor(Ticket));
				(bStays ? Had : Over).push_back(bStays ? Policy.Id() : Row.Id());
			}
			Strata::Base::Unlink(All.Browse(Over));
			for (const Strata::FRecordset&& Policy : Strata::Base::Search(Ticket.Env()["helpdesk.sla"], Strata::FDomain{{.Field = "team_id", .OperatorCode = ST_EQ, .Value = Strata::FValue::Ref(Team.Id())}}))
			{
				if (IsWanted(Policy) && Strata::Cast<FHelpdeskSla>(Policy).IsFor(Ticket) && std::ranges::find(Had, Policy.Id()) == Had.end())
				{
					Strata::Base::Create(All, Ticket.Env().Vals({{"ticket_id", Strata::FValue::Ref(Ticket.Id())}, {"sla_id", Strata::FValue::Ref(Policy.Id())}}));
				}
			}
			return Strata::Base::Search(All, Own);
		}
		[[nodiscard]] bool IsWanted(const Strata::FRecordset& Policy) const
		{
			return Team.Get("use_sla").AsBool() && Policy.Get("active").AsBool() && Policy.Related("team_id").Id() == Team.Id();
		}

		// When what is reached now was reached: the first time that was seen.
		[[nodiscard]] Strata::FValue FirstReached(const Strata::FRecordset& Row) const
		{
			const Strata::FValue Before = Row.Get("reached_datetime");
			return Before.IsNull() ? Strata::FValue(At) : Before;
		}

		void Update(const Strata::FRecordset& Row) const
		{
			const Strata::FRecordset Policy = Row.Related("sla_id");
			const Strata::FRecordset Stage = Ticket.Related("stage_id");
			const std::string Was(Row.Get("status").AsStr());
			const bool bStops = Policy.Related("exclude_stage_ids").Contains(Stage.Id());
			const bool bPast = IsThereOrPast(Stage, Policy.Related("stage_id"));
			if (Was == "reached" && bPast)
			{
				return; // kept is kept, in a stage whose time does not count as in any other
			}
			const bool bPaused = bStops;
			const bool bThere = !bStops && bPast; // one not kept yet is not kept by a stage that only waits
			Strata::FVals Vals = Row.Env().Vals();
			double NotCounted = Row.Get("paused_hours").AsFloat();
			const Strata::FValue Since = Row.Get("paused_since");
			if (!Since.IsNull() && !bPaused)
			{
				NotCounted += Hours.Between(Since.AsDatetime(), At);
				Vals.Set("paused_since", Strata::FValue());
				Vals.Set("paused_hours", NotCounted);
			}
			else if (Since.IsNull() && bPaused)
			{
				Vals.Set("paused_since", At);
			}
			const std::optional<Strata::FDatetimeValue> Deadline = bPaused ? std::nullopt : Hours.After(Ticket.Get("opened_on").AsDatetime(), Policy.Get("time").AsFloat() + NotCounted);
			const bool bLate = Was == "failed" || (Deadline && At.Micros > Deadline->Micros); // untested (> as >=): the very instant its time is over
			Vals.Set("reached_datetime", bThere ? FirstReached(Row) : Strata::FValue());
			std::string_view Status = bThere ? std::string_view("reached") : std::string_view("ongoing");
			if (bLate)
			{
				Status = "failed";
			}
			Vals.Set("status", Status);
			if (Was != "failed")
			{ // of a broken one it stays, to show by how much
				Vals.Set("deadline", Deadline ? Strata::FValue(*Deadline) : Strata::FValue());
			}
			Strata::Base::Write(Row, Vals);
		}

	public:
		explicit FPromises(const Strata::FRecordset& InTicket)
			: Ticket(InTicket.Sudo()), Team(Ticket.Related("team_id")), Hours(HoursOf(Team))
		{
		}
		FPromises(const FPromises&) = delete;
		FPromises& operator=(const FPromises&) = delete;
		FPromises(FPromises&&) = delete;
		FPromises& operator=(FPromises&&) = delete;
		~FPromises() = default;

		void Settle() const
		{
			std::optional<Strata::FDatetimeValue> Next;
			bool bFailed = false;
			bool bOngoing = false;
			const Strata::FRecordset All = Rows();
			for (const Strata::FRecordset&& Row : All)
			{
				Update(Row);
				const std::string_view Is = Row.Get("status").AsStr();
				bFailed = bFailed || Is == "failed";
				bOngoing = bOngoing || Is == "ongoing";
				const Strata::FValue Deadline = Row.Get("deadline");
				if (Is == "ongoing" && !Deadline.IsNull())
				{
					Next = std::min(Next.value_or(Deadline.AsDatetime()), Deadline.AsDatetime());
				}
			}
			std::string_view State = bOngoing ? std::string_view("ongoing") : std::string_view("reached");
			if (bFailed)
			{
				State = "failed";
			}
			Strata::Base::Write(Ticket, Ticket.Env().Vals({{"sla_deadline", Next ? Strata::FValue(*Next) : Strata::FValue()}, {"sla_state", All.IsEmpty() ? Strata::FValue() : Strata::FValue(State)}}));
		}
	};
} // namespace Helpdesk

#undef LOCTEXT_NAMESPACE
