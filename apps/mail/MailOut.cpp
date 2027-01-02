// Sending the letters that wait, and writing those that tell colleagues something. See MailOut.h.
#include "MailJobs.h"
#include "MailOut.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "base/models/ir_attachment.h"
#include "base/models/ir_job.h"
#include "base/models/res_users.h"
#include "mail/Mail.h"
#include "mail/MailPermission.h"
#include "mail/MailServer.h"
#include "mail/MailWords.h"
#include "mail/wire/Connection.h"
#include "mail/wire/Mime.h"
#include "mail/wire/Smtp.h"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#define LOCTEXT_NAMESPACE "Mail"

using namespace Strata;
namespace Wire = Mail::Wire;

namespace
{

	// How long a letter waits for its next try, in seconds. After the last one it has failed.
	constexpr std::array<int64_t, 5> Waits = {{60, 300, 1800, 7200, 28800}};

	constexpr double AnswerSeconds = 180.0 * 86400;

	constexpr int64_t MostFileBytes = int64_t{1024} * 1024 * 1024; // a letter's files were weighed when it was written

	constexpr size_t MostToldBytes = 20000; // of a message's text in the letter that tells a colleague of it: the rest is read on the record (523)

	// What a letter says, as it was read before it was noted as gone: one with a link to choose a password is not kept
	// from then on (723).
	struct FSaid
	{
		std::string Body, Page;
		explicit FSaid(const FRecordset& Mail)
			: Body(Mail.Get("body").AsStr()), Page(Mail.Get("page").AsStr())
		{
		}
	};

	bool HoldsPasswordLink(const FRecordset& Mail)
	{
		return Mail.Get("kind").AsStr() == "password";
	}

	// The letter as it is sent. A customer gets the files of the message, a colleague finds them on the record.
	Wire::FLetter LetterOf(const FRecordset& Mail, const FSaid& Said)
	{
		const auto Text = [&Mail](const char* Field)
		{
			return std::string(Mail.Get(Field).AsStr());
		};
		Wire::FLetter Out;
		Out.From = {.Name = Text("from_name"), .Address = Text("email_from")};
		Out.To = {{.Name = Text("to_name"), .Address = Text("email_to")}};
		Out.ReplyTo = Wire::ParseAddresses(Text("reply_to"));
		Out.Subject = Text("subject");
		Out.MessageId = Text("message_ref");
		const std::string References = Text("references");
		for (size_t At = 0, End = 0; (End = References.find(' ', At)) != std::string::npos; At = End + 1)
		{
			Out.References.push_back(References.substr(At, End - At));
		}
		Out.Date = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
		Out.Text = Said.Body;
		Out.Html = Said.Page;
		Out.bAutomatic = Mail.Get("kind").AsStr() != "customer";
		// The files of its message; of one that is gone, none: Related asks for a record (the MailSendAnswers fuzz target).
		const FRecordset Message = Out.bAutomatic ? FRecordset() : Mail.Env()[Text("res_model") + ".message"].Browse({Mail.Get("message_id").AsInt()}).Exists();
		if (!Message.IsEmpty())
		{
			for (const FRecordset&& File : Message.Related("attachment_ids"))
			{
				Out.Files.push_back({.Name = std::string(File.Get("name").AsStr()), .Kind = std::string(File.Get("mimetype").AsStr()), .Bytes = std::string(Base::BytesOf(File, 0, MostFileBytes))});
			}
		}
		return Out;
	}

	// Sends one letter after the other, and keeps the connections between them. A server that was away once is not asked
	// again in the same round: each time would take half a minute.
	class FCarrier
	{
		std::map<std::string, std::unique_ptr<Wire::FSmtp>> Open{};
		std::map<std::string, Wire::FWireError> Away{};

		Wire::FSmtp& Through(const std::string& Key, const std::function<Mail::FRoute()>& Route)
		{
			if (const auto Found = Away.find(Key); Found != Away.end())
			{
				throw Wire::FWireError(Found->second);
			}
			std::unique_ptr<Wire::FSmtp>& Connection = Open[Key];
			if (!Connection)
			{
				const Mail::FRoute Found = Route();
				try
				{
					Connection = std::make_unique<Wire::FSmtp>(Found.Address, Found.Enter());
				}
				catch (const Wire::FWireError& Problem)
				{
					Away.emplace(Key, Problem);
					throw;
				}
			}
			return *Connection;
		}

		Wire::FSmtp& For(const FRecordset& Mail)
		{
			const FRecordset Mailbox = Mail.Related("mailbox_id");
			if (Mail.Get("own").AsBool() && Mailbox.IsEmpty())
			{
				throw Wire::FWireError(Wire::ETrouble::ForGood, LOCTEXT("MailboxGone", "The mailbox it was to go out through is not connected any more.").ToString());
			}
			if (!Mailbox.IsEmpty())
			{ // what the server's list says now, and the mailbox's own address only, if its login may still write from it
				const std::string_view From = Mail.Get("email_from").AsStr();
				if (Ascii::Lower(From) != Ascii::Lower(Mailbox.Get("email").AsStr()) || !Strata::Cast<FIrMailServer>(Mailbox.Related("server_id")).MayWriteAs(From, Mailbox.Get("login").AsStr()))
				{
					throw Wire::FWireError(Wire::ETrouble::ForGood, FLocText::Format(LOCTEXT("MailboxNotFor", "The mailbox's server does not send for {0} any more."), From));
				}
				return Through("mailbox " + std::to_string(Mailbox.Id()), [&]
				{ return Mail::FRoute(Mailbox.Related("server_id"), {.User = Mailbox.Get("login").AsStr(), .Sealed = Mailbox.Get("sealed").AsStr(), .Permission = Mailbox.Related("permission_id")}); });
			}
			const FRecordset Server = Mail.Related("server_id"); // NoteWay
			if (Server.IsEmpty())
			{
				throw Wire::FWireError(Wire::ETrouble::ForGood, FLocText::Format(LOCTEXT("NoServer", "No mail server is set up that sends for {0}."), Mail.Get("email_from").AsStr()));
			}
			return Through("server " + std::to_string(Server.Id()), [&]
			{ return Mail::FRoute(Server); });
		}

	public:
		// What went wrong, if anything did.
		std::optional<Wire::FWireError> Send(const FRecordset& Mail, const FSaid& Said)
		{
			const Wire::FSmtp* Used = nullptr;
			try
			{
				const std::string Letter = Wire::Compose(LetterOf(Mail, Said));
				Wire::FSmtp& Connection = For(Mail);
				Used = &Connection;
				Connection.Send(std::string(Mail.Get("email_from").AsStr()), std::string(Mail.Get("email_to").AsStr()), Letter);
				return std::nullopt;
			}
			catch (const Wire::FWireError& Problem)
			{
				if (Problem.Trouble() != Wire::ETrouble::ForGood || ((Used != nullptr) && Used->LostStep()))
				{
					Open.clear(); // the connection may be what is broken
				}
				if ((Used != nullptr) && HoldsPasswordLink(Mail))
				{ // the server has read the letter, or some of it: its words may repeat the link, in whatever writing (719)
					return Wire::FWireError(Problem.Trouble(), LOCTEXT("WordsNotKept", "What the mail server said is not kept, for the letter held a link to choose a password.").ToString());
				}
				return Problem;
			}
			catch (const FError& Problem)
			{
				return Wire::FWireError(Wire::ETrouble::ForGood, Problem.what());
			}
		}
	};

	// Whether this server is the one that sends a letter that waits: whoever counts first has it. Another server may have
	// counted before, or the writer who takes it back, after which it is gone. It is asked again once nobody else has the
	// letter: another server may have tried it meanwhile, and given it up or put it off.
	bool TakeToSend(const FRecordset& Mail)
	{
		try
		{
			Mail.LockForChange();
			return Mail.Get("state").AsStr() == "outgoing" && Mail.Get("send_at").AsDatetime().Micros <= Now().Micros && Mail.Increment("takes") == 0;
		}
		catch (const FError&)
		{
			// untested: it was deleted in the instant between finding it and counting. Anything else that is wrong ends the run.
			return Mail.Exists().IsEmpty() ? false : throw;
		}
	}

	// The links to choose a password once their letter is settled (721): the mail server took it, and it is the only one its
	// user has, or it surely did not go out, and the ones before it still work. Where nobody knows, all of them do.
	// review: which links stay good and which end when a letter was sent, failed, or ended without a sure answer
	void SettlePasswordLinks(const FRecordset& Mail, bool bSent)
	{
		const FRecordset Links = Mail.Env().Sudo()["res.users.password_link"];
		const FRecordset Own = Base::Search(Links, FDomain{{.Field = "key_hash", .OperatorCode = ST_EQ, .Value = Mail.Get("reason")}});
		if (Own.IsEmpty())
		{
			return; // used, taken back or ended by a newer one meanwhile
		}
		Base::Unlink(bSent ? Base::Search(Links, FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = Own.Get("user_id")}, {.Field = "id", .OperatorCode = ST_LT, .Value = Own.Id()}}) : Own);
	}

	// A letter that is not tried again: who has to know it is told in their inbox. Nobody has told the colleague, their inbox
	// does; and whoever wrote to a customer, or sent a link to choose a password, hears that it did not go out.
	void TellItFailed(const FRecordset& Mail)
	{
		const std::string Kind(Mail.Get("kind").AsStr());
		if (Kind != "returned")
		{
			Cast<FMailMail>(Mail).PutInInboxOf(Mail.Related(Kind == "colleague" ? "user_id" : "author_id").Id(), Kind == "colleague" ? Mail.Get("reason").AsStr() : "undelivered");
		}
	}

	void WriteOutcome(const FRecordset& Mail, const std::optional<Wire::FWireError>& Problem, const FSaid& Said)
	{
		const FEnv Env = Mail.Env();
		const FRecordset Mailbox = Mail.Related("mailbox_id");
		const bool bLink = HoldsPasswordLink(Mail);
		const int64_t Before = Mail.Get("tries").AsInt();
		const int64_t Tries = Before + 1;
		Base::Write(Mailbox, Env.Vals({{"problem", Problem && Problem->Trouble() == Wire::ETrouble::Login ? FValue(Env.Hold(Mail::ToldOf(*Problem))) : FValue()}}));
		if (!Problem)
		{ // what it said is in the message: it is not kept twice
			Base::Write(Mail, Env.Vals({{"state", "sent"}, {"failure_reason", FValue()}, {"tries", Tries}, {"taken_at", FValue()}, {"body", FValue()}, {"page", FValue()}}));
			if (bLink)
			{
				SettlePasswordLinks(Mail, true);
			}
		}
		else if (Problem->Trouble() == Wire::ETrouble::Later && std::cmp_less(Before, Waits.size()))
		{
			const FDatetimeValue Next = Now().AddSeconds(static_cast<double>(Waits.at(NumberAs<size_t>(Before))));
			Base::Write(Mail, Env.Vals({{"state", "outgoing"}, {"takes", 0}, {"taken_at", FValue()}, {"tries", Tries}, {"send_at", Next}, {"failure_reason", Env.Hold(Mail::ToldOf(*Problem))}, {"body", std::string_view(Said.Body)}, {"page", std::string_view(Said.Page)}}));
			Cast<FMailMail>(Mail).WakeAt(Next);
		}
		else
		{
			const bool bUnsure = Problem->Trouble() == Wire::ETrouble::Unsure;
			const std::string Why = bUnsure ? FLocText::Format(LOCTEXT("Unsure", "It may have arrived, nobody knows: {0}"), std::string_view(Mail::ToldOf(*Problem))) : Mail::ToldOf(*Problem);
			// One that surely did not go out is free to be tried again (takes 0); one that may have arrived stays taken, as
			// one a server stopped sending does, and "Try again" leaves it (F64).
			FVals Outcome = Env.Vals({{"state", "exception"}, {"taken_at", FValue()}, {"tries", Tries}, {"failure_reason", Env.Hold(Why)}});
			if (!bUnsure)
			{
				Outcome.Set("takes", FValue(int64_t{0}));
			}
			Base::Write(Mail, Outcome);
			if (bLink && !bUnsure)
			{
				SettlePasswordLinks(Mail, false);
			}
			TellItFailed(Mail);
		}
	}

	// Saves what came of a letter that was handed over. Only this run knows it, so when somebody changed the letter or its mailbox
	// meanwhile it is written again, onto what they made of it: given up, a letter that arrived would be said to be uncertain
	// for good, and one that did not go out would never be tried again. The connection to the database gone, it stays as it was
	// noted before the letter went.
	void SaveOutcome(const FRecordset& Mail, const std::optional<Wire::FWireError>& Problem, const FSaid& Said)
	{
		Mail::SaveInTries(Mail.Env(), {0, 0}, [&]
		{
			if (!Mail.Exists().IsEmpty()) // its record may be gone by now
			{
				WriteOutcome(Mail, Problem, Said);
			}
		});
	}

	// Longer than handing over one letter can last: each of its steps has ten minutes (FSmtp), and it has some.
	constexpr double LongestSending = 2.0 * 3600;

	// Those a server took and never said what came of them, as it stopped meanwhile: whoever has to know is told, once (723).
	// They stay noted as gone, and are not sent again.
	void SettleStopped(const FRecordset& Letters)
	{
		const FRecordset Stopped = Base::Search(Letters, FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "exception"}, {.Field = "taken_at", .OperatorCode = ST_LT, .Value = Now().AddSeconds(-LongestSending)}});
		for (const FRecordset&& Mail : Stopped)
		{
			TellItFailed(Mail);
		}
		Base::Write(Stopped, Letters.Env().Vals({{"taken_at", FValue()}, {"failure_reason", Letters.Env().Hold(LOCTEXT("Stopped", "It may have arrived, nobody knows: the server stopped while it was being sent.").ToString())}}));
		Letters.Env().Commit();
	}

	// Notes a letter as gone, before it goes: whatever happens now, it is not sent a second time. A link to choose a password
	// is not kept from here on. One from its writer's own mailbox goes through the one they have now, if they connected the
	// same address again since (718).
	void NoteAsGone(const FRecordset& Mail)
	{
		const FEnv Env = Mail.Env();
		FVals Noted = Env.Vals({{"state", "exception"}, {"taken_at", Now()}, {"failure_reason", Env.Hold(LOCTEXT("BeingSent", "It is being sent. If this still stands here two hours later, the server stopped meanwhile and nobody knows whether it arrived.").ToString())}});
		if (HoldsPasswordLink(Mail))
		{
			Noted.Set("body", FValue());
			Noted.Set("page", FValue());
		}
		if (Mail.Get("own").AsBool() && Mail.Related("mailbox_id").IsEmpty())
		{
			const FRecordset Connected = Base::Search(Env.Sudo()["mail.mailbox"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = Mail.Get("author_id")}});
			if (!Connected.IsEmpty() && Ascii::Lower(Connected.Get("email").AsStr()) == Ascii::Lower(Mail.Get("email_from").AsStr()))
			{
				Noted.Set("mailbox_id", FValue::Ref(Connected.Id()));
			}
		}
		Base::Write(Mail, Noted);
	}

	// Notes which server a letter goes through: its mailbox's, else the first that sends for its address. Whoever looks after
	// the servers sees by it how each of them does.
	void NoteWay(const FRecordset& Mail)
	{
		const FRecordset Mailbox = Mail.Related("mailbox_id");
		FRecordset Server = Mailbox.Related("server_id");
		if (Mailbox.IsEmpty() && !Mail.Get("own").AsBool())
		{ // one whose own mailbox is gone goes through none
			Server = Mail::ServerFor(Mail.Env(), Mail.Get("email_from").AsStr());
		}
		Base::Write(Mail, Mail.Env().Vals({{"server_id", Server.IsEmpty() ? FValue() : FValue::Ref(Server.Id())}}));
	}

} // namespace

void FMailJob::SettleCopy_Implementation(FSuper Super)
{
	Super();
	const Wire::FWireError Why(Wire::ETrouble::ForGood, LOCTEXT("OfTheOriginal", "It waited when this database was copied or backed up, and the database it comes from may have sent it since. Try it again only if it has to go out from here.").ToString());
	for (const FRecordset&& Mail : Base::Search(Env().Sudo()["mail.mail"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "outgoing"}}))
	{ // as one that was tried and surely did not go out: its writer hears, and a link to choose a password in it is no key here
		const FSaid Said(Mail);
		NoteAsGone(Mail);
		WriteOutcome(Mail, Why, Said);
	}
}

// Note: a letter is never sent twice, whenever a server stops, and never after it was taken back.
void FMailMail::SendDue_Implementation()
{
	SettleStopped(*this);
	// What colleagues were told is kept as long as somebody may still answer it.
	Base::Unlink(Base::Search(*this, FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = "colleague"}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "sent"}, {.Field = "send_at", .OperatorCode = ST_LT, .Value = Now().AddSeconds(-AnswerSeconds)}}.Limit(1000)));
	Cast<FMailMailboxAttempt>(Env().Sudo()["mail.mailbox.attempt"]).Forget();
	FCarrier Carrier;
	for (int64_t Done = 0;; ++Done)
	{
		const FRecordset Next = Base::Search(*this, FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "outgoing"}, {.Field = "takes", .OperatorCode = ST_EQ, .Value = 0}, {.Field = "send_at", .OperatorCode = ST_LE, .Value = Now()}}.OrderBy("send_at, id").Limit(1));
		Base::NoteProgress(Env(), Done, Done + static_cast<int64_t>(Next.Num()));
		if (Next.IsEmpty())
		{
			return;
		}
		if (!TakeToSend(Next))
		{
			Env().Commit(); // untested: only sooner, for whoever waits for the letter
			continue;
		}
		const FSaid Said(Next);
		NoteAsGone(Next);
		NoteWay(Next);
		// untested: in memory every connection sees what is not saved yet; on PostgreSQL "email out: while a letter goes out it is noted as gone" fails without it
		Env().Commit();
		SaveOutcome(Next, Carrier.Send(Next, Said), Said);
	}
}

namespace
{

	FLocText PatternOf(std::string_view Why)
	{
		if (Why == "mention")
		{
			return LOCTEXT("TellMention", "{0} named you on {1}");
		}
		if (Why == "assigned")
		{
			return LOCTEXT("TellAssigned", "{0} gave you {1}");
		}
		if (Why == "notice")
		{
			return LOCTEXT("TellNotice", "A notice about the server, from {0}: {1}");
		}
		return LOCTEXT("TellComment", "{0} wrote on {1}");
	}

	// What a colleague is told: the first line of the letter, in their own language.
	std::string ToldOf(std::string_view Why, std::string_view Author, std::string_view Record)
	{
		return FLocText::Format(PatternOf(Why), Author, Record);
	}

} // namespace

std::string FMailMail::TellColleagues_Implementation(std::string_view Of, int64_t RecordId, int64_t Message, std::string_view Why, FValue People)
{
	const FEnv Root = Env().Sudo();
	const FRecordset Record = Root[std::string(Of)].Browse({RecordId});
	Mail::FDocument Told = Mail::FDocument::array();
	const FRecordset Wishes = Base::Search(Root["ir.setting"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "notification_type"}, {.Field = "level", .OperatorCode = ST_EQ, .Value = "user"}, {.Field = "value", .OperatorCode = ST_EQ, .Value = "email"}, {.Field = "user_id", .OperatorCode = ST_IN, .Value = People}});
	Mail::FSender Sender = Wishes.IsEmpty() ? Mail::FSender() : Mail::SenderOf(Record, false);
	if (Sender.Address.empty())
	{
		return Told.dump(); // nobody asked for it, or there is no server to send it through
	}
	const std::string Address = Cast<FIrConfigParameter>(Root["ir.config_parameter"]).GetParam("web.base.url", "");
	const std::string Link = Address.empty() ? "" : Address + Strata::ClientPage + "#/a/" + std::string(Of) + "/" + std::to_string(RecordId);
	const FRecordset Entry = (Message != 0) ? Root[std::string(Of) + ".message"].Browse({Message}) : FRecordset();
	const std::string Whole((Message != 0) ? Entry.Get("body").AsStr() : "");
	const std::string Outside = (Message != 0) ? Mail::SenderNamed(Entry) : "";
	const std::string CameFrom = Mail::WithoutTag(Ascii::Lower((Message != 0) ? Entry.Get("email_from").AsStr() : ""));
	const std::string Said = Whole.substr(0, Wire::WholeCharacters(Whole, MostToldBytes)) + (Whole.size() > MostToldBytes ? "\n[\xE2\x80\xA6]" : "");
	const std::string Author = Outside.empty() ? std::string(Root["res.users"].Browse({Env().Uid()}).Get("name").AsStr()) : Outside;
	if (!Outside.empty())
	{ // what came by email is told as that: never under a name the letter gave itself, which could be a colleague's (497)
		Sender.Name = FLocText::Format(LOCTEXT("FromOutside", "Email from outside ({0})"), Mail::CompanyOf(Record).Get("name").AsStr());
		Sender.ReplyTo = Mail::AnswersTo(Mail::CompanyOf(Record), "");
	}
	for (const FRecordset&& Person : Wishes.Mapped("user_id"))
	{
		// The message goes along: not to an address nobody confirmed yet (problem 482).
		const std::string Email(Mail::Trimmed(FResUsers::EmailInUse(Person)));
		// Nobody gets a letter about the letter their own mailbox sent: one that answers by itself would answer again (498).
		if (!Wire::IsAddress(Email) || Mail::WithoutTag(Ascii::Lower(Email)) == CameFrom || Record.AllowedFor(Person.Id()).IsEmpty())
		{
			continue;
		}
		const FContextScope Lang = Root.WithContext({{"lang", Person.Get("lang")}});
		const std::string First = ToldOf(Why, Author, Base::DisplayName(Record));
		const std::string Written = First + Mail::LedBy("\n\n", Said);
		const std::string Open = LOCTEXT("OpenRecord", "Open").ToString();
		const std::string Below = LOCTEXT("WhyTold", "You asked to be told by email. You can change that in your preferences.").ToString();
		std::vector<Mail::FButton> Buttons;
		if (!Link.empty())
		{
			Buttons.push_back({.Name = Open, .Address = Link});
		}
		Queue(Record, Message, Sender, {{.Name = std::string(Person.Get("name").AsStr()), .Address = Email, .Partner = 0, .User = Person.Id()}},
		      {.Kind = "colleague", .Reason = Why, .Subject = First, .Body = std::format("{}{}\n\n{}", Written, Mail::LedBy("\n\n", Link), Below), .Page = Mail::PageOf(Written, Below, Buttons)});
		Told.push_back(Person.Id());
	}
	return Told.dump();
}

bool FMailUsers::SendPasswordLink_Implementation(FSuper Super, std::string_view Address, std::string_view Kind)
{
	// untested (left out): the base sends nothing, so evaluating its name or not changes nothing
	(void)Super; // base sends nothing
	EnsureOne();
	const FRecordset User = Sudo();
	const FRecordset Company = Mail::CompanyOf(User);
	const Mail::FSender Sender = Mail::CompanySender(Company);
	// Not the contact's address as whoever may write contacts left it: the one the user's links go to (problem 482).
	const std::string To(Mail::Trimmed(FResUsers::EmailInUse(User)));
	// The user is called by their login: their name is their contact's, which everybody who may write contacts can fill with
	// words of their own, and the letter would carry them beside its button as the company's.
	const std::string LoginName(User.Get("login").AsStr());
	if (Sender.Address.empty() || !Wire::IsAddress(To))
	{
		return false;
	}
	const bool bInvite = Kind == "invite";
	const std::string Title = bInvite ? FLocText::Format(LOCTEXT("InviteTitle", "{0} invites you to work with them"), Sender.Name) : LOCTEXT("ResetTitle", "Choose a new password").ToString();
	const std::string Said = bInvite ? FLocText::Format(LOCTEXT("InviteText", "Hello {0},\n\nyou can work with {1} in Strata now. Choose a password with the button below, then log in as {2}."), LoginName, Sender.Name, LoginName)
	                                 : FLocText::Format(LOCTEXT("ResetText", "Hello {0},\n\nsomebody asked for a new password for the login {1}. If it was you, choose one with the button below. If it was not, do nothing: your password stays as it is."), LoginName, LoginName);
	const std::string Below = LOCTEXT("LinkLasts", "The button works once, for a day.").ToString();
	const std::string Press = LOCTEXT("ChoosePassword", "Choose a password").ToString();
	// The letter holds the link until it goes out, in a field nobody reads (Secret); then it is cleared (NoteAsGone). By the
	// key's sum, which the link is kept by as well, the letter finds its link again when it is settled. Who asked for it hears
	// of it when it does not go out (721): the login code says who, as it works as the system.
	const std::string Sum = Sha256Hex(Address.substr(Address.rfind('/') + 1));
	Mail::FWords Words{.Kind = "password", .Reason = Sum, .Subject = Title, .Body = Said + "\n\n" + std::string(Address) + "\n\n" + Below, .Page = Mail::PageOf(Said, Below, {{.Name = Press, .Address = std::string(Address)}})};
	Words.Author = Env().Context("password_link_by").AsInt();
	Cast<FMailMail>(Env().Sudo()["mail.mail"]).Queue(User, 0, Sender, {{.Name = LoginName, .Address = To, .Partner = User.Related("partner_id").Id(), .User = User.Id()}}, Words);
	return true;
}

void FMailUsers::SendAddressChanged_Implementation(FSuper Super, std::string_view Former)
{
	// untested (left out): the base sends nothing, so evaluating its name or not changes nothing
	(void)Super;
	EnsureOne();
	const FRecordset User = Sudo();
	const Mail::FSender Sender = Mail::CompanySender(Mail::CompanyOf(User));
	const std::string To(Mail::Trimmed(Former));
	const std::string LoginName(User.Get("login").AsStr());
	if (Sender.Address.empty() || !Wire::IsAddress(To))
	{
		return;
	}
	// The new address is not named: this mailbox may be somebody else's by now.
	const bool bNone = Mail::Trimmed(User.Get("email").AsStr()).empty();
	const std::string Title = (bNone ? LOCTEXT("NoAddressTitle", "This e-mail address does not count any more") : LOCTEXT("AddressTitle", "Another e-mail address counts now")).ToString();
	const FLocText Text = bNone ? LOCTEXT("NoAddressText", "Hello {0},\n\nlinks to choose a password for the login {1} do not come to this address any more; no other one is known. If you did not ask for that, tell whoever manages the users of {2} at once.")
	                            : LOCTEXT("AddressText", "Hello {0},\n\nlinks to choose a password for the login {1} go to another e-mail address from now on, not to this one. If you did not ask for that, tell whoever manages the users of {2} at once.");
	const std::string Said = FLocText::Format(Text, LoginName, LoginName, Sender.Name);
	Cast<FMailMail>(Env().Sudo()["mail.mail"]).Queue(User, 0, Sender, {{.Name = LoginName, .Address = To, .Partner = 0, .User = User.Id()}}, {.Kind = "address", .Reason = "", .Subject = Title, .Body = Said, .Page = Mail::PageOf(Said, "")});
}

bool FMailUsers::SendsPasswordLinks_Implementation(FSuper Super)
{
	// untested (left out): the base sends nothing, so evaluating its name or not changes nothing
	(void)Super;
	return !Mail::CompanySender(Env().Sudo().Company()).Address.empty();
}

#undef LOCTEXT_NAMESPACE
