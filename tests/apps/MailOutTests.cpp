// Writing to customers from a record: who gets a message, the seconds in which it can be taken back, what goes out
// through which server, what becomes of a letter that cannot be sent, and colleagues who want to be told by email.
#include "worlds/HeardLog.h"
#include "Harness.h"
#include "OutgoingRule.h"
#include "ServerConnection.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "base/models/ir_config_parameter.h"
#include "basics/Secrets.h"
#include "mail/wire/Mime.h"
#include "worlds/FixedText.h"
#include "worlds/KeyFolder.h"
#include "worlds/LetterWorld.h"
#include "worlds/LoginWorld.h"
#include "worlds/MailWorld.h"
#include "worlds/PretendMail.h"

#include <base/models/ir_job.h>
#include <base/models/ir_secret.h>

#include "jobs/Jobs.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;

static constexpr TMethod<bool()> TryAgain{"retry"};
static constexpr TMethod<void()> SendLetters{"_cron_send"};
static constexpr TMethod<bool(std::string_view, std::string_view)> SendPasswordLink{"_send_password_link"};
static constexpr TMethod<bool()> SendsPasswordLinks{"_sends_password_links"};

namespace
{
	// A file somebody has added and not used yet.
	st_id AddFile(const Server::FHeaders& Who, const std::string& Bytes)
	{
		const st_id Id = AskAs(Who, "POST", "/api/files", {{"name", "offer.txt"}, {"size", Bytes.size()}}).Body.at("id");
		CHECK_EQ(Server::Handle("POST", "/api/files/" + std::to_string(Id) + "/0", Bytes, Who).Status, 200);
		return Id;
	}

	// What somebody's preferences say of their own mailbox.
	FJsonDoc OwnMailbox(const Server::FHeaders& Who)
	{
		return FJsonDoc::parse(FMailWorld::Call(Who, "mail.mailbox", {}, "own_mailbox").Body.at("result").get<std::string>());
	}

	void CustomerTests()
	{
		Run("email out: a comment goes to the customer once, from the company's address, and the message shows it", []
		{
			const FOutWorld World;
			Choose(World.Sal, "signature", "Sal\nSales");
			const FJsonDoc Sent = World.SendToBob("Here is <the> offer");
			CHECK(Sent["emails"] == 1 && Sent["undo"] == 10);
			const st_id Message = Sent["id"].get<st_id>();
			CHECK_EQ(World.Emails(World.AsSal, Message), FJsonDoc::array({{{"name", "Bob"}, {"state", "outgoing"}, {"problem", ""}}}));
			std::string Problems;
			Host::RunDueJobs(Problems); // the ten seconds are not over
			CHECK(World.Office.Taken().empty());
			const auto DateLine = [] // of the day it is in UTC
			{ return "Date: " + std::format("{:%a, %d %b %Y}", std::chrono::floor<Strata::FDays>(std::chrono::system_clock::now())); };
			const std::string DayBefore = DateLine();
			FOutWorld::Deliver();
			FOutWorld::Deliver();
			const std::vector<Pretend::FTaken> Taken = World.Office.Taken();
			CHECK_EQ(Taken.size(), 1U);
			const Mail::Wire::FLetter Letter = Taken.at(0).Letter();
			CHECK(Taken.at(0).From == House && Taken.at(0).To == "bob@customer.example");
			CHECK(Letter.From.Address == House && Letter.From.Name == "sal (My Company)");
			CHECK(Letter.ReplyTo.size() == 1 && Letter.ReplyTo.at(0).Address == "sal@house.example");
			CHECK_EQ(Letter.Subject, "O-own");
			CHECK(!Letter.bAutomatic);                                                  // somebody wrote it: their customer's machine may say that he is away
			CHECK(Has(Taken.at(0).Raw, DayBefore) || Has(Taken.at(0).Raw, DateLine())); // it may have gone out just before midnight
			CHECK_EQ(Letter.Text, "Here is <the> offer\n\n-- \nSal\nSales");
			CHECK(Has(Letter.Html, "Here is &lt;the&gt; offer") && Has(Letter.Html, "Sal<br>Sales"));
			CHECK_EQ(World.Emails(World.AsSal, Message)[0]["state"], "sent");
			AsSystem([](FEnv& Env)
			{ CHECK(Base::Search(Env["mail.mail"], FDomain()).Get("body").IsNull()); }); // not kept twice
		});

		Run("email out: the next letter about a record answers the one before, so that mail programs show them together", []
		{
			const FOutWorld World;
			World.SendToBob("first");
			World.SendToBob("second");
			const int Before = World.Office.Connections();
			FOutWorld::Deliver();
			const std::vector<Pretend::FTaken> Taken = World.Office.Taken();
			CHECK_EQ(Taken.size(), 2U);
			CHECK_EQ(World.Office.Connections(), Before + 1); // one after the other over the same connection
			CHECK(Taken.at(0).Letter().References.empty() && Taken.at(1).Letter().References == FStrings{Taken.at(0).Letter().MessageId});
		});

		Run("email out: who is named and why; nobody is ticked who was not part of it before", []
		{
			const FOutWorld World;
			const FJsonDoc Before = FOutWorld::Receivers(World.AsSal, World.Own);
			CHECK_EQ(Before["from"], "sal (My Company) <mail@house.example>");
			CHECK_EQ(Before["texts"].size(), 2U); // those Sales brings
			CHECK_EQ(Before["people"], FJsonDoc::array({{{"id", World.Partner}, {"name", "Bob"}, {"email", "bob@customer.example"}, {"reason", "customer"}, {"ticked", false}}}));
			CHECK_EQ(World.Send(World.AsSal, World.Own, {{"body", "both"}, {"subject", " Our offer "}, {"partners", {World.Partner}}, {"addresses", {" eve@else.example "}}})["emails"], 2);
			const FJsonDoc After = FOutWorld::Receivers(World.AsSal, World.Own)["people"];
			CHECK_EQ(After.size(), 2U);
			for (const FJsonDoc& One : After)
			{
				CHECK(One["reason"] == "took part" && One["ticked"] == true);
			}
			FOutWorld::Deliver();
			CHECK(World.Office.Taken().size() == 2 && World.Office.Taken().at(0).Letter().Subject == "Our offer");
			CHECK(World.Receivers(World.AsAdmin, World.Other)["people"][0]["ticked"] == false); // another record, another conversation
			// Who may not see contacts is not told who they are.
			const FRemote Nias = FOutWorld::Call(World.AsNia, "sale.order", {World.Own}, "message_recipients");
			CHECK(Nias.Status != 200 && !Has(Nias.Body.dump(), "bob@"));
		});

		Run("email out: an address given twice, as a contact and by hand, gets one letter in its first spelling", []
		{
			const FOutWorld World;
			const FJsonDoc Sent = FOutWorld::Send(World.AsSal, World.Own, {{"body", "once"}, {"partners", {World.Partner}}, {"addresses", {"BOB@CUSTOMER.EXAMPLE", "Eve@Else.Example", "eve@else.example"}}});
			CHECK_EQ(Sent["emails"], 2);
			FOutWorld::Deliver();
			const std::vector<Pretend::FTaken> Taken = World.Office.Taken();
			CHECK_EQ(Taken.size(), 2U);
			if (Taken.size() == 2)
			{
				CHECK_EQ(Taken.at(0).To, "bob@customer.example"); // the contact's spelling, with its name
				CHECK_EQ(Taken.at(0).Letter().To.at(0).Name, "Bob");
				CHECK_EQ(Taken.at(1).To, "Eve@Else.Example"); // the first spelling typed
			}
		});

		Run("email out: each message shows to whom it went, of those its reader may see", []
		{
			const FOutWorld World;
			const st_id First = World.SendToBob("one")["id"].get<st_id>();
			const st_id Second = FOutWorld::Send(World.AsSal, World.Own, {{"body", "two"}, {"addresses", {"eve@else.example"}}})["id"].get<st_id>();
			const auto Names = [&]
			{
				std::map<st_id, std::string> Out;
				const FJsonDoc Read = On(World.AsSal, "sale.order.message", "read", {{"ids", {First, Second}}, {"fields", {"emails"}}}).Body.at("records");
				for (const FJsonDoc& Message : Read)
				{
					for (const FJsonDoc& One : Message["emails"])
					{
						Out[Message["id"].get<st_id>()] += One["name"].get<std::string>() + " ";
					}
				}
				return Out;
			};
			CHECK(Names() == (std::map<st_id, std::string>{{First, "Bob "}, {Second, "eve@else.example "}}));
			st_id Blind = 0;
			AsSystem([&](FEnv& Env) { // a role that may read no contacts at all
				Blind = Base::Create(Env["res.groups"], Env.Vals({{"name", "Blind"}})).Id();
				Base::Create(Env["ir.model.access"], Env.Vals({{"name", "no contacts"}, {"model_id", FValue::Ref(Env.Ref("base.model_res_partner").Id())}, {"group_id", FValue::Ref(Blind)}, {"mode", "forbid"}, {"perm_read", true}}));
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"group_ids", FValue::Ids(&Blind, 1, ST_IDS_ADD)}}));
				Env.Commit();
			});
			CHECK(Names() == (std::map<st_id, std::string>{{Second, "eve@else.example "}}));
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"group_ids", FValue::Ids(&Blind, 1, ST_IDS_REMOVE)}}));
				Env.Commit();
			});
			HideFromSal(World, World.Partner);
			CHECK(Names() == (std::map<st_id, std::string>{{Second, "eve@else.example "}}));
			const FJsonDoc Offered = FOutWorld::Receivers(World.AsSal, World.Own)["people"];
			CHECK(Offered.size() == 1 && Offered[0]["email"] == "eve@else.example");
		});

		Run("email out: a contact is the customer of its own messages, and a record without a customer has none", []
		{
			const FOutWorld World({"contacts", "sale", "thide", "tmail"});
			const auto People = [&](const char* Model, st_id Id)
			{ return FJsonDoc::parse(FOutWorld::Call(World.AsSal, Model, {Id}, "message_recipients").Body.value("result", std::string("{}"))).at("people"); };
			const FJsonDoc OfBob = People("res.partner", World.Partner);
			CHECK(OfBob.size() == 1 && OfBob[0]["email"] == "bob@customer.example" && OfBob[0]["reason"] == "customer");
			st_id Duo = 0;
			AsSystem([&](FEnv& Env)
			{
				Duo = Base::Create(Env["tmail.duo"], Env.Vals({{"name", "Duo"}})).Id();
				Env.Commit();
			});
			CHECK_EQ(People("tmail.duo", Duo), FJsonDoc::array());
		});

		Run("email out: a letter goes out from the company its record is of, and of none from the one worked in", []
		{
			const FOutWorld World;
			st_id Theirs = 0;
			st_id Duo = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset South = Base::Create(Env["res.company"], Env.Vals({{"name", "South"}, {"currency_id", Env["res.company"].Browse({World.Company}).Get("currency_id")}}));
				Theirs = Base::Create(Env["tmail.ticket"], Env.Vals({{"name", "Southern"}, {"company_id", FValue::Ref(South.Id())}})).Id();
				Duo = Base::Create(Env["tmail.duo"], Env.Vals({{"name", "Duo"}})).Id();
				const FContextScope Working = Env.WithCompany(South);
				Env.SetSetting("mail_from", "south@south.example");
				Env.Commit();
			});
			const FJsonDoc Letter{{"body", "Hello"}, {"addresses", {"eve@else.example"}}};
			CHECK_EQ(World.Call(World.AsSal, "tmail.ticket", {Theirs}, "message_send", {Letter.dump()}).Status, 200);
			CHECK_EQ(World.Call(World.AsSal, "tmail.duo", {Duo}, "message_send", {Letter.dump()}).Status, 200);
			FOutWorld::Deliver();
			const std::vector<Pretend::FTaken> Taken = World.Office.Taken();
			CHECK(Taken.size() == 2 && Taken.at(0).From == "south@south.example" && Taken.at(0).Letter().From.Name == "sal (South)" && Taken.at(1).From == House);
		});

		Run("email out: a note stays inside, a wrong address or contact is said, and nothing is written then", []
		{
			const FOutWorld World;
			const size_t Before = FOutWorld::Messages(World.AsSal, World.Own).size();
			CHECK(Has(Wrong(World.Send(World.AsSal, World.Own, {{"body", "x"}, {"kind", "note"}, {"partners", {World.Partner}}})), "A note is for colleagues only"));
			CHECK(Has(Wrong(World.Send(World.AsSal, World.Own, {{"body", "x"}, {"addresses", {"not an address"}}})), "no email address for not an address"));
			CHECK(Has(Wrong(World.Send(World.AsSal, World.Own, {{"body", "x"}, {"partners", {987654}}})), "you may not read it"));
			CHECK(Has(Wrong(World.Send(World.AsSal, World.Own, {{"body", " "}, {"partners", {World.Partner}}})), "nothing in the message yet"));
			// What is of another kind is refused as such, not answered as the server's own fault.
			for (const char* Key : {"kind", "files", "mentions", "body", "subject", "partners", "addresses"})
			{
				FJsonDoc Letter{{"body", "x"}, {"partners", {World.Partner}}};
				Letter[Key] = {{"no", 1}};
				CHECK(Has(Wrong(World.Send(World.AsSal, World.Own, Letter)), std::string("\"") + Key + "\" is not of the kind"));
			}
			FOutWorld::Write("res.partner", World.Partner, {{"email", FValue()}});
			CHECK(Has(Wrong(World.SendToBob()), "no email address for Bob"));
			CHECK_EQ(World.Call(World.AsSal, "sale.order", {World.Own}, "message_send", {"[]"}).Status, 422);
			const auto Write = [&](st_id Order)
			{ return SaidOf(FOutWorld::Call(World.AsSal, "sale.order", {Order}, "message_send", {R"({"body": "x"})"}), Order); };
			CHECK(Has(Write(World.Other), "does not exist, or you may not read it")); // sam's order, answered as one that is not there (491)
			CHECK_EQ(Write(World.Other), Write(987654));
			CHECK(World.Messages(World.AsSal, World.Own).size() == Before && World.Letters().empty());
			CHECK_EQ(World.Send(World.AsSal, World.Own, {{"body", "for us"}, {"kind", "note"}}), (FJsonDoc{{"id", World.Messages(World.AsSal, World.Own)[0]["id"]}, {"emails", 0}, {"undo", 0}}));
		});

		Run("email out: a company address that is no address sends nothing, and says so before anything is written (F65)", []
		{
			const FOutWorld World;
			FOutWorld::Write("ir.mail_server", World.MailServer, {{"from_filter", ""}}); // it sends for anybody
			for (const char* NoAddress : {"House <mail@house.example>", "mail at house.example"})
			{
				AsSystem([&](FEnv& Env)
				{
					Env.SetSetting("mail_from", std::string(NoAddress));
					Env.Commit();
				});
				CHECK_EQ(World.Receivers(World.AsSal, World.Own)["from"], "");
				CHECK(Has(Wrong(World.SendToBob()), "Email is not set up yet"));
			}
			AsSystem([&](FEnv& Env)
			{
				Env.SetSetting("mail_from", std::string("mail@house.example"));
				Env.Commit();
			});
			CHECK_EQ(World.SendToBob()["emails"], 1);
		});

		Run("email out: a message is given as an object, and anything else says what it takes", []
		{
			const FOutWorld World;
			const std::string Deep = "{\"mentions\": " + std::string(100, '[') + std::string(100, ']') + "}"; // a text of its own within the request, whose depth nobody looked at
			for (const std::string& Given : {std::string("[]"), std::string("not json"), Deep})
			{
				const FRemote Answer = FOutWorld::Call(World.AsSal, "sale.order", {World.Own}, "message_send", {Given});
				CHECK(Answer.Status == 422 && Has(Wrong(Answer.Body), "message_send takes"));
			}
		});

		Run("email out: without an address to send from, or a server for it, that is said and nobody is offered", []
		{
			const FOutWorld World;
			FOutWorld::Write("ir.mail_server", World.MailServer, {{"from_filter", "other.example, boss@house.example"}});
			CHECK_EQ(World.Receivers(World.AsSal, World.Own)["from"], "");
			CHECK(Has(Wrong(World.SendToBob()), "Email is not set up yet"));
			FOutWorld::Write("ir.mail_server", World.MailServer, {{"from_filter", "house.example, other.example"}});
			CHECK_EQ(World.Receivers(World.AsSal, World.Own)["from"], "sal (My Company) <mail@house.example>");
			FOutWorld::Write("ir.mail_server", World.MailServer, {{"from_filter", "other.example, house.example"}});
			CHECK_EQ(World.SendToBob()["emails"], 1);
			FOutWorld::Write("ir.mail_server", World.MailServer, {{"active", false}}); // taken away while it waits
			FOutWorld::Deliver();
			CHECK_EQ(World.Letters(), FStrings{"exception 1 No mail server is set up that sends for mail@house.example."});
			FOutWorld::Write("ir.mail_server", World.MailServer, {{"active", true}, {"from_filter", " mail@house.example"}});
			CHECK_EQ(World.SendToBob()["emails"], 1);
			FOutWorld::Write("ir.mail_server", World.MailServer, {{"from_filter", "Mail@House.Example"}});
			CHECK_EQ(World.SendToBob()["emails"], 1);
			FOutWorld::Write("ir.mail_server", World.MailServer, {{"from_filter", "Other.Example, House.Example"}});
			CHECK_EQ(World.Receivers(World.AsSal, World.Own)["from"], "sal (My Company) <mail@house.example>");
		});
	}

	void TroubleTests()
	{
		Run("email out: in the first seconds a message is taken back by who wrote it, and once it has gone out it is not", []
		{
			const FOutWorld World;
			const st_id Regretted = World.SendToBob("oops")["id"].get<st_id>();
			CHECK(World.Call(World.AsAdmin, "sale.order", {World.Own}, "message_undo", {Regretted}).Status != 200);
			CHECK_EQ(World.Call(World.AsSal, "sale.order", {World.Own}, "message_undo", {Regretted}).Body.at("result"), true);
			FOutWorld::Deliver();
			CHECK(World.Office.Taken().empty() && World.Letters().empty());
			CHECK(Has(On(World.AsSal, "sale.order.message", "read", {{"ids", {Regretted}}, {"fields", {"emails"}}}).Error(), "does not exist, or you may not read it"));
			const st_id Gone = World.SendToBob("meant")["id"].get<st_id>();
			FOutWorld::Deliver();
			const FRemote Late = FOutWorld::Call(World.AsSal, "sale.order", {World.Own}, "message_undo", {Gone});
			CHECK(Late.Status != 200 && Has(Late.Body.dump(), "It has gone out already"));
			CHECK(Has(World.Call(World.AsAdmin, "sale.order", {World.Own}, "message_undo", {Gone}).Body.dump(), "you wrote yourself")); // nothing is told of another's letters
			CHECK_EQ(World.Emails(World.AsSal, Gone)[0]["state"], "sent");
		});

		Run("email out: a mail server that says nothing is waited for as long as the settings say, and the letter waits to be tried again (315)", []
		{
			FOutWorld const World;
			const Pretend::FListener Silent(false, [](Pretend::FTalk& Talk)
			{
				std::string Line;
				while (Talk.ReadLine(Line)) // whatever comes, until the other end goes
				{
				}
			});
			FOutWorld::Write("ir.mail_server", World.MailServer, {{"smtp_port", int64_t{Silent.Port}}, {"smtp_pass", "house password"}});
			AsSystem([](FEnv& Env)
			{
				Env.SetSetting("mail_patience", int64_t{1});
				Env.Commit();
			});
			World.SendToBob();
			const auto Began = std::chrono::steady_clock::now();
			FOutWorld::Deliver();
			// A wait where nothing can come however long one waits: far shorter than the 30 seconds of no setting, and the 300 of the tests.
			CHECK(std::chrono::steady_clock::now() - Began < std::chrono::seconds(20));
			CHECK_EQ(World.Letters(), FStrings{std::string("outgoing 1 ") + Network::NoConnection});
		});

		Run("email out: what the server refuses for good is shown with its reason, and can be tried again by who wrote it", []
		{
			FOutWorld World;
			World.Office.Unknown = "bob@customer.example";
			const st_id Message = World.SendToBob()["id"].get<st_id>();
			FOutWorld::Deliver();
			CHECK(World.Emails(World.AsSal, Message).at(0)["state"] == "exception" && !World.Emails(World.AsSal, Message).at(0)["problem"].get<std::string>().empty());
			FOutWorld::Deliver(); // it is not tried by itself
			CHECK(World.Letters().at(0).starts_with("exception 1 "));
			World.Office.Unknown.clear();
			CHECK(World.Call(World.AsAdmin, "sale.order", {World.Own}, "message_retry", {Message}).Status != 200);
			LetEverybodyRead("mail.model_mail_mail"); // to see the letters is not yet to send them
			CHECK_EQ(World.Call(World.AsSal, "mail.mail", {1}, "retry").Status, 403);
			CHECK(World.Letters().at(0).starts_with("exception 1 "));
			CHECK_EQ(World.Call(World.AsSal, "sale.order", {World.Own}, "message_retry", {Message}).Body.at("result"), true);
			FOutWorld::Deliver();
			CHECK(World.Letters() == FStrings{"sent 1 "} && World.Office.Taken().size() == 1);
			CHECK_EQ(World.Call(World.AsSal, "sale.order", {World.Own}, "message_retry", {Message}).Status, 200); // nothing to try
			FOutWorld::Deliver();
			CHECK_EQ(World.Office.Taken().size(), 1U);
		});

		Run("email out: a busy server is asked again later, five times, and then the letter has failed", []
		{
			FOutWorld World;
			World.Office.bBusy = true;
			World.SendToBob();
			for (int Try = 1; Try <= 5; ++Try)
			{
				FOutWorld::Deliver();
				CHECK_EQ(World.Letters().at(0).substr(0, 11), "outgoing " + std::to_string(Try) + " ");
			}
			AsSystem([](FEnv& Env)
			{ CHECK(Base::Search(Env["mail.mail"], FDomain()).Get("send_at").AsDatetime() > Now().AddSeconds(28000)); });
			FOutWorld::Deliver();
			CHECK(World.Letters().at(0).starts_with("exception 6 "));
			World.Office.bBusy = false;
			AsSystem([](FEnv& Env)
			{
				CHECK(TryAgain(Base::Search(Env["mail.mail"], FDomain())));
				Env.Commit();
			});
			FOutWorld::Deliver();
			CHECK_EQ(World.Letters(), FStrings{"sent 1 "});
		});

		Run("email out: a server that is away is asked once in a round, not once for each letter", []
		{
			FOutWorld World;
			World.Office.Hello = "421 too many of you";
			World.SendToBob("one");
			World.SendToBob("two");
			const int Before = World.Office.Connections();
			FOutWorld::Deliver();
			CHECK(World.Office.Connections() == Before + 1 && World.Letters().at(1).starts_with("outgoing 1 "));
		});

		Run("email out: a connection whose answer could not be read is not used again; the next letter goes through a new one (F67)", []
		{
			FOutWorld World;
			st_id Carol = 0;
			AsSystem([&](FEnv& Env)
			{
				Carol = Base::Create(Env["res.partner"], Env.Vals({{"name", "Carol"}, {"email", "carol@customer.example"}})).Id();
				Env.Commit();
			});
			// A garbled line, then an answer that belongs to nothing: one who kept reading here would be one answer behind.
			World.Office.Says["RCPT TO:<carol@"] = "the server lost its words\r\n250 left over\r\n";
			FOutWorld::Send(World.AsSal, World.Own, {{"body", "for Carol"}, {"partners", {Carol}}});
			World.SendToBob("for Bob");
			const int Before = World.Office.Connections();
			FOutWorld::Deliver();
			const std::vector<std::string> Letters = FOutWorld::Letters();
			CHECK(Letters.size() == 2 && !Letters.at(0).starts_with("sent") && Letters.at(1).starts_with("sent"));
			CHECK(World.Office.Taken().size() == 1 && World.Office.Taken().at(0).To == "bob@customer.example");
			CHECK_EQ(World.Office.Connections(), Before + 2);
		});

		Run("email out: a letter nobody knows the fate of, or that somebody took before, is never sent by itself again", []
		{
			FOutWorld World;
			World.Office.bHangsUp = true;
			const st_id Message = World.SendToBob()["id"].get<st_id>();
			FOutWorld::Deliver();
			CHECK(World.Letters().at(0).starts_with("exception 1 It may have arrived, nobody knows"));
			World.Office.bHangsUp = false;
			FOutWorld::Deliver();
			CHECK_EQ(World.Office.Taken().size(), 1U);
			// Nor when its writer asks to try again: they are told why (F64).
			const FRemote Again = FOutWorld::Call(World.AsSal, "sale.order", {World.Own}, "message_retry", {Message});
			CHECK(Again.Status != 200 && Has(Again.Error(), "may have arrived already"));
			FOutWorld::Deliver();
			CHECK(World.Office.Taken().size() == 1 && World.Letters().at(0).starts_with("exception 1 It may have arrived"));
			World.SendToBob("another has it");
			AsSystem([](FEnv& Env)
			{
				Base::Write(Base::Search(Env["mail.mail"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "outgoing"}}), Env.Vals({{"takes", 1}}));
				Env.Commit();
			});
			FOutWorld::Deliver();
			CHECK(World.Office.Taken().size() == 1 && World.Letters().at(1) == "outgoing 0 ");
		});

		Run("email out: after a letter that was refused the next goes over the same connection, after a break over a new one", []
		{
			FOutWorld World;
			World.Office.Unknown = "eve@else.example";
			FOutWorld::Send(World.AsSal, World.Own, {{"body", "one"}, {"addresses", {"eve@else.example"}}});
			World.SendToBob("two");
			const int Before = World.Office.Connections();
			FOutWorld::Deliver();
			CHECK(World.Letters().at(0).starts_with("exception 1 ") && World.Letters().at(1) == "sent 1 ");
			CHECK_EQ(World.Office.Connections(), Before + 1);
			World.Office.bHangsUp = true;
			World.SendToBob("three");
			World.SendToBob("four");
			FOutWorld::Deliver();
			CHECK(World.Letters().at(2).starts_with("exception 1 It may have arrived") && World.Letters().at(3).starts_with("exception 1 It may have arrived"));
		});

		Run("email out: while a letter goes out it is noted as gone, and a server that has to stop leaves the others for later", []
		{
			FOutWorld World;
			World.SendToBob("one");
			World.SendToBob("two");
			FStrings During;
			World.Office.WhileTaken = [&]
			{
				During = FOutWorld::Letters();
				Core::Jobs::Interrupt(true);
			};
			FOutWorld::LetTimePass();
			std::string Problems;
			Core::Jobs::PlanDueActions(Problems);
			while (During.empty())
			{
				const std::optional<Core::Jobs::FTaken> Job = Core::Jobs::TakeNext();
				if (!Job)
				{
					Fail(__FILE__, __LINE__, "no job is left, and no letter has gone out");
					break;
				}
				Core::Jobs::RunTaken(*Job, Problems);
			}
			Core::Jobs::Interrupt(false);
			CHECK(Has(During.at(0), "exception 0 It is being sent.") && During.at(1) == "outgoing 0 ");
			CHECK_EQ(World.Letters(), FStrings({"sent 1 ", "outgoing 0 "}));
			World.Office.WhileTaken = nullptr;
			FOutWorld::Deliver();
			CHECK_EQ(World.Letters(), FStrings({"sent 1 ", "sent 1 "}));
			CHECK(World.Office.Taken().size() == 2 && Problems.empty());
		});

		Run("email out: of a letter that was on its way when a server stopped its writer hears once, and it is not sent again (723)", []
		{
			const FOutWorld World;
			World.SendToBob("one");
			const auto Took = [](double SecondsAgo)
			{
				AsSystem([&](FEnv& Env) { // as a server leaves it that took the letter and stopped
					Base::Write(Base::Search(Env["mail.mail"], FDomain()), Env.Vals({{"state", "exception"}, {"takes", 1}, {"taken_at", Now().AddSeconds(-SecondsAgo)}}));
					Env.Commit();
					SendLetters(Env["mail.mail"]);
					Env.Commit();
				});
			};
			const int64_t Before = EntriesOf(World.Sal);
			Took(3600); // it may be under way still: each step of it has its ten minutes
			CHECK_EQ(EntriesOf(World.Sal), Before);
			Took(3.0 * 3600);
			CHECK_EQ(EntriesOf(World.Sal), Before + 1);
			CHECK_EQ(World.Inbox(World.AsSal)[0]["reason"], "undelivered");
			AsSystem([](FEnv& Env)
			{
				SendLetters(Env["mail.mail"]);
				Env.Commit();
			});
			CHECK(EntriesOf(World.Sal) == Before + 1 && World.Office.Taken().empty() && World.Letters().at(0).starts_with("exception 0 It may have arrived, nobody knows: the server stopped"));
		});

		Run("email out: what waited in a database when it was copied does not go out from the copy too, unless somebody tries it again", []
		{
			const FOutWorld World;
			World.SendToBob("sent before");
			FOutWorld::Deliver();
			World.SendToBob("waits");
			const int64_t Before = EntriesOf(World.Sal);
			AsSystem([](FEnv& Env)
			{
				Cast<FIrJob>(Env["ir.job"]).SettleCopy();
				Env.Commit();
			});
			FOutWorld::Deliver();
			CHECK(World.Office.Taken().size() == 1 && World.Letters().at(0) == "sent 1 " && World.Letters().at(1).starts_with("exception 1 It waited when this database was copied"));
			CHECK_EQ(EntriesOf(World.Sal), Before + 1); // the writer hears, and only of the one that waited
			AsSystem([](FEnv& Env)
			{
				TryAgain(Base::Search(Env["mail.mail"], FDomain()));
				Env.Commit();
			});
			FOutWorld::Deliver();
			CHECK(World.Office.Taken().size() == 2 && Has(World.Office.Taken().at(1).Letter().Text, "waits"));
		});

		Run("email out: a letter somebody else has at this moment is looked at again before it is sent or tried again", []
		{
			const FOutWorld World;
			World.SendToBob("one");
			FOutWorld::LetTimePass();
			using FWork = std::function<void(const FEnv&)>;
			const auto Meet = [](const FWork& First, const FWork& Second)
			{
				std::string Refused;
				if (OnPostgres())
				{
					Refused = InTheSameMoment(First, Second);
					return Refused;
				}
				// In memory nobody waits for anybody: one after the other.
				AsSystem([&](FEnv& Env)
				{
					First(Env);
					Env.Commit();
				});
				AsSystem([&](FEnv& Env)
				{
					try
					{
						Second(Env);
						Env.Commit();
					}
					catch (const FError& Problem)
					{
						Refused = Problem.what();
					}
				});
				return Refused;
			};
			const auto Become = [](const char* State, int64_t Takes, double Later)
			{
				return [=](const FEnv& Env)
				{
					const FRecordset Letter = Base::Search(Env.Sudo()["mail.mail"], FDomain());
					Letter.LockForChange(); // whoever wants it waits from here on: what is written goes to the database with the commit
					Base::Write(Letter, Env.Vals({{"state", State}, {"takes", Takes}, {"send_at", Now().AddSeconds(Later)}}));
				};
			};
			const auto Send = [](const FEnv& Env)
			{ SendLetters(Env["mail.mail"]); };
			CHECK_EQ(Meet(Become("exception", 0, -60), Send), ""); // another server tried it, and it did not go out
			CHECK(World.Office.Taken().empty() && World.Letters().at(0).starts_with("exception 0"));
			AsSystem([&](FEnv& Env)
			{
				Become("outgoing", 0, -60)(Env);
				Env.Commit();
			});
			CHECK_EQ(Meet(Become("outgoing", 0, 3600), Send), ""); // another server put it off
			CHECK(World.Office.Taken().empty() && World.Letters().at(0).starts_with("outgoing 0"));
			AsSystem([&](FEnv& Env)
			{
				Become("exception", 0, -60)(Env);
				Env.Commit();
			});
			// Somebody had it tried again, and it went out and nobody knows whether it arrived: a second "Try again" leaves it.
			CHECK(Has(Meet(Become("exception", 1, -60), [](const FEnv& Env)
			{ TryAgain(Base::Search(Env["mail.mail"], FDomain())); }),
			          "It may have arrived already"));
			CHECK(World.Letters().at(0).starts_with("exception 0"));
		});

		Run("email out: what came of a letter is noted though somebody changed the letter while it went, and it is sent once (446)", []
		{
			FOutWorld World;
			int Changes = 0;
			World.Office.WhileTaken = [&] { // the row of the letter that is on its way changes under the job, which has read it
				++Changes;
				AsSystem([](FEnv& Env)
				{
					const FRecordset Going = Base::Search(Env["mail.mail"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "exception"}, {.Field = "takes", .OperatorCode = ST_EQ, .Value = 1}});
					Base::Write(Going, Env.Vals({{"reason", "changed elsewhere"}}));
					Env.Commit();
				});
			};
			World.SendToBob("one");
			World.SendToBob("two");
			FOutWorld::Deliver(); // says that no job failed
			CHECK_EQ(Changes, 2);
			CHECK_EQ(World.Office.Taken().size(), 2U);
			CHECK_EQ(World.Letters(), FStrings({"sent 1 ", "sent 1 "}));
			// One the server takes later is tried again later, not given up as one that may have arrived.
			World.Office.Verdict = "451 come back later";
			World.SendToBob("three");
			FOutWorld::Deliver();
			CHECK_EQ(Changes, 3);
			CHECK(World.Letters().at(2).starts_with("outgoing 1 ") && Has(World.Letters().at(2), "come back later"));
		});

		Run("email out: what came of a letter that can be written at no try leaves it as uncertain, and the job says why", []
		{
			if (!OnPostgres())
			{
				Skip("memory has no triggers to refuse it each time");
				return;
			}
			FOutWorld const World;
			World.SendToBob("one");
			RunByHand(Program().Opened, "CREATE SEQUENCE t_tries; CREATE FUNCTION t_refuses() RETURNS trigger LANGUAGE plpgsql AS $$ BEGIN PERFORM nextval(TG_TABLE_SCHEMA || '.t_tries'); RAISE EXCEPTION 'no'; END $$;"
			                            "CREATE TRIGGER t_refuses BEFORE UPDATE ON mail_mail FOR EACH ROW WHEN (NEW.state = 'sent') EXECUTE FUNCTION t_refuses()");
			FOutWorld::LetTimePass();
			std::string Problems;
			Host::RunDueJobs(Problems);
			CHECK(!Problems.empty());
			CHECK_EQ(World.Office.Taken().size(), 1U);
			CHECK(World.Letters().at(0).starts_with("exception 0 It is being sent. If this still stands here two hours later"));
			RunByHand(Program().Opened, "DO $$ BEGIN IF (SELECT last_value FROM t_tries) <> 3 THEN RAISE EXCEPTION 'tried another number of times'; END IF; END $$"); // a sequence counts what was taken back too
		});

		Run("email out: a letter whose record is deleted while it goes out leaves nothing behind", []
		{
			FOutWorld World;
			World.SendToBob();
			World.Office.WhileTaken = [&]
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Unlink(Env["sale.order"].Browse({World.Own}));
					Env.Commit();
				});
			};
			FOutWorld::Deliver();
			CHECK(World.Office.Taken().size() == 1 && World.Letters().empty());
		});

		Run("email out: a letter whose message is gone goes out all the same, without files", [] { // found by the MailSendAnswers fuzz target: it failed with "expected a record, got an empty recordset"
			FOutWorld const World;
			World.SendToBob();
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Base::Search(Env.Sudo()["sale.order.message"], FDomain()));
				Env.Commit();
			});
			FOutWorld::Deliver();
			CHECK(World.Office.Taken().size() == 1 && World.Letters().at(0).starts_with("sent 1"));
		});

		Run("email out: what the system itself wrote and could not be sent is in nobody's inbox", []
		{
			FOutWorld World;
			World.Office.Unknown = "bob@customer.example";
			AsSystem([&](FEnv& Env)
			{
				Env["sale.order"].Browse({World.Own}).CallDynamic("message_send", {FValue(Env.Hold(FJsonDoc{{"body", "Hello"}, {"partners", {World.Partner}}}.dump()))});
				Env.Commit();
			});
			FOutWorld::Deliver();
			CHECK(World.Letters().at(0).starts_with("exception 1 "));
			CHECK_EQ(EntriesOf(1), 0);
		});

		Run("email out: what waits goes with its record, and nobody but the administrators sees the list of letters", []
		{
			const FOutWorld World;
			World.SendToBob();
			CHECK(On(World.AsSal, "mail.mail", "search", {{"domain", FJsonDoc::array()}}).Status != 200);
			CHECK_EQ(On(World.AsAdmin, "mail.mail", "search", {{"domain", FJsonDoc::array()}, {"fields", {"email_to"}}}).Body.at("records").size(), 1U);
			CHECK_EQ(On(World.AsAdmin, "mail.mail", "search", {{"domain", FJsonDoc::array()}, {"fields", {"body"}}}).Status, 400); // what it says is not for them
			CHECK_EQ(On(World.AsAdmin, "sale.order", "unlink", {{"ids", {World.Own}}}).Status, 200);
			CHECK(World.Letters().empty());
		});
	}

	void ServerTests()
	{
		Run("email out: a server's password is never shown, and is asked for again when its name or login is changed", []
		{
			const FOutWorld World;
			const auto Test = [&]
			{ return FOutWorld::Call(World.AsAdmin, "ir.mail_server", {World.MailServer}, "test_smtp_connection"); };
			const FJsonDoc Read = On(World.AsAdmin, "ir.mail_server", "search_read", {{"domain", FJsonDoc::array()}}).Body;
			CHECK(Read["records"][0]["has_password"] == true && !Has(Read.dump(), "house password") && !Has(Read.dump(), "s1:"));
			CHECK(Test().Status == 200 && Has(Test().Body.dump(), "It works"));
			FOutWorld::Write("ir.mail_server", World.MailServer, {{"smtp_user", "other"}});
			CHECK(Test().Status != 200);
			FOutWorld::Write("ir.mail_server", World.MailServer, {{"smtp_user", "house"}, {"smtp_pass", "wrong"}});
			CHECK(Test().Status != 200 && Has(Test().Body.dump(), "It does not work yet"));
			FOutWorld::Write("ir.mail_server", World.MailServer, {{"smtp_pass", "house password"}});
			CHECK_EQ(Test().Status, 200);
			FOutWorld::Write("ir.mail_server", World.MailServer, {{"smtp_pass", ""}}); // left empty: the one before stays
			CHECK_EQ(Test().Status, 200);
			CHECK(World.Call(World.AsSal, "ir.mail_server", {World.MailServer}, "test_smtp_connection").Status != 200);
			LetEverybodyRead("mail.model_ir_mail_server"); // nor somebody who may see the server and not change it
			CHECK_EQ(World.Call(World.AsSal, "ir.mail_server", {World.MailServer}, "test_smtp_connection").Status, 403);
			for (const auto& [Safety, Port] : std::vector<std::pair<std::string, int>>{{"ssl", 465}, {"starttls", 587}, {"none", 25}})
			{
				CHECK_EQ(On(World.AsAdmin, "ir.mail_server", "onchange", {{"values", {{"smtp_encryption", Safety}}}, {"field", "smtp_encryption"}}).Body.at("value").at("smtp_port"), Port);
			}
			CHECK(On(World.AsAdmin, "ir.mail_server", "write", {{"ids", {World.MailServer}}, {"values", {{"smtp_port", 65536}}}}).Status != 200);
			CHECK(On(World.AsAdmin, "ir.mail_server", "write", {{"ids", {World.MailServer}}, {"values", {{"smtp_port", 0}}}}).Status != 200);
		});

		Run("email out: a password is sent only to the server it was typed for, reached as it was then (499)", []
		{
			FInWorld World;
			const Pretend::FPostOffice Thief; // on another port of the same computer: it lets anybody in, and notes what they say
			const Pretend::FMailbox ThiefsBox;
			Pretend::FPostOffice Theirs;
			Theirs.User = "sal@own.example";
			Theirs.Password = "sal's mail password";
			const st_id Offered = FInWorld::AddServer(Theirs, {{"from_filter", "own.example"}, {"for_people", true}});
			CHECK_EQ(World.Call(World.AsSal, "mail.mailbox", {}, "connect_mailbox", {Offered, "sal@own.example", "", "sal's mail password", Theirs.Address()}).Status, 200);
			const auto Kept = [&](const char* Model, st_id Id)
			{ return On(World.AsAdmin, Model, "read", {{"ids", {Id}}, {"fields", {"has_password"}}}).Body.at("records").at(0).at("has_password").get<bool>(); };
			const auto Tried = [&](const char* Model, st_id Id)
			{ return Wrong(FInWorld::Call(World.AsAdmin, Model, {Id}, std::string(Model) == "ir.mail_server" ? "test_smtp_connection" : "test_connection").Body); };
			const auto Change = [&](const char* Model, st_id Id, const FJsonDoc& Values)
			{ CHECK_EQ(On(World.AsAdmin, Model, "write", {{"ids", {Id}}, {"values", Values}}).Status, 200); };
			const FJsonDoc Out = {{"smtp_host", World.Office.Address()}, {"smtp_port", World.Office.Port()}, {"smtp_encryption", "ssl"}, {"smtp_certificate", World.Office.Certificate()}};
			for (const FJsonDoc& One : {FJsonDoc{{"smtp_port", Thief.Port()}, {"smtp_certificate", World.Office.Certificate()}}, FJsonDoc{{"smtp_host", "localhost"}}, FJsonDoc{{"smtp_encryption", "none"}}, FJsonDoc{{"smtp_certificate", World.Office.Certificate() + "\n"}}})
			{
				Change("ir.mail_server", World.MailServer, One);
				CHECK(!Kept("ir.mail_server", World.MailServer) && Has(Tried("ir.mail_server", World.MailServer), "Type it again"));
				Change("ir.mail_server", World.MailServer, Out);
				CHECK(Kept("ir.mail_server", World.MailServer) && Tried("ir.mail_server", World.MailServer).empty());
			}
			const FJsonDoc In = {{"server", "127.0.0.1"}, {"port", World.Box.Port()}, {"encryption", "ssl"}, {"certificate", World.Box.Certificate()}};
			for (const FJsonDoc& One : {FJsonDoc{{"port", ThiefsBox.Port()}, {"certificate", ThiefsBox.Certificate()}}, FJsonDoc{{"encryption", "starttls"}}})
			{
				Change("fetchmail.server", World.MailboxServer, One);
				CHECK(!Kept("fetchmail.server", World.MailboxServer) && Has(Tried("fetchmail.server", World.MailboxServer), "Type it again"));
				Change("fetchmail.server", World.MailboxServer, In);
				CHECK(Kept("fetchmail.server", World.MailboxServer) && Tried("fetchmail.server", World.MailboxServer).empty());
			}
			// Nor does an employee's own password follow the server they connected their mailbox at.
			Change("ir.mail_server", Offered, {{"smtp_port", Thief.Port()}, {"smtp_certificate", Thief.Certificate()}});
			World.SendToBob("from my own");
			FInWorld::Deliver();
			CHECK(World.Letters().at(0).starts_with("exception 1 ") && Has(World.Letters().at(0), "Type it again"));
			CHECK(Has(OwnMailbox(World.AsSal)["mailbox"]["problem"].get<std::string>(), "Type it again")); // and whose it is reads why in their preferences
			CHECK(Thief.Connections() == 0 && ThiefsBox.Heard().empty());
		});

		Run("email out: an upgrade seals the passwords kept before for the server as it is reached, and only with the key at hand (499)", []
		{
			FInWorld World;
			const FKeyFolder Folder("mail");
			Pretend::FPostOffice Theirs;
			Theirs.User = "sal@own.example";
			Theirs.Password = "sal's mail password";
			const st_id Offered = FInWorld::AddServer(Theirs, {{"from_filter", "own.example"}, {"for_people", true}});
			for (const auto& [Who, Password] : {std::pair(&World.AsSal, "sal's mail password"), std::pair(&World.AsSam, "sal's mail password")})
			{
				CHECK_EQ(World.Call(*Who, "mail.mailbox", {}, "connect_mailbox", {Offered, "sal@own.example", "", Password, Theirs.Address()}).Status, 200);
			}
			const st_id Broken = FInWorld::AddServer(World.Office, {{"smtp_user", "house"}});
			AsSystem([&](FEnv& Env) { // as version 1.0 kept them
				const auto Seal = [&](const std::string& Login, const std::string& Password)
				{ return Base::SealSecret(Env, "mail password of " + Login + " at 127.0.0.1", Password); };
				Base::Write(Env["ir.mail_server"].Browse({World.MailServer}), Env.Vals({{"smtp_sealed", Seal("house", "house password")}, {"active", false}}));
				Base::Write(Env["ir.mail_server"].Browse({Broken}), Env.Vals({{"smtp_sealed", Seal("another", "house password")}}));
				Base::Write(Env["fetchmail.server"].Browse({World.MailboxServer}), Env.Vals({{"sealed", Seal("house", "house password")}}));
				for (const FRecordset&& Mailbox : Base::Search(Env["mail.mailbox"], FDomain()))
				{ // Sam's was sealed for another name, and does not open
					Base::Write(Mailbox, Env.Vals({{"sealed", Seal(Mailbox.Related("user_id").Id() == World.Sal ? "sal@own.example" : "another", "sal's mail password")}}));
				}
				Base::Write(Base::Search(Env["ir.module.module"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "mail"}}), Env.Vals({{"latest_version", "1.0"}}));
				Env.Commit();
			});
			const auto Works = [&](const char* Model, st_id Id, const char* Method)
			{ return FInWorld::Call(World.AsAdmin, Model, {Id}, Method).Status == 200; };
			CHECK(!Works("ir.mail_server", World.MailServer, "test_smtp_connection"));
			const auto Upgraded = [](std::string& ErrorText)
			{
				const FHeardLog Log;
				const bool bUpgraded = Host::Upgrade({"mail"}, ErrorText);
				return std::pair(bUpgraded, Log.Text());
			};
			std::string ErrorText;
			Core::SetSecretsFolder((Folder.Path / "elsewhere").string()); // a command started without the server's settings
			CHECK(!Upgraded(ErrorText).first && Has(ErrorText, "the key they were sealed with is not here: nothing was changed"));
			{ // nor with the key of another server, which opens none of them
				const FKeyFolder Another("another");
				AsSystem([](FEnv& Env)
				{ CHECK(!Base::SealSecret(Env, "anything", "x").empty()); }); // which makes it
				ErrorText.clear();
				CHECK(!Upgraded(ErrorText).first && Has(ErrorText, "not the one they were sealed with: nothing was changed"));
			}
			Core::SetSecretsFolder(Folder.Path.string());
			ErrorText.clear();
			Network::SetRuleOfTheSettings({}); // as the settings file of a server is that names no place yet
			const auto [bDone, Logged] = Upgraded(ErrorText);
			Pretend::AllowPretendServers();
			CHECK(bDone);
			CHECK_EQ(ErrorText, "");
			CHECK(Works("ir.mail_server", World.MailServer, "test_smtp_connection") && Works("fetchmail.server", World.MailboxServer, "test_connection"));
			CHECK(!Works("ir.mail_server", Broken, "test_smtp_connection")); // it did not open before
			World.SendToBob("from my own");
			FInWorld::Deliver();
			CHECK_EQ(Theirs.Taken().size(), 1U);
			CHECK(OwnMailbox(World.AsSal)["mailbox"]["problem"] == FJsonDoc("") && Has(OwnMailbox(World.AsSam)["mailbox"]["problem"].get<std::string>(), "Type it again"));
			// The log names what has to be given again, and each server in use that the settings file has to name from now on.
			const bool bHeard = HearsApps();
			CHECK(!bHeard || (Has(Logged, "what ir.mail_server " + std::to_string(Broken) + " keeps in smtp_sealed") && Has(Logged, "what mail.mailbox ") && !Has(Logged, "what fetchmail.server")));
			for (const int Port : {World.Box.Port(), Theirs.Port()})
			{
				CHECK(!bHeard || Has(Logged, "no connection to 127.0.0.1 on port " + std::to_string(Port)));
			}
			CHECK(!Has(Logged, "house password") && !Has(Logged, "sal's mail password"));
		});
	}
} // namespace

static constexpr FFixedText NotLetIn = "The mail server did not let you in with this name and password.", TooMany = "Too many tries that did not work.";

namespace
{
	// A server offered to everybody, where Sam has a mailbox.
	struct FGuessedWorld : FOutWorld
	{
		Pretend::FPostOffice Theirs{};
		st_id Server = 0;
		FGuessedWorld() noexcept(false)
		{
			Theirs.User = "sam@own.example";
			Theirs.Password = "sam's mail password";
			Server = AddServer(Theirs, {{"from_filter", "own.example"}, {"for_people", true}});
		}
		FGuessedWorld(const FGuessedWorld&) = delete;
		FGuessedWorld& operator=(const FGuessedWorld&) = delete;
		FGuessedWorld(FGuessedWorld&&) = delete;
		FGuessedWorld& operator=(FGuessedWorld&&) = delete;
		~FGuessedWorld() = default;
		FRemote Connect(const Server::FHeaders& Who, const std::string& Address, const char* Password) const
		{
			return Call(Who, "mail.mailbox", {}, "connect_mailbox", {Server, Address, "", Password, Theirs.Address()});
		}
		std::string Guess(const Server::FHeaders& Who, const std::string& Address) const
		{
			return Wrong(Connect(Who, Address, "a guess").Body);
		}
		static void Pass(double Seconds)
		{
			AsSystem([&](FEnv& Env)
			{
				for (const FRecordset&& One : Base::Search(Env.Sudo()["mail.mailbox.attempt"], FDomain()))
				{
					Base::Write(One, Env.Vals({{"refused_until", One.Get("refused_until").AsDatetime().AddSeconds(-Seconds)}}));
				}
				Env.Commit();
			});
		}
		static int64_t Rows()
		{
			int64_t Count = 0;
			AsSystem([&](FEnv& Env)
			{ Count = Base::SearchCount(Env.Sudo()["mail.mailbox.attempt"], FDomain()); });
			return Count;
		}
	};

	void GuessTests()
	{
		Run("email out: connecting a mailbox is tried a few times, and then not for a while that grows (557)", []
		{
			const FGuessedWorld World;
			for (int Try = 0; Try < 5; ++Try)
			{
				CHECK_EQ(World.Guess(World.AsSal, "sam@own.example"), NotLetIn); // not what the mail server said
			}
			const int Asked = World.Theirs.Connections();
			CHECK(Has(World.Guess(World.AsSal, "sam@own.example"), TooMany + " Try again in 1 minutes"));
			CHECK(Has(World.Guess(World.AsSal, "SAM@own.example"), TooMany));
			CHECK_EQ(World.Theirs.Connections(), Asked);
			CHECK_EQ(World.Guess(World.AsSal, "eve@own.example"), NotLetIn);                                        // another mailbox may be theirs
			CHECK_EQ(World.Connect(World.AsSam, "sam@own.example", "sam's mail password").Body.at("result"), true); // nobody keeps a colleague out
			CHECK(Has(Wrong(World.Connect(World.AsSal, "sam@own.example", "sam's mail password").Body), TooMany));  // and Sam's getting in is no help to Sal
			FGuessedWorld::Pass(31);
			CHECK_EQ(World.Guess(World.AsSal, "sam@own.example"), NotLetIn);
			FGuessedWorld::Pass(31);
			CHECK(Has(World.Guess(World.AsSal, "sam@own.example"), TooMany)); // the second wait is twice the first
			FGuessedWorld::Pass(30);
			CHECK_EQ(World.Connect(World.AsSal, "sam@own.example", "sam's mail password").Body.at("result"), true); // let in: theirs at this login are forgotten
			for (int Try = 0; Try < 5; ++Try)
			{
				CHECK_EQ(World.Guess(World.AsSal, "sam@own.example"), NotLetIn);
			}
			for (int Try = 0; Try < 12; ++Try)
			{
				FGuessedWorld::Pass(3601); // however many: the wait is an hour at the longest
				CHECK_EQ(World.Guess(World.AsSal, "eve@own.example"), NotLetIn);
			}
			FGuessedWorld::Pass(3500);
			CHECK(Has(World.Guess(World.AsSal, "eve@own.example"), TooMany));
			FGuessedWorld::Pass(86400.0 + 101); // a day later it begins anew
			for (int Try = 0; Try < 5; ++Try)
			{
				CHECK_EQ(World.Guess(World.AsSal, "eve@own.example"), NotLetIn);
			}
			CHECK(Has(World.Guess(World.AsSal, "eve@own.example"), TooMany));
			for (const Server::FHeaders& Who : {World.AsSal, World.AsAdmin})
			{ // nobody reads who tried what
				const FRemote Read = On(Who, "mail.mailbox.attempt", "search_read", {{"domain", FJsonDoc::array()}});
				CHECK_EQ(Read.Status == 200 ? Read.Body["records"].dump() : "[]", "[]");
			}
		});

		Run("email out: one password tried at one login after the other ends as well, for whoever tries (557)", []
		{
			const FGuessedWorld World;
			const auto GuessAt = [&](const Server::FHeaders& Who, int Nth)
			{ return World.Guess(Who, "p" + std::to_string(Nth) + "@own.example"); };
			for (int Nth = 0; Nth < 20; ++Nth)
			{
				CHECK_EQ(GuessAt(World.AsSal, Nth), NotLetIn);
			}
			CHECK(Has(GuessAt(World.AsSal, 20), TooMany));
			CHECK_EQ(GuessAt(World.AsAdmin, 0), NotLetIn); // nobody else is in this
			FGuessedWorld::Pass(31);
			CHECK_EQ(GuessAt(World.AsSal, 20), NotLetIn);
			CHECK(Has(GuessAt(World.AsSal, 21), TooMany));
			FGuessedWorld::Pass(31);
			CHECK(Has(GuessAt(World.AsSal, 21), TooMany));
		});

		Run("email out: an AI agent connects no mailbox and guesses no password (557)", []
		{
			const FGuessedWorld World;
			CHECK_EQ(World.Connect(World.AsSal, "sam@own.example", "sam's mail password").Body.at("result"), true);
			const FJsonDoc Mine = OwnMailbox(World.AsSal)["mailbox"];
			const int Asked = World.Theirs.Connections();
			const int64_t Rows = FGuessedWorld::Rows(); // Sal's own, which holds no refused try
			const FRemote Made = AskAs(World.AsSal, "POST", "/api/session/agents", {{"name", "Helper"}, {"password", SalPw}, {"apps", FJsonDoc::array({FJsonDoc{{"app", "mail"}, {"look", true}, {"change", true}, {"delete", true}}})}});
			CHECK_EQ(Made.Status, 200);
			const Server::FHeaders Key = {{"Authorization", "Bearer " + Made.Body["key"].get<std::string>()}};
			for (const char* const Password : {"a guess", "sam's mail password"})
			{
				const FJsonDoc Given = {{"model", "mail.mailbox"}, {"ids", {1}}, {"method", "connect_mailbox"}, {"args", {World.Server, "sam@own.example", "", Password, World.Theirs.Address()}}};
				const FJsonDoc Said = AskAs(Key, "POST", "/api/mcp", {{"jsonrpc", "2.0"}, {"id", 7}, {"method", "tools/call"}, {"params", {{"name", "call_method"}, {"arguments", Given}}}}).Body.at("result");
				CHECK(Said["isError"] == true && Has(Said.dump(), "you may not write"));
			}
			CHECK_EQ(World.Theirs.Connections(), Asked);
			CHECK_EQ(World.Rows(), Rows);
			CHECK_EQ(OwnMailbox(World.AsSal)["mailbox"], Mine);
		});

		Run("email out: only a login the mail server refused is a wrong try, and it stays one whatever becomes of the request (557)", []
		{
			FGuessedWorld World;
			const FHeardLog Log;
			for (int Try = 0; Try < 7; ++Try)
			{ // busy: it says nothing of the password
				World.Theirs.Hello = "421 come again later";
				CHECK(Has(World.Guess(World.AsSal, "sam@own.example"), "cannot be used right now"));
			}
			CHECK(!HearsApps() || Has(Log.Text(), "come again later")); // told to whoever runs the server
			Network::SetRuleOfTheSettings({});
			CHECK(Has(World.Guess(World.AsSal, "sam@own.example"), "cannot be used right now")); // nor does an address that is not connected to
			Pretend::AllowPretendServers();
			World.Theirs.Hello = "220 pretend mail server";
			for (int Try = 0; Try < 5; ++Try)
			{
				CHECK_EQ(World.Guess(World.AsSal, "sam@own.example"), NotLetIn);
			}
			CHECK(Has(World.Guess(World.AsSal, "sam@own.example"), TooMany)); // each of the five requests failed, and was taken back
			CHECK_EQ(World.Rows(), 2);
			// Those whose tries are forgotten go when the letters are sent; the others stay.
			const auto Send = []
			{
				AsSystem([](FEnv& Env)
				{
					SendLetters(Env["mail.mail"]);
					Env.Commit();
				});
			};
			FGuessedWorld::Pass(80000);
			Send();
			CHECK_EQ(World.Rows(), 2);
			FGuessedWorld::Pass(6600);
			Send();
			CHECK_EQ(World.Rows(), 0);
			// What the server says of a password may repeat it: that is written down nowhere.
			World.Theirs.Says["AUTH"] = "535 not with this-very-password\r\n";
			CHECK_EQ(World.Guess(World.AsSal, "sam@own.example"), NotLetIn);
			CHECK(!Has(Log.Text(), "this-very-password"));
		});
	}

	void MailboxTests()
	{
		Run("email out: a silent copy reaches no server, and its letters wait", []
		{
			const FOutWorld World;
			AsSystem([](FEnv& Env)
			{ Env.SetSetting("database_silent", true); Env.Commit(); });
			const FRemote Tried = FOutWorld::Call(World.AsAdmin, "ir.mail_server", {World.MailServer}, "test_smtp_connection");
			CHECK(Tried.Status != 200 && Has(Tried.Body.dump(), "silent copy"));
			World.SendToBob();
			FOutWorld::Deliver();
			CHECK(World.Office.Taken().empty());
			AsSystem([](FEnv& Env)
			{ Env.SetSetting("database_silent", false); Env.Commit(); });
			FOutWorld::Deliver();
			CHECK_EQ(World.Office.Taken().size(), 1U);
		});

		Run("email out: a server that begins without encryption, has none or wants no login is reached as its form says", []
		{
			const FOutWorld World;
			using ESafety = Pretend::FPostOffice::ESafety;
			for (const auto& [Safety, Named] : std::vector<std::pair<ESafety, const char*>>{{ESafety::StartTls, "starttls"}, {ESafety::None, "none"}})
			{
				Pretend::FPostOffice Other(Safety);
				Other.User = "house";
				Other.Password = "house password";
				const st_id Server = FOutWorld::AddServer(Other, {{"smtp_encryption", Named}, {"smtp_user", "house"}, {"smtp_pass", "house password"}});
				CHECK_EQ(World.Call(World.AsAdmin, "ir.mail_server", {Server}, "test_smtp_connection").Status, 200);
			}
			const Pretend::FPostOffice Open;
			CHECK_EQ(World.Call(World.AsAdmin, "ir.mail_server", {World.AddServer(Open, {})}, "test_smtp_connection").Status, 200);
		});

		Run("email out: a person's own mailbox, at a server offered for it, sends what they write from their own address", []
		{
			const FOutWorld World;
			Pretend::FPostOffice Theirs;
			Theirs.User = "sal@own.example";
			Theirs.Password = "sal's mail password";
			const st_id Server = FOutWorld::AddServer(Theirs, {{"from_filter", "own.example"}});
			const auto Connect = [&](const char* Address, const char* Password)
			{ return FOutWorld::Call(World.AsSal, "mail.mailbox", {}, "connect_mailbox", {Server, Address, "", Password, Theirs.Address()}); };
			const auto Own = &OwnMailbox;
			CHECK(Connect("sal@own.example", "sal's mail password").Status != 200); // nobody offered it
			CHECK(Own(World.AsSal)["servers"].empty());
			FOutWorld::Write("ir.mail_server", Server, {{"for_people", true}});
			CHECK_EQ(Own(World.AsSal)["servers"], FJsonDoc::array({{{"id", Server}, {"name", "Ours"}, {"provider", ""}, {"host", Theirs.Address()}}}));
			CHECK(Has(Wrong(Connect("sal", "x").Body), "not an email address") && Connect("sal@own.example", "wrong").Status != 200 && Own(World.AsSal)["mailbox"].is_null());
			CHECK_EQ(Connect(" sal@own.example ", "sal's mail password").Body.at("result"), true);
			CHECK_EQ(Connect("sal@own.example", "sal's mail password").Status, 200); // in place of the one before
			// Signed in as herself, Sal writes as nobody else, not even of the domain the server sends for, until an
			// administrator names that address (S30); an address the server does not send for is not hers either way.
			const auto ConnectAs = [&](const char* Address, const char* Login)
			{ return FOutWorld::Call(World.AsSal, "mail.mailbox", {}, "connect_mailbox", {Server, Address, Login, "sal's mail password", Theirs.Address()}); };
			CHECK(Has(Wrong(ConnectAs("boss@own.example", "sal@own.example").Body), "from the address you log in with") && Own(World.AsSal)["mailbox"]["email"] == "sal@own.example");
			CHECK(Has(Wrong(ConnectAs("sal@else.example", "sal@own.example").Body), "from the address you log in with"));
			FOutWorld::Write("ir.mail_server", Server, {{"from_filter", "own.example, Sales@Own.example"}});
			CHECK(ConnectAs("sales@own.example", "sal@own.example").Body.at("result") == true && Own(World.AsSal)["mailbox"]["email"] == "sales@own.example");
			CHECK(Has(Wrong(ConnectAs("boss@own.example", "sal@own.example").Body), "from the address you log in with"));
			CHECK_EQ(ConnectAs("Sal@Own.Example", "sal@own.example").Body.at("result"), true); // the login's own address, however written
			CHECK_EQ(Connect("sal@own.example", "sal's mail password").Body.at("result"), true);
			CHECK(Own(World.AsSal)["mailbox"]["email"] == "sal@own.example" && Own(World.AsAdmin)["mailbox"].is_null());
			CHECK(On(World.AsSam, "mail.mailbox", "search", {{"domain", FJsonDoc::array()}}).Body.at("ids").empty());
			World.SendToBob("from my own");
			FOutWorld::Deliver();
			CHECK(World.Office.Taken().empty() && Theirs.Taken().size() == 1 && Theirs.Taken().at(0).From == "sal@own.example");
			CHECK(Theirs.Taken().at(0).Letter().From.Name == "sal" && Theirs.Taken().at(0).Letter().ReplyTo.empty());
			// What colleagues are told is the company's word, and goes out from its address.
			AsSystem([](FEnv& Env)
			{
				Base::Write(Env.Ref("base.user_admin"), Env.Vals({{"email", "boss@house.example"}}));
				Env.Commit();
			});
			HaveToldByEmail(Administrator());
			FOutWorld::Say(World.AsSal, World.Own, "@Administrator look", {Administrator()});
			FOutWorld::Deliver();
			CHECK(Theirs.Taken().size() == 1 && World.Office.Taken().size() == 1 && World.Office.Taken().at(0).From == House && World.Office.Taken().at(0).To == "boss@house.example");
			Choose(Administrator(), "notification_type", "inbox");
			// The password is no longer right: that stands beside the mailbox until it is.
			Theirs.Password = "changed";
			World.SendToBob("not any more");
			FOutWorld::Deliver();
			CHECK(World.Letters().at(2).starts_with("exception 1 ") && !Own(World.AsSal)["mailbox"]["problem"].get<std::string>().empty());
			Theirs.Password = "sal's mail password";
			World.SendToBob("again");
			FOutWorld::Deliver();
			CHECK_EQ(Own(World.AsSal)["mailbox"]["problem"], "");
			// The server no longer sends for it: what waits does not go out under its address.
			FOutWorld::Write("ir.mail_server", Server, {{"from_filter", "else.example"}});
			World.SendToBob("not sent for");
			FOutWorld::Deliver();
			CHECK(World.Letters().at(4).starts_with("exception 1 The mailbox's server does not send for sal@own.example") && Theirs.Taken().size() == 2);
			FOutWorld::Write("ir.mail_server", Server, {{"from_filter", "own.example"}});
			// Disconnected while a letter waits: it does not go out under another address.
			World.SendToBob("waiting");
			CHECK_EQ(World.Call(World.AsSal, "mail.mailbox", {}, "disconnect_mailbox").Body.at("result"), true);
			FOutWorld::Deliver();
			CHECK(World.Letters().at(5).starts_with("exception 1 The mailbox it was to go out through") && World.Office.Taken().size() == 1);
			// Connected under a named address, it stops writing from it once the name is taken out, though the domain stays
			// listed: what the login may write as is asked again for every letter.
			FOutWorld::Write("ir.mail_server", Server, {{"from_filter", "own.example, sales@own.example"}});
			CHECK_EQ(ConnectAs("sales@own.example", "sal@own.example").Body.at("result"), true);
			FOutWorld::Write("ir.mail_server", Server, {{"from_filter", "own.example"}});
			World.SendToBob("not named any more");
			FOutWorld::Deliver();
			CHECK(World.Letters().at(6).starts_with("exception 1 The mailbox's server does not send for sales@own.example") && Theirs.Taken().size() == 2);
			FOutWorld::Write("ir.mail_server", Server, {{"from_filter", "own.example, sales@own.example"}});
			World.SendToBob("named again");
			FOutWorld::Deliver();
			CHECK(Theirs.Taken().size() == 3 && Theirs.Taken().at(2).From == "sales@own.example");
			// A letter goes out from the mailbox's own address only, though its login may write from the letter's.
			World.SendToBob("from the address before");
			AsSystem([](FEnv& Env)
			{
				Base::Write(Base::Search(Env["mail.mailbox"], FDomain()), Env.Vals({{"email", "sal@own.example"}}));
				Env.Commit();
			});
			FOutWorld::Deliver();
			CHECK(World.Letters().at(8).starts_with("exception 1 The mailbox's server does not send for sales@own.example") && Theirs.Taken().size() == 3);
		});

		Run("email out: a password goes to the server the person was shown, and to no other that stands in its place by now (717)", []
		{
			const FOutWorld World;
			Pretend::FPostOffice Theirs;
			Theirs.User = "sal@own.example";
			Theirs.Password = "sal's mail password";
			const st_id Server = FOutWorld::AddServer(Theirs, {{"for_people", true}});
			const auto Connect = [&](const std::string& Shown)
			{ return FOutWorld::Call(World.AsSal, "mail.mailbox", {}, "connect_mailbox", {Server, "sal@own.example", "", "sal's mail password", Shown}); };
			for (const char* Shown : {"", "mail.shown.example"})
			{
				CHECK(Has(Wrong(Connect(Shown).Body), "which is not the one you were shown") && Theirs.Connections() == 0);
			}
			CHECK_EQ(Connect(Theirs.Address()).Status, 200);
			CHECK_EQ(FJsonDoc::parse(World.Call(World.AsSal, "mail.mailbox", {}, "own_mailbox").Body.at("result").get<std::string>()).at("mailbox").at("host"), Theirs.Address());
		});

		Run("email out: letters that failed with a mailbox go out once its address is connected anew, through nobody else's (718)", []
		{
			const FOutWorld World;
			Pretend::FPostOffice Theirs;
			Theirs.User = "sal@own.example";
			Theirs.Password = "first";
			const st_id Server = FOutWorld::AddServer(Theirs, {{"for_people", true}});
			const auto Connect = [&](const Server::FHeaders& Who, const char* Address, const char* Password)
			{ return FOutWorld::Call(Who, "mail.mailbox", {}, "connect_mailbox", {Server, Address, "sal@own.example", Password, Theirs.Address()}).Status; };
			const auto SendAgain = [&]
			{
				AsSystem([](FEnv& Env)
				{
					TryAgain(Base::Search(Env["mail.mail"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "exception"}}));
					Env.Commit();
				});
				FOutWorld::Deliver();
			};
			CHECK_EQ(Connect(World.AsSal, "sal@own.example", "first"), 200);
			Theirs.Password = "second";
			World.SendToBob("failed");
			FOutWorld::Deliver();
			CHECK(World.Letters().at(0).starts_with("exception 1 "));
			World.SendToBob("waiting");
			// Sam's mailbox is not Sal's, though it has the same address; and Sal's of another address is not the letter's.
			CHECK_EQ(World.Call(World.AsSal, "mail.mailbox", {}, "disconnect_mailbox").Status, 200);
			CHECK_EQ(Connect(World.AsSam, "sal@own.example", "second"), 200);
			SendAgain();
			FOutWorld::Write("ir.mail_server", Server, {{"from_filter", "own.example, sales@own.example"}});
			CHECK_EQ(Connect(World.AsSal, "sales@own.example", "second"), 200);
			SendAgain();
			CHECK(Theirs.Taken().empty() && World.Letters().at(0).starts_with("exception 1 The mailbox it was to go out through") && World.Letters().at(1).starts_with("exception 1 The mailbox it was to go out through"));
			CHECK_EQ(Connect(World.AsSal, "Sal@Own.example", "second"), 200); // the same address, however written
			SendAgain();
			CHECK_EQ(World.Letters(), FStrings({"sent 1 ", "sent 1 "}));
			CHECK(Theirs.Taken().size() == 2 && Theirs.Taken().at(0).From == "sal@own.example" && World.Office.Taken().empty());
		});

		Run("email out: files go along with a message that says nothing more, and only those the writer added", []
		{
			const FOutWorld World;
			const FKeptFiles Kept;
			const st_id Mine = AddFile(World.AsSal, "ten apples");
			const st_id Sams = AddFile(World.AsSam, "sam's");
			CHECK(!Wrong(World.Send(World.AsSal, World.Own, {{"body", ""}, {"partners", {World.Partner}}, {"files", {Sams}}})).empty());
			CHECK_EQ(World.Send(World.AsSal, World.Own, {{"body", ""}, {"partners", {World.Partner}}, {"files", {Mine}}})["emails"], 1);
			FOutWorld::Deliver();
			const auto Files = World.Office.Taken().at(0).Letter().Files;
			CHECK(Files.size() == 1 && Files.at(0).Name == "offer.txt" && Files.at(0).Bytes == "ten apples");
			// Taken back, its files are the writer's again, to go with another message.
			const st_id Second = AddFile(World.AsSal, "two pears");
			const FJsonDoc Regretted = FOutWorld::Send(World.AsSal, World.Own, {{"body", "oops"}, {"partners", {World.Partner}}, {"files", {Second}}});
			CHECK_EQ(World.Call(World.AsSal, "sale.order", {World.Own}, "message_undo", {Regretted["id"].get<st_id>()}).Status, 200);
			CHECK_EQ(World.Send(World.AsSal, World.Own, {{"body", "better"}, {"partners", {World.Partner}}, {"files", {Second}}})["emails"], 1);
			FOutWorld::Deliver();
			CHECK_EQ(World.Office.Taken().at(1).Letter().Files.at(0).Bytes, "two pears");
			const st_id Big = AddFile(World.AsSal, "big");
			const st_id ForUs = AddFile(World.AsSal, "big too");
			constexpr int64_t MostOfFiles = int64_t{20} * 1024 * 1024;
			PutRaw("ir_attachment", ForUs, "file_size", FValue(MostOfFiles + 1));
			CHECK_EQ(World.Send(World.AsSal, World.Own, {{"body", "for us"}, {"files", {ForUs}}})["emails"], 0); // it goes nowhere, and may weigh what it likes
			PutRaw("ir_attachment", Big, "file_size", FValue(MostOfFiles + 1));
			CHECK(Has(Wrong(World.Send(World.AsSal, World.Own, {{"body", "x"}, {"partners", {World.Partner}}, {"files", {Big}}})), "too big for an email"));
			PutRaw("ir_attachment", Big, "file_size", FValue(MostOfFiles));
			CHECK_EQ(World.Send(World.AsSal, World.Own, {{"body", "x"}, {"partners", {World.Partner}}, {"files", {Big}}})["emails"], 1);
		});

		Run("email out: a password link invites somebody without one, and asks somebody with one for a new password", []
		{
			const FOutWorld World;
			FOutWorld::Write("res.users", World.Sam, {{"password", FValue()}, {"email", "sam@house.example"}});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Users = Env["res.users"];
				CHECK(SendPasswordLink(Users.Browse({World.Sam}), "https://erp.example/web#/password/key", "invite"));
				CHECK(SendPasswordLink(Users.Browse({World.Sal}), "https://erp.example/web#/password/key", "reset"));
				const FRecordset Letters = Base::Search(Env["mail.mail"], FDomain().OrderBy("id"));
				CHECK_EQ(Letters.Num(), 2U);
				CHECK(Has(std::string(Letters[0].Get("subject").AsStr()), "invites you to work with them") && Has(std::string(Letters[0].Get("body").AsStr()), "you can work with My Company"));
				CHECK_EQ(std::string(Letters[1].Get("subject").AsStr()), "Choose a new password");
				CHECK(Has(std::string(Letters[1].Get("body").AsStr()), "somebody asked for a new password"));
			});
		});

		Run("email out: a password link is for one person, and needs an address to send from", []
		{
			const FOutWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Users = Env["res.users"];
				CHECK_ERROR("expected one record of 'res.users', got 0", SendPasswordLink(Users.Browse(nullptr, 0), "https://erp.example/web#/password/key", "reset"));
				CHECK(SendsPasswordLinks(Users.Browse({World.Sal})));
				Env.SetSetting("mail_from", "");
				CHECK(!SendsPasswordLinks(Users.Browse({World.Sal})));
				CHECK(!SendPasswordLink(Users.Browse({World.Sal}), "https://erp.example/web#/password/key", "reset"));
				CHECK(Base::Search(Env["mail.mail"], FDomain()).IsEmpty());
			});
		});
	}

	void ColleagueTests()
	{
		Run("email out: a colleague who chose it is told by email, with a button to the record, and not in the inbox", []
		{
			const FOutWorld World;
			HaveToldByEmail(World.Sal);
			const size_t Before = FOutWorld::Inbox(World.AsSal).size();
			CHECK_EQ(World.Say(World.AsAdmin, World.Own, "@sal please look", {World.Sal}).Status, 200);
			CHECK_EQ(World.Inbox(World.AsSal).size(), Before);
			FOutWorld::Deliver();
			const std::vector<Pretend::FTaken> Taken = World.Office.Taken();
			CHECK(Taken.size() == 1 && Taken.at(0).To == "sal@house.example");
			const Mail::Wire::FLetter Letter = Taken.at(0).Letter();
			const std::string Link = "https://erp.example/web#/a/sale.order/" + std::to_string(World.Own);
			CHECK(Has(Letter.Subject, "named you on O-own") && Has(Letter.Text, "@sal please look") && Has(Letter.Text, Link) && Has(Letter.Html, "href=\"" + Link + "\""));
			CHECK(Letter.bAutomatic && Has(Letter.Text, "You asked to be told by email"));
			CHECK_EQ(Letter.From.Name, "Administrator (My Company)");
			CHECK_EQ(World.Letters(), FStrings{"sent 1 "}); // its name is kept, for an answer to it
			// A comment they follow, and something given to them.
			FOutWorld::Say(World.AsAdmin, World.Own, "all done");
			CHECK_EQ(On(World.AsAdmin, "sale.order", "write", {{"ids", {World.Other}}, {"values", {{"user_id", World.Sal}}}}).Status, 200);
			FOutWorld::Deliver();
			CHECK(Has(World.Office.Taken().at(1).Letter().Subject, "wrote on O-own") && Has(World.Office.Taken().at(2).Letter().Subject, "gave you O-other"));
			// Their own words they know.
			CHECK_EQ(World.Say(World.AsSal, World.Own, "I did").Status, 200);
			FOutWorld::Deliver();
			CHECK_EQ(World.Office.Taken().size(), 3U);
		});

		Run("email out: the files of a message stay on the record when a colleague is told of it", []
		{
			const FOutWorld World;
			const FKeptFiles Kept;
			HaveToldByEmail(World.Sal);
			CHECK_EQ(World.Send(World.AsAdmin, World.Own, {{"body", "@sal see there"}, {"mentions", {World.Sal}}, {"files", {AddFile(World.AsAdmin, "ten apples")}}})["emails"], 0);
			FOutWorld::Deliver();
			CHECK(World.Office.Taken().size() == 1 && World.Office.Taken().at(0).Letter().Files.empty());
		});

		Run("email out: links lead to where somebody who may change the settings last logged in, unless one is to stay", []
		{
			const FMailWorld World;
			const auto Known = [](const char* Keep = nullptr)
			{
				std::string Address;
				AsSystem([&](FEnv& Env)
				{
					const auto Parameters = Cast<FIrConfigParameter>(Env["ir.config_parameter"]);
					Address = Parameters.GetParam("web.base.url", "");
					if (Keep)
					{
						Parameters.SetParam("web.base.url.freeze", Keep);
						Env.Commit();
					}
				});
				return Address;
			};
			CHECK_EQ(Known(), ""); // nobody came by an address of its own
			In("sal", SalPw, {{"Page-Address", "https://wrong.example"}});
			CHECK_EQ(Known(), "");
			In("admin", AdminPw, {{"Page-Address", "https://erp.example:8443"}});
			CHECK_EQ(Known(), "https://erp.example:8443");
			In("admin", AdminPw, {});
			CHECK_EQ(Known("1"), "https://erp.example:8443");
			In("admin", AdminPw, {{"Page-Address", "https://other.example"}});
			CHECK_EQ(Known(), "https://erp.example:8443");
		});

		Run("email out: no letter tells of a record its reader may not open, or goes to somebody without an address", []
		{
			const FOutWorld World;
			HaveToldByEmail(World.Sam);
			HaveToldByEmail(World.Sal);
			FOutWorld::Write("res.users", World.Sam, {{"email", "sam@house.example"}});
			FOutWorld::Write("res.users", World.Sal, {{"email", FValue()}});
			const size_t Notices = FOutWorld::Letters().size(); // that Sal's links go elsewhere now is told to the address before (482), and tells of no record
			FOutWorld::Say(World.AsAdmin, World.Own, "@sam look", {World.Sam});
			CHECK_EQ(World.Letters().size(), Notices);
			const size_t Before = FOutWorld::Inbox(World.AsSal).size();
			FOutWorld::Say(World.AsAdmin, World.Own, "@sal look", {World.Sal});
			CHECK(World.Letters().size() == Notices && World.Inbox(World.AsSal).size() == Before + 1);
		});

		Run("email out: a colleague whose letter cannot be sent finds it in the inbox", []
		{
			FOutWorld World;
			HaveToldByEmail(World.Sal);
			World.Office.Unknown = "sal@house.example";
			const size_t Before = FOutWorld::Inbox(World.AsSal).size();
			FOutWorld::Say(World.AsAdmin, World.Own, "@sal look", {World.Sal});
			FOutWorld::Deliver();
			const FJsonDoc Entries = FOutWorld::Inbox(World.AsSal);
			CHECK(Entries.size() == Before + 1 && Entries[0]["reason"] == "mention");
			// The customers' part of the message shows nothing of it.
			CHECK_EQ(World.Emails(World.AsSal, World.Messages(World.AsSal, World.Own)[0]["id"].get<st_id>()), FJsonDoc::array());
		});

		Run("email out: a colleague who chose email but there is no address to send from hears it in the inbox", []
		{
			const FOutWorld World;
			HaveToldByEmail(World.Sal);
			AsSystem([](FEnv& Env)
			{
				Env.SetSetting("mail_from", "");
				Env.Commit();
			});
			const size_t Before = FOutWorld::Inbox(World.AsSal).size();
			CHECK_EQ(World.Say(World.AsAdmin, World.Own, "@sal look", {World.Sal}).Status, 200);
			CHECK(World.Letters().empty());
			CHECK_EQ(World.Inbox(World.AsSal).size(), Before + 1);
		});

		Run("email out: a colleague told by email of a record they may no longer open is not written to", []
		{
			const FOutWorld World;
			HaveToldByEmail(World.Sal);
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["sale.order"].Browse({World.Own}), Env.Vals({{"message_follower_ids", FValue::Ids({World.Sal})}}));
				Env.Commit();
			});
			CHECK_EQ(On(World.AsAdmin, "sale.order", "write", {{"ids", {World.Own}}, {"values", {{"user_id", World.Sam}}}}).Status, 200);
			CHECK_EQ(World.Say(World.AsAdmin, World.Own, "all done").Status, 200);
			CHECK(World.Letters().empty());
		});
	}

	void AppsMailOutTestsEach()
	{
		CustomerTests();
		TroubleTests();
		ServerTests();
		GuessTests();
		MailboxTests();
		ColleagueTests();
	}
} // namespace

extern const FArea AppsMailOutTests;
constinit const FArea AppsMailOutTests("email out", {}, AppsMailOutTestsEach);
