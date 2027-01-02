// The links that let somebody choose a password: made by who manages users, asked for from the login page, used once, for a day.
#include "login/AuthParts.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "base/models/res_users.h"
#include "worlds/LetterWorld.h"
#include "worlds/LoginWorld.h"
#include "worlds/PretendMail.h"

#include "login/PasswordLinks.h"
#include "server/HttpEdge.h"
#include "server/ServerJobs.h"
#include <base/models/ir_job.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <future>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	FRemote Choose(const std::string& Key, const std::string& New)
	{
		return AskAs({}, "POST", "/api/session/password/choose", FJsonDoc{{"key", Key}, {"new", New}});
	}
	FRemote MakeLink(const Server::FHeaders& Who, st_id Whose, const char* OwnPassword)
	{
		return AskAs(Who, "POST", "/api/session/password/link", FJsonDoc{{"id", Whose}, {"password", OwnPassword}});
	}
	FRemote Forgot(const std::string& Login)
	{
		return AskAs({}, "POST", "/api/session/password/forgot", FJsonDoc{{"login", Login}});
	}
	// The kind of the newest link a user has, or "" when they have none.
	std::string LinkKindOf(st_id Uid)
	{
		std::string Kind;
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Links = Base::Search(Env["res.users.password_link"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Uid)}}.OrderBy("id desc").Limit(1));
			Kind = Links.IsEmpty() ? "" : std::string(Links.Get("kind").AsStr());
		});
		return Kind;
	}
	// The letters of one kind, as they wait to go out, the oldest first.
	std::vector<std::string> LettersOf(const char* Kind)
	{
		std::vector<std::string> Out;
		AsSystem([&](FEnv& Env)
		{
			for (const FRecordset&& Letter : Base::Search(Env["mail.mail"], FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = Kind}}.OrderBy("id")))
			{
				Out.push_back(std::string(Letter.Get("email_to").AsStr()) + "\n" + std::string(Letter.Get("body").AsStr()));
			}
		});
		return Out;
	}
	int64_t LinksOf(st_id Uid)
	{
		int64_t Count = 0;
		AsSystem([&](FEnv& Env)
		{ Count = Base::SearchCount(Env["res.users.password_link"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Uid)}}); });
		return Count;
	}
	// Gives links an address to lead to: with one they go out by mail.
	void LinksLeadHere()
	{
		AsSystem([](FEnv& Env)
		{
			Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("web.base.url", "https://erp.house.example");
			Env.Commit();
		});
	}
	// Since the last time a link was asked for at the login page.
	void LetTenMinutesPass()
	{
		AsSystem([](FEnv& Env)
		{
			for (const FRecordset&& One : Base::Search(Env["res.users.history"], FDomain{{.Field = "what", .OperatorCode = ST_EQ, .Value = "password_link_asked"}}))
			{
				PutRaw("res_users_history", One.Id(), "create_date", FValue(Now().AddSeconds(-601)));
			}
		});
	}
	// The last of these texts, "" when there is none: a list that came out empty fails the test that reads it, and does not end the
	// program with every test after it, as [0] and back() do.
	std::string Newest(const std::vector<std::string>& Texts)
	{
		return Texts.empty() ? std::string() : Texts.back();
	}
	// Those with a link to choose a password.
	std::vector<std::string> PasswordLetters()
	{
		return LettersOf("password");
	}
	// The key of the link in a letter.
	std::string KeyIn(const std::string& Letter)
	{
		const size_t At = Letter.find("#/password/");
		return At == std::string::npos ? "" : Letter.substr(At + 11, Letter.find_first_of("\n ", At) - At - 11);
	}

	void PasswordLinkTests()
	{
		Run("password links: who manages users gets one to pass on when no mail can go out; it works once, and ends every login", []
		{
			const FLoginWorld World;
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			CHECK_EQ(MakeLink(Sal, World.Nia, SalPw).Status, 403);
			CHECK_EQ(CodeOf(MakeLink(Eva, World.Nia, "not hers")), "wrong_password");
			CHECK_EQ(MakeLink(Eva, 1, EvaPw).Status, 422); // nobody logs in as the system
			CHECK_EQ(LinkKindOf(World.Nia), "");
			const std::string First = MakeLink(Eva, World.Nia, EvaPw).Text("key");
			const FRemote Second = MakeLink(Eva, World.Nia, EvaPw);
			const std::string Key = Second.Text("key");
			CHECK(Key.size() >= 32 && Key != First && !Second.Body.contains("sent"));
			CHECK_EQ(LinkKindOf(World.Nia), "reset");
			CHECK_EQ(CodeOf(Choose(First, "a new good password")), "link_gone"); // the newer one took its place
			CHECK_EQ(CodeOf(Choose(Key, "short")), "weak_password");
			CHECK_EQ(Choose(Key, "nia's new password").Text("login"), "nia");
			CHECK_EQ(AskAs(Nia, "GET", "/api/session").Status, 401);
			CHECK(LogIn("nia", NiaPw).empty() && !LogIn("nia", "nia's new password").empty());
			CHECK_EQ(CodeOf(Choose(Key, "yet another password")), "link_gone");
			CHECK_EQ(Choose("", "yet another password").Status, 410);
			CHECK_EQ(LinkKindOf(World.Nia), "");
			// Somebody who never had a password is invited; nothing is offered to who forgot theirs, as no mail can go out.
			CHECK(!MakeLink(Eva, World.Sam, EvaPw).Text("key").empty());
			CHECK_EQ(LinkKindOf(World.Sam), "invite");
			CHECK_EQ(AskAs({}, "GET", "/api/session/password/forgot").Body.value("offered", true), false);
			CHECK_EQ(Forgot("sal").Status, 200);
			CHECK_EQ(LinkKindOf(World.Sal), "");
		});

		Run("password links: one more than a day old, of somebody archived meanwhile, or made before a new password, opens nothing", []
		{
			const FLoginWorld World;
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const std::string Old = MakeLink(Eva, World.Nia, EvaPw).Text("key");
			AsSystem([&](FEnv& Env)
			{
				Core::Auth::ChangeKeyRows(Base::Search(Env["res.users.password_link"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Nia)}}), Env.Vals({{"expires", Now().AddSeconds(-1)}}));
				Env.Commit();
			});
			CHECK_EQ(CodeOf(Choose(Old, "nia's new password")), "link_gone");
			const std::string Key = MakeLink(Eva, World.Sal, EvaPw).Text("key");
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"active", false}}));
				Env.Commit();
			});
			CHECK_EQ(CodeOf(Choose(Key, "sal's new password")), "link_gone");
			CHECK_EQ(LinkKindOf(World.Sal), ""); // gone, not only refused: archived again would not bring it back
			CHECK_EQ(MakeLink(Eva, World.Sal, EvaPw).Status, 422);
			// A password written by any way in ends the links made before it: a link sent to a mailbox somebody else reads
			// opens nothing once the password was set again.
			const std::string Before = MakeLink(Eva, World.Nia, EvaPw).Text("key");
			CHECK_EQ(LinkKindOf(World.Nia), "reset");
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.Nia}), Env.Vals({{"password", "nia's other password"}}));
				Env.Commit();
			});
			CHECK_EQ(LinkKindOf(World.Nia), "");
			CHECK_EQ(CodeOf(Choose(Before, "the taker's password")), "link_gone");
			CHECK(LogIn("nia", "the taker's password").empty());
		});

		Run("password links: by mail, to whom has an address, in the name of the company; asked for from the login page at most every ten minutes", []
		{
			const FOutWorld World;
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			CHECK_EQ(AskAs({}, "GET", "/api/session/password/forgot").Body.value("offered", true), false); // no address to lead to yet
			AsSystem([](FEnv& Env)
			{
				Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("web.base.url", "https://erp.house.example");
				Env.Commit();
			});
			CHECK_EQ(AskAs({}, "GET", "/api/session/password/forgot").Body.value("offered", false), true);
			CHECK_EQ(Forgot("nobody").Body, FJsonDoc::object());
			CHECK_EQ(Forgot("nia").Body, FJsonDoc::object()); // she has no address
			Core::Auth::SendForgotLinks();
			CHECK(PasswordLetters().empty());
			CHECK_EQ(Forgot("sal").Body, FJsonDoc::object());
			CHECK(PasswordLetters().empty()); // the answer waits for nothing that depends on who it is
			Core::Auth::SendForgotLinks();
			CHECK_EQ(Forgot("sal").Status, 200);
			Core::Auth::SendForgotLinks();
			const std::vector<std::string> Letters = PasswordLetters();
			CHECK_EQ(Letters.size(), size_t{1});
			CHECK(Newest(Letters).starts_with("sal@house.example\n") && Has(Newest(Letters), "https://erp.house.example/web#/password/"));
			CHECK_EQ(LinkKindOf(World.Sal), "reset");
			CHECK_EQ(Choose(KeyIn(Newest(Letters)), "sal's new password").Status, 200);
			CHECK(!LogIn("sal", "sal's new password").empty());
			FOutWorld::Deliver();
			const std::vector<Pretend::FTaken> Taken = World.Office.Taken();
			CHECK(Taken.size() == 1 && Taken.at(0).To == "sal@house.example" && Taken.at(0).Letter().Subject == "Choose a new password");
			CHECK(!Has(Newest(PasswordLetters()), "#/password/")); // what went out is not kept
			// Who manages users is told where it went, and never sees the key.
			const FRemote Made = MakeLink(Eva, World.Sal, EvaPw);
			CHECK(Made.Text("sent") == "sal@house.example" && !Made.Body.contains("key"));
			CHECK_EQ(PasswordLetters().size(), size_t{2});
			const std::string NiasKey = MakeLink(Eva, World.Nia, EvaPw).Text("key");
			CHECK(!NiasKey.empty());
			// A stranger asks for Nia once her link is older than ten minutes: no letter can reach her, so the link Eva
			// handed on still works (F21).
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Links = Base::Search(Env["res.users.password_link"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Nia)}});
				Core::Auth::ChangeKeyRows(Links, Env.Vals({{"expires", FValue(FDatetimeValue{FDatetimeValue::Now().Micros + (int64_t{23} * 3600 * 1000000)})}}));
				Env.Commit();
			});
			LetTenMinutesPass();
			CHECK_EQ(Forgot("nia").Status, 200);
			Core::Auth::SendForgotLinks();
			CHECK_EQ(Choose(NiasKey, "nia's own new password").Status, 200);
		});
		Run("password links: a user without a password gets one from the login page only while they are invited (588)", []
		{
			const FOutWorld World;
			LinksLeadHere();
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const auto LettersAfterAsking = []
			{
				LetTenMinutesPass();
				CHECK_EQ(Forgot("sal").Status, 200);
				Core::Auth::SendForgotLinks();
				return PasswordLetters().size();
			};
			const auto WithoutPassword = [&]
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"password", ""}}));
					Env.Commit();
				});
			};
			CHECK_EQ(LettersAfterAsking(), size_t{1});
			WithoutPassword();
			CHECK_EQ(LettersAfterAsking(), size_t{1}); // kept out on purpose
			CHECK_EQ(MakeLink(Eva, World.Sal, EvaPw).Text("sent"), "sal@house.example");
			AsSystem([&](FEnv& Env) { // the invitation runs out before it is used
				Core::Auth::ChangeKeyRows(Base::Search(Env["res.users.password_link"], FDomain()), Env.Vals({{"expires", FValue(FDatetimeValue::Now().AddSeconds(-1))}}));
				Env.Commit();
			});
			CHECK_EQ(LettersAfterAsking(), size_t{3}); // hers and the one she asked for
			CHECK_EQ(LinkKindOf(World.Sal), "invite");
			CHECK_EQ(Choose(KeyIn(Newest(PasswordLetters())), "sal's new password").Status, 200);
			WithoutPassword();
			CHECK_EQ(LettersAfterAsking(), size_t{3}); // she has used it, and was kept out after that
		});
	}

	// What becomes of a link when its letter goes out, and when it does not.
	void LetterTests()
	{
		Run("password links: the one before works until the letter with the next went out; of one that did not go out whoever asked hears (721)", []
		{
			FOutWorld World;
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			LinksLeadHere();
			const auto Make = [&] // the key in the newest letter
			{
				CHECK_EQ(MakeLink(Eva, World.Sal, EvaPw).Text("sent"), "sal@house.example");
				return KeyIn(Newest(PasswordLetters()));
			};
			const std::string First = Make();
			FOutWorld::Deliver();
			const std::string Second = Make();
			CHECK_EQ(LinksOf(World.Sal), 2);
			const int64_t Before = EntriesOf(World.Eva);
			World.Office.Verdict = "554 not https://erp.house.example/web#/password/" + Second; // it repeats what it was given
			FOutWorld::Deliver();
			CHECK_EQ(CodeOf(Choose(Second, "a new good password")), "link_gone");
			CHECK_EQ(CodeOf(Choose(First, "short")), "weak_password"); // it still works
			CHECK_EQ(EntriesOf(World.Eva), Before + 1);
			CHECK_EQ(World.Inbox(Eva)[0]["reason"], "undelivered");
			CHECK_EQ(World.Letters().at(1), "exception 1 What the mail server said is not kept, for the letter held a link to choose a password.");
			// It may have arrived: nobody knows, so both work.
			World.Office.bHangsUp = true;
			const std::string Third = Make();
			FOutWorld::Deliver();
			CHECK(World.Letters().at(2).starts_with("exception 1 It may have arrived") && LinksOf(World.Sal) == 2 && EntriesOf(World.Eva) == Before + 2);
			World.Office.bHangsUp = false;
			World.Office.Verdict = "250 taken";
			const std::string Fourth = Make();
			FOutWorld::Deliver();
			CHECK(LinksOf(World.Sal) == 1 && CodeOf(Choose(First, "a new good password")) == "link_gone" && CodeOf(Choose(Third, "a new good password")) == "link_gone");
			CHECK_EQ(Choose(Fourth, "sal's new password").Status, 200);
			CHECK_EQ(EntriesOf(World.Eva), Before + 2);
		});

		Run("password links: of one asked for at the login page that did not go out the user hears, and the next waits ten minutes all the same (721)", []
		{
			FOutWorld World;
			LinksLeadHere();
			const auto Ask = [&]
			{
				CHECK_EQ(Forgot("sal").Body, FJsonDoc::object()); // whatever becomes of it
				Core::Auth::SendForgotLinks();
				return PasswordLetters().size();
			};
			World.Office.Verdict = "554 no";
			const int64_t Before = EntriesOf(World.Sal);
			CHECK_EQ(Ask(), 1U);
			FOutWorld::Deliver();
			CHECK_EQ(LinksOf(World.Sal), 0);
			CHECK_EQ(EntriesOf(World.Sal), Before + 1);
			CHECK_EQ(World.Inbox(World.AsSal)[0]["reason"], "undelivered");
			CHECK_EQ(Ask(), 1U);
			LetTenMinutesPass();
			CHECK_EQ(Ask(), 2U);
		});

		Run("password links: one whose letter went to another address than the user has now opens nothing", []
		{
			FOutWorld World;
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const std::string HandedOver = MakeLink(Eva, World.Nia, EvaPw).Text("key");
			LinksLeadHere();
			MakeLink(Eva, World.Sal, EvaPw);
			const std::string Old = KeyIn(Newest(PasswordLetters()));
			CHECK_EQ(CodeOf(Choose(Old, "short")), "weak_password");
			// Another address that waits to be confirmed changes nothing yet: the link went where links go (482).
			st_id Sals = 0;
			AsSystem([&](FEnv& Env)
			{ Sals = Env["res.users"].Browse({World.Sal}).Related("partner_id").Id(); });
			CHECK_EQ(On(World.AsSal, "res.partner", "write", {{"ids", {Sals}}, {"values", {{"email", "sal@typo.example"}}}}).Status, 200);
			CHECK_EQ(CodeOf(Choose(Old, "short")), "weak_password");
			FOutWorld::Write("res.users", World.Sal, {{"email", "sal@house.example"}});
			CHECK_EQ(CodeOf(Choose(Old, "short")), "weak_password");
			// Written past everything that looks after it, as another program could: the link is asked where it went.
			PutRaw("res_partner", Sals, "email", FValue("sal@raw.example"));
			CHECK_EQ(CodeOf(Choose(Old, "a new good password")), "link_gone");
			PutRaw("res_partner", Sals, "email", FValue("sal@house.example"));
			CHECK_EQ(CodeOf(Choose(Old, "short")), "weak_password");
			FOutWorld::Write("res.users", World.Sal, {{"email", "sal@right.example"}});
			CHECK_EQ(CodeOf(Choose(Old, "a new good password")), "link_gone");
			CHECK_EQ(MakeLink(Eva, World.Sal, EvaPw).Text("sent"), "sal@right.example");
			CHECK_EQ(CodeOf(Choose(Old, "a new good password")), "link_gone"); // though the new letter has not gone out yet
			CHECK_EQ(Choose(KeyIn(Newest(PasswordLetters())), "sal's new password").Status, 200);
			// One handed over went to no address, so none that is written later ends it.
			FOutWorld::Write("res.users", World.Nia, {{"email", "nia@house.example"}});
			CHECK_EQ(Choose(HandedOver, "nia's own new password").Status, 200);
		});

		Run("password links: one whose letter waited when the database was copied opens nothing in the copy", []
		{
			FOutWorld const World;
			LinksLeadHere();
			MakeLink(LogIn("eva", EvaPw), World.Sal, EvaPw);
			const std::string Key = KeyIn(Newest(PasswordLetters()));
			AsSystem([](FEnv& Env)
			{
				Cast<FIrJob>(Env["ir.job"]).SettleCopy();
				Env.Commit();
			});
			CHECK(!Has(Newest(PasswordLetters()), Key) && LinksOf(World.Sal) == 0);
			CHECK_EQ(CodeOf(Choose(Key, "a new good password")), "link_gone");
		});

		Run("password links: 'Try again' sends no letter whose link is not kept, and says what to do (722)", []
		{
			FOutWorld World;
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			LinksLeadHere();
			MakeLink(Eva, World.Sal, EvaPw);
			World.Office.Verdict = "554 no";
			FOutWorld::Deliver();
			World.SendToBob("a letter that fails as well");
			FOutWorld::Deliver();
			const size_t Refused = World.Office.Taken().size(); // it read both, and then refused them
			World.Office.Verdict = "250 taken";
			const auto TryAgain = [&](const FDomain& Which)
			{
				std::vector<st_id> Ids;
				AsSystem([&](FEnv& Env)
				{
					for (const FRecordset&& One : Base::Search(Env["mail.mail"], Which))
					{
						Ids.push_back(One.Id());
					}
				});
				return Wrong(FOutWorld::Call(World.AsAdmin, "mail.mail", Ids, "retry").Body);
			};
			CHECK(Has(TryAgain({{"kind", ST_EQ, "password"}}), "Send the person a new link"));
			FOutWorld::Deliver();
			CHECK(World.Office.Taken().size() == Refused && World.Letters().at(0).starts_with("exception 1 "));
			CHECK_EQ(TryAgain(FDomain()), ""); // the other of the two goes, the one with the link stays
			FOutWorld::Deliver();
			CHECK(World.Office.Taken().size() == Refused + 1 && World.Office.LastTaken().To == "bob@customer.example" && World.Letters().at(0).starts_with("exception 1 "));
		});

		Run("password links: while its letter goes out the link stands nowhere; put off, the next try has it again (723)", []
		{
			FOutWorld World;
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			LinksLeadHere();
			MakeLink(Eva, World.Sal, EvaPw);
			const std::string Key = KeyIn(Newest(PasswordLetters()));
			const auto Kept = []
			{
				std::string All;
				AsSystem([&](FEnv& Env)
				{
					const FRecordset Letter = Base::Search(Env["mail.mail"], FDomain());
					All = std::string(Letter.Get("body").AsStr()) + std::string(Letter.Get("page").AsStr());
				});
				return All;
			};
			World.Office.bBusy = true;
			FOutWorld::Deliver();
			CHECK(World.Letters().at(0).starts_with("outgoing 1 ") && Has(Kept(), Key));
			World.Office.bBusy = false;
			std::string During = "not asked";
			World.Office.WhileTaken = [&]
			{ During = Kept(); };
			FOutWorld::Deliver();
			CHECK(During.empty() && Kept().empty());
			CHECK(World.Office.Taken().size() == 1 && KeyIn(World.Office.Taken().at(0).Letter().Text) == Key && Has(World.Office.Taken().at(0).Letter().Html, Key));
		});
	}

	void ForgottenTests()
	{
		Run("password links: what is asked at the login page is kept for a hundred at a time, and sent by the server itself", []
		{
			const FOutWorld World;
			AsSystem([](FEnv& Env)
			{
				Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("web.base.url", "https://erp.house.example");
				Env.Commit();
			});
			const auto Ask = [](size_t Others)
			{
				for (size_t Nth = 0; Nth < Others; ++Nth)
				{
					Core::Auth::NoteForgotten("nobody " + std::to_string(Nth));
					Core::Auth::NoteForgotten("nobody " + std::to_string(Nth)); // counts once
				}
				CHECK_EQ(Forgot("sal").Status, 200);
			};
			Ask(Core::Auth::MostForgotten);
			Core::Auth::SendForgotLinks();
			CHECK(PasswordLetters().empty()); // one too many
			Ask(Core::Auth::MostForgotten - 1);
			const Server::FJobThreads Threads(0, 0, []() noexcept {});
			while (PasswordLetters().empty())
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(20));
			}
			CHECK_EQ(PasswordLetters().size(), size_t{1});
		});
	}

	void ManyForgottenTests()
	{
		Run("password links: what is asked for while the links are sent is for the next time, so that sending them ends (543)", []
		{
			const FOutWorld World;
			std::atomic<bool> bOver = false;
			Core::Auth::NoteForgotten("nobody at first");
			std::thread Asking([&]
			{
				for (int Nth = 0; !bOver; ++Nth)
				{
					Core::Auth::NoteForgotten("nobody " + std::to_string(Nth));
				}
			});
			Core::Auth::SendForgotLinks();
			Core::Auth::SendForgotLinks();
			bOver = true;
			Asking.join();
			CHECK(PasswordLetters().empty());
		});
		Run("password links: one place may ask for twenty in ten minutes, and keeps nobody elsewhere from theirs (543)", []
		{
			const FOutWorld World;
			const auto From = [](const char* Address)
			{ return AskAs({{Server::RemoteAddress, Address}}, "POST", "/api/session/password/forgot", FJsonDoc{{"login", "nobody"}}); };
			for (int Nth = 0; Nth < 20; ++Nth)
			{
				CHECK_EQ(From("203.0.113.7").Status, 200);
			}
			const FRemote Refused = From("203.0.113.7");
			CHECK_EQ(Refused.Status, 429);
			CHECK(Has(Refused.Error(), "too many requests came from here: try again in "));
			CHECK_EQ(From("198.51.100.9").Status, 200);
		});
	}

	// A user with a password and one role who may import files, made by the system; their address, if any, is one the system wrote.
	st_id MakeUser(const char* Login, const char* Role, const char* Email = nullptr)
	{
		st_id Made = 0;
		AsSystem([&](FEnv& Env)
		{
			const st_id Company = Env.Ref("base.main_company").Id();
			Made = Base::Create(Env["res.users"], Env.Vals({{"name", Login}, {"login", Login}, {"password", "a password of their own"}, {"email", Email ? FValue(std::string_view(Email)) : FValue()}, {"group_ids", FValue::Ids({Env.Ref(Role).Id(), Env.Ref("base.group_allow_import").Id()})}, {"company_id", FValue::Ref(Company)}, {"company_ids", FValue::Ids({Company})}})).Id();
			Env.Commit();
		});
		return Made;
	}
	st_id ContactOf(st_id Uid)
	{
		st_id Contact = 0;
		AsSystem([&](FEnv& Env)
		{ Contact = Env["res.users"].Browse({Uid}).Related("partner_id").Id(); });
		return Contact;
	}
	// "email | awaits | until confirmed" of a user, as kept.
	std::string AddressOf(st_id Uid)
	{
		std::string Out;
		AsSystem([&](FEnv& Env)
		{
			const FRecordset User = Env["res.users"].Browse({Uid});
			Out = std::string(User.Get("email").AsStr()) + " | " + (User.Get("email_awaits_confirmation").AsBool() ? "awaits" : "counts") + " | " + std::string(User.Get("email_until_confirmed").AsStr());
		});
		return Out;
	}
	// What was noted about the way a user logs in: "what by", the oldest first.
	std::vector<std::string> NotedFor(st_id Uid)
	{
		std::vector<std::string> Out;
		AsSystem([&](FEnv& Env)
		{
			for (const FRecordset&& Entry : Base::Search(Env["res.users.history"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Uid)}}.OrderBy("id")))
			{
				Out.push_back(std::string(Entry.Get("what").AsStr()) + " " + std::to_string(Entry.Related("by_id").Id()));
			}
		});
		return Out;
	}
	// Asks for a link from the login page, ten minutes after the last time, has the server look at it, and gives whom the newest letter with a link is for
	// ("" when none was written since `Before` letters).
	std::string ForgotGoesTo(const std::string& Login, size_t Before)
	{
		LetTenMinutesPass();
		CHECK_EQ(Forgot(Login).Status, 200);
		Core::Auth::SendForgotLinks();
		const std::vector<std::string> Letters = PasswordLetters();
		return Letters.size() <= Before ? "" : Letters.back().substr(0, Letters.back().find('\n'));
	}
	FRemote WriteContact(const Server::FHeaders& Who, const std::vector<st_id>& Contacts, const FJsonDoc& Values)
	{
		return On(Who, "res.partner", "write", {{"ids", Contacts}, {"values", Values}});
	}
	FRemote Confirm(const Server::FHeaders& Who, st_id User, const char* Shown, const char* OwnPassword)
	{
		return AskAs(Who, "POST", "/api/session/password/address", FJsonDoc{{"id", User}, {"email", Shown}, {"password", OwnPassword}});
	}
	// The letters that tell a former address that another one counts, the oldest first: "to\nbody".
	std::vector<std::string> AddressLetters()
	{
		return LettersOf("address");
	}
	// What a person reads on their own page of where their links go: {} or {"until"}.
	FJsonDoc OwnAddress(const Server::FHeaders& Who)
	{
		return AskAs(Who, "GET", "/api/session/password/address").Body;
	}
	const char* const Site = "https://erp.house.example";
	void KnowSite()
	{
		AsSystem([](FEnv& Env)
		{
			Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("web.base.url", Site);
			Env.Commit();
		});
	}

	// Problem 482: whoever may write contacts took any account by writing their own address on the user's contact and
	// asking for a link from the login page.
	void TakeoverTests()
	{
		Run("password links: nobody who may write contacts sends an administrator's or a colleague's link to themself", []
		{
			const FOutWorld World({"sale", "thide", "tmail", "loyalty"});
			KnowSite();
			st_id Admin = 0;
			AsSystem([&](FEnv& Env)
			{ Admin = Env.Ref("base.user_admin").Id(); });
			const st_id Plain = MakeUser("plain", "base.group_user", "plain@house.example");
			FOutWorld::Write("res.users", Admin, {{"email", "admin@house.example"}});
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"group_ids", FValue::Ids(std::vector<st_id>{Env.Ref("base.group_allow_import").Id()}.data(), 1, ST_IDS_ADD)}}));
				Env.Commit();
			});
			MakeUser("cora", "base.group_partner_manager");
			MakeUser("lou", "loyalty.group_loyalty_user");
			// A loyalty card keeps its name and address on a contact: neither a new card nor one there is changes a user's.
			const Server::FHeaders Lou = LogIn("lou", "a password of their own");
			CHECK_EQ(On(Lou, "loyalty.card", "create", {{"values", {{"partner_id", ContactOf(Admin)}, {"email", "taker@evil.example"}}}}).Status, 403);
			const st_id Card = On(Lou, "loyalty.card", "create", {{"values", {{"partner_id", ContactOf(Admin)}}}}).Body.value("id", st_id{0});
			CHECK(Card > 0);
			CHECK_EQ(On(Lou, "loyalty.card", "write", {{"ids", {Card}}, {"values", {{"email", "taker@evil.example"}}}}).Status, 403);
			size_t Letters = 0;
			for (const char* Taker : {"sal", "cora", "lou"}) // every role the rights let write contacts
			{
				const Server::FHeaders As = LogIn(Taker, std::string(Taker) == "sal" ? SalPw : "a password of their own");
				for (const st_id Victim : {Admin, Plain})
				{
					const st_id Contact = ContactOf(Victim);
					const std::string Kept = AddressOf(Victim);
					const FRemote Addressed = WriteContact(As, {Contact}, {{"email", "taker@evil.example"}});
					CHECK(Addressed.Status == 403 && Addressed.Error() == "record res.partner(" + std::to_string(Contact) + ") does not exist, or you may not change it");
					CHECK_EQ(WriteContact(As, {Contact}, {{"email", nullptr}}).Status, 403); // nor taken away: the links would go nowhere
					// An archived contact is still the user's, with their address; one that is a user's cannot be deleted.
					CHECK_EQ(WriteContact(As, {Contact}, {{"active", false}}).Status, 200);
					CHECK(On(As, "res.partner", "unlink", {{"ids", {Contact}}}).Status != 200);
					// Nor is the user tied to a contact of the taker's making, from either end.
					const st_id Theirs = On(As, "res.partner", "create", {{"values", {{"name", "Mine"}, {"email", "taker@evil.example"}}}}).Body.value("id", st_id{0});
					CHECK(Theirs > 0);
					CHECK_EQ(WriteContact(As, {Theirs}, {{"user_ids", FJsonDoc::array({FJsonDoc::array({4, Victim})})}}).Status, 403);
					CHECK_EQ(On(As, "res.users", "write", {{"ids", {Victim}}, {"values", {{"partner_id", Theirs}}}}).Status, 403);
					CHECK_EQ(WriteContact(As, {Theirs}, {{"user_ids", FJsonDoc::array({FJsonDoc::array({1, Victim, {{"login", "mine"}}})})}}).Status, 403);
					const FRemote Moved = On(As, "res.users", "import", {{"fields", {".id", "partner_id/.id"}}, {"rows", FJsonDoc::array({FJsonDoc::array({std::to_string(Victim), std::to_string(Theirs)})})}, {"mode", "save"}});
					CHECK(Moved.Status != 200 || !Moved.Body.value("saved", true));
					// Nor is the address written by way of another record, or of a file.
					CHECK_EQ(WriteContact(As, {Theirs}, {{"child_ids", FJsonDoc::array({FJsonDoc::array({4, Contact}), FJsonDoc::array({1, Contact, {{"email", "taker@evil.example"}}})})}}).Status, 403);
					const FRemote Imported = On(As, "res.partner", "import", {{"fields", {".id", "email"}}, {"rows", FJsonDoc::array({FJsonDoc::array({std::to_string(Contact), "taker@evil.example"})})}, {"mode", "save"}});
					CHECK(Imported.Status == 200 && !Imported.Body.value("saved", true));
					CHECK(Has(Imported.Body.dump(), "you may not change it"));
					CHECK_EQ(ContactOf(Victim), Contact);
					CHECK_EQ(AddressOf(Victim), Kept);
					const std::string Login = Victim == Admin ? "admin" : "plain";
					CHECK_EQ(ForgotGoesTo(Login, Letters), Login + "@house.example");
					Letters = PasswordLetters().size();
					AsSystem([&](FEnv& Env) // the next taker's forgot is not held back by the ten minutes
					{
						Base::Unlink(Base::Search(Env["res.users.password_link"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Victim)}}));
						Env.Commit();
					});
				}
			}
			for (const std::string& Letter : PasswordLetters())
			{
				CHECK(!Has(Letter, "evil.example"));
			}
		});

		Run("password links: the rest of a colleague's contact stays a contact writer's, an archived user's address does not, and one refusal keeps the whole write", []
		{
			const FOutWorld World;
			const st_id Sals = ContactOf(World.Sal);
			const st_id Sams = ContactOf(World.Sam);
			const st_id Nias = ContactOf(World.Nia);
			FOutWorld::Write("res.users", World.Nia, {{"email", "nia@house.example"}});
			// What 482 does not take: the phone of a colleague's card (380 is the owner's to decide).
			CHECK_EQ(WriteContact(World.AsSal, {Nias}, {{"phone", "555 0100"}}).Status, 200);
			// The same address again changes nothing, and is no refusal: a file imported twice.
			CHECK_EQ(WriteContact(World.AsSal, {Nias}, {{"email", "nia@house.example"}}).Status, 200);
			CHECK_EQ(AddressOf(World.Nia), "nia@house.example | counts | ");
			// One contact too many: the taker's own with a colleague's.
			CHECK_EQ(WriteContact(World.AsSal, {Sals, Nias}, {{"email", "taker@evil.example"}}).Status, 403);
			CHECK_EQ(AddressOf(World.Sal), "sal@house.example | counts | ");
			// A customer's address is a contact writer's as before.
			CHECK_EQ(WriteContact(World.AsSal, {World.Partner}, {{"email", "bob@elsewhere.example"}, {"active", false}}).Status, 200);
			// Somebody who is archived comes back with the address they had.
			FOutWorld::Write("res.users", World.Sam, {{"active", false}});
			CHECK_EQ(WriteContact(World.AsSal, {Sams}, {{"email", "taker@evil.example"}}).Status, 403);
			CHECK_EQ(AddressOf(World.Sam), " | counts | ");
		});

		Run("password links: an address the user wrote themself waits for who manages users, and the links keep going where they went", []
		{
			const FOutWorld World;
			KnowSite();
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const st_id Sals = ContactOf(World.Sal);
			CHECK_EQ(WriteContact(World.AsSal, {Sals}, {{"email", "sal@new.example"}}).Status, 200);
			CHECK_EQ(AddressOf(World.Sal), "sal@new.example | awaits | sal@house.example");
			CHECK_EQ(WriteContact(World.AsSal, {Sals}, {{"email", "sal@newer.example"}}).Status, 200); // the address before the first change stays
			CHECK_EQ(AddressOf(World.Sal), "sal@newer.example | awaits | sal@house.example");
			CHECK(NotedFor(World.Sal) == std::vector<std::string>({"email_confirmed 1", "email_changed " + std::to_string(World.Sal), "email_changed " + std::to_string(World.Sal)}));
			CHECK_EQ(ForgotGoesTo("sal", 0), "sal@house.example");
			const FRemote Made = MakeLink(Eva, World.Sal, EvaPw); // who manages users is told where it really went
			CHECK_EQ(Made.Text("sent"), "sal@house.example");
			// Only who manages users confirms, with their own password: not the user, with the login somebody else may hold, and
			// not a colleague; and no key, which gives no password.
			MakeUser("plain", "base.group_user");
			for (const auto& [Who, Password] : {std::pair{World.AsSal, SalPw}, std::pair{LogIn("plain", "a password of their own"), "a password of their own"}, std::pair{World.AsNia, NiaPw}})
			{
				CHECK_EQ(Confirm(Who, World.Sal, "sal@newer.example", Password).Status, 403);
			}
			CHECK_EQ(Confirm({}, World.Sal, "sal@newer.example", EvaPw).Status, 401);
			const std::string Key = AskAs(Eva, "POST", "/api/session/apikeys", FJsonDoc{{"name", "script"}, {"password", EvaPw}}).Text("key");
			CHECK(!Key.empty());
			CHECK_EQ(Confirm({{"Authorization", "Bearer " + Key}}, World.Sal, "sal@newer.example", EvaPw).Status, 403);
			CHECK_EQ(CodeOf(Confirm(Eva, World.Sal, "sal@newer.example", "not hers")), "wrong_password");
			CHECK_EQ(AskAs(Eva, "POST", "/api/session/password/address", FJsonDoc{{"email", "sal@newer.example"}, {"password", EvaPw}}).Status, 422); // nobody named
			CHECK(On(Eva, "res.users", "call/_confirm_email", {{"ids", {World.Sal}}, {"args", {"sal@newer.example", World.Eva}}}).Status != 200);     // no way around the route
			// Nor whoever manages users for an address they did not see, or for nobody.
			for (const char* Other : {"sal@new.example", ""})
			{
				const FRemote Refused = Confirm(Eva, World.Sal, Other, EvaPw);
				CHECK(Refused.Status == 422 && Has(Refused.Error(), "is another one by now"));
			}
			CHECK_EQ(Confirm(Eva, 99999, "", EvaPw).Error(), "there is no such user who can log in");
			CHECK_EQ(AddressOf(World.Sal), "sal@newer.example | awaits | sal@house.example");
			CHECK_EQ(LinkKindOf(World.Sal), "reset");
			CHECK(AddressLetters().empty());
			// The user themself reads where their links go meanwhile, and nobody reads it of somebody else.
			CHECK_EQ(OwnAddress(World.AsSal), FJsonDoc({{"until", "sal@house.example"}}));
			CHECK_EQ(OwnAddress(Eva), FJsonDoc::object());
			CHECK_EQ(Confirm(Eva, World.Sal, "sal@newer.example", EvaPw).Status, 200);
			CHECK_EQ(AddressOf(World.Sal), "sal@newer.example | counts | ");
			CHECK_EQ(OwnAddress(World.AsSal), FJsonDoc::object());
			CHECK_EQ(LinkKindOf(World.Sal), ""); // the link that went to the old address opens nothing now
			CHECK_EQ(Newest(NotedFor(World.Sal)), "email_confirmed " + std::to_string(World.Eva));
			// Whoever reads the mailbox before is told, not where the links go now.
			CHECK_EQ(AddressLetters().size(), size_t{1});
			CHECK(Newest(AddressLetters()).starts_with("sal@house.example\n") && Has(Newest(AddressLetters()), "Hello sal,") && !Has(Newest(AddressLetters()), "newer.example") && Has(Newest(AddressLetters()), "go to another e-mail address"));
			CHECK_EQ(ForgotGoesTo("sal", 2), "sal@newer.example");
			CHECK_EQ(Confirm(Eva, World.Sal, "sal@newer.example", EvaPw).Status, 200); // once more changes nothing: the link still opens
			CHECK_EQ(LinkKindOf(World.Sal), "reset");
			CHECK_EQ(AddressLetters().size(), size_t{1});
			// Back to the address the links go to anyway: nothing waits.
			CHECK_EQ(WriteContact(World.AsSal, {Sals}, {{"email", "sal@other.example"}}).Status, 200);
			CHECK_EQ(WriteContact(World.AsSal, {Sals}, {{"email", "sal@newer.example"}}).Status, 200);
			CHECK_EQ(AddressOf(World.Sal), "sal@newer.example | counts | ");
			CHECK_EQ(LinkKindOf(World.Sal), "reset"); // and the user's own change ended no link
			// The user takes their address away: the links still go to it.
			CHECK_EQ(WriteContact(World.AsSal, {Sals}, {{"email", nullptr}}).Status, 200);
			CHECK_EQ(AddressOf(World.Sal), " | awaits | sal@newer.example");
			// Until that is confirmed: they go to none then, and whoever reads the mailbox is told so (776).
			CHECK_EQ(Confirm(Eva, World.Sal, "", EvaPw).Status, 200);
			CHECK_EQ(AddressOf(World.Sal), " | counts | ");
			CHECK_EQ(AddressLetters().size(), size_t{2});
			CHECK(Newest(AddressLetters()).starts_with("sal@newer.example\n") && Has(Newest(AddressLetters()), "no other one is known") && !Has(Newest(AddressLetters()), "another e-mail address"));
		});

		Run("password links: an address and whose word it is stay together, whoever writes at the same time", []
		{
			const FOutWorld World;
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const st_id Sals = ContactOf(World.Sal);
			// Read before somebody else's change, both are read again before anything is decided. The user's own change after
			// the confirmation of the one before it:
			CHECK_EQ(WriteContact(World.AsSal, {Sals}, {{"email", "sal@one.example"}}).Status, 200);
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
				const FEnv Env(Handle.get());
				CHECK(Env.Sudo()["res.users"].Browse({World.Sal}).Get("email_awaits_confirmation").AsBool());
				CHECK_EQ(Confirm(Eva, World.Sal, "sal@one.example", EvaPw).Status, 200);
				Base::Write(Env["res.partner"].Browse({Sals}), Env.Vals({{"email", "sal@two.example"}}));
				Env.Commit();
			}
			CHECK_EQ(AddressOf(World.Sal), "sal@two.example | awaits | sal@one.example");
			// Both at once: who comes second waits, and what they do is judged by what is there then.
			const auto Both = [&](st_id First, const std::function<void(const FEnv&)>& Early, const std::function<void()>& Late)
			{
				const Host::FEnvPtr Handle = First ? Host::NewEnvAs(First) : Host::NewEnv();
				const FEnv Env(Handle.get());
				Early(Env); // which keeps the user to this work
				std::thread Other(Late);
				std::this_thread::sleep_for(std::chrono::milliseconds(200)); // whether it waits by now or comes later, the answer is the same
				Env.Commit();
				Other.join();
			};
			const auto Writes = [](st_id Contact, const char* Address)
			{ return [=](const FEnv& Env)
			  { Base::Write(Env["res.partner"].Browse({Contact}), Env.Vals({{"email", Address}})); }; };
			// A confirmation after one more change of the user's:
			Both(World.Sal, Writes(Sals, "sal@three.example"), [&]
			{ CHECK(Has(Confirm(Eva, World.Sal, "sal@two.example", EvaPw).Error(), "is another one by now")); });
			CHECK_EQ(AddressOf(World.Sal), "sal@three.example | awaits | sal@one.example");
			// and one more change after a confirmation:
			Both(0, [&](const FEnv& Env)
			{
			const FRecordset User = Env["res.users"].Browse({World.Sal});
			User.LockForChange();
			CHECK(Base::ConfirmEmail(User, "sal@three.example", World.Eva)); }, [&]
			{ CHECK_EQ(WriteContact(World.AsSal, {Sals}, {{"email", "sal@four.example"}}).Status, 200); });
			CHECK_EQ(AddressOf(World.Sal), "sal@four.example | awaits | sal@three.example");
			// The first address given, and one the user writes at that moment:
			Both(World.Eva, Writes(ContactOf(World.Sam), "sam@house.example"), [&]
			{ CHECK_EQ(WriteContact(World.AsSam, {ContactOf(World.Sam)}, {{"email", "sam@own.example"}}).Status, 200); });
			CHECK_EQ(AddressOf(World.Sam), "sam@own.example | awaits | sam@house.example");
			// A user tied to a contact whose address somebody writes at that moment: the contact is the user's by then.
			Both(World.Eva, [&](const FEnv& Env)
			{ Base::Write(Env["res.users"].Browse({World.Nia}), Env.Vals({{"partner_id", FValue::Ref(World.Partner)}})); }, [&]
			{ CHECK_EQ(WriteContact(World.AsSal, {World.Partner}, {{"email", "taker@evil.example"}}).Status, 403); });
			CHECK_EQ(AddressOf(World.Nia), "bob@customer.example | counts | "); // she had no address: her first
		});

		Run("password links: the first address who manages users gives a user counts at once, every other one waits, their own too", []
		{
			const FOutWorld World;
			KnowSite();
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const st_id Sams = ContactOf(World.Sam);
			// One the user wrote themself, who had none: no link goes out until it is confirmed.
			CHECK_EQ(WriteContact(World.AsSam, {Sams}, {{"email", "sam@new.example"}}).Status, 200);
			CHECK_EQ(AddressOf(World.Sam), "sam@new.example | awaits | ");
			CHECK_EQ(OwnAddress(World.AsSam), FJsonDoc({{"until", ""}}));
			CHECK_EQ(ForgotGoesTo("sam", 0), "");
			CHECK(MakeLink(Eva, World.Sam, EvaPw).Body.contains("key")); // nothing went out: the key is handed on
			// He has one now, so another written by who manages users waits as well, through the user or through the contact.
			CHECK_EQ(On(Eva, "res.users", "write", {{"ids", {World.Sam}}, {"values", {{"email", "sam@house.example"}}}}).Status, 200);
			CHECK_EQ(AddressOf(World.Sam), "sam@house.example | awaits | ");
			CHECK_EQ(LinkKindOf(World.Sam), "reset"); // he has a password in this world
			CHECK_EQ(Newest(NotedFor(World.Sam)), "email_changed " + std::to_string(World.Eva));
			CHECK_EQ(Confirm(Eva, World.Sam, "sam@house.example", EvaPw).Status, 200);
			CHECK_EQ(AddressOf(World.Sam), "sam@house.example | counts | ");
			CHECK_EQ(LinkKindOf(World.Sam), "reset"); // it went to no address, so no address ends it
			Core::Auth::EndPasswordLink(World.Eva, World.Sam);
			CHECK(AddressLetters().empty()); // there was no address before to tell
			CHECK_EQ(ForgotGoesTo("sam", 0), "sam@house.example");
			// The first address of all, given by who manages users.
			CHECK_EQ(WriteContact(Eva, {ContactOf(World.Nia)}, {{"email", "nia@house.example"}}).Status, 200);
			CHECK_EQ(AddressOf(World.Nia), "nia@house.example | counts | ");
			CHECK_EQ(Newest(NotedFor(World.Nia)), "email_confirmed " + std::to_string(World.Eva));
			// With the open browser or the key of who manages users nobody sends that user's own links to themself.
			CHECK_EQ(WriteContact(Eva, {ContactOf(World.Eva)}, {{"email", "eva@house.example"}}).Status, 200);
			CHECK_EQ(WriteContact(Eva, {ContactOf(World.Eva)}, {{"email", "taker@evil.example"}}).Status, 200);
			CHECK_EQ(AddressOf(World.Eva), "taker@evil.example | awaits | eva@house.example");
			CHECK_EQ(ForgotGoesTo("eva", 1), "eva@house.example");
			CHECK_EQ(Confirm(Eva, World.Eva, "taker@evil.example", "a guess").Status, 422);
			CHECK_EQ(Confirm(Eva, World.Eva, "taker@evil.example", EvaPw).Status, 200); // her own, with her password, is hers to confirm
			CHECK_EQ(AddressOf(World.Eva), "taker@evil.example | counts | ");
			// Code that works under sudo for somebody writes an address nobody confirmed; the system itself is asked nothing.
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
				const FEnv Env(Handle.get());
				Base::Write(Env.Sudo()["res.partner"].Browse({Sams}), Env.Vals({{"email", "sam@letter.example"}}));
				Env.Commit();
			}
			CHECK_EQ(AddressOf(World.Sam), "sam@letter.example | awaits | sam@house.example");
			FOutWorld::Write("res.partner", Sams, {{"email", "sam@office.example"}});
			CHECK_EQ(AddressOf(World.Sam), "sam@office.example | counts | ");
			CHECK(Has(Newest(AddressLetters()), "sam@house.example\n"));
			// A copy of a user starts with nothing waiting.
			CHECK_EQ(WriteContact(World.AsSam, {Sams}, {{"email", "sam@own.example"}}).Status, 200);
			const st_id Copy = On(Eva, "res.users", "copy", {{"ids", {World.Sam}}, {"values", {{"login", "sam2"}}}}).Body.value("ids", std::vector<st_id>{0}).at(0);
			CHECK(Copy > 0 && Has(AddressOf(Copy), " | counts | "));
		});

		Run("password links: a user tied to another contact by who manages users has its address as if it were written", []
		{
			const FOutWorld World;
			KnowSite();
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const auto Contact = [&](const char* Email)
			{ return On(World.AsSal, "res.partner", "create", {{"values", {{"name", "Sal"}, {"email", Email}}}}).Body.value("id", st_id{0}); };
			const auto Tie = [&](const FJsonDoc& Values)
			{ return On(Eva, "res.users", "write", {{"ids", {World.Sal}}, {"values", Values}}).Status; };
			const st_id Second = Contact("sal@second.example");
			const st_id Same = Contact("sal@house.example");
			const st_id None = On(World.AsSal, "res.partner", "create", {{"values", {{"name", "Sal"}}}}).Body.value("id", st_id{0});
			CHECK(MakeLink(Eva, World.Sal, EvaPw).Body.contains("sent"));
			CHECK_EQ(Tie({{"partner_id", Second}}), 200);
			CHECK_EQ(AddressOf(World.Sal), "sal@second.example | awaits | sal@house.example");
			CHECK_EQ(LinkKindOf(World.Sal), ""); // the links sent before are no keys any more
			CHECK_EQ(Newest(NotedFor(World.Sal)), "email_changed " + std::to_string(World.Eva));
			CHECK_EQ(ForgotGoesTo("sal", 1), "sal@house.example");
			// To one with the address the links go to: nothing waits. To one without: they still go there.
			CHECK_EQ(Tie({{"partner_id", Same}}), 200);
			CHECK_EQ(AddressOf(World.Sal), "sal@house.example | counts | ");
			CHECK_EQ(LinkKindOf(World.Sal), "");
			CHECK_EQ(Tie({{"partner_id", None}}), 200);
			CHECK_EQ(AddressOf(World.Sal), " | awaits | sal@house.example");
			// Both in one write, and a password with them: the address on the contact they leave, and another contact.
			CHECK_EQ(Tie({{"partner_id", Second}, {"email", "sal@third.example"}, {"login", "sally"}}), 200);
			CHECK_EQ(AddressOf(World.Sal), "sal@second.example | awaits | sal@house.example");
			CHECK_EQ(Confirm(Eva, World.Sal, "sal@second.example", EvaPw).Status, 200);
			CHECK_EQ(AddressOf(World.Sal), "sal@second.example | counts | ");
			// The system says at its own work what counts.
			FOutWorld::Write("res.users", World.Sal, {{"partner_id", FValue::Ref(None)}});
			CHECK_EQ(AddressOf(World.Sal), "sal@third.example | counts | ");
		});
	}

	// A role that may write this model and nothing else, read or written as the user's other roles say; held by the user too.
	void LetWrite(st_id Uid, const char* Model)
	{
		AsSystem([&](FEnv& Env)
		{
			const st_id Role = Base::Create(Env["res.groups"], Env.Vals({{"name", Model}})).Id();
			Base::Create(Env["ir.model.access"], Env.Vals({{"name", Model}, {"model_id", FValue::Ref(Env.Ref(Model).Id())}, {"group_id", FValue::Ref(Role)}, {"mode", "allow"}, {"perm_read", true}, {"perm_write", true}, {"perm_create", false}, {"perm_unlink", false}}));
			Base::Write(Env["res.users"].Browse({Uid}), Env.Vals({{"group_ids", FValue::Ids(std::vector<st_id>{Role}.data(), 1, ST_IDS_ADD)}}));
			Env.Commit();
		});
	}
	// The owner's own rule for everybody: of this model, only what meets the condition is there to be written, or read.
	void KeepWritesTo(const char* Model, const char* Condition, bool bReads = false)
	{
		AsSystem([&](FEnv& Env)
		{
			Base::Create(Env["ir.rule"], Env.Vals({{"name", "the owner's own"}, {"model_id", FValue::Ref(Env.Ref(Model).Id())}, {"domain_force", Condition}, {"global", true}, {"perm_read", bReads}, {"perm_write", !bReads}, {"perm_create", false}, {"perm_unlink", false}}));
			Env.Commit();
		});
	}

	// What a review of 482 found (2026-12-22): other ways to say where somebody's links go, or whose words a letter carries.
	void OtherWaysToTheLinkTests()
	{
		Run("password links: one asked for while the user is changed keeps nobody waiting: it goes once that is saved, where the links went, and to nobody once they are archived", []
		{
			const FOutWorld World;
			KnowSite();
			CHECK_EQ(AddressOf(World.Sal), "sal@house.example | counts | "); // read once, these come along whenever a user is read
			const auto AskedDuring = [&](const std::function<void(const FEnv&)>& Write)
			{
				LetTenMinutesPass();
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
				const FEnv Env(Handle.get());
				Write(Env); // keeps the user to this work until it is committed
				CHECK_EQ(Forgot("sal").Status, 200);
				const size_t Before = PasswordLetters().size();
				std::future<void> Sender = std::async(std::launch::async, []
				{ Core::Auth::SendForgotLinks(); });
				CHECK(Sender.wait_for(std::chrono::seconds(60)) == std::future_status::ready); // it does other work, too: it waits for nobody
				CHECK_EQ(PasswordLetters().size(), Before);
				Env.Commit();
				Sender.get();
				Core::Auth::SendForgotLinks(); // the next time
			};
			AskedDuring([&](const FEnv& Env)
			{ Base::Write(Env["res.partner"].Browse({ContactOf(World.Sal)}), Env.Vals({{"email", "taker@evil.example"}})); });
			CHECK_EQ(AddressOf(World.Sal), "taker@evil.example | awaits | sal@house.example");
			CHECK_EQ(PasswordLetters().size(), size_t{1});
			CHECK(Newest(PasswordLetters()).starts_with("sal@house.example\n"));
			FOutWorld::Write("res.users", World.Sal, {{"password", SalPw}}); // ends the link, so that the next is not held back by the ten minutes
			AskedDuring([&](const FEnv& Env)
			{ Base::Write(Env.Sudo()["res.users"].Browse({World.Sal}), Env.Vals({{"active", false}})); });
			CHECK_EQ(PasswordLetters().size(), size_t{1});
			CHECK_EQ(LinkKindOf(World.Sal), "");
		});

		Run("password links: notices and answers to a letter go to the address before, too, until the new one is confirmed", []
		{
			const FOutWorld World;
			HaveToldByEmail(World.Sal);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			CHECK_EQ(WriteContact(Eva, {ContactOf(World.Sal)}, {{"email", "taker@evil.example"}}).Status, 200);
			const auto Told = [&]
			{
				FOutWorld::Say(World.AsAdmin, World.Own, "@sal look", {World.Sal});
				FOutWorld::Deliver();
				const std::vector<Pretend::FTaken> Taken = World.Office.Taken();
				return Taken.empty() ? std::string() : Taken.back().To;
			};
			CHECK_EQ(Told(), "sal@house.example");
			World.SendToBob();
			FOutWorld::Deliver();
			const std::vector<Pretend::FTaken> Taken = World.Office.Taken();
			CHECK(!Taken.empty() && Taken.back().Letter().ReplyTo.at(0).Address == "sal@house.example");
			CHECK_EQ(Confirm(Eva, World.Sal, "taker@evil.example", EvaPw).Status, 200);
			CHECK_EQ(Told(), "taker@evil.example");
		});

		Run("password links: a refused write tells neither whose contact one is, nor what it holds, nor whether it is there", []
		{
			const FOutWorld World;
			MakeUser("plain", "base.group_user", "plain@house.example");
			const Server::FHeaders Plain = LogIn("plain", "a password of their own");
			const st_id Sals = ContactOf(World.Sal);
			const FRemote Nobodys = WriteContact(Plain, {World.Partner}, {{"email", "guess@house.example"}});
			CHECK_EQ(Nobodys.Status, 403);
			for (const char* Guess : {"sal@house.example", "guess@house.example"}) // the right one, a wrong one
			{
				CHECK_EQ(WriteContact(Plain, {Sals}, {{"email", Guess}}).Body, Nobodys.Body);
			}
			// Which contact is a user's, asked from the user's side.
			const auto Tied = [&](st_id Contact)
			{ return On(Plain, "res.users", "write", {{"ids", {World.Sal}}, {"values", {{"partner_id", Contact}}}}); };
			CHECK_EQ(Tied(Sals).Status, 403);
			CHECK_EQ(Tied(Sals).Body, Tied(World.Partner).Body);
			// Who may write contacts: one they do not see is answered as one that is not there.
			HideFromSal(World, World.Partner);
			const auto Said = [&](st_id Contact, const char* Field)
			{
				const std::string Text = WriteContact(World.AsSal, {Contact}, {{Field, "guess@house.example"}}).Body.dump();
				const std::string Number = std::to_string(Contact);
				const size_t At = Text.find("(" + Number + ")");
				return At == std::string::npos ? Text : Text.substr(0, At) + Text.substr(At + Number.size() + 2);
			};
			for (const char* Field : {"email", "name"})
			{
				CHECK_EQ(Said(World.Partner, Field), Said(999999, Field));
			}
		});

		Run("password links: a user made on a contact whose address somebody writes at that moment has the one that was there", []
		{
			const FOutWorld World;
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.Eva);
				const FEnv Env(Handle.get());
				const st_id Company = World.Company;
				Base::Create(Env["res.users"], Env.Vals({{"login", "bob"}, {"partner_id", FValue::Ref(World.Partner)}, {"company_id", FValue::Ref(Company)}, {"company_ids", FValue::Ids({Company})}}));
				std::thread Taker([&]
				{ CHECK_EQ(WriteContact(World.AsSal, {World.Partner}, {{"email", "taker@evil.example"}}).Status, 403); });
				std::this_thread::sleep_for(std::chrono::milliseconds(300)); // whether it waits by now or comes later, the answer is the same
				Env.Commit();
				Taker.join();
			}
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Env["res.partner"].Browse({World.Partner}).Get("email").AsStr(), "bob@customer.example"); });
		});

		Run("password links: contacts written together are kept in the order of their numbers, whichever of them changes", []
		{
			const FOutWorld World;
			const st_id First = ContactOf(World.Sal);
			const st_id Second = On(World.AsSal, "res.partner", "create", {{"values", {{"name", "Later"}}}}).Body.value("id", st_id{0});
			CHECK(First < Second);
			const Host::FEnvPtr Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			Env["res.partner"].Browse({First}).LockForChange();
			std::string Problem;
			std::thread Other([&]
			{
				const Host::FEnvPtr Theirs = Host::NewEnvAs(World.Eva);
				const FEnv TheirEnv(Theirs.get());
				try
				{
					Base::Write(TheirEnv["res.partner"].Browse({First, Second}), TheirEnv.Vals({{"email", "sal@house.example"}})); // the first has it already
					TheirEnv.Commit();
				}
				catch (const std::exception& Exception)
				{
					Problem = Exception.what();
				}
			});
			std::this_thread::sleep_for(std::chrono::milliseconds(500)); // it waits for the first by now, or comes later: it never holds the second alone
			Env["res.partner"].Browse({Second}).LockForChange();
			Env.Commit();
			Other.join();
			CHECK_EQ(Problem, "");
		});

		Run("password links: who may write users without managing them ties nobody to another contact", []
		{
			const FOutWorld World;
			KnowSite();
			st_id Admin = 0;
			AsSystem([&](FEnv& Env)
			{ Admin = Env.Ref("base.user_admin").Id(); });
			FOutWorld::Write("res.users", Admin, {{"email", "admin@house.example"}});
			const st_id Pat = MakeUser("pat", "base.group_partner_manager", "pat@house.example"); // a personnel office: people and contacts
			LetWrite(Pat, "base.model_res_users");
			const Server::FHeaders AsPat = LogIn("pat", "a password of their own");
			const st_id Theirs = On(AsPat, "res.partner", "create", {{"values", {{"name", "Mine"}, {"email", "taker@evil.example"}}}}).Body.value("id", st_id{0});
			CHECK(Theirs > 0);
			const st_id Admins = ContactOf(Admin);
			CHECK_EQ(On(AsPat, "res.users", "write", {{"ids", {Admin}}, {"values", {{"login", "admin"}}}}).Status, 200); // the role does write users
			const FRemote Password = On(AsPat, "res.users", "write", {{"ids", {Admin}}, {"values", {{"password", "the taker's password"}}}});
			CHECK(Password.Status != 200 && LogIn("admin", "the taker's password").empty());                                          // but no password of theirs
			CHECK_EQ(On(AsPat, "res.users", "write", {{"ids", {Admin}}, {"values", {{"email", "taker@evil.example"}}}}).Status, 403); // nor their address by way of the user
			// A form that is being filled in is no write: nothing is asked, and nothing is changed.
			CHECK_EQ(On(AsPat, "res.users", "onchange", {{"id", Admin}, {"values", {{"email", "taker@evil.example"}}}, {"field", "email"}}).Status, 200);
			CHECK_EQ(AddressOf(Admin), "admin@house.example | counts | ");
			const FRemote Moved = On(AsPat, "res.users", "write", {{"ids", {Admin}}, {"values", {{"partner_id", Theirs}}}});
			CHECK_EQ(Moved.Status, 403);
			CHECK_EQ(Moved.Error(), "record res.users(" + std::to_string(Admin) + ") does not exist, or you may not change it");
			CHECK_EQ(On(AsPat, "res.users", "write", {{"ids", {Pat, Admin}}, {"values", {{"partner_id", Theirs}, {"email", "taker@evil.example"}}}}).Status, 403);
			CHECK_EQ(WriteContact(AsPat, {Theirs}, {{"user_ids", FJsonDoc::array({FJsonDoc::array({4, Admin})})}}).Status, 403);
			const FRemote Imported = On(AsPat, "res.users", "import", {{"fields", {".id", "partner_id/.id"}}, {"rows", FJsonDoc::array({FJsonDoc::array({std::to_string(Admin), std::to_string(Theirs)})})}, {"mode", "save"}});
			CHECK(Imported.Status != 200 || !Imported.Body.value("saved", true));
			CHECK_EQ(ContactOf(Admin), Admins);
			CHECK_EQ(ForgotGoesTo("admin", 0), "admin@house.example");
			// The contact they have already is no change.
			CHECK_EQ(On(AsPat, "res.users", "write", {{"ids", {Admin}}, {"values", {{"partner_id", Admins}}}}).Status, 200);
			CHECK_EQ(LinkKindOf(Admin), "reset");
		});

		Run("password links: who manages users does it only for users they may change, in all four ways", []
		{
			const FOutWorld World;
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			CHECK_EQ(WriteContact(World.AsSal, {ContactOf(World.Sal)}, {{"email", "sal@new.example"}}).Status, 200);
			KeepWritesTo("base.model_res_users", "[('id', '=', user.id)]");
			const FRemote Written = WriteContact(Eva, {ContactOf(World.Sal)}, {{"email", "eva@evil.example"}});
			CHECK_EQ(Written.Status, 403);
			CHECK_EQ(Written.Error(), "record res.partner(" + std::to_string(ContactOf(World.Sal)) + ") does not exist, or you may not change it");
			CHECK_EQ(WriteContact(Eva, {ContactOf(World.Eva), ContactOf(World.Sal)}, {{"email", "eva@evil.example"}}).Status, 403);
			const FRemote Confirmed = Confirm(Eva, World.Sal, "sal@new.example", EvaPw);
			CHECK_EQ(Confirmed.Status, 422);
			CHECK_EQ(Confirmed.Body, Confirm(Eva, 99999, "sal@new.example", EvaPw).Body);
			CHECK_EQ(AddressOf(World.Sal), "sal@new.example | awaits | sal@house.example");
			for (const char* Way : {"password/give", "password/link"})
			{
				const auto Asked = [&](st_id Whose)
				{ return AskAs(Eva, "POST", std::string("/api/session/") + Way, FJsonDoc{{"id", Whose}, {"password", EvaPw}}); };
				const FRemote Hidden = Asked(World.Sal);
				const FRemote Missing = Asked(99999);
				CHECK_EQ(Hidden.Status, 422);
				CHECK_EQ(Hidden.Body, Missing.Body); // one they may not change and one that is not there are answered alike
			}
			CHECK(!LogIn("sal", SalPw).empty());
			CHECK_EQ(LinkKindOf(World.Sal), "");
		});

		Run("logins: who manages users takes away only what users they may change log in with, and sees only that of users they see", []
		{
			const FOutWorld World;
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			st_id Passkey = 0;
			AsSystem([&](FEnv& Env)
			{
				Passkey = Core::Auth::MakeKeyRow(Env, "res.users.passkey", Env.Vals({{"user_id", FValue::Ref(World.Sal)}, {"name", "phone"}, {"credential_id", "x"}, {"public_key", "y"}, {"host", "localhost"}})).Id();
				Base::Create(Env["res.users.twofactor"], Env.Vals({{"user_id", FValue::Ref(World.Sal)}, {"secret", "JBSWY3DPEHPK3PXP"}}));
				Env.Commit();
			});
			const st_id Key = AskAs(Sal, "POST", "/api/session/apikeys", FJsonDoc{{"name", "script"}, {"password", SalPw}}).Body.value("id", st_id{0});
			const st_id Agent = AskAs(Sal, "POST", "/api/session/agents", FJsonDoc{{"name", "Helper"}, {"password", SalPw}, {"apps", FJsonDoc::array({{{"app", "sale"}, {"look", true}}})}}).Body.value("id", st_id{0});
			const st_id Login = AskAs(Sal, "GET", "/api/session/logins").Body.at(0).value("id", st_id{0});
			CHECK(Key > 0 && Agent > 0 && Login > 0);
			struct FWay
			{
				const char *Take, *See;
				st_id What;
			};
			const std::vector<FWay> Ways{{.Take = "twofactor/off", .See = "twofactor/of", .What = World.Sal}, {.Take = "passkeys/remove", .See = "passkeys/of", .What = Passkey}, {.Take = "apikeys/revoke", .See = "apikeys/of", .What = Key}, {.Take = "agents/stop", .See = "agents/of", .What = Agent}, {.Take = "logins/end", .See = "logins/of", .What = Login}};
			const auto Asks = [&](const char* Way, st_id Id)
			{ return AskAs(Eva, "POST", std::string("/api/session/") + Way, FJsonDoc{{"id", Id}, {"password", EvaPw}}); };
			KeepWritesTo("base.model_res_users", "[('id', '=', user.id)]");
			for (const FWay& Way : Ways)
			{
				const FRemote Refused = Asks(Way.Take, Way.What);
				const FRemote Missing = Asks(Way.Take, 99999);
				CHECK(Refused.Status == 404 || Refused.Status == 422);
				CHECK_EQ(Refused.Status, Missing.Status);
				CHECK_EQ(Refused.Body, Missing.Body);
				CHECK(Asks(Way.See, World.Sal).Body != Asks(Way.See, 99999).Body); // she sees the user still, and what they have
			}
			CHECK_EQ(Newest(NotedFor(World.Sal)), "agent_made " + std::to_string(World.Sal)); // nothing was done
			CHECK_EQ(Asks("twofactor/off", World.Eva).Status, 200);                           // her own are hers
			// A user she does not even see has nothing, as nobody has.
			KeepWritesTo("base.model_res_users", "[('id', '=', user.id)]", true);
			for (const FWay& Way : Ways)
			{
				const FRemote Hidden = Asks(Way.See, World.Sal);
				const FRemote Missing = Asks(Way.See, 99999);
				CHECK_EQ(Hidden.Status, Missing.Status);
				CHECK_EQ(Hidden.Body, Missing.Body);
			}
			// Without the rules she does all of it, the login last.
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Base::Search(Env["ir.rule"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "the owner's own"}}));
				Env.Commit();
			});
			for (const FWay& Way : Ways)
			{
				CHECK_EQ(Asks(Way.Take, Way.What).Status, 200);
			}
			CHECK_EQ(AskAs(Sal, "GET", "/api/session").Status, 401);
		});

		Run("password links: the contact of a company is written by who may write the company, and the letters carry nobody else's words", []
		{
			const FOutWorld World;
			KnowSite();
			st_id Companys = 0;
			const auto CompanysName = [&]
			{
				std::string Name;
				AsSystem([&](FEnv& Env)
				{
					Companys = Env["res.company"].Browse({World.Company}).Related("partner_id").Id();
					Name = std::string(Env["res.partner"].Browse({Companys}).Get("name").AsStr());
				});
				return Name;
			};
			const std::string Before = CompanysName();
			for (const char* Field : {"name", "vat", "email", "street", "street2", "zip", "city", "phone"})
			{
				const FRemote Written = WriteContact(World.AsSal, {World.Partner, Companys}, {{Field, "Taker"}});
				CHECK_EQ(Written.Status, 403);
				CHECK_EQ(Written.Error(), "record res.partner(" + std::to_string(Companys) + ") does not exist, or you may not change it");
			}
			CHECK_EQ(WriteContact(World.AsSal, {Companys}, {{"country_id", nullptr}, {"name", Before}}).Status, 200); // as it is: no change
			CHECK_EQ(WriteContact(World.AsSal, {Companys}, {{"lang", "nl_BE"}}).Status, 200);                         // what the company does not show stays theirs
			CHECK_EQ(CompanysName(), Before);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			CHECK_EQ(WriteContact(Eva, {Companys}, {{"name", "House"}}).Status, 200);
			CHECK_EQ(On(Eva, "res.company", "write", {{"ids", {World.Company}}, {"values", {{"city", "Ghent"}}}}).Status, 200);
			KeepWritesTo("base.model_res_company", "[('id', '=', 0)]"); // the rules on that very company, too
			CHECK_EQ(WriteContact(Eva, {Companys}, {{"name", "Taker"}}).Status, 403);
			CHECK_EQ(CompanysName(), "House");
			// A colleague's contact can be named anything by who may write contacts (380): the letters call the user by login.
			const std::string Lure = "your account is locked, go to https://evil.example";
			FOutWorld::Write("res.users", World.Sam, {{"email", "sam@house.example"}});
			CHECK_EQ(WriteContact(World.AsSal, {ContactOf(World.Sam)}, {{"name", Lure}}).Status, 200);
			CHECK_EQ(ForgotGoesTo("sam", 0), "sam@house.example");
			CHECK(!Has(Newest(PasswordLetters()), "evil.example") && Has(Newest(PasswordLetters()), "Hello sam,"));
			FOutWorld::Deliver();
			const std::vector<Pretend::FTaken> Taken = World.Office.Taken();
			CHECK(Taken.size() == 1 && Taken.at(0).Letter().To.at(0).Name == "sam" && !Has(Taken.at(0).Letter().Text, "evil.example"));
		});
	}

	void LoginPasswordLinkTestsEach()
	{
		PasswordLinkTests();
		LetterTests();
		ForgottenTests();
		ManyForgottenTests();
		TakeoverTests();
		OtherWaysToTheLinkTests();
	}
} // namespace

extern const FArea LoginPasswordLinkTests;
constinit const FArea LoginPasswordLinkTests("password links", {}, LoginPasswordLinkTestsEach);
