// The Help Desk app as a library Strata mounts: what tickets do by themselves (HelpdeskTicket.h says what each part is for).
#include "HelpdeskTicket.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "base/models/ir_open_page.h"
#include "base/models/ir_sequence.h"
#include "base/models/res_groups.h"
#include "helpdesk/HelpdeskSla.h"
#include "helpdesk/HelpdeskTeam.h"
#include "mail/Mail.h"
#include "mail/MailIn.h"
#include "mail/MailOut.h"

#include <cstdint>
#include <string>
#include <vector>

#define LOCTEXT_NAMESPACE "Helpdesk"

using namespace Strata;

namespace
{
	constexpr int64_t RatingDays = 30; // how long the link in a closed ticket's email works

	FValue HoursSince(const FRecordset& Ticket, FDatetimeValue At)
	{
		return Helpdesk::HoursOf(Ticket.Related("team_id")).Between(Ticket.Get("opened_on").AsDatetime(), At);
	}

	bool IsClosed(const FRecordset& Ticket)
	{
		const FRecordset Stage = Ticket.Related("stage_id");
		return !Stage.IsEmpty() && Stage.Get("fold").AsBool();
	}

	// Whether a rating link for this ticket is still open for an answer.
	bool HasOpenRatingLink(const FRecordset& Ticket)
	{
		FDomain Open{{.Field = "res_model", .OperatorCode = ST_EQ, .Value = Ticket.Env().Hold(Ticket.Model())},
		             {.Field = "res_id", .OperatorCode = ST_EQ, .Value = Ticket.Id()},
		             {.Field = "answered", .OperatorCode = ST_EQ, .Value = FValue()},
		             {.Field = "until", .OperatorCode = ST_GT, .Value = Now()}};
		return !Base::Search(Ticket.Env().Sudo()["ir.open.link"], Open.Limit(1)).IsEmpty();
	}

	// Who may be given the tickets of a team: its members, else whoever uses the Help Desk; by tag, those named for one of
	// the ticket's tags. Only people who may open the ticket.
	std::vector<st_id> TakersOf(const FRecordset& Ticket, const FRecordset& Team)
	{
		std::vector<st_id> People = Team.Related("member_ids").Ids();
		if (Team.Get("assign_method").AsStr() == "tags")
		{
			People = Base::Search(Team.Env()["helpdesk.tag.assignment"], FDomain{{.Field = "team_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Team.Id())}, {.Field = "tag_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Ticket.Related("tag_ids"))}}).Mapped("user_ids").Ids();
		}
		else if (People.empty())
		{
			People = Base::HoldersOf(Team.Env(), "helpdesk.group_helpdesk_user").Ids();
		}
		std::erase_if(People, [&Ticket](st_id Person)
		{
			return !Ticket.Env()["res.users"].Browse({Person}).Get("active").AsBool() || Ticket.AllowedFor(Person, EPerm::Write).IsEmpty();
		});
		return People;
	}
} // namespace

void FHelpdeskSlaStatus::CheckPromises_Implementation()
{
	const FRecordset Over = Base::Search(Env().Sudo()["helpdesk.sla.status"], FDomain{{.Field = "status", .OperatorCode = ST_EQ, .Value = "ongoing"}, {.Field = "deadline", .OperatorCode = ST_LT, .Value = Now()}});
	for (const FRecordset&& Ticket : Over.Mapped("ticket_id"))
	{
		Helpdesk::FPromises(Ticket).Settle();
	}
}

FRecordset FHelpdeskTicket::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	Vals.Set("ticket_ref", FIrSequence::Next(Env(), "helpdesk.ticket"));
	if (Vals.Get("opened_on").IsNull())
	{
		Vals.Set("opened_on", Now());
	}
	if (!Vals.Has("team_id"))
	{
		Vals.Set("team_id", DefaultTeam());
	}
	if (!Vals.Has("stage_id"))
	{
		Vals.Set("stage_id", FirstStageOf(Vals.Get("team_id").AsInt()));
	}
	const FRecordset Made = Super(Vals);
	if (!Env().Context("made_of_letter").AsBool())
	{
		// A step of its own begins with what follows from the ticket being made: whose it is, and the address the letter goes to.
		Env().Atomic([&]
		{ Cast<FHelpdeskTicket>(Made).TellCustomer(""); });
	}
	return Made;
}

bool FHelpdeskTicket::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	const bool bDone = Super(Vals);
	if (Vals.Has("tag_ids"))
	{
		for (const FRecordset& Ticket : *this)
		{
			Settle(Ticket.Sudo(), false);
		}
	}
	if (Vals.Has("team_id") && !Vals.Has("stage_id"))
	{ // in a team without its stage it starts anew
		for (const FRecordset& Ticket : *this)
		{
			const FRecordset Team = Ticket.Sudo().Related("team_id");
			if (!Team.Related("stage_ids").Contains(Ticket.Related("stage_id").Id()))
			{
				Base::Write(Ticket, Env().Vals({{"stage_id", FirstStageOf(Team.Id())}}));
			}
		}
	}
	return bDone;
}

FValue FHelpdeskTicket::FirstStageOf(st_id Team) const
{
	const FRecordset First = Base::Search(Env().Sudo()["helpdesk.stage"], FDomain{{.Field = "team_ids", .OperatorCode = ST_EQ, .Value = FValue::Ref(Team)}}.Limit(1));
	return First.IsEmpty() ? FValue() : FValue::Ref(First.Id());
}

void FHelpdeskTicket::AfterChange_Implementation()
{
	for (const FHelpdeskTicket& One : *this)
	{
		const FRecordset Ticket = One.Sudo();
		const bool bMade = One.IsMadeNow();
		const bool bStage = bMade || One.Before("stage_id").AsInt() != Ticket.Related("stage_id").Id();
		const FRecordset Customer = Ticket.Related("partner_id");
		if (!Customer.IsEmpty() && One.Before("partner_id").AsInt() != Customer.Id())
		{
			Base::Write(Ticket, Env().Vals({{"partner_name", Customer.Get("name")}, {"partner_email", Customer.Get("email")}}));
		}
		Settle(Ticket, bStage);
		if (bStage && !bMade)
		{
			Cast<FHelpdeskTicket>(Ticket).TellCustomer("");
		}
	}
}

void FHelpdeskTicket::Settle(const FRecordset& Ticket, bool bStageChanged) const
{
	HandOut(Ticket);
	UpdateTimes(Ticket, bStageChanged);
	Helpdesk::FPromises(Ticket).Settle();
}

void FHelpdeskTicket::UpdateTimes(const FRecordset& Ticket, bool bStageChanged) const
{
	const FDatetimeValue At = Now();
	FVals Vals = Env().Vals();
	if (Ticket.Get("assign_date").IsNull() && !Ticket.Related("user_id").IsEmpty())
	{
		Vals.Set("assign_date", At);
		Vals.Set("assign_hours", HoursSince(Ticket, At));
	}
	if (bStageChanged)
	{
		const bool bClosed = IsClosed(Ticket);
		Vals.Set("date_last_stage_update", At);
		if (bClosed != !Ticket.Get("close_date").IsNull())
		{
			Vals.Set("close_date", bClosed ? FValue(At) : FValue());
			Vals.Set("close_hours", bClosed ? HoursSince(Ticket, At) : FValue(0.0));
		}
	}
	Base::Write(Ticket, Vals);
}

void FHelpdeskTicket::HandOut(const FRecordset& Ticket) const
{
	const FRecordset Team = Ticket.Related("team_id");
	if (!Team.Get("auto_assignment").AsBool() || !Ticket.Related("user_id").IsEmpty() || IsClosed(Ticket))
	{
		return;
	}
	// The one with the fewest tickets: open ones, or all they ever had here.
	const FDomain Counted = Team.Get("assign_method").AsStr() == "randomly" ? FDomain{{.Field = "team_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Team.Id())}} : FDomain{{.Field = "team_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Team.Id())}, {.Field = "stage_id.fold", .OperatorCode = ST_EQ, .Value = false}};
	st_id Chosen = 0;
	int64_t Fewest = 0;
	for (const st_id Person : TakersOf(Ticket, Team))
	{
		const int64_t Has = Base::SearchCount(Env().Sudo()["helpdesk.ticket"], Counted && FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Person)}});
		if ((Chosen == 0) || Has < Fewest)
		{
			Chosen = Person;
			Fewest = Has;
		}
	}
	Base::Write(Ticket, Env().Vals({{"user_id", FValue::Ref(Chosen)}})); // 0: there is nobody to give it to, and it stays free
}

void FHelpdeskTicket::TellCustomer(std::string_view Answers) const
{
	const FRecordset Ticket = Sudo();
	const FRecordset Stage = Ticket.Related("stage_id");
	const FRecordset Template = Ticket.Mapped("stage_id.template_id");
	const FRecordset Customer = Ticket.Related("partner_id");
	if (Template.IsEmpty() || Env().Context("tracking_disable").AsBool()) // an import, as in Odoo: a file of old tickets thanks nobody
	{
		return;
	}
	Mail::FDocument More{{"answers", Answers}, {"buttons", Mail::FDocument::array()}};
	if (Stage.Get("asks_rating").AsBool() && Ticket.Related("team_id").Get("use_rating").AsBool() && Ticket.Get("rating").IsNull() && !HasOpenRatingLink(Ticket))
	{
		const FContextScope Language = Env().WithContext({{"lang", Customer.IsEmpty() || Customer.Get("lang").IsNull() ? Env().Context("lang") : Customer.Get("lang")}});
		const std::string Link(Base::OpenLinkTo(Ticket, RatingDays));
		if (!Link.empty())
		{
			More["buttons"] = {{{"name", "\U0001F642 " + LOCTEXT("Good", "Satisfied").ToString()}, {"address", Link + "/good"}},
			                   {{"name", "\U0001F610 " + LOCTEXT("Okay", "Okay").ToString()}, {"address", Link + "/okay"}},
			                   {{"name", "\U0001F641 " + LOCTEXT("Bad", "Dissatisfied").ToString()}, {"address", Link + "/bad"}}};
		}
	}
	Mail::SendAutomatic(Ticket, Template.Id(), Customer.Id(), Ticket.Get("partner_email").AsStr(), Env().Hold(More.dump()));
}

int64_t FHelpdeskTicket::MadeOfLetter_Implementation(FSuper Super, std::string_view Letter, std::string_view Defaults)
{
	const Mail::FCame Came = Mail::FCame::From(Letter);
	const FContextScope Scope = Env().WithContext({{"made_of_letter", true}});
	const int64_t Made = Super(Letter, Defaults);
	const FRecordset Ticket = Env()["helpdesk.ticket"].Browse({Made});
	if (Ticket.Get("partner_id").IsNull())
	{ // nobody with this address, or only in other companies (F53)
		Base::Write(Ticket, Env().Vals({{"partner_name", Env().Hold(Came.Name)}, {"partner_email", Env().Hold(Came.Address)}}));
	}
	return Made;
}

void FHelpdeskTicket::ThankFor_Implementation(FSuper Super, std::string_view Letter)
{
	Super(Letter);
	const Mail::FCame Came = Mail::FCame::From(Letter);
	if (!Came.bAutomatic)
	{
		TellCustomer(Came.Reference);
	}
}

std::string FHelpdeskTicket::NoteFirstAnswer_Implementation(FSuper Super, std::string_view Letter)
{
	const std::string Sent(Super(Letter));
	const FRecordset Ticket = Sudo();
	// not fuzzed: what message_send itself answered
	if (Ticket.Get("first_response_date").IsNull() && Mail::FDocument::parse(Sent).value("emails", 0) > 0)
	{
		const FDatetimeValue At = Now();
		Base::Write(Ticket, Env().Vals({{"first_response_date", At}, {"first_response_hours", HoursSince(Ticket, At)}}));
	}
	return Sent;
}

bool FHelpdeskTicket::AssignToMe_Implementation()
{
	return Base::Write(*this, Env().Vals({{"user_id", FValue::Ref(Env().Uid())}}));
}

std::string FHelpdeskTicket::ShowRatingPage_Implementation(FSuper /*unused*/)
{
	const FRecordset Ticket = Sudo();
	const FRecordset Customer = Ticket.Related("partner_id");
	const FContextScope Language = Env().WithContext({{"lang", Customer.IsEmpty() ? FValue() : Customer.Get("lang")}});
	const auto Choice = [](const char* Value, const FLocText& Label)
	{
		return Mail::FDocument{{"value", Value}, {"label", Label.ToString()}, {"face", Value}};
	};
	return Mail::FDocument{{"title", LOCTEXT("RateTitle", "How did we do?").ToString()},
	                       {"text", FLocText::Format(LOCTEXT("RateAbout", "Your request {0}"), Ticket.Get("ticket_ref").AsStr())}, // not its name: whoever wrote that may be another than who was sent here (497)
	                       {"choices", {Choice("good", LOCTEXT("Good", "Satisfied")), Choice("okay", LOCTEXT("Okay", "Okay")), Choice("bad", LOCTEXT("Bad", "Dissatisfied"))}},
	                       {"chosen", std::string(Ticket.Get("rating").AsStr())},
	                       {"comment", std::string(Ticket.Get("rating_text").AsStr())},
	                       {"comment_label", LOCTEXT("RateComment", "Is there anything you would like to add?").ToString()},
	                       {"send", LOCTEXT("RateSend", "Send").ToString()},
	                       {"thanks", LOCTEXT("RateThanks", "Thank you for telling us.").ToString()}}
	    .dump();
}

void FHelpdeskTicket::TakeRating_Implementation(FSuper /*unused*/, std::string_view Choice, std::string_view Comment)
{
	const FRecordset Ticket = Sudo();
	if (!Ticket.Get("rating").IsNull())
	{
		return; // a customer rates once (the owner, 2026-12-15)
	}
	const bool bSaidNow = !Comment.empty() && Comment != Ticket.Get("rating_text").AsStr();
	Base::Write(Ticket, Env().Vals({{"rating", Choice}, {"rating_text", Comment.empty() ? FValue() : FValue(Comment)}, {"rating_date", Now()}}));
	if (bSaidNow)
	{ // it stands among the messages, and the followers are told
		const Mail::FCame Said{.Subject = "", .Text = std::string(Comment), .Earlier = "", .Name = std::string(Ticket.Get("partner_name").AsStr()), .Address = std::string(Ticket.Get("partner_email").AsStr()), .Partner = Ticket.Related("partner_id").Id(), .Reference = "", .bAutomatic = false};
		Mail::ReceiveLetter(Ticket, Env().Hold(Said.AsText()), FValue::Ids(std::vector<st_id>()));
	}
}

void FHelpdeskTicket::CloseSilent_Implementation()
{
	const FEnv Root = Env().Sudo();
	for (const FRecordset&& Team : Base::Search(Root["helpdesk.team"], FDomain{{.Field = "auto_close_ticket", .OperatorCode = ST_EQ, .Value = true}}))
	{
		const FRecordset Stages = Team.Related("stage_ids");
		const FRecordset Chosen = Team.Related("to_stage_id");
		const FRecordset From = Team.Related("from_stage_ids");
		const FRecordset Closed = Stages.Filtered([](const FRecordset& Stage)
		{ return Stage.Get("fold").AsBool(); });
		const FRecordset Ends = Chosen.IsEmpty() ? Closed : Chosen;
		const st_id Target = Ends.IsEmpty() ? 0 : Ends.Id(0);
		const FDatetimeValue Since = Now().AddSeconds(-86400.0 * static_cast<double>(Team.Get("auto_close_day").AsInt()));
		const FDomain Silent = FDomain{{.Field = "team_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Team.Id())}, {.Field = "stage_id.fold", .OperatorCode = ST_EQ, .Value = false}, {.Field = "date_last_stage_update", .OperatorCode = ST_LT, .Value = Since}} && (From.IsEmpty() ? FDomain() : FDomain{{.Field = "stage_id", .OperatorCode = ST_IN, .Value = FValue::Ids(From)}});
		for (const FRecordset&& Ticket : Target ? Base::Search(Root["helpdesk.ticket"], Silent) : Root["helpdesk.ticket"].Browse(nullptr, 0))
		{ // speed: one question a ticket; only tickets that stood still for days are asked about
			if (Base::SearchCount(Root["helpdesk.ticket.message"], FDomain{{.Field = "res_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Ticket.Id())}, {.Field = "create_date", .OperatorCode = ST_GE, .Value = Since}}) == 0)
			{
				Base::Write(Ticket, Root.Vals({{"stage_id", FValue::Ref(Target)}}));
			}
		}
	}
}

#undef LOCTEXT_NAMESPACE

STRATA_APP()
{
	// untested: the tests have the app built in, and mount other libraries
	App.Register<FHelpdeskTag, FHelpdeskStage, FHelpdeskTagAssignment, FHelpdeskTeam, FHelpdeskSla, FHelpdeskSlaStatus, FHelpdeskTicket>();
}
