// The chatter: comments, internal notes, the changes of a record's fields, its followers and the
// activities planned on it, for every model that takes the mixins "mail.thread" and
// "mail.activity.mixin" (_inherit = "mail.thread, mail.activity.mixin").
//
// Unlike Odoo, which keeps the messages of every record of every model in one table (mail.message,
// with the model's name and the record's number in two plain columns), each model here has tables of
// its own: project.task has project.task.message and project.task.activity, each row with a real
// link to its task (OwnTable() in Strata/Sdk.h). The database keeps the links true, the messages go
// with the record, no model's messages slow another's down, and who may read a message is simply who
// may read the record.
//
// What a person does goes through the methods here, so that nobody writes in another's name:
//   message_post(body, kind, mentions)   message_update(id, body, mentions)   message_delete(id)
//   message_subscribe()   message_unsubscribe()   mention_suggestions(text)
//   action_feedback(text) on an activity; mark_read(entry), mark_all_read(), inbox() and systray() on
//   mail.notification, for the two buttons in the top bar.
#pragma once
#include <Strata/BaseModels.h>

#include <algorithm>
#include <json.hpp>

#include <bit>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Strata/Sdk.h"

#define LOCTEXT_NAMESPACE "Mail"

namespace Mail
{
	using FDocument = nlohmann::json;

	// The value `Key` of `Given`, an object, as a `ValueType`, or `Default` where it is not there. One of another kind is
	// refused: the JSON library's own error would come out as a fault of the server's (314, found by the inventory).
	template <typename ValueType>
	ValueType ValueOf(const FDocument& Given, const char* Key, const ValueType& Default)
	{
		try
		{
			return Given.value(Key, Default);
		}
		catch (const nlohmann::json::exception&)
		{
			throw Strata::FError(std::string("\"") + Key + "\" is not of the kind it should be");
		}
	}

	// What a message is. Followers hear of a comment; a note is for whoever opens the record.
	inline constexpr std::string_view Comment = "comment", Note = "note", Change = "change", DoneKind = "done";

	// Whether the user may do this with all of these records, or with some of their model when there are none here. Asking
	// stores what still waits to be stored. When that fails (somebody saved the same record meanwhile, or a rule of the
	// database is broken) it is no answer to the question: it goes on to the caller, and the request is done again.
	inline bool May(const Strata::FRecordset& Records, Strata::EPerm Perm)
	{
		try
		{
			Records.CheckAccess(Perm);
			return true;
		}
		catch (const Strata::FAccessError&) // a record that is not there is refused in the same words
		{
			return false;
		}
	}

	// Whether the user may read any records of this recordset's model at all.
	inline bool MayReadSome(const Strata::FRecordset& Records)
	{
		return May(Records, Strata::EPerm::Read);
	}

	// Whether an installed app has this model.
	inline bool HasModel(const Strata::FEnv& Env, std::string_view Model)
	{
		return !Strata::Base::Search(Env.Sudo()["ir.model"], Strata::FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Model}}).IsEmpty();
	}

	// Whether the user may write every one of these records, by their rights and the rules: asked before anything of a
	// record is read for them with every right, so that how long a refusal takes tells nothing of a record (492).
	// speed: the base model asks the same again when it writes; one answer could serve both
	inline bool MayWriteAll(const Strata::FRecordset& Records)
	{
		return May(Records, Strata::EPerm::Write);
	}

	// Whether every one of these records is there and the user may read it.
	inline bool MayReadAll(const Strata::FRecordset& Records)
	{
		return MayReadSome(Records) && Records.Exists().Num() == Records.Num();
	}

	// Refuses when one of the records is not there for the user, in the same words either way.
	inline void RequireReadable(const Strata::FRecordset& Records)
	{
		if (!MayReadAll(Records))
		{
			throw Strata::FAccessError(LOCTEXT("OutOfReach", "This record does not exist, or you may not read it."));
		}
	}

	// A text without the spaces and line ends around it.
	inline std::string_view Trimmed(std::string_view Text)
	{
		constexpr std::string_view Blank = " \t\r\n";
		const size_t From = Text.find_first_not_of(Blank);
		return From == std::string_view::npos ? std::string_view() : Text.substr(From, Text.find_last_not_of(Blank) - From + 1);
	}

	// The beginning of a text for a list of many, whole letters of it with three dots where it was longer: a message may be 1 MB,
	// and the whole of it is read on its record.
	inline std::string Beginning(std::string_view Text)
	{
		constexpr size_t Most = 1000;
		if (Text.size() <= Most)
		{
			return std::string(Text);
		}
		size_t Length = Most;
		while (Length > 0 && (Strata::NumberCutTo<unsigned char>(Text.at(Length)) & 0xC0U) == 0x80U) // untested (without "Length > 0"): a text holds whole letters, of four bytes at the most
		{
			--Length;
		}
		return std::string(Text.substr(0, Length)) + "\xE2\x80\xA6";
	}

	// A text with `Sign` before it; nothing at all where the text is empty.
	inline std::string LedBy(std::string_view Sign, const std::string& Text)
	{
		return Text.empty() ? std::string() : std::string(Sign) + Text;
	}

	// The most a message holds, and what is said of one that holds more.
	inline constexpr size_t MostMessageBytes = size_t{1} << 20U;
	inline Strata::FLocText TooLongText()
	{
		return LOCTEXT("TooLong", "This message is too long: 1 MB at the most. Add a longer text as a file.");
	}

	// What stands behind the "@" of an address.
	inline std::string_view DomainOf(std::string_view Address)
	{
		return Address.substr(std::min(Address.rfind('@') + 1, Address.size()));
	}

	// A JSON list kept in a field; an empty one when there is none.
	inline FDocument ListIn(const Strata::FRecordset& Record, std::string_view Field)
	{
		FDocument const List = Strata::ReadJson(Record.Get(Field).AsStr());
		return List.is_array() ? List : FDocument::array();
	}

	// Of the people a message names (as their numbers and names), those `Shown` names, a part of its text: nobody sees the others there.
	inline FDocument NamedInPart(const Strata::FRecordset& Message, const std::string& Shown)
	{
		FDocument Kept = FDocument::array();
		for (FDocument& One : ListIn(Message, "mentions"))
		{
			if (Shown.find("@" + One.value("name", std::string())) != std::string::npos)
			{
				Kept.push_back(std::move(One));
			}
		}
		return Kept;
	}

	// A record as the web client reads a link: its number and its name.
	inline FDocument LinkAsNumberAndName(const Strata::FRecordset& Record)
	{
		return FDocument{{"id", Record.Id()}, {"name", std::string(Strata::Base::DisplayName(Record))}};
	}

	// An address without what stands from a "+" to the "@": whoever writes changes that at will, and it is one mailbox still.
	inline std::string WithoutTag(std::string_view Address)
	{
		const size_t At = std::min(Address.rfind('@'), Address.size());
		const size_t Plus = std::min(Address.substr(0, At).find('+'), At);
		return std::string(Address.substr(0, Plus)) + std::string(Address.substr(At));
	}

	// An address as the database is asked for it, whatever the case of its letters. A sign that means more than itself to
	// the database stands for itself alone: "jo_n" must not pass for a john the company once wrote to.
	inline std::string AsPattern(std::string_view Address)
	{
		std::string Pattern;
		for (const char One : Address)
		{
			if (One == '\\' || One == '%' || One == '_')
			{
				Pattern += '\\';
			}
			Pattern += One;
		}
		return Pattern;
	}

	// The first record of a model with this address, whatever the case of its letters.
	// speed: reads the whole table for every letter; an index on the address in small letters would end that
	// review: what follows when more than 50 records share an address, or the first of several counts as the sender
	inline Strata::FRecordset WithAddress(const Strata::FRecordset& Model, const char* Field, const std::string& Address, const Strata::FDomain& Among = {})
	{
		const std::string Pattern = AsPattern(Address);
		for (const Strata::FRecordset&& One : Strata::Base::Search(Model, (Among && Strata::FDomain{{.Field = Field, .OperatorCode = ST_EQ_ILIKE, .Value = Pattern}}).OrderBy("id").Limit(50)))
		{ // the database may take letters for the same that only look alike in small letters
			if (Strata::Ascii::Lower(Trimmed(One.Get(Field).AsStr())) == Strata::Ascii::Lower(Address))
			{
				return One;
			}
		}
		return Model;
	}

	// Whether letters to one of our users go to this address (Base's EmailInUse): that of their contact, or, while a new one
	// there waits to be confirmed, the one before it (754).
	inline bool IsColleague(const Strata::FEnv& Root, const std::string& Address)
	{
		const Strata::FDomain Waits{{.Field = "email_awaits_confirmation", .OperatorCode = ST_EQ, .Value = true}};
		const Strata::FDomain Counts{{.Field = "email_awaits_confirmation", .OperatorCode = ST_NE, .Value = true}};
		return !WithAddress(Root["res.users"], "email", Address, Counts).IsEmpty() || !WithAddress(Root["res.users"], "email_until_confirmed", Address, Waits).IsEmpty();
	}

	// The rows whose `Field` holds an address of the mailbox this one is of, whatever "+" stands before its "@" (S31).
	inline Strata::FDomain OfSameMailbox(const char* Field, std::string_view Address)
	{
		const std::string Own = WithoutTag(Address);
		const size_t At = Own.rfind('@');
		const Strata::FDomain Exactly{{.Field = Field, .OperatorCode = ST_EQ_ILIKE, .Value = AsPattern(Own)}};
		return At == std::string::npos ? Exactly // untested (always so): an address here has an "@"
		                               : Exactly || Strata::FDomain{{.Field = Field, .OperatorCode = ST_EQ_ILIKE, .Value = AsPattern(Own.substr(0, At)) + "+%" + AsPattern(Own.substr(At))}};
	}

	// Whether a message came by email: the fact kept on it, or, on one from before that was kept, that it has an address.
	inline bool CameByEmail(const Strata::FRecordset& Message)
	{
		return Message.Get("by_email").AsBool() || !Message.Get("email_from").AsStr().empty();
	}

	// Who wrote a message that came by email: the address it came from, and nothing else. The name a letter gives its
	// writer is anybody's to choose, a colleague's too, so it never stands for who wrote (497). Of one written here: the name it
	// went out under when it went by itself (the company's), else empty.
	inline std::string SenderNamed(const Strata::FRecordset& Message)
	{
		if (!CameByEmail(Message))
		{
			return std::string(Message.Get("from_name").AsStr());
		}
		const std::string_view Address = Message.Get("email_from").AsStr();
		return Address.empty() ? LOCTEXT("NoSenderAddress", "An email without a sender address").ToString() : Strata::FLocText::Format(LOCTEXT("ByEmailFrom", "{0} (by email)"), Address);
	}

	inline constexpr Strata::TMethod<std::string_view(std::string_view, int64_t, int64_t, std::string_view, Strata::FValue)> TellColleaguesKey{"_tell_colleagues"};
	// Tells those of `People` by email who chose that instead of the inbox (mail.mail's _tell_colleagues), and says who they are.
	// The person doing it is told only with `bDoerToo`.
	inline std::set<st_id> TellByEmail(const Strata::FRecordset& Record, std::set<st_id> People, std::string_view Reason, st_id Message, bool bDoerToo = false)
	{
		if (!bDoerToo)
		{
			People.erase(Record.Env().Uid());
		}
		const std::vector<st_id> Asked(People.begin(), People.end());
		// not fuzzed: written by TellColleagues
		return Asked.empty() ? People : FDocument::parse(TellColleaguesKey(Record.Env().Sudo()["mail.mail"], Record.Model(), Record.Id(), Message, Reason, Strata::FValue::Ids(Asked))).get<std::set<st_id>>();
	}

	// Writes the inbox entries (mail.notification) about one record: for each of `People`, but not for the person doing
	// it (without `bDoerToo`) nor for those who were `Written` to by email. By itself it sends nothing: what a machine wrote is told this way,
	// so that no letter of ours answers one (498).
	inline void AddInboxEntries(const Strata::FRecordset& Record, const std::set<st_id>& People, const std::set<st_id>& Written, std::string_view Reason, st_id Message, bool bDoerToo = false)
	{
		const Strata::FEnv Env = Record.Env();
		const std::string Model = Record.Model();
		std::vector<Strata::FVals> Rows;
		for (const st_id Uid : People)
		{
			if ((bDoerToo || Uid != Env.Uid()) && !Written.contains(Uid))
			{
				Rows.push_back(Env.Vals({{"user_id", Strata::FValue::Ref(Uid)},
				                         {"res_model", Model},
				                         {"res_id", Record.Id()},
				                         {"message_id", Message},
				                         {"reason", Reason},
				                         {"author_id", Strata::FValue::Ref(Env.Uid())}}));
			}
		}
		if (!Rows.empty()) // untested: spares a call that would make nothing
		{
			Env.Sudo()["mail.notification"].CreateMany(Rows);
		}
	}

	// Puts something in people's inboxes (mail.notification) about one record: to each of `People`, but
	// not to the person doing it unless `bDoerToo`. `Message` is the message it is about, 0 for none. Whether they may open
	// the record was asked before (NamedIn, AddFollowers); a follower could once, and an inbox shows
	// nothing of a record its owner cannot open any more. Who chose email is written to instead.
	inline void PutInInboxes(const Strata::FRecordset& Record, const std::set<st_id>& People, std::string_view Reason, st_id Message, bool bDoerToo = false)
	{
		AddInboxEntries(Record, People, TellByEmail(Record, People, Reason, Message, bDoerToo), Reason, Message, bDoerToo);
	}

	// A tracked value as it was at one moment, kept apart from the record: the write to come may
	// change what it points at.
	class FHeld
	{
		st_value Raw = Strata::Detail::NoValue();
		std::string Text{};
		std::vector<st_id> Ids{};
		FDocument Referred{}; // what a reference names, with the name it had

		// A number, a link, a day or a moment; a fraction by its bits, so that what did not change is the same.
		[[nodiscard]] int64_t WholeHeld() const
		{
			return Raw.type == ST_FLOAT ? std::bit_cast<int64_t>(Strata::Detail::FractionIn(Raw)) : Strata::Detail::WholeIn(Raw);
		}

	public:
		// One value that names no list and no reference: what a worked-out field held.
		explicit FHeld(const Strata::FValue& Value)
			: Raw(Value.Raw), Text(Value.IsText() ? Value.AsStr() : std::string_view())
		{
			if (Value.IsText())
			{
				Raw.type = Text.empty() ? ST_NULL : ST_STR;
			}
		}
		FHeld(const Strata::FRecordset& Record, const std::string& Field, bool bReference)
		{
			const Strata::FValue Value = Record.Get(Field);
			Raw = Value.Raw;
			if (Value.IsText())
			{
				Text = Value.AsStr();
				Raw.type = Text.empty() ? ST_NULL : ST_STR; // a text emptied and one never given are the same to a person
				if (bReference)
				{
					const Strata::FRecordset To = Record.Related(Field);
					Referred = To.IsEmpty() ? FDocument{{"id", 0}, {"name", ""}} : LinkAsNumberAndName(To);
				}
			}
			else if (Value.IsIds())
			{
				Ids = Record.Related(Field).Ids();
				std::ranges::stable_sort(Ids); // untested: lists come in order from storage; one worked out by code may not
			}
		}
		bool operator==(const FHeld& Other) const
		{
			if (Raw.type != Other.Raw.type || Text != Other.Text || Ids != Other.Ids)
			{
				return false;
			}
			const bool bApart = Raw.type == ST_NULL || Raw.type == ST_STR || Raw.type == ST_IDS; // compared already
			return bApart || WholeHeld() == Other.WholeHeld();
		}
		[[nodiscard]] bool IsLink() const noexcept
		{
			return Raw.type == ST_REF || Raw.type == ST_IDS;
		}
		// The value as the web client reads values: a linked record as its number and name, a moment
		// as text. `Linked` is an empty recordset of the model a link points at, under sudo.
		[[nodiscard]] FDocument Shown(const Strata::FRecordset& Linked) const
		{
			const auto Link = [&](st_id Id)
			{
				const Strata::FRecordset One = Linked.Browse({Id}).Exists();
				return One.IsEmpty() ? FDocument{{"id", Id}, {"name", ""}} : LinkAsNumberAndName(One);
			};
			const auto Links = [&]
			{
				FDocument List = FDocument::array();
				for (const st_id Id : Ids)
				{
					List.push_back(Link(Id));
				}
				return List;
			};
			const Strata::FValue Value(Raw);
			switch (Raw.type)
			{
				case ST_NULL:
					return nullptr;
				case ST_REF:
					return Link(Value.AsInt());
				case ST_IDS:
					return Links();
				case ST_BOOL:
					return Value.AsBool();
				case ST_FLOAT:
					return Value.AsFloat();
				case ST_DATE:
					return Value.AsDate().ToString();
				case ST_DATETIME:
					return Value.AsDatetime().ToString();
				case ST_STR:
					return Referred.is_null() ? FDocument(Text) : Referred;
				default:
					return Value.AsInt();
			}
		}
	};
} // namespace Mail

// What one message looks like. Abstract: each model with a chatter has a model of this shape, with
// `res_id` linking to the record. Only the methods of mail.thread write them (_by_code).
struct FMailMessage : Strata::TModel<FMailMessage>
{
	STRATA_MODEL_CLASS(FMailMessage)
	static constexpr auto _name = "mail.message";
	static constexpr auto _description = "Message";
	static constexpr auto _order = "id desc";
	static constexpr auto _rec_name = "body";
	static constexpr bool _abstract = true;
	static constexpr bool _by_code = true;
	static constexpr auto _about_field = "changed_field";
	static constexpr Strata::FInsidersOnly _insiders_only{"kind=note"}; // whoever is no colleague is not even told that there are notes

	Strata::FSelection Kind = Selection("kind", {{"comment", "Comment"}, {"note", "Note"}, {"change", "Change"}, {"done", "Activity done"}}).Required().Default("comment");
	Strata::FText Body = Text("body").String("Text");
	Strata::FMany2one AuthorId = Many2one("author_id", "res.users").String("Author");
	// Of one that came by email: who wrote it, as the letter says, which nobody has proved; and the letters it quotes.
	Strata::FChar FromName = Char("from_name").String("Sender");
	Strata::FChar EmailFrom = Char("email_from").String("From");
	// It came by email, which _message_receive alone says. Who wrote it is then the address and never the name (497), and
	// one without an address is still none of the system's own (532).
	Strata::FBoolean ByEmail = Boolean("by_email").String("Came by email").Default(false);
	Strata::FMany2one PartnerId = Many2one("partner_id", "res.partner").String("Contact").OnDelete(Strata::SetNull).Index();
	Strata::FText Earlier = Text("earlier").String("Earlier letters");
	// The people the text names, as they were written down: their numbers and names. It never leaves as it is.
	Strata::FJson LinkAsNumberAndName = Json("named").Secret();
	Strata::FJson Mentions = Json("mentions").Compute("_compute_mentions").Depends({"named"}).Help("The people the text names, of those the reader may see: their numbers and names.");
	Strata::FJson Activity = Json("activity").Help("Of an activity that was done: its type, icon, summary and what was said of it.");
	Strata::FDatetime EditedOn = Datetime("edited_on").String("Edited on");
	// The field of the record that a change is about. A change is written as one message for each
	// field, so that a reader is shown those about the fields they may see and no other
	// (_about_field; the owner, 2026-12-12: no line at all for a change of what the reader may not see).
	Strata::FChar ChangedField = Char("changed_field").String("Changed field");
	// What changed, as it was written, whoever may see it. It never leaves as it is.
	Strata::FJson Changes = Json("changes").Secret();
	Strata::FJson Tracking = Json("tracking").String("Changes").Compute("_compute_tracking").Depends({"changes", "changed_field", "res_id"}).Help("What changed: of each field the reader may see, its old and its new value.");

	// A person the reader may not see (of another company) is left out, as in any list of users.
	STRATA_METHOD("_compute_mentions", ComputeMentions)
	void ComputeMentions_Implementation()
	{
		std::vector<st_id> Ids;
		for (const FMailMessage& Message : *this)
		{
			for (const Mail::FDocument& One : Mail::ListIn(Message.Sudo(), "named"))
			{
				Ids.push_back(One.value("id", st_id{0}));
			}
		}
		const Strata::FRecordset People = Env().Sudo(false)["res.users"];
		const Strata::FRecordset Seen = Ids.empty() || !Mail::MayReadSome(People) ? People.Browse(nullptr, 0) : People.Browse(Ids).Exists();
		for (const FMailMessage& Message : *this)
		{
			Mail::FDocument Kept = Mail::FDocument::array();
			for (Mail::FDocument& One : Mail::ListIn(Message.Sudo(), "named"))
			{
				if (Seen.Contains(One.value("id", st_id{0})))
				{
					Kept.push_back(std::move(One));
				}
			}
			Message.Mentions = Env().Hold(Kept.dump());
		}
	}

	// A change is told in full to whoever may see the record and the field: the records it names
	// are named whether or not the reader may open them (the owner, 2026-12-12: "if it's a history
	// cross company, I think that should be shown", and for users as for everything else). A change
	// of a field the reader may not see is not theirs to read at all (_about_field).
	STRATA_METHOD("_compute_tracking", ComputeTracking)
	void ComputeTracking_Implementation()
	{
		const std::string Owner = Sudo().Related("res_id").Model();
		// Asked without sudo: a field kept for some roles is not named to anybody else.
		const std::vector<std::string> Seen = Env().Sudo(false)[Owner].FieldsWith("tracking");
		for (const FMailMessage& Message : *this)
		{
			Mail::FDocument Kept = Mail::FDocument::array();
			const std::string About(Message.ChangedField.Get());
			for (Mail::FDocument& One : Mail::ListIn(Message.Sudo(), "changes"))
			{
				if (!About.empty())
				{
					One["field"] = About; // as it is called now: it may have been renamed since the change was written down
				}
				// untested (always so): a message about a field the reader may not see is not theirs to read at all (_about_field); this is the second guard
				if (std::ranges::find(Seen, One.value("field", std::string())) != Seen.end())
				{
					Kept.push_back(One);
				}
			}
			Message.Tracking = Env().Hold(Kept.dump());
		}
	}
};

// class MailThread(models.AbstractModel):
//     _name = 'mail.thread'
struct FMailThread : Strata::TModel<FMailThread>
{
	STRATA_MODEL_CLASS(FMailThread)
	static constexpr auto _name = "mail.thread";
	static constexpr auto _description = "Chatter";
	static constexpr bool _abstract = true;

	Strata::FOne2many MessageIds = One2many("message_ids", "mail.message", "res_id").String("Messages").OwnTable();
	Strata::FMany2many MessageFollowerIds = Many2many("message_follower_ids", "res.users").Relation("%_follower_rel", "res_id", "user_id").String("Followers").Readonly().Copy(false).Aside();
	Strata::FMany2many AttachmentIds = Files("attachment_ids").String("Files").Copy(false);

	// Writes a comment ("comment") or an internal note ("note") on one record. Whoever may open the
	// record may. The people named in it are told, and for a comment its followers too; who writes a
	// comment follows the record from then on, as do the people named in it. Gives the message's id.
	STRATA_METHOD("message_post", MessagePost)
	int64_t MessagePost_Implementation(std::string_view Body, std::string_view Kind, Strata::FValue Mentions)
	{
		return Post(Body, Kind, Mentions, {});
	}

	// Changes the text of a comment or note one wrote oneself. Who is named in it for the first time is told.
	STRATA_METHOD("message_update", MessageUpdate)
	bool MessageUpdate_Implementation(int64_t MessageId, std::string_view Body, Strata::FValue Mentions)
	{
		const Strata::FRecordset Message = OwnMessage(MessageId);
		const std::string_view Text = Written(Body);
		const std::map<st_id, std::string> LinkAsNumberAndName = NamedIn(Text, Mentions);
		std::set<st_id> Told;
		for (const auto& [Uid, Name] : LinkAsNumberAndName)
		{
			Told.insert(Uid);
		}
		for (const Mail::FDocument& One : Mail::ListIn(Message, "named"))
		{
			Told.erase(One.value("id", st_id{0}));
		}
		Strata::Base::Write(Message, Env().Vals({{"body", Text}, {"named", MentionsText(LinkAsNumberAndName)}, {"edited_on", Strata::Now()}}));
		Mail::PutInInboxes(*this, WhoMayRead(Message, std::move(Told)), "mention", MessageId);
		return true;
	}

	// Takes back a comment or note one wrote oneself, for good; nobody's inbox points at it any more.
	STRATA_METHOD("message_delete", MessageDelete)
	bool MessageDelete_Implementation(int64_t MessageId)
	{
		Strata::Base::Unlink(OwnMessage(MessageId));
		Strata::Base::Unlink(Strata::Base::Search(Env().Sudo()["mail.notification"], Strata::FDomain{{.Field = "res_model", .OperatorCode = ST_EQ, .Value = Model()}, {.Field = "res_id", .OperatorCode = ST_EQ, .Value = Id()}, {.Field = "message_id", .OperatorCode = ST_EQ, .Value = MessageId}}));
		return true;
	}

	// Follows the records: their comments come to one's inbox. Whoever may open a record may follow it.
	STRATA_METHOD("message_subscribe", MessageSubscribe)
	bool MessageSubscribe_Implementation()
	{
		Mail::RequireReadable(*this);
		AddFollowers({Env().Uid()});
		return true;
	}
	STRATA_METHOD("message_unsubscribe", MessageUnsubscribe)
	bool MessageUnsubscribe_Implementation()
	{
		Mail::RequireReadable(*this);
		LinkFollowers(Strata::FValue::Unlink(Env()["res.users"].Browse({Env().Uid()})));
		return true;
	}

	// Whom a message on this record can name: the first eight users whose name has `Text` in it and
	// who may open the record, as a JSON list of {"id", "name"}. Someone who may not open it is not
	// offered, so nobody is told of a record they cannot see.
	STRATA_METHOD("mention_suggestions", MentionSuggestions)
	std::string MentionSuggestions_Implementation(std::string_view Text)
	{
		EnsureOne();
		Mail::RequireReadable(*this);
		constexpr size_t Most = 8;
		Mail::FDocument List = Mail::FDocument::array();
		const Strata::FDomain Wanted{{.Field = "name", .OperatorCode = ST_ILIKE, .Value = Text}, {.Field = "id", .OperatorCode = ST_GT, .Value = 1}};
		const std::optional<std::vector<st_id>> Readers = RolesThatRead();
		constexpr uint32_t Page = 100;
		for (uint32_t From = 0; List.size() < Most; From += Page)
		{
			const Strata::FRecordset People = Strata::Base::Search(Env()["res.users"], Strata::FDomain(Wanted).OrderBy("login").Offset(From).Limit(Page));
			const std::vector<st_id> Asked = People.Ids();
			// Who holds which role is not the user's to read.
			const Strata::FRecordset Able = Readers ? Strata::Base::Search(Env().Sudo()["res.users"], Strata::FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = Strata::FValue::Ids(Asked)}, {.Field = "group_ids", .OperatorCode = ST_IN, .Value = Strata::FValue::Ids(*Readers)}}) : People;
			for (uint32_t Index = 0; Index < People.Num() && List.size() < Most; ++Index)
			{
				if (Able.Contains(People.Id(Index)) && !AllowedFor(People.Id(Index)).IsEmpty())
				{
					List.push_back(Mail::FDocument{{"id", People.Id(Index)}, {"name", std::string(People[Index].Get("name").AsStr())}});
				}
			}
			if (People.Num() < Page)
			{
				break;
			}
		}
		return List.dump();
	}

	// Who makes a record follows it, and so does whoever it is given to (a field declared Assigns());
	// the latter are told. With "mail_create_nosubscribe" or "tracking_disable" in the context (a
	// large import, made-up records) nobody is.
	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals)
	{
		RefuseFollowers(Vals);
		Strata::FRecordset Made;
		if (IsSwitchedOffInContext("mail_create_nosubscribe"))
		{
			Made = Super(Vals);
			return Made;
		}
		bool bPlain = true;
		std::set<st_id> Given = GivenTo(Vals, bPlain);
		const st_id Maker = Env().Uid();
		if (!Vals.Has("message_follower_ids") && Maker != 1) // the system follows nothing
		{
			Vals.Set("message_follower_ids", Strata::FValue::Ids({Maker}));
		}
		Made = Super(Vals);
		if (!bPlain) // untested: always asking the record would only be slower
		{            // only the record itself says whom it was given to
			Given = PeopleOf(Made.Sudo(), Sudo().FieldsWith("assigns")).at(0);
		}
		Given.erase(Maker); // untested: without it the maker is asked after and linked once more, which only takes longer
		// Whether each of them can open the record is known only now that it is there.
		// speed: a second write of the followers for each record given to somebody else; one who
		// plainly can open it (no record rules on the model) could go in with the values.
		Given = Strata::Cast<FMailThread>(Made).AddFollowers(Given);
		Mail::PutInInboxes(Made, Given, "assigned", 0);
		return Made;
	}

	// Tells what a write changed: one message per record and field declared Tracking() that is now different, with
	// its old and its new value. What is worked out and stored is told by TellWorkedOut. Whoever a record is newly
	// given to follows it and is told.
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals)
	{
		RefuseFollowers(Vals);
		const Strata::FRecordset All = Sudo();
		// Whoever may not write them is refused by the base model before anything of a record is read here: a record out of
		// reach then takes as long to refuse as one that is not there (492).
		if (IsSwitchedOffInContext("tracking_disable") || !Mail::MayWriteAll(*this) || All.Exists().Num() != All.Num()) // the refusal of a record that is gone is the base model's, the same as of one out of reach
		{
			return Super(Vals);
		}
		std::vector<std::string> Tracked = All.FieldsWith("tracking");
		const std::vector<std::string> WorkedOut = All.FieldsWith("@tracking");
		std::erase_if(Tracked, [&](const std::string& Field)
		{ return std::ranges::find(WorkedOut, Field) != WorkedOut.end(); });
		std::vector<std::string> Assigning;
		for (const std::string& Field : All.FieldsWith("assigns"))
		{
			if (Vals.Has(Field)) // untested: looking at the others too would only be slower
			{
				Assigning.push_back(Field);
			}
		}
		const std::vector<std::vector<Mail::FHeld>> Before = Held(All, Tracked);
		const std::vector<std::set<st_id>> Had = PeopleOf(All, Assigning);
		const bool bDone = Super(Vals);
		const std::vector<std::vector<Mail::FHeld>> After = Held(All, Tracked);
		std::vector<Strata::FVals> Rows;
		for (uint32_t Index = 0; Index < All.Num(); ++Index)
		{
			for (size_t At = 0; At < Tracked.size(); ++At)
			{
				NoteIfChanged(Rows, All[Index], Tracked.at(At), Before.at(At).at(Index), After.at(At).at(Index));
			}
		}
		if (!Rows.empty()) // untested: spares a call that would make nothing
		{
			Messages().CreateMany(Rows);
		}
		const std::vector<std::set<st_id>> Have = PeopleOf(All, Assigning);
		for (uint32_t Index = 0; Index < All.Num(); ++Index)
		{
			std::set<st_id> New;
			std::ranges::set_difference(Have.at(Index), Had.at(Index), std::inserter(New, New.end()));
			if (!New.empty()) // untested (always so): nobody is then told of nothing
			{
				Mail::PutInInboxes((*this)[Index], Strata::Cast<FMailThread>((*this)[Index]).AddFollowers(New), "assigned", 0);
			}
		}
		return bDone;
	}

	// A worked-out field (an order's total) changes when something else does: told whoever wrote what it is worked out
	// from. As in Odoo, nothing is told of a record made in the same transaction: it only then comes to its first values.
	STRATA_AFTER_CHANGE("_tell_worked_out", TellWorkedOut, "@tracking")
	void TellWorkedOut_Implementation()
	{
		const Strata::FRecordset All = Sudo();
		if (IsSwitchedOffInContext("tracking_disable"))
		{
			return;
		}
		std::vector<Strata::FVals> Rows;
		for (uint32_t Index = 0; Index < All.Num(); ++Index)
		{
			for (const std::string& Field : All.FieldsWith("@tracking"))
			{
				if (!All[Index].IsMadeNow())
				{
					NoteIfChanged(Rows, All[Index], Field, Mail::FHeld(All[Index].Before(Field)), Mail::FHeld(All[Index].Get(Field)));
				}
			}
		}
		if (!Rows.empty()) // untested: spares a call that would make nothing
		{
			Messages().CreateMany(Rows);
		}
	}

	// The messages and activities go with the record by themselves; what inboxes hold of it goes here.
	STRATA_METHOD("unlink", OnUnlink)
	bool OnUnlink_Implementation(Strata::FSuper Super)
	{
		const std::vector<st_id> Gone = Ids();
		const std::string Of = Model();
		const bool bDone = Super();
		Strata::Base::Unlink(Strata::Base::Search(Env().Sudo()["mail.notification"], Strata::FDomain{{.Field = "res_model", .OperatorCode = ST_EQ, .Value = Of}, {.Field = "res_id", .OperatorCode = ST_IN, .Value = Strata::FValue::Ids(Gone)}}));
		return bDone;
	}

	// Adds a message by the user to this one record, under sudo: the callers have checked.
	Strata::FRecordset AddMessage(std::initializer_list<std::pair<std::string_view, Strata::FValue>> Values) const
	{
		Strata::FVals Vals = Env().Vals(Values);
		Vals.Set("res_id", Strata::FValue::Ref(Id()));
		Vals.Set("author_id", Author());
		return Strata::Base::Create(Messages(), Vals);
	}

protected: // for what MailWrite.h adds
	// message_post, with files added before by the same person.
	int64_t Post(std::string_view Body, std::string_view Kind, const Strata::FValue& Mentions, const std::vector<st_id>& Attached)
	{
		EnsureOne();
		Mail::RequireReadable(*this);
		if (Kind != Mail::Comment && Kind != Mail::Note)
		{
			throw Strata::FError(R"(a message is a "comment" or a "note")");
		}
		if (Kind == Mail::Note && !IsInsider())
		{
			throw Strata::FAccessError(LOCTEXT("NotesInside", "Notes are written by people of the company alone."));
		}
		const std::string_view Text = Written(Body, !Attached.empty());
		const std::map<st_id, std::string> LinkAsNumberAndName = NamedIn(Text, Mentions);
		const Strata::FRecordset Message = AddMessage({{"kind", Kind}, {"body", Text}, {"named", MentionsText(LinkAsNumberAndName)}, {"attachment_ids", Strata::FValue::Ids(Attached)}});
		std::set<st_id> Told;
		for (const auto& [Uid, Name] : LinkAsNumberAndName)
		{
			Told.insert(Uid);
		}
		Told = WhoMayRead(Message, std::move(Told));
		Mail::PutInInboxes(*this, Told, "mention", Message.Id());
		if (Kind == Mail::Comment)
		{
			std::set<st_id> Others;
			for (const st_id Follower : Sudo().Related("message_follower_ids").Ids())
			{
				if (!Told.contains(Follower))
				{
					Others.insert(Follower);
				}
			}
			Mail::PutInInboxes(*this, Others, "comment", Message.Id());
			Told.insert(Env().Uid());
			AddFollowers(Told);
		}
		return Message.Id();
	}

	// The text of a message as it is kept. `bMayBeEmpty`: files go with it, which say enough.
	static std::string_view Written(std::string_view Body, bool bMayBeEmpty = false)
	{
		const std::string_view Text = Mail::Trimmed(Body);
		if (Text.empty() && !bMayBeEmpty)
		{
			throw Strata::FError(LOCTEXT("Empty", "There is nothing in the message yet."));
		}
		if (Text.size() > Mail::MostMessageBytes)
		{
			throw Strata::FError(Mail::TooLongText());
		}
		return Text;
	}

	// The value of each field, for each record: Held[field][record].
	static std::vector<std::vector<Mail::FHeld>> Held(const Strata::FRecordset& Records, const std::vector<std::string>& Fields)
	{
		std::vector<std::vector<Mail::FHeld>> Out(Fields.size());
		const std::vector<std::string> References = Records.FieldsWith("reference");
		for (size_t At = 0; At < Fields.size(); ++At)
		{
			const bool bReference = std::ranges::find(References, Fields.at(At)) != References.end();
			for (uint32_t Index = 0; Index < Records.Num(); ++Index)
			{
				Out.at(At).emplace_back(Records[Index], Fields.at(At), bReference);
			}
		}
		return Out;
	}

	// The people the fields name on each record.
	static std::vector<std::set<st_id>> PeopleOf(const Strata::FRecordset& Records, const std::vector<std::string>& Fields)
	{
		std::vector<std::set<st_id>> Out(Records.Num());
		for (const std::string& Field : Fields)
		{
			for (uint32_t Index = 0; Index < Records.Num(); ++Index)
			{
				const std::vector<st_id> People = Records[Index].Related(Field).Ids();
				Out.at(Index).insert(People.begin(), People.end());
			}
		}
		return Out;
	}
	// Who follows a record is changed by message_subscribe and message_unsubscribe, each for oneself
	// alone; nobody signs another up by writing the list.
	void RefuseFollowers(const Strata::FVals& Vals) const
	{
		if (Vals.Has("message_follower_ids") && !Env().IsSudo())
		{
			throw Strata::FAccessError(LOCTEXT("OwnFollowing", "Followers are not written: each person follows or stops following a record themselves."));
		}
	}
	// The roles that let a user read this model at all; none: every user may. Which of those users may
	// read this record is then asked one by one, and that is asking much.
	[[nodiscard]] std::optional<std::vector<st_id>> RolesThatRead() const
	{
		const Strata::FEnv Root = Env().Sudo();
		const Strata::FRecordset Rights = Strata::Base::Search(Root["ir.model.access"], Strata::FDomain{{.Field = "model_id.model", .OperatorCode = ST_EQ, .Value = Model()}, {.Field = "perm_read", .OperatorCode = ST_EQ, .Value = true}, {.Field = "mode", .OperatorCode = ST_EQ, .Value = "allow"}});
		std::set<st_id> Roles;
		for (uint32_t Index = 0; Index < Rights.Num(); ++Index)
		{
			if (Rights[Index].Get("group_id").IsNull()) // untested (always so): every record is then asked one by one, which is only slower
			{
				return std::nullopt;
			}
			Roles.insert(Rights[Index].Get("group_id").AsInt());
		}
		for (size_t Known = 0; Known != Roles.size();)
		{ // and the roles built on those
			Known = Roles.size();
			const std::vector<st_id> Found(Roles.begin(), Roles.end());
			const std::vector<st_id> Above = Strata::Base::Search(Root["res.groups"], Strata::FDomain{{.Field = "implied_ids", .OperatorCode = ST_IN, .Value = Strata::FValue::Ids(Found)}}).Ids();
			Roles.insert(Above.begin(), Above.end());
		}
		return std::vector<st_id>(Roles.begin(), Roles.end());
	}

	// The people the fields declared Assigns() name in the values of a new record. `bPlain` is off when
	// the values do not say it plainly: a list of commands, or a default from the context.
	std::set<st_id> GivenTo(const Strata::FVals& Vals, bool& bPlain) const
	{
		std::set<st_id> Out;
		for (const std::string& Field : Sudo().FieldsWith("assigns"))
		{
			const Strata::FValue Value = Vals.Get(Field);
			const bool bKnown = Value.IsNull() || Value.IsIds() || Value.Raw.type == ST_REF || Value.Raw.type == ST_INT; // untested: asking the record instead is only slower
			bPlain = bPlain && bKnown && (Vals.Has(Field) || Env().Context("default_" + Field).IsNull());                // untested (never so; without "Vals.Has(Field)"; without "Env().Context): asking the record instead is only slower
			for (uint32_t Index = 0; Index < Value.Count(); ++Index)
			{
				Out.insert(Value.IdAt(Index));
			}
			if (Value.AsInt() > 0) // untested: there is no user of the number 0, and AddFollowers leaves out what is none
			{
				Out.insert(Value.AsInt());
			}
		}
		return Out;
	}

	// Adds the message that tells of a field's new value, where it is one.
	void NoteIfChanged(std::vector<Strata::FVals>& Rows, const Strata::FRecordset& Record, const std::string& Field, const Mail::FHeld& Before, const Mail::FHeld& After) const
	{
		if (Before == After)
		{
			return;
		}
		const bool bLink = Before.IsLink() || After.IsLink(); // one of them may be empty
		const Strata::FRecordset Linked = bLink ? Record.Related(Field).Browse(nullptr, 0) : Strata::FRecordset();
		const Mail::FDocument Changed = Mail::FDocument::array({Mail::FDocument{{"field", Field}, {"old", Before.Shown(Linked)}, {"new", After.Shown(Linked)}}});
		Rows.push_back(Env().Vals({{"res_id", Strata::FValue::Ref(Record.Id())}, {"kind", Mail::Change}, {"author_id", Author()}, {"changed_field", Field}, {"changes", Env().Hold(Changed.dump())}}));
	}

	[[nodiscard]] bool IsSwitchedOffInContext(std::string_view Key) const
	{
		return Env().Context(Key).AsBool() || Env().Context("tracking_disable").AsBool();
	}
	[[nodiscard]] Strata::FValue Author() const
	{
		return Env().Uid() > 0 ? Strata::FValue::Ref(Env().Uid()) : Strata::FValue();
	}
	[[nodiscard]] Strata::FRecordset Messages() const
	{
		return Env().Sudo()[Model() + ".message"];
	}
	// Whether the user is one of the company's own people, whom notes are for (FMailMessage::_insiders_only).
	[[nodiscard]] bool IsInsider() const
	{
		return Env().IsSudo() || Env().HasGroup("base.group_user");
	}
	// Those of `People` who may read the message: a note tells nobody outside that it is there, nor sends it to them.
	static std::set<st_id> WhoMayRead(const Strata::FRecordset& Message, std::set<st_id> People)
	{
		if (Message.Get("kind").AsStr() == Mail::Note) // untested (always so): of a comment they were asked already, by the record it is on
		{
			std::erase_if(People, [&](st_id Uid)
			{ return Message.AllowedFor(Uid).IsEmpty(); });
		}
		return People;
	}
	// One's own comment or note on this record; anything else is refused as if it were not there.
	Strata::FRecordset OwnMessage(int64_t MessageId) const
	{
		EnsureOne();
		Mail::RequireReadable(*this);
		const Strata::FRecordset Message = Strata::Base::Search(Messages(), Strata::FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = MessageId}, {.Field = "res_id", .OperatorCode = ST_EQ, .Value = Id()}, {.Field = "author_id", .OperatorCode = ST_EQ, .Value = Env().Uid()}} &&
		                                                                        (Strata::FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = Mail::Comment}} || Strata::FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = Mail::Note}}));
		if (Message.IsEmpty() || (Message.Get("kind").AsStr() == Mail::Note && !IsInsider()))
		{
			throw Strata::FAccessError(LOCTEXT("NotYours", "Only a comment or a note you wrote yourself can be changed."));
		}
		return Message;
	}

	void LinkFollowers(const Strata::FValue& Links) const
	{
		const auto Silent = Env().WithContext({{"tracking_disable", true}});
		Strata::Base::Write(Sudo(), Env().Vals({{"message_follower_ids", Links}}));
	}
	// Makes followers of those of `People` who can open the record, and says who they are: nobody
	// follows, or is told of, a record that is not theirs to see.
	std::set<st_id> AddFollowers(const std::set<st_id>& People) const
	{
		std::vector<st_id> Real;
		std::ranges::copy_if(People, std::back_inserter(Real), [&](st_id Uid)
		{ return !AllowedFor(Uid).IsEmpty(); }); // the system user opens nothing as a user would, and so follows nothing
		if (!Real.empty())                       // untested (always so): nobody is then added
		{
			LinkFollowers(Strata::FValue::Link(Env()["res.users"].Browse(Real)));
		}
		std::set<st_id> Followers(Real.begin(), Real.end());
		return Followers;
	}

	// The people a message names, by number: those given that its text really names ("@Eva") and who
	// may open the record. A name that is not in the text tells nobody.
	[[nodiscard]] std::map<st_id, std::string> NamedIn(std::string_view Text, const Strata::FValue& Mentions) const
	{
		std::map<st_id, std::string> Out;
		for (uint32_t Index = 0; Index < Mentions.Count(); ++Index)
		{
			const Strata::FRecordset Person = Env()["res.users"].Browse({Mentions.IdAt(Index)}).Exists();
			const std::string Name = Person.IsEmpty() ? std::string() : std::string(Person.Get("name").AsStr());
			// untested (without "!Name.empty()"): a person has a name, and one who is not there may open nothing
			if (!Name.empty() && Strata::HasPart(Text, "@" + Name) && !AllowedFor(Person.Id()).IsEmpty())
			{
				Out[Person.Id()] = Name;
			}
		}
		return Out;
	}
	[[nodiscard]] std::string_view MentionsText(const std::map<st_id, std::string>& LinkAsNumberAndName) const
	{
		Mail::FDocument List = Mail::FDocument::array();
		for (const auto& [Uid, Name] : LinkAsNumberAndName)
		{
			List.push_back(Mail::FDocument{{"id", Uid}, {"name", Name}});
		}
		return Env().Hold(List.dump());
	}
};

// class MailActivityType(models.Model):
//     _name = 'mail.activity.type'
struct FMailActivityType : Strata::TModel<FMailActivityType>
{
	STRATA_MODEL_CLASS(FMailActivityType)
	static constexpr auto _name = "mail.activity.type";
	static constexpr auto _description = "Activity Type";
	static constexpr auto _order = "sequence, id";

	Strata::FChar Name = Char("name").Required();
	Strata::FSelection Icon = Selection("icon", {{"call", "Phone"}, {"meeting", "People"}, {"todo", "Tick"}, {"document", "Document"}, {"star", "Star"}}).Required().Default("todo");
	Strata::FInteger Sequence = Integer("sequence").Default(10);
	Strata::FInteger DelayCount = Integer("delay_count").String("Schedule").Default(0).Help("How many days ahead such an activity is planned unless somebody says otherwise.");
	Strata::FBoolean Active = Boolean("active").Default(true);
};

// What one planned activity looks like. Abstract, as mail.message is. Whoever may open the record
// sees its activities, and whoever may change the record plans them and ticks them off.
struct FMailActivity : Strata::TModel<FMailActivity>
{
	STRATA_MODEL_CLASS(FMailActivity)
	static constexpr auto _name = "mail.activity";
	static constexpr auto _description = "Activity";
	static constexpr auto _order = "date_deadline, id";
	static constexpr auto _rec_name = "summary";
	static constexpr bool _abstract = true;

	Strata::FMany2one ActivityTypeId = Many2one("activity_type_id", "mail.activity.type").String("Activity Type").Required().DefaultFrom("_default_activity_type");
	Strata::FChar Summary = Char("summary");
	Strata::FText Note = Text("note");
	Strata::FDate DateDeadline = Date("date_deadline").String("Due Date").Required().DefaultFrom("_default_today").Index();
	Strata::FMany2one UserId = Many2one("user_id", "res.users").String("Assigned to").Required().DefaultFrom("_default_user").OnDelete(Strata::Cascade).Index();

	STRATA_METHOD("_default_activity_type", DefaultActivityType)
	Strata::FValue DefaultActivityType_Implementation()
	{
		const Strata::FRecordset First = Strata::Base::Search(Env()["mail.activity.type"], Strata::FDomain().Limit(1));
		return First.IsEmpty() ? Strata::FValue() : Strata::FValue::Ref(First.Id());
	}
	STRATA_METHOD("_default_user", DefaultUser)
	Strata::FValue DefaultUser_Implementation()
	{
		return Strata::FValue::Ref(Env().Uid());
	}

	// Odoo's _check_access_assignation: nobody is given something to do on a record they cannot open.
	STRATA_CONSTRAINS("_check_assigned", CheckAssigned, "user_id", "res_id")
	void CheckAssigned_Implementation()
	{
		for (const FMailActivity& Activity : *this)
		{
			const Strata::FRecordset Person = Activity.Sudo().Related("user_id");
			if (Person.Id() != Env().Uid() && Activity.Sudo().Related("res_id").AllowedFor(Person.Id()).IsEmpty())
			{
				throw Strata::FError(Strata::FLocText::Format(LOCTEXT("CannotOpen", "{0} cannot open this record, so the activity cannot be given to them."), Person.Get("name").AsStr()));
			}
		}
	}

	// Ticks activities off: each leaves a message on its record that says what was done, with
	// `Feedback` if there is any, and is gone.
	STRATA_METHOD("action_feedback", ActionFeedback)
	bool ActionFeedback_Implementation(std::string_view Feedback)
	{
		Mail::RequireReadable(*this);
		const std::string Said(Mail::Trimmed(Feedback));
		for (const FMailActivity& Activity : *this)
		{
			const Strata::FRecordset Type = Activity.Sudo().Related("activity_type_id");
			const std::string What(Type.Get("name").AsStr());
			const std::string About(Activity.Get("summary").AsStr());
			const Mail::FDocument Done{{"type", What}, {"icon", std::string(Type.Get("icon").AsStr())}, {"summary", About}, {"feedback", Said}};
			const std::string Body = What + Mail::LedBy(": ", About) + Mail::LedBy("\n", Said);
			const std::string AsJson = Done.dump();
			Strata::Cast<FMailThread>(Activity.Related("res_id")).AddMessage({{"kind", Mail::DoneKind}, {"body", Body}, {"activity", AsJson}});
		}
		return Unlink(); // in the user's own name: refused, and nothing said, unless they may change the record
	}
};

// class MailActivityMixin(models.AbstractModel):
//     _name = 'mail.activity.mixin'
struct FMailActivityMixin : Strata::TModel<FMailActivityMixin>
{
	STRATA_MODEL_CLASS(FMailActivityMixin)
	static constexpr auto _name = "mail.activity.mixin";
	static constexpr auto _description = "Activities";
	static constexpr bool _abstract = true;

	Strata::FOne2many ActivityIds = One2many("activity_ids", "mail.activity", "res_id").String("Activities").OwnTable();
	// The next thing to do, for lists and boards.
	Strata::FDate ActivityDateDeadline = Date("activity_date_deadline").String("Next Activity").Compute("_compute_next_activity").Depends({"activity_ids.date_deadline"});

	STRATA_METHOD("_compute_next_activity", ComputeNextActivity)
	void ComputeNextActivity_Implementation()
	{
		for (const FMailActivityMixin& Record : *this)
		{
			const Strata::FRecordset Planned = Record.Related("activity_ids");
			Strata::FValue Soonest;
			for (uint32_t Index = 0; Index < Planned.Num(); ++Index)
			{
				const Strata::FValue Due = Planned[Index].Get("date_deadline");
				Soonest = Soonest.IsNull() || Due.AsDate() < Soonest.AsDate() ? Due : Soonest;
			}
			Record.Set("activity_date_deadline", Soonest);
		}
	}
};

// One entry of a person's inbox: somebody named them, wrote on a record they follow, or gave them a
// record. It holds no text: what is shown is read from the record when the person looks, so one who
// may no longer open the record sees nothing of it, not even that there was something.
struct FMailNotification : Strata::TModel<FMailNotification>
{
	STRATA_MODEL_CLASS(FMailNotification)
	static constexpr auto _name = "mail.notification";
	static constexpr auto _description = "Notification";
	static constexpr auto _order = "id desc";
	static constexpr bool _by_code = true;

	Strata::FMany2one UserId = Many2one("user_id", "res.users").String("User").Required().OnDelete(Strata::Cascade).Index();
	Strata::FChar ResModel = Char("res_model").String("Model").Required();
	Strata::FInteger ResId = Integer("res_id").String("Record").Required().Index();
	Strata::FInteger MessageId = Integer("message_id").String("Message");
	Strata::FSelection Reason = Selection("reason", {{"mention", "Mentioned"}, {"comment", "Comment"}, {"assigned", "Assigned"}, {"undelivered", "Email not delivered"}, {"returned", "Email reported as not delivered"}, {"to_sort", "Email to sort"}, {"notice", "Notice to the operator"}}).Required();
	Strata::FMany2one AuthorId = Many2one("author_id", "res.users").String("Author");
	Strata::FBoolean IsRead = Boolean("is_read").String("Read").Default(false);

	// Not even one's own entries are read as records: those about a record one has lost would say that
	// it is there. inbox() and systray() read them under sudo, and leave those out.
	Strata::FRecordRule NoneRule = Rule("mail_notification_none_rule", LOCTEXT("RuleNone", "An inbox is asked for, its entries are not read one by one"), Strata::FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = 0}}).Global();

	STRATA_METHOD("mark_read", MarkRead)
	// Asked of the model, with the entry as an argument: no request names an entry as a record, as nobody may read one (491).
	bool MarkRead_Implementation(int64_t Entry)
	{
		// An entry about a record the person can no longer open is not in the inbox they are shown: not theirs to mark either.
		const Strata::FRecordset Own = OwnInboxEntries(Strata::FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = Entry}});
		if (EntriesStillReadable(Own).empty())
		{
			throw Strata::FAccessError(LOCTEXT("NotYourEntry", "That is not in your inbox."));
		}
		return Strata::Base::Write(Own, Env().Vals({{"is_read", true}}));
	}
	STRATA_METHOD("mark_all_read", MarkAllRead)
	bool MarkAllRead_Implementation()
	{
		return Strata::Base::Write(OwnInboxEntries(Strata::FDomain{{.Field = "is_read", .OperatorCode = ST_EQ, .Value = false}}), Env().Vals({{"is_read", true}}));
	}

	// The newest entries of one's inbox, up to 50, older than the entry `Before` (0: from the newest),
	// as JSON: {"entries": [{"id", "reason", "read", "date", "author", "model", "res_id", "record",
	// "body", "mentions"}], "more"}: of a long text its beginning, and of those it names the ones named there.
	STRATA_METHOD("inbox", Inbox)
	std::string Inbox_Implementation(bool bUnread, int64_t Before)
	{
		constexpr size_t Page = 50;
		Mail::FDocument List = Mail::FDocument::array();
		std::vector<FEntry> Found = NewestToShow(bUnread, Page + 1, Before); // one more than is shown: whether there are more
		const bool bMore = Found.size() > Page;
		Found.resize(std::min(Found.size(), Page));
		for (const FEntry& Entry : Found)
		{
			const Strata::FRecordset Author = Entry.Row.Sudo().Related("author_id");
			const bool bText = !Entry.Message.IsEmpty();
			const std::string Sender = bText ? Mail::SenderNamed(Entry.Message) : std::string();
			const std::string Body = bText ? Mail::Beginning(Entry.Message.Get("body").AsStr()) : std::string();
			List.push_back(Mail::FDocument{{"id", Entry.Row.Id()},
			                               {"reason", std::string(Entry.Row.Get("reason").AsStr())},
			                               {"read", Entry.Row.Get("is_read").AsBool()},
			                               {"date", Entry.Row.Get("create_date").AsDatetime().ToString()},
			                               {"author", Mail::Beginning(!Sender.empty() || Author.IsEmpty() ? std::string_view(Sender) : Author.Get("name").AsStr())},
			                               {"model", Entry.Record.Model()},
			                               {"res_id", Entry.Record.Id()},
			                               {"record", Mail::Beginning(Strata::Base::DisplayName(Entry.Record))},
			                               {"body", Body},
			                               {"mentions", bText ? Mail::NamedInPart(Entry.Message, Body) : Mail::FDocument::array()}});
		}
		return Mail::FDocument{{"entries", std::move(List)}, {"more", bMore}}.dump();
	}

	// What the two buttons in the top bar show: how much is unread (at most 100 are counted), and
	// what one has to do, the soonest first. `Today` is the day on the person's own clock:
	// {"unread", "late", "today", "planned", "activities": [{"model", "id", "res_id", "record", "type", "icon", "summary", "date"}]}.
	STRATA_METHOD("systray", Systray)
	std::string Systray_Implementation(std::string_view Today)
	{
		Strata::FDateValue Day;
		if (!Strata::FDateValue::Parse(Today, Day))
		{
			throw Strata::FError("systray() takes the day it is, like \"2026-12-31\"");
		}
		constexpr uint32_t Most = 100;
		constexpr uint32_t Listed = 40;
		const size_t Unread = std::min<size_t>(NewestToShow(true, Most).size(), Most);
		int64_t Late = 0;
		int64_t Due = 0;
		int64_t Planned = 0;
		std::vector<std::pair<int64_t, Mail::FDocument>> Found;
		// speed: a few questions for every model with activities, at each look; one union over their
		// tables, or a count kept for each user, would be a single one.
		for (const std::string& Model : ModelsWithActivities())
		{
			if (!Mail::MayReadSome(Env()[Model]))
			{
				continue;
			}
			const Strata::FRecordset Activities = Env()[Model + ".activity"];
			const Strata::FDomain Own{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = Env().Uid()}};
			const int64_t All = Strata::Base::SearchCount(Activities, Own);
			if (All == 0) // untested (never so): nothing is then counted, only slower
			{
				continue; // untested: as above
			}
			const int64_t Before = Strata::Base::SearchCount(Activities, Own && Strata::FDomain{{.Field = "date_deadline", .OperatorCode = ST_LT, .Value = Day}});
			const int64_t On = Strata::Base::SearchCount(Activities, Own && Strata::FDomain{{.Field = "date_deadline", .OperatorCode = ST_EQ, .Value = Day}});
			Late += Before;
			Due += On;
			Planned += All - Before - On;
			const Strata::FRecordset First = Strata::Base::Search(Activities, Strata::FDomain(Own).Limit(Listed));
			for (uint32_t Index = 0; Index < First.Num(); ++Index)
			{
				const Strata::FRecordset One = First[Index];
				const Strata::FRecordset Type = One.Sudo().Related("activity_type_id");
				const Strata::FRecordset Record = One.Related("res_id");
				const Strata::FDateValue DueDate = One.Get("date_deadline").AsDate();
				Found.emplace_back(DueDate.Days, Mail::FDocument{{"model", Model},
				                                                 {"id", One.Id()},
				                                                 {"res_id", Record.Id()},
				                                                 {"record", Mail::Beginning(Strata::Base::DisplayName(Record))},
				                                                 {"type", Mail::Beginning(Type.Get("name").AsStr())},
				                                                 {"icon", std::string(Type.Get("icon").AsStr())},
				                                                 {"summary", Mail::Beginning(One.Get("summary").AsStr())},
				                                                 {"date", DueDate.ToString()}});
			}
		}
		// By the first of each pair, with std::less: no order of our own is written, so none can be wrong (problem 259).
		std::ranges::stable_sort(Found, std::less<>(), &std::ranges::range_value_t<decltype(Found)>::first);
		Mail::FDocument List = Mail::FDocument::array();
		for (size_t Index = 0; Index < Found.size() && Index < Listed; ++Index)
		{
			List.push_back(std::move(Found.at(Index).second));
		}
		return Mail::FDocument{{"unread", Unread}, {"late", Late}, {"today", Due}, {"planned", Planned}, {"activities", std::move(List)}}.dump();
	}

private:
	struct FEntry
	{
		Strata::FRecordset Row{}, Record{}, Message{};
	};
	// One's own entries, the newest first, under sudo (see NoneRule): the user's own by condition.
	[[nodiscard]] Strata::FRecordset OwnInboxEntries(const Strata::FDomain& Conditions, uint32_t Limit = 0) const
	{
		return Strata::Base::Search(Env().Sudo()["mail.notification"], (Conditions && Strata::FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = Env().Uid()}}).Limit(Limit));
	}
	// The newest of them that can be shown, at least `Most` if there are as many, older than `Before` if given. Those that cannot are
	// passed over, up to some thousands: an inbox full of nothing else counts as empty.
	[[nodiscard]] std::vector<FEntry> NewestToShow(bool bUnread, size_t Most, int64_t Before = 0) const
	{
		constexpr uint32_t Page = 100;
		std::vector<FEntry> Out;
		for (int Round = 0; Round < 50 && Out.size() < Most; ++Round)
		{
			Strata::FDomain Wanted = bUnread ? Strata::FDomain{{.Field = "is_read", .OperatorCode = ST_EQ, .Value = false}} : Strata::FDomain();
			if (Before > 0)
			{
				Wanted = Wanted && Strata::FDomain{{.Field = "id", .OperatorCode = ST_LT, .Value = Before}};
			}
			const Strata::FRecordset Rows = OwnInboxEntries(Wanted, Page);
			for (const FEntry& Entry : EntriesStillReadable(Rows))
			{
				Out.push_back(Entry);
			}
			if (Rows.Num() < Page)
			{
				break;
			}
			Before = Rows.Id(Page - 1);
		}
		return Out;
	}
	// Those of them whose record is there and may be read, and the message they are about too, in the same order.
	[[nodiscard]] std::vector<FEntry> EntriesStillReadable(const Strata::FRecordset& Rows) const
	{
		std::map<std::string, std::vector<st_id>> Wanted;
		for (uint32_t Index = 0; Index < Rows.Num(); ++Index)
		{
			Wanted[std::string(Rows[Index].Get("res_model").AsStr())].push_back(Rows[Index].Get("res_id").AsInt());
		}
		std::map<std::string, Strata::FRecordset> Known;
		for (const auto& [Model, Ids] : Wanted)
		{ // a model whose app is gone, or that the person may no longer read, has nothing to show
			if (Mail::HasModel(Env(), Model) && Mail::MayReadSome(Env()[Model]))
			{
				Known[Model] = Env()[Model].Browse(Ids).Exists();
			}
		}
		std::vector<FEntry> Out;
		for (uint32_t Index = 0; Index < Rows.Num(); ++Index)
		{
			const auto Found = Known.find(std::string(Rows[Index].Get("res_model").AsStr()));
			const st_id Id = Rows[Index].Get("res_id").AsInt();
			const st_id Message = Rows[Index].Get("message_id").AsInt();
			if (Found != Known.end() && Found->second.Contains(Id))
			{
				const Strata::FRecordset Record = Found->second.Browse({Id});
				const Strata::FRecordset Text = (Message != 0) ? Env()[Record.Model() + ".message"].Browse({Message}).Exists() : Strata::FRecordset();
				if (Message == 0 || !Text.IsEmpty()) // a note, to somebody who is no colleague any more, is not even hinted at
				{
					Out.push_back({.Row = Rows[Index], .Record = Record, .Message = Text});
				}
			}
		}
		return Out;
	}
	// The models that take mail.activity.mixin, by name.
	[[nodiscard]] std::vector<std::string> ModelsWithActivities() const
	{
		std::vector<std::string> Out;
		constexpr std::string_view End = ".activity";
		const Strata::FRecordset Models = Strata::Base::Search(Env().Sudo()["ir.model"], Strata::FDomain{{.Field = "model", .OperatorCode = ST_LIKE, .Value = End}});
		for (uint32_t Index = 0; Index < Models.Num(); ++Index)
		{
			const std::string Name(Models[Index].Get("model").AsStr());
			const std::string Owner = Name.ends_with(End) ? Name.substr(0, Name.size() - End.size()) : std::string();
			if (Mail::HasModel(Env(), Owner))
			{
				const std::vector<std::string> Own = Env().Sudo()[Owner].FieldsWith("own_table");
				if (std::ranges::find(Own, "activity_ids") != Own.end())
				{
					Out.push_back(Owner);
				}
			}
		}
		return Out;
	}
};

#undef LOCTEXT_NAMESPACE
