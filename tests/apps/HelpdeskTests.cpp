// The Help Desk: a letter that becomes a ticket and is thanked for, who is given it, the promises about time, the rating a
// customer gives without a login, silent tickets, and who sees what.
#include "worlds/LetterWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "base/models/ir_open_page.h"
#include "base/models/ir_wording.h"
#include "mail/MailIn.h"
#include "mail/wire/Mime.h"
#include "worlds/LoginWorld.h"
#include "worlds/OfTest.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <functional>

using namespace Strata;

namespace
{
	// What an app beneath the Help Desk does with a record made of a letter: it notes whose letter it was.
	constinit TOfTest<FStrings> GMadeOfLetters;
} // namespace

// Outside the unnamed namespace: clang counts the method its macro makes there as unused.
struct FLetterNoted : TModel<FLetterNoted>
{
	STRATA_MODEL_CLASS(FLetterNoted)
	static constexpr auto _inherit = "mail.alias.mixin";

	STRATA_METHOD("_message_made", NoteMade)
	void NoteMade_Implementation(FSuper Super, std::string_view Letter)
	{
		Super(Letter);
		GMadeOfLetters->push_back(Mail::FCame::From(Letter).Address);
	}
};

namespace
{
	using FValues = std::initializer_list<std::pair<std::string_view, FValue>>;

	constexpr TMethod<void()> CloseSilentTickets{"_cron_close_silent"};
	constexpr TMethod<void()> CheckTimePromises{"_cron_check_promises"};
	constexpr TMethod<void(std::string_view, std::string_view)> TakeRatingAnswer{"_open_answer"};

	// A company with email whose Help Desk has the team the app came with. `Sal` and `Sam` use the Help Desk.
	struct FDeskWorld : FInWorld
	{
		st_id Team = 0;
		FDeskWorld() noexcept(false)
			: FInWorld({"sale", "thide", "tmail", "tnoted", "helpdesk"})
		{
			GMadeOfLetters->clear();
			AsSystem([&](FEnv& Env)
			{
				Team = Env.Ref("helpdesk.helpdesk_team1").Id();
				const st_id Role = Env.Ref("helpdesk.group_helpdesk_user").Id();
				Base::Write(Env["res.users"].Browse({Sal, Sam}), Env.Vals({{"group_ids", FValue::Ids(&Role, 1, ST_IDS_ADD)}}));
				Base::Write(Env["helpdesk.team"].Browse({Team}), Env.Vals({{"alias_name", "support@house.example"}, {"resource_calendar_id", FValue()}}));
				Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("web.base.url", "https://erp.example.com");
				Env.Commit();
			});
		}
		FDeskWorld(const FDeskWorld&) = delete;
		FDeskWorld& operator=(const FDeskWorld&) = delete;
		FDeskWorld(FDeskWorld&&) = delete;
		FDeskWorld& operator=(FDeskWorld&&) = delete;
		~FDeskWorld() = default;
		static st_id Stage(const char* Name)
		{
			st_id Out = 0;
			AsSystem([&](FEnv& Env)
			{ Out = Env.Ref(std::string("helpdesk.stage_") + Name).Id(); });
			return Out;
		}
		static st_id Make(const char* Model, FValues Values)
		{
			st_id Out = 0;
			AsSystem([&](FEnv& Env)
			{
				Out = Base::Create(Env[Model], Env.Vals(Values)).Id();
				Env.Commit();
			});
			return Out;
		}
		st_id Ticket(FValues More = {}) const
		{
			st_id Out = 0;
			AsSystem([&](FEnv& Env)
			{
				FVals Vals = Env.Vals(More);
				Vals.Set("name", "It does not work");
				if (!Vals.Has("team_id"))
				{
					Vals.Set("team_id", FValue::Ref(Team));
				}
				Out = Base::Create(Env["helpdesk.ticket"], Vals).Id();
				Env.Commit();
			});
			return Out;
		}
		static void Move(st_id TicketId, const char* To)
		{
			Write("helpdesk.ticket", TicketId, {{"stage_id", FValue::Ref(Stage(To))}});
		}
		static std::string Of(const char* Model, st_id Id, const char* Field)
		{
			std::string Out;
			AsSystem([&](FEnv& Env)
			{ Out = Base::Worded(Env[Model].Browse({Id}), Field); });
			return Out;
		}
		static st_id Link(const char* Model, st_id Id, const char* Field)
		{
			st_id Out = 0;
			AsSystem([&](FEnv& Env)
			{ Out = Env[Model].Browse({Id}).Related(Field).Id(); });
			return Out;
		}
		static std::string Of(st_id TicketId, const char* Field)
		{
			return Of("helpdesk.ticket", TicketId, Field);
		}
		static st_id Latest(const char* Model = "helpdesk.ticket")
		{
			st_id Out = 0;
			AsSystem([&](FEnv& Env)
			{ Out = Base::Search(Env[Model], FDomain().OrderBy("id desc").Limit(1)).Id(); });
			return Out;
		}
		// What left for customers since the last time this was asked.
		std::vector<Mail::Wire::FLetter> Sent()
		{
			Deliver();
			std::vector<Mail::Wire::FLetter> Out;
			const auto All = Office.Taken();
			for (; Seen < All.size(); ++Seen)
			{
				Out.push_back(All.at(Seen).Letter());
			}
			return Out;
		}
		size_t Seen = 0;
	};

	// How long before now, in hours, as a moment.
	FDatetimeValue Ago(double Hours) noexcept
	{
		return Now().AddSeconds(-3600 * Hours);
	}
} // namespace

STRATA_STATIC_APP(AppTnoted, "tnoted", "1.0", "mail")
{
	App.Register<FLetterNoted>();
}

namespace
{
	void LetterTests()
	{
		Run("helpdesk: a letter to a team's address is a ticket, and its writer is thanked once, in an answer to it", []
		{
			FDeskWorld World;
			World.Comes(FDeskWorld::Letter("Dora <Dora@outside.example>", "The printer smokes", "Please help", "support@house.example"));
			const st_id Ticket = FDeskWorld::Latest();
			CHECK_EQ(World.Of(Ticket, "name"), "The printer smokes");
			CHECK_EQ(World.Of(Ticket, "team_id"), "Customer Care");
			CHECK_EQ(World.Of(Ticket, "stage_id"), "New");
			CHECK_EQ(World.Of(Ticket, "partner_name") + "|" + World.Of(Ticket, "partner_email") + "|" + World.Of(Ticket, "partner_id"), "Dora|dora@outside.example|");
			const std::string Number = FDeskWorld::Of(Ticket, "ticket_ref");
			CHECK_EQ(Number, "00001");
			const auto Sent = World.Sent();
			CHECK_EQ(Sent.size(), 1U);
			CHECK(Sent.at(0).To.at(0).Address == "dora@outside.example" && Sent.at(0).From.Address == House);
			CHECK_EQ(Sent.at(0).Subject, "We got your request (#00001)");
			CHECK(Sent.at(0).To.at(0).Name.empty() && !Has(Sent.at(0).Text + Sent.at(0).Html, "Dora") && !Has(Sent.at(0).Text + Sent.at(0).Html, "smokes")); // nothing a stranger wrote goes back in our name (497)
			CHECK(Has(Sent.at(0).Text, "Its number is 00001.") && Has(Sent.at(0).Text, "Customer Care"));
			CHECK(Sent.at(0).bAutomatic);
			CHECK(Sent.at(0).References.size() == 1 && Has(Sent.at(0).References.at(0), "@outside.example"));
			CHECK_EQ(*GMadeOfLetters, FStrings{"dora@outside.example"}); // whatever else is done with a new record still is
			// Her answer to it goes on the same ticket, and is not thanked for.
			auto Answer = FDeskWorld::Letter("dora@outside.example", "Re: The printer smokes", "It burns now");
			Answer.References = {Sent.at(0).MessageId};
			World.Comes(Answer);
			CHECK_EQ(World.Latest(), Ticket);
			CHECK(World.Sent().empty());
			AsSystem([&](FEnv& Env)
			{
				std::string Said;
				for (const FRecordset&& One : Base::Search(Env["helpdesk.ticket.message"], FDomain{{.Field = "res_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Ticket)}, {.Field = "kind", .OperatorCode = ST_EQ, .Value = "comment"}}.OrderBy("id")))
				{
					Said += std::string(One.Get("body").AsStr()).substr(0, 11) + "|";
				}
				CHECK_EQ(Said, "Please help|Hello,\n\nWe |It burns no|");
			});
		});

		Run("helpdesk: a machine is never thanked, a known customer is, in their language", []
		{
			FDeskWorld World;
			auto FromMachine = FDeskWorld::Letter("robot@outside.example", "Away", "I am away", "support@house.example");
			FromMachine.bAutomatic = true;
			World.Comes(FromMachine);
			CHECK_EQ(World.Of(World.Latest(), "name"), "Away");
			CHECK(World.Sent().empty());
			FDeskWorld::Make("mail.template.other", {{"template_id", FValue::Ref(FDeskWorld::Link("helpdesk.stage", FDeskWorld::Stage("new"), "template_id"))}, {"lang", "fr"}, {"subject", "Merci"}, {"body", "Bonjour"}});
			FDeskWorld::Write("res.partner", World.Partner, {{"lang", "fr"}});
			World.Comes(FDeskWorld::Letter("bob@customer.example", "A question", "Why?", "support@house.example"));
			CHECK_EQ(World.Of(World.Latest(), "partner_id") + "|" + World.Of(World.Latest(), "partner_name") + "|" + World.Of(World.Latest(), "partner_email"), "Bob|Bob|bob@customer.example");
			const auto Sent = World.Sent();
			CHECK(Sent.size() == 1 && Sent.at(0).Subject == "Merci" && Sent.at(0).Text == "Bonjour");
			// One somebody makes by hand is thanked for as well, when there is an address.
			World.Ticket({{"partner_id", FValue::Ref(World.Partner)}});
			CHECK_EQ(World.Sent().size(), 1U);
			World.Ticket();
			World.Ticket({{"partner_email", "not an address"}});
			CHECK(World.Sent().empty());
		});

		Run("helpdesk: tickets of an import write to nobody, neither when they are made nor when they change their stage", []
		{
			FDeskWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FContextScope Quietly = Env.WithContext({{"import_file", true}, {"tracking_disable", true}});
				const FRecordset Old = Base::Create(Env["helpdesk.ticket"], Env.Vals({{"name", "Of last year"}, {"partner_id", FValue::Ref(World.Partner)}}));
				Base::Write(Old, Env.Vals({{"stage_id", FValue::Ref(Env.Ref("helpdesk.stage_solved").Id())}}));
				CHECK(!Old.Related("stage_id").Related("template_id").IsEmpty()); // somebody would have been told
			});
			CHECK(World.Sent().empty());
		});

		Run("helpdesk: of the contacts with a writer's address, a ticket takes one of its own company's, never another's", []
		{
			FDeskWorld World;
			const st_id Elsewhere = FDeskWorld::Make("res.company", {{"name", "Elsewhere"}, {"currency_id", FValue::Ref(FDeskWorld::Link("res.company", World.Company, "currency_id"))}});
			FDeskWorld::Write("res.partner", World.Partner, {{"company_ids", FValue::Ids(std::vector<st_id>{Elsewhere})}});
			World.Comes(FDeskWorld::Letter("bob@customer.example", "Only theirs", "Why?", "support@house.example"));
			CHECK_EQ(World.Of(World.Latest(), "name"), "Only theirs");
			CHECK_EQ(World.Of(World.Latest(), "partner_id") + "|" + World.Of(World.Latest(), "partner_email"), "|bob@customer.example");
			FDeskWorld::Make("res.partner", {{"name", "Bob Here"}, {"email", "bob@customer.example"}, {"company_ids", FValue::Ids(std::vector<st_id>{World.Company})}});
			World.Comes(FDeskWorld::Letter("bob@customer.example", "Ours", "Why?", "support@house.example"));
			CHECK_EQ(World.Of(World.Latest(), "name") + "|" + World.Of(World.Latest(), "partner_id"), "Ours|Bob Here");
		});

		Run("helpdesk: that the letter a ticket sent came back is seen among the letters", []
		{
			FDeskWorld World;
			World.Ticket({{"partner_email", "dora@outside.example"}});
			const auto Sent = World.Sent();
			CHECK_EQ(World.Letters(), FStrings{"sent 1 "});
			World.Box.Put("From: MAILER-DAEMON@outside.example\r\nTo: mail@house.example\r\nSubject: Undelivered\r\nMessage-ID: <back@outside.example>\r\nReturn-Path: <>\r\nContent-Type: multipart/report; boundary=b\r\n\r\n--b\r\nContent-Type: text/plain\r\n\r\nNo such person here.\r\n--b\r\nContent-Type: message/rfc822\r\n\r\nMessage-ID: " + Sent.at(0).MessageId + "\r\nSubject: x\r\n\r\nHello\r\n--b--\r\n");
			FDeskWorld::Fetch();
			CHECK_EQ(World.Letters(), FStrings{"sent 1 "}); // what our own mail server said of it stays
			AsSystem([](FEnv& Env)
			{ CHECK(Base::Search(Env["mail.mail"], FDomain()).Get("came_back").AsBool()); });
			AsSystem([](FEnv& Env)
			{ CHECK_EQ(Base::SearchCount(Env["mail.notification"], FDomain{{"user_id", ST_EQ, FValue::Ref(1)}}), 0); }); // nobody wrote it, and the system reads no inbox
		});

		Run("helpdesk: a letter somebody sorts becomes a ticket only for one who may make tickets, and is thanked for", []
		{
			FDeskWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Sorter = Env.Ref("mail.group_mail_sorter").Id();
				Base::Write(Env["res.users"].Browse({World.Sal, World.Nia}), Env.Vals({{"group_ids", FValue::Ids(&Sorter, 1, ST_IDS_ADD)}}));
				Env.Commit();
			});
			World.Comes(FDeskWorld::Letter("bob@customer.example", "A question", "Why?"));
			const st_id Letter = FDeskWorld::Latest("mail.received");
			FDeskWorld::Write("mail.received", Letter, {{"new_kind", "helpdesk.ticket"}});
			CHECK(World.Call(LogIn("nia", NiaPw), "mail.received", {Letter}, "action_make").Status >= 400);
			CHECK_EQ(World.Latest(), 0);
			CHECK(World.Sent().empty());
			CHECK_EQ(World.Call(LogIn("sal", SalPw), "mail.received", {Letter}, "action_make").Status, 200);
			CHECK_EQ(World.Of(World.Latest(), "name"), "A question");
			const auto Sent = World.Sent();
			CHECK(Sent.size() == 1 && Sent.at(0).To.at(0).Address == "bob@customer.example" && Has(Sent.at(0).Text, "Its number is"));
			// A machine's letter made into a ticket by hand is not answered either (F52).
			auto FromMachine = FDeskWorld::Letter("bob@customer.example", "Away", "I am away"); // a known address: a stranger's is ignored
			FromMachine.bAutomatic = true;
			World.Comes(FromMachine);
			const st_id Machines = FDeskWorld::Latest("mail.received");
			FDeskWorld::Write("mail.received", Machines, {{"new_kind", "helpdesk.ticket"}});
			CHECK_EQ(World.Call(LogIn("sal", SalPw), "mail.received", {Machines}, "action_make").Status, 200);
			CHECK_EQ(World.Of(World.Latest(), "name"), "Away");
			CHECK(World.Sent().empty()); // what was sent before was taken above
		});

		Run("helpdesk: one address gets ten letters in two hours at the most, should two machines write to each other", []
		{
			FDeskWorld World;
			for (int Count = 0; Count < 12; ++Count)
			{
				World.Ticket({{"partner_email", "loop@outside.example"}});
			}
			World.Ticket({{"partner_email", "other@outside.example"}});
			CHECK_EQ(World.Sent().size(), 11U);
			CHECK_EQ(World.Of(World.Latest(), "ticket_ref"), "00013");
		});

		Run("helpdesk: without an address to send from, tickets are made and nobody is written to", []
		{
			FDeskWorld const World;
			AsSystem([](FEnv& Env)
			{
				Env.SetSetting("mail_from", "");
				Env.Commit();
			});
			World.Ticket({{"partner_email", "dora@outside.example"}});
			CHECK(World.Letters().empty());
		});

		Run("helpdesk: a team's address is kept with it: changed, taken away, and gone with the team", []
		{
			FDeskWorld const World;
			const auto Addresses = []
			{
				std::string Out;
				AsSystem([&](FEnv& Env)
				{
					for (const FRecordset&& One : Base::Search(Env["mail.alias"], FDomain().OrderBy("id")))
					{
						Out += std::string(One.Get("alias_name").AsStr()) + " " + std::string(One.Get("alias_defaults").AsStr()) + " " + std::string(One.Related("company_id").Get("name").AsStr()) + "|";
					}
				});
				return Out;
			};
			const std::string Ends = " {\"team_id\": " + std::to_string(World.Team) + "} My Company|";
			CHECK_EQ(Addresses(), "support@house.example" + Ends);
			FDeskWorld::Write("helpdesk.team", World.Team, {{"alias_name", " help@house.example "}});
			CHECK_EQ(Addresses(), "help@house.example" + Ends);
			// Changed among the addresses themselves it stays so, whatever else is changed on the team.
			FDeskWorld::Write("mail.alias", FDeskWorld::Link("helpdesk.team", World.Team, "alias_id"), {{"alias_name", "aid@house.example"}});
			FDeskWorld::Write("helpdesk.team", World.Team, {{"use_rating", true}});
			CHECK_EQ(Addresses(), "aid@house.example" + Ends);
			FDeskWorld::Write("helpdesk.team", World.Team, {{"name", "Care"}, {"alias_name", FValue()}});
			CHECK_EQ(Addresses(), "");
			const st_id Other = FDeskWorld::Make("helpdesk.team", {{"name", "Second"}, {"alias_name", "second@house.example"}});
			// A link to an address that was made for something else changes nothing of that one.
			const std::string Second = "second@house.example {\"team_id\": " + std::to_string(Other) + "} My Company|";
			const st_id Strange = FDeskWorld::Make("mail.alias", {{"alias_name", "strange@house.example"}, {"alias_model", "helpdesk.ticket"}, {"company_id", FValue::Ref(World.Company)}});
			FDeskWorld::Write("helpdesk.team", World.Team, {{"alias_id", FValue::Ref(Strange)}, {"alias_name", FValue()}});
			CHECK_EQ(Addresses(), Second + "strange@house.example  My Company|");
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Env["mail.alias"].Browse({Strange}));
				Env.Commit();
			});
			CHECK_EQ(Addresses(), Second);
			const st_id Elsewhere = FDeskWorld::Make("res.company", {{"name", "Elsewhere"}, {"currency_id", FValue::Ref(FDeskWorld::Link("res.company", World.Company, "currency_id"))}});
			FDeskWorld::Write("helpdesk.team", Other, {{"company_id", FValue::Ref(Elsewhere)}});
			CHECK(Has(Addresses(), "second@house.example") && Has(Addresses(), "Elsewhere"));
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Env["helpdesk.team"].Browse({Other}).Related("stage_ids").Num(), 5U);
				Base::Unlink(Env["helpdesk.team"].Browse({Other}));
				Env.Commit();
			});
			CHECK_EQ(Addresses(), "");
		});
	}

	void ChangeTests()
	{
		Run("helpdesk: a change that has nothing to do with it leaves a ticket's customer, times and letters alone", []
		{
			FDeskWorld World;
			const st_id Ticket = World.Ticket({{"partner_id", FValue::Ref(World.Partner)}});
			CHECK_EQ(World.Sent().size(), 1U);
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"partner_name", "Bob at home"}, {"partner_email", "home@customer.example"}, {"date_last_stage_update", Ago(48)}});
			const std::string Came = FDeskWorld::Of(Ticket, "date_last_stage_update");
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"priority", "2"}});
			CHECK_EQ(World.Of(Ticket, "partner_name") + "|" + World.Of(Ticket, "partner_email"), "Bob at home|home@customer.example");
			CHECK_EQ(World.Of(Ticket, "date_last_stage_update"), Came);
			CHECK(World.Sent().empty()); // it came into its stage long ago
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"user_id", FValue::Ref(World.Sal)}});
			CHECK(!World.Of(Ticket, "assign_date").empty());
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"assign_date", Ago(30)}});
			const std::string Given = FDeskWorld::Of(Ticket, "assign_date");
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"user_id", FValue::Ref(World.Sam)}});
			CHECK_EQ(World.Of(Ticket, "assign_date"), Given); // the first time counts
			FDeskWorld::Move(Ticket, "in_progress");
			CHECK(World.Of(Ticket, "date_last_stage_update") != Came);
			// Another customer is another name and another address.
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"partner_id", FValue::Ref(FDeskWorld::Make("res.partner", {{"name", "Carl"}, {"email", "carl@customer.example"}}))}});
			CHECK_EQ(World.Of(Ticket, "partner_name") + "|" + World.Of(Ticket, "partner_email"), "Carl|carl@customer.example");
			// No customer any more: the name and the address stay, to write to.
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"partner_id", FValue()}});
			CHECK_EQ(World.Of(Ticket, "partner_name") + "|" + World.Of(Ticket, "partner_email") + "|" + World.Of(Ticket, "partner_id"), "Carl|carl@customer.example|");
		});

		Run("helpdesk: a new team has the stages the app came with, those that are still there", []
		{
			FDeskWorld const World;
			AsSystem([](FEnv& Env)
			{
				Base::Unlink(Env.Ref("helpdesk.stage_on_hold"));
				Env.Commit();
			});
			const st_id Made = FDeskWorld::Make("helpdesk.team", {{"name", "Late"}});
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Env["helpdesk.team"].Browse({Made}).Related("stage_ids").Num(), 4U); });
		});
	}

	void AssignTests()
	{
		Run("helpdesk: new tickets go to whoever has the fewest, open ones or ever, and nobody else's is taken away", []
		{
			FDeskWorld const World;
			const auto Whose = [](st_id Ticket)
			{ return FDeskWorld::Of(Ticket, "user_id"); };
			CHECK_EQ(Whose(World.Ticket()), ""); // a team hands out only when told to
			FDeskWorld::Write("helpdesk.team", World.Team, {{"auto_assignment", true}, {"member_ids", FValue::Ids({World.Sal, World.Sam, World.Nia})}});
			const st_id First = World.Ticket();
			const st_id Second = World.Ticket();
			CHECK_EQ(Whose(First) + Whose(Second), "salsam"); // nia does not use the Help Desk
			FDeskWorld::Move(Second, "solved");
			CHECK_EQ(Whose(World.Ticket()), "sam"); // sam has none open
			FDeskWorld::Write("helpdesk.team", World.Team, {{"assign_method", "randomly"}});
			CHECK_EQ(Whose(World.Ticket()), "sal"); // sam had two, sal one
			CHECK_EQ(Whose(World.Ticket({{"user_id", FValue::Ref(World.Sam)}})), "sam");
			FDeskWorld::Write("res.users", World.Sal, {{"active", false}});
			CHECK_EQ(Whose(World.Ticket()), "sam");
			// One that is closed already is given to nobody, and one whose person was taken off stays free no longer than that.
			CHECK_EQ(Whose(World.Ticket({{"stage_id", FValue::Ref(World.Stage("cancelled"))}})), "");
			FDeskWorld::Write("res.users", World.Sal, {{"active", true}});
			FDeskWorld::Write("helpdesk.team", World.Team, {{"member_ids", FValue::Ids(std::vector<st_id>())}});
			CHECK_EQ(Whose(World.Ticket()), "Administrator"); // without members: everybody who uses the Help Desk, its administrators as well
		});

		Run("helpdesk: by tag, tickets go to those who take the tag, also when it is given later", []
		{
			FDeskWorld World;
			const st_id Printers = FDeskWorld::Make("helpdesk.tag", {{"name", "Printers"}});
			const st_id Doors = FDeskWorld::Make("helpdesk.tag", {{"name", "Doors"}});
			FDeskWorld::Make("helpdesk.tag.assignment", {{"team_id", FValue::Ref(World.Team)}, {"tag_id", FValue::Ref(Printers)}, {"user_ids", FValue::Ids({World.Sam})}});
			FDeskWorld::Write("helpdesk.team", World.Team, {{"auto_assignment", true}, {"assign_method", "tags"}, {"member_ids", FValue::Ids({World.Sal})}});
			const st_id Ticket = World.Ticket({{"tag_ids", FValue::Ids({Doors})}});
			CHECK_EQ(World.Of(Ticket, "user_id"), "");
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"tag_ids", FValue::Ids({Doors, Printers})}});
			CHECK_EQ(World.Of(Ticket, "user_id"), "sam");
			AsSystem([&](FEnv& Env)
			{ CHECK_ERROR("This tag is there already", Base::Create(Env["helpdesk.tag.assignment"], Env.Vals({{"team_id", FValue::Ref(World.Team)}, {"tag_id", FValue::Ref(Printers)}}))); });
		});

		Run("helpdesk: what a ticket took is counted in the team's hours, and an answer only once it is sent", []
		{
			FDeskWorld World;
			const st_id Ticket = World.Ticket({{"opened_on", Ago(5)}, {"partner_id", FValue::Ref(World.Partner)}});
			const auto Hours = [&](const char* Field)
			{
				double Out = 0;
				AsSystem([&](FEnv& Env)
				{ Out = Env["helpdesk.ticket"].Browse({Ticket}).Get(Field).AsFloat(); });
				return static_cast<double>(std::lround(Out * 10)) / 10.0;
			};
			CHECK_EQ(World.Of(Ticket, "assign_date"), "");
			CHECK_EQ(World.Call(World.AsSal, "helpdesk.ticket", {Ticket}, "assign_to_me").Status, 200);
			CHECK_EQ(World.Of(Ticket, "user_id"), "sal");
			CHECK_EQ(Hours("assign_hours"), 5.0);
			const std::string Assigned = FDeskWorld::Of(Ticket, "assign_date");
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"user_id", FValue::Ref(World.Sam)}});
			CHECK_EQ(World.Of(Ticket, "assign_date"), Assigned); // the first time counts
			FDeskWorld::Call(World.AsSal, "helpdesk.ticket", {Ticket}, "message_send", {FJsonDoc{{"body", "Who takes this?"}, {"kind", "note"}}.dump()});
			CHECK_EQ(World.Of(Ticket, "first_response_date"), "");
			const FJsonDoc ToBob{{"body", "Have you tried turning it off?"}, {"partners", {World.Partner}}};
			CHECK_EQ(World.Call(World.AsSal, "helpdesk.ticket", {Ticket}, "message_send", {ToBob.dump()}).Status, 200);
			CHECK_EQ(Hours("first_response_hours"), 5.0);
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"first_response_hours", 1.0}});
			FDeskWorld::Call(World.AsSal, "helpdesk.ticket", {Ticket}, "message_send", {ToBob.dump()});
			CHECK_EQ(Hours("first_response_hours"), 1.0); // the first answer is the first
			FDeskWorld::Move(Ticket, "solved");
			CHECK_EQ(Hours("close_hours"), 5.0);
			const std::string Closed = FDeskWorld::Of(Ticket, "close_date");
			CHECK(!Closed.empty());
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"close_hours", 2.0}});
			FDeskWorld::Move(Ticket, "cancelled"); // closed it was
			CHECK_EQ(Hours("close_hours"), 2.0);
			FDeskWorld::Move(Ticket, "in_progress");
			CHECK_EQ(World.Of(Ticket, "close_date"), "");
			CHECK_EQ(Hours("close_hours"), 0.0);
		});

		Run("helpdesk: in another team a ticket keeps a stage that team has, and starts anew otherwise", []
		{
			FDeskWorld const World;
			const st_id Alike = FDeskWorld::Make("helpdesk.team", {{"name", "Alike"}});
			const st_id Bare = FDeskWorld::Make("helpdesk.team", {{"name", "Bare"}, {"stage_ids", FValue::Ids({FDeskWorld::Stage("on_hold"), FDeskWorld::Stage("solved")})}});
			const st_id Ticket = World.Ticket();
			FDeskWorld::Move(Ticket, "in_progress");
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"team_id", FValue::Ref(Alike)}});
			CHECK_EQ(World.Of(Ticket, "stage_id"), "In Progress");
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"team_id", FValue::Ref(Bare)}});
			CHECK_EQ(World.Of(Ticket, "stage_id"), "On Hold");
			// Put into a stage its team does not have it stays there, with the team or later, until it changes team again.
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"team_id", FValue::Ref(World.Team)}});
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"team_id", FValue::Ref(Bare)}, {"stage_id", FValue::Ref(FDeskWorld::Stage("in_progress"))}});
			CHECK_EQ(World.Of(Ticket, "stage_id"), "In Progress");
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"name", "Still broken"}});
			CHECK_EQ(World.Of(Ticket, "stage_id"), "In Progress");
			const st_id Nothing = FDeskWorld::Make("helpdesk.team", {{"name", "Nothing"}, {"stage_ids", FValue::Ids(std::vector<st_id>())}});
			CHECK_EQ(World.Of(World.Ticket({{"team_id", FValue::Ref(Nothing)}}), "stage_id"), "");
		});
	}

	// How a ticket stands with each promise: "promise status", the first made first, and altogether.
	std::string Stands(st_id Ticket)
	{
		std::string Out;
		AsSystem([&](FEnv& Env)
		{
			CheckTimePromises(Env["helpdesk.sla.status"]);
			for (const FRecordset&& One : Base::Search(Env["helpdesk.sla.status"], FDomain{{.Field = "ticket_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Ticket)}}.OrderBy("id")))
			{
				Out += std::string(One.Related("sla_id").Get("name").AsStr()) + " " + std::string(One.Get("status").AsStr()) + ", ";
			}
			Out += Env["helpdesk.ticket"].Browse({Ticket}).Get("sla_state").AsStr();
			Env.Commit();
		});
		return Out;
	}
	// A promise of the world's team that a ticket reaches the stage within so many hours.
	st_id MakePromise(const FDeskWorld& World, const char* Name, st_id Stage, double Hours, FValues More = {})
	{
		const st_id Made = FDeskWorld::Make("helpdesk.sla", {{"name", Name}, {"team_id", FValue::Ref(World.Team)}, {"stage_id", FValue::Ref(Stage)}, {"time", Hours}});
		FDeskWorld::Write("helpdesk.sla", Made, More);
		return Made;
	}

	void PromiseTests()
	{
		Run("helpdesk: a promise is for the tickets it names, kept in time and broken after it", []
		{
			FDeskWorld const World;
			FDeskWorld::Write("helpdesk.team", World.Team, {{"use_sla", true}});
			const st_id Tag = FDeskWorld::Make("helpdesk.tag", {{"name", "Printers"}});
			const st_id Urgent = FDeskWorld::Make("helpdesk.sla", {{"name", "Urgent"}, {"team_id", FValue::Ref(World.Team)}, {"priority", "3"}, {"stage_id", FValue::Ref(FDeskWorld::Stage("solved"))}, {"time", 4.0}});
			FDeskWorld::Make("helpdesk.sla", {{"name", "Printers"}, {"team_id", FValue::Ref(World.Team)}, {"tag_ids", FValue::Ids({Tag})}, {"stage_id", FValue::Ref(FDeskWorld::Stage("in_progress"))}, {"time", 2.0}});
			FDeskWorld::Make("helpdesk.sla", {{"name", "Bob"}, {"team_id", FValue::Ref(World.Team)}, {"partner_ids", FValue::Ids({World.Partner})}, {"stage_id", FValue::Ref(FDeskWorld::Stage("solved"))}, {"time", 8.0}});
			CHECK_EQ(Stands(World.Ticket()), "");
			const st_id Ticket = World.Ticket({{"opened_on", Ago(3)}, {"priority", "3"}});
			CHECK_EQ(Stands(Ticket), "Urgent ongoing, ongoing");
			CHECK(World.Of(Ticket, "sla_deadline") == World.Of("helpdesk.sla.status", World.Latest("helpdesk.sla.status"), "deadline") && !World.Of(Ticket, "sla_deadline").empty());
			FDeskWorld::Move(Ticket, "cancelled"); // beyond the stage promised
			CHECK_EQ(Stands(Ticket), "Urgent reached, reached");
			CHECK_EQ(World.Of(Ticket, "sla_deadline"), "");
			FDeskWorld::Move(Ticket, "new"); // opened again: it is not kept yet after all
			CHECK_EQ(Stands(Ticket), "Urgent ongoing, ongoing");
			// Less pressing it is under another promise, or none.
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"priority", "0"}});
			CHECK_EQ(Stands(Ticket), "");
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"tag_ids", FValue::Ids({Tag})}, {"partner_id", FValue::Ref(World.Partner)}});
			CHECK_EQ(Stands(Ticket), "Bob ongoing, Printers failed, failed"); // two hours were promised and three had passed
			FDeskWorld::Move(Ticket, "solved");
			CHECK_EQ(Stands(Ticket), "Bob reached, Printers failed, failed"); // broken stays broken
			// The time passes while nothing is done.
			const st_id Waits = World.Ticket({{"opened_on", Ago(3)}, {"priority", "3"}});
			CHECK_EQ(Stands(Waits), "Urgent ongoing, ongoing");
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Base::Search(Env["helpdesk.sla.status"], FDomain{{.Field = "ticket_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Waits)}}), Env.Vals({{"deadline", Ago(1)}}));
				Base::Write(Env["helpdesk.ticket"].Browse({Waits}), Env.Vals({{"opened_on", Ago(5)}}));
				Env.Commit();
			});
			CHECK_EQ(Stands(Waits), "Urgent failed, failed");
			// A promise that is put away is not made to new tickets, and nothing is promised by a team that does not.
			FDeskWorld::Write("helpdesk.sla", Urgent, {{"active", false}});
			CHECK_EQ(Stands(World.Ticket({{"priority", "3"}})), "");
			FDeskWorld::Write("helpdesk.sla", Urgent, {{"active", true}});
			FDeskWorld::Write("helpdesk.team", World.Team, {{"use_sla", false}});
			CHECK_EQ(Stands(World.Ticket({{"priority", "3"}})), "");
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Policy = Env["helpdesk.sla"].Browse({Urgent});
				for (const double Wrong : {0.0, 87600.5, 1e300})
				{
					CHECK_ERROR("leaves some time", Env.Atomic([&]
					{ Base::Write(Policy, Env.Vals({{"time", Wrong}})); }));
				}
				Base::Write(Policy, Env.Vals({{"time", 87600.0}}));
			});
		});

		Run("helpdesk: a promise that is settled stays as it is, and one that is open goes when it is not for the ticket any more", []
		{
			FDeskWorld const World;
			FDeskWorld::Write("helpdesk.team", World.Team, {{"use_sla", true}});
			const st_id Start = MakePromise(World, "Began", FDeskWorld::Stage("in_progress"), 8);
			const st_id End = MakePromise(World, "Ended", FDeskWorld::Stage("solved"), 4);
			const st_id Ticket = World.Ticket({{"opened_on", Ago(1)}});
			FDeskWorld::Move(Ticket, "in_progress");
			CHECK_EQ(Stands(Ticket), "Began reached, Ended ongoing, ongoing");
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"opened_on", Ago(30)}});
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"user_id", FValue::Ref(World.Sam)}});
			CHECK_EQ(Stands(Ticket), "Began reached, Ended failed, failed"); // kept in time is kept, however long ago it is
			// Broken stays broken, and shows until when it was to be kept.
			const std::string Until = FDeskWorld::Of("helpdesk.sla.status", FDeskWorld::Latest("helpdesk.sla.status"), "deadline");
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"opened_on", Ago(2)}});
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"user_id", FValue::Ref(World.Sal)}});
			CHECK_EQ(Stands(Ticket), "Began reached, Ended failed, failed");
			CHECK_EQ(World.Of("helpdesk.sla.status", World.Latest("helpdesk.sla.status"), "deadline"), Until);
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"priority", "1"}});
			CHECK_EQ(Stands(Ticket), "Began reached, Ended failed, failed"); // neither is for this priority
			// One that is open goes: with the promise put away, and with the team.
			const st_id Second = World.Ticket();
			const st_id Third = World.Ticket();
			const st_id Other = FDeskWorld::Make("helpdesk.team", {{"name", "Other"}, {"use_sla", true}});
			FDeskWorld::Write("helpdesk.ticket", Second, {{"team_id", FValue::Ref(Other)}});
			CHECK_EQ(Stands(Second), "");
			FDeskWorld::Write("helpdesk.sla", Start, {{"active", false}});
			FDeskWorld::Write("helpdesk.ticket", Third, {{"user_id", FValue::Ref(World.Sal)}});
			CHECK_EQ(Stands(Third), "Ended ongoing, ongoing");
			FDeskWorld::Write("helpdesk.sla", End, {{"active", false}});
			FDeskWorld::Write("helpdesk.ticket", Third, {{"user_id", FValue::Ref(World.Sam)}});
			CHECK_EQ(Stands(Third), "");
		});

		Run("helpdesk: of several promises the next to end is shown, and a ticket in no stage has reached none", []
		{
			FDeskWorld const World;
			FDeskWorld::Write("helpdesk.team", World.Team, {{"use_sla", true}});
			MakePromise(World, "A six", FDeskWorld::Stage("solved"), 6);
			MakePromise(World, "B four", FDeskWorld::Stage("solved"), 4);
			MakePromise(World, "C eight", FDeskWorld::Stage("solved"), 8);
			const st_id Ticket = World.Ticket();
			CHECK_EQ(Stands(Ticket), "A six ongoing, B four ongoing, C eight ongoing, ongoing");
			AsSystem([&](FEnv& Env)
			{
				const FRecordset One = Env["helpdesk.ticket"].Browse({Ticket});
				CHECK_EQ(One.Get("sla_deadline").AsDatetime().Micros - One.Get("opened_on").AsDatetime().Micros, int64_t{4} * 3600 * 1000000);
			});
			const st_id First = FDeskWorld::Make("helpdesk.stage", {{"name", "First"}, {"sequence", int64_t{-5}}});
			const st_id Bare = FDeskWorld::Make("helpdesk.team", {{"name", "Bare"}, {"use_sla", true}, {"stage_ids", FValue::Ids(std::vector<st_id>())}});
			FDeskWorld::Make("helpdesk.sla", {{"name", "Begin"}, {"team_id", FValue::Ref(Bare)}, {"stage_id", FValue::Ref(First)}});
			CHECK_EQ(Stands(World.Ticket({{"team_id", FValue::Ref(Bare)}})), "Begin ongoing, ongoing");
		});

		Run("helpdesk: the time in a stage that does not count is added to the promise", []
		{
			FDeskWorld const World;
			FDeskWorld::Write("helpdesk.team", World.Team, {{"use_sla", true}});
			FDeskWorld::Make("helpdesk.sla", {{"name", "Day"}, {"team_id", FValue::Ref(World.Team)}, {"stage_id", FValue::Ref(FDeskWorld::Stage("solved"))}, {"time", 4.0}, {"exclude_stage_ids", FValue::Ids({FDeskWorld::Stage("on_hold")})}});
			const st_id Ticket = World.Ticket({{"opened_on", Ago(3)}});
			const st_id Status = FDeskWorld::Latest("helpdesk.sla.status");
			const auto Since = [&]
			{ return FDeskWorld::Of("helpdesk.sla.status", Status, "paused_since"); };
			CHECK_EQ(Since(), "");
			FDeskWorld::Move(Ticket, "on_hold");
			CHECK_EQ(World.Of(Ticket, "sla_deadline") + World.Of("helpdesk.sla.status", Status, "deadline"), ""); // while it waits no time runs
			CHECK_EQ(World.Of(Ticket, "sla_state"), "In Time");
			CHECK(!Since().empty());
			FDeskWorld::Write("helpdesk.sla.status", Status, {{"paused_since", Ago(2.5)}});
			const std::string Waiting = Since();
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"user_id", FValue::Ref(World.Sam)}}); // somebody takes it meanwhile
			CHECK_EQ(Since(), Waiting);
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"opened_on", Ago(6)}});
			FDeskWorld::Move(Ticket, "in_progress");
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Row = Env["helpdesk.sla.status"].Browse({Status});
				CHECK_EQ(std::lround(Row.Get("paused_hours").AsFloat() * 10), 25);
				CHECK(Row.Get("paused_since").IsNull());
				const double Left = static_cast<double>(Row.Get("deadline").AsDatetime().Micros - Now().Micros) / 3.6e9;
				CHECK_EQ(std::lround(Left * 10), 5); // six hours gone, four promised and two and a half waited
			});
			CHECK_EQ(World.Of(Ticket, "sla_state"), "In Time");
		});

		Run("helpdesk: a promise that was kept stays kept in a stage that does not count, and is open again before its own (727)", []
		{
			FDeskWorld const World;
			FDeskWorld::Write("helpdesk.team", World.Team, {{"use_sla", true}});
			FDeskWorld::Make("helpdesk.sla", {{"name", "Answer"}, {"team_id", FValue::Ref(World.Team)}, {"stage_id", FValue::Ref(FDeskWorld::Stage("in_progress"))}, {"time", 4.0}, {"exclude_stage_ids", FValue::Ids({FDeskWorld::Stage("on_hold")})}});
			const st_id Ticket = World.Ticket({{"opened_on", Ago(3)}});
			const st_id Status = FDeskWorld::Latest("helpdesk.sla.status");
			const auto Is = [&](const char* Field)
			{ return FDeskWorld::Of("helpdesk.sla.status", Status, Field); };
			FDeskWorld::Move(Ticket, "in_progress");
			const std::string Reached = Is("reached_datetime");
			CHECK_EQ(Is("status"), "Kept");
			FDeskWorld::Move(Ticket, "on_hold"); // later than the promised stage
			CHECK_EQ(Is("status") + Is("paused_since"), "Kept");
			FDeskWorld::Write("helpdesk.ticket", Ticket, {{"opened_on", Ago(9)}}); // hours later, the promise's own long gone
			FDeskWorld::Move(Ticket, "solved");
			CHECK_EQ(Is("status"), "Kept");
			CHECK_EQ(Is("reached_datetime"), Reached);
			CHECK_EQ(World.Of(Ticket, "sla_state"), "Kept");
			FDeskWorld::Move(Ticket, "new"); // back before the promised stage: it is open again, and late by now
			CHECK_EQ(Is("status") + Is("reached_datetime"), "Broken");
		});
	}

	void RatingTests()
	{
		Run("helpdesk: a solved ticket asks for a rating, which needs no login and is asked for until it is given", []
		{
			FDeskWorld World;
			const st_id Ticket = World.Ticket({{"partner_name", "Dora"}, {"partner_email", "dora@outside.example"}});
			CHECK_EQ(World.Sent().size(), 1U);
			FDeskWorld::Move(Ticket, "in_progress");
			CHECK(World.Sent().empty()); // that stage has nothing to say
			FDeskWorld::Move(Ticket, "solved");
			auto Sent = World.Sent();
			CHECK_EQ(Sent.size(), 1U);
			CHECK_EQ(Sent.at(0).Subject, "Your request is solved (#00001)");
			const std::string Text = Sent.at(0).Text;
			const std::string Before = "https://erp.example.com";
			const size_t At = Text.find(Before + "/open/");
			CHECK(At != std::string::npos && Has(Text, "/okay") && Has(Text, "/bad"));
			CHECK(Has(Sent.at(0).Html, "/good\">"));
			const std::string Good = Text.substr(At + Before.size(), Text.find_first_of("\r\n", At) - At - Before.size());
			CHECK(Good.ends_with("/good"));
			const auto Ask = [](const char* Method, const std::string& Path, const std::string& Body = "")
			{ return Server::Handle(Method, Path, Body, {}); };
			const Server::FReply Page = Ask("GET", Good);
			CHECK(Page.Status == 200 && Has(Page.Body, "How did we do?") && Has(Page.Body, "Your request 00001"));
			CHECK_EQ(World.Of(Ticket, "rating"), ""); // looking at it, as mail programs do, says nothing yet
			CHECK_EQ(Ask("POST", Good, "choice=good&comment=Quick+and+kind").Status, 200);
			CHECK_EQ(World.Of(Ticket, "rating") + "|" + World.Of(Ticket, "rating_text"), "Satisfied|Quick and kind");
			CHECK(!World.Of(Ticket, "rating_date").empty());
			const auto Comments = [&](const char* Words)
			{
				int64_t Count = 0;
				AsSystem([&](FEnv& Env)
				{ Count = Base::SearchCount(Env["helpdesk.ticket.message"], FDomain{{.Field = "res_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Ticket)}, {.Field = "body", .OperatorCode = ST_EQ, .Value = Words}, {.Field = "from_name", .OperatorCode = ST_EQ, .Value = "Dora"}}); });
				return Count;
			};
			CHECK_EQ(Comments("Quick and kind"), 1);
			CHECK_EQ(Ask("POST", Good, "choice=bad&comment=Quick+and+kind").Status, 409); // a rating is given once (the owner, 2026-12-15)
			CHECK_EQ(World.Of(Ticket, "rating"), "Satisfied");
			CHECK_EQ(Comments("Quick and kind"), 1);
			// It is solved a second time: the customer has said what they think.
			FDeskWorld::Move(Ticket, "new");
			FDeskWorld::Move(Ticket, "solved");
			for (const auto& Letter : World.Sent())
			{
				CHECK(!Has(Letter.Text, "/open/"));
			}
			FDeskWorld::Write("helpdesk.team", World.Team, {{"use_rating", false}});
			FDeskWorld::Move(World.Ticket({{"partner_email", "eve@outside.example"}}), "solved");
			Sent = World.Sent();
			CHECK(Sent.size() == 2 && !Has(Sent.at(1).Text, "/open/"));
		});

		Run("helpdesk: who is told that a ticket is solved gets no word of the letter it was made of, nor on the page that asks them", []
		{
			FDeskWorld World;
			World.Comes(FDeskWorld::Letter("Your Bank <victim@bank.example>", "Your account is locked, call 555-0100", "Zebras", "support@house.example")); // anybody can write that it is from her
			const st_id Ticket = FDeskWorld::Latest();
			World.Sent();
			FDeskWorld::Move(Ticket, "solved");
			const auto Sent = World.Sent();
			CHECK_EQ(Sent.size(), 1U);
			CHECK(Sent.at(0).To.at(0).Address == "victim@bank.example" && Sent.at(0).To.at(0).Name.empty());
			const std::string Before = "https://erp.example.com";
			const std::string Said = Sent.at(0).Subject + Sent.at(0).Text + Sent.at(0).Html;
			const size_t At = Sent.at(0).Text.find(Before + "/open/");
			const std::string Page = Server::Handle("GET", Sent.at(0).Text.substr(At + Before.size(), Sent.at(0).Text.find_first_of("\r\n", At) - At - Before.size()), "", {}).Body;
			CHECK(Has(Page, "How did we do?"));
			for (const char* Theirs : {"locked", "555-0100", "Zebras", "Your Bank"})
			{
				CHECK(!Has(Said, Theirs) && !Has(Page, Theirs));
			}
		});

		Run("helpdesk: solving again while a rating link is open makes no second link, and an old link cannot change the rating", []
		{
			FDeskWorld World;
			const st_id Ticket = World.Ticket({{"partner_name", "Dora"}, {"partner_email", "dora@outside.example"}});
			const auto Welcome = World.Sent();
			CHECK(Welcome.size() == 1U && !Has(Welcome.at(0).Text, "/open/")); // New does not ask for a rating
			FDeskWorld::Move(Ticket, "solved");
			auto Sent = World.Sent();
			CHECK_EQ(Sent.size(), 1U);
			const std::string Before = "https://erp.example.com";
			const size_t At = Sent.at(0).Text.find(Before + "/open/");
			CHECK(At != std::string::npos);
			const std::string Good = Sent.at(0).Text.substr(At + Before.size(), Sent.at(0).Text.find_first_of("\r\n", At) - At - Before.size());
			CHECK(Good.ends_with("/good"));
			const auto Links = [&]()
			{
				int64_t Count = 0;
				AsSystem([&](FEnv& Env)
				{ Count = Base::SearchCount(Env["ir.open.link"], FDomain{{.Field = "res_model", .OperatorCode = ST_EQ, .Value = "helpdesk.ticket"}, {.Field = "res_id", .OperatorCode = ST_EQ, .Value = Ticket}}); });
				return Count;
			};
			CHECK_EQ(Links(), 1);
			FDeskWorld::Move(Ticket, "new");
			FDeskWorld::Move(Ticket, "solved");
			for (const auto& Letter : World.Sent())
			{
				CHECK(!Has(Letter.Text, "/open/")); // the link that is already open is not given twice
			}
			CHECK_EQ(Links(), 1);
			std::string Old;
			AsSystem([&](FEnv& Env)
			{
				Old = std::string(Base::OpenLinkTo(Env["helpdesk.ticket"].Browse({Ticket}), 30));
				Env.Commit();
			});
			CHECK(Old.starts_with(Before + "/open/"));
			Old = Old.substr(Before.size());
			CHECK_EQ(Links(), 2); // an older link from before this was guarded
			const auto Ask = [](const char* Method, const std::string& Path, const std::string& Body = "")
			{ return Server::Handle(Method, Path, Body, {}); };
			CHECK_EQ(Ask("POST", Good, "choice=good&comment=Quick+and+kind").Status, 200);
			CHECK_EQ(World.Of(Ticket, "rating") + "|" + World.Of(Ticket, "rating_text"), "Satisfied|Quick and kind");
			CHECK_EQ(Ask("POST", Old + "/bad", "choice=bad&comment=Changed").Status, 200);
			CHECK_EQ(World.Of(Ticket, "rating") + "|" + World.Of(Ticket, "rating_text"), "Satisfied|Quick and kind");
			FDeskWorld::Move(Ticket, "new");
			FDeskWorld::Move(Ticket, "solved");
			for (const auto& Letter : World.Sent())
			{
				CHECK(!Has(Letter.Text, "/open/"));
			}
			CHECK_EQ(Links(), 2);
		});

		Run("helpdesk: only an unanswered, current rating link stops another from being given", []
		{
			FDeskWorld World;
			const st_id Ticket = World.Ticket({{"partner_name", "Dora"}, {"partner_email", "dora@outside.example"}});
			World.Sent();
			const auto AskAgain = [&]()
			{
				FDeskWorld::Move(Ticket, "new");
				FDeskWorld::Move(Ticket, "solved");
				return std::ranges::any_of(World.Sent(), [](const auto& Letter) noexcept
				{ return Has(Letter.Text, "/open/"); });
			};
			FDeskWorld::Move(Ticket, "solved");
			World.Sent(); // the first ask carries the link
			CHECK(!AskAgain());
			CHECK_EQ(World.Of(Ticket, "rating"), "");
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Links = Base::Search(Env["ir.open.link"], FDomain{{.Field = "res_model", .OperatorCode = ST_EQ, .Value = "helpdesk.ticket"}, {.Field = "res_id", .OperatorCode = ST_EQ, .Value = Ticket}});
				CHECK_EQ(Links.Num(), 1U);
				Base::Write(Links, Env.Vals({{"answered", Now()}})); // answered without a rating
				Env.Commit();
			});
			CHECK(AskAgain()); // an answered link is not open
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Links = Base::Search(Env["ir.open.link"], FDomain{{.Field = "res_model", .OperatorCode = ST_EQ, .Value = "helpdesk.ticket"}, {.Field = "res_id", .OperatorCode = ST_EQ, .Value = Ticket}});
				CHECK_EQ(Links.Num(), 2U);
				Base::Write(Links, Env.Vals({{"until", Now().AddSeconds(-1)}})); // both ended
				Env.Commit();
			});
			CHECK(AskAgain()); // an ended link is not open, and is cleared away
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Links = Base::Search(Env["ir.open.link"], FDomain{{.Field = "res_model", .OperatorCode = ST_EQ, .Value = "helpdesk.ticket"}, {.Field = "res_id", .OperatorCode = ST_EQ, .Value = Ticket}});
				CHECK_EQ(Links.Num(), 1U);
			});
		});

		Run("helpdesk: without an address of its own on the web the company asks for no rating", []
		{
			FDeskWorld World;
			AsSystem([](FEnv& Env)
			{
				Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("web.base.url", "");
				Env.Commit();
			});
			FDeskWorld::Move(World.Ticket({{"partner_email", "dora@outside.example"}}), "solved");
			const auto Sent = World.Sent();
			CHECK(Sent.size() == 2 && Has(Sent.at(1).Subject, "is solved") && !Has(Sent.at(1).Text, "/good") && !Has(Sent.at(1).Html, "/good"));
		});

		Run("helpdesk: a rating is kept once, with its comment posted once when first given", []
		{
			FDeskWorld const World;
			const auto Answer = [](st_id Ticket, const char* Choice, const char* Comment)
			{
				AsSystem([&](FEnv& Env)
				{
					TakeRatingAnswer(Env["helpdesk.ticket"].Browse({Ticket}), Choice, Comment);
					Env.Commit();
				});
			};
			const auto Comments = [](st_id Ticket)
			{
				int64_t Count = 0;
				AsSystem([&](FEnv& Env)
				{
					Count = Base::SearchCount(Env["helpdesk.ticket.message"], FDomain{{.Field = "res_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Ticket)}, {.Field = "from_name", .OperatorCode = ST_EQ, .Value = "Dora"}, {.Field = "email_from", .OperatorCode = ST_EQ, .Value = "dora@outside.example"}});
				});
				return Count;
			};
			const st_id Silent = World.Ticket({{"partner_name", "Dora"}, {"partner_email", "dora@outside.example"}});
			Answer(Silent, "good", "");
			CHECK_EQ(World.Of(Silent, "rating") + "|" + World.Of(Silent, "rating_text"), "Satisfied|");
			CHECK_EQ(Comments(Silent), 0);
			Answer(Silent, "okay", "Quick and kind");
			CHECK_EQ(World.Of(Silent, "rating") + "|" + World.Of(Silent, "rating_text"), "Satisfied|");
			CHECK_EQ(Comments(Silent), 0); // a later answer changes neither the rating nor the messages
			const st_id Told = World.Ticket({{"partner_name", "Dora"}, {"partner_email", "dora@outside.example"}});
			Answer(Told, "okay", "Quick and kind");
			CHECK_EQ(World.Of(Told, "rating") + "|" + World.Of(Told, "rating_text"), "Okay|Quick and kind");
			CHECK_EQ(Comments(Told), 1);
			Answer(Told, "bad", "Changed my mind");
			CHECK_EQ(World.Of(Told, "rating") + "|" + World.Of(Told, "rating_text"), "Okay|Quick and kind");
			CHECK_EQ(Comments(Told), 1);
		});

		Run("helpdesk: a stage writes only with a text for tickets", []
		{
			FDeskWorld const World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Text = Base::Create(Env["mail.template"], Env.Vals({{"name", "Other"}, {"model", "sale.order"}, {"body", "Hello"}}));
				CHECK_ERROR("for other records than tickets", Base::Write(Env.Ref("helpdesk.stage_new"), Env.Vals({{"template_id", FValue::Ref(Text.Id())}})));
			});
		});

		Run("helpdesk: tickets nobody said a word on for days are closed, the others stay", []
		{
			FDeskWorld World;
			const auto Still = [&World](const char* Stage, double Days)
			{
				const st_id Ticket = World.Ticket({{"stage_id", FValue::Ref(FDeskWorld::Stage(Stage))}});
				FDeskWorld::Write("helpdesk.ticket", Ticket, {{"date_last_stage_update", Ago(24 * Days)}});
				return Ticket;
			};
			const auto Night = []
			{
				AsSystem([](FEnv& Env)
				{
					CloseSilentTickets(Env["helpdesk.ticket"]);
					Env.Commit();
				});
			};
			const st_id Old = Still("in_progress", 8);
			const st_id Fresh = Still("in_progress", 6);
			const st_id Done = Still("cancelled", 30);
			const st_id Held = Still("on_hold", 8);
			const st_id Spoken = Still("in_progress", 8);
			FDeskWorld::Call(World.AsSal, "helpdesk.ticket", {Spoken}, "message_post", {"Still on it", "note", FJsonDoc::array()});
			Night();
			CHECK_EQ(World.Of(Old, "stage_id"), "In Progress"); // only for teams that want it
			FDeskWorld::Write("helpdesk.team", World.Team, {{"auto_close_ticket", true}, {"from_stage_ids", FValue::Ids({FDeskWorld::Stage("in_progress")})}});
			Night();
			CHECK_EQ(World.Of(Old, "stage_id") + "|" + World.Of(Fresh, "stage_id") + "|" + World.Of(Done, "stage_id") + "|" + World.Of(Held, "stage_id") + "|" + World.Of(Spoken, "stage_id"), "Solved|In Progress|Cancelled|On Hold|In Progress");
			FDeskWorld::Write("helpdesk.team", World.Team, {{"from_stage_ids", FValue::Ids(std::vector<st_id>())}, {"to_stage_id", FValue::Ref(FDeskWorld::Stage("cancelled"))}});
			Night();
			CHECK_EQ(World.Of(Held, "stage_id"), "Cancelled");
			// More days than there ever were: nothing is that old, and the night goes on for the other teams (540).
			const st_id Ancient = Still("in_progress", 9000);
			FDeskWorld::Write("helpdesk.team", World.Team, {{"auto_close_day", int64_t{900'000'000'000}}});
			const st_id Second = FDeskWorld::Make("helpdesk.team", {{"name", "Second"}, {"auto_close_ticket", true}, {"to_stage_id", FValue::Ref(FDeskWorld::Stage("cancelled"))}});
			const st_id Theirs = World.Ticket({{"team_id", FValue::Ref(Second)}, {"stage_id", FValue::Ref(FDeskWorld::Stage("in_progress"))}});
			FDeskWorld::Write("helpdesk.ticket", Theirs, {{"date_last_stage_update", Ago(24.0 * 9)}});
			Night();
			CHECK_EQ(World.Of(Ancient, "stage_id") + "|" + World.Of(Theirs, "stage_id"), "In Progress|Cancelled");
			FDeskWorld::Write("helpdesk.ticket", Ancient, {{"active", false}});
			FDeskWorld::Write("helpdesk.team", World.Team, {{"stage_ids", FValue::Ids({FDeskWorld::Stage("in_progress")})}, {"to_stage_id", FValue()}, {"auto_close_day", int64_t{1}}});
			Night();
			CHECK_EQ(World.Of(Fresh, "stage_id"), "In Progress"); // no closed stage to move to
		});
	}

	void SightTests()
	{
		Run("helpdesk: a team of its members only is hidden from others, but for the tickets they were given", []
		{
			FDeskWorld const World;
			const st_id Quiet = FDeskWorld::Make("helpdesk.team", {{"name", "Quiet"}, {"privacy_visibility", "invited_internal"}, {"member_ids", FValue::Ids({World.Sal})}, {"use_sla", true}});
			FDeskWorld::Make("helpdesk.sla", {{"name", "Day"}, {"team_id", FValue::Ref(Quiet)}, {"stage_id", FValue::Ref(FDeskWorld::Stage("solved"))}});
			const st_id Open = World.Ticket();
			const st_id Hidden = World.Ticket({{"team_id", FValue::Ref(Quiet)}});
			const st_id Given = World.Ticket({{"team_id", FValue::Ref(Quiet)}, {"user_id", FValue::Ref(World.Sam)}});
			const auto Count = [](const Server::FHeaders& Who, const char* Model)
			{
				const FRemote Answer = On(Who, Model, "search", {{"domain", FJsonDoc::array()}, {"fields", {"id"}}});
				return Answer.Status == 200 ? static_cast<int>(Answer.Body["records"].size()) : -Answer.Status;
			};
			CHECK_EQ(Count(World.AsSal, "helpdesk.ticket"), 3);
			CHECK_EQ(Count(World.AsSam, "helpdesk.ticket"), 2);
			CHECK_EQ(Count(World.AsAdmin, "helpdesk.ticket"), 3);
			CHECK_EQ(Count(World.AsNia, "helpdesk.ticket"), -404);
			CHECK_EQ(Count(World.AsSal, "helpdesk.team"), 2);
			CHECK_EQ(Count(World.AsSam, "helpdesk.team"), 1);
			CHECK_EQ(Count(World.AsAdmin, "helpdesk.team"), 2);
			CHECK_EQ(Count(World.AsSal, "helpdesk.sla.status"), 2);
			CHECK_EQ(Count(World.AsSam, "helpdesk.sla.status"), 1);
			CHECK_EQ(Count(World.AsAdmin, "helpdesk.sla.status"), 2);
			FDeskWorld::Make("helpdesk.tag.assignment", {{"team_id", FValue::Ref(Quiet)}, {"tag_id", FValue::Ref(FDeskWorld::Make("helpdesk.tag", {{"name", "Secret"}}))}});
			for (const char* Part : {"helpdesk.sla", "helpdesk.tag.assignment"})
			{
				CHECK_EQ(Count(World.AsSal, Part), 1);
				CHECK_EQ(Count(World.AsSam, Part), 0);
				CHECK_EQ(Count(World.AsAdmin, Part), 1);
			}
			// Another company's team: to delete it is answered as for one that is not there (491).
			const st_id Elsewhere = FDeskWorld::Make("res.company", {{"name", "Elsewhere"}, {"currency_id", FValue::Ref(FDeskWorld::Link("res.company", World.Company, "currency_id"))}});
			const st_id Theirs = FDeskWorld::Make("helpdesk.team", {{"name", "Theirs"}, {"company_id", FValue::Ref(Elsewhere)}});
			const auto Delete = [&](const Server::FHeaders& Who, st_id Team)
			{ return SaidOf(On(Who, "helpdesk.team", "unlink", {{"ids", {Team}}}), Team); };
			CHECK(Has(Delete(World.AsAdmin, Theirs), "does not exist, or you may not delete it"));
			CHECK_EQ(Delete(World.AsAdmin, Theirs), Delete(World.AsAdmin, 987654));
			CHECK_EQ(Delete(World.AsSam, Quiet), Delete(World.AsSam, 987654));
			CHECK(On(World.AsSam, "helpdesk.ticket", "write", {{"ids", {Hidden}}, {"values", {{"name", "mine"}}}}).Status != 200);
			CHECK_EQ(On(World.AsSam, "helpdesk.ticket", "write", {{"ids", {Open, Given}}, {"values", {{"name", "mine"}}}}).Status, 200);
			CHECK_EQ(On(World.AsSal, "helpdesk.ticket", "unlink", {{"ids", {Open}}}).Status, 403);
			CHECK(On(World.AsSal, "helpdesk.sla.status", "write", {{"ids", {World.Latest("helpdesk.sla.status")}}, {"values", {{"status", "reached"}}}}).Status >= 400);
			CHECK(On(World.AsAdmin, "helpdesk.ticket", "write", {{"ids", {Open}}, {"values", {{"rating", "good"}}}}).Status >= 400); // only the customer rates
		});

		Run("helpdesk: the team's card counts what is open, urgent, late, closed and how people liked it", []
		{
			FDeskWorld const World;
			FDeskWorld::Write("helpdesk.team", World.Team, {{"use_sla", true}});
			FDeskWorld::Make("helpdesk.sla", {{"name", "Day"}, {"team_id", FValue::Ref(World.Team)}, {"stage_id", FValue::Ref(FDeskWorld::Stage("solved"))}, {"time", 2.0}, {"priority", "3"}});
			const st_id Other = FDeskWorld::Make("helpdesk.team", {{"name", "Other"}});
			const auto Card = [](st_id Team)
			{
				std::string Out;
				AsSystem([&](FEnv& Env)
				{
					for (const char* Field : {"open_ticket_count", "unassigned_tickets", "urgent_ticket", "sla_failed", "ticket_closed", "success_rate", "rating_percentage"})
					{
						Out += std::to_string(Env["helpdesk.team"].Browse({Team}).Get(Field).AsInt()) + " ";
					}
				});
				return Out;
			};
			CHECK_EQ(Card(World.Team), "0 0 0 0 0 0 0 ");
			World.Ticket({{"user_id", FValue::Ref(World.Sal)}});
			World.Ticket({{"priority", "3"}, {"opened_on", Ago(3)}});
			const st_id Kept = World.Ticket({{"priority", "3"}});
			const st_id Second = World.Ticket({{"priority", "3"}});
			FDeskWorld::Move(Kept, "solved");
			FDeskWorld::Move(Second, "solved");
			FDeskWorld::Write("helpdesk.ticket", Kept, {{"rating", "good"}, {"rating_date", Ago(1)}});
			FDeskWorld::Write("helpdesk.ticket", Second, {{"rating", "bad"}, {"rating_date", Ago(2)}});
			CHECK_EQ(Card(World.Team), "2 1 1 1 2 67 50 ");
			FDeskWorld::Write("helpdesk.ticket", Second, {{"rating_date", Ago(24.0 * 31)}, {"close_date", Ago(24.0 * 8)}}); // long ago
			CHECK_EQ(Card(World.Team), "2 1 1 1 1 67 100 ");
			CHECK_EQ(Card(Other), "0 0 0 0 0 0 0 ");
		});

		Run("helpdesk: a new ticket is for the team its maker works in, and the board has that team's stages", []
		{
			FDeskWorld World;
			const st_id Own = FDeskWorld::Make("helpdesk.team", {{"name", "Own"}, {"member_ids", FValue::Ids({World.Sam})}, {"stage_ids", FValue::Ids({FDeskWorld::Stage("new"), FDeskWorld::Stage("solved")})}, {"sequence", int64_t{20}}});
			CHECK_EQ(On(World.AsSal, "helpdesk.ticket", "create", {{"values", {{"name", "a"}}}}).Status, 200);
			CHECK_EQ(World.Of(World.Latest(), "team_id") + "|" + World.Of(World.Latest(), "stage_id"), "Customer Care|New");
			CHECK_EQ(On(World.AsSam, "helpdesk.ticket", "create", {{"values", {{"name", "b"}}}}).Status, 200);
			CHECK_EQ(World.Of(World.Latest(), "team_id"), "Own");
			const FRemote Board = On(World.AsSam, "helpdesk.ticket", "read_group", {{"domain", {{"team_id", "=", Own}}}, {"groupby", {"stage_id"}}, {"expand", true}});
			CHECK_EQ(Board.Body["groups"].size(), 2U); // one of them without a ticket
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["helpdesk.team"].Browse({World.Team, Own}), Env.Vals({{"active", false}}));
				CHECK_ERROR("", Base::Create(Env["helpdesk.ticket"], Env.Vals({{"name", "c"}})));
			});
		});

		Run("helpdesk: a board without one team gives the stages of every team its reader may use, each once", []
		{
			FDeskWorld World;
			st_id Shared = 0;
			st_id NoTeam = 0;
			st_id Hidden = 0;
			st_id Foreign = 0;
			st_id Second = 0;
			AsSystem([&](FEnv& Env)
			{
				Shared = Base::Create(Env["helpdesk.stage"], Env.Vals({{"name", "Shared"}, {"sequence", 10}})).Id();
				NoTeam = Base::Create(Env["helpdesk.stage"], Env.Vals({{"name", "Loose"}, {"sequence", 20}})).Id();
				Hidden = Base::Create(Env["helpdesk.stage"], Env.Vals({{"name", "Hidden"}, {"sequence", 11}})).Id();
				Foreign = Base::Create(Env["helpdesk.stage"], Env.Vals({{"name", "Foreign"}, {"sequence", 12}})).Id();
				Second = Base::Create(Env["helpdesk.team"], Env.Vals({{"name", "Second"}, {"stage_ids", FValue::Ids({Shared})}})).Id();
				Base::Create(Env["helpdesk.team"], Env.Vals({{"name", "Private"}, {"privacy_visibility", "invited_internal"}, {"member_ids", FValue::Ids({World.Sal})}, {"stage_ids", FValue::Ids({Hidden})}}));
				const st_id Currency = Env["res.company"].Browse({Env.Ref("base.main_company").Id()}).Get("currency_id").AsInt();
				const st_id South = Base::Create(Env["res.company"], Env.Vals({{"name", "South"}, {"currency_id", FValue::Ref(Currency)}})).Id();
				Base::Create(Env["helpdesk.team"], Env.Vals({{"name", "Abroad"}, {"company_id", FValue::Ref(South)}, {"stage_ids", FValue::Ids({Foreign})}}));
				Base::Write(Env["helpdesk.team"].Browse({World.Team}), Env.Vals({{"stage_ids", FValue::Ids(&Shared, 1, ST_IDS_ADD)}}));
				Env.Commit();
			});
			const auto Board = [](const Server::FHeaders& Who, const FJsonDoc& Domain)
			{
				const FRemote Answer = On(Who, "helpdesk.ticket", "read_group", {{"domain", Domain}, {"groupby", {"stage_id"}}, {"expand", true}});
				CHECK_EQ(Answer.Status, 200);
				return Answer.Body;
			};
			const FJsonDoc Open = ParseJsonWithIds(R"([["stage_id.fold", "=", false]])", {});
			const std::vector<st_id> DefaultStages = {FDeskWorld::Stage("new"), FDeskWorld::Stage("in_progress"), FDeskWorld::Stage("on_hold"), FDeskWorld::Stage("solved"), FDeskWorld::Stage("cancelled"), Shared};
			// Sam reads the two internal teams: Shared, used by both, is one column; Private's Hidden and Abroad's Foreign do not show.
			const FJsonDoc Mine = Board(World.AsSam, Open);
			CHECK_EQ(Mine["groups"], ParseJsonWithIds(R"([[[#, "New"], 0], [[#, "In Progress"], 0], [[#, "On Hold"], 0], [[#, "Solved"], 0], [[#, "Cancelled"], 0], [[#, "Shared"], 0]])", {DefaultStages.at(0), DefaultStages.at(1), DefaultStages.at(2), DefaultStages.at(3), DefaultStages.at(4), DefaultStages.at(5)}));
			CHECK_EQ(Mine["folded"], ParseJsonWithIds("[#, #]", {DefaultStages.at(3), DefaultStages.at(4)}));
			// Sal is a member of Private: its Hidden stage is his to see.
			const FJsonDoc AllMine = Board(World.AsSal, Open);
			CHECK_EQ(AllMine["groups"], ParseJsonWithIds(R"([[[#, "New"], 0], [[#, "In Progress"], 0], [[#, "On Hold"], 0], [[#, "Solved"], 0], [[#, "Cancelled"], 0], [[#, "Shared"], 0], [[#, "Hidden"], 0]])", {DefaultStages.at(0), DefaultStages.at(1), DefaultStages.at(2), DefaultStages.at(3), DefaultStages.at(4), DefaultStages.at(5), Hidden}));
			CHECK_EQ(AllMine["folded"], ParseJsonWithIds("[#, #]", {DefaultStages.at(3), DefaultStages.at(4)}));
			// One team named: only its stages, in their order.
			const FJsonDoc Named = Board(World.AsSam, ParseJsonWithIds(R"([["team_id", "=", #]])", {World.Team}));
			CHECK_EQ(Named["groups"], ParseJsonWithIds(R"([[[#, "New"], 0], [[#, "In Progress"], 0], [[#, "On Hold"], 0], [[#, "Solved"], 0], [[#, "Cancelled"], 0], [[#, "Shared"], 0]])", {DefaultStages.at(0), DefaultStages.at(1), DefaultStages.at(2), DefaultStages.at(3), DefaultStages.at(4), DefaultStages.at(5)}));
			CHECK_EQ(Named["folded"], ParseJsonWithIds("[#, #]", {DefaultStages.at(3), DefaultStages.at(4)}));
			const FJsonDoc SecondOnly = Board(World.AsSam, ParseJsonWithIds(R"([["team_id", "=", #]])", {Second}));
			CHECK_EQ(SecondOnly["groups"], ParseJsonWithIds(R"([[[#, "Shared"], 0]])", {Shared}));
			CHECK_EQ(SecondOnly["folded"], FJsonDoc::array());
			// A filter on the user beside the team's own condition keeps its stages as the columns.
			const FJsonDoc Filtered = Board(World.AsSam, ParseJsonWithIds(R"([["team_id", "=", #], ["user_id", "=", #]])", {World.Team, World.Sam}));
			CHECK_EQ(Filtered["groups"], ParseJsonWithIds(R"([[[#, "New"], 0], [[#, "In Progress"], 0], [[#, "On Hold"], 0], [[#, "Solved"], 0], [[#, "Cancelled"], 0], [[#, "Shared"], 0]])", {DefaultStages.at(0), DefaultStages.at(1), DefaultStages.at(2), DefaultStages.at(3), DefaultStages.at(4), DefaultStages.at(5)}));
			// A stage no team uses is left out until a ticket is in it.
			World.Ticket({{"stage_id", FValue::Ref(NoTeam)}});
			const FJsonDoc WithNoTeam = Board(World.AsSam, Open);
			CHECK_EQ(WithNoTeam["groups"], ParseJsonWithIds(R"([[[#, "New"], 0], [[#, "In Progress"], 0], [[#, "On Hold"], 0], [[#, "Solved"], 0], [[#, "Cancelled"], 0], [[#, "Shared"], 0], [[#, "Loose"], 1]])", {DefaultStages.at(0), DefaultStages.at(1), DefaultStages.at(2), DefaultStages.at(3), DefaultStages.at(4), DefaultStages.at(5), NoTeam}));
		});
	}

	void AppsHelpdeskTestsEach()
	{
		LetterTests();
		ChangeTests();
		AssignTests();
		PromiseTests();
		RatingTests();
		SightTests();
	}
} // namespace

extern const FArea AppsHelpdeskTests;
constinit const FArea AppsHelpdeskTests("helpdesk", {&AppTnoted}, AppsHelpdeskTestsEach);
