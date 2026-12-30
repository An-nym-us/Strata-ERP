// How email stands, at a glance: what the Settings screen shows of it (EmailState.vue), what each mail server's form says of
// its last letters, and the test letter that shows whether one gets out.
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "base/models/res_users.h"
#include "mail/Mail.h"
#include "mail/MailOut.h"
#include "mail/MailServer.h"
#include "mail/MailWords.h"
#include "mail/MailWrite.h"
#include "mail/wire/Mime.h"
#include "mail/wire/Smtp.h"

#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>

#define LOCTEXT_NAMESPACE "Mail"

using namespace Strata;
namespace Wire = Mail::Wire;

namespace
{

	constexpr double CountedSeconds = 30.0 * 86400; // letters that did not go out are counted for so long

	constexpr int64_t LongestWait = 300; // seconds, as Wire::PatienceOf keeps it

	std::string MomentOf(const FRecordset& Record, const char* Field)
	{
		const FValue Value = Record.Get(Field);
		return Value.IsNull() ? std::string() : Value.AsDatetime().ToString();
	}

	// The newest letter of the company's own that went, or was to go, through a server.
	FRecordset NewestThrough(const FRecordset& Server, const FDomain& More)
	{
		return Base::Search(Server.Env().Sudo()["mail.mail"], (FDomain{{.Field = "server_id", .OperatorCode = ST_EQ, .Value = Server.Id()}, {.Field = "own", .OperatorCode = ST_EQ, .Value = false}} && More).OrderBy("id desc").Limit(1));
	}

	int64_t LettersIn(const FEnv& Root, const char* State)
	{
		return Base::SearchCount(Root["mail.mail"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = State}, {.Field = "create_date", .OperatorCode = ST_GE, .Value = Now().AddSeconds(-CountedSeconds)}});
	}

	// What goes out: from which address, through which server, and how that did.
	Mail::FDocument SendingState(const FRecordset& Company)
	{
		const std::string Address = Mail::AddressOf(Company);
		const FRecordset Server = Address.empty() ? FRecordset() : Mail::ServerFor(Company.Env(), Address);
		Mail::FDocument Out{{"from", Address}, {"problem", Mail::WhyNoSender(Company)}, {"server", ""}, {"last_sent", ""}, {"last_error", ""}};
		if (!Server.IsEmpty())
		{
			Out["server"] = std::string(Server.Get("name").AsStr());
			Out["last_sent"] = MomentOf(Server, "last_sent");
			Out["tested_on"] = MomentOf(Server, "tested_on");
			Out["last_error"] = std::string(Server.Get("last_error").AsStr());
		}
		return Out;
	}

	// The mailboxes letters are fetched from, and what came of the last look into each.
	Mail::FDocument FetchingState(const FEnv& Root)
	{
		Mail::FDocument Out = Mail::FDocument::array();
		for (const FRecordset&& Mailbox : Base::Search(Root["fetchmail.server"], FDomain()))
		{
			Out.push_back({{"id", Mailbox.Id()}, {"name", std::string(Mailbox.Get("name").AsStr())}, {"email", std::string(Mailbox.Get("email").AsStr())}, {"looked", MomentOf(Mailbox, "date")}, {"problem", std::string(Mailbox.Get("error_message").AsStr())}});
		}
		return Out;
	}

	Wire::FLetter TestLetter(const std::string& Company, const std::string& From, const FRecordset& Person, const std::string& To)
	{
		Wire::FLetter Out;
		Out.From = {.Name = Company, .Address = From};
		Out.To = {{.Name = std::string(Person.Get("name").AsStr()), .Address = To}};
		Out.Subject = FLocText::Format(LOCTEXT("TestSubject", "A test letter from {0}"), Company);
		Out.MessageId = Wire::MakeMessageId(From);
		Out.Text = LOCTEXT("TestText", "This letter shows that Strata's emails arrive. Nothing has to be done about it.").ToString();
		Out.Html = Mail::PageOf(Out.Text, "");
		Out.bAutomatic = true;
		return Out;
	}

} // namespace

void FIrMailServer::ComputeHowItGoes_Implementation()
{
	for (const FIrMailServer& Server : *this)
	{
		const FDomain Gone{{.Field = "state", .OperatorCode = ST_EQ, .Value = "sent"}};
		const FRecordset Sent = NewestThrough(Server, Gone);
		const FRecordset LastTried = NewestThrough(Server, FDomain{{.Field = "failure_reason", .OperatorCode = ST_NE, .Value = FValue()}} || Gone);
		// One that is being handed over at this moment has not failed; and a test letter that went since shows that it was mended.
		const bool bFailed = !LastTried.IsEmpty() && LastTried.Get("state").AsStr() != "sent" && LastTried.Get("taken_at").IsNull();
		const FValue Tested = Server.Sudo().Get("tested_on");
		const bool bMended = bFailed && !Tested.IsNull() && Tested.AsDatetime().Micros > LastTried.Get("write_date").AsDatetime().Micros;
		Server.Set("last_sent", Sent.IsEmpty() ? FValue() : Sent.Get("send_at"));
		Server.Set("last_error", bFailed && !bMended ? LastTried.Get("failure_reason") : FValue());
	}
}

std::string FIrMailServer::SendTestLetter_Implementation()
{
	EnsureOne();
	CheckAccess(EPerm::Write);
	const FEnv Root = Env().Sudo();
	const FRecordset Person = Root["res.users"].Browse({Env().Uid()});
	const FRecordset Company = Root.Company();
	const std::string To(Mail::Trimmed(FResUsers::EmailInUse(Person)));
	const std::string From = Mail::AddressOf(Company);
	const std::string Sender(Company.Get("name").AsStr());
	if (!Wire::IsAddress(To))
	{
		throw FError(LOCTEXT("NoOwnAddress", "A test letter goes to your own email address, and you have none here. Add it to your user first."));
	}
	if (!Wire::IsAddress(From))
	{
		throw FError(FLocText::Format(LOCTEXT("TestNeedsSender", "A test letter comes from the sender address of {0}, and none is set. Write it under Settings, Email, and save."), Sender));
	}
	if (!SendsFor(From))
	{
		throw FError(FLocText::Format(LOCTEXT("TestNotSentFor", "This server does not send for {0}, the sender address of {1}. Add the address or its domain under Sends for."), From, Sender));
	}
	Mail::TryWith(Sudo(), Mail::OutgoingFields, [&](const Mail::FRoute& Route)
	{
		Wire::FSmtp Connection(Route.Address, Route.Enter());
		Connection.Send(From, To, Wire::Compose(TestLetter(Sender, From, Person, To)));
	});
	Base::Write(Sudo(), Root.Vals({{"tested_on", Now()}}));
	return FLocText::Format(LOCTEXT("TestSent", "{0} took the test letter to {1}. Look whether it arrives, among the spam as well."), Get("name").AsStr(), To);
}

bool FMailSettings::KeepValues_Implementation(FSuper Super, FVals Vals)
{
	for (const char* Field : {"mail_from", "notice_address"})
	{
		const std::string_view Typed = Vals.Has(Field) ? Mail::Trimmed(Vals.Get(Field).AsStr()) : std::string_view();
		if (!Typed.empty())
		{
			Mail::RequireAddress(Typed);
		}
	}
	if (Vals.Has("mail_patience") && (Vals.Get("mail_patience").AsInt() < 1 || Vals.Get("mail_patience").AsInt() > LongestWait))
	{
		throw FError(FLocText::Format(LOCTEXT("PatienceBounds", "The wait for mail servers is from 1 to {0} seconds."), LongestWait));
	}
	return Super(Vals);
}

// {"sending": {"from", "problem": why nothing goes out, "server", "last_sent", "tested_on", "last_error"}, "fetching": [{"id",
// "name", "email", "looked", "problem"}], "waiting", "failed", "to_sort": how many letters, "people", "people_stuck": how many
// connected their own mailbox and how many of these do not work, "silent", "actions": where each is looked after}.
std::string FMailSettings::MailState_Implementation()
{
	CheckAccess(EPerm::Read);
	const FEnv Root = Env().Sudo();
	const FRecordset Received = Env()["mail.received"];
	const FRecordset Own = Root["mail.mailbox"];
	Mail::FDocument Actions = Mail::FDocument::object();
	for (const char* Name : {"mail_server", "mail_mail", "fetchmail_server", "mail_received"})
	{
		Actions[Name] = Root.Ref(std::string("mail.action_") + Name).Id();
	}
	return Mail::FDocument{{"sending", SendingState(Root.Company())},
	                       {"fetching", FetchingState(Root)},
	                       {"waiting", LettersIn(Root, "outgoing")},
	                       {"failed", LettersIn(Root, "exception")},
	                       {"to_sort", Base::SearchCount(Received, FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "unsorted"}})}, // those this person may sort
	                       {"people", Base::SearchCount(Own, FDomain())},
	                       {"people_stuck", Base::SearchCount(Own, FDomain{{.Field = "problem", .OperatorCode = ST_NE, .Value = FValue()}})},
	                       {"silent", Root.Setting("database_silent").AsBool()},
	                       {"actions", Actions}}
	    .dump();
}

std::string FMailSettings::MailTest_Implementation()
{
	CheckAccess(EPerm::Write);
	const FRecordset Company = Env().Sudo().Company();
	if (const std::string Why = Mail::WhyNoSender(Company); !Why.empty())
	{
		throw FError(Why);
	}
	const FRecordset Server = Mail::ServerFor(Env(), Mail::AddressOf(Company));
	return Cast<FIrMailServer>(Env()["ir.mail_server"].Browse({Server.Id()})).SendTestLetter_Implementation();
}

#undef LOCTEXT_NAMESPACE
