// Telling colleagues of what visitors sent (MessageNotices.h).
#include "MessageNotices.h"
#include "Addresses.h"
#include "Brought.h"
#include "FormRules.h"
#include "Messages.h"
#include "Strata/Model.h"
#include "studio/Documents.h"
#include "website/Content.h"
#include "website/Pieces.h"

#include <Strata/Base.h>
#include <base/models/ir_wording.h>
#include <base/models/res_groups.h>
#include <mail/MailOut.h>
#include <studio/FieldKinds.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#define LOCTEXT_NAMESPACE "Website"

using namespace Strata;
using Studio::FDocument;
using Website::MemberOf;
using Website::TextIn;

namespace
{
	constexpr double RoundSeconds = 15 * 60; // between two times somebody is told, as often as the scheduled action runs
	constexpr double LatestSeconds = 86400;  // what is older is not told any more
	constexpr uint32_t MostInRound = 2000;   // messages; the next round takes the rest
	constexpr size_t LongestFormName = 100;  // characters of it in a letter
	constexpr size_t MostFormsNamed = 10;    // in a letter

	// The numbers of the colleagues a form names, as they stand there.
	std::vector<st_id> NumbersIn(const FDocument& Form)
	{
		std::vector<st_id> Out;
		for (const FDocument& One : MemberOf(Form, Website::ToldMember))
		{
			if (One.is_number_integer())
			{
				Out.push_back(One.get<st_id>());
			}
		}
		return Out;
	}

	// What waits to be told.
	FDomain WaitingMessages()
	{
		return FDomain{{.Field = "told_at", .OperatorCode = ST_EQ, .Value = FValue()}, {.Field = "tell_ids", .OperatorCode = ST_NE, .Value = FValue()}};
	}

	// The messages each of these was sent for, by the number of the person; the earliest first.
	std::map<st_id, std::vector<st_id>> MessagesByPerson(const FRecordset& Messages)
	{
		std::map<st_id, std::vector<st_id>> Out;
		for (const FRecordset&& Message : Messages)
		{
			for (const st_id Person : Message.Related("tell_ids").Ids())
			{
				Out[Person].push_back(Message.Id());
			}
		}
		return Out;
	}

	// The clock a person chose; empty where they left that to their browser.
	std::string ClockOf(const FRecordset& Person)
	{
		const FRecordset Chosen = Base::Search(Person.Env()["ir.setting"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "tz"}, {.Field = "level", .OperatorCode = ST_EQ, .Value = "user"}, {.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Person.Id())}}.Limit(1));
		return Chosen.IsEmpty() ? std::string() : std::string(Chosen.Get("value").AsStr());
	}

	// "14:05", or with the day where that was another one, on the clock and in the language of the work.
	std::string WordedStart(const FEnv& Env, FDatetimeValue Start, bool bOwnClock)
	{
		const bool bToday = Base::WordedDay(Env, Start) == Base::WordedDay(Env, Now());
		const std::string When(Base::WordedMoment(Env, Start, {.Day = bToday ? std::string_view() : std::string_view("medium"), .Time = "short"}));
		return bOwnClock ? When : When + " UTC";
	}

	// "Contact form (2), Ask for an offer (1)": the forms these came from, the first to bring one first.
	std::string FormsNamed(const FRecordset& Messages)
	{
		std::vector<std::pair<std::string, size_t>> Forms;
		for (const FRecordset&& Message : Messages)
		{
			const std::string Name(Studio::FirstCharacters(Message.Get("name").AsStr(), LongestFormName));
			const auto Known = std::ranges::find(Forms, Name, &std::pair<std::string, size_t>::first);
			if (Known == Forms.end())
			{
				Forms.emplace_back(Name, size_t{1});
			}
			else
			{
				++Known->second;
			}
		}
		std::string Out;
		for (size_t Nth = 0; Nth < std::min(Forms.size(), MostFormsNamed); ++Nth)
		{
			Out += std::format("{}{} ({})", Nth == 0 ? "" : ", ", Forms.at(Nth).first, Forms.at(Nth).second);
		}
		return Out + (Forms.size() > MostFormsNamed ? ", \xE2\x80\xA6" : ""); // U+2026: the ellipsis
	}

	// Where the messages are listed; empty where the server does not know its own address.
	std::string AddressOfMessages(const FEnv& Env)
	{
		const std::string Own = Website::OwnAddress(Env);
		return Own.empty() ? Own : std::format("{}{}#/a/{}", Own, ClientPage, Env.Sudo().Ref("website.website_message_action").Id());
	}

	// How email stands (mail.mail_state): its class is the mail app's alone, and so is the rule for which address letters may come from.
	constexpr TMethod<std::string_view()> StateOfMail{"mail_state"};

	// The name and the address a company's letters come from, and where answers to them go. No address: none can be sent.
	// access: the server's own work: nothing of it is shown but whether there is one
	Mail::FSender SenderFor(const FRecordset& Company)
	{
		const FEnv Root = Company.Env().Sudo();
		const FContextScope Theirs = Root.WithCompany(Company);
		const FDocument State = Studio::Parsed(StateOfMail(Root["res.config.settings"]));
		const FDocument& Sending = MemberOf(State, "sending");
		if (!TextIn(MemberOf(Sending, "problem")).empty())
		{
			return {};
		}
		return {.Name = std::string(Company.Get("name").AsStr()), .Address = std::string(TextIn(MemberOf(Sending, "from"))), .ReplyTo = Mail::AnswersTo(Company, "")};
	}

	// Has a letter to a colleague sent about a record, some seconds from now, as the mail app's own are.
	void SendToColleague(const FRecordset& Record, const Mail::FSender& Sender, const Mail::FReceiver& To, const Mail::FWords& Words)
	{
		const FEnv Root = Record.Env().Sudo();
		const FDatetimeValue SendAt = Now().AddSeconds(Mail::UndoSeconds);
		const std::string Model(Record.Model());
		const std::string Reference = Mail::Wire::MakeMessageId(Sender.Address);
		FVals Letter = Root.Vals({{"kind", Words.Kind}, {"reason", Words.Reason}, {"res_model", Model}, {"res_id", Record.Id()}, {"message_id", 0}, {"message_ref", Reference}, {"send_at", SendAt}});
		Letter.Set("subject", Words.Subject);
		Letter.Set("body", Words.Body);
		Letter.Set("page", Words.Page);
		Letter.Set("from_name", Sender.Name);
		Letter.Set("email_from", Sender.Address);
		Letter.Set("reply_to", Sender.ReplyTo);
		Letter.Set("user_id", FValue::Ref(To.User));
		Letter.Set("to_name", To.Name);
		Letter.Set("email_to", To.Address);
		Base::Create(Root["mail.mail"], Letter);
		Base::RunAt(Root.Ref("mail.ir_cron_mail_send"), SendAt);
	}

	// One entry in the bell and one letter for all of these, which this person may read.
	// review: the letter leaves the server, and other people may read along: it says how many came, when and by which form, and no
	// word, name or address of a visitor, neither in the text nor in a header (the subject, the sender, whom answers go to)
	void TellPerson(const FRecordset& Person, const FRecordset& Messages)
	{
		const FEnv Env = Person.Env();
		const FRecordset Newest = Messages.Browse({Messages.Ids().back()});
		// Not PutInInboxes, which asks how the person likes to be told: whoever was chosen for a form gets both.
		Mail::AddInboxEntries(Newest, {Person.Id()}, {}, "notice", 0);
		const std::string Address(Mail::Trimmed(FResUsers::EmailInUse(Person)));
		const Mail::FSender Sender = SenderFor(Mail::CompanyOf(Person));
		if (Sender.Address.empty() || !Mail::Wire::IsAddress(Address))
		{
			return;
		}
		const std::string Clock = ClockOf(Person);
		const FContextScope Theirs = Env.WithContext({{"lang", Person.Get("lang")}, {"tz", Clock}});
		const std::string Start = WordedStart(Env, Messages.Browse({Messages.Ids().front()}).Get("create_date").AsDatetime(), !Clock.empty());
		const size_t Many = Messages.Ids().size();
		const std::string Came = Many == 1 ? FLocText::Format(LOCTEXT("OneCame", "1 message came at {0}."), Start) : FLocText::Format(LOCTEXT("ManyCame", "{0} messages came since {1}."), Many, Start);
		const std::string Written = std::format("{} {}.", Came, FormsNamed(Messages));
		const std::string Below = LOCTEXT("WhyToldOfMessages", "You get this because a form on the website names you. Whoever arranges the website can change that.").ToString();
		const std::string Link = AddressOfMessages(Env);
		std::vector<Mail::FButton> Buttons;
		if (!Link.empty())
		{
			Buttons.push_back({.Name = LOCTEXT("OpenMessages", "Open the messages").ToString(), .Address = Link});
		}
		const Mail::FReceiver To{.Name = std::string(Person.Get("name").AsStr()), .Address = Address, .Partner = 0, .User = Person.Id()};
		const std::string Title = FLocText::Format(LOCTEXT("NewMessages", "New messages from the website ({0})"), Many);
		SendToColleague(Newest, Sender, To, {.Kind = "colleague", .Reason = "notice", .Subject = Title, .Body = std::format("{}{}\n\n{}", Written, Mail::LedBy("\n\n", Link), Below), .Page = Mail::PageOf(Written, Below, Buttons)});
	}
} // namespace

FRecordset Website::PeopleToTell(const FEnv& Env, bool bForEverybody)
{
	// The holders are named without the system, and the public user is archived for good (res_users.cpp).
	return Base::HoldersOf(Env, bForEverybody ? "website.group_website_messages" : "website.group_website_editor").Filtered([](const FRecordset& Person)
	{ return Person.Get("active").AsBool(); });
}

void Website::RequirePeopleToTell(const FEnv& Env, const FDocument& Content, const FDocument& Before, bool bForEverybody)
{
	std::set<st_id> New;
	for (const FDocument* const Form : FormsIn(Content))
	{
		const std::vector<st_id> Named = NumbersIn(*Form);
		New.insert(Named.begin(), Named.end());
	}
	for (const FDocument* const Form : FormsIn(Before))
	{
		for (const st_id Standing : NumbersIn(*Form))
		{
			New.erase(Standing);
		}
	}
	if (New.empty())
	{
		return;
	}
	for (const st_id Known : PeopleToTell(Env, bForEverybody).Ids())
	{
		New.erase(Known);
	}
	if (!New.empty())
	{
		// access: the name of a colleague, for an editor, who reads the names of all users
		const FRecordset Person = Env.Sudo()["res.users"].Browse({*New.begin()}).Exists();
		const std::string Name = Person.IsEmpty() ? LOCTEXT("SomebodyGone", "Somebody").ToString() : std::string(Person.Get("name").AsStr());
		throw FValidationError(FLocText::Format(LOCTEXT("MayNotReadMessages", "{0} can no longer read messages. Choose somebody else."), Name));
	}
}

std::vector<st_id> Website::PeopleOfForm(const FEnv& Env, const FDocument& Form)
{
	return Env.Sudo()["res.users"].Browse(NumbersIn(Form)).Exists().Ids(); // access: only which of these numbers are still users
}

void Website::TellSoon(const FEnv& Env)
{
	Tried(Env, "having colleagues told of a message", [&]
	{
		const FEnv Root = Env.Sudo();
		// access: only when somebody was told last
		const FRecordset Last = Base::Search(Root["website.message"], FDomain{{.Field = "told_at", .OperatorCode = ST_NE, .Value = FValue()}}.OrderBy("told_at desc").Limit(1));
		const FDatetimeValue Next = Last.IsEmpty() ? Now() : Last.Get("told_at").AsDatetime().AddSeconds(RoundSeconds);
		Base::RunAt(Root.Ref("website.cron_tell_messages"), std::max(Now(), Next));
	});
}

bool Website::CanSendLetters(const FEnv& Env)
{
	return !SenderFor(Env.Sudo().Company()).Address.empty(); // access: only whether, not from which address or by which server
}

// review: it reads as the system. What each person is told of are those messages alone that they may read at this moment by their
// own roles and rules, and only while they are active: a page can have become private, and a role been taken away, since.
void FWebsiteMessage::TellColleagues_Implementation()
{
	const FEnv Root = Env().Sudo();
	Root.LockKey("website.message told"); // a round that begins meanwhile waits, and finds these told
	const FRecordset Messages = Root["website.message"];
	const FDatetimeValue Earliest = Now().AddSeconds(-LatestSeconds);
	const FVals Told = Root.Vals({{"told_at", Now()}});
	Base::Write(Base::Search(Messages, (WaitingMessages() && FDomain{{.Field = "create_date", .OperatorCode = ST_LT, .Value = Earliest}}).Limit(MostInRound)), Told);
	const FRecordset News = Base::Search(Messages, (WaitingMessages() && FDomain{{.Field = "create_date", .OperatorCode = ST_GE, .Value = Earliest}}).OrderBy("id").Limit(MostInRound));
	for (const auto& [Id, Theirs] : MessagesByPerson(News))
	{
		const FRecordset Colleague = Base::Search(Root["res.users"], FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = Id}, {.Field = "active", .OperatorCode = ST_EQ, .Value = true}});
		std::vector<st_id> Readable = Colleague.IsEmpty() ? std::vector<st_id>() : Messages.Browse(Theirs).AllowedFor(Id).Ids();
		if (!Readable.empty())
		{
			std::ranges::stable_sort(Readable);
			// One whose letter fails takes nothing away from the others, and is not told of the same again: the log has the reason.
			Website::Tried(Root, "telling a colleague of messages", [&]
			{ TellPerson(Colleague, Messages.Browse(Readable)); });
		}
	}
	Base::Write(News, Told);
}

#undef LOCTEXT_NAMESPACE
