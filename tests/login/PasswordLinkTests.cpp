// The links that let somebody choose a password: made by who manages users, asked for from the login page, used once, for a day.
#include "login/AuthParts.h"
#include "worlds/LetterWorld.h"

#include "login/PasswordLinks.h"
#include "server/ServerJobs.h"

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
	// The kind of link a user has, or "" when they have none.
	std::string LinkKindOf(st_id Uid)
	{
		std::string Kind;
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Links = Base::Search(Env["res.users.password_link"], FDomain{{"user_id", ST_EQ, FValue::Ref(Uid)}});
			Kind = Links.IsEmpty() ? "" : std::string(Links.Get("kind").AsStr());
		});
		return Kind;
	}
	// The letters with a link to choose a password, as they wait to go out.
	std::vector<std::string> PasswordLetters()
	{
		std::vector<std::string> Out;
		AsSystem([&](FEnv& Env)
		{
			for (const FRecordset Letter : Base::Search(Env["mail.mail"], FDomain{{"kind", ST_EQ, "password"}}))
			{
				Out.push_back(std::string(Letter.Get("email_to").AsStr()) + "\n" + std::string(Letter.Get("body").AsStr()));
			}
		});
		return Out;
	}
	// The key of the link in a letter.
	std::string KeyIn(const std::string& Letter)
	{
		const size_t At = Letter.find("/#/password/");
		return At == std::string::npos ? "" : Letter.substr(At + 12, Letter.find_first_of("\n ", At) - At - 12);
	}
} // namespace

static void PasswordLinkTests()
{
	Run("password links: who manages users gets one to pass on when no mail can go out; it works once, and ends every login", []
	{
		const FLoginWorld World;
		const Server::FHeaders Eva = LogIn("eva", EvaPw), Sal = LogIn("sal", SalPw), Nia = LogIn("nia", NiaPw);
		CHECK_EQ(MakeLink(Sal, World.Nia, SalPw).Status, 403);
		CHECK_EQ(CodeOf(MakeLink(Eva, World.Nia, "not hers")), "wrong_password");
		CHECK_EQ(MakeLink(Eva, 1, EvaPw).Status, 422); // nobody logs in as the system
		CHECK_EQ(LinkKindOf(World.Nia), "");
		const std::string First = MakeLink(Eva, World.Nia, EvaPw).Body.value("key", std::string());
		const FRemote Second = MakeLink(Eva, World.Nia, EvaPw);
		const std::string Key = Second.Body.value("key", std::string());
		CHECK(Key.size() >= 32 && Key != First && !Second.Body.contains("sent"));
		CHECK_EQ(LinkKindOf(World.Nia), "reset");
		CHECK_EQ(CodeOf(Choose(First, "a new good password")), "link_gone"); // the newer one took its place
		CHECK_EQ(CodeOf(Choose(Key, "short")), "weak_password");
		CHECK_EQ(Choose(Key, "nia's new password").Body.value("login", std::string()), "nia");
		CHECK_EQ(AskAs(Nia, "GET", "/api/session").Status, 401);
		CHECK(LogIn("nia", NiaPw).empty() && !LogIn("nia", "nia's new password").empty());
		CHECK_EQ(CodeOf(Choose(Key, "yet another password")), "link_gone");
		CHECK_EQ(Choose("", "yet another password").Status, 410);
		CHECK_EQ(LinkKindOf(World.Nia), "");
		// Somebody who never had a password is invited; nothing is offered to who forgot theirs, as no mail can go out.
		CHECK(!MakeLink(Eva, World.Sam, EvaPw).Body.value("key", std::string()).empty());
		CHECK_EQ(LinkKindOf(World.Sam), "invite");
		CHECK_EQ(AskAs({}, "GET", "/api/session/password/forgot").Body.value("offered", true), false);
		CHECK_EQ(Forgot("sal").Status, 200);
		CHECK_EQ(LinkKindOf(World.Sal), "");
	});

	Run("password links: one more than a day old, of somebody archived meanwhile, or made before a new password, opens nothing", []
	{
		const FLoginWorld World;
		const Server::FHeaders Eva = LogIn("eva", EvaPw);
		const std::string Old = MakeLink(Eva, World.Nia, EvaPw).Body.value("key", std::string());
		AsSystem([&](FEnv& Env)
		{
			Core::Auth::ChangeKeyRows(Base::Search(Env["res.users.password_link"], FDomain{{"user_id", ST_EQ, FValue::Ref(World.Nia)}}), Env.Vals({{"expires", Now().AddSeconds(-1)}}));
			Env.Commit();
		});
		CHECK_EQ(CodeOf(Choose(Old, "nia's new password")), "link_gone");
		const std::string Key = MakeLink(Eva, World.Sal, EvaPw).Body.value("key", std::string());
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
		const std::string Before = MakeLink(Eva, World.Nia, EvaPw).Body.value("key", std::string());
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
		CHECK_EQ(Letters.size(), size_t(1));
		CHECK(Letters[0].starts_with("sal@house.example\n") && Has(Letters[0], "https://erp.house.example/#/password/"));
		CHECK_EQ(LinkKindOf(World.Sal), "reset");
		CHECK_EQ(Choose(KeyIn(Letters[0]), "sal's new password").Status, 200);
		CHECK(!LogIn("sal", "sal's new password").empty());
		World.Deliver();
		const std::vector<Pretend::FTaken> Taken = World.Office.Taken();
		CHECK(Taken.size() == 1 && Taken[0].To == "sal@house.example" && Taken[0].Letter().Subject == "Choose a new password");
		CHECK(!Has(PasswordLetters()[0], "/#/password/")); // what went out is not kept
		// Who manages users is told where it went, and never sees the key.
		const FRemote Made = MakeLink(Eva, World.Sal, EvaPw);
		CHECK(Made.Body.value("sent", std::string()) == "sal@house.example" && !Made.Body.contains("key"));
		CHECK_EQ(PasswordLetters().size(), size_t(2));
		const std::string NiasKey = MakeLink(Eva, World.Nia, EvaPw).Body.value("key", std::string());
		CHECK(!NiasKey.empty());
		// A stranger asks for Nia once her link is older than ten minutes: no letter can reach her, so the link Eva
		// handed on still works (F21).
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Links = Base::Search(Env["res.users.password_link"], FDomain{{"user_id", ST_EQ, FValue::Ref(World.Nia)}});
			Core::Auth::ChangeKeyRows(Links, Env.Vals({{"expires", FValue(FDatetimeValue{FDatetimeValue::Now().Micros + int64_t(23) * 3600 * 1000000})}}));
			Env.Commit();
		});
		CHECK_EQ(Forgot("nia").Status, 200);
		Core::Auth::SendForgotLinks();
		CHECK_EQ(Choose(NiasKey, "nia's own new password").Status, 200);
	});
}

static void ForgottenTests()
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
		const Server::FJobThreads Threads(0, 0, [] {});
		while (PasswordLetters().empty())
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
		}
		CHECK_EQ(PasswordLetters().size(), size_t(1));
	});
}

static const FArea GArea("password links", {}, []
{
	PasswordLinkTests();
	ForgottenTests();
});
