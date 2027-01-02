// Writing to customers from a record's chatter: who gets the message and why, sending it, taking it back while it has not
// gone out, and what became of each letter. It adds to mail.thread and mail.message what Mail.h leaves out.
#pragma once
#include "MailOut.h"
#include "MailTemplate.h"

#include <algorithm>
#include <set>
#include <string>
#include <vector>

#define LOCTEXT_NAMESPACE "Mail"

// What the mail app lets an administrator choose, each kept per company.
struct FMailSettings : Strata::TExtend<FMailSettings, Strata::FResConfigSettings>
{
	STRATA_MODEL_CLASS(FMailSettings)
	Strata::FChar MailFrom = Char("mail_from").String("Sender address").Help("Messages to customers come from this address, with the writer's name in front of it: \"Ada Lovelace (Your Company)\".");
	Strata::FChar NoticeAddress = Char("notice_address").String("Notices go to").Help("Where a letter goes whenever there is a new notice to whoever runs the server: a job that failed, a server error, a certificate that ends soon. Empty: only the bell of whoever holds Settings.").ForDatabase();
	Strata::FInteger MailPatience = Integer("mail_patience").String("Wait for mail servers").Help("How many seconds a mail server may take to answer before it counts as not answering, 300 at the most. Connecting and logging in may take twice that together.").Default(30);

	// An address that is none, or a wait nobody would sit through, is refused here: kept, it would show weeks later, in a
	// letter that did not go out.
	STRATA_METHOD("set_values", KeepValues)
	bool KeepValues_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// How email stands for the company worked in, for whoever looks after the settings, as JSON (MailState.cpp).
	STRATA_METHOD("mail_state", MailState)
	std::string MailState_Implementation();
	// A test letter by the server the company's letters go through (FIrMailServer::SendTestLetter).
	STRATA_METHOD("mail_test", MailTest)
	std::string MailTest_Implementation();
};

// What each person chooses for themselves.
struct FMailUserSettings : Strata::TExtend<FMailUserSettings, Strata::FResUsersSettings>
{
	STRATA_MODEL_CLASS(FMailUserSettings)
	Strata::FSelection NotificationType = Selection("notification_type", {{"inbox", "In the inbox here"}, {"email", "By email"}}).String("Tell me").Help("Where you hear that somebody named you, wrote on a record you follow, or gave you something.").Default("inbox").Required();
	Strata::FText Signature = Text("signature").String("Signature").Help("Stands below what you write to customers.");
};

struct FMailMessageOut : Strata::TExtend<FMailMessageOut, FMailMessage>
{
	STRATA_MODEL_CLASS(FMailMessageOut)
	Strata::FMany2many MessageFiles = Files("attachment_ids").String("Files").Copy(false);
	Strata::FJson Emails = Json("emails").String("Sent to").Compute("_compute_emails").Depends({"res_id"}).Help("To whom the message went by email, of those the reader may see, and what became of it.");

	Strata::FBoolean RecordWentOn = Boolean("record_went_on").String("The record went on with it").Help("A document of the record went with it, and the record changed for that: taken back, it changes back as well.");

	// [{"name", "state": "outgoing", "sending" while a mail server has it, "sent", "exception", or "returned" for one that went out and that a later letter
	// says did not arrive, "problem"}]
	STRATA_METHOD("_compute_emails", ComputeEmails)
	void ComputeEmails_Implementation()
	{
		const std::string Owner = Sudo().Related("res_id").Model();
		const Strata::FRecordset Contacts = Env().Sudo(false)["res.partner"];
		const bool bContacts = Mail::MayReadSome(Contacts);
		for (const FMailMessageOut& Message : *this) // a field that is not stored is worked out for one message at a time
		{
			Mail::FDocument List = Mail::FDocument::array();
			for (const Strata::FRecordset&& Letter : Strata::Base::Search(Env().Sudo()["mail.mail"], Strata::FDomain{{.Field = "message_id", .OperatorCode = ST_EQ, .Value = Message.Id()}, {.Field = "res_model", .OperatorCode = ST_EQ, .Value = Env().Hold(Owner)}, {.Field = "kind", .OperatorCode = ST_NE, .Value = "colleague"}, {.Field = "kind", .OperatorCode = ST_NE, .Value = "returned"}}.OrderBy("id")))
			{
				const st_id Contact = Letter.Related("partner_id").Id();
				if ((Contact == 0) || (bContacts && !Contacts.Browse({Contact}).Exists().IsEmpty()))
				{
					const std::string Name(Letter.Get("to_name").AsStr());
					// While a letter is handed over it is noted as one that may have gone (MailOut.cpp): no failure to anybody who looks just then.
					const bool bSending = !Letter.Get("taken_at").IsNull();
					const std::string State = bSending ? "sending" : std::string(Letter.Get("state").AsStr());
					List.push_back({{"name", Name.empty() ? std::string(Letter.Get("email_to").AsStr()) : Name}, {"state", State == "sent" && Letter.Get("came_back").AsBool() ? "returned" : State}, {"problem", bSending ? std::string() : std::string(Letter.Get("failure_reason").AsStr())}});
				}
			}
			Message.Set("emails", Env().Hold(List.dump()));
		}
	}
};

struct FMailThreadOut : Strata::TExtend<FMailThreadOut, FMailThread>
{
	STRATA_MODEL_CLASS(FMailThreadOut)
	// Whom a message on this record can go to by email, and why each is named:
	// {"from": "Ada (My Company) <mail@...>" or "" when none can be sent, "why": then why, "settings": the action that mends it,
	// for whoever may, "subject", "people": [{"id", "name", "email", "reason":
	// "customer" or "took part", "ticked"}], "contacts": whether the user may look for other contacts, "notes": whether
	// they are one of those notes are for, "texts": [{"id", "name"}], those ready to use here}. Nobody is ticked who was not part of the conversation before.
	STRATA_METHOD("message_recipients", MessageRecipients)
	std::string MessageRecipients_Implementation()
	{
		EnsureOne();
		Mail::RequireReadable(*this);
		const Mail::FSender Sender = Mail::SenderOf(*this, true);
		Mail::FDocument Out{{"from", Sender.Address.empty() ? std::string() : Sender.Name + " <" + Sender.Address + ">"}, {"subject", std::string(Strata::Base::DisplayName(*this))}, {"contacts", Mail::MayReadSome(Env().Sudo(false)["res.partner"])}, {"notes", IsInsider()}, {"people", Mail::FDocument::array()}};
		if (Sender.Address.empty())
		{ // which address is set and which servers there are is for whoever looks after them
			const bool bMayMend = Env().HasGroup("base.group_system");
			Out["why"] = bMayMend ? Mail::WhyNoSender(Mail::CompanyOf(*this)) : LOCTEXT("AskForEmail", "Email is not set up yet, so customers get no letters from here. Whoever looks after the settings can set it up.").ToString();
			Out["settings"] = bMayMend ? Env().Sudo().Ref("base.action_general_configuration").Id() : 0;
		}
		std::set<std::string> AlreadyListed;
		const auto Add = [&](st_id Id, const std::string& Name, const std::string& Email, const char* Reason, bool bTicked)
		{
			if (AlreadyListed.insert(Id ? std::to_string(Id) : Email).second)
			{
				Out["people"].push_back({{"id", Id}, {"name", Name}, {"email", Email}, {"reason", Reason}, {"ticked", bTicked}});
			}
		};
		const Strata::FRecordset Earlier = Strata::Base::Search(Letters(), About() && Strata::FDomain{{.Field = "kind", .OperatorCode = ST_NE, .Value = "colleague"}, {.Field = "kind", .OperatorCode = ST_NE, .Value = "returned"}}.Limit(200));
		for (const Strata::FRecordset&& Letter : Earlier)
		{
			const st_id Contact = Letter.Related("partner_id").Id();
			const Strata::FRecordset Seen = SeenContacts((Contact != 0) ? std::vector<st_id>{Contact} : std::vector<st_id>());
			const std::string Address(Letter.Get("email_to").AsStr());
			if ((Contact == 0) || !Seen.IsEmpty())
			{
				Add(Contact, (Contact != 0) ? std::string(Seen.Get("name").AsStr()) : Address, (Contact != 0) ? std::string(Seen.Get("email").AsStr()) : Address, "took part", true);
			}
		}
		const Strata::FRecordset Came = Strata::Base::Search(Env().Sudo()[Model() + ".message"], Strata::FDomain{{.Field = "res_id", .OperatorCode = ST_EQ, .Value = Id()}, {.Field = "email_from", .OperatorCode = ST_NE, .Value = Strata::FValue()}}.Limit(200));
		for (const Strata::FRecordset&& Message : Came)
		{
			AddWriter(Message, Add);
		}
		for (const Strata::FRecordset&& Customer : SeenContacts(Customers()))
		{
			Add(Customer.Id(), std::string(Strata::Base::DisplayName(Customer)), std::string(Customer.Get("email").AsStr()), "customer", false);
		}
		Out["texts"] = Mail::FDocument::array();
		for (const Strata::FRecordset&& Template : Strata::Base::Search(Env().Sudo()["mail.template"], Strata::FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Env().Hold(Model())}}))
		{
			Out["texts"].push_back({{"id", Template.Id()}, {"name", std::string(Template.Get("name").AsStr())}});
		}
		return Out.dump();
	}

	// A text ready to use, filled in from this record as its writer sees it, in the language of whom it goes to (the first of
	// `Partners` who has one, else the customer): {"subject", "text"}, to be read and changed before it is sent.
	STRATA_METHOD("message_text", MessageText)
	std::string MessageText_Implementation(int64_t TemplateId, Strata::FValue Partners)
	{
		EnsureOne();
		Mail::RequireReadable(*this);
		const Strata::FRecordset Template = Strata::Base::Search(Env().Sudo()["mail.template"], Strata::FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = TemplateId}, {.Field = "model", .OperatorCode = ST_EQ, .Value = Env().Hold(Model())}});
		if (Template.IsEmpty())
		{
			throw Strata::FError(LOCTEXT("NoText", "This text is not there any more."));
		}
		std::string Lang;
		std::vector<st_id> Readers;
		Readers.reserve(Partners.Count());
		for (uint32_t Index = 0; Index < Partners.Count(); ++Index)
		{
			Readers.push_back(Partners.IdAt(Index));
		}
		for (const Strata::FRecordset&& Reader : SeenContacts(Readers.empty() ? Customers() : Readers))
		{
			Lang = Lang.empty() ? std::string(Reader.Get("lang").AsStr()) : Lang;
		}
		const auto [Subject, Text] = Strata::Cast<FMailTemplate>(Template).In(Lang);
		const Strata::FContextScope Scope = Env().WithContext({{"lang", Lang.empty() ? Env().Context("lang") : Env().Hold(Lang)}});
		return Mail::FDocument{{"subject", Mail::Filled(Subject, *this)}, {"text", Mail::Filled(Text, *this)}}.dump();
	}

	// Writes a message and sends it to those named. `Letter` is JSON: {"body", "kind": "comment" or "note", "mentions":
	// [users], "files": [files added before], "partners": [contacts], "addresses": ["bob@example.com"], "subject", "document": whether the record's own document is among the
	// files}. A quotation whose document goes to a customer is one that was sent (_document_sent).
	// Gives {"id": the message, "emails": how many letters wait, "undo": for how many seconds they can be taken back}.
	STRATA_METHOD("message_send", MessageSend)
	std::string MessageSend_Implementation(std::string_view Letter)
	{
		const Mail::FDocument Given = Strata::ReadJson(Letter);
		if (!Given.is_object())
		{
			throw Strata::FError(R"(message_send takes {"body", "kind", "mentions", "files", "partners", "addresses", "subject", "document"})");
		}
		const std::string Kind = Mail::ValueOf(Given, "kind", std::string(Mail::Comment));
		const std::vector<Mail::FReceiver> To = ReceiversIn(Given);
		if (!To.empty() && Kind != Mail::Comment)
		{
			throw Strata::FError(LOCTEXT("NoteStays", "A note is for colleagues only. Write a comment to send it to a customer."));
		}
		const Mail::FSender Sender = To.empty() ? Mail::FSender() : Mail::SenderOf(*this, true);
		if (!To.empty() && Sender.Address.empty())
		{
			throw Strata::FError(LOCTEXT("NoSender", "Email is not set up yet: in Settings, give your company a sender address and a mail server."));
		}
		const std::vector<st_id> Attached = Mail::ValueOf(Given, "files", std::vector<st_id>());
		const std::vector<st_id> Mentioned = Mail::ValueOf(Given, "mentions", std::vector<st_id>());
		const int64_t Message = Post(Mail::ValueOf(Given, "body", std::string()), Kind, Strata::FValue::Ids(Mentioned), Attached);
		if (!To.empty())
		{
			SendLetters(Message, Sender, To, Mail::Trimmed(Mail::ValueOf(Given, "subject", std::string())));
			// Whoever may only read the record can write to its customer: the record stays as it is then.
			if (!Attached.empty() && Mail::ValueOf(Given, "document", false) && Mail::MayWriteAll(*this) && Call(Mail::DocumentSent))
			{
				Strata::Base::Write(Env().Sudo()[Model() + ".message"].Browse({Message}), Env().Vals({{"record_went_on", true}}));
			}
		}
		return Mail::FDocument{{"id", Message}, {"emails", To.size()}, {"undo", To.empty() ? 0 : Mail::UndoSeconds}}.dump();
	}

	// Sends a ready-made text (a mail.template of this model) to a customer without anybody writing it: in the company's name,
	// in the language of `Contact` (0: nobody known), and never as an answer to a machine. `More` is JSON: {"buttons":
	// [{"name", "address"}], "answers": the name of the letter it answers}. It stands among the record's messages. False when
	// there is nobody to send it to or no server to send it through, when it comes out longer than a message may be
	// (MostMessageBytes), when the mailbox got very many in a short time, or
	// when nobody here has written to the address and enough such letters went out within the hour. It greets the contact
	// by the name kept here, and an address alone by none: the name a letter gave itself goes back to nobody (497).
	STRATA_METHOD("_message_automatic", SendByItself)
	bool SendByItself_Implementation(int64_t TemplateId, int64_t Contact, std::string_view Address, std::string_view More)
	{
		EnsureOne();
		return LetterByItself(true, TemplateId, Contact, Address, More).empty(); // nobody is there to be told, and what it goes with (a letter that came in) is not to fail for it
	}
	// The same for what works in somebody's name (an automation of theirs): the letter says nothing they may not read themselves,
	// also where the caller works for the system. Gives why it was not sent, in words for them; empty: it was (800).
	STRATA_METHOD("_message_as_caller", SendAsCaller)
	std::string SendAsCaller_Implementation(int64_t TemplateId, int64_t Contact, std::string_view Address, std::string_view More)
	{
		EnsureOne();
		Mail::RequireReadable(Sudo(false));
		return LetterByItself(false, TemplateId, SeenContacts((Contact != 0) ? std::vector<st_id>{Contact} : std::vector<st_id>()).Id(), Address, More);
	}
	// Writes a note in the caller's name and tells `People` of it, the caller too where they are one of them: what works in
	// somebody's name tells that person as well. Only who may open the record and read the note is told. Gives the message's id (800).
	STRATA_METHOD("_message_note_for", NoteFor)
	int64_t NoteFor_Implementation(std::string_view Body, Strata::FValue People)
	{
		if (Env().IsSudo())
		{ // the rights of the system are not lent to them
			return Strata::Cast<FMailThreadOut>(Sudo(false)).NoteFor(Body, People);
		}
		const int64_t Message = Post(Body, Mail::Note, Strata::FValue(), {});
		std::set<st_id> Told;
		for (uint32_t Index = 0; Index < People.Count(); ++Index)
		{
			Told.insert(People.IdAt(Index));
		}
		std::erase_if(Told, [&](st_id Uid)
		{ return AllowedFor(Uid).IsEmpty(); });
		Mail::PutInInboxes(*this, WhoMayRead(Messages().Browse({Message}), std::move(Told)), "mention", Message, true);
		return Message;
	}

	// Takes a message back whose letters have not gone out: nobody gets it, and it is gone. Refused once one has left.
	STRATA_METHOD("message_undo", MessageUndo)
	bool MessageUndo_Implementation(int64_t MessageId)
	{
		OwnMessage(MessageId);
		for (const Strata::FRecordset&& Waiting : LettersOf(MessageId))
		{
			if (Waiting.Increment("takes") != 0)
			{
				throw Strata::FError(LOCTEXT("GoneOut", "It has gone out already."));
			}
		}
		// Its files are the writer's again, to go with what they write instead.
		Strata::Base::Write(Env().Sudo()[Model() + ".message"].Browse({MessageId}).Related("attachment_ids"), Env().Vals({{"res_model", Strata::FValue()}, {"res_field", Strata::FValue()}, {"res_id", Strata::FValue()}}));
		const bool bWentOn = Env().Sudo()[Model() + ".message"].Browse({MessageId}).Get("record_went_on").AsBool();
		const bool bDone = MessageDelete(MessageId);
		if (bWentOn && Mail::MayWriteAll(*this))
		{
			Call(Mail::DocumentTakenBack);
		}
		return bDone;
	}
	STRATA_METHOD("_document_sent", OnDocumentSent)
	bool OnDocumentSent_Implementation() noexcept(false)
	{
		return false;
	}
	STRATA_METHOD("_document_taken_back", OnDocumentTakenBack)
	void OnDocumentTakenBack_Implementation() noexcept(false)
	{
	}

	// The letters of a message that could not be sent are tried again.
	STRATA_METHOD("message_retry", MessageRetry)
	bool MessageRetry_Implementation(int64_t MessageId)
	{
		OwnMessage(MessageId);
		Strata::Cast<FMailMail>(LettersOf(MessageId)).Retry();
		return true;
	}

	// What waits to be sent goes with its message and its record.
	STRATA_METHOD("message_delete", ForgetLetters)
	bool ForgetLetters_Implementation(Strata::FSuper Super, int64_t MessageId)
	{
		const Strata::FRecordset Written = LettersOf(MessageId);
		const bool bDone = Super(MessageId);
		Strata::Base::Unlink(Written);
		return bDone;
	}
	STRATA_METHOD("unlink", ForgetAllLetters)
	bool ForgetAllLetters_Implementation(Strata::FSuper Super)
	{
		const Strata::FRecordset Written = Strata::Base::Search(Letters(), Strata::FDomain{{.Field = "res_model", .OperatorCode = ST_EQ, .Value = Env().Hold(Model())}, {.Field = "res_id", .OperatorCode = ST_IN, .Value = Strata::FValue::Ids(Ids())}});
		const bool bDone = Super();
		Strata::Base::Unlink(Written);
		return bDone;
	}

private:
	// Who wrote a message that came by email: the contact, where the user may read it, else the address. A colleague, whom
	// the record's followers are told of in other ways, is none.
	template <typename AddType>
	void AddWriter(const Strata::FRecordset& Message, const AddType& Add) const
	{
		const std::string Address(Message.Get("email_from").AsStr());
		const st_id Contact = Message.Related("partner_id").Id();
		const Strata::FRecordset Seen = SeenContacts(Contact ? std::vector<st_id>{Contact} : std::vector<st_id>());
		const bool bColleague = Mail::IsColleague(Env().Sudo(), Address);
		if (!bColleague && (!Contact || !Seen.IsEmpty()))
		{
			Add(Contact, Contact ? std::string(Seen.Get("name").AsStr()) : Address, Contact ? std::string(Seen.Get("email").AsStr()) : Address, "took part", true);
		}
	}

	static constexpr int64_t MostByItself = 10;                           // letters to one address in two hours, should two machines ever write to each other
	static constexpr int64_t MostToStrangersAnHour = 30;                  // letters by themselves to addresses nobody here has written to: such an address may be made up
	static constexpr int64_t MostLetterBytes = int64_t{20} * 1024 * 1024; // most mail servers take no letter beyond 25 MB, and files grow by a third on the way

	// Sends the letter of _message_automatic, filled in with the system's rights (`bAsSystem`) or the caller's. Gives why it was not sent; empty: it was.
	std::string LetterByItself(bool bAsSystem, int64_t TemplateId, int64_t Contact, std::string_view Address, std::string_view More) const
	{
		const Strata::FEnv Root = Env().Sudo();
		const Strata::FRecordset Company = Mail::CompanyOf(*this);
		const Strata::FRecordset Template = Root["mail.template"].Browse({TemplateId}).Exists();
		const Mail::FSender Sender = Mail::CompanySender(Company);
		if (Template.IsEmpty() || Template.Get("model").AsStr() != Model())
		{
			return LOCTEXT("NoText", "This text is not there any more.").ToString();
		}
		if (Sender.Address.empty())
		{
			return LOCTEXT("NoSender", "Email is not set up yet: in Settings, give your company a sender address and a mail server.").ToString();
		}
		const std::string To(Mail::Trimmed(Address));
		if (!Mail::Wire::IsAddress(To))
		{
			return LOCTEXT("NoneToSendTo", "There is no email address to send it to.").ToString();
		}
		const Strata::FDomain Lately = Mail::OfSameMailbox("email_to", To) && Strata::FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = "automatic"}, {.Field = "create_date", .OperatorCode = ST_GE, .Value = Strata::Now().AddSeconds(-7200)}};
		if (Strata::Base::SearchCount(Letters(), Lately) >= MostByItself)
		{
			return LOCTEXT("TooManyToOne", "Too many letters went to this address by themselves in the last two hours.").ToString();
		}
		const bool bStranger = Strata::Base::SearchCount(Letters(), Strata::FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = "customer"}, {.Field = "email_to", .OperatorCode = ST_EQ, .Value = Env().Hold(To)}}) == 0;
		if (bStranger && Strata::Base::SearchCount(Letters(), Strata::FDomain{{.Field = "to_stranger", .OperatorCode = ST_EQ, .Value = true}, {.Field = "create_date", .OperatorCode = ST_GE, .Value = Strata::Now().AddSeconds(-3600)}}) >= MostToStrangersAnHour)
		{
			return LOCTEXT("TooManyToStrangers", "Too many letters went by themselves to addresses nobody here has written to, in the last hour.").ToString();
		}
		const Strata::FRecordset Known = Root["res.partner"].Browse((Contact != 0) ? std::vector<st_id>{Contact} : std::vector<st_id>()).Exists();
		const std::string Lang(Known.IsEmpty() ? std::string_view() : Known.Get("lang").AsStr());
		const std::string Name(Known.IsEmpty() ? std::string_view() : Known.Get("name").AsStr());
		const auto [Subject, Body] = Strata::Cast<FMailTemplate>(Template).In(Lang);
		const Strata::FContextScope Scope = Env().WithContext({{"lang", Lang.empty() ? Env().Context("lang") : Env().Hold(Lang)}});
		const Strata::FRecordset Seen = Sudo(bAsSystem); // in the letter's language, so not before it is set
		// review: _message_automatic fills it in with the system's rights: who may write the subject and body, and which fields they can name
		const std::optional<std::string> Heading = Mail::FilledIfShort(Subject, Seen);
		const std::optional<std::string> Letter = Mail::FilledIfShort(Body, Seen);
		if (!Heading || !Letter)
		{
			return Mail::TooLongText().ToString();
		}
		const std::string Title = Subject.empty() ? std::string(Strata::Base::DisplayName(Seen)) : *Heading;
		const std::string& Text = *Letter;
		const Mail::FDocument Given = Strata::ReadJson(More.empty() ? "{}" : More); // written by the app that sends the letter
		if (!Given.is_object())
		{
			throw Strata::FError("what goes into the letter besides its text is no JSON object");
		}
		std::vector<Mail::FButton> Buttons;
		std::string Plain = Text;
		for (const Mail::FDocument& One : Given.value("buttons", Mail::FDocument::array()))
		{
			Buttons.push_back({.Name = One.value("name", std::string()), .Address = One.value("address", std::string())});
			Plain += "\n\n" + Buttons.back().Name + ": " + Buttons.back().Address;
		}
		const Strata::FRecordset Message = Strata::Base::Create(Messages(), Env().Vals({{"res_id", Strata::FValue::Ref(Id())}, {"kind", Mail::Comment}, {"body", Env().Hold(Text)}, {"from_name", Env().Hold(Sender.Name)}}));
		Strata::Cast<FMailMail>(Env()["mail.mail"]).Queue(Sudo(), Message.Id(), Sender, {{.Name = Name, .Address = To, .Partner = Contact}}, {.Kind = "automatic", .Reason = "", .Subject = Title, .Body = Plain, .Page = Mail::PageOf(Text, "", Buttons), .Answers = Given.value("answers", std::string()), .bToStranger = bStranger});
		return {};
	}

	[[nodiscard]] Strata::FRecordset Letters() const
	{
		return Env().Sudo()["mail.mail"];
	}
	[[nodiscard]] Strata::FDomain About() const
	{
		return Strata::FDomain{{.Field = "res_model", .OperatorCode = ST_EQ, .Value = Env().Hold(Model())}, {.Field = "res_id", .OperatorCode = ST_EQ, .Value = Id()}};
	}
	[[nodiscard]] Strata::FRecordset LettersOf(int64_t MessageId) const
	{
		return Strata::Base::Search(Letters(), About() && Strata::FDomain{{.Field = "message_id", .OperatorCode = ST_EQ, .Value = MessageId}});
	}
	// Those of the contacts the user may read.
	[[nodiscard]] Strata::FRecordset SeenContacts(const std::vector<st_id>& Some) const
	{
		const Strata::FRecordset All = Env().Sudo(false)["res.partner"];
		return Some.empty() || !Mail::MayReadSome(All) ? All.Browse(nullptr, 0) : All.Browse(Some).Exists();
	}
	// The contact the record is about, as Odoo has it: the one in `partner_id`, or the record itself where that is a contact.
	[[nodiscard]] std::vector<st_id> Customers() const
	{
		if (Model() == "res.partner")
		{
			return Ids();
		}
		const std::vector<std::string> Links = Env().Sudo(false)[Model()].FieldsWith("->res.partner");
		const bool bOfOne = std::ranges::find(Links, "partner_id") != Links.end();
		return bOfOne ? Related("partner_id").Ids() : std::vector<st_id>();
	}

	[[nodiscard]] std::vector<Mail::FReceiver> ReceiversIn(const Mail::FDocument& Given) const
	{
		std::vector<Mail::FReceiver> Out;
		std::set<std::string> AlreadyGiven;
		const auto Add = [&](const Mail::FReceiver& One)
		{
			if (AlreadyGiven.insert(Strata::Ascii::Lower(One.Address)).second)
			{
				Out.push_back(One);
			}
		};
		const std::vector<st_id> Wanted = Mail::ValueOf(Given, "partners", std::vector<st_id>());
		const Strata::FRecordset Contacts = SeenContacts(Wanted);
		if (Contacts.Num() != std::set<st_id>(Wanted.begin(), Wanted.end()).size())
		{
			throw Strata::FAccessError(LOCTEXT("NoContact", "One of those contacts does not exist, or you may not read it."));
		}
		for (const Strata::FRecordset&& Contact : Contacts)
		{
			Add({.Name = std::string(Contact.Get("name").AsStr()), .Address = std::string(Mail::Trimmed(Contact.Get("email").AsStr())), .Partner = Contact.Id()});
		}
		for (const std::string& Address : Mail::ValueOf(Given, "addresses", std::vector<std::string>()))
		{
			Add({.Name = "", .Address = std::string(Mail::Trimmed(Address))});
		}
		for (const Mail::FReceiver& One : Out)
		{
			if (!Mail::Wire::IsAddress(One.Address))
			{
				throw Strata::FError(Strata::FLocText::Format(LOCTEXT("NoEmail", "There is no email address for {0}."), One.Name.empty() ? One.Address : One.Name));
			}
		}
		return Out;
	}

	void SendLetters(int64_t MessageId, const Mail::FSender& Sender, const std::vector<Mail::FReceiver>& To, std::string_view Subject) const
	{
		const Strata::FEnv Root = Env().Sudo();
		const Strata::FRecordset Message = Root[Model() + ".message"].Browse({MessageId});
		int64_t Bytes = 0;
		for (const Strata::FRecordset&& File : Message.Related("attachment_ids"))
		{
			Bytes += File.Get("file_size").AsInt();
		}
		if (Bytes > MostLetterBytes)
		{
			throw Strata::FError(LOCTEXT("TooHeavy", "The files are too big for an email: 20 MB together at the most."));
		}
		const std::string Text(Message.Get("body").AsStr());
		const std::string Signature(Mail::Trimmed(Env().Setting("signature").AsStr()));
		const std::string Title = Subject.empty() ? std::string(Strata::Base::DisplayName(*this)) : std::string(Subject);
		Strata::Cast<FMailMail>(Env()["mail.mail"]).Queue(Sudo(), MessageId, Sender, To, {.Kind = "customer", .Reason = "", .Subject = Title, .Body = Text + (Signature.empty() ? "" : "\n\n-- \n" + Signature), .Page = Mail::PageOf(Text, Signature)});
	}
};

#undef LOCTEXT_NAMESPACE
