// Fetching letters and finding where each belongs. See MailIn.h. In this order: one that came back tells what became of
// ours; an answer goes on the record of the letter it answers; an address that makes records makes one; of the rest, what
// somebody we know wrote goes to the tray, and a stranger gets it back with a few words.
#include "MailIn.h"

#include <charconv>
#include <algorithm>
#include <chrono>
#include <memory>
#include <optional>

#define LOCTEXT_NAMESPACE "Mail"

using namespace Strata;
namespace Wire = Mail::Wire;

namespace
{

	constexpr size_t MostLetterBytes = size_t{50} << 20; // beyond what mail servers take; of one larger still only its head is read
	constexpr int64_t MostFromOne = 20;                  // letters that make records, from one address within two hours: more are sorted by hand
	constexpr int64_t MostReturnsAnHour = 60;            // whoever sends from made-up addresses must not make a sender of us
	constexpr int64_t MostReturnsToDomain = 5;           // nor of a day's letters to the addresses of one domain

	// An address as the database is asked for it, whatever the case of its letters. A sign that means more than itself to
	// the database stands for any one sign instead: WithAddress() looks at what was found.
	std::string AsPattern(std::string Address)
	{
		std::replace_if(Address.begin(), Address.end(), [](char One)
		{ return One == '\\' || One == '%'; }, '_');
		return Address;
	}

	// What stands behind the "@" of an address.
	std::string_view DomainOf(std::string_view Address)
	{
		return Address.substr(std::min(Address.rfind('@') + 1, Address.size()));
	}

	// An address without what stands from a "+" to the "@": whoever writes changes that at will, and it is one mailbox still.
	std::string WithoutTag(std::string_view Address)
	{
		const size_t At = std::min(Address.rfind('@'), Address.size()), Plus = std::min(Address.substr(0, At).find('+'), At);
		return std::string(Address.substr(0, Plus)) + std::string(Address.substr(At));
	}

	// The first record of a model with this address, whatever the case of its letters.
	// speed: reads the whole table for every letter; an index on the address in small letters would end that
	FRecordset WithAddress(const FRecordset& Model, const char* Field, const std::string& Address, const FDomain& Among = {})
	{
		const std::string Pattern = AsPattern(Address);
		for (const FRecordset One : Base::Search(Model, FDomain(Among && FDomain{{Field, ST_EQ_ILIKE, Pattern}}).OrderBy("id").Limit(50)))
		{ // "_" in an address stands for any letter there
			if (Mail::InSmallLetters(Mail::Trimmed(One.Get(Field).AsStr())) == Mail::InSmallLetters(Address))
			{
				return One;
			}
		}
		return Model;
	}

	// Finds where one letter belongs and puts it there. All of it is one transaction of its caller's.
	class FSorter
	{
		const FEnv Root;
		const Wire::FLetter& Letter;
		Mail::FCame Came;
		std::string Why; // it is to be sorted by hand

		FRecordset Received() const
		{
			return Root["mail.received"];
		}
		FRecordset Letters() const
		{
			return Root["mail.mail"];
		}

		// Keeps that it came, and what became of it.
		FRecordset Keep(const char* State) const
		{
			const bool bContent = std::string_view(State) == "unsorted";
			const auto Text = [&](const std::string& Value)
			{
				return bContent && !Value.empty() ? FValue(Root.Hold(Value)) : FValue();
			};
			std::string To;
			for (const std::vector<Wire::FAddress>* List : {&Letter.To, &Letter.CopiesTo})
			{
				for (const Wire::FAddress& One : *List)
				{
					To += (To.empty() ? "" : ", ") + One.Address;
				}
			}
			const std::vector<st_id> Files = bContent ? KeepFiles() : std::vector<st_id>();
			return Base::Create(Received(), Root.Vals({{"subject", Root.Hold(Came.Subject)},
			                                           {"from_name", Root.Hold(Came.Name)},
			                                           {"email_from", Root.Hold(Came.Address)},
			                                           {"email_to", Root.Hold(To.substr(0, Wire::WholeCharacters(To, 500)))},
			                                           {"body", Text(Came.Text)},
			                                           {"earlier", Text(Came.Earlier)},
			                                           {"attachment_ids", FValue::Ids(Files)},
			                                           {"state", State},
			                                           {"reason", Text(Why)},
			                                           {"automatic", Letter.bAutomatic},
			                                           {"message_ref", Root.Hold(Letter.MessageId)}}));
		}

		std::vector<st_id> KeepFiles() const
		{
			std::vector<st_id> Out;
			for (const Wire::FEnclosed& File : Letter.Files)
			{
				Out.push_back(Base::AddFile(Root, File.Name, File.Bytes).Id());
			}
			return Out;
		}

		void PutOn(const FRecordset& Record)
		{
			Mail::ReceiveLetter(Record, Came.AsText(), FValue::Ids(KeepFiles()));
			Base::Write(Keep("placed"), Root.Vals({{"res_model", Root.Hold(Record.Model())}, {"res_id", Record.Id()}}));
		}

		// A letter of ours came back: whoever wrote it hears of it.
		void NoteReturn() const
		{
			const FRecordset Ours = Letter.Returned.empty() ? Letters() : Base::Search(Letters(), FDomain{{"message_ref", ST_EQ, Letter.Returned}}.Limit(1));
			if (!Ours.IsEmpty() && (Ours.Get("kind").AsStr() == "customer" || Ours.Get("kind").AsStr() == "automatic"))
			{
				const std::string Said = FLocText::Format(LOCTEXT("CameBack", "It came back: {0}"), std::string_view(Came.Text).substr(0, Wire::WholeCharacters(Came.Text, 500)));
				Base::Write(Ours, Root.Vals({{"state", "exception"}, {"failure_reason", Root.Hold(Said)}}));
				Cast<FMailMail>(Ours).PutInInboxOf(Ours.Related("author_id").Id(), "undelivered");
			}
			Keep("ignored");
		}

		// The record of the newest letter this one answers: one of ours, or one that came in before.
		FRecordset Answered() const
		{
			for (size_t Back = 0; Back < Letter.References.size() && Back < 32; ++Back)
			{
				const std::string& Reference = Letter.References[Letter.References.size() - 1 - Back];
				for (const FRecordset Kept : {Letters(), Received()})
				{
					const FRecordset Found = Base::Search(Kept, FDomain{{"message_ref", ST_EQ, Reference}, {"res_model", ST_NE, FValue()}}.Limit(1));
					if (Found.IsEmpty() || Found.Get("res_model").AsStr() == "mail.received" || !Mail::HasModel(Root, Found.Get("res_model").AsStr()))
					{
						continue;
					}
					if (const FRecordset Record = Root[std::string(Found.Get("res_model").AsStr())].Browse({Found.Get("res_id").AsInt()}).Exists(); !Record.IsEmpty())
					{
						return Record;
					}
				}
			}
			return {};
		}

		// The addresses it was sent to that make records.
		std::vector<FRecordset> Makers() const
		{
			std::vector<FRecordset> Out;
			std::set<st_id> AlreadyFound;
			for (const std::vector<Wire::FAddress>* List : {&Letter.To, &Letter.CopiesTo})
			{
				for (const Wire::FAddress& One : *List)
				{
					const FRecordset Alias = WithAddress(Root["mail.alias"], "alias_name", One.Address);
					if (!Alias.IsEmpty() && AlreadyFound.insert(Alias.Id()).second)
					{
						Out.push_back(Alias);
					}
				}
			}
			return Out;
		}

		// The letters from the mailbox this one came from, whatever "+" it wrote before the "@" (S31).
		FDomain FromSameMailbox() const
		{
			const std::string Own = WithoutTag(Came.Address);
			const size_t At = Own.rfind('@');
			const FDomain Exactly{{"email_from", ST_EQ_ILIKE, AsPattern(Own)}};
			return At == std::string::npos ? Exactly // untested (always so): an address here has an "@"
			                               : Exactly || FDomain{{"email_from", ST_EQ_ILIKE, AsPattern(Own.substr(0, At)) + "+%" + AsPattern(Own.substr(At))}};
		}

		int64_t CountSince(const FDomain& Which, int Seconds) const
		{
			return Base::SearchCount(Received(), Which && FDomain{{"create_date", ST_GE, Now().AddSeconds(-Seconds)}});
		}

		bool MakeRecords(const std::vector<FRecordset>& Aliases)
		{
			if (CountSince(FromSameMailbox() && FDomain{{"state", ST_EQ, "placed"}}, 7200) >= MostFromOne)
			{
				Why = LOCTEXT("TooMany", "This address sent a great many emails in a short time. It may be a machine that answers another.").ToString();
				return false;
			}
			for (const FRecordset Alias : Aliases)
			{
				const FContextScope Company = Root.WithCompany(Alias.Related("company_id"));
				const FRecordset Made = Cast<FMailReceived>(Received()).MakeRecord(std::string(Alias.Get("alias_model").AsStr()), Came, Alias.Get("alias_defaults").AsStr());
				PutOn(Made);
				Mail::MadeFromLetter(Made, Came.AsText());
			}
			return true;
		}

		// Whether anybody here has had to do with this address before.
		bool IsKnown() const
		{
			return Came.Partner || !WithAddress(Root["res.users"], "email", Came.Address).IsEmpty() || !WithAddress(Letters(), "email_to", Came.Address, FDomain{{"kind", ST_NE, "returned"}}).IsEmpty() ||
			       Base::SearchCount(Received(), FDomain{{"email_from", ST_EQ, Came.Address}, {"state", ST_EQ, "placed"}}) > 0;
		}

		// Whether a stranger's address has had its notice for today, or the addresses of its domain theirs.
		bool HadNotices() const
		{
			const std::string Domain(DomainOf(Came.Address)), Own = WithoutTag(Came.Address), Pattern = "%@" + AsPattern(Domain);
			int64_t ToDomain = 0;
			bool bToSame = false;
			for (const FRecordset One : Base::Search(Received(), FDomain{{"state", ST_EQ, "returned"}, {"email_from", ST_EQ_ILIKE, Pattern}, {"create_date", ST_GE, Now().AddSeconds(-86400)}}.Limit(200)))
			{
				const std::string Before = Mail::InSmallLetters(One.Get("email_from").AsStr());
				ToDomain += DomainOf(Before) == Domain;
				bToSame = bToSame || WithoutTag(Before) == Own;
			}
			return bToSame || ToDomain >= MostReturnsToDomain;
		}

		// A few words of ours and none of theirs, one notice a day for an address, a few for a domain, so many an hour for
		// all, never to a machine or a list; and no letter is hidden because no notice went out for it.
		// review: what a stranger gets back: no words of theirs, so many a day and an hour, never to a machine or a list
		void ReturnOrIgnore()
		{
			if (Letter.bAutomatic || !Wire::IsAddress(Came.Address))
			{
				Keep("ignored");
				return;
			}
			if (HadNotices() || CountSince(FDomain{{"state", ST_EQ, "returned"}}, 3600) >= MostReturnsAnHour)
			{
				Why = LOCTEXT("NoMoreReturns", "Nobody here has written to this address. It was not sent back: enough were sent back already, to this address or its domain today, or to everybody within the hour.").ToString();
				Keep("unsorted");
				return;
			}
			const FRecordset Kept = Keep("returned");
			if (!Cast<FMailReceived>(Kept).QueueReturn())
			{
				Base::Unlink(Kept);
				Why = LOCTEXT("Stranger", "Nobody here has written to this address, and there is no mail server to send it back through.").ToString();
				Keep("unsorted");
			}
		}

	public:
		FSorter(const FEnv& InRoot, const Wire::FLetter& InLetter)
			: Root(InRoot), Letter(InLetter)
		{
			const Wire::FAnswerParts Parts = Wire::SplitAnswer(Letter.Text);
			Came = {std::string(Mail::Trimmed(Letter.Subject)), Parts.New, Parts.Earlier, std::string(Mail::Trimmed(Letter.From.Name)), Mail::InSmallLetters(Letter.From.Address), 0, Letter.MessageId, Letter.bAutomatic};
			Came.Partner = Came.Address.empty() ? 0 : WithAddress(Root["res.partner"], "email", Came.Address).Id();
		}

		void Sort()
		{
			const FDomain Same{{"message_ref", ST_EQ, Letter.MessageId}};
			if (!Letter.MessageId.empty() && (Base::SearchCount(Received(), Same) > 0 || Base::SearchCount(Letters(), Same) > 0))
			{
				return; // it came twice, or it is one of ours
			}
			if (Letter.bBounce)
			{
				NoteReturn();
				return;
			}
			const FRecordset Record = Answered();
			const std::vector<FRecordset> Aliases = Makers();
			if (!Record.IsEmpty())
			{
				PutOn(Record);
			}
			else if (!Aliases.empty() && MakeRecords(Aliases))
			{
				return;
			}
			else if (IsKnown()) // one who sent too many (Why) has had letters placed, and so is known
			{
				Why = Why.empty() ? LOCTEXT("NoPlace", "It answers no email of ours, and the address it was sent to makes no records.").ToString() : Why;
				Keep("unsorted");
			}
			else
			{
				ReturnOrIgnore();
			}
		}

		// What went wrong when it was to be placed is told in the tray.
		void KeepWith(const std::string& Problem)
		{
			Why = Problem;
			Keep("unsorted");
		}
	};

	// Puts one letter where it belongs. What goes wrong with it takes back what was done for it and nothing else, and is told
	// in the tray: with the letter, or alone where the letter itself is what cannot be kept. The first time it is only tried
	// again, on what is stored by then: somebody may have saved the record it answers in that moment.
	void Place(const FEnv& Env, const Wire::FLetter& Letter, bool bTooLarge)
	{
		std::string Told;
		for (int Try = 0; Try < 2; ++Try) // untested (< as <=): a third try is only slower
		{
			try
			{
				Env.Atomic([&]
				{
					FSorter Sorter(Env, Letter);
					bTooLarge ? Sorter.KeepWith(LOCTEXT("TooLarge", "This email is too large to be fetched. It is still in the mailbox.").ToString()) : Sorter.Sort();
				});
				return;
			}
			catch (const FError& Problem)
			{
				Told = FLocText::Format(LOCTEXT("NotPlaced", "It could not be put where it belongs: {0}"), std::string_view(Problem.what()));
			}
		}
		try
		{
			Env.Atomic([&]
			{ FSorter(Env, Letter).KeepWith(Told); });
		}
		catch (const FError&)
		{
			const std::string Alone = FLocText::Format(LOCTEXT("OnlyInMailbox", "An email could not be kept here. It is still in the mailbox. {0}"), Told);
			Base::Create(Env["mail.received"], Env.Vals({{"state", "unsorted"}, {"reason", Env.Hold(Alone)}}));
		}
	}

	// A mailbox while its letters are fetched.
	struct FOpenMailbox
	{
		FRecordset Server;
		std::unique_ptr<Wire::FImap> Reader;
	};

	// What came since the last time, one letter after the other, each saved by itself.
	// review: no letter is lost or taken twice, whenever the server stops or a letter cannot be placed
	void FetchNew(const FOpenMailbox& Box)
	{
		const FEnv Env = Box.Server.Env();
		Wire::FImap& Reader = *Box.Reader;
		const auto NoteRead = [&](int64_t Next)
		{
			Base::Write(Box.Server, Env.Vals({{"edition", int64_t{Reader.Edition}}, {"next_number", Next}}));
		};
		const int64_t Known = Box.Server.Get("edition").AsInt();
		if (Known != int64_t{Reader.Edition})
		{ // the first time, or the mailbox was made anew: what is in it from before stays there
			const std::string Told = LOCTEXT("MadeAnew", "The mailbox was made anew on its server. What came just before that may not have been fetched: look into it there.").ToString();
			NoteRead(Reader.Next);
			Base::Write(Box.Server, Env.Vals({{"note", Known ? FValue(Env.Hold(Told)) : FValue()}}));
			return;
		}
		for (const Wire::FImap::FWaiting& One : Reader.From(static_cast<uint32_t>(Box.Server.Get("next_number").AsInt())))
		{
			const bool bTooLarge = One.Bytes > MostLetterBytes;
			const std::string Raw = Reader.Fetch(One.Number, bTooLarge);
			// Up to where the mailbox was read is asked of the database again, which keeps the mailbox to this server until the
			// letter is saved. A server that stood still with these letters before it finds them placed by another, and leaves.
			if (Box.Server.Increment("next_number", 0) > int64_t{One.Number})
			{
				return;
			}
			if (!Raw.empty())
			{
				Place(Env, Wire::Parse(Raw), bTooLarge);
			}
			NoteRead(int64_t{One.Number} + 1);
			// untested: in memory another reader sees what is not saved yet; on PostgreSQL "email in: each letter is saved before the next one is fetched" fails without it
			Env.Commit();
			Reader.MarkRead(One.Number);
		}
	}

	// Whether a mailbox could be read; what is wrong is written on it, and the mailboxes after it are read all the same.
	bool TryFetch(const FOpenMailbox& Box, const std::function<void()>& Work)
	{
		const FEnv Env = Box.Server.Env();
		std::optional<std::string> Problem;
		try
		{
			Work();
		}
		catch (const Wire::FWireError& Wrong)
		{
			Problem = Wrong.what(); // what was read before that is saved already, and no letter is half placed
		}
		catch (const FError& Wrong)
		{                   // a password that opens no more, or a letter of which nothing at all could be kept: what was begun for it is taken back
			Env.Rollback(); // untested: it is for a database that refused something halfway, which none does in a test
			Problem = Wrong.what();
		}
		Base::Write(Box.Server, Env.Vals({{"date", Now()}, {"error_message", Problem ? FValue(Env.Hold(*Problem)) : FValue()}}));
		Env.Commit();
		return !Problem;
	}

	// Waits until one of the mailboxes says that something came, or the time is over. Gives which did.
	std::vector<size_t> ListenTo(const std::vector<FOpenMailbox>& Boxes, const FEnv& Env, std::chrono::steady_clock::time_point Until)
	{
		std::vector<size_t> Heard;
		for (const FOpenMailbox& Box : Boxes)
		{
			Box.Reader->BeginListening();
		}
		while (Heard.empty() && std::chrono::steady_clock::now() < Until)
		{
			Base::NoteProgress(Env, 0, 0); // stops here when the server has something else to do first
			for (size_t At = 0; At < Boxes.size(); ++At)
			{
				if (Boxes[At].Reader->Hears(std::chrono::milliseconds(1000 / Boxes.size())))
				{
					Heard.push_back(At);
				}
			}
		}
		for (const FOpenMailbox& Box : Boxes)
		{
			Box.Reader->EndListening();
		}
		return Heard;
	}

} // namespace

st_id Mail::ContactFor(const FRecordset& Record, const std::string& Address)
{
	const auto Holds = [](const FRecordset& Of, const char* Attribute, const char* Field)
	{
		const std::vector<std::string> Fields = Of.FieldsWith(Attribute);
		return std::find(Fields.begin(), Fields.end(), Field) != Fields.end();
	};
	const FRecordset Partners = Record.Env().Sudo()["res.partner"];
	std::vector<FDomain> Choices;
	if (Holds(Record, "->res.company", "company_id") && !Record.Get("company_id").IsNull())
	{ // a contact its company shares first
		Choices.push_back(FDomain{{"company_ids", ST_IN, FValue::Ids(std::vector<st_id>{Record.Get("company_id").AsInt()})}});
	}
	Choices.push_back(FDomain{{"company_ids", ST_EQ, FValue()}}); // then one every company shares
	if (!Holds(Record, "check_company", "partner_id"))
	{ // a link that does not hold to the record's company may hold anybody's
		Choices.emplace_back();
	}
	for (const FDomain& Among : Choices)
	{ // in the order above
		if (const FRecordset Found = WithAddress(Partners, "email", Address, Among); !Found.IsEmpty())
		{
			return Found.Id();
		}
	}
	return 0;
}

std::string FFetchServer::TestConnection_Implementation()
{
	CheckAccess(EPerm::Write);
	Mail::FRoute(Sudo(), Fields).Try<Wire::FImap>();
	return LOCTEXT("MailboxWorks", "It works: the mailbox is open to Strata.").ToString();
}

// How long the mailboxes are listened to after they were read: a whole number of seconds up to a day. Anything else is
// none: a setting typed wrong does not hold a job's thread.
static int64_t ListenSeconds(const std::string& Text)
{
	int64_t Seconds = 0;
	const auto [Stopped, Error] = std::from_chars(Text.data(), Text.data() + Text.size(), Seconds);
	return Error == std::errc() && Stopped == Text.data() + Text.size() && Seconds >= 0 && Seconds <= 86400 ? Seconds : 0;
}

void FFetchServer::FetchAll_Implementation()
{
	const std::string Seconds = Cast<FIrConfigParameter>(Env().Sudo()["ir.config_parameter"]).GetParam("mail.listen_seconds", "50");
	std::vector<FOpenMailbox> Listening;
	for (const FRecordset Mailbox : Base::Search(Sudo(), FDomain()))
	{
		FOpenMailbox Box{Mailbox, nullptr};
		const bool bGood = TryFetch(Box, [&]
		{
			const Mail::FRoute Route(Mailbox, Fields);
			Box.Reader = std::make_unique<Wire::FImap>(Route.Address, Route.Enter());
			FetchNew(Box);
		});
		if (bGood && Box.Reader->CanListen())
		{
			Listening.push_back(std::move(Box));
		}
	}
	// From here on it only waits: each mailbox was saved by itself, and nothing is asked of the database, so nothing is held.
	const auto Until = std::chrono::steady_clock::now() + std::chrono::seconds(ListenSeconds(Seconds));
	try
	{
		while (!Listening.empty() && std::chrono::steady_clock::now() < Until)
		{
			for (const size_t At : ListenTo(Listening, Env(), Until))
			{
				TryFetch(Listening[At], [&]
				{ FetchNew(Listening[At]); });
			}
		}
	}
	catch (const Wire::FWireError&)
	{ // a connection broke while it waited: the next round opens a new one
	}
}

Mail::FCame FMailReceived::Came() const
{
	const auto Text = [this](const char* Field)
	{
		return std::string(Get(Field).AsStr());
	};
	const std::string Address = Text("email_from");
	return {Text("subject"), Text("body"), Text("earlier"), Text("from_name"), Address, Address.empty() ? 0 : WithAddress(Env().Sudo()["res.partner"], "email", Address).Id(), std::string(Sudo().Get("message_ref").AsStr()), Get("automatic").AsBool()};
}

FRecordset FMailReceived::MakeRecord(const std::string& Kind, const Mail::FCame& Letter, std::string_view Defaults) const
{
	const FRecordset Model = Env().Sudo()[Kind];
	return Model.Browse({Mail::MakeFromLetter(Model, Letter.AsText(), Defaults)});
}

void FMailReceived::PutOn(const FRecordset& Record)
{
	const FRecordset Kept = Sudo();
	std::vector<st_id> Ids; // a file belongs to one record for good: the message gets its own
	for (const FRecordset File : Kept.Related("attachment_ids"))
	{
		Ids.push_back(Base::AddFile(Kept.Env(), File.Get("name").AsStr(), Base::BytesOf(File, 0, static_cast<int64_t>(MostLetterBytes))).Id());
	}
	Mail::ReceiveLetter(Record.Sudo(), Came().AsText(), FValue::Ids(Ids));
	Base::Write(Kept, Env().Vals({{"state", "placed"}, {"res_model", Env().Hold(Record.Model())}, {"res_id", Record.Id()}, {"sorter_id", FValue::Ref(Env().Uid())}, {"body", FValue()}, {"earlier", FValue()}, {"reason", FValue()}, {"target_id", Env().Hold(Record.Model() + "," + std::to_string(Record.Id()))}, {"attachment_ids", FValue::Ids(std::vector<st_id>())}}));
}

void FMailReceived::RequireSorting() const
{
	CheckAccess(EPerm::Write);
	if (State.Get() != "unsorted" && State.Get() != "aside")
	{
		throw FAccessError(LOCTEXT("SortedAlready", "Somebody has sorted this email already."));
	}
}

bool FMailReceived::Place_Implementation()
{
	RequireSorting();
	const FRecordset Record = TargetId.Get();
	if (Record.IsEmpty())
	{
		throw FError(LOCTEXT("ChooseRecord", "Choose the record it belongs to first."));
	}
	Mail::RequireReadable(Env().Sudo(false)[Record.Model()].Browse({Record.Id()}));
	PutOn(Record);
	return true;
}

bool FMailReceived::Make_Implementation()
{
	RequireSorting();
	const std::string Kind(NewKind.Get());
	if (Kind.empty())
	{
		throw FError(LOCTEXT("ChooseKind", "Choose what to make of it first."));
	}
	Env().Sudo(false)[Kind].CheckAccess(EPerm::Create);
	const FRecordset Made = MakeRecord(Kind, Came(), "");
	PutOn(Made);
	Mail::MadeFromLetter(Made, Came().AsText());
	return true;
}

bool FMailReceived::PutAside_Implementation()
{
	RequireSorting();
	return Base::Write(Sudo(), Env().Vals({{"state", "aside"}, {"sorter_id", FValue::Ref(Env().Uid())}}));
}

bool FMailReceived::SendBack_Implementation()
{
	RequireSorting();
	if (!QueueReturn())
	{
		throw FError(LOCTEXT("NoReturn", "It cannot be sent back: there is no mail server to send it through, or its address is none."));
	}
	return Base::Write(Sudo(), Env().Vals({{"state", "returned"}, {"sorter_id", FValue::Ref(Env().Uid())}, {"body", FValue()}, {"earlier", FValue()}}));
}

bool FMailReceived::QueueReturn() const
{
	const FEnv Root = Env().Sudo();
	const FRecordset Company = Root.Company();
	const Mail::FSender Sender = Mail::CompanySender(Company);
	const std::string To(Sudo().Get("email_from").AsStr()), Reference(Sudo().Get("message_ref").AsStr());
	if (Sender.Address.empty() || !Wire::IsAddress(To))
	{
		return false;
	}
	const std::string Said = FLocText::Format(LOCTEXT("ReturnText", "Nobody reads what is sent to this address, so your message was not delivered.\n\nTo reach {0}, answer an email you got from us, or write to the person you know there."), Sender.Name);
	// Nothing of what the stranger wrote goes back, not their name either: the address may be somebody else's, who never wrote.
	const std::string Title = LOCTEXT("ReturnTitle", "Your message was not delivered").ToString();
	Cast<FMailMail>(Root["mail.mail"]).Queue(Sudo(), 0, {Sender.Name, Sender.Address, {}}, {{std::string(), To}}, {"returned", "", Title, Said, Mail::PageOf(Said, ""), Reference});
	return true;
}

#undef LOCTEXT_NAMESPACE
