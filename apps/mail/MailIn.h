// Letters that come in: the mailbox they are fetched from (fetchmail.server, Odoo's name), the addresses that make a record
// of each letter (mail.alias), and what became of every letter (mail.received), which is also the tray of those nobody
// could place. Fetching them and finding where each belongs is in MailIn.cpp.
#pragma once
#include "MailWrite.h"

#include <mail/wire/Imap.h>

#include <algorithm>
#include <string>
#include <vector>

#define LOCTEXT_NAMESPACE "Mail"

namespace Mail
{

	// A letter that came in, as the records it makes or is put on are told of it (_message_new, _message_receive).
	struct FCame
	{
		std::string Subject{}, Text{}, Earlier{}; // what it says, and the letters it quotes
		std::string Name{}, Address{};            // who wrote it
		st_id Partner = 0;                        // the contact with that address, if there is one
		std::string Reference{};                  // its own name
		bool bAutomatic = false;                  // a machine wrote it: nothing that answers by itself answers it

		[[nodiscard]] std::string AsText() const
		{
			return FDocument{{"subject", Subject}, {"text", Text}, {"earlier", Earlier}, {"name", Name}, {"address", Address}, {"partner", Partner}, {"reference", Reference}, {"automatic", bAutomatic}}.dump(-1, ' ', false, FDocument::error_handler_t::replace);
		}
		static FCame From(std::string_view Letter)
		{
			const FDocument Given = Strata::ReadJson(Letter);
			const auto Text = [&Given](const char* Key)
			{
				return Given.is_object() ? Given.value(Key, std::string()) : std::string();
			};
			return {.Subject = Text("subject"), .Text = Text("text"), .Earlier = Text("earlier"), .Name = Text("name"), .Address = Text("address"), .Partner = Given.is_object() ? Given.value("partner", st_id{0}) : 0, .Reference = Text("reference"), .bAutomatic = Given.is_object() && Given.value("automatic", false)};
		}
	};

	// The contact with this address that `Record` may hold, the oldest first: one its company shares, else one every company
	// shares; 0 when there is none. The same address can be a contact in each company (F53).
	st_id ContactFor(const Strata::FRecordset& Record, const std::string& Address);

	inline constexpr Strata::TMethod<int64_t(std::string_view, std::string_view)> MakeFromLetter{"_message_new"};
	inline constexpr Strata::TMethod<void(std::string_view)> MadeFromLetter{"_message_made"};
	inline constexpr Strata::TMethod<int64_t(std::string_view, Strata::FValue)> ReceiveLetter{"_message_receive"};

} // namespace Mail

// The mailbox letters are fetched from.
struct FFetchServer : Strata::TModel<FFetchServer>
{
	STRATA_MODEL_CLASS(FFetchServer)
	static constexpr auto _name = "fetchmail.server";
	static constexpr auto _description = "Incoming Mail Server";
	static constexpr auto _order = "priority, id";

	Strata::FChar Name = Char("name").Required();
	Strata::FChar Address = Char("email").String("Address").Required().Help("The address of this mailbox. Answers to what goes out are asked to come here as well as to whoever wrote.");
	Strata::FChar Server = Char("server").Required().Help("The name of the mail server, such as imap.example.com.");
	Strata::FInteger Port = Integer("port").Required().Default(993);
	Strata::FSelection Encryption = Selection("encryption", {{"ssl", "TLS (993)"}, {"starttls", "STARTTLS (143)"}, {"none", "None"}}).Required().Default("ssl").Help("Without encryption no password is sent, except to a server on this computer.");
	Strata::FChar User = Char("user").String("Login").Help("The address, for most providers.");
	Strata::FText SealedPassword = Text("sealed").Copy(false).Secret();
	Strata::FChar Password = Char("password").Compute("_compute_nothing").Inverse("_seal_password").Depends({"user"}).Help("Kept sealed, and never shown.");
	Strata::FBoolean HasPassword = Boolean("has_password").String("Password kept").Compute("_compute_has_password").Depends({"sealed", "server", "port", "encryption", "user", "certificate"});
	Strata::FMany2one ProviderId = Many2one("provider_id", "mail.provider").String("Sign in with").OnDelete(Strata::Restrict).Help("Instead of a password: the provider asks whether Strata may use the mailbox, and can be told at any time that it may not.");
	Strata::FMany2one PermissionId = Many2one("permission_id", "mail.permission").Copy(false).Secret().OnDelete(Strata::SetNull);
	Strata::FChar SignedIn = Char("signed_in").String("Signed in as").Compute("_compute_signed_in").Depends({"permission_id"});
	Strata::FText Certificate = Text("certificate").Help("Only for a server that signs its own certificate: that certificate, as a text that begins with BEGIN CERTIFICATE.");
	Strata::FInteger Priority = Integer("priority").Default(5);
	Strata::FBoolean Active = Boolean("active").Default(true).Help("Off: nothing is fetched from it.");
	Strata::FDatetime Date = Datetime("date").String("Last looked").Readonly();
	Strata::FText ErrorMessage = Text("error_message").String("What went wrong").Readonly();
	Strata::FText Note = Text("note").String("Look into it").Readonly();
	// Up to where the mailbox was read: its edition, and the number of the letter that comes next.
	Strata::FInteger Edition = Integer("edition").Default(0).Copy(false).Secret();
	Strata::FInteger NextNumber = Integer("next_number").Default(0).Copy(false).Secret();

	Strata::FConstraint PortInRange = Check("check_port", Strata::FDomain{{.Field = "port", .OperatorCode = ST_GT, .Value = 0}, {.Field = "port", .OperatorCode = ST_LT, .Value = 65536}}, "A port is a number from 1 to 65535.");

	static constexpr Mail::FServerFields Fields{.Host = "server", .Port = "port", .Encryption = "encryption", .User = "user", .Password = "password", .Sealed = "sealed", .Certificate = "certificate", .ProviderHost = "imap_host", .UsualPorts = "TLS 993, STARTTLS 143", .bAlwaysLogin = true};

	STRATA_METHOD("_compute_nothing", ComputeNothing)
	void ComputeNothing_Implementation()
	{
		Mail::ShowNoPassword(*this, Fields);
	}
	STRATA_METHOD("_seal_password", KeepPassword)
	void KeepPassword_Implementation()
	{
		Mail::SealTyped(*this, Fields);
	}
	STRATA_METHOD("_compute_has_password", ComputeHasPassword)
	void ComputeHasPassword_Implementation()
	{
		Mail::SayWhetherKept(*this, Fields);
	}
	STRATA_ONCHANGE("_onchange_encryption", OnchangeEncryption, "encryption")
	void OnchangeEncryption_Implementation()
	{
		for (const FFetchServer& One : *this)
		{
			One.Port = One.Encryption.Get() == "ssl" ? int64_t{993} : int64_t{143};
		}
	}
	STRATA_METHOD("_compute_signed_in", ComputeSignedIn)
	void ComputeSignedIn_Implementation()
	{
		Mail::SayWhoSignedIn(*this);
	}
	STRATA_METHOD("action_sign_in", SignIn)
	std::string SignIn_Implementation()
	{
		return Mail::SignInFor(*this, Fields);
	}
	STRATA_ONCHANGE("_onchange_provider", OnchangeProvider, "provider_id")
	void OnchangeProvider_Implementation()
	{
		for (const FFetchServer& One : *this)
		{
			if (const Strata::FRecordset Provider = One.Sudo().Related("provider_id"); !Provider.IsEmpty() && !Provider.Get("imap_host").AsStr().empty())
			{
				One.Server = Provider.Get("imap_host").AsStr();
				One.Encryption = "ssl";
				One.Port = int64_t{993};
			}
		}
	}
	// Letters are fetched only while there is a mailbox to fetch them from.
	void SwitchFetching() const
	{
		const bool bAny = Strata::Base::SearchCount(Env().Sudo()[_name], Strata::FDomain()) > 0;
		Strata::Base::Write(Env().Sudo().Ref("mail.ir_cron_mail_fetch"), Env().Sudo().Vals({{"active", bAny}}));
	}
	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals)
	{
		const Strata::FRecordset Made = Super(Vals);
		SwitchFetching();
		return Made;
	}
	STRATA_METHOD("unlink", OnUnlink)
	bool OnUnlink_Implementation(Strata::FSuper Super)
	{
		const bool bDone = Super();
		SwitchFetching();
		return bDone;
	}
	// Another mailbox is read from its own letters on: one whose server or user really changed. Saved as it was, a
	// mailbox goes on where it was, or what came since the last fetch would be skipped (F49).
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals)
	{
		std::vector<st_id> Elsewhere;
		for (uint32_t Index = 0; (Vals.Has("server") || Vals.Has("user")) && Index < Num(); ++Index)
		{
			const Strata::FRecordset One = Sudo()[Index];
			const auto Changes = [&](const char* Field)
			{ return Vals.Has(Field) && Vals.Get(Field).AsStr() != One.Get(Field).AsStr(); };
			if (Changes("server") || Changes("user"))
			{
				Elsewhere.push_back(One.Id());
			}
		}
		const bool bDone = Super(Vals);
		Mail::ForgetPasswords(*this, Fields, Vals);
		if (!Elsewhere.empty())
		{
			Strata::Base::Write(Env().Sudo()["fetchmail.server"].Browse(Elsewhere.data(), Strata::NumberAs<uint32_t>(Elsewhere.size())), Env().Vals({{"edition", 0}, {"next_number", 0}}));
		}
		if (Vals.Has("active"))
		{
			SwitchFetching();
		}
		return bDone;
	}

	STRATA_CONSTRAINS("_check_reach", CheckReach, "server", "email")
	void CheckReach_Implementation()
	{
		for (const FFetchServer& One : *this)
		{
			Mail::RequireServerName(One.Server.Get());
			Mail::RequireAddress(One.Address.Get());
		}
	}

	// Connects and logs in, and fetches nothing. Throws what is wrong.
	STRATA_METHOD("test_connection", TestConnection)
	std::string TestConnection_Implementation();

	// Fetches what has come since the last time from each mailbox, then listens for more for a while where the server says
	// by itself when a letter comes. Run by "Fetch emails", every minute.
	STRATA_METHOD("_cron_fetch", FetchAll)
	void FetchAll_Implementation();
};

// For models a letter can make a record of: Help Desk's tickets, say.
struct FMailAliasMixin : Strata::TModel<FMailAliasMixin>
{
	STRATA_MODEL_CLASS(FMailAliasMixin)
	static constexpr auto _name = "mail.alias.mixin";
	static constexpr auto _description = "Made from emails";
	static constexpr bool _abstract = true;

	// Makes a record of a letter (Mail::FCame) and gives its number; the letter itself becomes its first message after
	// this. `Defaults`: values the address it came to has for new records, as JSON. Runs with every right.
	STRATA_METHOD("_message_new", MessageNew)
	int64_t MessageNew_Implementation(std::string_view Letter, std::string_view Defaults)
	{
		const Mail::FCame Came = Mail::FCame::From(Letter);
		const std::string Title(Mail::Trimmed(Came.Subject));
		Strata::FVals Vals = Env().Vals({{"name", Env().Hold(Title.empty() ? LOCTEXT("NoSubject", "(no subject)").ToString() : Title)}});
		const std::vector<std::string> Links = FieldsWith("->res.partner");
		const bool bHasContact = std::ranges::find(Links, "partner_id") != Links.end();
		const Mail::FDocument Given = Strata::ReadJson(Defaults.empty() ? "{}" : Defaults); // written by the app the address is for
		if (!Given.is_object())
		{
			throw Strata::FError("the alias's defaults are no JSON object");
		}
		for (const auto& [Field, Value] : Given.items())
		{
			const std::optional<int64_t> Number = Strata::WholeNumberIn(Value);
			if (!Number && !Value.is_string())
			{ // written by whoever set up the alias: a fault of the server's would hide what is wrong
				throw Strata::FError("the alias's default \"" + Field + "\" is neither a whole number nor a text");
			}
			Vals.Set(Field, Number ? Strata::FValue(*Number) : Strata::FValue(Env().Hold(Value.get<std::string>())));
		}
		const Strata::FRecordset Made = Strata::Base::Create(Env()[Model()], Vals);
		if (const st_id Contact = bHasContact && (Came.Partner != 0) ? Mail::ContactFor(Made, Came.Address) : 0)
		{ // chosen once the record's company is known; the record is new, so there is no change to note
			const Strata::FContextScope Quietly = Env().WithContext({{"tracking_disable", true}});
			Strata::Base::Write(Made, Env().Vals({{"partner_id", Strata::FValue::Ref(Contact)}}));
		}
		return Made.Id();
	}
	// The record is there and the letter (Mail::FCame) stands on it: the time to say thank you for it, say.
	STRATA_METHOD("_message_made", MessageMade)
	void MessageMade_Implementation(std::string_view /*unused*/) noexcept(false)
	{
	}
};

// An address that makes a record of each letter sent to it.
struct FMailAlias : Strata::TModel<FMailAlias>
{
	STRATA_MODEL_CLASS(FMailAlias)
	static constexpr auto _name = "mail.alias";
	static constexpr auto _description = "Email Address";
	static constexpr auto _order = "alias_name";
	static constexpr auto _rec_name = "alias_name";

	Strata::FChar AliasName = Char("alias_name").String("Address").Required().Help("Such as support@example.com. Its letters have to reach the mailbox Strata fetches from. Within two hours at most 100 letters from people nobody here knows go on records by themselves, over all addresses together; more wait under Emails to Sort.");
	Strata::FSelection AliasModel = Selection("alias_model", {}).ModelsWith("mail.alias.mixin").String("Makes a").Required();
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Required().DefaultFrom("_default_company").OnDelete(Strata::Cascade);
	Strata::FText AliasDefaults = Text("alias_defaults").Secret(); // values for the new records, as JSON: set by the app the address is for

	Strata::FConstraint OneEach = Unique("alias_unique", {"alias_name"}, "This address makes records already.");

	STRATA_METHOD("_default_company", DefaultCompany)
	Strata::FValue DefaultCompany_Implementation()
	{
		return Strata::FValue::Ref(Env().Company().Id());
	}
	STRATA_CONSTRAINS("_check_address", CheckAddress, "alias_name")
	void CheckAddress_Implementation()
	{
		for (const FMailAlias& Alias : *this)
		{
			if (!Mail::Wire::IsAddress(Alias.AliasName.Get()))
			{
				throw Strata::FError(LOCTEXT("NotWhole", "An address is written whole, such as support@example.com."));
			}
		}
	}
};

// Every letter that came in, once, whatever became of it. What was put on a record is read there; only what nobody could
// place is kept and read here, by those who sort it: so many letters, so much of them and for so long, and beyond that who
// wrote, about what, and why it is here (498).
struct FMailReceived : Strata::TModel<FMailReceived>
{
	STRATA_MODEL_CLASS(FMailReceived)
	static constexpr auto _name = "mail.received";
	static constexpr auto _description = "Received Email";
	static constexpr auto _order = "id desc";
	static constexpr auto _rec_name = "subject";

	Strata::FChar Subject = Char("subject").Readonly();
	Strata::FChar FromName = Char("from_name").String("Name").Readonly();
	Strata::FChar EmailFrom = Char("email_from").String("From").Readonly().Index();
	Strata::FChar EmailTo = Char("email_to").String("To").Readonly();
	Strata::FText Body = Text("body").String("Text").Readonly();
	Strata::FText Earlier = Text("earlier").Secret(); // what it quotes, which may be what was said on the record it answers
	Strata::FMany2many Enclosed = Files("attachment_ids").String("Files").Readonly().Copy(false);
	Strata::FSelection State = Selection("state", {{"unsorted", "To sort"}, {"placed", "Put on a record"}, {"returned", "Sent back"}, {"ignored", "Nothing to do"}, {"aside", "Put aside"}}).Required().Readonly().Index();
	Strata::FText Reason = Text("reason").String("Why it is here").Readonly();
	// A machine wrote it: what is made of it by hand answers it no more than what is made by itself (F52).
	Strata::FBoolean Automatic = Boolean("automatic").String("Written by a machine").Default(false).Readonly();
	Strata::FMany2one SorterId = Many2one("sorter_id", "res.users").String("Sorted by").Readonly().OnDelete(Strata::SetNull);
	// What the person who sorts it chooses.
	Strata::FReference TargetId = Reference("target_id", {}).ModelsWith("mail.thread").String("Put it on");
	Strata::FSelection NewKind = Selection("new_kind", {}).ModelsWith("mail.alias.mixin").String("Or make a new");

	Strata::FChar MessageRef = Char("message_ref").Index().Secret();
	// The record it was put on, or, until somebody has sorted it, the one it answers.
	Strata::FChar ResModel = Char("res_model").Secret();
	Strata::FInteger ResId = Integer("res_id").Secret();
	// What went wrong there, in words that may tell of that record.
	Strata::FText Refusal = Text("refusal").Secret();
	// The whole letter as it came, of one that is not shown whole and answers a record: it holds what the letter quotes.
	Strata::FMany2many WholeLetter = Files("whole_ids").Secret().Copy(false);
	// Those above, for one who may read that record. Everybody else is told no more than the reason.
	Strata::FReference MeantFor = Reference("meant_for", {}).ModelsWith("mail.thread").String("It answers").Compute("_compute_meant_for").Depends({"res_model", "res_id"});
	Strata::FText Problem = Text("problem").String("What went wrong").Compute("_compute_meant_for").Depends({"res_model", "res_id", "refusal"});
	// Of a letter that answers no record, for everybody who sorts.
	Strata::FText Quoted = Text("quoted").String("Earlier letters").Compute("_compute_meant_for").Depends({"res_model", "res_id", "earlier"});
	// Whose it is: the companies of the record it answers, or of the addresses it was sent to. None: nobody can say.
	Strata::FMany2many CompanyIds = Many2many("company_ids", "res.company").Relation("mail_received_company_rel", "received_id", "company_id").Secret();
	// How many bytes of it are kept here, its files with it; 0 when it is only noted that it came.
	Strata::FInteger KeptBytes = Integer("kept_bytes").Default(0).Index().Secret();
	// How many bytes a letter brought that went on a record by itself though nobody here knew its sender; 0 for every other.
	Strata::FInteger StrangerBytes = Integer("stranger_bytes").Default(0).Index().Secret();
	// The same of every letter that went on a record by itself, whoever wrote it.
	Strata::FInteger PlacedBytes = Integer("placed_bytes").Default(0).Secret();

	Strata::FRecordRule SortRule = Rule("mail_received_sort_rule", LOCTEXT("RuleToSort", "Only the letters nobody could place, and those the user sorted"), Strata::FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "unsorted"}} || Strata::FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "aside"}} || Strata::FDomain{{.Field = "sorter_id", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).Global();
	Strata::FRecordRule CompanyRule = Rule("mail_received_company_rule", LOCTEXT("RuleTrayCompany", "Letters meant for the companies the user works in, and those nobody can say whose they are"), Strata::FDomain{{.Field = "company_ids", .OperatorCode = ST_EQ, .Value = Strata::FValue()}} || Strata::FDomain{{.Field = "company_ids", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();

	STRATA_METHOD("_compute_meant_for", ComputeMeantFor)
	void ComputeMeantFor_Implementation();

	// Puts the letter on the record chosen, else on the one it answers, as a message there.
	STRATA_METHOD("action_place", Place)
	bool Place_Implementation();
	// Makes a record of it, of the kind chosen.
	STRATA_METHOD("action_make", Make)
	bool Make_Implementation();
	STRATA_METHOD("action_put_aside", PutAside)
	bool PutAside_Implementation();
	// Sends it back with a few words that say nobody reads it here.
	STRATA_METHOD("action_return", SendBack)
	bool SendBack_Implementation();
	// Clears the letters nobody sorted for a long time: first what they say, later the note that they came. Run once a day.
	STRATA_METHOD("_cron_clear", ClearOld)
	void ClearOld_Implementation();

	// Whether the user may read the record it answers. Not when it answers none.
	[[nodiscard]] bool MayReadMeant() const;
	// The letter as a record is told of it: with what it quotes only when the user may read that.
	[[nodiscard]] Mail::FCame Came() const;
	// Puts it on this record, with the files the user may see, and keeps only where it went.
	void PutOn(const Strata::FRecordset& Record);
	// Writes these values, and takes away what is kept of the letters beyond who wrote them and about what.
	void Empty(std::initializer_list<std::pair<std::string_view, Strata::FValue>> More) const;
	// Makes a record of it, in the company its address belongs to.
	[[nodiscard]] Strata::FRecordset MakeRecord(const std::string& Kind, const Mail::FCame& Letter, std::string_view Defaults) const;
	// Asks the one who sorts to choose, and that they may do so.
	void RequireSorting() const;
	// Writes the few words that go back to a stranger. False: there is no server to send them through.
	[[nodiscard]] bool QueueReturn() const;
};

// What a letter from outside leaves on the record it belongs to.
struct FMailThreadIn : Strata::TExtend<FMailThreadIn, FMailThread>
{
	STRATA_MODEL_CLASS(FMailThreadIn)
	// Adds a letter that came in (Mail::FCame) as a comment, with its files, and tells the followers. Gives its number.
	// What a machine wrote is told in the inbox alone: no letter of ours goes out for it, to which it would answer again (498).
	STRATA_METHOD("_message_receive", MessageReceive)
	int64_t MessageReceive_Implementation(std::string_view Letter, Strata::FValue Enclosed)
	{
		const Mail::FCame Came = Mail::FCame::From(Letter);
		const Strata::FEnv Root = Env().Sudo();
		const auto Link = [](st_id Id)
		{
			return Id ? Strata::FValue::Ref(Id) : Strata::FValue();
		};
		const Strata::FRecordset Message = Strata::Base::Create(Root[Model() + ".message"], Root.Vals({{"res_id", Strata::FValue::Ref(Id())},
		                                                                                               {"kind", Mail::Comment},
		                                                                                               {"body", Root.Hold(Came.Text)},
		                                                                                               {"earlier", Root.Hold(Came.Earlier)},
		                                                                                               {"email_from", Root.Hold(Came.Address)},
		                                                                                               {"from_name", Root.Hold(Came.Name)},
		                                                                                               {"by_email", true},
		                                                                                               {"partner_id", Link((Came.Partner != 0) ? Mail::ContactFor(Sudo(), Came.Address) : 0)}, // one its readers may see
		                                                                                               {"attachment_ids", Enclosed}}));
		const std::vector<st_id> Followers = Sudo().Related("message_follower_ids").Ids();
		const std::set<st_id> Told(Followers.begin(), Followers.end());
		Came.bAutomatic ? Mail::AddInboxEntries(Sudo(), Told, {}, "comment", Message.Id()) : Mail::PutInInboxes(Sudo(), Told, "comment", Message.Id());
		return Message.Id();
	}
};

#undef LOCTEXT_NAMESPACE
