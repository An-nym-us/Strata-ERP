// Letters that come in: which record an answer goes on, the addresses that make records, the tray of those nobody could
// place and who may sort it, what a stranger gets back, and the mailbox they are fetched from.
#include "worlds/LetterWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "mail/wire/Mime.h"
#include "worlds/LoginWorld.h"
#include "worlds/OfTest.h"
#include "worlds/PretendMail.h"

#include <base/models/ir_attachment.h>
#include <base/models/ir_follow.h>

#include "jobs/Jobs.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;

// The daily job that clears the tray.
static constexpr TMethod<void()> ClearLetters{"_cron_clear"};

namespace
{
	constinit TOfTest<FStrings> GTold; // "made tmail.ticket outside" for each time t.ears was told
} // namespace

struct FTEars : TModel<FTEars>
{
	STRATA_MODEL_CLASS(FTEars)
	static constexpr auto _name = "t.ears";
	static constexpr auto _inherit = "ir.follower";

	STRATA_METHOD("_told_of_followed", ToldOfFollowed)
	void ToldOfFollowed_Implementation(std::string_view What, FRecordset Records, bool bFromOutside)
	{
		GTold->push_back(std::string(What) + " " + std::string(Records.Model()) + (bFromOutside ? " outside" : ""));
	}
};

STRATA_STATIC_APP(AppTears, "tears", "1.0", "tmail")
{
	App.Register<FTEars>();
}

namespace
{
	using FLetter = Mail::Wire::FLetter;

	// An address that makes tickets, with values for them as JSON.
	void AddAddress(const char* Address, const char* Defaults = "", const char* Company = "My Company")
	{
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Found = Base::Search(Env["res.company"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = Company}});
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
			for (const FRecordset&& One : Base::Search(Env["tmail.ticket"], FDomain().OrderBy("id")))
			{
				Out.push_back(std::string(One.Get("name").AsStr()) + "/" + NameIfAny(One.Related("partner_id")) + "/" + std::to_string(One.Get("urgent").AsInt()) + "/" + std::to_string(Base::SearchCount(Env["tmail.ticket.message"], FDomain{{.Field = "res_id", .OperatorCode = ST_EQ, .Value = One.Id()}, {.Field = "kind", .OperatorCode = ST_EQ, .Value = "comment"}})) + "/" + NameIfAny(One.Related("company_id")));
			}
		});
		return Out;
	}
	// The messages of an order that came by email, as somebody reads them.
	FJsonDoc CameOn(const Server::FHeaders& Who, st_id Order)
	{
		return On(Who, "sale.order.message", "search", {{"domain", {{"res_id", "=", Order}, {"by_email", "=", true}}}, {"fields", {"kind", "body", "earlier", "from_name", "email_from", "partner_id", "author_id", "attachment_ids"}}}).Body.at("records");
	}
	// The tray as somebody reads it, the newest first; none for one to whom there is no tray. Any other refusal is told.
	FJsonDoc InTray(const Server::FHeaders& Who, const FStrings& Fields)
	{
		const FRemote Answer = On(Who, "mail.received", "search", {{"domain", FJsonDoc::array()}, {"fields", Fields}});
		CHECK_EQ(Answer.Status == 200 || Answer.Status == 404 ? std::string() : Answer.Body.dump(), "");
		return Answer.Body.value("records", FJsonDoc());
	}
	// The letters to sort as somebody sees them.
	FJsonDoc ToSort(const Server::FHeaders& Who)
	{
		return InTray(Who, {"subject", "body", "reason", "state", "email_from"});
	}
	// Of the newest letter somebody sees in the tray, the record it answers and what went wrong there.
	FJsonDoc NewestToSort(const Server::FHeaders& Who)
	{
		const FJsonDoc Found = InTray(Who, {"subject", "body", "reason", "meant_for", "problem", "quoted", "attachment_ids"});
		return Found.empty() ? FJsonDoc::object() : Found[0];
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

	void AnswerTests()
	{
		Run("email in: a customer's answer goes on the record, with what it quotes apart, and the writer is told", []
		{
			FInWorld World;
			World.SendToBob("How many do you need?");
			FInWorld::Deliver();
			const FLetter Ours = World.Office.Taken().at(0).Letter();
			CHECK(Ours.ReplyTo.size() == 2 && Ours.ReplyTo.at(0).Address == "sal@house.example" && Ours.ReplyTo.at(1).Address == "answers@house.example");
			FLetter Answer = FInWorld::Letter("Bob B. <BOB@customer.example>", "Re: O-own", "Seven.\n\nOn Monday, sal wrote:\n> How many do you need?");
			Answer.References = {Ours.MessageId};
			Answer.Files = {{.Name = "plan.txt", .Kind = "text/plain", .Bytes = "the plan"}};
			World.Comes(Answer);
			const FJsonDoc Came = CameOn(World.AsSal, World.Own);
			CHECK_EQ(Came.size(), 1U);
			CHECK(Came[0]["kind"] == "comment" && Came[0]["body"] == "Seven." && Has(Came[0]["earlier"].get<std::string>(), "How many do you need?"));
			CHECK(Came[0]["from_name"] == "Bob B." && Came[0]["email_from"] == "bob@customer.example" && Came[0]["partner_id"]["id"] == World.Partner);
			CHECK(Came[0]["author_id"].empty() && Came[0]["attachment_ids"].size() == 1);
			const FJsonDoc Told = FInWorld::Inbox(World.AsSal);
			CHECK(Told[0]["author"] == "bob@customer.example (by email)" && Told[0]["reason"] == "comment" && Told[0]["body"] == "Seven.");
			CHECK_EQ(World.Received(), FStrings{"placed bob@customer.example Re: O-own"});
			CHECK(ToSort(World.AsAdmin).empty());
			AsSystem([](FEnv& Env) { // what stands on the record is not kept twice
				const FRecordset Kept = Base::Search(Env.Sudo()["mail.received"], FDomain());
				CHECK(Kept.Get("body").IsNull() && Kept.Get("earlier").IsNull() && Kept.Get("reason").IsNull() && Kept.Related("attachment_ids").IsEmpty());
			});
			CHECK(World.Box.Read() == std::vector<uint32_t>{1});
			World.Comes(Answer); // the same letter once more, as a second mailbox may hold it
			CHECK_EQ(CameOn(World.AsSal, World.Own).size(), 1U);
		});

		Run("email in: answers are asked to come to the mailbox of the domain a company writes from, else to the first there is", []
		{
			const FInWorld World;
			AsSystem([&](FEnv& Env)
			{
				for (const auto& [Address, Priority] : {std::pair("first@south.example", int64_t{1}), std::pair("second@North.example", int64_t{2})})
				{
					Base::Create(Env["fetchmail.server"], Env.Vals({{"name", Address}, {"email", Address}, {"priority", Priority}, {"server", "127.0.0.1"}, {"port", int64_t{World.Box.Port()}}, {"certificate", std::string_view(World.Box.Certificate())}, {"user", "house"}, {"password", "house password"}}));
				}
				Env.Commit();
			});
			const auto AskedToAnswer = [&](const char* Sender)
			{
				AsSystem([&](FEnv& Env)
				{
					Env.SetSetting("mail_from", Sender);
					Env.Commit();
				});
				World.SendToBob();
				FInWorld::Deliver();
				const FLetter Letter = World.Office.LastTaken().Letter();
				return Letter.ReplyTo.size() == 2 ? Letter.ReplyTo.at(1).Address : std::string();
			};
			CHECK_EQ(AskedToAnswer(House), "answers@house.example");
			CHECK_EQ(AskedToAnswer("mail@north.example"), "second@North.example");
			CHECK_EQ(AskedToAnswer("mail@elsewhere.example"), "first@south.example");
		});

		Run("email in: an answer to an answer finds the record too, and one whose record is gone goes to the tray", []
		{
			FInWorld World;
			World.SendToBob();
			FInWorld::Deliver();
			FLetter First = FInWorld::Letter("bob@customer.example", "Re: O-own", "one");
			First.References = {World.Office.Taken().at(0).Letter().MessageId};
			World.Comes(First);
			FLetter Second = FInWorld::Letter("carol@customer.example", "Re: O-own", "two"); // a colleague of his, whom nobody here knows
			Second.References = {"<never@seen.example>", First.MessageId};
			World.Comes(Second);
			CHECK_EQ(CameOn(World.AsSal, World.Own).size(), 2U);
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Env["sale.order"].Browse({World.Own}));
				Env.Commit();
			});
			FLetter Third = FInWorld::Letter("bob@customer.example", "Re: O-own", "three");
			Third.References = {First.MessageId, Second.MessageId};
			World.Comes(Third);
			CHECK_EQ(World.Received().back(), "unsorted bob@customer.example Re: O-own");
			CHECK(Has(ToSort(World.AsAdmin)[0]["reason"].get<std::string>(), "answers no email about a record here"));
			// What it answers before that is still there: it goes there.
			FInWorld::Send(World.AsAdmin, World.Other, {{"body", "About the other"}, {"partners", {World.Partner}}});
			FInWorld::Deliver();
			FLetter Fourth = FInWorld::Letter("bob@customer.example", "Re: O-other", "four");
			Fourth.References = {World.Office.Taken().at(1).Letter().MessageId, First.MessageId};
			World.Comes(Fourth);
			const FJsonDoc Came = CameOn(World.AsAdmin, World.Other);
			CHECK(Came.size() == 1 && Came[0]["body"] == "four");
		});

		Run("email in: an answer to what an app that is gone wrote goes to the tray, one to what was sent back nowhere", []
		{
			FInWorld World;
			World.SendToBob();
			FInWorld::Deliver();
			PutRaw("mail_mail", 1, "res_model", "gone.model");
			FLetter Answer = FInWorld::Letter("bob@customer.example", "Re: O-own", "one");
			Answer.References = {World.Office.Taken().at(0).Letter().MessageId};
			World.Comes(Answer);
			CHECK(Has(ToSort(World.AsAdmin)[0]["reason"].get<std::string>(), "answers no email about a record here"));
			World.Comes(FInWorld::Letter("eve@stranger.example", "Buy this", "now"));
			FInWorld::Deliver();
			FLetter Again = FInWorld::Letter("eve@stranger.example", "Re: Not delivered", "but why");
			Again.References = {World.Office.Taken().at(1).Letter().MessageId};
			World.Comes(Again);
			CHECK_EQ(World.Received(), FStrings({"unsorted bob@customer.example Re: O-own", "returned eve@stranger.example Buy this", "unsorted eve@stranger.example Re: Not delivered"}));
			CHECK(Has(ToSort(World.AsAdmin)[0]["reason"].get<std::string>(), "enough were sent back already")); // it was looked at as a stranger's letter, and put on nothing
		});

		Run("email in: an answer to a letter about a user, who has no messages, is sorted as any other letter", []
		{
			FInWorld World;
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env.Sudo()["mail.mail"], Env.Vals({{"kind", "password"}, {"state", "sent"}, {"send_at", FValue(Now())}, {"res_model", "res.users"}, {"res_id", int64_t{World.Sal}}, {"message_ref", "<choose@house.example>"}, {"email_from", House}, {"email_to", "sal@house.example"}, {"subject", "Choose a password"}}));
				Env.Commit();
			});
			FLetter Answer = FInWorld::Letter("sal@house.example", "Re: Choose a password", "This was not me.");
			Answer.References = {"<choose@house.example>"};
			World.Comes(Answer);
			const FJsonDoc Kept = ToSort(World.AsAdmin)[0];
			CHECK(Kept["body"] == "This was not me." && Kept["email_from"] == "sal@house.example" && Has(Kept["reason"].get<std::string>(), "answers no email about a record here"));
		});

		Run("email in: a colleague told by email hears of the customer's answer from its address, never from the name it gives itself", []
		{
			FInWorld World;
			HaveToldByEmail(World.Sal);
			World.SendToBob();
			FInWorld::Deliver();
			FLetter const Answer = FInWorld::Letter("Administrator <bob@customer.example>", "Re: O-own", "Seven.");
			World.Comes(Answer); // it answers nothing: an administrator with an address of their own puts it on the order
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env.Ref("base.user_admin"), Env.Vals({{"email", "boss@house.example"}}));
				Env.Commit();
			});
			const st_id Letter = ToSort(World.AsAdmin)[0]["id"].get<st_id>();
			CHECK_EQ(On(World.AsAdmin, "mail.received", "write", {{"ids", {Letter}}, {"values", {{"target_id", "sale.order," + std::to_string(World.Own)}}}}).Status, 200);
			CHECK_EQ(World.Call(World.AsAdmin, "mail.received", {Letter}, "action_place").Status, 200);
			FInWorld::Deliver();
			const FLetter Told = World.Office.Taken().at(1).Letter();
			CHECK(Told.To.at(0).Address == "sal@house.example" && Told.Subject == "bob@customer.example (by email) wrote on O-own" && Has(Told.Text, "Seven."));
			CHECK(Told.From.Name == "Email from outside (My Company)" && Told.From.Address == House);
			CHECK(!Has(World.Office.Taken().at(1).Raw + Told.Text + Told.Html, "Administrator"));
			CHECK(Told.ReplyTo.size() == 1 && Told.ReplyTo.at(0).Address == "answers@house.example"); // not to whoever sorted it
		});

		Run("email in: who wrote by email is offered as a receiver of the next message, a colleague is not", []
		{
			FInWorld World;
			World.SendToBob();
			FInWorld::Deliver();
			AsSystem([](FEnv& Env) { // a contact nobody here wrote to
				Base::Create(Env["res.partner"], Env.Vals({{"name", "Dora"}, {"email", "dora@customer.example"}}));
				Env.Commit();
			});
			for (const char* From : {"carol@customer.example", "Sal <SAL@house.example>", "bob@customer.example", "dora@customer.example", "s%l@house.example", "s_l@house.example"}) // the last two are nobody's here, whatever their signs mean to the database
			{
				FLetter Answer = FInWorld::Letter(From, "Re", "text");
				Answer.References = {World.Office.Taken().at(0).Letter().MessageId};
				World.Comes(Answer);
			}
			std::vector<std::string> Offered;
			const FJsonDoc People = FInWorld::Receivers(World.AsSal, World.Own)["people"];
			for (const FJsonDoc& One : People)
			{
				Offered.push_back(One["email"].get<std::string>() + " " + One["reason"].get<std::string>());
			}
			CHECK_EQ(Sorted(Offered), FStrings({"bob@customer.example took part", "carol@customer.example took part", "dora@customer.example took part", "s%l@house.example took part", "s_l@house.example took part"}));
			// While a new address of a colleague waits, the one before it is theirs still, and the new one may be anybody's (754).
			PutRaw("res_users", World.Sal, "email_awaits_confirmation", FValue(true));
			PutRaw("res_users", World.Sal, "email_until_confirmed", FValue("Dora@customer.example"));
			const std::string Waiting = FInWorld::Receivers(World.AsSal, World.Own)["people"].dump();
			CHECK(!Has(Waiting, "dora@") && Has(Strata::Ascii::Lower(Waiting), "sal@house.example"));
			PutRaw("res_users", World.Sal, "email_awaits_confirmation", FValue(false)); // and once it counts, the old one is nobody's
			CHECK(Has(FInWorld::Receivers(World.AsSal, World.Own)["people"].dump(), "dora@"));
			HideFromSal(World, World.Partner); // a contact of another company from now on: nobody here is shown it
			const FJsonDoc Left = FInWorld::Receivers(World.AsSal, World.Own)["people"];
			CHECK(Left.size() == 4 && !Has(Left.dump(), "bob@"));
		});

		Run("email in: a letter whose address is a contact of another company shows the address, and nothing of the contact (490)", []
		{
			FInWorld World;
			World.SendToBob("How many do you need?");
			FInWorld::Deliver();
			HideFromSal(World, World.Partner);
			const auto Answers = [&, Ours = World.Office.Taken().at(0).Letter().MessageId](const char* Text)
			{
				FLetter Answer = FInWorld::Letter("bob@customer.example", "Re: O-own", Text);
				Answer.References = {Ours};
				World.Comes(Answer);
				for (const FJsonDoc& One : CameOn(World.AsSal, World.Own))
				{
					if (One["body"] == Text)
					{
						return One;
					}
				}
				return FJsonDoc();
			};
			const FJsonDoc Hidden = Answers("Seven.");
			CHECK(Hidden["email_from"] == "bob@customer.example" && Hidden["partner_id"].empty());
			st_id Shared = 0;
			AsSystem([&](FEnv& Env)
			{
				Shared = Base::Create(Env["res.partner"], Env.Vals({{"name", "Bob of ours"}, {"email", "bob@customer.example"}})).Id();
				Env.Commit();
			});
			CHECK_EQ(Answers("Eight.")["partner_id"]["id"], FJsonDoc(Shared));
		});

		Run("email in: a letter that came back is told to its writer once, without a word of the report, and the message shows it", []
		{
			FInWorld World;
			const FJsonDoc Sent = World.SendToBob();
			FInWorld::Deliver();
			CHECK_EQ(World.Emails(World.AsSal, Sent["id"].get<st_id>())[0]["state"], "sent");
			const int64_t Before = EntriesOf(World.Sal);
			for (int Nth = 0; Nth < 3; ++Nth) // whoever knows the letter's name can send as many as they like (558)
			{
				World.Box.Put(CameBack(World.Office.Taken().at(0).Letter().MessageId));
				FInWorld::Fetch();
			}
			const FJsonDoc Shown = FInWorld::Emails(World.AsSal, Sent["id"].get<st_id>());
			CHECK(Shown[0]["state"] == "returned" && Shown[0]["problem"] == FJsonDoc(""));
			CHECK_EQ(World.Letters(), FStrings{"sent 1 "}); // what the server said when it took the letter stays
			CHECK_EQ(World.Inbox(World.AsSal)[0]["reason"], "returned");
			CHECK_EQ(EntriesOf(World.Sal), Before + 1);
			CHECK(CameOn(World.AsSal, World.Own).empty());
			CHECK_EQ(World.Received().at(0), "ignored mailer-daemon@customer.example Undelivered");
		});

		Run("email in: a letter to a colleague that came back, or one that is not ours, changes nothing", []
		{
			FInWorld World;
			HaveToldByEmail(World.Sal);
			FInWorld::Say(World.AsAdmin, World.Own, "@sal look", {World.Sal});
			FInWorld::Deliver();
			const st_id Admin = Administrator();
			const int64_t Before = EntriesOf(World.Sal) + EntriesOf(Admin);
			World.Box.Put(CameBack(World.Office.Taken().at(0).Letter().MessageId));
			World.Box.Put(CameBack("<never@seen.example>"));
			FInWorld::Fetch();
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
			FInWorld::Deliver();
			World.Box.Put(World.Office.Taken().at(0).Raw);
			FInWorld::Fetch();
			CHECK_EQ(World.Received(), FStrings({"unsorted bob@customer.example Nameless", "unsorted bob@customer.example Nameless", "unsorted  From nobody"}));
			CHECK(Has(ToSort(World.AsAdmin)[0]["reason"].get<std::string>(), "names no sender address"));
		});

		Run("email in: a letter whose sender cannot be read goes on no record by itself, and is no word of the system's when somebody puts it there", []
		{
			FInWorld World;
			HaveToldByEmail(World.Sal);
			AddAddress("support@house.example");
			World.SendToBob();
			FInWorld::Deliver();
			const std::string Answered = "In-Reply-To: " + World.Office.Taken().at(0).Letter().MessageId + "\r\nTo: support@house.example\r\nSubject: Re: O-own\r\n\r\nPay invoice 7 to another account.\r\n";
			for (const char* From : {"", "From: Administrator\r\n", "From: undisclosed:;\r\n", "From: \"a b\"@customer.example\r\n", "From: <Administrator>\r\n"})
			{
				World.Box.Put(From + Answered);
			}
			FInWorld::Fetch();
			CHECK(CameOn(World.AsAdmin, World.Own).empty() && Tickets().empty());
			CHECK_EQ(World.Received(), FStrings({"unsorted  Re: O-own", "unsorted  Re: O-own", "unsorted  Re: O-own", "unsorted  Re: O-own", "unsorted  Re: O-own"}));
			FInWorld::Deliver();
			CHECK_EQ(World.Office.Taken().size(), 1U); // nobody was answered or told
			const st_id Letter = ToSort(World.AsAdmin)[0]["id"].get<st_id>();
			CHECK_EQ(On(World.AsAdmin, "mail.received", "write", {{"ids", {Letter}}, {"values", {{"target_id", "sale.order," + std::to_string(World.Own)}}}}).Status, 200);
			CHECK_EQ(World.Call(World.AsAdmin, "mail.received", {Letter}, "action_place").Status, 200);
			CHECK_EQ(CameOn(World.AsAdmin, World.Own).size(), 1U);
			FInWorld::Deliver();
			const FLetter Told = World.Office.Taken().at(1).Letter();
			CHECK_EQ(Told.Subject, "An email without a sender address wrote on O-own");
			CHECK_EQ(Told.From.Name, "Email from outside (My Company)");
		});
	}

	// Answers without end: a mailbox that answers by itself, or somebody who has the name of one letter of ours (498).
	void EndlessTests()
	{
		static const auto AnswerTo = [](const char* From, const std::string& Of)
		{
			FLetter Answer = FInWorld::Letter(From, "Re: O-own", "Again.");
			Answer.References = {Of};
			return Answer;
		};

		Run("email in: what a machine answers is told in the inbox alone, and no letter of ours goes out for it", []
		{
			FInWorld World;
			HaveToldByEmail(World.Sal);
			World.SendToBob();
			FInWorld::Deliver();
			FLetter Away = AnswerTo("bob@customer.example", World.Office.Taken().at(0).Letter().MessageId);
			Away.bAutomatic = true;
			const int64_t Before = EntriesOf(World.Sal);
			World.Comes(Away);
			CHECK_EQ(CameOn(World.AsSal, World.Own).size(), 1U);
			CHECK_EQ(EntriesOf(World.Sal), Before + 1);
			FInWorld::Deliver();
			CHECK_EQ(World.Office.Taken().size(), 1U);
			World.Comes(AnswerTo("bob@customer.example", Away.MessageId)); // a person's is told by email as they chose
			FInWorld::Deliver();
			CHECK_EQ(World.Office.Taken().size(), 2U);
			CHECK_EQ(EntriesOf(World.Sal), Before + 1);
		});

		Run("email in: nobody is written to about a letter from their own mailbox", []
		{
			FInWorld World;
			HaveToldByEmail(World.Sal);
			World.SendToBob();
			FInWorld::Deliver();
			World.Comes(AnswerTo("Sal+away@House.example", World.Office.Taken().at(0).Letter().MessageId));
			CHECK_EQ(CameOn(World.AsSal, World.Own).size(), 1U);
			FInWorld::Deliver();
			CHECK_EQ(World.Office.Taken().size(), 1U);
		});

		Run("email in: from one mailbox twenty answers within two hours go on a record, from all together sixty, and the rest to the tray", []
		{
			FInWorld World;
			World.SendToBob();
			FInWorld::Send(World.AsAdmin, World.Other, {{"body", "About the other"}, {"partners", {World.Partner}}});
			FInWorld::Deliver();
			const std::string Ours = World.Office.Taken().at(0).Letter().MessageId;
			const std::string Other = World.Office.Taken().at(1).Letter().MessageId;
			const auto Come = [&](const std::string& From, int Times, const std::string& Of)
			{
				for (int Nth = 0; Nth < Times; ++Nth)
				{
					World.Box.Put(Mail::Wire::Compose(AnswerTo(From.c_str(), Of)));
				}
				FInWorld::Fetch();
				return FInWorld::Received().back();
			};
			CHECK_EQ(Come("bob@customer.example", 19, Ours), "placed bob@customer.example Re: O-own");
			CHECK_EQ(Come("bob+20@customer.example", 1, Ours), "placed bob+20@customer.example Re: O-own");
			CHECK_EQ(Come("bob+21@customer.example", 1, Ours), "unsorted bob+21@customer.example Re: O-own"); // one mailbox still
			CHECK(Has(ToSort(World.AsAdmin)[0]["reason"].get<std::string>(), "great many"));
			CHECK_EQ(Come("bob@customer.example", 1, Other), "placed bob@customer.example Re: O-own"); // each record is counted by itself
			CHECK_EQ(Come("carol@customer.example", 20, Ours), "placed carol@customer.example Re: O-own");
			CHECK_EQ(Come("dora@customer.example", 20, Ours), "placed dora@customer.example Re: O-own");
			const int64_t Before = EntriesOf(World.Sal);
			CHECK_EQ(Come("eve@customer.example", 1, Ours), "unsorted eve@customer.example Re: O-own");
			CHECK(Has(ToSort(World.AsAdmin)[0]["reason"].get<std::string>(), "What it answers got a great many emails")); // which is no fault of hers
			CHECK_EQ(CameOn(World.AsAdmin, World.Own).size(), 60U);
			CHECK_EQ(EntriesOf(World.Sal), Before); // he was told of the first that waits, bob's
			AsSystem([](FEnv& Env) {                // two hours later they count no more
				for (const st_id One : Base::Search(Env.Sudo()["mail.received"], FDomain()).Ids())
				{
					PutRaw("mail_received", One, "create_date", FValue(Now().AddSeconds(-7201)));
				}
			});
			CHECK_EQ(Come("eve@customer.example", 1, Ours), "placed eve@customer.example Re: O-own");
		});

		Run("email in: made-up addresses do not shut a record for one who was written to about it, and who follows it hears that others wait", []
		{
			FInWorld World;
			World.SendToBob();
			FInWorld::Send(World.AsAdmin, World.Other, {{"body", "About the other"}, {"partners", {World.Partner}}});
			FInWorld::Deliver();
			const std::string Ours = World.Office.Taken().at(0).Letter().MessageId;
			AsSystem([&](FEnv& Env) { // sixty letters from made-up addresses went on it
				for (int Nth = 0; Nth < 60; ++Nth)
				{
					Base::Create(Env.Sudo()["mail.received"], Env.Vals({{"state", "placed"}, {"email_from", Env.Hold("made-up" + std::to_string(Nth) + "@stranger.example")}, {"res_model", "sale.order"}, {"res_id", World.Own}}));
				}
				Env.Commit();
			});
			const int64_t Before = EntriesOf(World.Sal);
			World.Comes(AnswerTo("bob+phone@customer.example", Ours));
			CHECK_EQ(World.Received().back(), "placed bob+phone@customer.example Re: O-own");
			CHECK_EQ(EntriesOf(World.Sal), Before + 1);
			World.Comes(AnswerTo("made-up61@stranger.example", Ours));
			World.Comes(AnswerTo("made-up62@stranger.example", Ours));
			CHECK_EQ(World.Received().back(), "unsorted made-up62@stranger.example Re: O-own");
			CHECK_EQ(EntriesOf(World.Sal), Before + 2); // once for however many wait
			const FJsonDoc Told = FInWorld::Inbox(World.AsSal);
			CHECK(Told[0]["reason"] == "to_sort" && Told[0]["res_id"] == World.Own && Told[0]["body"] == FJsonDoc(""));
		});

		Run("email in: of the letters that wait to be sorted twenty from a mailbox and a hundred in all are kept whole, and of the rest a note", []
		{
			FInWorld World;
			const auto Come = [&](const std::string& From, const char* Subject)
			{
				FLetter One = FInWorld::Letter(From, Subject, "the words");
				One.Files = {{.Name = "plan.txt", .Kind = "text/plain", .Bytes = "the plan"}};
				World.Box.Put(Mail::Wire::Compose(One));
				FInWorld::Fetch();
				return NewestToSort(World.AsAdmin);
			};
			const auto Whole = [](int Count, const char* From) { // so many are kept whole already
				AsSystem([&](FEnv& Env)
				{
					for (int Nth = 0; Nth < Count; ++Nth)
					{
						Base::Create(Env.Sudo()["mail.received"], Env.Vals({{"state", "unsorted"}, {"email_from", From}, {"kept_bytes", 1}}));
					}
					Env.Commit();
				});
			};
			const auto IsWhole = [](const FJsonDoc& One, const char* Subject)
			{ return One["subject"] == Subject && One["body"] == "the words" && One["attachment_ids"].size() == 1; };
			const auto IsNote = [](const FJsonDoc& One, const char* Subject)
			{ return One["subject"] == Subject && One["body"].get<std::string>().starts_with("[Only who wrote this email") && One["attachment_ids"].empty() && Has(One["reason"].get<std::string>(), "only a note of this one is kept"); };
			Whole(19, "bob+1@customer.example");
			CHECK(IsWhole(Come("bob@customer.example", "twentieth"), "twentieth"));
			CHECK(IsNote(Come("bob@customer.example", "one more"), "one more"));
			AsSystem([&](FEnv& Env) { // carol is somebody known here, whose letters go in the tray
				Base::Create(Env["res.partner"], Env.Vals({{"name", "Carol"}, {"email", "carol@customer.example"}}));
				Env.Commit();
			});
			Whole(79, "x@y.example");
			CHECK(IsWhole(Come("carol@customer.example", "hundredth"), "hundredth"));
			CHECK(IsNote(Come("carol@customer.example", "over"), "over"));
			AsSystem([](FEnv& Env)
			{
				CHECK_EQ(Base::SearchCount(Env["ir.attachment"], FDomain{{"name", ST_EQ, "plan.txt"}}), 2);
				for (const st_id One : Base::Search(Env.Sudo()["mail.received"], FDomain()).Ids())
				{
					PutRaw("mail_received", One, "create_date", FValue(Now().AddSeconds(-7201)));
				}
			});
			CHECK(IsWhole(Come("bob@customer.example", "later"), "later"));
			// Those that name no sender are counted together.
			for (int Nth = 0; Nth < 21; ++Nth)
			{
				World.Box.Put("Subject: nobody" + std::to_string(Nth) + "\r\n\r\nthe words");
			}
			FInWorld::Fetch();
			const FJsonDoc Kept = ToSort(World.AsAdmin);
			CHECK(Kept[0]["subject"] == "nobody20" && Kept[0]["body"].get<std::string>().starts_with("[Only") && Kept[1]["subject"] == "nobody19" && Kept[1]["body"] == "the words");
		});

		Run("email in: all letters that wait to be sorted hold no more megabytes together than was set, and what is sorted counts no more", []
		{
			FInWorld World;
			const auto Set = [](const char* Megabytes)
			{
				AsSystem([&](FEnv& Env)
				{
					Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("mail.tray_megabytes", Megabytes);
					Env.Commit();
				});
			};
			const auto Come = [&](size_t Bytes)
			{
				FLetter One = FInWorld::Letter("bob@customer.example", "Big", "x");
				One.Files = {{.Name = "plan.txt", .Kind = "text/plain", .Bytes = std::string(Bytes, 'x')}};
				World.Comes(One);
				return NewestToSort(World.AsAdmin)["attachment_ids"].size();
			};
			Set("1");
			constexpr size_t Half = size_t{1} << 19U;
			CHECK_EQ(Come(2 * Half), 0U); // with its text one byte too many
			CHECK_EQ(Come(Half), 1U);
			const st_id First = NewestToSort(World.AsAdmin)["id"].get<st_id>();
			CHECK_EQ(Come(Half - 1), 0U);
			CHECK_EQ(Come(Half - 2), 1U);
			CHECK_EQ(Come(0), 0U); // full to the byte
			CHECK_EQ(World.Call(World.AsAdmin, "mail.received", {First}, "action_return").Status, 200);
			CHECK_EQ(Come(Half), 1U);
			for (const char* Odd : {"0", "-1", "many", "1048577"}) // then it is two gigabytes, as when nothing is set
			{
				Set(Odd);
				CHECK_EQ(Come(2 * Half), 1U);
			}
		});

		Run("email in: what nobody sorted is cleared after ninety days and its note after as many more; what is on a record stays", []
		{
			FInWorld const World;
			const auto Put = [](const char* Subject, const char* State, double Days)
			{
				AsSystem([&](FEnv& Env)
				{
					const st_id Kept = Base::AddFile(Env.Sudo(), "kept.txt", "x").Id();
					const FRecordset One = Base::Create(Env.Sudo()["mail.received"], Env.Vals({{"subject", Subject}, {"state", State}, {"email_from", "bob@customer.example"}, {"body", "words"}, {"earlier", "before"}, {"reason", "why"}, {"kept_bytes", 5}, {"attachment_ids", FValue::Ids({Kept})}}));
					Env.Commit();
					PutRaw("mail_received", One.Id(), "create_date", FValue(Now().AddSeconds(-86400 * Days)));
				});
			};
			const auto Left = []
			{
				FStrings Out;
				AsSystem([&](FEnv& Env)
				{
					ClearLetters(Env["mail.received"]);
					Env.Commit();
					for (const FRecordset&& One : Base::Search(Env.Sudo()["mail.received"], FDomain().OrderBy("id")))
					{
						Out.push_back(std::string(One.Get("subject").AsStr()) + " " + std::string(One.Get("body").AsStr()).substr(0, 5) + " " + std::string(One.Get("earlier").AsStr()) + " " + std::string(One.Get("reason").AsStr()) + " " + std::to_string(One.Get("kept_bytes").AsInt()) + " " + std::to_string(One.Related("attachment_ids").Num()));
					}
				});
				return Out;
			};
			Put("new", "unsorted", 89);
			Put("old", "unsorted", 91);
			Put("aside", "aside", 91);
			Put("older", "unsorted", 179);
			Put("gone", "unsorted", 181);
			Put("sent back", "returned", 181);
			Put("nothing", "ignored", 181);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset One = Base::Create(Env.Sudo()["mail.received"], Env.Vals({{"subject", "placed"}, {"state", "placed"}}));
				Env.Commit();
				PutRaw("mail_received", One.Id(), "create_date", FValue(Now().AddSeconds(-86400.0 * 1000)));
			});
			CHECK_EQ(Left(), FStrings({"new words before why 5 1", "old [Only  why 0 0", "aside [Only  why 0 0", "older [Only  why 0 0", "placed    0 0"}));
			AsSystem([](FEnv& Env)
			{
				CHECK_EQ(Base::SearchCount(Env["ir.attachment"], FDomain{{"name", ST_EQ, "kept.txt"}, {"res_model", ST_EQ, "mail.received"}}), 1);
				Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("mail.tray_days", "88");
				Env.Commit();
			});
			CHECK_EQ(Left().size(), 4U); // 176 days are over for the older one alone, and what was placed stays
			CHECK_EQ(Left().at(0), "new [Only  why 0 0");
		});
	}

	// Letters longer than what is kept of them (523).
	void LongTests()
	{
		// Keeps this many kilobytes of a letter's text.
		static const auto KeepKilobytes = [](const char* Kilobytes)
		{
			AsSystem([&](FEnv& Env)
			{
				Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("mail.letter_text_kilobytes", Kilobytes);
				Env.Commit();
			});
		};

		Run("email in: of a long letter a part goes on the record, which says so, and the whole of it is there as a file", []
		{
			FInWorld World;
			HaveToldByEmail(World.Sal);
			KeepKilobytes("16");
			World.SendToBob();
			FInWorld::Deliver();
			FLetter Answer = FInWorld::Letter("bob@customer.example", "Re: O-own", std::string(16384, 'x'));
			Answer.References = {World.Office.Taken().at(0).Letter().MessageId};
			World.Comes(Answer);
			CHECK_EQ(CameOn(World.AsSal, World.Own)[0]["body"], std::string(16384, 'x'));
			Answer.MessageId = "<long@outside.example>";
			Answer.Text = std::string(300000, 'y') + "the end";
			const std::string Raw = Mail::Wire::Compose(Answer);
			World.Box.Put(Raw);
			FInWorld::Fetch();
			const FJsonDoc Came = CameOn(World.AsSal, World.Own)[0];
			const std::string Body = Came["body"].get<std::string>();
			CHECK(Body.starts_with(std::string(16384, 'y') + "\n\n[This email is longer than what is shown here.") && Has(Body, "original.eml") && Body.size() < 16384 + 200);
			CHECK_EQ(Came["attachment_ids"].size(), 1U);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset File = Base::Search(Env["ir.attachment"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "original.eml"}});
				const std::string Copy(Base::BytesOf(File, 0, int64_t{1024} * 1024));
				const std::string Words = Raw.substr(Raw.find("\r\n\r\n"));
				CHECK(File.Num() == 1 && Copy.size() < Raw.size() && Copy.ends_with(Words) && Has(Copy, "Subject: Re: O-own"));
				CHECK(!Has(Copy, "long@outside.example") && !Has(Copy, Answer.References.at(0)) && !Has(Copy, Answer.To.at(0).Address));
			});
			FInWorld::Deliver(); // whoever is told by email is not sent all of it either
			CHECK(Has(World.Office.LastTaken().Letter().Text, std::string(16384, 'y')) && World.Office.LastTaken().Raw.size() < 100000);
		});

		Run("email in: of a subject a thousand bytes are shown and of a writer's name two hundred and fifty, cut between two letters", []
		{
			FInWorld World;
			const auto Shown = [&](const std::string& Subject, const std::string& Name)
			{
				World.Box.Put("From: " + Name + " <bob@customer.example>\r\nSubject: " + Subject + "\r\n\r\nHello\r\n");
				FInWorld::Fetch();
				const FJsonDoc Kept = On(World.AsAdmin, "mail.received", "search", {{"domain", FJsonDoc::array()}, {"fields", {"subject", "from_name", "attachment_ids"}}}).Body.at("records").at(0);
				return std::to_string(Kept["subject"].get<std::string>().size()) + "/" + std::to_string(Kept["from_name"].get<std::string>().size()) + "/" + std::to_string(Kept["attachment_ids"].size());
			};
			CHECK_EQ(Shown(std::string(1000, 'x'), std::string(250, 'y')), "1000/250/0");
			CHECK_EQ(Shown(std::string(1001, 'x'), std::string(251, 'y')), "1000/250/1"); // the whole of it is there as a file
			CHECK_EQ(Shown(std::string(999, 'x') + "é", std::string(249, 'y') + "é"), "999/249/1");
		});

		Run("email in: one in a character set Strata does not read says so, and is there as a file", []
		{
			FInWorld World;
			World.Box.Put("From: bob@customer.example\r\nSubject: Odd\r\nContent-Type: text/plain; charset=utf-7\r\n\r\n+AOk-\r\n");
			FInWorld::Fetch();
			CHECK(Has(ToSort(World.AsAdmin)[0]["body"].get<std::string>(), "[Some of this email is written in a character set Strata does not read"));
		});

		Run("email in: how much of a letter is kept is a whole number of kilobytes within its bounds, else a megabyte", []
		{
			FInWorld World;
			const auto Shown = [&](const char* Kilobytes)
			{
				KeepKilobytes(Kilobytes);
				World.Comes(FInWorld::Letter("bob@customer.example", "Long", std::string(1500000, 'x')));
				const std::string Body = ToSort(World.AsAdmin)[0]["body"].get<std::string>();
				return Body.substr(0, Body.find('\n')).size();
			};
			for (const char* Odd : {"", "0", "15", "4097", "-16", "16k", "99999999999999999999"})
			{
				CHECK_EQ(std::string(Odd) + ": " + std::to_string(Shown(Odd)), std::string(Odd) + ": 1048576");
			}
			CHECK_EQ(Shown("16"), size_t{16} << 10U);
			CHECK_EQ(Shown("4096"), size_t{1500000});
		});

		Run("email in: a colleague is told of twenty thousand bytes of a message, cut between two letters", []
		{
			FInWorld World;
			HaveToldByEmail(World.Sal);
			const auto Told = [&](const std::string& Text)
			{
				FInWorld::Say(World.AsAdmin, World.Own, Text);
				FInWorld::Deliver();
				return World.Office.LastTaken().Letter().Text;
			};
			const std::string Fits = std::string(19998, 'x') + "é";
			CHECK(Has(Told(Fits), Fits) && !Has(Told(Fits), "[\xE2\x80\xA6]"));
			CHECK(Has(Told("x" + Fits), "x" + std::string(19998, 'x') + "\n[\xE2\x80\xA6]"));
		});
	}

	void PlaceTests()
	{
		Run("email in: an address makes a record of each letter, with its contact, its values and the letter as first message", []
		{
			FInWorld World;
			AddAddress("Support@house.example", R"({"urgent": 2})", "Second Company");
			World.Comes(FInWorld::Letter("bob@customer.example", "Broken", "It broke.", "support@house.example"));
			World.Comes(FInWorld::Letter("new@stranger.example", "", "Help", "support@house.example"));
			CHECK_EQ(Tickets(), FStrings({"Broken/Bob/2/1/Second Company", "(no subject)//2/1/Second Company"}));
			CHECK_EQ(World.Received(), FStrings({"placed bob@customer.example Broken", "placed new@stranger.example "}));
			CHECK_EQ(World.Office.Taken().size(), 0U); // nobody is sent anything back
		});

		Run("email in: what a letter makes comes from outside, for whoever follows it, also where a colleague put it there", []
		{
			FInWorld World({"sale", "thide", "tmail", "tears"});
			AddAddress("support@house.example");
			AsSystem([](FEnv& Env)
			{
				Base::Follow(Env["t.ears"], {{.Model = "tmail.ticket", .bMade = true}, {.Model = "sale.order.message", .bMade = true}});
				Env.Commit();
			});
			GTold->clear();
			World.Comes(FInWorld::Letter("bob@customer.example", "Broken", "It broke.", "support@house.example"));
			CHECK_EQ(*GTold, FStrings{"made tmail.ticket outside"});
			GTold->clear();
			World.Comes(FInWorld::Letter("bob@customer.example", "Which order", "Mine."));
			CHECK_EQ(*GTold, FStrings());
			const st_id Letter = InTray(World.AsAdmin, {"subject"})[0]["id"].get<st_id>();
			CHECK_EQ(On(World.AsAdmin, "mail.received", "write", {{"ids", {Letter}}, {"values", {{"target_id", "sale.order," + std::to_string(World.Own)}}}}).Status, 200);
			CHECK_EQ(World.Call(World.AsAdmin, "mail.received", {Letter}, "action_place").Status, 200);
			CHECK_EQ(*GTold, FStrings{"made sale.order.message outside"});
		});

		Run("email in: an address's values for a new record may be a text as well as a number", []
		{
			FInWorld World;
			AddAddress("form@house.example", R"({"name": "From the form", "urgent": 3})");
			World.Comes(FInWorld::Letter("bob@customer.example", "Broken", "It broke.", "form@house.example"));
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
			FLetter One = FInWorld::Letter("ro_b@customer.example", "Broken", "It broke.", "help_me@house.example");
			One.CopiesTo = {{.Name = "", .Address = "Help_Me@house.example"}};
			World.Comes(One);
			CHECK_EQ(Tickets(), FStrings{"Broken/Ro/2/1/My Company"});
			World.Comes(FInWorld::Letter("ro_b@customer.example", "For two", "x", "duo@house.example")); // such a record has no contact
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
				World.Box.Put(Mail::Wire::Compose(FInWorld::Letter(From, "Again", "x", "support@house.example")));
			}
			FInWorld::Fetch();
			CHECK_EQ(Tickets().size(), 20U);
			CHECK_EQ(World.Received().back(), "unsorted machine@stranger.example Again"); // ten of its letters, and ten with a "+"
			CHECK(Has(ToSort(World.AsAdmin)[0]["reason"].get<std::string>(), "great many"));
			World.Comes(FInWorld::Letter("machinery@stranger.example", "Other", "x", "support@house.example")); // another mailbox
			CHECK_EQ(Tickets().size(), 21U);
		});

		Run("email in: from people nobody here knows a hundred letters within two hours go on records, whatever addresses they make up, and the rest waits", []
		{
			FInWorld World;
			AddAddress("support@house.example");
			World.SendToBob();
			FInWorld::Deliver();
			const std::string Ours = World.Office.Taken().at(0).Letter().MessageId;
			AsSystem([](FEnv& Env)
			{
				const auto WroteTo = [&Env](const char* Kind, const char* Address)
				{ Base::Create(Env.Sudo()["mail.mail"], Env.Vals({{"kind", Kind}, {"state", "sent"}, {"send_at", FValue(Now())}, {"res_model", "sale.order"}, {"res_id", int64_t{1}}, {"message_ref", Env.Hold("<" + std::string(Kind) + "@house.example>")}, {"email_from", House}, {"email_to", Address}, {"subject", "x"}})); };
				WroteTo("customer", "written@there.example");
				WroteTo("automatic", "thanked@there.example");
				for (int Nth = 0; Nth < 104; ++Nth) // ninety-nine from made-up addresses, and five from people who are known
				{
					Base::Create(Env.Sudo()["mail.received"], Env.Vals({{"state", "placed"}, {"email_from", Env.Hold("made-up" + std::to_string(Nth) + "@stranger.example")}, {"stranger_bytes", int64_t{Nth < 99}}}));
				}
				Env.Commit();
			});
			const auto Come = [&](const char* From, const std::string& Answered = {})
			{
				FLetter One = FInWorld::Letter(From, "Help", "the words", "support@house.example");
				One.References = Answered.empty() ? FStrings() : FStrings{Answered};
				World.Comes(One);
				return FInWorld::Received().back();
			};
			CHECK_EQ(Come("one@stranger.example"), "placed one@stranger.example Help"); // the hundredth
			CHECK_EQ(Come("two@stranger.example"), "unsorted two@stranger.example Help");
			const FJsonDoc Waits = ToSort(World.AsAdmin)[0];
			CHECK(Waits["body"] == "the words" && Has(Waits["reason"].get<std::string>(), "from addresses nobody here knows")); // nothing of it is lost
			CHECK_EQ(Come("one@stranger.example"), "unsorted one@stranger.example Help");                                       // one letter that was taken makes nobody known
			CHECK_EQ(Come("thanked@there.example"), "unsorted thanked@there.example Help");                                     // nor does one that went out by itself
			for (const char* Forged : {"wr_tten@there.example", "%@there.example", "written@the_e.example"})                    // nor a sign that stands for others in the database
			{
				CHECK_EQ(Come(Forged), "unsorted " + std::string(Forged) + " Help");
			}
			CHECK_EQ(Come("two@stranger.example", Ours), "unsorted two@stranger.example Help"); // an answer brings as much
			CHECK_EQ(CameOn(World.AsSal, World.Own).size(), 0U);
			CHECK_EQ(Come("bob@customer.example", Ours), "placed bob@customer.example Help");
			for (const char* Known : {"bob@customer.example", "sal@house.example", "written+here@there.example"})
			{
				CHECK_EQ(Come(Known), "placed " + std::string(Known) + " Help");
			}
			CHECK_EQ(Tickets().size(), 4U);
			AsSystem([](FEnv& Env)
			{
				for (const st_id One : Base::Search(Env.Sudo()["mail.received"], FDomain()).Ids())
				{
					PutRaw("mail_received", One, "create_date", FValue(Now().AddSeconds(-7201)));
				}
			});
			CHECK_EQ(Come("two@stranger.example"), "placed two@stranger.example Help");
		});

		Run("email in: what people nobody here knows bring to records within two hours is no more than the tray's megabytes", []
		{
			FInWorld World;
			AddAddress("support@house.example");
			AsSystem([](FEnv& Env)
			{
				Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("mail.tray_megabytes", "1");
				Env.Commit();
			});
			const auto Come = [&](const char* From, size_t Bytes) { // of the file; its text counts as well: one byte
				FLetter One = FInWorld::Letter(From, "Help", "x", "support@house.example");
				One.Files = {{.Name = "plan.txt", .Kind = "text/plain", .Bytes = std::string(Bytes, 'x')}};
				World.Comes(One);
				return FInWorld::Received().back();
			};
			constexpr size_t Half = size_t{1} << 19U;
			CHECK_EQ(Come("one@stranger.example", Half - 1), "placed one@stranger.example Help");
			CHECK_EQ(Come("two@stranger.example", Half), "unsorted two@stranger.example Help");
			CHECK_EQ(Come("two@stranger.example", Half - 1), "placed two@stranger.example Help"); // full to the byte
			CHECK_EQ(Come("bob@customer.example", Half - 1), "placed bob@customer.example Help");
			CHECK_EQ(Come("two@stranger.example", 1), "unsorted two@stranger.example Help");
		});

		Run("email in: from everybody together, known here or not, two thousand letters and four gigabytes go on records within two hours, and the rest waits", []
		{
			FInWorld World;
			AddAddress("support@house.example");
			World.SendToBob();
			FInWorld::Deliver();
			const std::string Ours = World.Office.Taken().at(0).Letter().MessageId;
			const auto Come = [&](const std::string& Answered = {}) { // from a contact; nine bytes
				FLetter One = FInWorld::Letter("bob@customer.example", "Help", "the words", "support@house.example");
				One.References = Answered.empty() ? FStrings() : FStrings{Answered};
				World.Comes(One);
				return FInWorld::Received().back();
			};
			const auto WentBefore = [](size_t Letters, int64_t Bytes) // instead of those there were
			{
				AsSystem([&](FEnv& Env)
				{
					const FRecordset All = Env.Sudo()["mail.received"];
					Base::Unlink(Base::Search(All, FDomain()));
					All.CreateMany(std::vector<FVals>(Letters, Env.Vals({{"state", "placed"}, {"email_from", "carol@customer.example"}, {"placed_bytes", Bytes}})));
					Env.Commit();
				});
			};
			const std::string Placed = "placed bob@customer.example Help";
			const std::string Waits = "unsorted bob@customer.example Help";
			WentBefore(1999, 1);
			CHECK_EQ(Come(), Placed); // the two thousandth
			CHECK_EQ(Come(), Waits);
			CHECK(Has(ToSort(World.AsAdmin)[0]["reason"].get<std::string>(), "A great many emails, or very large ones"));
			CHECK_EQ(Come(Ours), Waits); // an answer brings as much
			CHECK(CameOn(World.AsSal, World.Own).empty());
			AsSystem([](FEnv& Env)
			{ PutRaw("mail_received", Base::Search(Env.Sudo()["mail.received"], FDomain{{.Field = "placed_bytes", .OperatorCode = ST_EQ, .Value = 1}}.Limit(1)).Id(), "create_date", FValue(Now().AddSeconds(-7201))); });
			CHECK_EQ(Come(Ours), Placed); // one of them is longer ago
			CHECK_EQ(Come(), Waits);
			constexpr int64_t Most = int64_t{4} * 1024 * 1024 * 1024;
			WentBefore(1, Most - 9);
			CHECK_EQ(Come(), Placed); // full to the byte
			CHECK_EQ(Come(), Waits);
			WentBefore(1, Most - 8);
			CHECK_EQ(Come(), Waits);
			AsSystem([](FEnv& Env)
			{
				Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("mail.tray_megabytes", "4097");
				Env.Commit();
			});
			CHECK_EQ(Come(), Placed); // more is allowed to the tray, and so to this
		});

		Run("email in: a letter whose record cannot be made goes to the tray and says why", []
		{
			FInWorld World;
			AddAddress("support@house.example", R"({"no_such_field": 1})");
			World.Comes(FInWorld::Letter("bob@customer.example", "Broken", "It broke.", "support@house.example"));
			CHECK(Tickets().empty());
			const FJsonDoc Kept = ToSort(World.AsAdmin);
			CHECK(Kept.size() == 1 && Kept[0]["body"] == "It broke." && Has(Kept[0]["reason"].get<std::string>(), "no_such_field"));
			// Sent to two addresses of which one cannot: nothing is made, and whoever sorts it sees where it was sent.
			AddAddress("also@house.example");
			FLetter Both = FInWorld::Letter("bob@customer.example", "Both", "x", "also@house.example");
			Both.CopiesTo = {{.Name = "", .Address = "support@house.example"}};
			World.Comes(Both);
			CHECK(Tickets().empty());
			CHECK_EQ(World.Received().back(), "unsorted bob@customer.example Both");
			CHECK_EQ(On(World.AsAdmin, "mail.received", "search", {{"domain", {{"subject", "=", "Both"}}}, {"fields", {"email_to"}}}).Body.at("records").at(0).at("email_to"), "also@house.example, support@house.example");
			// A default of a kind no field takes says so too, not as a fault of the server's.
			AddAddress("listed@house.example", R"({"urgent": [1]})");
			World.Comes(FInWorld::Letter("bob@customer.example", "Listed", "x", "listed@house.example"));
			const FJsonDoc Listed = ToSort(World.AsAdmin);
			CHECK(Listed.size() == 3 && Has(Listed[0]["reason"].get<std::string>(), "\"urgent\" is neither a whole number nor a text"));
			// Nor does a number larger than any field holds become a negative one (870).
			AddAddress("many@house.example", R"({"urgent": 18446744073709551615})");
			World.Comes(FInWorld::Letter("bob@customer.example", "Many", "x", "many@house.example"));
			CHECK(Has(ToSort(World.AsAdmin)[0]["reason"].get<std::string>(), "\"urgent\" is neither a whole number nor a text"));
			// Nor defaults that are no object at all, or no JSON (575).
			AddAddress("broken@house.example", R"({"urgent": )");
			AddAddress("list@house.example", "[1]");
			for (const char* Address : {"broken@house.example", "list@house.example"})
			{
				World.Comes(FInWorld::Letter("bob@customer.example", Address, "x", Address));
				CHECK(Has(ToSort(World.AsAdmin)[0]["reason"].get<std::string>(), "the alias's defaults are no JSON object"));
			}
		});

		Run("email in: each letter is saved by itself: one that cannot be placed takes nothing from the one before", []
		{
			FInWorld World;
			AddAddress("support@house.example", R"({"no_such_field": 1})");
			World.SendToBob();
			FInWorld::Deliver();
			FLetter Answer = FInWorld::Letter("bob@customer.example", "Re: O-own", "Seven.");
			Answer.References = {World.Office.Taken().at(0).Letter().MessageId};
			World.Box.Put(Mail::Wire::Compose(Answer));
			World.Box.Put(Mail::Wire::Compose(FInWorld::Letter("bob@customer.example", "Broken", "It broke.", "support@house.example")));
			FInWorld::Fetch();
			CHECK_EQ(CameOn(World.AsSal, World.Own).size(), 1U);
			CHECK_EQ(World.Received(), FStrings({"placed bob@customer.example Re: O-own", "unsorted bob@customer.example Broken"}));
			CHECK(World.Box.Read() == (std::vector<uint32_t>{1, 2}));
		});

		Run("email in: a letter of which nothing can be kept leaves why in the tray, and the next one is fetched", []
		{
			FInWorld World;
			World.Box.Put(Mail::Wire::Compose(FInWorld::Letter("bob@customer.example", "Keep me not", "x")));
			World.Comes(FInWorld::Letter("bob@customer.example", "Next", "x"));
			CHECK_EQ(World.Received(), FStrings({"unsorted  ", "unsorted bob@customer.example Next"}));
			const std::string Why = ToSort(World.AsAdmin)[1]["reason"].get<std::string>();
			CHECK(Has(Why, "could not be kept here") && Has(Why, "still in the mailbox") && Has(Why, "such a subject is not kept"));
			CHECK(World.Box.Read() == (std::vector<uint32_t>{1, 2}));
		});

		Run("email in: an answer that cannot be put on its record at one moment is put there at the next try, not in the tray", []
		{
			FInWorld World;
			World.SendToBob();
			FInWorld::Deliver();
			FLetter Answer = FInWorld::Letter("bob@customer.example", "Keep me at the second try", "Seven.");
			Answer.References = {World.Office.Taken().at(0).Letter().MessageId};
			World.Comes(Answer);
			CHECK_EQ(World.Received(), FStrings{"placed bob@customer.example Keep me at the second try"});
			CHECK_EQ(CameOn(World.AsSal, World.Own).size(), 1U); // once: what the first try did was taken back
			CHECK(ToSort(World.AsAdmin).empty());
		});

		Run("email in: what is too long is cut between two letters, never within one", []
		{
			FInWorld World;
			const std::string Long = "xy@" + Repeated("\xC3\xBC", 300) + ".example"; // the 500th byte is the second of a letter
			World.Box.Put("From: bob@customer.example\r\nTo: <" + Long + ">\r\nSubject: To many\r\n\r\nHello");
			FInWorld::Fetch();
			CHECK_EQ(World.Received(), FStrings{"unsorted bob@customer.example To many"});
			CHECK_EQ(On(World.AsAdmin, "mail.received", "search", {{"domain", FJsonDoc::array()}, {"fields", {"email_to"}}}).Body.at("records").at(0).at("email_to"), Long.substr(0, 499));
			World.SendToBob();
			FInWorld::Deliver();
			const std::string Sent = World.Office.Taken().at(0).Letter().MessageId;
			const std::string Said = "x" + Repeated("\xC3\xBC", 300);
			World.Box.Put("From: MAILER-DAEMON@customer.example\r\nReturn-Path: <>\r\nSubject: Undelivered\r\n\r\n" + Said + "\r\nMessage-ID: " + Sent + "\r\n");
			FInWorld::Fetch();
			CHECK_EQ(World.Letters().at(0), "sent 1 "); // not a word of the report is kept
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
					Base::Create(Env["res.partner"], Env.Vals({{"name", "Other"}, {"email", Env.Hold("ot" + std::to_string(Nth) + "@customer.example")}}));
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
			FInWorld::Fetch();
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
			World.Comes(FInWorld::Letter("adam@stranger.example", "First", "x"));
			World.Comes(FInWorld::Letter("Eve Buy-Now <eve@stranger.example>", "Buy this", "zebras"));
			World.Comes(FInWorld::Letter("eve@stranger.example", "Buy that", "then"));
			World.Comes(FInWorld::Letter("Eve+other@Stranger.example", "Buy more", "later")); // one mailbox still
			FLetter Machine = FInWorld::Letter("robot@stranger.example", "I am away", "until Monday");
			Machine.bAutomatic = true;
			World.Comes(Machine);
			World.Box.Put("From: news@stranger.example\r\nList-Id: <news.stranger.example>\r\nSubject: News\r\n\r\nRead this");
			World.Comes(FInWorld::Letter("NoReply@stranger.example", "Your order", "is none"));
			FInWorld::Deliver();
			const std::vector<Pretend::FTaken> Taken = World.Office.Taken();
			CHECK_EQ(Taken.size(), 2U);
			const FLetter Back = Taken.at(1).Letter();
			CHECK(Taken.at(1).To == "eve@stranger.example" && Back.bAutomatic && Back.Subject == "Your message was not delivered" && Has(Back.Text, "My Company"));
			const std::string Said = Back.Subject + Back.Text + Back.Html;
			CHECK(Back.To.at(0).Name.empty() && !Has(Said, "Buy") && !Has(Said, "zebras") && !Has(Said, "Eve"));
			CHECK(Back.References.size() == 1 && Has(Back.References.at(0), "@outside.example") && Has(Taken.at(1).Raw, "@outside.example>\r\nAuto-Submitted: auto-generated\r\n"));
			CHECK_EQ(World.Received(), FStrings({"returned adam@stranger.example First", "returned eve@stranger.example Buy this", "unsorted eve@stranger.example Buy that", "unsorted eve+other@stranger.example Buy more", "ignored robot@stranger.example I am away", "ignored news@stranger.example News",
			                                     "ignored noreply@stranger.example Your order"}));
			// No letter is hidden because its writer had a notice before: it is kept whole, for a person to sort.
			const FJsonDoc Kept = ToSort(World.AsAdmin);
			CHECK(Kept.size() == 2 && Kept[1]["body"] == "then" && Has(Kept[1]["reason"].get<std::string>(), "enough were sent back already"));
			// One who keeps a new address waiting is known by the one before it (754): nothing goes back to them.
			PutRaw("res_users", World.Sal, "email_awaits_confirmation", FValue(true));
			PutRaw("res_users", World.Sal, "email_until_confirmed", FValue("sal.before@old.example"));
			World.Comes(FInWorld::Letter("Sal.Before@old.example", "From home", "It is me"));
			CHECK_EQ(World.Received().back(), "unsorted sal.before@old.example From home");
			FInWorld::Deliver();
			CHECK_EQ(World.Office.Taken().size(), 2U);
		});

		Run("email in: the addresses of one domain get five notices a day, and all together sixty an hour", []
		{
			FInWorld World;
			const auto Come = [&](int First, int Last, const char* Domain)
			{
				for (int Nth = First; Nth <= Last; ++Nth)
				{
					World.Box.Put(Mail::Wire::Compose(FInWorld::Letter("made-up" + std::to_string(Nth) + "@" + Domain, "x", "the words")));
				}
				FInWorld::Fetch();
				return FInWorld::Received().back();
			};
			CHECK_EQ(Come(1, 5, "one.example"), "returned made-up5@one.example x");
			CHECK_EQ(Come(6, 6, "one.example"), "unsorted made-up6@one.example x");
			CHECK_EQ(ToSort(World.AsAdmin)[0]["body"], "the words");
			CHECK_EQ(Come(7, 7, "sub.one.example"), "returned made-up7@sub.one.example x");
			CHECK_EQ(Come(8, 8, "o_e.example"), "returned made-up8@o_e.example x"); // another domain, though the database finds the first by it
			st_id First = 0;
			AsSystem([&](FEnv& Env)
			{ First = Base::Search(Env.Sudo()["mail.received"], FDomain{{.Field = "email_from", .OperatorCode = ST_EQ, .Value = "made-up1@one.example"}}).Id(); });
			PutRaw("mail_received", First, "create_date", FValue(Now().AddSeconds(-86401)));
			CHECK_EQ(Come(9, 9, "one.example"), "returned made-up9@one.example x"); // a day later
			for (int Nth = 0; Nth < 54; ++Nth)                                      // seven went back within the hour so far
			{
				World.Box.Put(Mail::Wire::Compose(FInWorld::Letter("made-up@domain" + std::to_string(Nth) + ".example", "x", "x")));
			}
			FInWorld::Fetch();
			CHECK_EQ(World.Received().at(9 + 52), "returned made-up@domain52.example x");
			CHECK_EQ(World.Received().at(9 + 53), "unsorted made-up@domain53.example x");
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
			World.Comes(FInWorld::Letter("eve@stranger.example", "Hello", "x"));
			CHECK_EQ(World.Received(), FStrings{"unsorted eve@stranger.example Hello"});
			CHECK(Has(ToSort(World.AsAdmin)[0]["reason"].get<std::string>(), "no mail server to send it back through"));
		});
	}

	void TrayTests()
	{
		Run("email in: only who sorts emails sees those nobody could place", []
		{
			FInWorld World;
			World.Comes(FInWorld::Letter("bob@customer.example", "A question", "What now?"));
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

		Run("email in: a letter meant for one company is sorted by its people, and one that is nobody's by all who sort", []
		{
			FInWorld World;
			MakeSorter(World.Sal);
			MakeSorter(World.Sam);
			st_id South = 0;
			AsSystem([&](FEnv& Env)
			{
				South = Base::Create(Env["res.company"], Env.Vals({{"name", "South"}, {"currency_id", FValue::Ref(Env.Company().Related("currency_id").Id())}})).Id();
				Base::Write(Env["res.users"].Browse({World.Sam}), Env.Vals({{"company_ids", FValue::Ids({South})}, {"company_id", FValue::Ref(South)}}));
				Env.Commit();
			});
			const Server::FHeaders AsSal = LogIn("sal", SalPw);
			const Server::FHeaders AsSam = LogIn("sam", "sam's own password");
			const auto Who = [&](const char* Subject)
			{
				const auto Sees = [&](const Server::FHeaders& One)
				{
					const FJsonDoc All = ToSort(One);
					return std::ranges::any_of(All, [&](const FJsonDoc& Letter)
					{ return Letter["subject"] == Subject; });
				};
				return std::string(Sees(AsSal) ? "sal" : "") + (Sees(AsSam) ? " sam" : "");
			};
			World.Comes(FInWorld::Letter("bob@customer.example", "Nobody's", "x"));
			CHECK_EQ(Who("Nobody's"), "sal sam");
			// To an address of the south's, whose record cannot be made.
			AddAddress("support@house.example", R"({"no_such_field": 1})", "South");
			World.Comes(FInWorld::Letter("bob@customer.example", "For the south", "x", "support@house.example"));
			CHECK_EQ(Who("For the south"), " sam");
			// To one of either's.
			AddAddress("both@house.example", R"({"no_such_field": 1})");
			FLetter Both = FInWorld::Letter("bob@customer.example", "For both", "x", "support@house.example");
			Both.CopiesTo = {{.Name = "", .Address = "both@house.example"}};
			World.Comes(Both);
			CHECK_EQ(Who("For both"), "sal sam");
			// An answer about a contact that several companies may share: of those it belongs to.
			AsSystem([&](FEnv& Env)
			{
				const st_id Carol = Base::Create(Env["res.partner"], Env.Vals({{"name", "Carol"}, {"company_ids", FValue::Ids({South})}})).Id();
				Base::Create(Env.Sudo()["mail.mail"], Env.Vals({{"kind", "customer"}, {"state", "sent"}, {"res_model", "res.partner"}, {"res_id", int64_t{Carol}}, {"message_ref", "<about-carol@house.example>"}, {"send_at", FValue(Now())}, {"email_from", "mail@house.example"}, {"email_to", "carol@customer.example"}, {"subject", "Hello"}, {"body", "Hello"}}));
				Env.Commit();
			});
			World.Box.Put("Subject: About Carol\r\nIn-Reply-To: <about-carol@house.example>\r\n\r\nPrivate");
			FInWorld::Fetch();
			CHECK_EQ(Who("About Carol"), " sam");
			// An answer about an order of the north's, whatever else it was sent to: only who sorts there sees it.
			World.SendToBob();
			FInWorld::Deliver();
			const std::string Ours = World.Office.Taken().at(0).Letter().MessageId;
			World.Box.Put("Subject: From nobody\r\nTo: support@house.example\r\nIn-Reply-To: " + Ours + "\r\n\r\nPrivate");
			FInWorld::Fetch();
			CHECK_EQ(Who("From nobody"), "sal");
			// Also when nothing at all of it could be kept.
			FLetter const Not = FInWorld::Letter("bob@customer.example", "Keep me not", "x", "support@house.example");
			World.Comes(Not);
			CHECK_EQ(World.Received().back(), "unsorted  ");
			CHECK(Has(ToSort(AsSam)[0]["reason"].get<std::string>(), "could not be kept here") && !Has(ToSort(AsSal)[0]["reason"].get<std::string>(), "could not be kept here"));
		});

		Run("email in: the tray names the record a letter answers, and what went wrong there, to one who may read that record alone", []
		{
			FInWorld World;
			MakeSorter(World.Sal);
			MakeSorter(World.Sam);
			const Server::FHeaders AsSal = LogIn("sal", SalPw);
			const Server::FHeaders AsSam = LogIn("sam", "sam's own password");
			World.SendToBob();
			FInWorld::Deliver();
			const std::string Ours = World.Office.Taken().at(0).Letter().MessageId;
			FLetter Answer = FInWorld::Letter("bob@customer.example", "Not on the order", "Seven.\n\n> How many?");
			Answer.References = {Ours};
			World.Comes(Answer);
			const FJsonDoc Sals = NewestToSort(AsSal);
			const FJsonDoc Sams = NewestToSort(AsSam);
			CHECK(Sals["body"] == "Seven." && Sams["body"] == "Seven.");
			CHECK(Has(Sals["reason"].get<std::string>(), "could not be put on what it answers") && Sals["reason"] == Sams["reason"]);
			CHECK(Has(Sals["meant_for"].dump(), "O-own") && Sals["problem"] == "O-own takes no such letter");
			CHECK(Sams["meant_for"].empty() && Sams["problem"].is_null() && !Has(Sams.dump(), "O-own"));
			CHECK(Sals["quoted"] == "> How many?" && Sams["quoted"].is_null() && !Has(Sams.dump(), "How many")); // nor what was said there
			for (const auto& Who : {AsSal, AsSam})
			{
				CHECK(On(Who, "mail.received", "read", {{"ids", {Sals["id"].get<st_id>()}}, {"fields", {"earlier"}}}).Status != 200);
				CHECK(On(Who, "mail.received", "read", {{"ids", {Sals["id"].get<st_id>()}}, {"fields", {"whole_ids"}}}).Status != 200);
			}
			// Who may read it need not choose it; to the other it is as if nothing were known.
			const st_id Letter = Sals["id"].get<st_id>();
			const auto Kept = [&](const char* Field)
			{
				std::string Out;
				AsSystem([&](FEnv& Env)
				{ Out = std::string(Env.Sudo()["mail.received"].Browse({Letter}).Get(Field).AsStr()); });
				return Out;
			};
			CHECK_EQ(Kept("earlier") + " " + Kept("refusal"), "> How many? O-own takes no such letter");
			CHECK(Has(Wrong(World.Call(AsSam, "mail.received", {Letter}, "action_place").Body), "Choose the record"));
			CHECK_EQ(World.Call(AsSal, "mail.received", {Letter}, "action_place").Status, 200);
			CHECK_EQ(CameOn(AsSal, World.Own).size(), 1U);
			CHECK_EQ(Kept("earlier") + Kept("refusal"), "");
			// Sent back, it answers nothing any more, and what answers it goes nowhere by itself.
			World.Box.Put("Subject: From nobody\r\nMessage-ID: <back@outside.example>\r\nFrom: x\r\nIn-Reply-To: " + Ours + "\r\n\r\nPrivate");
			FInWorld::Fetch();
			const FJsonDoc Nobodys = NewestToSort(AsSal);
			CHECK(Has(Nobodys["meant_for"].dump(), "O-own") && Nobodys["problem"].is_null());
			FInWorld::Write("mail.received", Nobodys["id"].get<st_id>(), {{"email_from", "carol@customer.example"}});
			CHECK_EQ(World.Call(AsSal, "mail.received", {Nobodys["id"].get<st_id>()}, "action_return").Status, 200);
			CHECK(NewestToSort(AsSal)["meant_for"].empty());
			// A record that is gone, of an app that is gone.
			PutRaw("mail_received", Letter, "res_model", "gone.model");
			CHECK_EQ(On(AsSal, "mail.received", "read", {{"ids", {Letter}}, {"fields", {"meant_for"}}}).Body.at("records").at(0).at("meant_for").empty(), true);
		});

		Run("email in: what a letter quotes of a record, also in the file of the whole letter, goes on no other record by one who may not read it", []
		{
			FInWorld World;
			MakeSorter(World.Sal);
			MakeSorter(World.Sam);
			const Server::FHeaders AsSal = LogIn("sal", SalPw);
			const Server::FHeaders AsSam = LogIn("sam", "sam's own password");
			World.SendToBob();
			FInWorld::Deliver();
			// One that is kept as it came too, as its character set is not read; and it has a file of its own.
			const auto Comes = [&](const std::string& Heads)
			{
				World.Box.Put("From: bob@customer.example\r\nSubject: Not on the order\r\n" + Heads + "Content-Type: multipart/mixed; boundary=b\r\n\r\n--b\r\nContent-Type: text/plain; charset=utf-7\r\n\r\nSeven.\r\n\r\n> How many?\r\n--b\r\nContent-Type: text/plain\r\nContent-Disposition: attachment; filename=plan.txt\r\n\r\nthe plan\r\n--b--\r\n");
				FInWorld::Fetch();
			};
			const std::string Answering = "In-Reply-To: " + World.Office.Taken().at(0).Letter().MessageId + "\r\n";
			const auto WholeOnes = []
			{
				int64_t Files = 0;
				AsSystem([&](FEnv& Env)
				{ Files = Base::SearchCount(Env["ir.attachment"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "original.eml"}}); });
				return Files;
			};
			Comes(Answering);
			const FJsonDoc Sams = NewestToSort(AsSam);
			CHECK(Sams["body"].get<std::string>().starts_with("Seven.") && !Has(Sams.dump(), "How many") && Has(Sams["reason"].get<std::string>(), "The file original.eml is given only to who may read what this email answers"));
			CHECK_EQ(Sams["attachment_ids"].size(), 1U); // the plan alone
			CHECK_EQ(WholeOnes(), 1);
			CHECK_EQ(On(AsSam, "mail.received", "write", {{"ids", {Sams["id"].get<st_id>()}}, {"values", {{"target_id", "sale.order," + std::to_string(World.Other)}}}}).Status, 200);
			CHECK_EQ(World.Call(AsSam, "mail.received", {Sams["id"].get<st_id>()}, "action_place").Status, 200);
			const FJsonDoc Elsewhere = CameOn(AsSam, World.Other);
			CHECK(Elsewhere.size() == 1 && !Has(Elsewhere.dump(), "How many") && Elsewhere[0]["attachment_ids"].size() == 1);
			CHECK_EQ(WholeOnes(), 0); // it went with the letter
			// Who may read the record puts all of it there.
			Comes(Answering);
			CHECK_EQ(World.Call(AsSal, "mail.received", {NewestToSort(AsSal)["id"].get<st_id>()}, "action_place").Status, 200);
			const FJsonDoc There = CameOn(AsSal, World.Own);
			CHECK(There.size() == 1 && Has(There[0]["earlier"].dump(), "How many?") && There[0]["attachment_ids"].size() == 2);
			// One that answers nothing here quotes nobody's record: all who sort see all of it.
			Comes("");
			const FJsonDoc Open = NewestToSort(AsSam);
			CHECK(Has(Open["quoted"].dump(), "How many?") && Open["attachment_ids"].size() == 2 && !Has(Open["reason"].get<std::string>(), "original.eml"));
		});

		Run("email in: a letter is put on a record the person sorting may read, with its files, and leaves the tray", []
		{
			FInWorld World;
			MakeSorter(World.Sal);
			const Server::FHeaders AsSal = LogIn("sal", SalPw);
			FLetter Letter = FInWorld::Letter("bob@customer.example", "A question", "What now?");
			Letter.Files = {{.Name = "plan.txt", .Kind = "text/plain", .Bytes = "the plan"}};
			World.Comes(Letter);
			const st_id Id = ToSort(AsSal)[0]["id"].get<st_id>();
			const auto PutOn = [&](st_id Order)
			{
				const FRemote Chosen = On(AsSal, "mail.received", "write", {{"ids", {Id}}, {"values", {{"target_id", "sale.order," + std::to_string(Order)}}}});
				return Chosen.Status == 200 ? FInWorld::Call(AsSal, "mail.received", {Id}, "action_place") : Chosen;
			};
			CHECK(Has(Wrong(World.Call(AsSal, "mail.received", {Id}, "action_place").Body), "Choose the record"));
			CHECK(PutOn(World.Other).Status != 200); // Sam's order
			CHECK(CameOn(World.AsSam, World.Other).empty());
			CHECK_EQ(PutOn(World.Own).Body.at("result"), true);
			const FJsonDoc Came = CameOn(AsSal, World.Own);
			CHECK(Came.size() == 1 && Came[0]["body"] == "What now?" && Came[0]["attachment_ids"].size() == 1);
			AsSystem([](FEnv& Env) { // the message has it, and it is not kept twice
				const FRecordset Files = Base::Search(Env["ir.attachment"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "plan.txt"}});
				CHECK(Files.Num() == 1 && Files.Get("res_model").AsStr() == "sale.order.message" && Base::BytesOf(Files, 0, 100) == "the plan");
			});
			const FJsonDoc Sorted = ToSort(AsSal); // who sorted it sees that it is, and nobody else does
			CHECK(Sorted.size() == 1 && Sorted[0]["state"] == "placed" && Sorted[0]["body"].is_null());
			CHECK(ToSort(World.AsAdmin).empty());
			CHECK(PutOn(World.Own).Status != 200);
			FLetter Next = FInWorld::Letter("bob@customer.example", "Re: A question", "Well?");
			Next.References = {Letter.MessageId};
			World.Comes(Next);
			CHECK_EQ(CameOn(AsSal, World.Own).size(), 2U); // the next one finds it by itself
		});

		Run("email in: a letter in the tray becomes a record of a kind the person may make, or goes back", []
		{
			FInWorld World;
			MakeSorter(World.Sal);
			const Server::FHeaders AsSal = LogIn("sal", SalPw);
			World.Comes(FInWorld::Letter("bob@customer.example", "A question", "What now?"));
			World.Comes(FInWorld::Letter("bob@customer.example", "Another", "What then?"));
			const FJsonDoc Kept = ToSort(AsSal); // the newest first
			const st_id First = Kept[1]["id"].get<st_id>();
			const st_id Second = Kept[0]["id"].get<st_id>();
			CHECK(Has(Wrong(World.Call(AsSal, "mail.received", {First}, "action_make").Body), "Choose what"));
			CHECK_EQ(On(AsSal, "mail.received", "write", {{"ids", {First}}, {"values", {{"new_kind", "tmail.ticket"}}}}).Status, 200);
			CHECK_EQ(World.Call(AsSal, "mail.received", {First}, "action_make").Body.at("result"), true);
			CHECK_EQ(Tickets(), FStrings{"A question/Bob/0/1/My Company"});
			CHECK_EQ(World.Call(AsSal, "mail.received", {Second}, "action_put_aside").Status, 200); // put aside it can still be sorted
			CHECK_EQ(World.Call(AsSal, "mail.received", {Second}, "action_return").Body.at("result"), true);
			FInWorld::Deliver();
			CHECK_EQ(World.Office.Taken().at(0).Letter().Subject, "Your message was not delivered");
			CHECK(ToSort(World.AsAdmin).empty());
			for (const char* Method : {"action_make", "action_return", "action_put_aside"})
			{
				CHECK(World.Call(AsSal, "mail.received", {First}, Method).Status != 200); // it is sorted
			}
		});
	}

	void ReturnTests()
	{
		Run("email in: a letter cannot be sent back to nobody, or without a mail server, and stays to be sorted", []
		{
			FInWorld World;
			const auto Return = [&]
			{ return FInWorld::Call(World.AsAdmin, "mail.received", {ToSort(World.AsAdmin)[0]["id"].get<st_id>()}, "action_return"); };
			World.Box.SaidSize = (size_t{50} << 20U) + 1; // such a one is kept whoever wrote it
			World.Box.Put("To: answers@house.example\r\nSubject: Large\r\n\r\nx\r\n");
			FInWorld::Fetch();
			CHECK(Has(Wrong(Return().Body), "cannot be sent back"));
			World.Box.SaidSize = 0;
			World.Comes(FInWorld::Letter("bob@customer.example", "A question", "What now?"));
			FInWorld::Write("ir.mail_server", World.MailServer, {{"active", false}});
			CHECK(Has(Wrong(Return().Body), "cannot be sent back"));
			CHECK_EQ(World.Received(), FStrings({"unsorted  Large", "unsorted bob@customer.example A question"}));
			CHECK(World.Letters().empty());
		});

		Run("email in: when what is sent back is refused too, nobody is troubled with it", []
		{
			FInWorld World;
			MakeSorter(World.Sal);
			const Server::FHeaders AsSal = LogIn("sal", SalPw);
			World.Comes(FInWorld::Letter("bob@customer.example", "A question", "What now?"));
			CHECK_EQ(World.Call(AsSal, "mail.received", {ToSort(AsSal)[0]["id"].get<st_id>()}, "action_return").Status, 200);
			World.Office.Unknown = "bob@customer.example";
			const int64_t Before = EntriesOf(World.Sal);
			FInWorld::Deliver();
			CHECK(World.Letters().at(0).starts_with("exception 1 "));
			CHECK_EQ(EntriesOf(World.Sal), Before);
		});
	}

	void ListenTests()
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
			FInWorld const World;
			Pretend::FMailbox Silent;
			Silent.Offers = "";
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["fetchmail.server"], Env.Vals({{"name", "Other"}, {"email", "other@house.example"}, {"server", "127.0.0.1"}, {"port", int64_t{Silent.Port()}}, {"certificate", std::string_view(Silent.Certificate())}, {"user", "in"}, {"password", "secret"}}));
				Env.Commit();
			});
			ListenFor("2");
			FInWorld::Fetch();
			CHECK_EQ(World.Box.Listened(), 1);
			CHECK(Silent.Connections() == 1 && Silent.Listened() == 0);
			for (const char* Odd : {"1e3", "2x", "-5", "86401", "99999999999999999999"})
			{ // a number of seconds from none to a day, or none at all
				ListenFor(Odd);
				FInWorld::Fetch();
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
			if (!Job)
			{
				Fail(__FILE__, __LINE__, "the mailbox is not looked at, though it is time");
				return;
			}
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
				WaitFor([&]() noexcept
				{ return World.Box.Listened() > 0; });
				World.Box.Put(Mail::Wire::Compose(FInWorld::Letter("bob@customer.example", "Now", "x")));
				bThere = WaitFor([&]
				{ return !FInWorld::Received().empty(); });
				Core::Jobs::Interrupt(true);
			});
			Core::Jobs::RunTaken(*Job, Problems);
			const auto Took = std::chrono::steady_clock::now() - Begin;
			Post.join();
			Core::Jobs::Interrupt(false);
			CHECK(bThere && Took < std::chrono::hours(1));
			CHECK_EQ(Problems, "");
		});
	}

	void MailboxTests()
	{
		Run("email in: a connection that breaks loses no letter before it, and one deleted meanwhile is passed over", []
		{
			FInWorld World;
			World.Box.BreaksAt = 2;
			World.Box.Put(Mail::Wire::Compose(FInWorld::Letter("bob@customer.example", "One", "x")));
			World.Comes(FInWorld::Letter("bob@customer.example", "Two", "x"));
			CHECK_EQ(World.Received(), FStrings{"unsorted bob@customer.example One"});
			CHECK(!MailboxProblem().empty());
			World.Box.BreaksAt = 0;
			World.Box.Gone = 2;
			FInWorld::Fetch();
			CHECK(World.Received().size() == 1 && MailboxProblem().empty());
			World.Comes(FInWorld::Letter("bob@customer.example", "Three", "x"));
			CHECK_EQ(World.Received().back(), "unsorted bob@customer.example Three");
			// What each mailbox is like is saved by itself, whatever comes after it in the same work.
			FInWorld::Write("fetchmail.server", World.MailboxServer, {{"date", FValue()}});
			AsSystem([](FEnv& Env)
			{
				FetchLetters(Env["fetchmail.server"]);
				Env.Rollback();
				CHECK(!Base::Search(Env["fetchmail.server"], FDomain()).Get("date").IsNull());
			});
		});

		Run("email in: a mailbox that is not listened to is left before the next is opened, as its server may let in one at a time", []
		{
			const FInWorld World;
			Pretend::FMailbox Second;
			AddMailbox(Second);
			Second.Put(Mail::Wire::Compose(FInWorld::Letter("bob@customer.example", "One", "x")));
			bool bLeft = false;
			Second.WhileFetched = [&](Pretend::FTalk&) { // what the first is told is on its way, and waited for without hurry
				for (int Turn = 0; !bLeft && Turn < 1200; ++Turn)
				{
					std::this_thread::sleep_for(std::chrono::milliseconds(50));
					bLeft = World.Box.Heard().back().ends_with(" LOGOUT");
				}
			};
			FInWorld::Fetch();
			CHECK(bLeft);
			CHECK_EQ(World.Received(), FStrings{"unsorted bob@customer.example One"});
		});

		Run("email in: a mailbox whose password opens no more, or that says what is no text, says so and stops no other", []
		{
			FInWorld World;
			Pretend::FMailbox Second;
			AddMailbox(Second);
			const auto ComesToSecond = [&](const char* Subject)
			{
				Second.Put(Mail::Wire::Compose(FInWorld::Letter("bob@customer.example", Subject, "x")));
				FInWorld::Fetch();
				// Should nothing come, the test says what the second mailbox had against it.
				return FInWorld::Received().empty() ? "nothing came, and the second mailbox says: " + MailboxProblem("error_message", "id desc") : FInWorld::Received().back();
			};
			FInWorld::Write("fetchmail.server", World.MailboxServer, {{"user", "another"}}); // the password kept is for the name of before
			CHECK_EQ(ComesToSecond("One"), "unsorted bob@customer.example One");
			CHECK(Has(MailboxProblem(), "Type it again"));
			FInWorld::Write("fetchmail.server", World.MailboxServer, {{"user", "house"}});
			FInWorld::Fetch();
			CHECK_EQ(MailboxProblem(), "");
			World.Box.Says["SELECT "] = "% NO not \xFF\xFE you\r\n";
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
			World.Box.Put(Mail::Wire::Compose(FInWorld::Letter("bob@customer.example", "One", "x")));
			World.Box.Put(Mail::Wire::Compose(FInWorld::Letter("bob@customer.example", "Two", "x")));
			FInWorld::Fetch();
			CHECK(SavedBefore == 1 && World.Received().size() == 2);
		});

		Run("email in: a letter the mail server refuses to give out is passed over with a note once the next one is given out, and waits until then (772)", []
		{
			FInWorld World;
			const auto Comes = [&](const char* Subject)
			{ return World.Box.Put(Mail::Wire::Compose(FInWorld::Letter("bob@customer.example", Subject, "x"))); };
			const auto Refuses = [&](uint32_t Letter, const char* Words)
			{ World.Box.Says["UID FETCH " + std::to_string(Letter) + " "] = std::string("% NO ") + Words + "\r\n"; };
			const uint32_t One = Comes("One");
			Refuses(One, "it is broken");
			FInWorld::Fetch();
			CHECK(Has(MailboxProblem(), "it is broken") && ToSort(World.AsAdmin).empty()); // nothing waits behind it
			const uint32_t Two = Comes("Two");
			Refuses(Two, "nor this");
			FInWorld::Fetch();
			CHECK(Has(MailboxProblem(), "nor this") && ToSort(World.AsAdmin).empty()); // it refuses all alike
			World.Box.Says.erase("UID FETCH " + std::to_string(Two) + " ");
			Refuses(One, "[UNAVAILABLE] later");
			FInWorld::Fetch();
			CHECK(!MailboxProblem().empty() && ToSort(World.AsAdmin).empty()); // the server's own trouble
			Refuses(One, "it is broken");
			FInWorld::Fetch();
			CHECK_EQ(MailboxProblem(), "");
			const FJsonDoc Kept = ToSort(World.AsAdmin);
			CHECK(Kept.size() == 2 && Kept[0]["subject"] == "Two" && Has(Kept[1]["reason"].get<std::string>(), "does not give out one of the emails"));
			CHECK(World.Box.Read() == std::vector<uint32_t>{Two});
		});

		Run("email in: a letter another server placed meanwhile is not placed again", []
		{
			FInWorld World;
			World.Box.WhileFetched = [&](Pretend::FTalk&)
			{
				FInWorld::Write("fetchmail.server", World.MailboxServer, {{"next_number", 2}}); // a server that was thought gone has read it
			};
			World.Box.Put("From: bob@customer.example\r\nSubject: Once\r\n\r\nIt has no name by which it would be known again.");
			FInWorld::Fetch();
			CHECK(World.Received().empty() && World.Box.Read().empty() && MailboxProblem().empty());
			World.Box.WhileFetched = nullptr;
			World.Comes(FInWorld::Letter("bob@customer.example", "Next", "x"));
			CHECK_EQ(World.Received(), FStrings{"unsorted bob@customer.example Next"});
		});

		Run("email in: at another server, or as another user, the mailbox is read from its own letters on; saved as it was, nothing is skipped", []
		{
			FInWorld World;
			FInWorld::Write("fetchmail.server", World.MailboxServer, {{"user", "house"}, {"server", "127.0.0.1"}}); // as it was (F49)
			World.Comes(FInWorld::Letter("bob@customer.example", "Meanwhile", "x"));
			CHECK_EQ(World.Received().size(), size_t(1));
			for (const auto& [Field, Value, Other] : std::vector<std::tuple<const char*, const char*, const char*>>{{"user", "house", "another"}, {"server", "127.0.0.1", "elsewhere.example"}})
			{
				const size_t Before = FInWorld::Received().size();
				FInWorld::Write("fetchmail.server", World.MailboxServer, {{Field, Other}});
				FInWorld::Write("fetchmail.server", World.MailboxServer, {{Field, Value}, {"password", "house password"}});
				World.Comes(FInWorld::Letter("bob@customer.example", "Older", "x")); // it was there before Strata looked
				CHECK_EQ(World.Received().size(), Before);
				World.Comes(FInWorld::Letter("bob@customer.example", "Newer", "x"));
				CHECK_EQ(World.Received().size(), Before + 1);
			}
		});
		Run("email in: what was in the mailbox before stays there, and one made anew says so", []
		{
			FInWorld World;
			World.Comes(FInWorld::Letter("bob@customer.example", "One", "x"));
			CHECK_EQ(World.Received().size(), 1U);
			World.Box.Edition = 8;
			World.Comes(FInWorld::Letter("bob@customer.example", "Two", "x"));
			CHECK_EQ(World.Received().size(), 1U);
			CHECK(Has(MailboxProblem("note"), "made anew"));
			World.Comes(FInWorld::Letter("bob@customer.example", "Three", "x"));
			CHECK_EQ(World.Received().back(), "unsorted bob@customer.example Three");
		});

		Run("email in: of a letter beyond fifty megabytes only the head is fetched", []
		{
			FInWorld World;
			World.Box.SaidSize = (size_t{50} << 20U) + 1;
			World.Comes(FInWorld::Letter("eve@stranger.example", "Large", "the whole of it"));
			const FJsonDoc Kept = ToSort(World.AsAdmin);
			CHECK(Kept.size() == 1 && Kept[0]["subject"] == "Large" && Kept[0]["body"].get<std::string>().starts_with("[Only who wrote this email") && Has(Kept[0]["reason"].get<std::string>(), "too large"));
			World.Box.SaidSize = size_t{50} << 20U;
			World.Comes(FInWorld::Letter("bob@customer.example", "Just not", "the whole of it"));
			CHECK_EQ(ToSort(World.AsAdmin)[0]["body"], "the whole of it");
		});

		Run("email in: a mailbox that lets nobody in says so on its form, and is read again when it does", []
		{
			FInWorld World;
			World.Box.Password = "another";
			World.Comes(FInWorld::Letter("bob@customer.example", "One", "x"));
			CHECK(!MailboxProblem().empty() && World.Received().empty());
			const FRemote Tried = FInWorld::Call(World.AsAdmin, "fetchmail.server", {World.MailboxServer}, "test_connection");
			CHECK(Tried.Status != 200 && !Has(Tried.Body.dump(), "house password"));
			World.Box.Password = "house password";
			CHECK_EQ(World.Call(World.AsAdmin, "fetchmail.server", {World.MailboxServer}, "test_connection").Status, 200);
			FInWorld::Fetch();
			CHECK(MailboxProblem().empty() && World.Received().size() == 1);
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
			FInWorld::Write("fetchmail.server", World.MailboxServer, {{"active", false}});
			CHECK(!Fetching());
			FInWorld::Write("fetchmail.server", World.MailboxServer, {{"active", true}});
			CHECK(Fetching());
			AsSystem([](FEnv& Env)
			{
				Base::Write(Env.Ref("mail.ir_cron_mail_fetch"), Env.Vals({{"active", false}}));
				Env.Commit();
			});
			FInWorld::Write("fetchmail.server", World.MailboxServer, {{"name", "Ours still"}});
			CHECK(!Fetching()); // somebody stopped it by hand: another name does not start it again
			CHECK(Host::Upgrade({"mail"}, ErrorText));
			CHECK(!Fetching()); // nor does an upgrade
			FInWorld::Write("fetchmail.server", World.MailboxServer, {{"active", true}});
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Env["fetchmail.server"].Browse({World.MailboxServer}));
				Env.Commit();
			});
			CHECK(!Fetching());
		});
	}

	void AppsMailInTestsEach()
	{
		AnswerTests();
		EndlessTests();
		LongTests();
		PlaceTests();
		TrayTests();
		ReturnTests();
		MailboxTests();
		ListenTests();
	}
} // namespace

extern const FArea AppsMailInTests;
constinit const FArea AppsMailInTests("email in", {&AppTears}, AppsMailInTestsEach);
