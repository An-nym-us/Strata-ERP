// Sending the letters that wait, and writing those that tell colleagues something. See MailOut.h.
#include "MailOut.h"

#include <array>
#include <chrono>
#include <functional>
#include <optional>

#define LOCTEXT_NAMESPACE "Mail"

using namespace Strata;
namespace Wire = Mail::Wire;

namespace
{

	// How long a letter waits for its next try, in seconds. After the last one it has failed.
	constexpr std::array<int64_t, 5> Waits = {{60, 300, 1800, 7200, 28800}};

	constexpr double AnswerSeconds = 180.0 * 86400;

	constexpr int64_t MostFileBytes = int64_t{1} << 30; // a letter's files were weighed when it was written

	// The letter as it is sent. A customer gets the files of the message, a colleague finds them on the record.
	Wire::FLetter LetterOf(const FRecordset& Mail)
	{
		const auto Text = [&Mail](const char* Field)
		{
			return std::string(Mail.Get(Field).AsStr());
		};
		Wire::FLetter Out;
		Out.From = {Text("from_name"), Text("email_from")};
		Out.To = {{Text("to_name"), Text("email_to")}};
		Out.ReplyTo = Wire::ParseAddresses(Text("reply_to"));
		Out.Subject = Text("subject");
		Out.MessageId = Text("message_ref");
		const std::string References = Text("references");
		for (size_t At = 0, End = 0; (End = References.find(' ', At)) != std::string::npos; At = End + 1)
		{
			Out.References.push_back(References.substr(At, End - At));
		}
		Out.Date = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
		Out.Text = Text("body");
		Out.Html = Text("page");
		Out.bAutomatic = Mail.Get("kind").AsStr() != "customer";
		// The files of its message; of one that is gone, none: Related asks for a record (the MailSendAnswers fuzz target).
		const FRecordset Message = Out.bAutomatic ? FRecordset() : Mail.Env()[Text("res_model") + ".message"].Browse({Mail.Get("message_id").AsInt()}).Exists();
		if (!Message.IsEmpty())
		{
			for (const FRecordset File : Message.Related("attachment_ids"))
			{
				Out.Files.push_back({std::string(File.Get("name").AsStr()), std::string(File.Get("mimetype").AsStr()), std::string(Base::BytesOf(File, 0, MostFileBytes))});
			}
		}
		return Out;
	}

	// Sends one letter after the other, and keeps the connections between them. A server that was away once is not asked
	// again in the same round: each time would take half a minute.
	class FCarrier
	{
		std::map<std::string, std::unique_ptr<Wire::FSmtp>> Open;
		std::map<std::string, Wire::FWireError> Away;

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
				if (From != Mailbox.Get("email").AsStr() || !Strata::Cast<FIrMailServer>(Mailbox.Related("server_id")).MayWriteAs(From, Mailbox.Get("login").AsStr()))
				{
					throw Wire::FWireError(Wire::ETrouble::ForGood, FLocText::Format(LOCTEXT("MailboxNotFor", "The mailbox's server does not send for {0} any more."), From));
				}
				return Through("mailbox " + std::to_string(Mailbox.Id()), [&]
				{ return Mail::FRoute(Mailbox.Related("server_id"), {Mailbox.Get("login").AsStr(), Mailbox.Get("sealed").AsStr(), Mailbox.Related("permission_id")}); });
			}
			const FRecordset Server = Mail::ServerFor(Mail.Env(), Mail.Get("email_from").AsStr());
			if (Server.IsEmpty())
			{
				throw Wire::FWireError(Wire::ETrouble::ForGood, FLocText::Format(LOCTEXT("NoServer", "No mail server is set up that sends for {0}."), Mail.Get("email_from").AsStr()));
			}
			return Through("server " + std::to_string(Server.Id()), [&]
			{ return Mail::FRoute(Server); });
		}

	public:
		// What went wrong, if anything did.
		std::optional<Wire::FWireError> Send(const FRecordset& Mail)
		{
			const Wire::FSmtp* Used = nullptr;
			try
			{
				const std::string Letter = Wire::Compose(LetterOf(Mail));
				Wire::FSmtp& Connection = For(Mail);
				Used = &Connection;
				Connection.Send(std::string(Mail.Get("email_from").AsStr()), std::string(Mail.Get("email_to").AsStr()), Letter);
				return std::nullopt;
			}
			catch (const Wire::FWireError& Problem)
			{
				if (Problem.Trouble != Wire::ETrouble::ForGood || (Used && Used->LostStep()))
				{
					Open.clear(); // the connection may be what is broken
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
	// counted before, or the writer who takes it back, after which it is gone.
	bool TakeToSend(const FRecordset& Mail)
	{
		try
		{
			return Mail.Increment("takes") == 0;
		}
		catch (const FError&)
		{
			// untested: it was deleted in the instant between finding it and counting. Anything else that is wrong ends the run.
			return Mail.Exists().IsEmpty() ? false : throw;
		}
	}

	void WriteOutcome(const FRecordset& Mail, const std::optional<Wire::FWireError>& Problem)
	{
		const FEnv Env = Mail.Env();
		const FRecordset Mailbox = Mail.Related("mailbox_id");
		const std::string Kind(Mail.Get("kind").AsStr());
		const int64_t Tries = Mail.Get("tries").AsInt() + 1;
		Base::Write(Mailbox, Env.Vals({{"problem", Problem && Problem->Trouble == Wire::ETrouble::Login ? FValue(Env.Hold(Problem->what())) : FValue()}}));
		if (!Problem)
		{ // what it said is in the message: it is not kept twice
			Base::Write(Mail, Env.Vals({{"state", "sent"}, {"failure_reason", FValue()}, {"tries", Tries}, {"body", FValue()}, {"page", FValue()}}));
		}
		else if (Problem->Trouble == Wire::ETrouble::Later && Tries <= static_cast<int64_t>(Waits.size()))
		{
			const FDatetimeValue Next = Now().AddSeconds(static_cast<double>(Waits[static_cast<size_t>(Tries - 1)]));
			Base::Write(Mail, Env.Vals({{"state", "outgoing"}, {"takes", 0}, {"tries", Tries}, {"send_at", Next}, {"failure_reason", Env.Hold(Problem->what())}}));
			Cast<FMailMail>(Mail).WakeAt(Next);
		}
		else
		{
			const bool bUnsure = Problem->Trouble == Wire::ETrouble::Unsure;
			const std::string Why = bUnsure ? FLocText::Format(LOCTEXT("Unsure", "It may have arrived, nobody knows: {0}"), std::string_view(Problem->what())) : Problem->what();
			// One that surely did not go out is free to be tried again (takes 0); one that may have arrived stays taken, as
			// one a server stopped sending does, and "Try again" leaves it (F64).
			FVals Outcome = Env.Vals({{"state", "exception"}, {"tries", Tries}, {"failure_reason", Env.Hold(Why)}});
			if (!bUnsure)
			{
				Outcome.Set("takes", FValue(int64_t{0}));
			}
			Base::Write(Mail, Outcome);
			if (Kind == "password")
			{ // the link in it is nobody's to read here; who needs one asks again
				Base::Write(Mail, Env.Vals({{"body", FValue()}, {"page", FValue()}}));
			}
			else if (Kind != "returned")
			{ // nobody has told the colleague: their inbox does; and whoever wrote to a customer hears that it did not go out
				Cast<FMailMail>(Mail).PutInInboxOf(Mail.Related(Kind == "colleague" ? "user_id" : "author_id").Id(), Kind == "colleague" ? Mail.Get("reason").AsStr() : "undelivered");
			}
		}
	}

	// Saves what came of a letter that was handed over. Only this run knows it, so when somebody changed the letter or its mailbox
	// meanwhile it is written again, onto what they made of it: given up, a letter that arrived would be said to be uncertain
	// for good, and one that did not go out would never be tried again. The connection to the database gone, it stays as it was
	// noted before the letter went.
	// review: what is refused here is tried three times whatever the reason, as an app cannot tell a clash apart
	void SaveOutcome(const FRecordset& Mail, const std::optional<Wire::FWireError>& Problem)
	{
		for (int TriesLeft = 3;; --TriesLeft)
		{
			try
			{
				if (!Mail.Exists().IsEmpty()) // its record may be gone by now
				{
					WriteOutcome(Mail, Problem);
				}
				Mail.Env().Commit();
				return;
			}
			catch (const FError&)
			{
				Mail.Env().Rollback(); // and what was read of them, so that they are read as they are now
				if (TriesLeft <= 1)
				{
					throw;
				}
			}
		}
	}

} // namespace

// review: a letter is never sent twice, whenever a server stops, and never after it was taken back
void FMailMail::SendDue_Implementation()
{
	// What colleagues were told is kept as long as somebody may still answer it.
	Base::Unlink(Base::Search(*this, FDomain{{"kind", ST_EQ, "colleague"}, {"state", ST_EQ, "sent"}, {"send_at", ST_LT, Now().AddSeconds(-AnswerSeconds)}}.Limit(1000)));
	FCarrier Carrier;
	for (int64_t Done = 0;; ++Done)
	{
		const FRecordset Next = Base::Search(*this, FDomain{{"state", ST_EQ, "outgoing"}, {"takes", ST_EQ, 0}, {"send_at", ST_LE, Now()}}.OrderBy("send_at, id").Limit(1));
		Base::NoteProgress(Env(), Done, Done + static_cast<int64_t>(Next.Num()));
		if (Next.IsEmpty())
		{
			return;
		}
		if (!TakeToSend(Next))
		{
			Env().Commit(); // untested: two servers at the same instant
			continue;       // untested: as above
		}
		Base::Write(Next, Env().Vals({{"state", "exception"}, {"failure_reason", Env().Hold(LOCTEXT("Stopped", "It may have arrived, nobody knows: the server stopped while it was being sent.").ToString())}}));
		// untested: in memory every connection sees what is not saved yet; on PostgreSQL "email out: while a letter goes out it is noted as gone" fails without it
		Env().Commit();
		SaveOutcome(Next, Carrier.Send(Next));
	}
}

namespace
{

	// What a colleague is told: the first line of the letter, in their own language.
	std::string ToldOf(std::string_view Why, std::string_view Author, std::string_view Record)
	{
		const FLocText Pattern = Why == "mention"    ? LOCTEXT("TellMention", "{0} named you on {1}")
		                         : Why == "assigned" ? LOCTEXT("TellAssigned", "{0} gave you {1}")
		                         : Why == "notice"   ? LOCTEXT("TellNotice", "A notice about the server, from {0}: {1}")
		                                             : LOCTEXT("TellComment", "{0} wrote on {1}");
		return FLocText::Format(Pattern, Author, Record);
	}

} // namespace

std::string FMailMail::TellColleagues_Implementation(std::string_view Of, int64_t RecordId, int64_t Message, std::string_view Why, FValue People)
{
	const FEnv Root = Env().Sudo();
	const FRecordset Record = Root[std::string(Of)].Browse({RecordId});
	Mail::FDocument Told = Mail::FDocument::array();
	const FRecordset Wishes = Base::Search(Root["ir.setting"], FDomain{{"key", ST_EQ, "notification_type"}, {"level", ST_EQ, "user"}, {"value", ST_EQ, "email"}, {"user_id", ST_IN, People}});
	Mail::FSender Sender = Wishes.IsEmpty() ? Mail::FSender() : Mail::SenderOf(Record, false);
	if (Sender.Address.empty())
	{
		return Told.dump(); // nobody asked for it, or there is no server to send it through
	}
	const std::string Address = Cast<FIrConfigParameter>(Root["ir.config_parameter"]).GetParam("web.base.url", "");
	const std::string Link = Address.empty() ? "" : Address + "/#/a/" + std::string(Of) + "/" + std::to_string(RecordId);
	const FRecordset Entry = Message ? Root[std::string(Of) + ".message"].Browse({Message}) : FRecordset();
	const std::string Said(Message ? Entry.Get("body").AsStr() : ""), Outside = Message ? Mail::SenderNamed(Entry) : "";
	const std::string Author = Outside.empty() ? std::string(Root["res.users"].Browse({Env().Uid()}).Get("name").AsStr()) : Outside;
	if (!Outside.empty())
	{ // a customer's answer: it is not the system that says so
		Sender.Name = Outside + " (" + std::string(Mail::CompanyOf(Record).Get("name").AsStr()) + ")";
		Sender.ReplyTo = Mail::AnswersTo(Root, "");
	}
	for (const FRecordset Person : Wishes.Mapped("user_id"))
	{
		const std::string Email(Mail::Trimmed(Person.Get("email").AsStr()));
		if (!Wire::IsAddress(Email) || Record.AllowedFor(Person.Id()).IsEmpty())
		{
			continue;
		}
		const FContextScope Lang = Root.WithContext({{"lang", Person.Get("lang")}});
		const std::string First = ToldOf(Why, Author, Base::DisplayName(Record)), Written = First + (Said.empty() ? "" : "\n\n" + Said);
		const std::string Open = LOCTEXT("OpenRecord", "Open").ToString(), Below = LOCTEXT("WhyTold", "You asked to be told by email. You can change that in your preferences.").ToString();
		Queue(Record, Message, Sender, {{std::string(Person.Get("name").AsStr()), Email, 0, Person.Id()}},
		      {"colleague", Why, First, Written + (Link.empty() ? "" : "\n\n" + Link) + "\n\n" + Below, Mail::PageOf(Written, Below, Link.empty() ? std::vector<Mail::FButton>() : std::vector<Mail::FButton>{{Open, Link}})});
		Told.push_back(Person.Id());
	}
	return Told.dump();
}

bool FMailUsers::SendPasswordLink_Implementation(FSuper Super, std::string_view Address, std::string_view Kind)
{
	// untested (left out): the base sends nothing, so evaluating its name or not changes nothing
	(void)Super; // base sends nothing
	EnsureOne();
	const FRecordset User = Sudo(), Company = Mail::CompanyOf(User);
	const Mail::FSender Sender = Mail::CompanySender(Company);
	const std::string To(Mail::Trimmed(User.Get("email").AsStr())), Name(User.Get("name").AsStr()), LoginName(User.Get("login").AsStr());
	if (Sender.Address.empty() || !Wire::IsAddress(To))
	{
		return false;
	}
	const bool bInvite = Kind == "invite";
	const std::string Title = bInvite ? FLocText::Format(LOCTEXT("InviteTitle", "{0} invites you to work with them"), Sender.Name) : LOCTEXT("ResetTitle", "Choose a new password").ToString();
	const std::string Said = bInvite ? FLocText::Format(LOCTEXT("InviteText", "Hello {0},\n\nyou can work with {1} in Strata now. Choose a password with the button below, then log in as {2}."), Name, Sender.Name, LoginName)
	                                 : FLocText::Format(LOCTEXT("ResetText", "Hello {0},\n\nsomebody asked for a new password for the login {1}. If it was you, choose one with the button below. If it was not, do nothing: your password stays as it is."), Name, LoginName);
	const std::string Below = LOCTEXT("LinkLasts", "The button works once, for a day.").ToString();
	const std::string Press = LOCTEXT("ChoosePassword", "Choose a password").ToString();
	// review: the letter holds the link until it went out (mail.mail's body, which the Settings role reads); then it is cleared
	Cast<FMailMail>(Env().Sudo()["mail.mail"]).Queue(User, 0, Sender, {{Name, To, User.Related("partner_id").Id(), User.Id()}}, {"password", "", Title, Said + "\n\n" + std::string(Address) + "\n\n" + Below, Mail::PageOf(Said, Below, {{Press, std::string(Address)}})});
	return true;
}

bool FMailUsers::SendsPasswordLinks_Implementation(FSuper Super)
{
	// untested (left out): the base sends nothing, so evaluating its name or not changes nothing
	(void)Super;
	return !Mail::CompanySender(Env().Sudo().Company()).Address.empty();
}

#undef LOCTEXT_NAMESPACE
