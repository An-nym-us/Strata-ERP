// Fetching letters and finding where each belongs. See MailIn.h. In this order: one that came back tells what became of
// ours; an answer goes on the record of the letter it answers; an address that makes records makes one; of the rest, what
// somebody we know wrote goes to the tray, and a stranger gets it back with a few words. The tray is read by whoever sorts
// emails in the company a letter is for, and holds no more than so many letters and bytes.
#include "MailIn.h"
#include "ServerText.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "base/models/ir_attachment.h"
#include "base/models/ir_job.h"
#include "mail/Mail.h"
#include "mail/MailOut.h"
#include "mail/MailServer.h"
#include "mail/MailWords.h"
#include "mail/wire/Connection.h"
#include "mail/wire/Imap.h"
#include "mail/wire/Mime.h"
#include "mail/wire/Smtp.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#define LOCTEXT_NAMESPACE "Mail"

using namespace Strata;
namespace Wire = Mail::Wire;

namespace
{

	constexpr size_t MostLetterBytes = size_t{50} << 20U;                   // beyond what mail servers take; of one larger still only its head is read
	constexpr int64_t MostFromOne = 20;                                     // letters that make records, or go on one record, from one address within two hours: more are sorted by hand
	constexpr int64_t MostOnOneRecord = 60;                                 // answers that go on one record within two hours from mailboxes nobody wrote to about it (498)
	constexpr int64_t MostWholeFromOne = 20;                                // letters that wait to be sorted and are kept whole, from one address within two hours
	constexpr int64_t MostWholeInAll = 100;                                 // the same from all addresses together; and as many that go on records by themselves from addresses nobody here knows
	constexpr int64_t MostOnRecordsInAll = 2000;                            // letters that go on records by themselves within two hours, whoever wrote them: an address is believed as it is written, so a known one proves nobody
	constexpr int64_t MostBytesOnRecords = int64_t{4} * 1024 * 1024 * 1024; // how much those may bring together, or as much as mail.tray_megabytes where that is more
	constexpr int64_t MostReturnsAnHour = 60;                               // whoever sends from made-up addresses must not make a sender of us
	constexpr int64_t MostReturnsToDomain = 5;                              // nor of a day's letters to the addresses of one domain

	// Whether this field is one of those that link to a model as `Links` says: "->res.company" to one, "=>res.company" to several.
	bool IsAmong(const FRecordset& Record, const char* Links, const char* Field)
	{
		const std::vector<std::string> Fields = Record.FieldsWith(Links);
		return std::ranges::find(Fields, Field) != Fields.end();
	}

	// A setting that is a whole number from `Least` to `Most`, `Usual` unless it was set. One typed wrong is `Otherwise`: it
	// neither holds a job's thread nor takes its limit from a letter.
	int64_t WholeNumberIn(const FEnv& Root, const char* Key, int64_t Least, int64_t Most, int64_t Usual, int64_t Otherwise)
	{
		const std::string Text = Cast<FIrConfigParameter>(Root["ir.config_parameter"]).GetParam(Key, std::to_string(Usual));
		int64_t Number = 0;
		return ReadNumber(Text, Number).bWholeText && Number >= Least && Number <= Most ? Number : Otherwise;
	}

	// What stands for a letter's text where only a note of it is kept.
	std::string OnlyNoted()
	{
		return "[" + LOCTEXT("OnlyNoted", "Only who wrote this email and what it is about is kept here. The email itself is still in the mailbox, unless it was deleted there.").ToString() + "]";
	}

	// Finds where one letter belongs and puts it there. All of it is one transaction of its caller's.
	class FSorter
	{
		const FEnv Root;
		const Wire::FLetter& Letter;
		Mail::FCame Came{};
		std::string Why{}, Refusal{};     // why it is to be sorted by hand, and what the record it answers had against it
		FRecordset Meant{};               // the record it answers
		std::vector<FRecordset> Makers{}; // the addresses it was sent to that make records

		[[nodiscard]] FRecordset Received() const
		{
			return Root["mail.received"];
		}
		[[nodiscard]] FRecordset Letters() const
		{
			return Root["mail.mail"];
		}

		// Whose letter it is: the companies of the record it answers, or of the addresses it was sent to. None: nobody's.
		[[nodiscard]] std::vector<st_id> Companies() const
		{
			std::vector<st_id> Out;
			if (Meant.IsEmpty())
			{
				for (const FRecordset& Alias : Makers)
				{
					Out.push_back(Alias.Get("company_id").AsInt());
				}
				return Out;
			}
			for (const auto& [Links, Field] : {std::pair("->res.company", "company_id"), std::pair("=>res.company", "company_ids")})
			{
				if (IsAmong(Meant, Links, Field))
				{
					Out = Meant.Related(Field).Ids();
				}
			}
			return Out;
		}

		// Who wrote it and about what, and what became of it.
		FVals Noted(const char* State) const
		{
			std::string To;
			for (const std::vector<Wire::FAddress>& List : {std::cref(Letter.To), std::cref(Letter.CopiesTo)})
			{
				for (const Wire::FAddress& One : List)
				{
					To += (To.empty() ? "" : ", ") + One.Address;
				}
			}
			return Root.Vals({{"subject", Root.Hold(Came.Subject)},
			                  {"from_name", Root.Hold(Came.Name)},
			                  {"email_from", Root.Hold(Came.Address)},
			                  {"email_to", Root.Hold(To.substr(0, Wire::WholeCharacters(To, 500)))},
			                  {"state", State},
			                  {"automatic", Letter.bAutomatic},
			                  {"message_ref", Root.Hold(Letter.MessageId)}});
		}

		// Adds where it belongs and why it is not there: to what is kept of one that is to be sorted.
		void AddPlace(FVals& Vals) const
		{
			Vals.Set("reason", Root.Hold(Why));
			Vals.Set("body", Root.Hold(OnlyNoted()));
			Vals.Set("company_ids", FValue::Ids(Companies()));
			if (!Meant.IsEmpty())
			{
				Vals.Set("res_model", Root.Hold(Meant.Model()));
				Vals.Set("res_id", Meant.Id());
				Vals.Set("refusal", Refusal.empty() ? FValue() : Root.Hold(Refusal));
			}
		}

		[[nodiscard]] int64_t Bytes() const
		{
			size_t Sum = Came.Text.size() + Came.Earlier.size();
			for (const Wire::FEnclosed& File : Letter.Files)
			{
				Sum += File.Bytes.size();
			}
			return NumberAs<int64_t>(std::max<size_t>(Sum, 1)); // one that says nothing is counted all the same
		}

		// Whether there is room in the tray for all of this letter: whoever sends letters without end must not fill the
		// storage by way of it (498). One that finds none stays in the mailbox, and a note of it is kept.
		// review: what one sender, and all of them together, can have kept of letters nobody asked for
		[[nodiscard]] bool HasRoom() const
		{
			const FDomain Whole{{.Field = "kept_bytes", .OperatorCode = ST_GT, .Value = 0}};
			const FDomain FromSame = Came.Address.empty() ? FDomain{{.Field = "email_from", .OperatorCode = ST_EQ, .Value = FValue()}} : FromSameMailbox();
			return CountSince(Whole && FromSame, 7200) < MostWholeFromOne && CountSince(Whole, 7200) < MostWholeInAll && FitsBeside("kept_bytes", Whole, TrayBytes());
		}

		// How much of letters nobody asked for may be kept: as many megabytes as were set.
		[[nodiscard]] int64_t TrayBytes() const
		{
			constexpr int64_t Mebi = int64_t{1024} * 1024; // so many megabytes at the most, and so many bytes in each
			return WholeNumberIn(Root, "mail.tray_megabytes", 1, Mebi, 2048, 2048) * Mebi;
		}

		// Whether this letter and those before it, whose bytes are in `Field`, are no more than `Most`.
		[[nodiscard]] bool FitsBeside(const std::string& Field, const FDomain& Before, int64_t Most) const
		{
			const std::string Together = Field + ":sum";
			return Received().ReadGroup(Before, {}, {Together}).at(0).at(0).AsInt() + Bytes() <= Most;
		}

		// Whether nobody here knows the address: it is no contact's and no user's, and nobody has written to it. A letter
		// that went out by itself, as thanks for one that came, makes nobody known.
		[[nodiscard]] bool IsStranger() const
		{
			return (Came.Partner == 0) && !Mail::IsColleague(Root, Came.Address) &&
			       Base::SearchCount(Letters(), FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = "customer"}} && Mail::OfSameMailbox("email_to", Came.Address)) == 0;
		}

		// Whether one more letter may go on a record beside those of the last two hours whose bytes are in `Field`.
		[[nodiscard]] bool HasRoomBeside(const std::string& Field, int64_t MostLetters, int64_t MostBytes) const
		{
			const FDomain Lately{{.Field = Field, .OperatorCode = ST_GT, .Value = 0}, {.Field = "create_date", .OperatorCode = ST_GE, .Value = Now().AddSeconds(-7200)}};
			return Base::SearchCount(Received(), Lately) < MostLetters && FitsBeside(Field, Lately, MostBytes);
		}

		// Why one more letter may not go on a record by itself; nothing when it may. Whoever makes up an address for each
		// letter is held by no limit for one address: those from strangers are counted together, and what they bring is
		// weighed. Nobody checks who sent a letter, so whoever names a contact's address is no stranger: all of them
		// together are held to a number and a weight as well, which ordinary use does not come near.
		// speed: every letter ever put on a record by itself is looked at to count those of the last two hours
		[[nodiscard]] std::string WhyNotOnRecords() const
		{
			if (IsStranger() && !HasRoomBeside("stranger_bytes", MostWholeInAll, TrayBytes()))
			{
				return LOCTEXT("TooManyStrangers", "A great many emails from addresses nobody here knows came in a short time. This one was put on no record by itself.").ToString();
			}
			if (!HasRoomBeside("placed_bytes", MostOnRecordsInAll, std::max(MostBytesOnRecords, TrayBytes())))
			{
				return LOCTEXT("TooManyPlaced", "A great many emails, or very large ones, went on records by themselves in a short time. This one was put on no record by itself.").ToString();
			}
			return {};
		}

		// Keeps that it came, and what became of it.
		FRecordset Keep(const char* State) const
		{
			return Base::Create(Received(), Noted(State));
		}

		// The files of the letter, kept; with `bWholeApart` the letter as it came, which holds what it quotes too, apart.
		struct FKeptFiles
		{
			std::vector<st_id> Files{}, Whole{};
		};
		[[nodiscard]] FKeptFiles KeepFiles(bool bWholeApart) const
		{
			FKeptFiles Out;
			for (const Wire::FEnclosed& File : Letter.Files)
			{
				const bool bApart = bWholeApart && File.Name == Wire::WholeLetterName;
				(bApart ? Out.Whole : Out.Files).push_back(Base::AddFile(Root, File.Name, File.Bytes).Id());
			}
			return Out;
		}

		// What stands below a letter's text when not all of it is shown.
		[[nodiscard]] std::string Marks() const
		{
			const std::string Cut = FLocText::Format(LOCTEXT("CutMark", "This email is longer than what is shown here. All of its text is in the file {0}."), Wire::WholeLetterName);
			const std::string NotText = FLocText::Format(LOCTEXT("NotTextMark", "Some of this email is written in a character set Strata does not read, and may be shown wrongly. Its text as it came is in the file {0}."), Wire::WholeLetterName);
			return (Letter.bCut ? "\n\n[" + Cut + "]" : "") + (Letter.bNotText ? "\n\n[" + NotText + "]" : "");
		}

		static std::string TooMany()
		{
			return LOCTEXT("TooMany", "This address sent a great many emails in a short time. It may be a machine that answers another.").ToString();
		}

		void PutOn(const FRecordset& Record)
		{
			const FContextScope Stranger = Root.WithContext({{"from_outside", true}});
			Mail::ReceiveLetter(Record, Came.AsText(), FValue::Ids(KeepFiles(false).Files));
			Base::Write(Keep("placed"), Root.Vals({{"res_model", Root.Hold(Record.Model())}, {"res_id", Record.Id()}, {"placed_bytes", Bytes()}, {"stranger_bytes", IsStranger() ? Bytes() : int64_t{0}}}));
			Root.WorkOutStored(); // what is worked out from it comes from outside as well
		}

		// A letter says that one of ours came back. Nothing proves that a mail server wrote it, so it is only marked on ours,
		// once, and whoever wrote ours hears of it once: what the server said when ours was handed over stays as it is, and
		// not a word of the report is kept (558). A forged report changes nothing but this one mark, however many come.
		void NoteReturn() const
		{
			const FRecordset Ours = Letter.Returned.empty() ? Letters() : Base::Search(Letters(), FDomain{{.Field = "message_ref", .OperatorCode = ST_EQ, .Value = Letter.Returned}}.Limit(1));
			const bool bToCustomer = !Ours.IsEmpty() && (Ours.Get("kind").AsStr() == "customer" || Ours.Get("kind").AsStr() == "automatic");
			if (bToCustomer && !Ours.Get("came_back").AsBool())
			{
				Base::Write(Ours, Root.Vals({{"came_back", true}}));
				Cast<FMailMail>(Ours).PutInInboxOf(Ours.Related("author_id").Id(), "returned");
			}
			Keep("ignored");
		}

		// The record of the newest letter this one answers: one of ours, or one that came in before. Only one that has messages.
		// review: knowing a letter's name is enough to write on its record: how hard names are to know, and whether to ask about the sender too
		[[nodiscard]] FRecordset FindAnswered() const
		{
			for (size_t Back = 0; Back < Letter.References.size() && Back < 32; ++Back)
			{
				const std::string& Reference = Letter.References.at(Letter.References.size() - 1 - Back);
				for (const FRecordset& Kept : {Letters(), Received()})
				{
					const FRecordset Found = Base::Search(Kept, FDomain{{.Field = "message_ref", .OperatorCode = ST_EQ, .Value = Reference}, {.Field = "res_model", .OperatorCode = ST_NE, .Value = FValue()}}.Limit(1));
					if (Found.IsEmpty() || !Mail::HasModel(Root, std::string(Found.Get("res_model").AsStr()) + ".message"))
					{ // it is about something without messages (a user's link to choose a password), or whose app is gone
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
		[[nodiscard]] std::vector<FRecordset> FindMakers() const
		{
			std::vector<FRecordset> Out;
			std::set<st_id> AlreadyFound;
			for (const std::vector<Wire::FAddress>& List : {std::cref(Letter.To), std::cref(Letter.CopiesTo)})
			{
				for (const Wire::FAddress& One : List)
				{
					const FRecordset Alias = Mail::WithAddress(Root["mail.alias"], "alias_name", One.Address);
					if (!Alias.IsEmpty() && AlreadyFound.insert(Alias.Id()).second)
					{
						Out.push_back(Alias);
					}
				}
			}
			return Out;
		}

		// The letters from the mailbox this one came from, whatever "+" it wrote before the "@" (S31).
		[[nodiscard]] FDomain FromSameMailbox() const
		{
			return Mail::OfSameMailbox("email_from", Came.Address);
		}

		[[nodiscard]] int64_t CountSince(const FDomain& Which, int Seconds) const
		{
			return Base::SearchCount(Received(), Which && FDomain{{.Field = "create_date", .OperatorCode = ST_GE, .Value = Now().AddSeconds(-Seconds)}});
		}

		// The letters that belong to a record: that were put there, or wait to be.
		[[nodiscard]] FDomain OnRecord(const FRecordset& Record) const
		{
			return FDomain{{.Field = "res_model", .OperatorCode = ST_EQ, .Value = Root.Hold(Record.Model())}, {.Field = "res_id", .OperatorCode = ST_EQ, .Value = Record.Id()}};
		}

		void MakeRecords()
		{
			const bool bTooMany = CountSince(FromSameMailbox() && FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "placed"}}, 7200) >= MostFromOne;
			Why = bTooMany ? TooMany() : WhyNotOnRecords();
			if (!Why.empty())
			{
				KeepToSort();
				return;
			}
			for (const FRecordset& Alias : Makers)
			{
				const FContextScope Company = Root.WithCompany(Alias.Related("company_id"));
				const FRecordset Made = Cast<FMailReceived>(Received()).MakeRecord(std::string(Alias.Get("alias_model").AsStr()), Came, Alias.Get("alias_defaults").AsStr());
				PutOn(Made);
				Mail::MadeFromLetter(Made, Came.AsText());
			}
		}

		// An answer goes on its record, unless a great many went there lately: from this mailbox, or from all together.
		// Two mailboxes that answer each other by themselves end here, and so does whoever sends answers without end (498).
		// A mailbox that was written to about the record is held to its own number alone: whoever makes up addresses and
		// sends from them must not shut the record for the customer it is about.
		void PutAnswerOn(const FRecordset& Record)
		{
			const FDomain OnIt = FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "placed"}} && OnRecord(Record);
			if (CountSince(OnIt && FromSameMailbox(), 7200) >= MostFromOne)
			{
				Why = TooMany();
			}
			else if (CountSince(OnIt, 7200) >= MostOnOneRecord && Base::SearchCount(Letters(), OnRecord(Record) && Mail::OfSameMailbox("email_to", Came.Address)) == 0)
			{
				Why = LOCTEXT("TooManyThere", "What it answers got a great many emails in a short time, and nobody here has written to this address about it.").ToString();
			}
			else
			{
				Why = WhyNotOnRecords();
			}
			Why.empty() ? PutOn(Record) : KeepToSort();
		}

		// Whether anybody here has had to do with this address before.
		[[nodiscard]] bool IsKnown() const
		{
			return (Came.Partner != 0) || Mail::IsColleague(Root, Came.Address) || !Mail::WithAddress(Letters(), "email_to", Came.Address, FDomain{{.Field = "kind", .OperatorCode = ST_NE, .Value = "returned"}}).IsEmpty() ||
			       Base::SearchCount(Received(), FDomain{{.Field = "email_from", .OperatorCode = ST_EQ, .Value = Came.Address}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "placed"}}) > 0;
		}

		// Whether a stranger's address has had its notice for today, or the addresses of its domain theirs.
		[[nodiscard]] bool HadNotices() const
		{
			const std::string Domain(Mail::DomainOf(Came.Address));
			const std::string Own = Mail::WithoutTag(Came.Address);
			const std::string Pattern = "%@" + Mail::AsPattern(Domain);
			int64_t ToDomain = 0;
			bool bToSame = false;
			for (const FRecordset&& One : Base::Search(Received(), FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "returned"}, {.Field = "email_from", .OperatorCode = ST_EQ_ILIKE, .Value = Pattern}, {.Field = "create_date", .OperatorCode = ST_GE, .Value = Now().AddSeconds(-86400)}}.Limit(200)))
			{
				const std::string Before = Ascii::Lower(One.Get("email_from").AsStr());
				ToDomain += static_cast<int64_t>(Mail::DomainOf(Before) == Domain);
				bToSame = bToSame || Mail::WithoutTag(Before) == Own;
			}
			return bToSame || ToDomain >= MostReturnsToDomain;
		}

		// A few words of ours and none of theirs, one notice a day for an address, a few for a domain, so many an hour for
		// all, never to a machine or a list; and no letter is hidden because no notice went out for it.
		void ReturnOrIgnore()
		{
			if (Letter.bAutomatic)
			{
				Keep("ignored");
				return;
			}
			if (HadNotices() || CountSince(FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "returned"}}, 3600) >= MostReturnsAnHour)
			{
				Why = LOCTEXT("NoMoreReturns", "Nobody here has written to this address. It was not sent back: enough were sent back already, to this address or its domain today, or to everybody within the hour.").ToString();
				KeepToSort();
				return;
			}
			const FRecordset Kept = Keep("returned");
			if (!Cast<FMailReceived>(Kept).QueueReturn())
			{
				Base::Unlink(Kept);
				Why = LOCTEXT("Stranger", "Nobody here has written to this address, and there is no mail server to send it back through.").ToString();
				KeepToSort();
			}
		}

	public:
		FSorter(const FEnv& InRoot, const Wire::FLetter& InLetter)
			: Root(InRoot), Letter(InLetter)
		{
			const Wire::FAnswerParts Parts = Wire::SplitAnswer(Letter.Text);
			Came = {.Subject = Wire::CutTo(std::string(Mail::Trimmed(Letter.Subject)), Wire::SubjectBytesShown), .Text = Parts.New + Marks(), .Earlier = Parts.Earlier, .Name = Wire::CutTo(std::string(Mail::Trimmed(Letter.From.Name)), Wire::NameBytesShown), .Address = Ascii::Lower(Letter.From.Address), .Partner = 0, .Reference = Letter.MessageId, .bAutomatic = Letter.bAutomatic};
			Came.Partner = Came.Address.empty() ? 0 : Mail::WithAddress(Root["res.partner"], "email", Came.Address).Id();
			Meant = FindAnswered();
			Makers = FindMakers();
		}
		FSorter(const FSorter&) = delete;
		FSorter& operator=(const FSorter&) = delete;
		FSorter(FSorter&&) = delete;
		FSorter& operator=(FSorter&&) = delete;
		~FSorter() = default;

		void Sort()
		{
			const FDomain Same{{.Field = "message_ref", .OperatorCode = ST_EQ, .Value = Letter.MessageId}};
			if (!Letter.MessageId.empty() && (Base::SearchCount(Received(), Same) > 0 || Base::SearchCount(Letters(), Same) > 0))
			{
				return; // it came twice, or it is one of ours
			}
			if (Letter.bBounce)
			{
				NoteReturn();
				return;
			}
			if (!Wire::IsAddress(Came.Address))
			{ // nobody can say who wrote it: a person looks at it, it goes on no record by itself, and nothing answers it (532)
				Why = LOCTEXT("NobodyNamed", "This email names no sender address. It was put on no record by itself, and nobody was answered.").ToString();
				KeepToSort();
				return;
			}
			if (!Meant.IsEmpty())
			{
				PutAnswerOn(Meant);
			}
			else if (!Makers.empty())
			{
				MakeRecords();
			}
			else if (IsKnown())
			{
				Why = LOCTEXT("NoPlace", "It answers no email about a record here, and the address it was sent to makes no records.").ToString();
				KeepToSort();
			}
			else
			{
				ReturnOrIgnore();
			}
		}

		// Keeps it for a person to sort, whole where there is room for it. Whoever follows the record it answers is told in
		// the inbox that something waits, once for however many come (498).
		void KeepToSort(bool bWhole = true)
		{
			FVals Vals = Noted("unsorted");
			const bool bRoom = bWhole && HasRoom();
			Why += bWhole && !bRoom ? " " + LOCTEXT("NoRoom", "So many emails wait to be sorted that only a note of this one is kept.").ToString() : "";
			const FKeptFiles Kept = bRoom ? KeepFiles(!Meant.IsEmpty()) : FKeptFiles();
			Why += Kept.Whole.empty() ? "" : " " + FLocText::Format(LOCTEXT("WholeLetterHeld", "The file {0} is given only to who may read what this email answers: they get it when they put the email on a record, and put there by anybody else it comes without the file."), Wire::WholeLetterName);
			AddPlace(Vals);
			if (bRoom)
			{
				Vals.Set("body", Root.Hold(Came.Text));
				Vals.Set("earlier", Root.Hold(Came.Earlier));
				Vals.Set("attachment_ids", FValue::Ids(Kept.Files));
				Vals.Set("whole_ids", FValue::Ids(Kept.Whole));
				Vals.Set("kept_bytes", Bytes());
			}
			const bool bTell = !Meant.IsEmpty() && CountSince(FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "unsorted"}} && OnRecord(Meant), 7200) == 0;
			Base::Create(Received(), Vals);
			if (bTell)
			{
				const std::vector<st_id> Followers = Meant.Related("message_follower_ids").Ids();
				Mail::AddInboxEntries(Meant, std::set<st_id>(Followers.begin(), Followers.end()), {}, "to_sort", 0);
			}
		}

		// Only what stands above its text was fetched.
		void KeepTooLarge()
		{
			Why = LOCTEXT("TooLarge", "This email is too large to be fetched. It is still in the mailbox.").ToString();
			KeepToSort(false);
		}

		// Something went wrong when it was to be placed, which is told in the tray: what a record had against it may tell of
		// the record, and is kept apart for those who may read it.
		void NoteRefusal(const std::string& Problem)
		{
			Why = Meant.IsEmpty() ? FLocText::Format(LOCTEXT("NotPlaced", "It could not be put where it belongs: {0}"), Problem) : LOCTEXT("NotOnRecord", "It could not be put on what it answers.").ToString();
			Refusal = Meant.IsEmpty() ? std::string() : Problem;
		}

		// The letter itself is what cannot be kept: only that one came is.
		void KeepNothingOfIt()
		{
			Why = FLocText::Format(LOCTEXT("OnlyInMailbox", "An email could not be kept here. It is still in the mailbox. {0}"), Why);
			FVals Vals = Root.Vals({{"state", "unsorted"}});
			AddPlace(Vals);
			Base::Create(Received(), Vals);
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
					bTooLarge ? Sorter.KeepTooLarge() : Sorter.Sort();
				});
				return;
			}
			catch (const FError& Problem)
			{
				Told = Problem.what();
			}
		}
		FSorter Sorter(Env, Letter);
		Sorter.NoteRefusal(Told);
		try
		{
			Env.Atomic([&]
			{ Sorter.KeepToSort(); });
		}
		catch (const FError&)
		{
			Sorter.KeepNothingOfIt();
		}
	}

	// Reads one letter and puts it where it belongs. One that cannot be read at all is passed over with a note in the tray:
	// otherwise the job would end at the same letter every minute, and no mailbox after this one would be read (523).
	void ReadAndPlace(const FEnv& Env, const std::string& Raw, bool bTooLarge, size_t TextBytes)
	{
		const auto Read = [&]
		{
			try
			{
				return Wire::Parse(Raw, TextBytes);
			}
			catch (const FFault& Problem) // untested: as below, a check in the reading that does not hold
			{
				throw std::runtime_error(Problem.what()); // untested: no refusal of the database, so the letter is passed over like any that cannot be read
			}
		};
		try
		{
			Place(Env, Read(), bTooLarge);
		}
		catch (const FError&)
		{
			throw; // the database took not even a note: the mailbox says so, and the letter is fetched again
		}
		catch (const std::exception& Problem) // untested: reading throws for no letter; only memory that ran out over one comes here, which no test brings about
		{
			const std::string Told = FLocText::Format(LOCTEXT("NotRead", "An email could not be read, and was passed over. It is still in the mailbox. {0}"), std::string_view(Problem.what())); // untested: as above
			Base::Create(Env["mail.received"], Env.Vals({{"state", "unsorted"}, {"reason", Env.Hold(Told)}}));                                                                                   // untested: as above
		}
	}

	// A mailbox while its letters are fetched.
	struct FOpenMailbox
	{
		FOpenMailbox(const FRecordset& InServer, size_t InTextBytes) noexcept
			: Server(InServer), TextBytes(InTextBytes)
		{
		}
		FOpenMailbox(const FOpenMailbox&) = delete;
		FOpenMailbox& operator=(const FOpenMailbox&) = delete;
		FOpenMailbox& operator=(FOpenMailbox&&) = delete;
		~FOpenMailbox() = default;
		FOpenMailbox(FOpenMailbox&&) = default;

		FRecordset Server;
		std::unique_ptr<Wire::FImap> Reader{};
		size_t TextBytes; // how much of a letter's text is kept, and as much of its page
	};

	// A letter as it came, or only what stands above the text of one that is too large. None when the server gives out the one
	// after it but refuses this one, twice: else the mailbox would stop at it for good (772). While it gives out neither, or
	// says it is the server's own trouble, the letter waits.
	std::optional<std::string> AskFor(Wire::FImap& Reader, const Wire::FImap::FWaiting& One, const Wire::FImap::FWaiting* After)
	{
		const auto Asked = [&]() -> std::optional<std::string>
		{
			try
			{
				return Reader.Fetch(One.Number, One.Bytes > MostLetterBytes);
			}
			catch (const Wire::FWireError& Wrong)
			{
				if (Wrong.Trouble() != Wire::ETrouble::ForGood || After == nullptr)
				{
					throw;
				}
				return std::nullopt;
			}
		};
		std::optional<std::string> Raw = Asked();
		if (!Raw)
		{
			Reader.Fetch(RequirePointed(After).Number, true);
			Raw = Asked();
		}
		return Raw;
	}

	// What came since the last time, one letter after the other, each saved by itself.
	// No letter is lost or taken twice, whenever the server stops or a letter cannot be placed: how far the mailbox was read
	// is saved in one transaction with the letter.
	void FetchNew(const FOpenMailbox& Box)
	{
		const FEnv Env = Box.Server.Env();
		Wire::FImap& Reader = *Box.Reader;
		const int64_t Known = Box.Server.Get("edition").AsInt();
		const auto Edition = NumberAs<int64_t>(Reader.Edition);
		const auto NoteRead = [&](int64_t Next)
		{
			Base::Write(Box.Server, Env.Vals({{"edition", Edition}, {"next_number", Next}}));
		};
		if (Known != Edition)
		{ // the first time, or the mailbox was made anew: what is in it from before stays there
			const std::string Told = LOCTEXT("MadeAnew", "The mailbox was made anew on its server. What came just before that may not have been fetched: look into it there.").ToString();
			NoteRead(Reader.Next);
			Base::Write(Box.Server, Env.Vals({{"note", (Known != 0) ? FValue(Env.Hold(Told)) : FValue()}}));
			return;
		}
		const std::vector<Wire::FImap::FWaiting> Waiting = Reader.From(NumberAs<uint64_t>(Box.Server.Get("next_number").AsInt()));
		for (size_t At = 0; At < Waiting.size(); ++At)
		{
			const Wire::FImap::FWaiting& One = Waiting.at(At);
			const std::optional<std::string> Raw = AskFor(Reader, One, At + 1 < Waiting.size() ? &Waiting.at(At + 1) : nullptr);
			// Up to where the mailbox was read is asked of the database again, which keeps the mailbox to this server until the
			// letter is saved. A server that stood still with these letters before it finds them placed by another, and leaves.
			if (std::cmp_greater(Box.Server.Increment("next_number", 0), One.Number))
			{
				return;
			}
			if (!Raw)
			{
				const std::string Told = LOCTEXT("NotGivenOut", "The mail server does not give out one of the emails, so it was passed over. It is still in the mailbox: look into it there.").ToString();
				Base::Create(Env["mail.received"], Env.Vals({{"state", "unsorted"}, {"reason", Env.Hold(Told)}}));
			}
			else if (!Raw->empty())
			{
				ReadAndPlace(Env, *Raw, One.Bytes > MostLetterBytes, Box.TextBytes);
			}
			NoteRead(NumberAs<int64_t>(One.Number) + 1);
			// untested: in memory another reader sees what is not saved yet; on PostgreSQL "email in: each letter is saved before the next one is fetched" fails without it
			Env.Commit();
			if (Raw)
			{
				Reader.MarkRead(One.Number);
			}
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
			Problem = Mail::ToldOf(Wrong); // what was read before that is saved already, and no letter is half placed
		}
		catch (const std::exception& Wrong)
		{                   // a password that opens no more, a letter of which nothing at all could be kept, or anything else: what was begun for it is taken back, and the next mailbox is read all the same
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
				if (Boxes.at(At).Reader->Hears(std::chrono::milliseconds(1000 / Boxes.size())))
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
	const FRecordset Partners = Record.Env().Sudo()["res.partner"];
	std::vector<FDomain> Choices;
	if (IsAmong(Record, "->res.company", "company_id") && !Record.Get("company_id").IsNull())
	{ // a contact its company shares first
		Choices.push_back(FDomain{{.Field = "company_ids", .OperatorCode = ST_IN, .Value = FValue::Ids(std::vector<st_id>{Record.Get("company_id").AsInt()})}});
	}
	// Then one every company shares. Never another company's: whoever sends a letter chooses the address it comes from, and
	// would have the record show who that is (490).
	Choices.push_back(FDomain{{.Field = "company_ids", .OperatorCode = ST_EQ, .Value = FValue()}});
	for (const FDomain& Among : Choices)
	{ // in the order above
		if (const FRecordset Found = Mail::WithAddress(Partners, "email", Address, Among); !Found.IsEmpty())
		{
			return Found.Id();
		}
	}
	return 0;
}

std::string FFetchServer::TestConnection_Implementation()
{
	CheckAccess(EPerm::Write);
	Mail::TryServer<Wire::FImap>(Sudo(), Fields);
	return LOCTEXT("MailboxWorks", "It works: the mailbox is open to Strata.").ToString();
}

void FFetchServer::FetchAll_Implementation()
{
	// How long the mailboxes are listened to after they were read: up to a day, and not at all when it is typed wrong.
	const int64_t Seconds = WholeNumberIn(Env().Sudo(), "mail.listen_seconds", 0, 86400, 50, 0);
	// How many kilobytes of a letter's text are kept, and as many of its page: about a megabyte unless said (523).
	constexpr auto UsualKilobytes = NumberAs<int64_t>(Wire::TextBytesKept / 1024);
	constexpr auto MostKilobytes = NumberAs<int64_t>(Strata::Network::MostTextBytes / 1024);
	const int64_t Kilobytes = WholeNumberIn(Env().Sudo(), "mail.letter_text_kilobytes", 16, MostKilobytes, UsualKilobytes, UsualKilobytes);
	std::vector<FOpenMailbox> Listening;
	for (const FRecordset&& Mailbox : Base::Search(Sudo(), FDomain()))
	{
		FOpenMailbox Box(Mailbox, NumberAs<size_t>(Kilobytes) * 1024);
		const bool bGood = TryFetch(Box, [&]
		{
			const Mail::FRoute Route(Mailbox, Fields);
			Box.Reader = std::make_unique<Wire::FImap>(Route.Address, Route.Enter());
			FetchNew(Box);
		});
		// Only one that is listened to stays open. Held for nothing, it kept out the mailboxes after it where a server lets in
		// one at a time, each until its patience was over; and work that takes longer than its minute is due again at its end.
		if (bGood && Seconds > 0 && Box.Reader->CanListen())
		{
			Listening.push_back(std::move(Box));
		}
	}
	// From here on it only waits: each mailbox was saved by itself, and nothing is asked of the database, so nothing is held.
	const auto Until = std::chrono::steady_clock::now() + std::chrono::seconds(Seconds);
	try
	{
		while (!Listening.empty() && std::chrono::steady_clock::now() < Until)
		{
			for (const size_t At : ListenTo(Listening, Env(), Until))
			{
				const FOpenMailbox& Box = Listening.at(At);
				TryFetch(Box, [&]
				{ FetchNew(Box); });
			}
		}
	}
	catch (const Wire::FWireError&)
	{ // a connection broke while it waited: the next round opens new ones
		Listening.clear();
	}
}

Mail::FCame FMailReceived::Came() const
{
	const auto Text = [this](const char* Field)
	{
		return std::string(Get(Field).AsStr());
	};
	const std::string Address = Text("email_from");
	return {.Subject = Text("subject"), .Text = Text("body"), .Earlier = Text("quoted"), .Name = Text("from_name"), .Address = Address, .Partner = Address.empty() ? 0 : Mail::WithAddress(Env().Sudo()["res.partner"], "email", Address).Id(), .Reference = std::string(Sudo().Get("message_ref").AsStr()), .bAutomatic = Get("automatic").AsBool()};
}

FRecordset FMailReceived::MakeRecord(const std::string& Kind, const Mail::FCame& Letter, std::string_view Defaults) const
{
	const FContextScope Stranger = Env().WithContext({{"from_outside", true}}); // also where a colleague says what becomes of it: the words are not theirs
	const FRecordset Model = Env().Sudo()[Kind];
	const FRecordset Made = Model.Browse({Mail::MakeFromLetter(Model, Letter.AsText(), Defaults)});
	Env().WorkOutStored(); // what is worked out from it comes from outside as well
	return Made;
}

void FMailReceived::PutOn(const FRecordset& Record)
{
	const FRecordset Kept = Sudo();
	std::vector<st_id> Ids; // a file belongs to one record for good: the message gets its own
	const FRecordset Files = MayReadMeant() ? Kept.Related("attachment_ids") | Kept.Related("whole_ids") : Kept.Related("attachment_ids");
	for (const FRecordset&& File : Files)
	{
		Ids.push_back(Base::AddFile(Kept.Env(), File.Get("name").AsStr(), Base::BytesOf(File, 0, NumberAs<int64_t>(MostLetterBytes))).Id());
	}
	const FContextScope Stranger = Env().WithContext({{"from_outside", true}}); // as in MakeRecord
	Mail::ReceiveLetter(Record.Sudo(), Came().AsText(), FValue::Ids(Ids));
	Env().WorkOutStored();
	const std::string Model = Record.Model();
	Empty({{"state", "placed"}, {"res_model", Model}, {"res_id", Record.Id()}, {"sorter_id", FValue::Ref(Env().Uid())}, {"body", FValue()}, {"reason", FValue()}, {"target_id", Env().Hold(Model + "," + std::to_string(Record.Id()))}});
}

void FMailReceived::Empty(std::initializer_list<std::pair<std::string_view, FValue>> More) const
{
	FVals Vals = Env().Vals(More);
	Vals.Set("earlier", FValue());
	Vals.Set("refusal", FValue());
	Vals.Set("attachment_ids", FValue::Ids(std::vector<st_id>())); // the files go with it
	Vals.Set("whole_ids", FValue::Ids(std::vector<st_id>()));
	Vals.Set("kept_bytes", 0);
	Base::Write(Sudo(), Vals);
}

bool FMailReceived::MayReadMeant() const
{
	const FEnv Reader = Env().Sudo(false);
	const FRecordset Kept = Sudo();
	const std::string Model(Kept.Get("res_model").AsStr());
	return !Model.empty() && Mail::HasModel(Reader, Model) && Mail::MayReadAll(Reader[Model].Browse({Kept.Get("res_id").AsInt()}));
}

void FMailReceived::ComputeMeantFor_Implementation()
{
	for (const FMailReceived& One : *this)
	{
		const FRecordset Kept = One.Sudo();
		const std::string Model(Kept.Get("res_model").AsStr());
		// review: one who sorts and may not read the record learns that there is one, and neither which nor what it said, nor
		// what the letter quotes of what was said on it. What the writer says anew is shown to everybody who sorts, also
		// where they quote between their own lines.
		const bool bMay = One.MayReadMeant();
		One.Set("meant_for", bMay ? FValue(Env().Hold(Model + "," + std::to_string(Kept.Get("res_id").AsInt()))) : FValue());
		One.Set("problem", bMay ? Kept.Get("refusal") : FValue());
		One.Set("quoted", bMay || Model.empty() ? Kept.Get("earlier") : FValue());
	}
}

void FMailReceived::ClearOld_Implementation()
{
	const FRecordset All = Sudo();
	const int64_t Days = WholeNumberIn(All.Env(), "mail.tray_days", 1, 3650, 90, 90);
	const auto Before = [](int64_t Ago)
	{
		return FDomain{{.Field = "create_date", .OperatorCode = ST_LT, .Value = Now().AddSeconds(-86400.0 * static_cast<double>(Ago))}};
	};
	All.ForEachBatch(FDomain{{.Field = "kept_bytes", .OperatorCode = ST_GT, .Value = 0}} && Before(Days), 500, [](const FRecordset& Some)
	{ Cast<FMailReceived>(Some).Empty({{"body", Some.Env().Hold(OnlyNoted())}}); });
	Base::Unlink(Base::Search(All, FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "placed"}} && Before(2 * Days)));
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
	const FRecordset Chosen = TargetId.Get();
	const FRecordset Record = Chosen.IsEmpty() ? MeantFor.Get() : Chosen;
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
	Empty({{"state", "returned"}, {"res_model", FValue()}, {"res_id", FValue()}, {"sorter_id", FValue::Ref(Env().Uid())}, {"body", FValue()}});
	return true;
}

bool FMailReceived::QueueReturn() const
{
	const FEnv Root = Env().Sudo();
	const FRecordset Company = Root.Company();
	const Mail::FSender Sender = Mail::CompanySender(Company);
	const std::string To(Sudo().Get("email_from").AsStr());
	const std::string Reference(Sudo().Get("message_ref").AsStr());
	if (Sender.Address.empty() || !Wire::IsAddress(To))
	{
		return false;
	}
	const std::string Said = FLocText::Format(LOCTEXT("ReturnText", "Nobody reads what is sent to this address, so your message was not delivered.\n\nTo reach {0}, answer an email you got from us, or write to the person you know there."), Sender.Name);
	// Nothing of what the stranger wrote goes back, not their name either: the address may be somebody else's, who never wrote.
	const std::string Title = LOCTEXT("ReturnTitle", "Your message was not delivered").ToString();
	Cast<FMailMail>(Root["mail.mail"]).Queue(Sudo(), 0, {.Name = Sender.Name, .Address = Sender.Address, .ReplyTo = {}}, {{.Name = std::string(), .Address = To}}, {.Kind = "returned", .Reason = "", .Subject = Title, .Body = Said, .Page = Mail::PageOf(Said, ""), .Answers = Reference});
	return true;
}

#undef LOCTEXT_NAMESPACE
