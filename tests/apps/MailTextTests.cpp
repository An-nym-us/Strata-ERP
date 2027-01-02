// Texts for emails, written once and used again (apps/mail/MailTemplate.h): who is offered which, how the fields named in them
// are filled in, in whose language, and that a letter shows nothing its writer may not see.
#include "worlds/LetterWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "records/Environment.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include <base/models/ir_wording.h>

using namespace Strata;

static constexpr TMethod<bool(int64_t, int64_t, std::string_view, std::string_view)> SendByItself{"_message_automatic"};
static constexpr TMethod<std::string_view(int64_t, int64_t, std::string_view, std::string_view)> SendAsCaller{"_message_as_caller"};
static constexpr TMethod<int64_t(std::string_view, FValue)> NoteFor{"_message_note_for"};

namespace
{
	// Works as somebody, with their rights, and keeps what was done.
	void InNameOf(st_id Who, const std::function<void(FEnv&)>& Work)
	{
		AsSystem([&](FEnv& Env)
		{
			Core::WorkAsUser(*Core::Owner(Env.Raw()), Who, [&](Core::FEnv& Theirs)
			{
				FEnv As(&Theirs.Abi);
				Work(As);
			});
			Env.Commit();
		});
	}

	struct FTextWorld : FOutWorld
	{
		st_id Thanks = 0;
		FTextWorld() noexcept(false)
		{
			AsSystem([&](FEnv& Env)
			{
				Thanks = Base::Create(Env["mail.template"], Env.Vals({{"name", "Thanks"}, {"model", "sale.order"}, {"subject", "Order {{name}}"}, {"body", "Dear {{ partner_id.name }},\n{{user_id}} {{t_hint}} {{"}})).Id();
				Base::Create(Env["mail.template"], Env.Vals({{"name", "To a contact"}, {"model", "res.partner"}, {"body", "Hello"}}));
				Base::Create(Env["mail.template"], Env.Vals({{"name", "Old"}, {"model", "sale.order"}, {"body", "Hello"}, {"active", false}}));
				Env.Commit();
			});
		}
		FTextWorld(const FTextWorld&) = delete;
		FTextWorld& operator=(const FTextWorld&) = delete;
		FTextWorld(FTextWorld&&) = delete;
		FTextWorld& operator=(FTextWorld&&) = delete;
		~FTextWorld() = default;
		void AddLanguage(const char* Lang, FValue Subject, const char* Body) const
		{
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["mail.template.other"], Env.Vals({{"template_id", FValue::Ref(Thanks)}, {"lang", Lang}, {"subject", Subject}, {"body", Body}}));
				Env.Commit();
			});
		}
		// "subject|text", or what was wrong.
		std::string Filled(const Server::FHeaders& Who, st_id Order, const std::vector<st_id>& Partners = {}, st_id Template = 0) const
		{
			const FRemote Answer = Call(Who, "sale.order", {Order}, "message_text", {(Template != 0) ? Template : Thanks, Partners});
			if (Answer.Status != 200)
			{
				return std::to_string(Answer.Status) + " " + Wrong(Answer.Body);
			}
			const FJsonDoc Text = FJsonDoc::parse(Answer.Body["result"].get<std::string>());
			return Text["subject"].get<std::string>() + "|" + Text["text"].get<std::string>();
		}
	};

	void Tests()
	{
		Run("email texts: those of a kind of record are offered on it, and filled in from it", []
		{
			const FTextWorld World;
			const FJsonDoc Texts = FTextWorld::Receivers(World.AsSal, World.Own)["texts"];
			CHECK_EQ(Texts.size(), 3U); // with the two Sales brings
			CHECK_EQ(Texts.at(2), FJsonDoc({{"id", World.Thanks}, {"name", "Thanks"}}));
			CHECK_EQ(World.Filled(World.AsSal, World.Own), "Order O-own|Dear Bob,\nsal \xE2\x80\xA6 {{");
			CHECK(Has(World.Filled(World.AsSal, World.Own, {}, World.Thanks + 1), "not there any more"));                    // one of another kind of record
			CHECK(Has(World.Filled(World.AsSal, World.Own, {}, World.Thanks + 2), "not there any more"));                    // one put away
			CHECK_EQ(On(World.AsSal, "mail.template", "read", {{"ids", {World.Thanks}}, {"fields", {"name"}}}).Status, 404); // the texts themselves are the Settings role's
		});

		Run("email texts: a letter shows nothing its writer may not see", []
		{
			const FTextWorld World;
			FTextWorld::Write("mail.template", World.Thanks, {{"subject", FValue()}, {"body", "{{t_margin}} {{partner_id.name}}"}});
			FTextWorld::Write("sale.order", World.Own, {{"t_margin", 2.5}});
			CHECK_EQ(World.Filled(World.AsSal, World.Own), "|\xE2\x80\xA6 Bob");
			CHECK(World.Filled(World.AsAdmin, World.Own).starts_with("|2.5 "));
			CHECK_EQ(World.Filled(World.AsNia, World.Own).substr(0, 3), "404");
		});

		Run("email texts: a letter is in the language of whom it goes to", []
		{
			const FTextWorld World;
			World.AddLanguage("fr", FValue(), "Cher {{partner_id.name}}");
			World.AddLanguage("fr_BE", "Commande {{name}}", "Bonjour {{partner_id.name}}");
			st_id Eve = 0;
			AsSystem([&](FEnv& Env)
			{
				Eve = Base::Create(Env["res.partner"], Env.Vals({{"name", "Eve"}, {"lang", "fr_BE"}})).Id();
				Env.Commit();
			});
			CHECK(Has(World.Filled(World.AsSal, World.Own), "Dear Bob"));
			CHECK_EQ(World.Filled(World.AsSal, World.Own, {World.Partner, Eve}), "Commande O-own|Bonjour Bob"); // the first who has a language
			FTextWorld::Write("res.partner", World.Partner, {{"lang", "fr_FR"}});
			CHECK_EQ(World.Filled(World.AsSal, World.Own), "Order O-own|Cher Bob");
			CHECK_EQ(World.Filled(World.AsSal, World.Own, {Eve}), "Commande O-own|Bonjour Bob");
			World.AddLanguage("nl_BE", FValue(), "Dag {{partner_id.name}}");
			World.AddLanguage("nl", FValue(), "Beste {{partner_id.name}}"); // whichever was written first
			FTextWorld::Write("res.partner", World.Partner, {{"lang", "nl_BE"}});
			CHECK_EQ(World.Filled(World.AsSal, World.Own), "Order O-own|Dag Bob");
			FTextWorld::Write("res.partner", World.Partner, {{"lang", "frx"}}); // not French with a country
			CHECK(Has(World.Filled(World.AsSal, World.Own), "Dear Bob"));
		});

		Run("email texts: one goes out by itself for one record, and not without a text or an address", []
		{
			const FTextWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = Env["sale.order"].Browse({World.Own});
				CHECK(!SendByItself(Order, World.Thanks + 1000, World.Partner, "bob@customer.example", ""));
				CHECK(!SendByItself(Order, World.Thanks, World.Partner, "bob", ""));
				const std::vector<st_id> Both{Base::Create(Env["tmail.duo"], Env.Vals({{"name", "one"}})).Id(), Base::Create(Env["tmail.duo"], Env.Vals({{"name", "two"}})).Id()};
				CHECK_ERROR("expected one record", SendByItself(Env["tmail.duo"].Browse(Both), World.Thanks, 0, "bob@customer.example", ""));
				for (const char* Broken : {"{", "[]", "1"}) // the buttons and the like an app gives
				{
					CHECK_ERROR("is no JSON object", SendByItself(Order, World.Thanks, World.Partner, "bob@customer.example", Broken));
				}
				CHECK(Base::Search(Env["mail.mail"], FDomain()).IsEmpty());
				CHECK(SendByItself(Order, World.Thanks, World.Partner, " bob@customer.example ", ""));
				const FRecordset Letter = Base::Search(Env["mail.mail"], FDomain());
				CHECK_EQ(Letter.Get("kind").AsStr(), "automatic");
				CHECK_EQ(Letter.Get("to_name").AsStr(), "Bob"); // the name kept here
			});
		});

		Run("email texts: one that goes out in somebody's name says nothing they may not read, and says why it did not go (800)", []
		{
			const FTextWorld World;
			FTextWorld::Write("mail.template", World.Thanks, {{"subject", "Order {{t_margin}}"}, {"body", "{{t_margin}} for {{partner_id.name}}"}});
			FTextWorld::Write("sale.order", World.Own, {{"t_margin", 2.5}});
			const auto Sent = [&](st_id Who, st_id Template, const char* Address)
			{
				std::string Why;
				InNameOf(Who, [&](FEnv& Env)
				{ Why = SendAsCaller(Env.Sudo()["sale.order"].Browse({World.Own}), Template, World.Partner, Address, ""); }); // the system's rights are not lent
				return Why;
			};
			CHECK_ERROR("you may not read it", Sent(World.Nia, World.Thanks, "bob@customer.example"));
			CHECK_EQ(Sent(World.Sal, World.Thanks + 1000, "bob@customer.example"), "This text is not there any more.");
			CHECK_EQ(Sent(World.Sal, World.Thanks + 1, "bob@customer.example"), "This text is not there any more."); // of another kind of record
			CHECK_EQ(Sent(World.Sal, World.Thanks, "bob"), "There is no email address to send it to.");
			CHECK_EQ(Sent(World.Sal, World.Thanks, "bob@customer.example"), "");
			CHECK_EQ(Sent(Administrator(), World.Thanks, "bob@customer.example"), "");
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Letters = Base::Search(Env["mail.mail"], FDomain().OrderBy("id"));
				CHECK_EQ(Letters.Num(), 2U);
				CHECK_EQ(Letters[0].Get("subject").AsStr(), "Order \xE2\x80\xA6");
				CHECK(Letters[0].Get("body").AsStr().starts_with("\xE2\x80\xA6 for Bob"));
				CHECK_EQ(Letters[1].Get("subject").AsStr(), "Order 2.5");
				for (int Nth = 2; Nth < 10; ++Nth)
				{
					CHECK(SendByItself(Env["sale.order"].Browse({World.Own}), World.Thanks, World.Partner, "bob@customer.example", ""));
				}
				Env.Commit();
			});
			CHECK(Has(Sent(World.Sal, World.Thanks, "bob@customer.example"), "Too many letters went to this address"));
			AsSystem([](FEnv& Env)
			{
				Env.SetSetting("mail_from", "");
				Env.Commit();
			});
			CHECK(Has(Sent(World.Sal, World.Thanks, "eve@customer.example"), "Email is not set up yet"));
		});

		Run("email texts: a note written in somebody's name reaches them too, and nobody who may not open the record (800)", []
		{
			const FTextWorld World;
			const std::vector<st_id> People{World.Sal, World.Nia, World.Sam};
			const size_t Before = FTextWorld::Inbox(World.AsSal).size(); // that the order is theirs
			InNameOf(World.Sal, [&](FEnv& Env)
			{ CHECK(NoteFor(Env["sale.order"].Browse({World.Own}), "Look at this", FValue::Ids(People)) > 0); });
			const FJsonDoc Entries = FTextWorld::Inbox(World.AsSal);
			CHECK_EQ(Entries.size(), Before + 1);
			CHECK(Entries.at(0).at("reason") == "mention" && Has(Entries.at(0).at("body").get<std::string>(), "Look at this"));
			CHECK_EQ(FTextWorld::Messages(World.AsSal, World.Own).at(0).at("kind"), "note");
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Told = Base::Search(Env["mail.notification"], FDomain{{"res_id", ST_EQ, World.Own}});
				CHECK(Told.Mapped("user_id").Contains(World.Sal) && !Told.Mapped("user_id").Contains(World.Nia));
			});
			InNameOf(World.Nia, [&](FEnv& Env)
			{ CHECK_ERROR("you may not read it", NoteFor(Env.Sudo()["sale.order"].Browse({World.Own}), "Mine too", FValue::Ids(People))); }); // the system's rights are not lent
			CHECK_EQ(FTextWorld::Say(World.AsSal, World.Own, "Mine", {}, "note").Status, 200);                                                // an ordinary one still tells its writer nothing
			CHECK_EQ(FTextWorld::Inbox(World.AsSal).size(), Before + 1);
		});

		Run("email texts: by themselves ten within two hours go to one mailbox, whatever stands behind a + in its address", []
		{
			const FTextWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = Env["sale.order"].Browse({World.Own});
				for (int Nth = 0; Nth < 10; ++Nth)
				{
					const std::string To = (Nth % 2) != 0 ? "eve@stranger.example" : "Eve+" + std::to_string(Nth) + "@stranger.example";
					CHECK(SendByItself(Order, World.Thanks, 0, Env.Hold(To), ""));
				}
				CHECK(!SendByItself(Order, World.Thanks, 0, "eve+more@stranger.example", ""));
				CHECK(!SendByItself(Order, World.Thanks, 0, "eve@stranger.example", ""));
				CHECK(SendByItself(Order, World.Thanks, 0, "evelyn@stranger.example", ""));
				CHECK(Base::Search(Env["mail.mail"], FDomain{{"to_name", ST_NE, FValue()}}).IsEmpty()); // an address alone has no name
				Env.Commit();
			});
			AsSystem([&](FEnv& Env)
			{
				for (const st_id One : Base::Search(Env["mail.mail"], FDomain()).Ids())
				{
					PutRaw("mail_mail", One, "create_date", FValue(Now().AddSeconds(-7201)));
				}
			});
			AsSystem([&](FEnv& Env)
			{ CHECK(SendByItself(Env["sale.order"].Browse({World.Own}), World.Thanks, 0, "eve@stranger.example", "")); });
		});

		Run("email texts: by themselves only thirty an hour go to addresses nobody here has written to", []
		{
			const FTextWorld World;
			World.SendToBob(); // somebody here has written to Bob
			const auto Sent = [&](const std::string& Address)
			{
				bool bSent = false;
				AsSystem([&](FEnv& Env)
				{
					bSent = SendByItself(Env["sale.order"].Browse({World.Own}), World.Thanks, 0, Env.Hold(Address), "");
					Env.Commit();
				});
				return bSent;
			};
			std::vector<st_id> ByThemselves;
			const auto Letters = [&]
			{
				AsSystem([&](FEnv& Env)
				{ ByThemselves = Base::Search(Env["mail.mail"], FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = "automatic"}}.OrderBy("id")).Ids(); });
				return ByThemselves.size();
			};
			for (int Nth = 0; Nth < 30; ++Nth)
			{
				CHECK(Sent("made-up" + std::to_string(Nth) + "@stranger.example"));
			}
			CHECK(!Sent("one-more@stranger.example") && Letters() == 30);
			CHECK(Sent("bob@customer.example") && Letters() == 31);
			PutRaw("mail_mail", ByThemselves.at(0), "create_date", FValue(Now().AddSeconds(-3601))); // an hour later one of them counts no more
			CHECK(Sent("one-more@stranger.example") && !Sent("yet-another@stranger.example"));
		});

		Run("email texts: there is no example of records its reader may not open, or of an app that is gone", []
		{
			const FTextWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Role = Env.Ref("base.group_system").Id();
				Base::Write(Env["res.users"].Browse({World.Nia}), Env.Vals({{"group_ids", FValue::Ids({Role})}}));
				Env.Commit();
			});
			const auto Example = [&](const Server::FHeaders& Who)
			{
				const FRemote Answer = On(Who, "mail.template", "read", {{"ids", {World.Thanks}}, {"fields", {"example"}}});
				CHECK_EQ(Answer.Status, 200);
				return Answer.Body["records"][0]["example"];
			};
			CHECK(Example(LogIn("nia", NiaPw)).is_null());
			CHECK(!Example(World.AsAdmin).is_null());
			PutRaw("mail_template", World.Thanks, "model", "gone.model");
			CHECK(Example(World.AsAdmin).is_null());
		});

		Run("email texts: only fields there are can be named, and the example reads as the latest record does", []
		{
			const FTextWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Thanks = Env["mail.template"].Browse({World.Thanks});
				const FRecordset Latest = Base::Search(Env["sale.order"], FDomain{}.OrderBy("id desc").Limit(1));
				CHECK(Thanks.Get("example").AsStr().starts_with("Order " + std::string(Latest.Get("name").AsStr()) + "\n\nDear "));
				Base::Write(Thanks, Env.Vals({{"subject", FValue()}}));
				CHECK(Thanks.Get("example").AsStr().starts_with(std::string(Base::DisplayName(Latest)) + "\n\nDear "));
				CHECK(Base::Search(Env["tmail.ticket"], FDomain()).IsEmpty());
				CHECK(Base::Create(Env["mail.template"], Env.Vals({{"name", "None yet"}, {"model", "tmail.ticket"}, {"body", "Hello"}})).Get("example").IsNull());
				const FRecordset Admin = Env.Ref("base.user_admin");
				CHECK(!Admin.Sudo().Get("password").AsStr().empty());
				CHECK(Base::Worded(Admin.Sudo(), "password").empty()); // also for the system, which fills letters that go by themselves
				CHECK(!Base::Worded(Admin.Sudo(), "login").empty());
				Env.Commit();
			});
			for (const char* Text : {"{{no_such}}", "{{}}", "{{partner_id.no_such}}", "{{user_id.password}}"})
			{
				for (const char* Field : {"subject", "body"})
				{
					CHECK_ERROR("names a field there is not", World.Write("mail.template", World.Thanks, {{Field, Text}}));
				}
				CHECK_ERROR("names a field there is not", World.AddLanguage("de", FValue(), Text));
				CHECK_ERROR("names a field there is not", World.AddLanguage("de", Text, "Hallo"));
			}
		});

		Run("email texts: a text that comes out longer than 1 MB is refused, however short it is written, and its example says so", []
		{
			const FTextWorld World;
			constexpr size_t Most = size_t{1} << 20U;
			AsSystem([&](FEnv& Env) { // every order's customer: whichever is the latest
				for (const FRecordset&& Order : Base::Search(Env["sale.order"], FDomain()))
				{
					Base::Write(Order.Related("partner_id"), Env.Vals({{"name", Env.Hold(std::string(1024, 'n'))}}));
				}
				Env.Commit();
			});
			std::string Naming;
			for (size_t Time = 0; Time < Most / 1024; ++Time)
			{
				Naming += "{{partner_id.name}}";
			}
			const auto Example = [&]
			{
				std::string Out;
				AsSystem([&](FEnv& Env)
				{ Out = std::string(Env["mail.template"].Browse({World.Thanks}).Get("example").AsStr()); });
				return Out;
			};
			FTextWorld::Write("mail.template", World.Thanks, {{"subject", "s"}, {"body", std::string_view(Naming)}});
			CHECK_EQ(World.Filled(World.AsSal, World.Own).size(), Most + 2);
			CHECK_EQ(Example().size(), Most + 3);
			for (const std::string& More : {Naming + "x", "x" + Naming})
			{
				FTextWorld::Write("mail.template", World.Thanks, {{"body", std::string_view(More)}});
				CHECK(Has(World.Filled(World.AsSal, World.Own), "This message is too long: 1 MB at the most."));
				CHECK(Example().starts_with("This message is too long: 1 MB at the most."));
				AsSystem([&](FEnv& Env) { // one that would go by itself does not
					CHECK(!SendByItself(Env["sale.order"].Browse({World.Own}), World.Thanks, World.Partner, "bob@customer.example", ""));
					CHECK(Base::Search(Env["mail.mail"], FDomain()).IsEmpty());
				});
			}
			FTextWorld::Write("mail.template", World.Thanks, {{"subject", std::string_view(Naming + "x")}, {"body", "x"}});
			CHECK(Example().starts_with("This message is too long: 1 MB at the most."));
			CHECK_ERROR("This message is too long", World.Write("mail.template", World.Thanks, {{"body", std::string_view(std::string(Most + 1, 'x'))}}));
		});

		Run("email texts: by themselves nothing goes out when the company has no address to send from", []
		{
			const FTextWorld World;
			AsSystem([](FEnv& Env)
			{
				Env.SetSetting("mail_from", "");
				Env.Commit();
			});
			AsSystem([&](FEnv& Env)
			{
				CHECK(!SendByItself(Env["sale.order"].Browse({World.Own}), World.Thanks, 0, "bob@customer.example", ""));
				CHECK(Base::Search(Env["mail.mail"], FDomain()).IsEmpty());
			});
		});
	}
} // namespace

extern const FArea AppsMailTextTests;
constinit const FArea AppsMailTextTests("email texts", {}, Tests);
