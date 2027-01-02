// Pages opened from a secret link in an email, without a login (apps/base/models/ir_open_page.cpp): whose link it is, when it ends, what may
// be answered, and that what people wrote is never read as HTML.
#include "worlds/LoginWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

#include <base/models/ir_open_page.h>

using namespace Strata;

struct FOpenVisit : TModel<FOpenVisit>
{
	STRATA_MODEL_CLASS(FOpenVisit)
	static constexpr auto _name = "topen.visit";
	static constexpr auto _inherit = "ir.open.page";
	static constexpr auto _description = "Visit";

	FChar Name = Char("name");
	FChar Mark = Char("mark");
	FChar Said = Char("said");

	STRATA_METHOD("_open_page", AskHowItWas)
	std::string AskHowItWas_Implementation()
	{
		if (Name == "broken")
		{
			throw std::runtime_error("the password is 1234");
		}
		return FJsonDoc{{"title", "How was " + std::string(Name.Get()) + "?"},
		                {"text", "Tell us"},
		                {"choices", {{{"value", "up"}, {"label", "Well"}, {"face", "good"}}, {{"value", "mid"}, {"label", "So so"}, {"face", "okay"}}, {{"value", "down"}, {"label", "Badly"}, {"face", "bad"}}}},
		                {"chosen", std::string(Mark.Get())},
		                {"comment", std::string(Said.Get())},
		                {"comment_label", "More?"},
		                {"send", "Send it"},
		                {"thanks", "Thank you"}}
		    .dump();
	}
	STRATA_METHOD("_open_answer", KeepAnswer)
	void KeepAnswer_Implementation(std::string_view Choice, std::string_view Comment)
	{
		Mark = Choice;
		Said = Comment;
	}
};

STRATA_STATIC_APP(AppTopen, "topen", "1.0", "base")
{
	App.Register<FOpenVisit>();
}

namespace
{
	// A server whose address is known, two visits, and a link to the first.
	struct FOpenWorld : FLoginWorld
	{
		st_id First = 0, Second = 0;
		std::string Link{};
		FOpenWorld() noexcept(false)
			: FLoginWorld(true, {"sale", "topen"})
		{
			AsSystem([&](FEnv& Env)
			{
				First = Base::Create(Env["topen.visit"], Env.Vals({{"name", "Tuesday"}})).Id();
				Second = Base::Create(Env["topen.visit"], Env.Vals({{"name", "Friday"}})).Id();
				CHECK_EQ(Base::OpenLinkTo(Env["topen.visit"].Browse({First}), 30), ""); // nobody knows this server's address yet
				Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("web.base.url", "https://erp.example.com");
				Env.Commit();
			});
			Link = LinkTo(First);
		}
		FOpenWorld(const FOpenWorld&) = delete;
		FOpenWorld& operator=(const FOpenWorld&) = delete;
		FOpenWorld(FOpenWorld&&) = delete;
		FOpenWorld& operator=(FOpenWorld&&) = delete;
		~FOpenWorld() = default;
		static std::string LinkTo(st_id Visit, int64_t Days = 30)
		{
			std::string Out;
			AsSystem([&](FEnv& Env)
			{
				Out = std::string(Base::OpenLinkTo(Env["topen.visit"].Browse({Visit}), Days));
				Env.Commit();
			});
			constexpr std::string_view Address = "https://erp.example.com";
			CHECK_EQ(Out.substr(0, Address.size() + 6), std::string(Address) + "/open/");
			return Out.substr(Address.size());
		}
		static Server::FReply Open(const std::string& Path)
		{
			return Server::Handle("GET", Path, "", {});
		}
		static Server::FReply Send(const std::string& Path, const std::string& Form)
		{
			return Server::Handle("POST", Path, Form, {});
		}
		static std::string Kept(st_id Visit)
		{
			std::string Out;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset One = Env["topen.visit"].Browse({Visit});
				Out = std::string(One.Get("mark").AsStr()) + "|" + std::string(One.Get("said").AsStr());
			});
			return Out;
		}
	};
	bool Has(const Server::FReply& Reply, std::string_view Part) noexcept
	{
		return Reply.Body.find(Part) != std::string::npos;
	}

	void PageTests()
	{
		Run("open: a link shows its page to anybody, and looking answers nothing", []
		{
			const FOpenWorld World;
			const Server::FReply Page = FOpenWorld::Open(World.Link);
			CHECK_EQ(Page.Status, 200);
			CHECK_EQ(Page.Header("Content-Type"), "text/html; charset=utf-8");
			CHECK(Page.Header("Content-Security-Policy").starts_with("default-src 'none'; style-src 'unsafe-inline'; form-action 'self'"));
			CHECK_EQ(Page.Body.substr(0, 21), "<!DOCTYPE html><html>");
			CHECK(Has(Page, "<h1>How was Tuesday?</h1>") && Has(Page, "<p>Tell us</p>") && Has(Page, "Well") && Has(Page, "So so") && Has(Page, "Badly") && Has(Page, "Send it") && Has(Page, "More?"));
			CHECK(Has(Page, "action=\"" + World.Link + "\"") && Has(Page, "method=\"post\""));
			CHECK(Has(Page, "<textarea name=\"comment\" maxlength=\"2000\"></textarea>"));
			CHECK(!Has(Page, "checked=") && !Has(Page, "<script"));
			const Server::FReply Pressed = FOpenWorld::Open(World.Link + "/down");
			CHECK(Has(Pressed, "value=\"down\" required=\"\" checked=\"\""));
			CHECK(!Has(FOpenWorld::Open(World.Link + "/other"), "checked="));
			CHECK_EQ(FOpenWorld::Kept(World.First), "|");
		});
		Run("open: an answer is kept for that record alone, once: the link then only thanks", []
		{
			const FOpenWorld World;
			const Server::FReply Done = FOpenWorld::Send(World.Link, "choice=up&comment=Quick+%26+kind+%C3%A9");
			CHECK_EQ(Done.Status, 200);
			CHECK(Has(Done, "<h1>Thank you</h1>") && !Has(Done, "<form"));
			CHECK_EQ(FOpenWorld::Kept(World.First), "up|Quick & kind \xC3\xA9");
			CHECK_EQ(FOpenWorld::Kept(World.Second), "|");
			const Server::FReply Again = FOpenWorld::Open(World.Link);
			CHECK(Again.Status == 200 && Has(Again, "<h1>Thank you</h1>") && Has(Again, "This was answered already.") && !Has(Again, "<form"));
			const Server::FReply Twice = FOpenWorld::Send(World.Link, "choice=down");
			CHECK(Twice.Status == 409 && Has(Twice, "This was answered already."));
			CHECK_EQ(FOpenWorld::Kept(World.First), "up|Quick & kind \xC3\xA9");
			const std::string Other = FOpenWorld::LinkTo(World.Second);
			CHECK_EQ(FOpenWorld::Send(Other, "choice=nothing").Status, 400); // a wrong answer answers nothing
			CHECK_EQ(FOpenWorld::Send(Other, "choice=mid").Status, 200);
			CHECK_EQ(FOpenWorld::Kept(World.Second), "mid|");
		});
		Run("open: what nobody offered is refused, and nothing is kept", []
		{
			const FOpenWorld World;
			const std::string Long(8001, 'a');
			for (const std::string& Form : FStrings{"choice=best", "choice=", "", "comment=Hello", "choice=up&comment=%FF%FE", "choice=up&comment=" + Long})
			{
				const Server::FReply Answer = FOpenWorld::Send(World.Link, Form);
				CHECK_EQ(Answer.Status, 400);
				CHECK(Has(Answer, "<form"));
			}
			CHECK_EQ(FOpenWorld::Kept(World.First), "|");
			// A form is 64 KB at the most, whatever stands in it: a larger one is not even read.
			std::string Large = "choice=up&comment=" + Long.substr(1) + "&more=";
			Large.resize(size_t{64} * 1024, 'x');
			const Server::FReply TooLarge = FOpenWorld::Send(World.Link, Large + "x");
			CHECK(TooLarge.Status == 413 && Has(TooLarge, "no larger than 64 KB"));
			CHECK_EQ(FOpenWorld::Kept(World.First), "|");
			CHECK_EQ(FOpenWorld::Send(World.Link, Large).Status, 200);
		});
		Run("open: what a record or a visitor says is never read as HTML", []
		{
			const FOpenWorld World;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["topen.visit"].Browse({World.First}), Env.Vals({{"name", "<script>alert(1)</script>"}, {"said", "</textarea><img src=x onerror=alert(1)>"}}));
				Env.Commit();
			});
			const Server::FReply Page = FOpenWorld::Open(World.Link);
			CHECK(Has(Page, "&lt;script&gt;alert(1)") && Has(Page, "&lt;/textarea&gt;&lt;img"));
			CHECK(!Has(Page, "<script") && !Has(Page, "<img"));
		});
	}

	void LinkTests()
	{
		Run("open: a link that ended, whose record is gone or that never was says the same", []
		{
			const FOpenWorld World;
			const std::string Ended = FOpenWorld::LinkTo(World.First);
			const std::string Gone = FOpenWorld::LinkTo(World.Second);
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Base::SearchCount(Env["ir.open.link"], FDomain{{"key_hash", ST_LIKE, "/open"}}), 0);
				const FRecordset All = Base::Search(Env["ir.open.link"], FDomain{}.OrderBy("id"));
				CHECK_EQ(All.Num(), 3U);
				for (const FRecordset&& One : All)
				{ // whoever reads the database finds no link in it
					CHECK(Ended.find(One.Get("key_hash").AsStr()) == std::string::npos);
				}
				CHECK(All[1].Get("until").AsDatetime().Micros > Now().AddSeconds(29.9 * 86400).Micros && All[1].Get("until").AsDatetime().Micros < Now().AddSeconds(30.1 * 86400).Micros);
				Base::Write(All[1], Env.Vals({{"until", Now().AddSeconds(-1)}}));
				Base::Unlink(Env["topen.visit"].Browse({World.Second}));
				Env.Commit();
			});
			const Server::FReply Never = FOpenWorld::Open("/open/abc");
			CHECK_EQ(Never.Status, 404);
			CHECK(Has(Never, "This link does not work any more"));
			for (const std::string& Path : FStrings{Ended, Gone, "/open", "/open/", World.Link + "x"})
			{
				CHECK_EQ(FOpenWorld::Open(Path).Status, 404);
				CHECK_EQ(FOpenWorld::Open(Path).Body, Never.Body);
				CHECK_EQ(FOpenWorld::Send(Path, "choice=up").Body, Never.Body);
			}
			CHECK_EQ(FOpenWorld::Open(World.Link).Status, 200);
			FOpenWorld::LinkTo(World.First); // giving one out clears away those that ended
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Base::SearchCount(Env["ir.open.link"], FDomain{}), 3); });
		});
		Run("open: what goes wrong in an app's code is not told to a stranger", []
		{
			const FOpenWorld World;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["topen.visit"].Browse({World.First}), Env.Vals({{"name", "broken"}}));
				Env.Commit();
			});
			const Server::FReply Page = FOpenWorld::Open(World.Link);
			CHECK_EQ(Page.Status, 500);
			CHECK(Has(Page, "That did not work") && !Has(Page, "1234"));
		});
		Run("open: nobody makes, changes or deletes links through a request, not even an administrator, who may see for what records there are some, and never a key (619)", []
		{
			const FOpenWorld World;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const auto Links = []
			{
				std::string Out;
				AsSystem([&](FEnv& Env)
				{
					for (const FRecordset&& One : Base::Search(Env["ir.open.link"], FDomain{}.OrderBy("id")))
					{
						Out += std::to_string(One.Id()) + " " + std::to_string(One.Get("res_id").AsInt()) + " " + One.Get("until").AsDatetime().ToString() + "|";
					}
				});
				return Out;
			};
			const std::string Before = Links();
			CHECK(!Before.empty());
			const FJsonDoc Row{{"res_model", "topen.visit"}, {"res_id", World.First}, {"until", "2099-01-01 00:00:00"}};
			const st_id First = std::stoll(Before);
			for (const bool bAdmin : {true, false})
			{
				const Server::FHeaders& Who = bAdmin ? Admin : Sal;
				const int Refused = bAdmin ? 403 : 404; // Sal is not told that there is such a model
				CHECK_EQ(On(Who, "ir.open.link", "create", {{"values", Row}}).Status, Refused);
				CHECK_EQ(On(Who, "ir.open.link", "write", {{"ids", {First}}, {"values", {{"until", "2099-01-01 00:00:00"}}}}).Status, Refused);
				CHECK_EQ(On(Who, "ir.open.link", "unlink", {{"ids", {First}}}).Status, Refused);
				CHECK_EQ(On(Who, "ir.open.link", "call/_give_out", {{"args", {"topen.visit", World.First, 30}}}).Status, Refused);
				CHECK_EQ(On(Who, "ir.open.link", "search", {{"fields", {"key_hash"}}}).Status, bAdmin ? 400 : 404);
			}
			CHECK_EQ(Links(), Before);
			CHECK_EQ(On(Sal, "ir.open.link", "search", {{"fields", {"res_model", "res_id"}}}).Status, 404);
			const FRemote Seen = On(Admin, "ir.open.link", "search", {{"fields", {"res_model", "res_id", "until"}}});
			CHECK(Seen.Status == 200 && Seen.Body["records"].size() == 1 && !Seen.Body["records"][0].contains("key_hash"));
		});
		Run("open: over the network a form is taken there and nowhere else", []
		{
			const FOpenWorld World;
			Server::FServer Http;
			std::string Problem;
			CHECK(Http.Start("127.0.0.1", 0, Problem));
			const char* const Form = "application/x-www-form-urlencoded";
			const auto Over = [&Http](const char* Method, const std::string& Path, const std::string& Body = "", const std::string& Origin = "", const char* Type = "application/json")
			{
				return Server::Request("127.0.0.1", Http.Port(), Method, Path, Body, Origin.empty() ? Server::FHeaders() : Server::FHeaders{{"Origin", Origin}}, Type);
			};
			const std::string Own = "http://127.0.0.1:" + std::to_string(Http.Port());
			const Server::FReply Page = Over("GET", World.Link);
			CHECK_EQ(Page.Header("Content-Type"), "text/html; charset=utf-8");
			CHECK_EQ(Page.Header("Referrer-Policy"), "same-origin");
			CHECK_EQ(Over("POST", World.Link, "choice=up", Own, Form).Status, 200);
			CHECK_EQ(Over("POST", "/api/session/login", "login=admin", Own, Form).Status, 415);
			CHECK_EQ(Over("POST", World.Link, "choice=down", "https://evil.example", Form).Status, 403);
			CHECK_EQ(Over("POST", World.Link, "choice=down", Own, "text/plain").Status, 415);
			CHECK_EQ(FOpenWorld::Kept(World.First), "up|");
		});
	}

	void ServerOpenPageTestsEach()
	{
		PageTests();
		LinkTests();
	}
} // namespace

extern const FArea ServerOpenPageTests;
constinit const FArea ServerOpenPageTests("open", {&AppTopen}, ServerOpenPageTestsEach);
