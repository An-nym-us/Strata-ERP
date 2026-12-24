// Writing to customers from a record: who gets a message, the seconds in which it can be taken back, what goes out
// through which server, what becomes of a letter that cannot be sent, and colleagues who want to be told by email.
#include "worlds/LetterWorld.h"

#include "jobs/Jobs.h"
#include "records/Files.h"

#include <filesystem>

using namespace Strata;

static TMethod<bool()> TryAgain{"retry"};
static TMethod<bool(std::string_view, std::string_view)> SendPasswordLink{"_send_password_link"};
static TMethod<bool()> SendsPasswordLinks{"_sends_password_links"};

// A file somebody has added and not used yet.
static st_id AddFile(const Server::FHeaders& Who, const std::string& Bytes)
{
	const st_id Id = AskAs(Who, "POST", "/api/files", {{"name", "offer.txt"}, {"size", Bytes.size()}}).Body["id"];
	CHECK_EQ(Server::Handle("POST", "/api/files/" + std::to_string(Id) + "/0", Bytes, Who).Status, 200);
	return Id;
}

static void CustomerTests()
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
		{ return "Date: " + std::format("{:%a, %d %b %Y}", std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now())); };
		const std::string DayBefore = DateLine();
		World.Deliver();
		World.Deliver();
		const std::vector<Pretend::FTaken> Taken = World.Office.Taken();
		CHECK_EQ(Taken.size(), 1u);
		const Mail::Wire::FLetter Letter = Taken[0].Letter();
		CHECK(Taken[0].From == House && Taken[0].To == "bob@customer.example");
		CHECK(Letter.From.Address == House && Letter.From.Name == "sal (My Company)");
		CHECK(Letter.ReplyTo.size() == 1 && Letter.ReplyTo[0].Address == "sal@house.example");
		CHECK_EQ(Letter.Subject, "O-own");
		CHECK(!Letter.bAutomatic);                                            // somebody wrote it: their customer's machine may say that he is away
		CHECK(Has(Taken[0].Raw, DayBefore) || Has(Taken[0].Raw, DateLine())); // it may have gone out just before midnight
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
		World.Deliver();
		const std::vector<Pretend::FTaken> Taken = World.Office.Taken();
		CHECK_EQ(Taken.size(), 2u);
		CHECK_EQ(World.Office.Connections(), Before + 1); // one after the other over the same connection
		CHECK(Taken[0].Letter().References.empty() && Taken[1].Letter().References == FStrings{Taken[0].Letter().MessageId});
	});

	Run("email out: who is named and why; nobody is ticked who was not part of it before", []
	{
		const FOutWorld World;
		const FJsonDoc Before = World.Receivers(World.AsSal, World.Own);
		CHECK_EQ(Before["from"], "sal (My Company) <mail@house.example>");
		CHECK_EQ(Before["texts"], FJsonDoc::array());
		CHECK_EQ(Before["people"], FJsonDoc::array({{{"id", World.Partner}, {"name", "Bob"}, {"email", "bob@customer.example"}, {"reason", "customer"}, {"ticked", false}}}));
		CHECK_EQ(World.Send(World.AsSal, World.Own, {{"body", "both"}, {"subject", " Our offer "}, {"partners", {World.Partner}}, {"addresses", {" eve@else.example "}}})["emails"], 2);
		const FJsonDoc After = World.Receivers(World.AsSal, World.Own)["people"];
		CHECK_EQ(After.size(), 2u);
		for (const FJsonDoc& One : After)
		{
			CHECK(One["reason"] == "took part" && One["ticked"] == true);
		}
		World.Deliver();
		CHECK(World.Office.Taken().size() == 2 && World.Office.Taken()[0].Letter().Subject == "Our offer");
		CHECK(World.Receivers(World.AsAdmin, World.Other)["people"][0]["ticked"] == false); // another record, another conversation
		// Who may not see contacts is not told who they are.
		const FRemote Nias = World.Call(World.AsNia, "sale.order", {World.Own}, "message_recipients");
		CHECK(Nias.Status != 200 && !Has(Nias.Body.dump(), "bob@"));
	});

	Run("email out: an address given twice, as a contact and by hand, gets one letter in its first spelling", []
	{
		const FOutWorld World;
		const FJsonDoc Sent = World.Send(World.AsSal, World.Own, {{"body", "once"}, {"partners", {World.Partner}}, {"addresses", {"BOB@CUSTOMER.EXAMPLE", "Eve@Else.Example", "eve@else.example"}}});
		CHECK_EQ(Sent["emails"], 2);
		World.Deliver();
		const std::vector<Pretend::FTaken> Taken = World.Office.Taken();
		CHECK_EQ(Taken.size(), 2u);
		if (Taken.size() == 2)
		{
			CHECK_EQ(Taken[0].To, "bob@customer.example"); // the contact's spelling, with its name
			CHECK_EQ(Taken[0].Letter().To[0].Name, "Bob");
			CHECK_EQ(Taken[1].To, "Eve@Else.Example"); // the first spelling typed
		}
	});

	Run("email out: each message shows to whom it went, of those its reader may see", []
	{
		const FOutWorld World;
		const st_id First = World.SendToBob("one")["id"].get<st_id>();
		const st_id Second = World.Send(World.AsSal, World.Own, {{"body", "two"}, {"addresses", {"eve@else.example"}}})["id"].get<st_id>();
		const auto Names = [&]
		{
			std::map<st_id, std::string> Out;
			const FJsonDoc Read = On(World.AsSal, "sale.order.message", "read", {{"ids", {First, Second}}, {"fields", {"emails"}}}).Body["records"];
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
		const FJsonDoc Offered = World.Receivers(World.AsSal, World.Own)["people"];
		CHECK(Offered.size() == 1 && Offered[0]["email"] == "eve@else.example");
	});

	Run("email out: a contact is the customer of its own messages, and a record without a customer has none", []
	{
		const FOutWorld World({"contacts", "sale", "thide", "tmail"});
		const auto People = [&](const char* Model, st_id Id)
		{ return FJsonDoc::parse(World.Call(World.AsSal, Model, {Id}, "message_recipients").Body.value("result", std::string("{}")))["people"]; };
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
		st_id Theirs = 0, Duo = 0;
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
		World.Deliver();
		const std::vector<Pretend::FTaken> Taken = World.Office.Taken();
		CHECK(Taken.size() == 2 && Taken[0].From == "south@south.example" && Taken[0].Letter().From.Name == "sal (South)" && Taken[1].From == House);
	});

	Run("email out: a note stays inside, a wrong address or contact is said, and nothing is written then", []
	{
		const FOutWorld World;
		const size_t Before = World.Messages(World.AsSal, World.Own).size();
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
		World.Write("res.partner", World.Partner, {{"email", FValue()}});
		CHECK(Has(Wrong(World.SendToBob()), "no email address for Bob"));
		CHECK_EQ(World.Call(World.AsSal, "sale.order", {World.Own}, "message_send", {"[]"}).Status, 422);
		CHECK(!Wrong(World.Send(World.AsSal, World.Other, {{"body", "x"}})).empty()); // sam's order
		CHECK(World.Messages(World.AsSal, World.Own).size() == Before && World.Letters().empty());
		CHECK_EQ(World.Send(World.AsSal, World.Own, {{"body", "for us"}, {"kind", "note"}}), (FJsonDoc{{"id", World.Messages(World.AsSal, World.Own)[0]["id"]}, {"emails", 0}, {"undo", 0}}));
	});

	Run("email out: a company address that is no address sends nothing, and says so before anything is written (F65)", []
	{
		const FOutWorld World;
		World.Write("ir.mail_server", World.MailServer, {{"from_filter", ""}}); // it sends for anybody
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
		// A text of its own within the request: as deep as a request may be, and one level more.
		const auto Deep = [](size_t Levels)
		{ return "{\"more\": " + std::string(Levels - 1, '[') + "1" + std::string(Levels - 1, ']') + "}"; };
		for (const std::string& Given : {std::string("[]"), std::string("not json"), Deep(65)})
		{
			const FRemote Answer = World.Call(World.AsSal, "sale.order", {World.Own}, "message_send", {Given});
			CHECK(Answer.Status == 422 && Has(Wrong(Answer.Body), "message_send takes"));
		}
		CHECK(Has(Wrong(World.Call(World.AsSal, "sale.order", {World.Own}, "message_send", {Deep(64)}).Body), "nothing in the message yet"));
	});

	Run("email out: without an address to send from, or a server for it, that is said and nobody is offered", []
	{
		const FOutWorld World;
		World.Write("ir.mail_server", World.MailServer, {{"from_filter", "other.example, boss@house.example"}});
		CHECK_EQ(World.Receivers(World.AsSal, World.Own)["from"], "");
		CHECK(Has(Wrong(World.SendToBob()), "Email is not set up yet"));
		World.Write("ir.mail_server", World.MailServer, {{"from_filter", "house.example, other.example"}});
		CHECK_EQ(World.Receivers(World.AsSal, World.Own)["from"], "sal (My Company) <mail@house.example>");
		World.Write("ir.mail_server", World.MailServer, {{"from_filter", "other.example, house.example"}});
		CHECK_EQ(World.SendToBob()["emails"], 1);
		World.Write("ir.mail_server", World.MailServer, {{"active", false}}); // taken away while it waits
		World.Deliver();
		CHECK_EQ(World.Letters(), FStrings{"exception 1 No mail server is set up that sends for mail@house.example."});
		World.Write("ir.mail_server", World.MailServer, {{"active", true}, {"from_filter", " mail@house.example"}});
		CHECK_EQ(World.SendToBob()["emails"], 1);
		World.Write("ir.mail_server", World.MailServer, {{"from_filter", "Mail@House.Example"}});
		CHECK_EQ(World.SendToBob()["emails"], 1);
		World.Write("ir.mail_server", World.MailServer, {{"from_filter", "Other.Example, House.Example"}});
		CHECK_EQ(World.Receivers(World.AsSal, World.Own)["from"], "sal (My Company) <mail@house.example>");
	});
}

static void TroubleTests()
{
	Run("email out: in the first seconds a message is taken back by who wrote it, and once it has gone out it is not", []
	{
		const FOutWorld World;
		const st_id Regretted = World.SendToBob("oops")["id"].get<st_id>();
		CHECK(World.Call(World.AsAdmin, "sale.order", {World.Own}, "message_undo", {Regretted}).Status != 200);
		CHECK_EQ(World.Call(World.AsSal, "sale.order", {World.Own}, "message_undo", {Regretted}).Body["result"], true);
		World.Deliver();
		CHECK(World.Office.Taken().empty() && World.Letters().empty() && World.Emails(World.AsSal, Regretted).is_null());
		const st_id Gone = World.SendToBob("meant")["id"].get<st_id>();
		World.Deliver();
		const FRemote Late = World.Call(World.AsSal, "sale.order", {World.Own}, "message_undo", {Gone});
		CHECK(Late.Status != 200 && Has(Late.Body.dump(), "It has gone out already"));
		CHECK(Has(World.Call(World.AsAdmin, "sale.order", {World.Own}, "message_undo", {Gone}).Body.dump(), "you wrote yourself")); // nothing is told of another's letters
		CHECK_EQ(World.Emails(World.AsSal, Gone)[0]["state"], "sent");
	});

	Run("email out: a mail server that says nothing is waited for as long as the settings say, and the letter waits to be tried again (315)", []
	{
		FOutWorld World;
		const Pretend::FListener Silent(false, [](Pretend::FTalk& Talk)
		{
			std::string Line;
			while (Talk.ReadLine(Line)) // whatever comes, until the other end goes
			{
			}
		});
		World.Write("ir.mail_server", World.MailServer, {{"smtp_port", int64_t{Silent.Port}}});
		AsSystem([](FEnv& Env)
		{
			Env.SetSetting("mail_patience", int64_t{1});
			Env.Commit();
		});
		World.SendToBob();
		const auto Began = std::chrono::steady_clock::now();
		World.Deliver();
		// A wait where nothing can come however long one waits: far shorter than the 30 seconds of no setting, and the 300 of the tests.
		CHECK(std::chrono::steady_clock::now() - Began < std::chrono::seconds(20));
		CHECK(World.Letters().size() == 1 && World.Letters()[0].starts_with("outgoing 1 No encrypted connection to 127.0.0.1"));
	});

	Run("email out: what the server refuses for good is shown with its reason, and can be tried again by who wrote it", []
	{
		FOutWorld World;
		World.Office.Unknown = "bob@customer.example";
		const st_id Message = World.SendToBob()["id"].get<st_id>();
		World.Deliver();
		CHECK(World.Emails(World.AsSal, Message)[0]["state"] == "exception" && !World.Emails(World.AsSal, Message)[0]["problem"].get<std::string>().empty());
		World.Deliver(); // it is not tried by itself
		CHECK(World.Letters()[0].starts_with("exception 1 "));
		World.Office.Unknown.clear();
		CHECK(World.Call(World.AsAdmin, "sale.order", {World.Own}, "message_retry", {Message}).Status != 200);
		LetEverybodyRead("mail.model_mail_mail"); // to see the letters is not yet to send them
		CHECK_EQ(World.Call(World.AsSal, "mail.mail", {1}, "retry").Status, 403);
		CHECK(World.Letters()[0].starts_with("exception 1 "));
		CHECK_EQ(World.Call(World.AsSal, "sale.order", {World.Own}, "message_retry", {Message}).Body["result"], true);
		World.Deliver();
		CHECK(World.Letters() == FStrings{"sent 1 "} && World.Office.Taken().size() == 1);
		CHECK_EQ(World.Call(World.AsSal, "sale.order", {World.Own}, "message_retry", {Message}).Status, 200); // nothing to try
		World.Deliver();
		CHECK_EQ(World.Office.Taken().size(), 1u);
	});

	Run("email out: a busy server is asked again later, five times, and then the letter has failed", []
	{
		FOutWorld World;
		World.Office.bBusy = true;
		World.SendToBob();
		for (int Try = 1; Try <= 5; ++Try)
		{
			World.Deliver();
			CHECK_EQ(World.Letters()[0].substr(0, 11), "outgoing " + std::to_string(Try) + " ");
		}
		AsSystem([](FEnv& Env)
		{ CHECK(Base::Search(Env["mail.mail"], FDomain()).Get("send_at").AsDatetime() > Now().AddSeconds(28000)); });
		World.Deliver();
		CHECK(World.Letters()[0].starts_with("exception 6 "));
		World.Office.bBusy = false;
		AsSystem([](FEnv& Env)
		{
			CHECK(TryAgain(Base::Search(Env["mail.mail"], FDomain())));
			Env.Commit();
		});
		World.Deliver();
		CHECK_EQ(World.Letters(), FStrings{"sent 1 "});
	});

	Run("email out: a server that is away is asked once in a round, not once for each letter", []
	{
		FOutWorld World;
		World.Office.Hello = "421 too many of you";
		World.SendToBob("one");
		World.SendToBob("two");
		const int Before = World.Office.Connections();
		World.Deliver();
		CHECK(World.Office.Connections() == Before + 1 && World.Letters()[1].starts_with("outgoing 1 "));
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
		World.Send(World.AsSal, World.Own, {{"body", "for Carol"}, {"partners", {Carol}}});
		World.SendToBob("for Bob");
		const int Before = World.Office.Connections();
		World.Deliver();
		const std::vector<std::string> Letters = World.Letters();
		CHECK(Letters.size() == 2 && !Letters[0].starts_with("sent") && Letters[1].starts_with("sent"));
		CHECK(World.Office.Taken().size() == 1 && World.Office.Taken()[0].To == "bob@customer.example");
		CHECK_EQ(World.Office.Connections(), Before + 2);
	});

	Run("email out: a letter nobody knows the fate of, or that somebody took before, is never sent by itself again", []
	{
		FOutWorld World;
		World.Office.bHangsUp = true;
		const st_id Message = World.SendToBob()["id"].get<st_id>();
		World.Deliver();
		CHECK(World.Letters()[0].starts_with("exception 1 It may have arrived, nobody knows"));
		World.Office.bHangsUp = false;
		World.Deliver();
		CHECK_EQ(World.Office.Taken().size(), 1u);
		// Nor when its writer asks to try again: they are told why (F64).
		const FRemote Again = World.Call(World.AsSal, "sale.order", {World.Own}, "message_retry", {Message});
		CHECK(Again.Status != 200 && Has(Again.Error(), "may have arrived already"));
		World.Deliver();
		CHECK(World.Office.Taken().size() == 1 && World.Letters()[0].starts_with("exception 1 It may have arrived"));
		World.SendToBob("another has it");
		AsSystem([](FEnv& Env)
		{
			Base::Write(Base::Search(Env["mail.mail"], FDomain{{"state", ST_EQ, "outgoing"}}), Env.Vals({{"takes", 1}}));
			Env.Commit();
		});
		World.Deliver();
		CHECK(World.Office.Taken().size() == 1 && World.Letters()[1] == "outgoing 0 ");
	});

	Run("email out: after a letter that was refused the next goes over the same connection, after a break over a new one", []
	{
		FOutWorld World;
		World.Office.Unknown = "eve@else.example";
		World.Send(World.AsSal, World.Own, {{"body", "one"}, {"addresses", {"eve@else.example"}}});
		World.SendToBob("two");
		const int Before = World.Office.Connections();
		World.Deliver();
		CHECK(World.Letters()[0].starts_with("exception 1 ") && World.Letters()[1] == "sent 1 ");
		CHECK_EQ(World.Office.Connections(), Before + 1);
		World.Office.bHangsUp = true;
		World.SendToBob("three");
		World.SendToBob("four");
		World.Deliver();
		CHECK(World.Letters()[2].starts_with("exception 1 It may have arrived") && World.Letters()[3].starts_with("exception 1 It may have arrived"));
	});

	Run("email out: while a letter goes out it is noted as gone, and a server that has to stop leaves the others for later", []
	{
		FOutWorld World;
		World.SendToBob("one");
		World.SendToBob("two");
		FStrings During;
		World.Office.WhileTaken = [&]
		{
			During = World.Letters();
			Core::Jobs::Interrupt(true);
		};
		World.LetTimePass();
		std::string Problems;
		Core::Jobs::PlanDueActions(Problems);
		while (During.empty())
		{
			Core::Jobs::RunTaken(Core::Jobs::TakeNext().value(), Problems);
		}
		Core::Jobs::Interrupt(false);
		CHECK(Has(During[0], "exception 0 It may have arrived, nobody knows: the server stopped") && During[1] == "outgoing 0 ");
		CHECK_EQ(World.Letters(), FStrings({"sent 1 ", "outgoing 0 "}));
		World.Office.WhileTaken = nullptr;
		World.Deliver();
		CHECK_EQ(World.Letters(), FStrings({"sent 1 ", "sent 1 "}));
		CHECK(World.Office.Taken().size() == 2 && Problems.empty());
	});

	Run("email out: what came of a letter is noted though somebody changed the letter while it went, and it is sent once (446)", []
	{
		FOutWorld World;
		int Changes = 0;
		World.Office.WhileTaken = [&] { // the row of the letter that is on its way changes under the job, which has read it
			++Changes;
			AsSystem([](FEnv& Env)
			{
				const FRecordset Going = Base::Search(Env["mail.mail"], FDomain{{"state", ST_EQ, "exception"}, {"takes", ST_EQ, 1}});
				Base::Write(Going, Env.Vals({{"reason", "changed elsewhere"}}));
				Env.Commit();
			});
		};
		World.SendToBob("one");
		World.SendToBob("two");
		World.Deliver(); // says that no job failed
		CHECK_EQ(Changes, 2);
		CHECK_EQ(World.Office.Taken().size(), 2u);
		CHECK_EQ(World.Letters(), FStrings({"sent 1 ", "sent 1 "}));
		// One the server takes later is tried again later, not given up as one that may have arrived.
		World.Office.Verdict = "451 come back later";
		World.SendToBob("three");
		World.Deliver();
		CHECK_EQ(Changes, 3);
		CHECK(World.Letters()[2].starts_with("outgoing 1 ") && Has(World.Letters()[2], "come back later"));
	});

	Run("email out: what came of a letter that can be written at no try leaves it as uncertain, and the job says why", []
	{
		if (!OnPostgres())
		{
			return Skip("memory has no triggers to refuse it each time");
		}
		FOutWorld World;
		World.SendToBob("one");
		RunByHand(GOpened, "CREATE SEQUENCE t_tries; CREATE FUNCTION t_refuses() RETURNS trigger LANGUAGE plpgsql AS $$ BEGIN PERFORM nextval(TG_TABLE_SCHEMA || '.t_tries'); RAISE EXCEPTION 'no'; END $$;"
		                   "CREATE TRIGGER t_refuses BEFORE UPDATE ON mail_mail FOR EACH ROW WHEN (NEW.state = 'sent') EXECUTE FUNCTION t_refuses()");
		World.LetTimePass();
		std::string Problems;
		Host::RunDueJobs(Problems);
		CHECK(!Problems.empty());
		CHECK_EQ(World.Office.Taken().size(), 1u);
		CHECK(World.Letters()[0].starts_with("exception 0 It may have arrived"));
		RunByHand(GOpened, "DO $$ BEGIN IF (SELECT last_value FROM t_tries) <> 3 THEN RAISE EXCEPTION 'tried another number of times'; END IF; END $$"); // a sequence counts what was taken back too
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
		World.Deliver();
		CHECK(World.Office.Taken().size() == 1 && World.Letters().empty());
	});

	Run("email out: a letter whose message is gone goes out all the same, without files", [] { // found by the MailSendAnswers fuzz target: it failed with "expected a record, got an empty recordset"
		FOutWorld World;
		World.SendToBob();
		AsSystem([&](FEnv& Env)
		{
			Base::Unlink(Base::Search(Env.Sudo()["sale.order.message"], FDomain()));
			Env.Commit();
		});
		World.Deliver();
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
		World.Deliver();
		CHECK(World.Letters().at(0).starts_with("exception 1 "));
		CHECK_EQ(EntriesOf(1), 0);
	});

	Run("email out: what waits goes with its record, and nobody but the administrators sees the list of letters", []
	{
		const FOutWorld World;
		World.SendToBob();
		CHECK(On(World.AsSal, "mail.mail", "search", {{"domain", FJsonDoc::array()}}).Status != 200);
		CHECK_EQ(On(World.AsAdmin, "mail.mail", "search", {{"domain", FJsonDoc::array()}, {"fields", {"email_to"}}}).Body["records"].size(), 1u);
		CHECK_EQ(On(World.AsAdmin, "mail.mail", "search", {{"domain", FJsonDoc::array()}, {"fields", {"body"}}}).Status, 400); // what it says is not for them
		CHECK_EQ(On(World.AsAdmin, "sale.order", "unlink", {{"ids", {World.Own}}}).Status, 200);
		CHECK(World.Letters().empty());
	});
}

static void ServerTests()
{
	Run("email out: a server's password is never shown, and is asked for again when its name or login is changed", []
	{
		const FOutWorld World;
		const auto Test = [&]
		{ return World.Call(World.AsAdmin, "ir.mail_server", {World.MailServer}, "test_smtp_connection"); };
		const FJsonDoc Read = On(World.AsAdmin, "ir.mail_server", "search_read", {{"domain", FJsonDoc::array()}}).Body;
		CHECK(Read["records"][0]["has_password"] == true && !Has(Read.dump(), "house password") && !Has(Read.dump(), "s1:"));
		CHECK(Test().Status == 200 && Has(Test().Body.dump(), "It works"));
		World.Write("ir.mail_server", World.MailServer, {{"smtp_user", "other"}});
		CHECK(Test().Status != 200);
		World.Write("ir.mail_server", World.MailServer, {{"smtp_user", "house"}, {"smtp_pass", "wrong"}});
		CHECK(Test().Status != 200 && Has(Test().Body.dump(), "It does not work yet"));
		World.Write("ir.mail_server", World.MailServer, {{"smtp_pass", "house password"}});
		CHECK_EQ(Test().Status, 200);
		World.Write("ir.mail_server", World.MailServer, {{"smtp_pass", ""}}); // left empty: the one before stays
		CHECK_EQ(Test().Status, 200);
		CHECK(World.Call(World.AsSal, "ir.mail_server", {World.MailServer}, "test_smtp_connection").Status != 200);
		LetEverybodyRead("mail.model_ir_mail_server"); // nor somebody who may see the server and not change it
		CHECK_EQ(World.Call(World.AsSal, "ir.mail_server", {World.MailServer}, "test_smtp_connection").Status, 403);
		for (const auto& [Safety, Port] : std::vector<std::pair<std::string, int>>{{"ssl", 465}, {"starttls", 587}, {"none", 25}})
		{
			CHECK_EQ(On(World.AsAdmin, "ir.mail_server", "onchange", {{"values", {{"smtp_encryption", Safety}}}, {"field", "smtp_encryption"}}).Body["value"]["smtp_port"], Port);
		}
		CHECK(On(World.AsAdmin, "ir.mail_server", "write", {{"ids", {World.MailServer}}, {"values", {{"smtp_port", 65536}}}}).Status != 200);
		CHECK(On(World.AsAdmin, "ir.mail_server", "write", {{"ids", {World.MailServer}}, {"values", {{"smtp_port", 0}}}}).Status != 200);
	});

	Run("email out: a silent copy reaches no server, and its letters wait", []
	{
		const FOutWorld World;
		AsSystem([](FEnv& Env)
		{ Env.SetSetting("database_silent", true); Env.Commit(); });
		const FRemote Tried = World.Call(World.AsAdmin, "ir.mail_server", {World.MailServer}, "test_smtp_connection");
		CHECK(Tried.Status != 200 && Has(Tried.Body.dump(), "silent copy"));
		World.SendToBob();
		World.Deliver();
		CHECK(World.Office.Taken().empty());
		AsSystem([](FEnv& Env)
		{ Env.SetSetting("database_silent", false); Env.Commit(); });
		World.Deliver();
		CHECK_EQ(World.Office.Taken().size(), 1u);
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
			const st_id Server = World.AddServer(Other, {{"smtp_encryption", Named}, {"smtp_user", "house"}, {"smtp_pass", "house password"}});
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
		const st_id Server = World.AddServer(Theirs, {{"from_filter", "own.example"}});
		const auto Connect = [&](const char* Address, const char* Password)
		{ return World.Call(World.AsSal, "mail.mailbox", {}, "connect_mailbox", {Server, Address, "", Password}); };
		const auto Own = [&](const Server::FHeaders& Who)
		{ return FJsonDoc::parse(World.Call(Who, "mail.mailbox", {}, "own_mailbox").Body["result"].get<std::string>()); };
		CHECK(Connect("sal@own.example", "sal's mail password").Status != 200); // nobody offered it
		CHECK(Own(World.AsSal)["servers"].empty());
		World.Write("ir.mail_server", Server, {{"for_people", true}});
		CHECK_EQ(Own(World.AsSal)["servers"], FJsonDoc::array({{{"id", Server}, {"name", "Ours"}, {"provider", ""}}}));
		CHECK(Has(Wrong(Connect("sal", "x").Body), "not an email address") && Connect("sal@own.example", "wrong").Status != 200 && Own(World.AsSal)["mailbox"].is_null());
		CHECK_EQ(Connect(" sal@own.example ", "sal's mail password").Body["result"], true);
		CHECK_EQ(Connect("sal@own.example", "sal's mail password").Status, 200); // in place of the one before
		// Signed in as herself, Sal writes as nobody else, not even of the domain the server sends for, until an
		// administrator names that address (S30); an address the server does not send for is not hers either way.
		const auto ConnectAs = [&](const char* Address, const char* Login)
		{ return World.Call(World.AsSal, "mail.mailbox", {}, "connect_mailbox", {Server, Address, Login, "sal's mail password"}); };
		CHECK(Has(Wrong(ConnectAs("boss@own.example", "sal@own.example").Body), "only for its own login") && Own(World.AsSal)["mailbox"]["email"] == "sal@own.example");
		CHECK(Has(Wrong(ConnectAs("sal@else.example", "sal@own.example").Body), "only for its own login"));
		World.Write("ir.mail_server", Server, {{"from_filter", "own.example, Sales@Own.example"}});
		CHECK(ConnectAs("sales@own.example", "sal@own.example").Body["result"] == true && Own(World.AsSal)["mailbox"]["email"] == "sales@own.example");
		CHECK(Has(Wrong(ConnectAs("boss@own.example", "sal@own.example").Body), "only for its own login"));
		CHECK_EQ(ConnectAs("Sal@Own.Example", "sal@own.example").Body["result"], true); // the login's own address, however written
		CHECK_EQ(Connect("sal@own.example", "sal's mail password").Body["result"], true);
		CHECK(Own(World.AsSal)["mailbox"]["email"] == "sal@own.example" && Own(World.AsAdmin)["mailbox"].is_null());
		CHECK_EQ(On(World.AsSam, "mail.mailbox", "search", {{"domain", FJsonDoc::array()}}).Body["records"].size(), 0u);
		World.SendToBob("from my own");
		World.Deliver();
		CHECK(World.Office.Taken().empty() && Theirs.Taken().size() == 1 && Theirs.Taken()[0].From == "sal@own.example");
		CHECK(Theirs.Taken()[0].Letter().From.Name == "sal" && Theirs.Taken()[0].Letter().ReplyTo.empty());
		// What colleagues are told is the company's word, and goes out from its address.
		AsSystem([](FEnv& Env)
		{
			Base::Write(Env.Ref("base.user_admin"), Env.Vals({{"email", "boss@house.example"}}));
			Env.Commit();
		});
		HaveToldByEmail(Administrator());
		World.Say(World.AsSal, World.Own, "@Administrator look", {Administrator()});
		World.Deliver();
		CHECK(Theirs.Taken().size() == 1 && World.Office.Taken().size() == 1 && World.Office.Taken()[0].From == House && World.Office.Taken()[0].To == "boss@house.example");
		Choose(Administrator(), "notification_type", "inbox");
		// The password is no longer right: that stands beside the mailbox until it is.
		Theirs.Password = "changed";
		World.SendToBob("not any more");
		World.Deliver();
		CHECK(World.Letters()[2].starts_with("exception 1 ") && !Own(World.AsSal)["mailbox"]["problem"].get<std::string>().empty());
		Theirs.Password = "sal's mail password";
		World.SendToBob("again");
		World.Deliver();
		CHECK_EQ(Own(World.AsSal)["mailbox"]["problem"], "");
		// The server no longer sends for it: what waits does not go out under its address.
		World.Write("ir.mail_server", Server, {{"from_filter", "else.example"}});
		World.SendToBob("not sent for");
		World.Deliver();
		CHECK(World.Letters()[4].starts_with("exception 1 The mailbox's server does not send for sal@own.example") && Theirs.Taken().size() == 2);
		World.Write("ir.mail_server", Server, {{"from_filter", "own.example"}});
		// Disconnected while a letter waits: it does not go out under another address.
		World.SendToBob("waiting");
		CHECK_EQ(World.Call(World.AsSal, "mail.mailbox", {}, "disconnect_mailbox").Body["result"], true);
		World.Deliver();
		CHECK(World.Letters()[5].starts_with("exception 1 The mailbox it was to go out through") && World.Office.Taken().size() == 1);
		// Connected under a named address, it stops writing from it once the name is taken out, though the domain stays
		// listed: what the login may write as is asked again for every letter.
		World.Write("ir.mail_server", Server, {{"from_filter", "own.example, sales@own.example"}});
		CHECK_EQ(ConnectAs("sales@own.example", "sal@own.example").Body["result"], true);
		World.Write("ir.mail_server", Server, {{"from_filter", "own.example"}});
		World.SendToBob("not named any more");
		World.Deliver();
		CHECK(World.Letters()[6].starts_with("exception 1 The mailbox's server does not send for sales@own.example") && Theirs.Taken().size() == 2);
		World.Write("ir.mail_server", Server, {{"from_filter", "own.example, sales@own.example"}});
		World.SendToBob("named again");
		World.Deliver();
		CHECK(Theirs.Taken().size() == 3 && Theirs.Taken()[2].From == "sales@own.example");
		// A letter goes out from the mailbox's own address only, though its login may write from the letter's.
		World.SendToBob("from the address before");
		AsSystem([](FEnv& Env)
		{
			Base::Write(Base::Search(Env["mail.mailbox"], FDomain()), Env.Vals({{"email", "sal@own.example"}}));
			Env.Commit();
		});
		World.Deliver();
		CHECK(World.Letters()[8].starts_with("exception 1 The mailbox's server does not send for sales@own.example") && Theirs.Taken().size() == 3);
	});

	Run("email out: files go along with a message that says nothing more, and only those the writer added", []
	{
		const FOutWorld World;
		const FKeptFiles Kept;
		const st_id Mine = AddFile(World.AsSal, "ten apples"), Sams = AddFile(World.AsSam, "sam's");
		CHECK(!Wrong(World.Send(World.AsSal, World.Own, {{"body", ""}, {"partners", {World.Partner}}, {"files", {Sams}}})).empty());
		CHECK_EQ(World.Send(World.AsSal, World.Own, {{"body", ""}, {"partners", {World.Partner}}, {"files", {Mine}}})["emails"], 1);
		World.Deliver();
		const auto Files = World.Office.Taken().at(0).Letter().Files;
		CHECK(Files.size() == 1 && Files[0].Name == "offer.txt" && Files[0].Bytes == "ten apples");
		// Taken back, its files are the writer's again, to go with another message.
		const st_id Second = AddFile(World.AsSal, "two pears");
		const FJsonDoc Regretted = World.Send(World.AsSal, World.Own, {{"body", "oops"}, {"partners", {World.Partner}}, {"files", {Second}}});
		CHECK_EQ(World.Call(World.AsSal, "sale.order", {World.Own}, "message_undo", {Regretted["id"].get<st_id>()}).Status, 200);
		CHECK_EQ(World.Send(World.AsSal, World.Own, {{"body", "better"}, {"partners", {World.Partner}}, {"files", {Second}}})["emails"], 1);
		World.Deliver();
		CHECK_EQ(World.Office.Taken().at(1).Letter().Files.at(0).Bytes, "two pears");
		const st_id Big = AddFile(World.AsSal, "big"), ForUs = AddFile(World.AsSal, "big too");
		PutRaw("ir_attachment", ForUs, "file_size", FValue((int64_t{20} << 20) + 1));
		CHECK_EQ(World.Send(World.AsSal, World.Own, {{"body", "for us"}, {"files", {ForUs}}})["emails"], 0); // it goes nowhere, and may weigh what it likes
		PutRaw("ir_attachment", Big, "file_size", FValue((int64_t{20} << 20) + 1));
		CHECK(Has(Wrong(World.Send(World.AsSal, World.Own, {{"body", "x"}, {"partners", {World.Partner}}, {"files", {Big}}})), "too big for an email"));
		PutRaw("ir_attachment", Big, "file_size", FValue(int64_t{20} << 20));
		CHECK_EQ(World.Send(World.AsSal, World.Own, {{"body", "x"}, {"partners", {World.Partner}}, {"files", {Big}}})["emails"], 1);
	});

	Run("email out: a password link invites somebody without one, and asks somebody with one for a new password", []
	{
		const FOutWorld World;
		World.Write("res.users", World.Sam, {{"password", FValue()}, {"email", "sam@house.example"}});
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Users = Env["res.users"];
			CHECK(SendPasswordLink(Users.Browse({World.Sam}), "https://erp.example/#/password/key", "invite"));
			CHECK(SendPasswordLink(Users.Browse({World.Sal}), "https://erp.example/#/password/key", "reset"));
			const FRecordset Letters = Base::Search(Env["mail.mail"], FDomain().OrderBy("id"));
			CHECK_EQ(Letters.Num(), 2u);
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
			CHECK_ERROR("expected one record of 'res.users', got 0", SendPasswordLink(Users.Browse(nullptr, 0), "https://erp.example/#/password/key", "reset"));
			CHECK(SendsPasswordLinks(Users.Browse({World.Sal})));
			Env.SetSetting("mail_from", "");
			CHECK(!SendsPasswordLinks(Users.Browse({World.Sal})));
			CHECK(!SendPasswordLink(Users.Browse({World.Sal}), "https://erp.example/#/password/key", "reset"));
			CHECK(Base::Search(Env["mail.mail"], FDomain()).IsEmpty());
		});
	});
}

static void ColleagueTests()
{
	Run("email out: a colleague who chose it is told by email, with a button to the record, and not in the inbox", []
	{
		const FOutWorld World;
		HaveToldByEmail(World.Sal);
		const size_t Before = World.Inbox(World.AsSal).size();
		CHECK_EQ(World.Say(World.AsAdmin, World.Own, "@sal please look", {World.Sal}).Status, 200);
		CHECK_EQ(World.Inbox(World.AsSal).size(), Before);
		World.Deliver();
		const std::vector<Pretend::FTaken> Taken = World.Office.Taken();
		CHECK(Taken.size() == 1 && Taken[0].To == "sal@house.example");
		const Mail::Wire::FLetter Letter = Taken[0].Letter();
		const std::string Link = "https://erp.example/#/a/sale.order/" + std::to_string(World.Own);
		CHECK(Has(Letter.Subject, "named you on O-own") && Has(Letter.Text, "@sal please look") && Has(Letter.Text, Link) && Has(Letter.Html, "href=\"" + Link + "\""));
		CHECK(Letter.bAutomatic && Has(Letter.Text, "You asked to be told by email"));
		CHECK_EQ(Letter.From.Name, "Administrator (My Company)");
		CHECK_EQ(World.Letters(), FStrings{"sent 1 "}); // its name is kept, for an answer to it
		// A comment they follow, and something given to them.
		World.Say(World.AsAdmin, World.Own, "all done");
		CHECK_EQ(On(World.AsAdmin, "sale.order", "write", {{"ids", {World.Other}}, {"values", {{"user_id", World.Sal}}}}).Status, 200);
		World.Deliver();
		CHECK(Has(World.Office.Taken().at(1).Letter().Subject, "wrote on O-own") && Has(World.Office.Taken().at(2).Letter().Subject, "gave you O-other"));
		// Their own words they know.
		CHECK_EQ(World.Say(World.AsSal, World.Own, "I did").Status, 200);
		World.Deliver();
		CHECK_EQ(World.Office.Taken().size(), 3u);
	});

	Run("email out: the files of a message stay on the record when a colleague is told of it", []
	{
		const FOutWorld World;
		const FKeptFiles Kept;
		HaveToldByEmail(World.Sal);
		CHECK_EQ(World.Send(World.AsAdmin, World.Own, {{"body", "@sal see there"}, {"mentions", {World.Sal}}, {"files", {AddFile(World.AsAdmin, "ten apples")}}})["emails"], 0);
		World.Deliver();
		CHECK(World.Office.Taken().size() == 1 && World.Office.Taken()[0].Letter().Files.empty());
	});

	Run("email out: links lead to where somebody who may change the settings last logged in, unless one is to stay", []
	{
		const FMailWorld World;
		const auto Known = [](const char* Keep = nullptr)
		{
			std::string Address;
			AsSystem([&](FEnv& Env)
			{
				const FIrConfigParameter Parameters = Cast<FIrConfigParameter>(Env["ir.config_parameter"]);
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
		World.Write("res.users", World.Sam, {{"email", "sam@house.example"}});
		World.Write("res.users", World.Sal, {{"email", FValue()}});
		World.Say(World.AsAdmin, World.Own, "@sam look", {World.Sam});
		const size_t Before = World.Inbox(World.AsSal).size();
		World.Say(World.AsAdmin, World.Own, "@sal look", {World.Sal});
		CHECK(World.Letters().empty() && World.Inbox(World.AsSal).size() == Before + 1);
	});

	Run("email out: a colleague whose letter cannot be sent finds it in the inbox", []
	{
		FOutWorld World;
		HaveToldByEmail(World.Sal);
		World.Office.Unknown = "sal@house.example";
		const size_t Before = World.Inbox(World.AsSal).size();
		World.Say(World.AsAdmin, World.Own, "@sal look", {World.Sal});
		World.Deliver();
		const FJsonDoc Entries = World.Inbox(World.AsSal);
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
		const size_t Before = World.Inbox(World.AsSal).size();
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

static const FArea GArea("email out", {}, []
{
	CustomerTests();
	TroubleTests();
	ServerTests();
	ColleagueTests();
});
