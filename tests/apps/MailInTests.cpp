// Letters that come in: which record an answer goes on, the addresses that make records, the tray of those nobody could
// place and who may sort it, what a stranger gets back, and the mailbox they are fetched from.
#include "worlds/LetterWorld.h"

#include <base/models/ir_attachment.h>

#include "jobs/Jobs.h"

#include <thread>
#include <tuple>

using namespace Strata;

namespace
{
	using FLetter = Mail::Wire::FLetter;

	// An address that makes tickets, with values for them as JSON.
	void AddAddress(const char* Address, const char* Defaults = "", const char* Company = "My Company")
	{
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Found = Base::Search(Env["res.company"], FDomain{{"name", ST_EQ, Company}});
			const FRecordset Owner = Found.IsEmpty() ? Base::Create(Env["res.company"], Env.Vals({{"name", Company}, {"currency_id", FValue::Ref(Env.Company().Related("currency_id").Id())}})) : Found;
			Base::Create(Env["mail.alias"], Env.Vals({{"alias_name", Address}, {"alias_model", "tmail.ticket"}, {"alias_defaults", Defaults}, {"company_id", FValue::Ref(Owner.Id())}}));
			Env.Commit();
		});
	}
	std::string NameIfAny(const FRecordset& One)
	{
		return One.IsEmpty() ? std::string() : std::string(One.Get("name").AsStr());
	}
	// The tickets there are: "name/contact/urgent/messages/company".
	std::vector<std::string> Tickets()
	{
		std::vector<std::string> Out;
		AsSystem([&](FEnv& Env)
		{
			for (const FRecordset One : Base::Search(Env["tmail.ticket"], FDomain().OrderBy("id")))
			{
				Out.push_back(std::string(One.Get("name").AsStr()) + "/" + NameIfAny(One.Related("partner_id")) + "/" + std::to_string(One.Get("urgent").AsInt()) + "/" + std::to_string(Base::SearchCount(Env["tmail.ticket.message"], FDomain{{"res_id", ST_EQ, One.Id()}, {"kind", ST_EQ, "comment"}})) + "/" + NameIfAny(One.Related("company_id")));
			}
		});
		return Out;
	}
	// The messages of an order that came by email, as somebody reads them.
	FJsonDoc CameOn(const Server::FHeaders& Who, st_id Order)
	{
		return On(Who, "sale.order.message", "search", {{"domain", {{"res_id", "=", Order}, {"email_from", "!=", false}}}, {"fields", {"kind", "body", "earlier", "from_name", "email_from", "partner_id", "author_id", "attachment_ids"}}}).Body["records"];
	}
	// The letters to sort as somebody sees them.
	FJsonDoc ToSort(const Server::FHeaders& Who)
	{
		return On(Who, "mail.received", "search", {{"domain", FJsonDoc::array()}, {"fields", {"subject", "body", "reason", "state", "email_from"}}}).Body.value("records", FJsonDoc());
	}
	void MakeSorter(st_id User)
	{
		AsSystem([&](FEnv& Env)
		{
			const st_id Sorter = Env.Ref("mail.group_mail_sorter").Id();
			Base::Write(Env["res.users"].Browse({User}), Env.Vals({{"group_ids", FValue::Ids(&Sorter, 1, ST_IDS_ADD)}}));
			Env.Commit();
		});
	}
	std::string MailboxProblem(const char* Field = "error_message", const char* Order = "id")
	{
		std::string Out;
		AsSystem([&](FEnv& Env)
		{ Out = Base::Search(Env["fetchmail.server"], FDomain().OrderBy(Order).Limit(1)).Get(Field).AsStr(); });
		return Out;
	}
	// A second mailbox of the company's, read after the world's own. Its letters are fetched from the next one on.
	void AddMailbox(const Pretend::FMailbox& Second)
	{
		AsSystem([&](FEnv& Env)
		{
			Base::Create(Env["fetchmail.server"], Env.Vals({{"name", "Other"}, {"email", "other@house.example"}, {"server", "127.0.0.1"}, {"port", int64_t{Second.Port()}}, {"certificate", std::string_view(Second.Certificate())}, {"user", "in"}, {"password", "secret"}}));
			Env.Commit();
		});
		FInWorld::Fetch();
	}
	std::string Repeated(const std::string& Part, size_t Times)
	{
		std::string Out;
		for (size_t Nth = 0; Nth < Times; ++Nth)
		{
			Out += Part;
		}
		return Out;
	}
} // namespace

static void AnswerTests()
{
	Run("email in: a customer's answer goes on the record, with what it quotes apart, and the writer is told", []
	{
		FInWorld World;
		World.SendToBob("How many do you need?");
		World.Deliver();
		const FLetter Ours = World.Office.Taken().at(0).Letter();
		CHECK(Ours.ReplyTo.size() == 2 && Ours.ReplyTo[0].Address == "sal@house.example" && Ours.ReplyTo[1].Address == "answers@house.example");
		FLetter Answer = World.Letter("Bob B. <BOB@customer.example>", "Re: O-own", "Seven.\n\nOn Monday, sal wrote:\n> How many do you need?");
		Answer.References = {Ours.MessageId};
		Answer.Files = {{"plan.txt", "text/plain", "the plan"}};
		World.Comes(Answer);
		const FJsonDoc Came = CameOn(World.AsSal, World.Own);
		CHECK_EQ(Came.size(), 1u);
		CHECK(Came[0]["kind"] == "comment" && Came[0]["body"] == "Seven." && Has(Came[0]["earlier"].get<std::string>(), "How many do you need?"));
		CHECK(Came[0]["from_name"] == "Bob B." && Came[0]["email_from"] == "bob@customer.example" && Came[0]["partner_id"]["id"] == World.Partner);
		CHECK(Came[0]["author_id"].empty() && Came[0]["attachment_ids"].size() == 1);
		const FJsonDoc Told = World.Inbox(World.AsSal);
		CHECK(Told[0]["author"] == "Bob B." && Told[0]["reason"] == "comment" && Told[0]["body"] == "Seven.");
		CHECK_EQ(World.Received(), FStrings{"placed bob@customer.example Re: O-own"});
		CHECK(ToSort(World.AsAdmin).empty());
		AsSystem([](FEnv& Env) { // what stands on the record is not kept twice
			const FRecordset Kept = Base::Search(Env.Sudo()["mail.received"], FDomain());
			CHECK(Kept.Get("body").IsNull() && Kept.Get("earlier").IsNull() && Kept.Get("reason").IsNull() && Kept.Related("attachment_ids").IsEmpty());
		});
		CHECK(World.Box.Read() == std::vector<uint32_t>{1});
		World.Comes(Answer); // the same letter once more, as a second mailbox may hold it
		CHECK_EQ(CameOn(World.AsSal, World.Own).size(), 1u);
	});

	Run("email in: an answer to an answer finds the record too, and one whose record is gone goes to the tray", []
	{
		FInWorld World;
		World.SendToBob();
		World.Deliver();
		FLetter First = World.Letter("bob@customer.example", "Re: O-own", "one");
		First.References = {World.Office.Taken().at(0).Letter().MessageId};
		World.Comes(First);
		FLetter Second = World.Letter("carol@customer.example", "Re: O-own", "two"); // a colleague of his, whom nobody here knows
		Second.References = {"<never@seen.example>", First.MessageId};
		World.Comes(Second);
		CHECK_EQ(CameOn(World.AsSal, World.Own).size(), 2u);
		AsSystem([&](FEnv& Env)
		{
			Base::Unlink(Env["sale.order"].Browse({World.Own}));
			Env.Commit();
		});
		FLetter Third = World.Letter("bob@customer.example", "Re: O-own", "three");
		Third.References = {First.MessageId, Second.MessageId};
		World.Comes(Third);
		CHECK_EQ(World.Received().back(), "unsorted bob@customer.example Re: O-own");
		CHECK(Has(ToSort(World.AsAdmin)[0]["reason"].get<std::string>(), "answers no email of ours"));
		// What it answers before that is still there: it goes there.
		World.Send(World.AsAdmin, World.Other, {{"body", "About the other"}, {"partners", {World.Partner}}});
		World.Deliver();
		FLetter Fourth = World.Letter("bob@customer.example", "Re: O-other", "four");
		Fourth.References = {World.Office.Taken().at(1).Letter().MessageId, First.MessageId};
		World.Comes(Fourth);
		const FJsonDoc Came = CameOn(World.AsAdmin, World.Other);
		CHECK(Came.size() == 1 && Came[0]["body"] == "four");
	});

	Run("email in: an answer to what an app that is gone wrote goes to the tray, one to what was sent back nowhere", []
	{
		FInWorld World;
		World.SendToBob();
		World.Deliver();
		PutRaw("mail_mail", 1, "res_model", "gone.model");
		FLetter Answer = World.Letter("bob@customer.example", "Re: O-own", "one");
		Answer.References = {World.Office.Taken().at(0).Letter().MessageId};
		World.Comes(Answer);
		CHECK(Has(ToSort(World.AsAdmin)[0]["reason"].get<std::string>(), "answers no email of ours"));
		World.Comes(World.Letter("eve@stranger.example", "Buy this", "now"));
		World.Deliver();
		FLetter Again = World.Letter("eve@stranger.example", "Re: Not delivered", "but why");
		Again.References = {World.Office.Taken().at(1).Letter().MessageId};
		World.Comes(Again);
		CHECK_EQ(World.Received(), FStrings({"unsorted bob@customer.example Re: O-own", "returned eve@stranger.example Buy this", "unsorted eve@stranger.example Re: Not delivered"}));
		CHECK(Has(ToSort(World.AsAdmin)[0]["reason"].get<std::string>(), "enough were sent back already")); // it was looked at as a stranger's letter, and put on nothing
	});

	Run("email in: a colleague told by email hears of the customer's answer in the customer's name", []
	{
		FInWorld World;
		HaveToldByEmail(World.Sal);
		World.SendToBob();
		World.Deliver();
		FLetter Answer = World.Letter("Bob B. <bob@customer.example>", "Re: O-own", "Seven.");
		World.Comes(Answer); // it answers nothing: an administrator with an address of their own puts it on the order
		AsSystem([&](FEnv& Env)
		{
			Base::Write(Env.Ref("base.user_admin"), Env.Vals({{"email", "boss@house.example"}}));
			Env.Commit();
		});
		const st_id Letter = ToSort(World.AsAdmin)[0]["id"].get<st_id>();
		CHECK_EQ(On(World.AsAdmin, "mail.received", "write", {{"ids", {Letter}}, {"values", {{"target_id", "sale.order," + std::to_string(World.Own)}}}}).Status, 200);
		CHECK_EQ(World.Call(World.AsAdmin, "mail.received", {Letter}, "action_place").Status, 200);
		World.Deliver();
		const FLetter Told = World.Office.Taken().at(1).Letter();
		CHECK(Told.To.at(0).Address == "sal@house.example" && Has(Told.Subject, "Bob B. wrote on O-own") && Has(Told.Text, "Seven."));
		CHECK(Told.From.Name == "Bob B. (My Company)" && Told.From.Address == House);
		CHECK(Told.ReplyTo.size() == 1 && Told.ReplyTo[0].Address == "answers@house.example"); // not to whoever sorted it
	});

	Run("email in: who wrote by email is offered as a receiver of the next message, a colleague is not", []
	{
		FInWorld World;
		World.SendToBob();
		World.Deliver();
		AsSystem([](FEnv& Env) { // a contact nobody here wrote to
			Base::Create(Env["res.partner"], Env.Vals({{"name", "Dora"}, {"email", "dora@customer.example"}}));
			Env.Commit();
		});
		for (const char* From : {"carol@customer.example", "Sal <sal@house.example>", "bob@customer.example", "dora@customer.example"})
		{
			FLetter Answer = World.Letter(From, "Re", "text");
			Answer.References = {World.Office.Taken().at(0).Letter().MessageId};
			World.Comes(Answer);
		}
		std::vector<std::string> Offered;
		const FJsonDoc People = World.Receivers(World.AsSal, World.Own)["people"];
		for (const FJsonDoc& One : People)
		{
			Offered.push_back(One["email"].get<std::string>() + " " + One["reason"].get<std::string>());
		}
		CHECK_EQ(Sorted(Offered), FStrings({"bob@customer.example took part", "carol@customer.example took part", "dora@customer.example took part"}));
		HideFromSal(World, World.Partner); // a contact of another company from now on: nobody here is shown it
		const FJsonDoc Left = World.Receivers(World.AsSal, World.Own)["people"];
		CHECK(Left.size() == 2 && !Has(Left.dump(), "bob@"));
	});

	Run("email in: a letter that came back is told to its writer, and the message shows it", []
	{
		FInWorld World;
		const FJsonDoc Sent = World.SendToBob();
		World.Deliver();
		World.Box.Put(CameBack(World.Office.Taken().at(0).Letter().MessageId));
		World.Fetch();
		const FJsonDoc Shown = World.Emails(World.AsSal, Sent["id"].get<st_id>());
		CHECK(Shown[0]["state"] == "exception" && Has(Shown[0]["problem"].get<std::string>(), "No such person here"));
		const FJsonDoc Told = World.Inbox(World.AsSal);
		CHECK_EQ(Told[0]["reason"], "undelivered");
		CHECK(CameOn(World.AsSal, World.Own).empty());
		CHECK_EQ(World.Received(), FStrings{"ignored mailer-daemon@customer.example Undelivered"});
	});

	Run("email in: a letter to a colleague that came back, or one that is not ours, changes nothing", []
	{
		FInWorld World;
		HaveToldByEmail(World.Sal);
		World.Say(World.AsAdmin, World.Own, "@sal look", {World.Sal});
		World.Deliver();
		const st_id Admin = Administrator();
		const int64_t Before = EntriesOf(World.Sal) + EntriesOf(Admin);
		World.Box.Put(CameBack(World.Office.Taken().at(0).Letter().MessageId));
		World.Box.Put(CameBack("<never@seen.example>"));
		World.Fetch();
		CHECK_EQ(World.Letters(), FStrings{"sent 1 "});
		CHECK_EQ(EntriesOf(World.Sal) + EntriesOf(Admin), Before);
		CHECK_EQ(World.Received(), FStrings({"ignored mailer-daemon@customer.example Undelivered", "ignored mailer-daemon@customer.example Undelivered"}));
	});

	Run("email in: a letter without a name is kept each time, one without a sender never answered, and ours are none that came", []
	{
		FInWorld World;
		for (int Nth = 0; Nth < 2; ++Nth)
		{
			World.Box.Put("From: bob@customer.example\r\nTo: answers@house.example\r\nSubject: Nameless\r\n\r\nx\r\n");
		}
		World.Box.Put("To: answers@house.example\r\nSubject: From nobody\r\nMessage-ID: <nobody@outside.example>\r\n\r\nx\r\n");
		World.SendToBob();
		World.Deliver();
		World.Box.Put(World.Office.Taken().at(0).Raw);
		World.Fetch();
		CHECK_EQ(World.Received(), FStrings({"unsorted bob@customer.example Nameless", "unsorted bob@customer.example Nameless", "ignored  From nobody"}));
	});
}

static void PlaceTests()
{
	Run("email in: an address makes a record of each letter, with its contact, its values and the letter as first message", []
	{
		FInWorld World;
		AddAddress("Support@house.example", R"({"urgent": 2})", "Second Company");
		World.Comes(World.Letter("bob@customer.example", "Broken", "It broke.", "support@house.example"));
		World.Comes(World.Letter("new@stranger.example", "", "Help", "support@house.example"));
		CHECK_EQ(Tickets(), FStrings({"Broken/Bob/2/1/Second Company", "(no subject)//2/1/Second Company"}));
		CHECK_EQ(World.Received(), FStrings({"placed bob@customer.example Broken", "placed new@stranger.example "}));
		CHECK_EQ(World.Office.Taken().size(), 0u); // nobody is sent anything back
	});

	Run("email in: an address's values for a new record may be a text as well as a number", []
	{
		FInWorld World;
		AddAddress("form@house.example", R"({"name": "From the form", "urgent": 3})");
		World.Comes(World.Letter("bob@customer.example", "Broken", "It broke.", "form@house.example"));
		CHECK_EQ(Tickets(), FStrings{"From the form/Bob/3/1/My Company"});
	});

	Run("email in: an address is found letter by letter, makes one record however often it is named, and a contact needs a place", []
	{
		FInWorld World;
		AsSystem([](FEnv& Env) { // "_" stands for any letter where the database looks for likeness
			Base::Create(Env["res.partner"], Env.Vals({{"name", "Not he"}, {"email", "robb@customer.example"}}));
			Base::Create(Env["res.partner"], Env.Vals({{"name", "Ro"}, {"email", "Ro_b@customer.example"}}));
			Base::Create(Env["mail.alias"], Env.Vals({{"alias_name", "duo@house.example"}, {"alias_model", "tmail.duo"}}));
			Env.Commit();
		});
		AddAddress("helpxme@house.example", R"({"urgent": 1})");
		AddAddress("help_me@house.example", R"({"urgent": 2})");
		FLetter One = World.Letter("ro_b@customer.example", "Broken", "It broke.", "help_me@house.example");
		One.CopiesTo = {{"", "Help_Me@house.example"}};
		World.Comes(One);
		CHECK_EQ(Tickets(), FStrings{"Broken/Ro/2/1/My Company"});
		World.Comes(World.Letter("ro_b@customer.example", "For two", "x", "duo@house.example")); // such a record has no contact
		AsSystem([](FEnv& Env)
		{ CHECK_EQ(NamesOf(Base::Search(Env["tmail.duo"], FDomain())), FStrings{"For two"}); });
	});

	Run("email in: from one address at most twenty letters within two hours make records", []
	{
		FInWorld World;
		AddAddress("support@house.example");
		for (int Nth = 0; Nth < 21; ++Nth) // one mailbox, however its "+" part changes (S31)
		{
			const std::string From = Nth % 2 == 0 ? "machine@stranger.example" : "Machine+" + std::to_string(Nth) + "@stranger.example";
			World.Box.Put(Mail::Wire::Compose(World.Letter(From, "Again", "x", "support@house.example")));
		}
		World.Fetch();
		CHECK_EQ(Tickets().size(), 20u);
		CHECK_EQ(World.Received().back(), "unsorted machine@stranger.example Again"); // ten of its letters, and ten with a "+"
		CHECK(Has(ToSort(World.AsAdmin)[0]["reason"].get<std::string>(), "great many"));
		World.Comes(World.Letter("machinery@stranger.example", "Other", "x", "support@house.example")); // another mailbox
		CHECK_EQ(Tickets().size(), 21u);
	});

	Run("email in: a letter whose record cannot be made goes to the tray and says why", []
	{
		FInWorld World;
		AddAddress("support@house.example", R"({"no_such_field": 1})");
		World.Comes(World.Letter("bob@customer.example", "Broken", "It broke.", "support@house.example"));
		CHECK(Tickets().empty());
		const FJsonDoc Kept = ToSort(World.AsAdmin);
		CHECK(Kept.size() == 1 && Kept[0]["body"] == "It broke." && Has(Kept[0]["reason"].get<std::string>(), "no_such_field"));
		// Sent to two addresses of which one cannot: nothing is made, and whoever sorts it sees where it was sent.
		AddAddress("also@house.example");
		FLetter Both = World.Letter("bob@customer.example", "Both", "x", "also@house.example");
		Both.CopiesTo = {{"", "support@house.example"}};
		World.Comes(Both);
		CHECK(Tickets().empty());
		CHECK_EQ(World.Received().back(), "unsorted bob@customer.example Both");
		CHECK_EQ(On(World.AsAdmin, "mail.received", "search", {{"domain", {{"subject", "=", "Both"}}}, {"fields", {"email_to"}}}).Body["records"][0]["email_to"], "also@house.example, support@house.example");
		// A default of a kind no field takes says so too, not as a fault of the server's.
		AddAddress("listed@house.example", R"({"urgent": [1]})");
		World.Comes(World.Letter("bob@customer.example", "Listed", "x", "listed@house.example"));
		const FJsonDoc Listed = ToSort(World.AsAdmin);
		CHECK(Listed.size() == 3 && Has(Listed[0]["reason"].get<std::string>(), "\"urgent\" is neither a whole number nor a text"));
	});

	Run("email in: each letter is saved by itself: one that cannot be placed takes nothing from the one before", []
	{
		FInWorld World;
		AddAddress("support@house.example", R"({"no_such_field": 1})");
		World.SendToBob();
		World.Deliver();
		FLetter Answer = World.Letter("bob@customer.example", "Re: O-own", "Seven.");
		Answer.References = {World.Office.Taken().at(0).Letter().MessageId};
		World.Box.Put(Mail::Wire::Compose(Answer));
		World.Box.Put(Mail::Wire::Compose(World.Letter("bob@customer.example", "Broken", "It broke.", "support@house.example")));
		World.Fetch();
		CHECK_EQ(CameOn(World.AsSal, World.Own).size(), 1u);
		CHECK_EQ(World.Received(), FStrings({"placed bob@customer.example Re: O-own", "unsorted bob@customer.example Broken"}));
		CHECK(World.Box.Read() == (std::vector<uint32_t>{1, 2}));
	});

	Run("email in: a letter of which nothing can be kept leaves why in the tray, and the next one is fetched", []
	{
		FInWorld World;
		World.Box.Put(Mail::Wire::Compose(World.Letter("bob@customer.example", "Keep me not", "x")));
		World.Comes(World.Letter("bob@customer.example", "Next", "x"));
		CHECK_EQ(World.Received(), FStrings({"unsorted  ", "unsorted bob@customer.example Next"}));
		const std::string Why = ToSort(World.AsAdmin)[1]["reason"].get<std::string>();
		CHECK(Has(Why, "could not be kept here") && Has(Why, "still in the mailbox") && Has(Why, "such a subject is not kept"));
		CHECK(World.Box.Read() == (std::vector<uint32_t>{1, 2}));
	});

	Run("email in: an answer that cannot be put on its record at one moment is put there at the next try, not in the tray", []
	{
		FInWorld World;
		World.SendToBob();
		World.Deliver();
		FLetter Answer = World.Letter("bob@customer.example", "Keep me at the second try", "Seven.");
		Answer.References = {World.Office.Taken().at(0).Letter().MessageId};
		World.Comes(Answer);
		CHECK_EQ(World.Received(), FStrings{"placed bob@customer.example Keep me at the second try"});
		CHECK_EQ(CameOn(World.AsSal, World.Own).size(), 1u); // once: what the first try did was taken back
		CHECK(ToSort(World.AsAdmin).empty());
	});

	Run("email in: what is too long is cut between two letters, never within one", []
	{
		FInWorld World;
		const std::string Long = "xy@" + Repeated("\xC3\xBC", 300) + ".example"; // the 500th byte is the second of a letter
		World.Box.Put("From: bob@customer.example\r\nTo: <" + Long + ">\r\nSubject: To many\r\n\r\nHello");
		World.Fetch();
		CHECK_EQ(World.Received(), FStrings{"unsorted bob@customer.example To many"});
		CHECK_EQ(On(World.AsAdmin, "mail.received", "search", {{"domain", FJsonDoc::array()}, {"fields", {"email_to"}}}).Body["records"][0]["email_to"], Long.substr(0, 499));
		World.SendToBob();
		World.Deliver();
		const std::string Sent = World.Office.Taken().at(0).Letter().MessageId, Said = "x" + Repeated("\xC3\xBC", 300);
		World.Box.Put("From: MAILER-DAEMON@customer.example\r\nReturn-Path: <>\r\nSubject: Undelivered\r\n\r\n" + Said + "\r\nMessage-ID: " + Sent + "\r\n");
		World.Fetch();
		CHECK_EQ(World.Letters().at(0), "exception 1 It came back: " + Said.substr(0, 499));
		CHECK_EQ(World.Received().back(), "ignored mailer-daemon@customer.example Undelivered");
	});

	Run("email in: an address with signs that mean something to the database is looked for as it is written", []
	{
		FInWorld World;
		AddAddress("support@house.example");
		AsSystem([](FEnv& Env)
		{
			for (int Nth = 10; Nth < 60; ++Nth) // enough of them, each as long as "ro\b", to stand before the one that is meant
			{
				Base::Create(Env["res.partner"], Env.Vals({{"name", "Other"}, {"email", std::string_view(Env.Hold("ot" + std::to_string(Nth) + "@customer.example"))}}));
			}
			Base::Create(Env["res.partner"], Env.Vals({{"name", "Percy"}, {"email", "%%@customer.example"}}));
			Base::Create(Env["res.partner"], Env.Vals({{"name", "Rob"}, {"email", "rob@customer.example"}}));
			Base::Create(Env["res.partner"], Env.Vals({{"name", "Slash"}, {"email", "ro\\b@customer.example"}}));
			Env.Commit();
		});
		for (const char* From : {"%%@customer.example", "RO\\b@customer.example", "bob@customer.example\\", "\\@customer.example"})
		{
			World.Box.Put("From: <" + std::string(From) + ">\r\nTo: support@house.example\r\nSubject: " + From + "\r\n\r\nHello");
		}
		World.Fetch();
		CHECK_EQ(Tickets(), FStrings({"%%@customer.example/Percy/0/1/My Company", "RO\\b@customer.example/Slash/0/1/My Company", "bob@customer.example\\//0/1/My Company", "\\@customer.example//0/1/My Company"}));
		CHECK_EQ(MailboxProblem(), "");
	});

	Run("email in: an address is written whole, and each makes one kind of record", []
	{
		const FInWorld World;
		const auto Wrongly = [&](const char* Address)
		{
			return Wrong(On(World.AsAdmin, "mail.alias", "create", {{"values", {{"alias_name", Address}, {"alias_model", "tmail.ticket"}}}}).Body);
		};
		CHECK(Has(Wrongly("support"), "written whole"));
		CHECK_EQ(Wrongly("support@house.example"), "");
		CHECK(Has(Wrongly("support@house.example"), "makes records already"));
	});

	Run("email in: a stranger gets a few words of ours back once a day, with none of their own, and a machine never", []
	{
		FInWorld World;
		World.Comes(World.Letter("adam@stranger.example", "First", "x"));
		World.Comes(World.Letter("Eve Buy-Now <eve@stranger.example>", "Buy this", "zebras"));
		World.Comes(World.Letter("eve@stranger.example", "Buy that", "then"));
		World.Comes(World.Letter("Eve+other@Stranger.example", "Buy more", "later")); // one mailbox still
		FLetter Machine = World.Letter("robot@stranger.example", "I am away", "until Monday");
		Machine.bAutomatic = true;
		World.Comes(Machine);
		World.Box.Put("From: news@stranger.example\r\nList-Id: <news.stranger.example>\r\nSubject: News\r\n\r\nRead this");
		World.Comes(World.Letter("NoReply@stranger.example", "Your order", "is none"));
		World.Deliver();
		const std::vector<Pretend::FTaken> Taken = World.Office.Taken();
		CHECK_EQ(Taken.size(), 2u);
		const FLetter Back = Taken.at(1).Letter();
		CHECK(Taken[1].To == "eve@stranger.example" && Back.bAutomatic && Back.Subject == "Your message was not delivered" && Has(Back.Text, "My Company"));
		const std::string Said = Back.Subject + Back.Text + Back.Html;
		CHECK(Back.To.at(0).Name.empty() && !Has(Said, "Buy") && !Has(Said, "zebras") && !Has(Said, "Eve"));
		CHECK(Back.References.size() == 1 && Has(Back.References[0], "@outside.example") && Has(Taken[1].Raw, "@outside.example>\r\nAuto-Submitted: auto-generated\r\n"));
		CHECK_EQ(World.Received(), FStrings({"returned adam@stranger.example First", "returned eve@stranger.example Buy this", "unsorted eve@stranger.example Buy that", "unsorted eve+other@stranger.example Buy more", "ignored robot@stranger.example I am away", "ignored news@stranger.example News",
		                                     "ignored noreply@stranger.example Your order"}));
		// No letter is hidden because its writer had a notice before: it is kept whole, for a person to sort.
		const FJsonDoc Kept = ToSort(World.AsAdmin);
		CHECK(Kept.size() == 2 && Kept[1]["body"] == "then" && Has(Kept[1]["reason"].get<std::string>(), "enough were sent back already"));
	});

	Run("email in: the addresses of one domain get five notices a day, and all together sixty an hour", []
	{
		FInWorld World;
		const auto Come = [&](int First, int Last, const char* Domain)
		{
			for (int Nth = First; Nth <= Last; ++Nth)
			{
				World.Box.Put(Mail::Wire::Compose(World.Letter("made-up" + std::to_string(Nth) + "@" + Domain, "x", "the words")));
			}
			World.Fetch();
			return World.Received().back();
		};
		CHECK_EQ(Come(1, 5, "one.example"), "returned made-up5@one.example x");
		CHECK_EQ(Come(6, 6, "one.example"), "unsorted made-up6@one.example x");
		CHECK_EQ(ToSort(World.AsAdmin)[0]["body"], "the words");
		CHECK_EQ(Come(7, 7, "sub.one.example"), "returned made-up7@sub.one.example x");
		CHECK_EQ(Come(8, 8, "o_e.example"), "returned made-up8@o_e.example x"); // another domain, though the database finds the first by it
		st_id First = 0;
		AsSystem([&](FEnv& Env)
		{ First = Base::Search(Env.Sudo()["mail.received"], FDomain{{"email_from", ST_EQ, "made-up1@one.example"}}).Id(); });
		PutRaw("mail_received", First, "create_date", FValue(Now().AddSeconds(-86401)));
		CHECK_EQ(Come(9, 9, "one.example"), "returned made-up9@one.example x"); // a day later
		for (int Nth = 0; Nth < 54; ++Nth)                                      // seven went back within the hour so far
		{
			World.Box.Put(Mail::Wire::Compose(World.Letter("made-up@domain" + std::to_string(Nth) + ".example", "x", "x")));
		}
		World.Fetch();
		CHECK_EQ(World.Received()[9 + 52], "returned made-up@domain52.example x");
		CHECK_EQ(World.Received()[9 + 53], "unsorted made-up@domain53.example x");
	});

	Run("email in: without a mail server nothing is sent back, and the letter stays to be sorted", []
	{
		FInWorld World;
		AsSystem([&](FEnv& Env)
		{
			Base::Unlink(Env["ir.mail_server"].Browse({World.MailServer}));
			Base::Unlink(Base::Search(Env.Sudo()["mail.received"], FDomain()));
			Env.Commit();
		});
		World.Comes(World.Letter("eve@stranger.example", "Hello", "x"));
		CHECK_EQ(World.Received(), FStrings{"unsorted eve@stranger.example Hello"});
		CHECK(Has(ToSort(World.AsAdmin)[0]["reason"].get<std::string>(), "no mail server to send it back through"));
	});
}

static void TrayTests()
{
	Run("email in: only who sorts emails sees those nobody could place", []
	{
		FInWorld World;
		World.Comes(World.Letter("bob@customer.example", "A question", "What now?"));
		CHECK_EQ(World.Received(), FStrings{"unsorted bob@customer.example A question"});
		CHECK(ToSort(World.AsSal).empty());
		const st_id Letter = ToSort(World.AsAdmin)[0]["id"].get<st_id>();
		CHECK(World.Call(World.AsSal, "mail.received", {Letter}, "action_put_aside").Status != 200);
		LetEverybodyRead("mail.model_mail_received"); // to see them is not yet to sort them
		CHECK_EQ(World.Call(World.AsSal, "mail.received", {Letter}, "action_put_aside").Status, 403);
		CHECK_EQ(World.Received(), FStrings{"unsorted bob@customer.example A question"});
		MakeSorter(World.Sal);
		const Server::FHeaders AsSal = LogIn("sal", SalPw);
		CHECK_EQ(ToSort(AsSal)[0]["body"], "What now?");
		CHECK_EQ(World.Call(AsSal, "mail.received", {Letter}, "action_put_aside").Status, 200);
		CHECK_EQ(ToSort(AsSal)[0]["state"], "aside");
	});

	Run("email in: a letter is put on a record the person sorting may read, with its files, and leaves the tray", []
	{
		FInWorld World;
		MakeSorter(World.Sal);
		const Server::FHeaders AsSal = LogIn("sal", SalPw);
		FLetter Letter = World.Letter("bob@customer.example", "A question", "What now?");
		Letter.Files = {{"plan.txt", "text/plain", "the plan"}};
		World.Comes(Letter);
		const st_id Id = ToSort(AsSal)[0]["id"].get<st_id>();
		const auto PutOn = [&](st_id Order)
		{
			const FRemote Chosen = On(AsSal, "mail.received", "write", {{"ids", {Id}}, {"values", {{"target_id", "sale.order," + std::to_string(Order)}}}});
			return Chosen.Status == 200 ? World.Call(AsSal, "mail.received", {Id}, "action_place") : Chosen;
		};
		CHECK(Has(Wrong(World.Call(AsSal, "mail.received", {Id}, "action_place").Body), "Choose the record"));
		CHECK(PutOn(World.Other).Status != 200); // Sam's order
		CHECK(CameOn(World.AsSam, World.Other).empty());
		CHECK_EQ(PutOn(World.Own).Body["result"], true);
		const FJsonDoc Came = CameOn(AsSal, World.Own);
		CHECK(Came.size() == 1 && Came[0]["body"] == "What now?" && Came[0]["attachment_ids"].size() == 1);
		AsSystem([](FEnv& Env) { // the message has it, and it is not kept twice
			const FRecordset Files = Base::Search(Env["ir.attachment"], FDomain{{"name", ST_EQ, "plan.txt"}});
			CHECK(Files.Num() == 1 && Files.Get("res_model").AsStr() == "sale.order.message" && Base::BytesOf(Files, 0, 100) == "the plan");
		});
		const FJsonDoc Sorted = ToSort(AsSal); // who sorted it sees that it is, and nobody else does
		CHECK(Sorted.size() == 1 && Sorted[0]["state"] == "placed" && Sorted[0]["body"].is_null());
		CHECK(ToSort(World.AsAdmin).empty());
		CHECK(PutOn(World.Own).Status != 200);
		FLetter Next = World.Letter("bob@customer.example", "Re: A question", "Well?");
		Next.References = {Letter.MessageId};
		World.Comes(Next);
		CHECK_EQ(CameOn(AsSal, World.Own).size(), 2u); // the next one finds it by itself
	});

	Run("email in: a letter in the tray becomes a record of a kind the person may make, or goes back", []
	{
		FInWorld World;
		MakeSorter(World.Sal);
		const Server::FHeaders AsSal = LogIn("sal", SalPw);
		World.Comes(World.Letter("bob@customer.example", "A question", "What now?"));
		World.Comes(World.Letter("bob@customer.example", "Another", "What then?"));
		const FJsonDoc Kept = ToSort(AsSal); // the newest first
		const st_id First = Kept[1]["id"].get<st_id>(), Second = Kept[0]["id"].get<st_id>();
		CHECK(Has(Wrong(World.Call(AsSal, "mail.received", {First}, "action_make").Body), "Choose what"));
		CHECK_EQ(On(AsSal, "mail.received", "write", {{"ids", {First}}, {"values", {{"new_kind", "tmail.ticket"}}}}).Status, 200);
		CHECK_EQ(World.Call(AsSal, "mail.received", {First}, "action_make").Body["result"], true);
		CHECK_EQ(Tickets(), FStrings{"A question/Bob/0/1/My Company"});
		CHECK_EQ(World.Call(AsSal, "mail.received", {Second}, "action_put_aside").Status, 200); // put aside it can still be sorted
		CHECK_EQ(World.Call(AsSal, "mail.received", {Second}, "action_return").Status, 200);
		World.Deliver();
		CHECK_EQ(World.Office.Taken().at(0).Letter().Subject, "Your message was not delivered");
		CHECK(ToSort(World.AsAdmin).empty());
		for (const char* Method : {"action_make", "action_return", "action_put_aside"})
		{
			CHECK(World.Call(AsSal, "mail.received", {First}, Method).Status != 200); // it is sorted
		}
	});
}

static void ReturnTests()
{
	Run("email in: a letter cannot be sent back to nobody, or without a mail server, and stays to be sorted", []
	{
		FInWorld World;
		const auto Return = [&]
		{ return World.Call(World.AsAdmin, "mail.received", {ToSort(World.AsAdmin)[0]["id"].get<st_id>()}, "action_return"); };
		World.Box.SaidSize = (size_t{50} << 20) + 1; // such a one is kept whoever wrote it
		World.Box.Put("To: answers@house.example\r\nSubject: Large\r\n\r\nx\r\n");
		World.Fetch();
		CHECK(Has(Wrong(Return().Body), "cannot be sent back"));
		World.Box.SaidSize = 0;
		World.Comes(World.Letter("bob@customer.example", "A question", "What now?"));
		World.Write("ir.mail_server", World.MailServer, {{"active", false}});
		CHECK(Has(Wrong(Return().Body), "cannot be sent back"));
		CHECK_EQ(World.Received(), FStrings({"unsorted  Large", "unsorted bob@customer.example A question"}));
		CHECK(World.Letters().empty());
	});

	Run("email in: when what is sent back is refused too, nobody is troubled with it", []
	{
		FInWorld World;
		MakeSorter(World.Sal);
		const Server::FHeaders AsSal = LogIn("sal", SalPw);
		World.Comes(World.Letter("bob@customer.example", "A question", "What now?"));
		CHECK_EQ(World.Call(AsSal, "mail.received", {ToSort(AsSal)[0]["id"].get<st_id>()}, "action_return").Status, 200);
		World.Office.Unknown = "bob@customer.example";
		const int64_t Before = EntriesOf(World.Sal);
		World.Deliver();
		CHECK(World.Letters().at(0).starts_with("exception 1 "));
		CHECK_EQ(EntriesOf(World.Sal), Before);
	});
}

static void ListenTests()
{
	// How long the mailboxes are listened to after they were read.
	static const auto ListenFor = [](const char* Seconds)
	{
		AsSystem([&](FEnv& Env)
		{
			Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("mail.listen_seconds", Seconds);
			Env.Commit();
		});
	};

	Run("email in: a mailbox where nothing comes is listened to without asking again, one that cannot tell is not", []
	{
		FInWorld World;
		Pretend::FMailbox Silent;
		Silent.Offers = "";
		AsSystem([&](FEnv& Env)
		{
			Base::Create(Env["fetchmail.server"], Env.Vals({{"name", "Other"}, {"email", "other@house.example"}, {"server", "127.0.0.1"}, {"port", int64_t{Silent.Port()}}, {"certificate", std::string_view(Silent.Certificate())}, {"user", "in"}, {"password", "secret"}}));
			Env.Commit();
		});
		ListenFor("2");
		World.Fetch();
		CHECK_EQ(World.Box.Listened(), 1);
		CHECK(Silent.Connections() == 1 && Silent.Listened() == 0);
		for (const char* Odd : {"1e3", "2x", "-5", "86401", "99999999999999999999"})
		{ // a number of seconds from none to a day, or none at all
			ListenFor(Odd);
			World.Fetch();
			CHECK_EQ(World.Box.Listened(), 1);
		}
	});

	Run("email in: a letter that comes while the mailbox is listened to is there at once, and a server that has to stop stops listening", []
	{
		FInWorld World;
		ListenFor("86400"); // a day: it ends because it is told to stop, never because its time was up, however busy the computer is
		AsSystem([](FEnv& Env)
		{
			Base::Write(Env.Ref("mail.ir_cron_mail_fetch"), Env.Vals({{"nextcall", Now().AddSeconds(-5)}}));
			Env.Commit();
		});
		std::string Problems;
		Core::Jobs::PlanDueActions(Problems);
		const std::optional<Core::Jobs::FTaken> Job = Core::Jobs::TakeNext(true);
		const auto Begin = std::chrono::steady_clock::now();
		const auto WaitFor = [&](const std::function<bool()>& bDone)
		{
			while (!bDone() && std::chrono::steady_clock::now() - Begin < std::chrono::minutes(10)) // longer than a busy computer keeps a thread waiting
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(50));
			}
			return bDone();
		};
		bool bThere = false;
		std::thread Post([&]
		{
			WaitFor([&]
			{ return World.Box.Listened() > 0; });
			World.Box.Put(Mail::Wire::Compose(World.Letter("bob@customer.example", "Now", "x")));
			bThere = WaitFor([&]
			{ return !World.Received().empty(); });
			Core::Jobs::Interrupt(true);
		});
		Core::Jobs::RunTaken(Job.value(), Problems);
		const auto Took = std::chrono::steady_clock::now() - Begin;
		Post.join();
		Core::Jobs::Interrupt(false);
		CHECK(bThere && Took < std::chrono::hours(1));
		CHECK_EQ(Problems, "");
	});
}

static void MailboxTests()
{
	Run("email in: a connection that breaks loses no letter before it, and one deleted meanwhile is passed over", []
	{
		FInWorld World;
		World.Box.BreaksAt = 2;
		World.Box.Put(Mail::Wire::Compose(World.Letter("bob@customer.example", "One", "x")));
		World.Comes(World.Letter("bob@customer.example", "Two", "x"));
		CHECK_EQ(World.Received(), FStrings{"unsorted bob@customer.example One"});
		CHECK(MailboxProblem() != "");
		World.Box.BreaksAt = 0;
		World.Box.Gone = 2;
		World.Fetch();
		CHECK(World.Received().size() == 1 && MailboxProblem() == "");
		World.Comes(World.Letter("bob@customer.example", "Three", "x"));
		CHECK_EQ(World.Received().back(), "unsorted bob@customer.example Three");
		// What each mailbox is like is saved by itself, whatever comes after it in the same work.
		World.Write("fetchmail.server", World.MailboxServer, {{"date", FValue()}});
		AsSystem([](FEnv& Env)
		{
			FetchLetters(Env["fetchmail.server"]);
			Env.Rollback();
			CHECK(!Base::Search(Env["fetchmail.server"], FDomain()).Get("date").IsNull());
		});
	});

	Run("email in: a mailbox whose password opens no more, or that says what is no text, says so and stops no other", []
	{
		FInWorld World;
		Pretend::FMailbox Second;
		AddMailbox(Second);
		const auto ComesToSecond = [&](const char* Subject)
		{
			Second.Put(Mail::Wire::Compose(World.Letter("bob@customer.example", Subject, "x")));
			World.Fetch();
			// Should nothing come, the test says what the second mailbox had against it.
			return World.Received().empty() ? "nothing came, and the second mailbox says: " + MailboxProblem("error_message", "id desc") : World.Received().back();
		};
		World.Write("fetchmail.server", World.MailboxServer, {{"user", "another"}}); // the password kept is for the name of before
		CHECK_EQ(ComesToSecond("One"), "unsorted bob@customer.example One");
		CHECK(Has(MailboxProblem(), "Type it again"));
		World.Write("fetchmail.server", World.MailboxServer, {{"user", "house"}});
		World.Fetch();
		CHECK_EQ(MailboxProblem(), "");
		World.Box.Says["LOGIN "] = "% NO not \xFF\xFE you\r\n";
		CHECK_EQ(ComesToSecond("Two"), "unsorted bob@customer.example Two");
		CHECK(Has(MailboxProblem(), "The mailbox said: NO not "));
	});

	Run("email in: each letter is saved before the next one is fetched", []
	{
		FInWorld World;
		std::atomic<int> Fetched = 0;
		std::atomic<size_t> SavedBefore = 0;
		World.Box.WhileFetched = [&](Pretend::FTalk&)
		{
			if (++Fetched == 2) // what another server, or this one after it fell, finds in the database by then
			{
				SavedBefore = ToSort(World.AsAdmin).size();
			}
		};
		World.Box.Put(Mail::Wire::Compose(World.Letter("bob@customer.example", "One", "x")));
		World.Box.Put(Mail::Wire::Compose(World.Letter("bob@customer.example", "Two", "x")));
		World.Fetch();
		CHECK(SavedBefore == 1 && World.Received().size() == 2);
	});

	Run("email in: a letter another server placed meanwhile is not placed again", []
	{
		FInWorld World;
		World.Box.WhileFetched = [&](Pretend::FTalk&)
		{
			World.Write("fetchmail.server", World.MailboxServer, {{"next_number", 2}}); // a server that was thought gone has read it
		};
		World.Box.Put("From: bob@customer.example\r\nSubject: Once\r\n\r\nIt has no name by which it would be known again.");
		World.Fetch();
		CHECK(World.Received().empty() && World.Box.Read().empty() && MailboxProblem() == "");
		World.Box.WhileFetched = nullptr;
		World.Comes(World.Letter("bob@customer.example", "Next", "x"));
		CHECK_EQ(World.Received(), FStrings{"unsorted bob@customer.example Next"});
	});

	Run("email in: at another server, or as another user, the mailbox is read from its own letters on; saved as it was, nothing is skipped", []
	{
		FInWorld World;
		World.Write("fetchmail.server", World.MailboxServer, {{"user", "house"}, {"server", "127.0.0.1"}}); // as it was (F49)
		World.Comes(World.Letter("bob@customer.example", "Meanwhile", "x"));
		CHECK_EQ(World.Received().size(), size_t(1));
		for (const auto& [Field, Value, Other] : std::vector<std::tuple<const char*, const char*, const char*>>{{"user", "house", "another"}, {"server", "127.0.0.1", "elsewhere.example"}})
		{
			const size_t Before = World.Received().size();
			World.Write("fetchmail.server", World.MailboxServer, {{Field, Other}});
			World.Write("fetchmail.server", World.MailboxServer, {{Field, Value}, {"password", "house password"}});
			World.Comes(World.Letter("bob@customer.example", "Older", "x")); // it was there before Strata looked
			CHECK_EQ(World.Received().size(), Before);
			World.Comes(World.Letter("bob@customer.example", "Newer", "x"));
			CHECK_EQ(World.Received().size(), Before + 1);
		}
	});
	Run("email in: what was in the mailbox before stays there, and one made anew says so", []
	{
		FInWorld World;
		World.Comes(World.Letter("bob@customer.example", "One", "x"));
		CHECK_EQ(World.Received().size(), 1u);
		World.Box.Edition = 8;
		World.Comes(World.Letter("bob@customer.example", "Two", "x"));
		CHECK_EQ(World.Received().size(), 1u);
		CHECK(Has(MailboxProblem("note"), "made anew"));
		World.Comes(World.Letter("bob@customer.example", "Three", "x"));
		CHECK_EQ(World.Received().back(), "unsorted bob@customer.example Three");
	});

	Run("email in: of a letter beyond fifty megabytes only the head is fetched", []
	{
		FInWorld World;
		World.Box.SaidSize = (size_t{50} << 20) + 1;
		World.Comes(World.Letter("eve@stranger.example", "Large", "the whole of it"));
		const FJsonDoc Kept = ToSort(World.AsAdmin);
		CHECK(Kept.size() == 1 && Kept[0]["subject"] == "Large" && Kept[0]["body"].is_null() && Has(Kept[0]["reason"].get<std::string>(), "too large"));
		World.Box.SaidSize = size_t{50} << 20;
		World.Comes(World.Letter("bob@customer.example", "Just not", "the whole of it"));
		CHECK_EQ(ToSort(World.AsAdmin)[0]["body"], "the whole of it");
	});

	Run("email in: a mailbox that lets nobody in says so on its form, and is read again when it does", []
	{
		FInWorld World;
		World.Box.Password = "another";
		World.Comes(World.Letter("bob@customer.example", "One", "x"));
		CHECK(MailboxProblem() != "" && World.Received().empty());
		const FRemote Tried = World.Call(World.AsAdmin, "fetchmail.server", {World.MailboxServer}, "test_connection");
		CHECK(Tried.Status != 200 && !Has(Tried.Body.dump(), "house password"));
		World.Box.Password = "house password";
		CHECK_EQ(World.Call(World.AsAdmin, "fetchmail.server", {World.MailboxServer}, "test_connection").Status, 200);
		World.Fetch();
		CHECK(MailboxProblem() == "" && World.Received().size() == 1);
		CHECK(World.Call(World.AsSal, "fetchmail.server", {World.MailboxServer}, "test_connection").Status != 200);
		LetEverybodyRead("mail.model_fetchmail_server"); // nor somebody who may see the mailbox and not change it
		CHECK_EQ(World.Call(World.AsSal, "fetchmail.server", {World.MailboxServer}, "test_connection").Status, 403);
	});

	Run("email in: letters are fetched only while there is a mailbox, and an upgrade leaves that as it is", []
	{
		const FInWorld World;
		const auto Fetching = []
		{
			bool bOn = false;
			AsSystem([&](FEnv& Env)
			{ bOn = Env.Ref("mail.ir_cron_mail_fetch").Get("active").AsBool(); });
			return bOn;
		};
		CHECK(Fetching());
		std::string ErrorText;
		CHECK(Host::Upgrade({"mail"}, ErrorText));
		CHECK(Fetching()); // an upgrade loads the job again and leaves it running
		World.Write("fetchmail.server", World.MailboxServer, {{"active", false}});
		CHECK(!Fetching());
		World.Write("fetchmail.server", World.MailboxServer, {{"active", true}});
		CHECK(Fetching());
		AsSystem([](FEnv& Env)
		{
			Base::Write(Env.Ref("mail.ir_cron_mail_fetch"), Env.Vals({{"active", false}}));
			Env.Commit();
		});
		World.Write("fetchmail.server", World.MailboxServer, {{"name", "Ours still"}});
		CHECK(!Fetching()); // somebody stopped it by hand: another name does not start it again
		CHECK(Host::Upgrade({"mail"}, ErrorText));
		CHECK(!Fetching()); // nor does an upgrade
		World.Write("fetchmail.server", World.MailboxServer, {{"active", true}});
		AsSystem([&](FEnv& Env)
		{
			Base::Unlink(Env["fetchmail.server"].Browse({World.MailboxServer}));
			Env.Commit();
		});
		CHECK(!Fetching());
	});
}

static const FArea GArea("email in", {}, []
{
	AnswerTests();
	PlaceTests();
	TrayTests();
	ReturnTests();
	MailboxTests();
	ListenTests();
});
