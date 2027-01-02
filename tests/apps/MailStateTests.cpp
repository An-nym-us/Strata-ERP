// How email stands for whoever looks after it: what the Settings screen says at a glance, the test letter, what is refused
// before it is kept, and the words that say what to look at when a server is trouble.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "mail/wire/Mime.h"
#include "worlds/LetterWorld.h"
#include "worlds/LoginWorld.h"
#include "worlds/PretendMail.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;

static constexpr TMethod<void()> SendLetters{"_cron_send"};

static constexpr std::string_view MailWordsFrench = R"po(msgid ""
msgstr ""
"Content-Type: text/plain; charset=UTF-8\n"

msgctxt "Mail,WireNotLetIn"
msgid "The mail server did not let Strata in ({0})."
msgstr "Le serveur n'a pas laisse entrer Strata ({0})."

msgctxt "Mail,WireServerSaid"
msgid "The mail server said: {0}"
msgstr "Le serveur a dit : {0}"

msgctxt "Mail,NoConnection"
msgid "Could not connect to the server. Why is in the server's log, for whoever runs it."
msgstr "Pas de connexion."
)po";
STRATA_STATIC_APP(AppTmailfr, "tmailfr", "1.0", "mail")
{
	App.Texts("fr", MailWordsFrench);
}

namespace
{

	void SetMailFrom(const char* Address)
	{
		AsSystem([&](FEnv& Env)
		{
			Env.SetSetting("mail_from", std::string(Address));
			Env.Commit();
		});
	}
	void GiveAdminAddress(const char* Address)
	{
		AsSystem([&](FEnv& Env)
		{
			Base::Write(Env.Ref("base.user_admin"), Env.Vals({{"email", std::string_view(Address)}}));
			Env.Commit();
		});
	}
	// What the Settings screen is told of email.
	FJsonDoc State(const FOutWorld& World)
	{
		return FJsonDoc::parse(FOutWorld::Call(World.AsAdmin, "res.config.settings", {}, "mail_state").Body.at("result").get<std::string>());
	}
	FRemote SendTest(const FOutWorld& World)
	{
		return FOutWorld::Call(World.AsAdmin, "res.config.settings", {}, "mail_test");
	}
	FRemote SetValues(const FOutWorld& World, const FJsonDoc& Values)
	{
		return FOutWorld::Call(World.AsAdmin, "res.config.settings", {}, "set_values", FJsonDoc::array({Values}));
	}
	FRemote TryServer(const FOutWorld& World)
	{
		return FOutWorld::Call(World.AsAdmin, "ir.mail_server", {World.MailServer}, "test_smtp_connection");
	}
	FRemote WriteAsAdmin(const FOutWorld& World, const char* Model, st_id Id, const FJsonDoc& Values)
	{
		return On(World.AsAdmin, Model, "write", {{"ids", {Id}}, {"values", Values}});
	}
	bool HasPassword(const FOutWorld& World, const char* Model, st_id Id)
	{
		return On(World.AsAdmin, Model, "read", {{"ids", {Id}}, {"fields", {"has_password"}}}).Body.at("records").at(0).at("has_password").get<bool>();
	}

	void GlanceTests()
	{
		Run("email state: the screen says what sends, when it last did and what went wrong with the newest letter", []
		{
			FInWorld World;
			const FJsonDoc Before = State(World);
			CHECK(Before["sending"]["from"] == House && Before["sending"]["server"] == "Ours" && IsBlank(Before["sending"]["problem"]) && IsBlank(Before["sending"]["last_sent"]) && IsBlank(Before["sending"]["last_error"]));
			CHECK(Before["fetching"].size() == 1 && Before["fetching"][0]["email"] == "answers@house.example" && IsBlank(Before["fetching"][0]["problem"]) && !IsBlank(Before["fetching"][0]["looked"]));
			CHECK(Before["waiting"] == 0 && Before["failed"] == 0 && Before["to_sort"] == 0 && Before["people"] == 0 && Before["people_stuck"] == 0 && Before["silent"] == false);
			CHECK_EQ(On(World.AsAdmin, "ir.actions.act_window", "read", {{"ids", {Before["actions"]["mail_mail"]}}, {"fields", {"res_model"}}}).Body.at("records").at(0).at("res_model"), "mail.mail");
			World.SendToBob("one");
			CHECK_EQ(State(World).at("waiting"), 1);
			FOutWorld::Deliver();
			const FJsonDoc Sent = State(World);
			CHECK(Sent["waiting"] == 0 && !IsBlank(Sent["sending"]["last_sent"]) && IsBlank(Sent["sending"]["last_error"]));
			World.Office.Unknown = "bob@customer.example";
			World.SendToBob("two");
			FOutWorld::Deliver();
			const FJsonDoc Failed = State(World);
			CHECK(Failed["failed"] == 1 && Failed["sending"]["last_sent"] == Sent["sending"]["last_sent"] && Has(Failed["sending"]["last_error"].get<std::string>(), "The mail server said: 550"));
			World.Office.Unknown.clear();
			World.SendToBob("three");
			FOutWorld::Deliver();
			CHECK_EQ(State(World).at("sending")["last_error"], ""); // the newest went, whatever one before it met
			World.Comes(FInWorld::Letter("Bob <bob@customer.example>", "Hello", "Which one is it?"));
			CHECK_EQ(State(World).at("to_sort"), 1);
			World.Box.Password = "another by now";
			FInWorld::Fetch();
			CHECK_EQ(State(World).at("fetching").at(0).at("problem"), "The mailbox did not let Strata in.");
		});

		Run("email state: a letter that waits for its next try is told with what kept it, and one that is being sent is no failure", []
		{
			FOutWorld World;
			World.Office.bBusy = true;
			World.SendToBob();
			FOutWorld::Deliver();
			CHECK(State(World).at("waiting") == 1 && !IsBlank(State(World).at("sending")["last_error"]));
			World.Office.bBusy = false;
			FJsonDoc During;
			const st_id Message = World.SendToBob("two")["id"].get<st_id>();
			FJsonDoc Emails;
			World.Office.WhileTaken = [&]
			{
				During = State(World);
				Emails = FOutWorld::Emails(World.AsSal, Message);
				World.Office.WhileTaken = nullptr;
			};
			AsSystem([](FEnv& Env)
			{
				Base::Write(Base::Search(Env["mail.mail"], FDomain{{.Field = "tries", .OperatorCode = ST_EQ, .Value = 1}}), Env.Vals({{"send_at", Now().AddSeconds(3600)}}));
				Env.Commit();
				Base::Write(Base::Search(Env["mail.mail"], FDomain{{.Field = "tries", .OperatorCode = ST_EQ, .Value = 0}}), Env.Vals({{"send_at", Now().AddSeconds(-1)}}));
				SendLetters(Env["mail.mail"]);
				Env.Commit();
			});
			CHECK_EQ(During["sending"]["last_error"], "");
			CHECK_EQ(Emails, FJsonDoc::array({{{"name", "Bob"}, {"state", "sending"}, {"problem", ""}}}));
			CHECK_EQ(FOutWorld::Emails(World.AsSal, Message)[0]["state"], "sent");
		});

		Run("email state: what is missing is said by its name, and each server hears of its own letters alone", []
		{
			FOutWorld World;
			SetMailFrom("");
			CHECK(Has(State(World).at("sending")["problem"].get<std::string>(), "No sender address is set") && IsBlank(State(World).at("sending")["server"]));
			SetMailFrom("House <mail@house.example>"); // kept from before that was refused
			CHECK(Has(State(World).at("sending")["problem"].get<std::string>(), "is not an email address"));
			SetMailFrom(House);
			FOutWorld::Write("ir.mail_server", World.MailServer, {{"from_filter", "other.example"}});
			CHECK(Has(State(World).at("sending")["problem"].get<std::string>(), "No mail server sends for mail@house.example") && Has(Wrong(SendTest(World).Body), "No mail server sends for"));
			const Pretend::FPostOffice Second;
			const st_id Other = FOutWorld::AddServer(Second, {{"from_filter", "house.example"}});
			World.SendToBob();
			FOutWorld::Deliver();
			CHECK_EQ(Second.Taken().size(), 1U);
			const auto SentBy = [&](st_id Server)
			{ return On(World.AsAdmin, "ir.mail_server", "read", {{"ids", {Server}}, {"fields", {"last_sent"}}}).Body.at("records").at(0).at("last_sent"); };
			CHECK(SentBy(World.MailServer).is_null() && !SentBy(Other).is_null());
			CHECK_EQ(On(World.AsAdmin, "mail.mail", "search", {{"domain", FJsonDoc::array()}, {"fields", {"server_id"}}}).Body.at("records").at(0).at("server_id").at("id"), Other);
		});

		Run("email state: own mailboxes are counted, those that are stuck apart, and their trouble is not the company server's", []
		{
			FOutWorld World;
			World.Office.User = "sal@house.example"; // the same server lets in its people
			World.Office.Password = "sal's mail password";
			FOutWorld::Write("ir.mail_server", World.MailServer, {{"for_people", true}});
			CHECK_EQ(FOutWorld::Call(World.AsSal, "mail.mailbox", {}, "connect_mailbox", {World.MailServer, "sal@house.example", "", "sal's mail password", World.Office.Address()}).Status, 200);
			CHECK(State(World).at("people") == 1 && State(World).at("people_stuck") == 0);
			World.Office.Password = "changed there";
			World.SendToBob();
			FOutWorld::Deliver();
			const FJsonDoc Stuck = State(World);
			CHECK(Stuck["people"] == 1 && Stuck["people_stuck"] == 1 && Stuck["failed"] == 1 && IsBlank(Stuck["sending"]["last_error"]));
		});

		Run("email state: it is for whoever holds Settings, and nobody else learns that it is there", []
		{
			const FOutWorld World;
			for (const char* Method : {"mail_state", "mail_test"})
			{
				CHECK_EQ(FOutWorld::Call(World.AsSal, "res.config.settings", {}, Method).Status, 404);
			}
			CHECK(FOutWorld::Call(World.AsSal, "ir.mail_server", {World.MailServer}, "send_test_letter").Status != 200);
			LetEverybodyRead("mail.model_ir_mail_server"); // nor does it take more than reading the server to send with it
			CHECK_EQ(FOutWorld::Call(World.AsSal, "ir.mail_server", {World.MailServer}, "send_test_letter").Status, 403);
			CHECK(World.Office.Taken().empty());
		});

		Run("email state: a record says why nobody can be written to from it, and the way to mend it to whoever may", []
		{
			const FOutWorld World;
			CHECK(!FOutWorld::Receivers(World.AsSal, World.Own).contains("why"));
			SetMailFrom("");
			const FJsonDoc Sal = FOutWorld::Receivers(World.AsSal, World.Own);
			const FJsonDoc Admin = FOutWorld::Receivers(World.AsAdmin, World.Own);
			CHECK(Sal["settings"] == 0 && Has(Sal["why"].get<std::string>(), "Email is not set up yet"));
			CHECK(Admin["settings"].get<st_id>() > 0 && Has(Admin["why"].get<std::string>(), "No sender address is set"));
		});
	}

	void TestLetterTests()
	{
		Run("test letter: it goes to whoever asks for it, from the company's address, and says that the server was mended", []
		{
			FOutWorld World;
			GiveAdminAddress("ada@house.example");
			World.Office.Unknown = "bob@customer.example";
			World.SendToBob();
			FOutWorld::Deliver();
			CHECK(!IsBlank(State(World).at("sending")["last_error"]) && IsBlank(State(World).at("sending")["tested_on"]));
			const FRemote Answer = SendTest(World);
			CHECK(Answer.Status == 200 && Has(Answer.Body.dump(), "Ours took the test letter to ada@house.example."));
			const std::vector<Pretend::FTaken> Taken = World.Office.Taken();
			CHECK_EQ(Taken.size(), 1U);
			CHECK(Taken.at(0).From == House && Taken.at(0).To == "ada@house.example" && Taken.at(0).Letter().Subject == "A test letter from My Company" && Taken.at(0).Letter().bAutomatic);
			CHECK(IsBlank(State(World).at("sending")["last_error"]) && !IsBlank(State(World).at("sending")["tested_on"]));
			World.SendToBob(); // what fails after it is trouble again
			FOutWorld::Deliver();
			CHECK(!IsBlank(State(World).at("sending")["last_error"]));
		});

		Run("test letter: a server that lets Strata in and takes no letter shows it, in its own words", []
		{
			FOutWorld World;
			GiveAdminAddress("ada@house.example");
			World.Office.Says["MAIL"] = "530 5.7.0 Authentication required";
			CHECK_EQ(TryServer(World).Status, 200);
			CHECK_EQ(Wrong(SendTest(World).Body), "It does not work yet. The mail server said: 530 5.7.0 Authentication required");
			CHECK_EQ(State(World).at("sending")["tested_on"], "");
		});

		Run("test letter: without an address to send it to or from, or a server for that, it says which is missing", []
		{
			FOutWorld World;
			GiveAdminAddress("");
			const auto FromServer = [&]
			{ return Wrong(FOutWorld::Call(World.AsAdmin, "ir.mail_server", {World.MailServer}, "send_test_letter").Body); };
			CHECK(Has(FromServer(), "goes to your own email address, and you have none here"));
			GiveAdminAddress("ada@house.example");
			SetMailFrom("");
			CHECK(Has(FromServer(), "none is set"));
			SetMailFrom(House);
			FOutWorld::Write("ir.mail_server", World.MailServer, {{"from_filter", "other.example"}});
			CHECK(Has(FromServer(), "does not send for mail@house.example"));
			FOutWorld::Write("ir.mail_server", World.MailServer, {{"from_filter", "house.example"}});
			CHECK_EQ(FromServer(), "");
			CHECK_EQ(World.Office.Taken().size(), 1U);
		});
	}

	void RefusalTests()
	{
		Run("email settings: an address that is none and a wait out of bounds are refused, and nothing of the rest is kept", []
		{
			const FOutWorld World;
			for (const char* Field : {"mail_from", "notice_address"})
			{
				for (const char* NoAddress : {"hello", "House <mail@house.example>", "a@b.example, c@d.example"})
				{
					const FRemote Answer = SetValues(World, {{Field, NoAddress}, {"mail_patience", 7}});
					CHECK(Answer.Status == 422 && Has(Wrong(Answer.Body), "is not an email address"));
				}
				CHECK_EQ(SetValues(World, {{Field, " it@house.example "}}).Status, 200);
				CHECK_EQ(SetValues(World, {{Field, ""}}).Status, 200);
			}
			CHECK_EQ(SetValues(World, {{"mail_patience", 0}}).Status, 422);
			CHECK_EQ(SetValues(World, {{"mail_patience", 301}}).Status, 422);
			AsSystem([](FEnv& Env)
			{ CHECK_EQ(Env.Setting("mail_patience").AsInt(), 300); }); // as the world set it: the 7 went with what was refused
			CHECK_EQ(SetValues(World, {{"mail_patience", 1}}).Status, 200);
			CHECK_EQ(SetValues(World, {{"mail_patience", 300}}).Status, 200);
		});

		Run("email servers: a web address, a port or a space in a server's name is refused; what is only around it is not", []
		{
			const FInWorld World;
			for (const char* NoName : {"smtp://mail.example.com", "https://mail.example.com/", "mail.example.com:465", "mail example.com", "me@example.com"})
			{
				CHECK(Has(Wrong(WriteAsAdmin(World, "ir.mail_server", World.MailServer, {{"smtp_host", NoName}}).Body), "is not the name of a server"));
				CHECK(Has(Wrong(WriteAsAdmin(World, "fetchmail.server", World.MailboxServer, {{"server", NoName}}).Body), "is not the name of a server"));
			}
			CHECK_EQ(WriteAsAdmin(World, "ir.mail_server", World.MailServer, {{"smtp_host", "::1"}}).Status, 200);
			CHECK_EQ(WriteAsAdmin(World, "ir.mail_server", World.MailServer, {{"smtp_host", " 127.0.0.1 "}, {"smtp_pass", "house password"}}).Status, 200);
			CHECK_EQ(TryServer(World).Status, 200);
			CHECK(Has(Wrong(WriteAsAdmin(World, "fetchmail.server", World.MailboxServer, {{"email", "hello"}}).Body), "is not an email address"));
		});

		Run("email servers: what a server sends for may stand between commas, semicolons or spaces, a domain with its @ too", []
		{
			const FOutWorld World;
			for (const char* List : {"other.example; house.example", "other.example house.example", "@house.example", "HOUSE.example,", "mail@house.example"})
			{
				CHECK_EQ(WriteAsAdmin(World, "ir.mail_server", World.MailServer, {{"from_filter", List}}).Status, 200);
				CHECK_EQ(State(World).at("sending")["server"], "Ours");
			}
			CHECK_EQ(WriteAsAdmin(World, "ir.mail_server", World.MailServer, {{"from_filter", "boss@house.example; use.example"}}).Status, 200);
			CHECK_EQ(State(World).at("sending")["server"], "");
			for (const char* None : {"https://house.example", "a@b@", "house.example:25"})
			{
				CHECK(Has(Wrong(WriteAsAdmin(World, "ir.mail_server", World.MailServer, {{"from_filter", None}}).Body), "neither an address nor a domain"));
			}
		});

		Run("email servers: a login that is emptied takes its password with it, and letters go out without one", []
		{
			FInWorld World;
			CHECK(HasPassword(World, "ir.mail_server", World.MailServer) && HasPassword(World, "fetchmail.server", World.MailboxServer));
			CHECK_EQ(WriteAsAdmin(World, "ir.mail_server", World.MailServer, {{"smtp_user", ""}}).Status, 200);
			CHECK_EQ(WriteAsAdmin(World, "fetchmail.server", World.MailboxServer, {{"user", ""}}).Status, 200);
			CHECK(!HasPassword(World, "ir.mail_server", World.MailServer) && !HasPassword(World, "fetchmail.server", World.MailboxServer));
			World.Office.User.clear();
			World.Office.Password.clear();
			CHECK_EQ(TryServer(World).Status, 200);
			World.SendToBob();
			FOutWorld::Deliver();
			CHECK_EQ(FOutWorld::Letters(), FStrings{"sent 1 "});
			const int Before = World.Box.Connections();
			CHECK(Has(Wrong(FOutWorld::Call(World.AsAdmin, "fetchmail.server", {World.MailboxServer}, "test_connection").Body), "A mailbox opens with a login only") && World.Box.Connections() == Before);
			CHECK_EQ(WriteAsAdmin(World, "ir.mail_server", World.MailServer, {{"smtp_user", "house"}}).Status, 200); // typed anew it does not bring the old one back
			CHECK(!HasPassword(World, "ir.mail_server", World.MailServer) && Has(Wrong(TryServer(World).Body), "No password is kept for this login: type it."));
			const st_id Message = World.SendToBob("two").at("id").get<st_id>();
			FInWorld::Deliver();
			CHECK_EQ(FInWorld::Emails(World.AsSal, Message).at(0).at("problem"), "No password is kept for this login: type it."); // whoever wrote learns no login of the company's
		});

		Run("email out: letters that were not sent are tried again together", []
		{
			FOutWorld World;
			World.Office.Unknown = "bob@customer.example";
			World.SendToBob("one");
			World.SendToBob("two");
			FOutWorld::Deliver();
			World.Office.Unknown.clear();
			const FJsonDoc Found = On(World.AsAdmin, "mail.mail", "search", {{"domain", {{"state", "=", "exception"}}}, {"fields", {"email_to"}}}).Body.at("records");
			CHECK_EQ(Found.size(), 2U);
			CHECK_EQ(FOutWorld::Call(World.AsAdmin, "mail.mail", {Found[0]["id"].get<st_id>(), Found[1]["id"].get<st_id>()}, "retry").Status, 200);
			FOutWorld::Deliver();
			CHECK_EQ(FOutWorld::Letters(), FStrings({"sent 1 ", "sent 1 "}));
		});
	}

	void WordTests()
	{
		Run("email words: a try that fails says what to look at, by what kind of trouble it was", []
		{
			FInWorld World;
			const auto TryBox = [&]
			{ return Wrong(FOutWorld::Call(World.AsAdmin, "fetchmail.server", {World.MailboxServer}, "test_connection").Body); };
			FOutWorld::Write("ir.mail_server", World.MailServer, {{"smtp_pass", "wrong"}});
			const std::string Login = Wrong(TryServer(World).Body);
			CHECK(Login.starts_with("It does not work yet. The mail server did not let Strata in (535).\nLook at the login"));
			World.Box.Password = "another";
			CHECK(TryBox().starts_with("It does not work yet. The mailbox did not let Strata in.\nLook at the login"));
			const Pretend::FListener Leaves(true, [](Pretend::FTalk&) {});
			FOutWorld::Write("ir.mail_server", World.MailServer, {{"smtp_port", int64_t{Leaves.Port}}, {"smtp_certificate", std::string_view(Leaves.Certificate)}, {"smtp_pass", "house password"}});
			CHECK_EQ(Wrong(TryServer(World).Body), "It does not work yet. 127.0.0.1 closed the connection.\nOften the encryption is not the one that belongs to the port: TLS 465, STARTTLS 587.");
			FOutWorld::Write("fetchmail.server", World.MailboxServer, {{"port", int64_t{World.Office.Port()}}, {"certificate", std::string_view(World.Office.Certificate())}, {"password", "x"}});
			CHECK(TryBox().starts_with("It does not work yet. The mailbox cannot be opened now."));
		});

		Run("email words: what the wire says is told in the language of whoever tries it, with what the server answered", []
		{
			FOutWorld World({"sale", "thide", "tmail", "tmailfr"});
			const auto TriedInFrench = [&]
			{
				std::string Said;
				AsSystem([&](FEnv& Env)
				{
					const FContextScope French = Env.WithContext({{"lang", "fr"}});
					try
					{
						Env["ir.mail_server"].Browse({World.MailServer}).CallDynamic("test_smtp_connection", {});
					}
					catch (const FError& Problem)
					{
						Said = Problem.what();
					}
				});
				return Said;
			};
			FOutWorld::Write("ir.mail_server", World.MailServer, {{"smtp_pass", "wrong"}});
			CHECK(Has(TriedInFrench(), "Le serveur n'a pas laisse entrer Strata (535)."));
			FOutWorld::Write("ir.mail_server", World.MailServer, {{"smtp_pass", "house password"}});
			World.Office.Says["EHLO"] = "502 non";
			CHECK(Has(TriedInFrench(), "Le serveur a dit : 502 non"));
			const Pretend::FNobody Nobody;
			FOutWorld::Write("ir.mail_server", World.MailServer, {{"smtp_port", int64_t{Nobody.Port}}, {"smtp_pass", "house password"}});
			CHECK(Has(TriedInFrench(), "Pas de connexion.\n"));
		});
	}

	void AppsMailStateTestsEach()
	{
		GlanceTests();
		TestLetterTests();
		RefusalTests();
		WordTests();
	}
} // namespace

extern const FArea AppsMailStateTests;
constinit const FArea AppsMailStateTests("email state", {&AppTmailfr}, AppsMailStateTestsEach);
