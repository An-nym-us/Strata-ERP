// What an app's public pages may ask of the server (FApp::PublicRoute): to be the front page, to take the forms a browser
// sends, a limit for each sender and a name for them, how long an answer may be kept, and rules of their own for the page.
#include "worlds/LoginWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "basics/AppHandles.h"
#include "basics/Values.h"
#include "records/RouteCall.h"
#include "server/PersonsShare.h"
#include "worlds/FixedText.h"
#include "worlds/SharePatience.h"

#include "basics/Addresses.h"
#include "basics/MemoryLimits.h"
#include "mounting/OpenDefinition.h"
#include "mounting/Runtime.h"
#include "server/FormBody.h"
#include "server/HttpEdge.h"
#include "server/PageRules.h"
#include "server/SenderCounts.h"
#include "server/ServerReply.h"
#include <models/Definitions.h>

#include <openssl/bio.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <openssl/crypto.h>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	// How often a handler was called that has a limit, and one that changes what somebody else changes too.
	int GCalls = 0, GClashTries = 0;

	// A page of the site: the front page, one that is not there, who sent the request, and pages that say how long to keep them.
	void ShowPage(FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{
		Reply.Status = 200;
		Reply.ContentType = "text/html; charset=utf-8";
		Reply.Headers = {{"cache-control", "public, max-age=60"}};
		if (Request.Path.starts_with("/tpage/status/"))
		{
			Reply.Status = std::stoi(Request.Path.substr(14));
		}
		if (Request.Path.starts_with("/tpage/plain"))
		{
			Reply.Headers.clear();
		}
		if (Request.Path.starts_with("/tpage/ruled"))
		{
			Reply.Headers = {{"Content-Security-Policy", "img-src https://elsewhere.example data:; frame-ancestors 'self'"}, {"Referrer-Policy", "strict-origin"}};
		}
		if (Request.Path == "/?lost")
		{
			Reply.Status = 404;
		}
		Reply.Body = Request.Path == "/tpage/sender" ? Env.RouteSender() : "<p>" + Request.Method + " " + Request.Path + "</p>";
	}

	// Says what a form held, and what a body that is no form was.
	void TakeForm(FEnv /*unused*/, const FRouteRequest& Request, FRouteReply& Reply)
	{
		Reply.Status = 200;
		FJsonDoc Fields = FJsonDoc::array();
		for (const FRouteRequest::FField& Field : Request.Form)
		{
			Fields.push_back({Field.Name, Field.Value.size() > 100 ? std::to_string(Field.Value.size()) : Field.Value, Field.FileName, Field.ContentType});
		}
		const FRouteRequest::FField* const Name = Request.FieldOf("name");
		Reply.Body = FJsonDoc{{"fields", Fields}, {"body", Request.Body}, {"name", (Name != nullptr) ? Name->Value : "none"}, {"file", (Name != nullptr) && Name->IsFile()}}.dump();
	}

	// A page one sender may ask for twice an hour. "/tfew/clash" changes a record somebody else changes meanwhile, the first time.
	void AnswerFew(FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{
		++GCalls;
		Reply.Status = 200;
		Reply.Body = "few";
		if (Request.Path == "/tfew/clash")
		{
			const auto Look = [](const FEnv& Of)
			{ return Base::Search(Of["ir.config_parameter"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "tpage.clash"}}); };
			const FRecordset Mine = Look(Env.Sudo());
			std::ignore = Mine.Get("value");
			if (++GClashTries == 1)
			{
				AsSystem([&](FEnv& Theirs)
				{
					Base::Write(Look(Theirs), Theirs.Vals({{"value", "theirs"}}));
					Theirs.Commit();
				});
			}
			Base::Write(Mine, Env.Vals({{"value", "mine"}}));
		}
	}
} // namespace

STRATA_STATIC_APP(AppTpage, "tpage", "1.0", "base")
{
	App.PublicRoute("/tpage", FPublicRoute().AnswersFrontPage(), [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{ ShowPage(Env, Request, Reply); });
	App.PublicRoute("/tform", FPublicRoute().TakesForms(100000), [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{ TakeForm(Env, Request, Reply); });
	App.PublicRoute("/tfew", FPublicRoute().TakesForms().AtMost(2, 3600), [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{ AnswerFew(Env, Request, Reply); });
	App.PublicRoute("/web/tpage", FPublicRoute().AnswersFrontPage(), [](FEnv, const FRouteRequest&, FRouteReply& Reply)
	{
		Reply.Status = 200;
		Reply.Body = "taken over";
	});
	App.Route("/api/tpage", ST_ROUTE_USER, [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{
		ShowPage(Env, Request, Reply);
		Reply.ContentType = Request.Path == "/api/tpage/json" ? "application/json" : Reply.ContentType;
		Reply.Body += Env.RouteSender();
	});
}

// An app without such a page.
STRATA_STATIC_APP(AppTpageOther, "tpageother", "1.0", "base")
{
	App.Route("/tother", ST_ROUTE_PUBLIC, [](FEnv, const FRouteRequest&, FRouteReply& Reply) noexcept
	{ Reply.Status = 200; });
}

namespace
{
	constexpr FFixedText Written = "application/x-www-form-urlencoded", InParts = "multipart/form-data; boundary=cut";

	// One part of a form with files, as a browser writes it.
	std::string Part(const std::string& Says, const std::string& Value, const std::string& Kind = "")
	{
		return "--cut\r\nContent-Disposition: form-data; " + Says + "\r\n" + (Kind.empty() ? "" : "Content-Type: " + Kind + "\r\n") + "\r\n" + Value + "\r\n";
	}

	Server::FReply From(const std::string& Address, const std::string& Path, const std::string& Method = "GET")
	{
		return Server::Handle(Method, Path, "", {{Server::RemoteAddress, Address}});
	}

	// Chooses the app that answers "/"; none for an empty name.
	void ChooseFrontPage(const char* App)
	{
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Found = Base::Search(Env["ir.module.module"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = App}});
			Env.SetSetting("front_page_id", Found.IsEmpty() ? FValue() : FValue::Ref(Found.Id()));
			Env.Commit();
		});
	}

	void PageRuleTests()
	{
		Run("public pages: the rules of a page may ask for less than the usual ones and never for more", []
		{
			const auto Rules = [](std::string_view Asked, const FStrings& Refused = {})
			{
				FStrings NotTaken;
				const std::string Out = Server::PageRulesFrom(Asked, NotTaken);
				CHECK_EQ(NotTaken, Refused);
				return Out;
			};
			const std::string Always = "; object-src 'none'; base-uri 'none'; form-action 'self'; frame-ancestors 'none'";
			CHECK_EQ(Rules(""), "default-src 'self'" + Always);
			CHECK_EQ(Rules(" ; ;"), "default-src 'self'" + Always);
			CHECK_EQ(Rules("default-src 'none'; Style-Src\t'self'"), "default-src 'none'; style-src 'self'" + Always);
			CHECK_EQ(Rules("img-src 'self' data:; frame-ancestors 'self'; form-action 'none'"), "default-src 'self'; img-src 'self' data:; object-src 'none'; base-uri 'none'; form-action 'none'; frame-ancestors 'self'");
			// Nothing that lets a script in, or lets the page load or send anything elsewhere.
			CHECK_EQ(Rules("script-src 'self' 'unsafe-inline' 'unsafe-eval' https://elsewhere.example * blob:", {"script-src 'unsafe-inline'", "script-src 'unsafe-eval'", "script-src https://elsewhere.example", "script-src *", "script-src blob:"}), "default-src 'self'; script-src 'self'" + Always);
			CHECK_EQ(Rules("connect-src *; default-src * 'unsafe-inline'", {"default-src *", "default-src 'unsafe-inline'", "connect-src *"}), "default-src 'none'; connect-src 'none'" + Always);
			CHECK_EQ(Rules("object-src 'self'; base-uri 'self'; frame-ancestors https://elsewhere.example; form-action https:", {"object-src 'self'", "base-uri 'self'", "form-action https:", "frame-ancestors https://elsewhere.example"}), "default-src 'self'; object-src 'none'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'");
			CHECK_EQ(Rules("script-src-elem *; report-uri https://elsewhere.example", {"script-src-elem *", "report-uri"}), "default-src 'self'; script-src-elem 'none'" + Always);
			// What only takes away from a page is sent as it was asked for.
			CHECK_EQ(Rules("script-src-attr 'none'; worker-src 'none'; style-src-elem 'none'; style-src-attr 'none'; manifest-src 'none'; child-src 'none'"), "default-src 'self'; script-src-attr 'none'; worker-src 'none'; style-src-elem 'none'; style-src-attr 'none'; manifest-src 'none'; child-src 'none'" + Always);
			CHECK_EQ(Rules("script-src-attr 'unsafe-inline'; worker-src blob:", {"script-src-attr 'unsafe-inline'", "worker-src blob:"}), "default-src 'self'; script-src-attr 'none'; worker-src 'none'" + Always);
			CHECK_EQ(Rules("Sandbox; default-src 'none'"), "default-src 'none'" + Always + "; sandbox");
			CHECK_EQ(Rules("sandbox allow-forms Allow-Scripts scripts allow-a,b allow-1", {"sandbox scripts", "sandbox allow-a,b", "sandbox allow-1"}), "default-src 'self'" + Always + "; sandbox allow-forms allow-scripts");
			// The last word each part may have, as well as its first.
			CHECK_EQ(Rules("style-src 'unsafe-inline'; style-src-elem 'unsafe-inline'; child-src blob:; frame-src blob:"), "default-src 'self'; style-src 'unsafe-inline'; style-src-elem 'unsafe-inline'; frame-src blob:; child-src blob:" + Always);
			// Of a part named twice a browser takes the first, and so is it here.
			CHECK_EQ(Rules("img-src 'none'; img-src data:"), "default-src 'self'; img-src 'none'" + Always);
		});
		Run("public pages: every page of an app carries rules, whatever it says of them itself", []
		{
			const auto RulesOf = [](const Server::FHeaders& Said)
			{
				Server::FReply Reply;
				Reply.Headers = Said;
				Server::RulePage(Reply);
				std::string Out;
				for (const auto& [Name, Value] : Reply.Headers)
				{
					Out += Name + ": " + (Value == Server::UsualPageRules ? "usual" : Value) + "\n";
				}
				return Out;
			};
			const std::string Usual = "Content-Security-Policy: usual\n";
			const std::string Denied = "X-Frame-Options: DENY\n";
			const std::string Same = "Referrer-Policy: same-origin\n";
			CHECK_EQ(RulesOf({}), Usual + Denied + Same);
			CHECK_EQ(RulesOf({{"ETag", "1"}, {"x-frame-options", "ALLOWALL"}, {"referrer-policy", "unsafe-url"}}), "ETag: 1\n" + Usual + Denied + Same);
			CHECK_EQ(RulesOf({{"X-Frame-Options", "SAMEORIGIN"}, {"Referrer-Policy", "No-Referrer"}}), Usual + Denied + "Referrer-Policy: no-referrer\n");
			const std::string InOwn = "Content-Security-Policy: default-src 'self'; object-src 'none'; base-uri 'none'; form-action 'self'; frame-ancestors 'self'\n";
			const std::string InNone = "Content-Security-Policy: default-src 'self'; object-src 'none'; base-uri 'none'; form-action 'self'; frame-ancestors 'none'\n";
			CHECK_EQ(RulesOf({{"content-security-policy", "frame-ancestors 'self'"}}), InOwn + "X-Frame-Options: SAMEORIGIN\n" + Same);
			CHECK_EQ(RulesOf({{"content-security-policy", "frame-ancestors 'self'"}, {"X-Frame-Options", "SameOrigin"}}), InOwn + "X-Frame-Options: SAMEORIGIN\n" + Same);
			CHECK_EQ(RulesOf({{"content-security-policy", "frame-ancestors 'self'"}, {"X-Frame-Options", "DENY"}}), InOwn + Denied + Same);
			// Said twice, both hold.
			CHECK_EQ(RulesOf({{"content-security-policy", "frame-ancestors 'self'"}, {"Content-Security-Policy", ""}}), InOwn + InNone + Denied + Same);
		});
	}

	void SenderTests()
	{
		Run("public pages: a sender is let in so often from the first time on, each for themselves, and waits for the rest of it", []
		{
			Server::FSenderCounts Counts;
			const Server::FSenderCounts::FLimit Limit{.Most = 2, .Seconds = 10};
			const Server::FSenderCounts::FMoment Start{};
			const auto At = [&](int Milliseconds)
			{ return Start + std::chrono::hours(1) + std::chrono::milliseconds(Milliseconds); };
			CHECK(Counts.Count("/a", "x", {}, At(0)) == 0 && Counts.Kept() == 0); // no limit: nothing is kept of them
			CHECK(Counts.WaitOf("/a", "x", Limit, At(0)) == 0 && Counts.Kept() == 0);
			CHECK_EQ(Counts.Count("/a", "x", Limit, At(0)), 0);
			CHECK_EQ(Counts.WaitOf("/a", "x", Limit, At(4000)), 0);
			CHECK_EQ(Counts.Count("/a", "x", Limit, At(4000)), 0);
			CHECK(Counts.Count("/a", "x", Limit, At(4000)) == 6 && Counts.WaitOf("/a", "x", Limit, At(4001)) == 6);
			CHECK_EQ(Counts.Count("/a", "x", Limit, At(9999)), 1); // never "in 0 seconds" while it is refused
			CHECK(Counts.Count("/a", "y", Limit, At(9999)) == 0 && Counts.Count("/b", "x", Limit, At(9999)) == 0);
			CHECK_EQ(Counts.Count("/a", "x", Limit, At(10000)), 0); // begins again, the whole of it
			CHECK_EQ(Counts.Count("/a", "x", Limit, At(10001)), 0);
			CHECK_EQ(Counts.Count("/a", "x", Limit, At(10001)), 10);
		});
		Run("public pages: many senders take no more room than there is, get round no limit and shut nobody out who comes from elsewhere", []
		{
			constexpr int Most = NumberAs<int>(Server::FSenderCounts::MostSenders);
			constexpr int Share = NumberAs<int>(Server::FSenderCounts::SiteShare);
			const Server::FSenderCounts::FMoment Start = Server::FSenderCounts::FMoment{} + std::chrono::hours(1);
			const Server::FSenderCounts::FLimit Limit{.Most = 1, .Seconds = 10};
			const auto LetIn = [&](Server::FSenderCounts& Counts, int Number, const std::function<std::string(int)>& Address)
			{
				int Passed = 0;
				for (int Index = 0; Index < Number; ++Index)
				{
					Passed += Counts.Count("/a", Address(Index), Limit, Start) == 0 ? 1 : 0;
				}
				return Passed;
			};
			Server::FSenderCounts Four;
			CHECK_EQ(LetIn(Four, Most, [](int Index)
			{
				const auto Number = NumberAs<uint32_t>(Index);
				return "10." + std::to_string(Number >> 16U) + "." + std::to_string((Number >> 8U) & 255U) + "." + std::to_string(Number & 255U);
			}),
			         Most);
			CHECK_EQ(Four.Kept(), NumberAs<size_t>(Most));
			// There is no room for more: those who come now are counted with their neighbours, and not with everybody.
			CHECK_EQ(LetIn(Four, Share + 1, [](int Index)
			{ return "203.0.113." + std::to_string(Index); }),
			         Share);
			CHECK_EQ(Four.WaitOf("/a", "203.0.113.200", Limit, Start), 10);
			CHECK_EQ(Four.Count("/a", "198.51.100.7", Limit, Start), 0);
			CHECK_EQ(Four.Count("/a", "10.0.0.7", Limit, Start), 10); // who was there before is counted as before
			CHECK_EQ(Four.Kept(), NumberAs<size_t>(Most + 2));
			CHECK_EQ(Four.Count("/a", "203.0.113.200", Limit, Start + std::chrono::seconds(10)), 0); // those before are over and forgotten
			CHECK_EQ(Four.Kept(), size_t{1});
			// One customer's many networks: each has its own limit, and all of them together another.
			Server::FSenderCounts Six;
			const auto OfOne = [](int Index)
			{ return "2001:db8:1:" + std::to_string(Index) + "::1"; };
			CHECK_EQ(LetIn(Six, 1000, OfOne), Share);
			CHECK_EQ(Six.Kept(), NumberAs<size_t>(Share + 1));
			CHECK(Six.Count("/a", "2001:db8:1:5000::1", Limit, Start) == 10 && Six.Count("/a", "2001:db8:2::1", Limit, Start) == 0 && Six.Count("/a", "2001:db8:2::2", Limit, Start) == 10);
			CHECK_EQ(LetIn(Six, 1, [](int)
			{ return "2001:db8:2:1::1"; }),
			         1);
			// Whoever may ask more often than there are places for them takes no more of the places.
			const Server::FSenderCounts::FLimit Twice{.Most = 2, .Seconds = 10};
			Server::FSenderCounts Often;
			int Passed = 0;
			for (int Index = 0; Index < 1000; ++Index)
			{
				Passed += Often.Count("/a", OfOne(Index), Twice, Start) == 0 ? 1 : 0;
			}
			CHECK(Passed == 2 * Share && Often.Kept() == NumberAs<size_t>(Share + 1));
			CHECK_EQ(Often.Count("/a", OfOne(0), Twice, Start), 10); // the site has had all of its own
			CHECK_EQ(Often.WaitOf("/b", OfOne(0), Twice, Start), 0);
		});
		Run("public pages: a provider's many sites are counted as one when there is no room for them, and nobody else is", []
		{
			Server::FSenderCounts Counts;
			const Server::FSenderCounts::FMoment Start = Server::FSenderCounts::FMoment{} + std::chrono::hours(1);
			const Server::FSenderCounts::FLimit Limit{.Most = 1, .Seconds = 10};
			constexpr int Most = NumberAs<int>(Server::FSenderCounts::MostSenders);
			constexpr int OfOne = NumberAs<int>(Server::FSenderCounts::SiteShare * Server::FSenderCounts::SiteShare);
			int Passed = 0;
			for (int Index = 0; Index < Most + OfOne + 1; ++Index)
			{
				Passed += Counts.Count("/a", std::format("2001:db8:{:x}::1", Index), Limit, Start) == 0 ? 1 : 0;
			}
			CHECK_EQ(Passed, Most + OfOne);
			CHECK(Counts.Count("/a", "2a00:1:1::1", Limit, Start) == 0 && Counts.Count("/a", "198.51.100.7", Limit, Start) == 0);
			CHECK_EQ(Counts.Kept(), NumberAs<size_t>((2 * Most) + 3));
		});
		Run("public pages: the networks an address is in", []
		{
			CHECK(Core::NetworkOfAddress("2001:db8:1:2:3::4") == "2001:db8:1:2::/64" && Core::SiteOfAddress("2001:db8:1:2:3::4") == "2001:db8:1::/48" && Core::ProviderOfAddress("2001:db8:1:2:3::4") == "2001:db8::/32");
			for (const char* Address : {"203.0.113.7", "::ffff:203.0.113.7"})
			{
				CHECK(Core::NetworkOfAddress(Address) == "203.0.113.7" && Core::SiteOfAddress(Address) == "203.0.113.0/24" && Core::ProviderOfAddress(Address) == "203.0.0.0/16");
			}
			CHECK(Core::CustomerOfAddress("2001:db8:1:2:3::4") == "2001:db8:1::/48" && Core::CustomerOfAddress("::ffff:203.0.113.7") == "203.0.113.7" && Core::CustomerOfAddress("x") == "x");
			CHECK(Core::NetworkOfAddress("x") == "x" && Core::SiteOfAddress("x") == "x" && Core::ProviderOfAddress("").empty());
			const auto Number = [](const char* Address)
			{ return Server::StrangerOf({{Server::RemoteAddress, Address}}); };
			CHECK(Number("2001:db8::1") == Number("2001:db8::ffff:2") && Number("2001:db8::1") != Number("2001:db8:0:1::1") && Number("203.0.113.7") != Number("203.0.113.8"));
			CHECK(Number("203.0.113.7").Number < 0 && Server::StrangerOf({}).Number < 0);
		});
		Run("public pages: strangers have so many requests worked on at once, one network fewer, and nobody who is logged in waits for them", []
		{
			const FLoginWorld World(true, {"sale", "tpage"});
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			ChooseFrontPage("tpage");
			const FSharePatience Short(20);
			const int Share = Server::PersonsShare();
			const auto Number = [](const std::string& Address)
			{ return Server::StrangerOf({{Server::RemoteAddress, Address}}); };
			GCalls = 0;
			{
				FTurnsTaken One(Server::StrangersTurns(), Number("2001:db8::1"), Share);
				const Server::FReply Busy = From("2001:db8::2", "/tfew");
				CHECK(Busy.Status == 503 && Has(Busy.Body, "many pages are being asked for") && !Busy.Header("Retry-After").empty() && GCalls == 0);
				CHECK_EQ(From("2001:db8::2", "/").Header(Server::Behind::FrontPage), "1"); // no client's page in its place
				CHECK_EQ(From("2001:db8:0:1::1", "/tpage/x").Status, 200);                 // the same customer's: there is room for a few more of them
				{
					const FTurnsTaken Beside(Server::StrangersTurns(), Number("2001:db8:0:3::1"), Share / 2);
					CHECK(From("2001:db8:0:1::1", "/tpage/x").Status == 503 && From("2001:db8:1::1", "/tpage/x").Status == 200);
				}
				const FTurnsTaken Other(Server::StrangersTurns(), Number("2001:db8:2::1"), Share);
				CHECK_EQ(From("2001:db8:1::1", "/tpage/x").Status, 503);
				CHECK_EQ(Server::Handle("GET", "/api/tpage", "", Sal).Status, 200);
				One.EndOne();
				CHECK_EQ(From("2001:db8:1::1", "/tpage/x").Status, 200);
			}
			CHECK(Server::StrangersTurns().Held() == 0 && Server::SendingTurns().Held() == 0);
		});
		Run("public pages: whoever waits until their own long answers were read holds no turn that others need", []
		{
			const FLoginWorld World(true, {"sale", "tpage"});
			int Status = 0;
			{
				FTurnsTaken Unread(Server::SendingTurns(), Server::StrangerOf({{Server::RemoteAddress, "203.0.113.7"}}), Server::MostSentToOne + Server::PersonsShare());
				std::jthread const Asks([&]
				{ Status = From("203.0.113.7", "/tpage/x").Status; });
				CHECK(Becomes([]
				{ return Server::SendingTurns().Waiting() == 1; }));
				CHECK_EQ(Server::StrangersTurns().Held(), 0);
				Unread.EndOne();
			}
			CHECK_EQ(Status, 200);
			CHECK(Server::StrangersTurns().Held() == 0 && Server::SendingTurns().Held() == 0);
		});
		Run("public pages: one who has any number of networks is sent twice what one may have, all strangers no more than leaves room, and whoever is logged in is answered", []
		{
			const int Each = Server::MostSentToOne + Server::PersonsShare();
			std::vector<Server::FHeldTurn> Held;
			const auto Takes = [&](const Core::FTurnHolder& Who)
			{
				Server::FHeldTurn Turn = Server::TakeSendingTurn(Who, Server::EWhenFull::GoWithout);
				const bool bCame = Turn != nullptr;
				if (bCame)
				{
					Held.push_back(std::move(Turn));
				}
				return bCame;
			};
			// The first address in the network of this number, of so many: written in hexadecimal digits.
			const auto At = [](const char* Before, int Number)
			{ return Server::StrangerOf({{Server::RemoteAddress, std::format("{}{:x}::1", Before, Number)}}); };
			const auto HowMany = [&](const char* Before)
			{
				int Count = 0;
				while (Count < 10'000 && Takes(At(Before, Count + 1)))
				{
					++Count;
				}
				return Count;
			};
			CHECK_EQ(HowMany("2001:db8:5:"), 2 * Each); // one from each network
			CHECK(!Takes(At("2001:db8:5:", 1)) && Takes(At("2001:db8:", 6)) && Takes(Server::StrangerOf({{Server::RemoteAddress, "203.0.113.7"}})) && Takes(7));
			Held.clear();
			{ // two that take what they get leave some for a third
				const FTurnsTaken One(Server::SendingTurns(), At("2001:db8:5:", 1), Each);
				int Count = 0;
				while (Count < Each && Takes(At("2001:db8:5:", 2)))
				{
					++Count;
				}
				CHECK_EQ(Count, Each - (Each / 2)); // of twice as many as one takes, the last quarter is kept back
				CHECK(Takes(At("2001:db8:5:", 3)) && !Takes(At("2001:db8:5:", 3)));
			}
			Held.clear();
			CHECK_EQ(HowMany("2001:db8:"), Server::AnsweringThreads() + Server::MostFirstBeyond); // each of another customer's
			CHECK(!Takes(Server::StrangerOf({{Server::RemoteAddress, "203.0.113.7"}})) && Takes(7) && Takes(8));
			Held.clear();
			CHECK_EQ(Server::SendingTurns().Held(), 0);
		});
		Run("public pages: a sender's name is the same for a network all day, another one on the next, and says nothing of them", []
		{
			const std::string Name = Core::SenderOnDay("203.0.113.7", 20000);
			CHECK(Name.size() == 32 && Name.find_first_not_of("0123456789abcdef") == std::string::npos);
			CHECK_EQ(Core::SenderOnDay("203.0.113.7", 20000), Name);
			CHECK(Core::SenderOnDay("203.0.113.8", 20000) != Name && Core::SenderOnDay("203.0.113.7", 20001) != Name);
			CHECK_EQ(Core::SenderOnDay("2001:db8::1", 20000), Core::SenderOnDay("2001:db8::ffff:2", 20000)); // one household
			CHECK(Core::SenderOnDay("2001:db8:0:1::1", 20000) != Core::SenderOnDay("2001:db8::1", 20000));
		});
		Run("public pages: a route is told who sent a request by that name alone, and answers a sender as often as it says", []
		{
			const FLoginWorld World(true, {"sale", "tpage"});
			const std::string Name = From("203.0.113.7", "/tpage/sender").Body;
			CHECK(Name.size() == 32 && Name == From("203.0.113.7", "/tpage/sender").Body && Name != From("203.0.113.8", "/tpage/sender").Body);
			CHECK_EQ(Server::Handle("GET", "/tpage/sender", "", {}).Body, "");                                    // nobody said where it came from
			CHECK_EQ(Server::Handle("GET", "/api/tpage", "", LogIn("sal", SalPw)).Body, "<p>GET /api/tpage</p>"); // a person has a name already
			GCalls = 0;
			CHECK(From("203.0.113.7", "/tfew").Body == "few" && From("203.0.113.7", "/tfew/other").Status == 200);
			const Server::FReply Refused = From("203.0.113.7", "/tfew");
			CHECK(Refused.Status == 429 && Has(Refused.Body, "too many requests came from here") && GCalls == 2);
			const int Wait = std::stoi(Refused.Header("Retry-After"));
			CHECK(Wait > 3000 && Wait <= 3600);
			CHECK_EQ(From("203.0.113.8", "/tfew").Status, 200);
			// Work done again after a clash counts once: two may ask, and the third may not.
			AsSystem([](FEnv& Env)
			{
				Base::Create(Env["ir.config_parameter"], Env.Vals({{"key", "tpage.clash"}, {"value", "none"}}));
				Env.Commit();
			});
			GClashTries = 0;
			CHECK(From("203.0.113.9", "/tfew/clash").Status == 200 && GClashTries == 2);
			CHECK(From("203.0.113.9", "/tfew").Status == 200 && From("203.0.113.9", "/tfew").Status == 429);
		});
	}

	void FormTests()
	{
		const auto Text = [](const std::string& Kind, const std::string& Body)
		{
			std::string Out;
			for (const Core::FFormField& Field : Server::ReadForm(Kind, Body))
			{
				Out += Field.Name + "=" + Field.Value + (Field.FileName.empty() ? "" : " (" + Field.FileName + ", " + Field.ContentType + ")") + "\n";
			}
			return Out;
		};
		const auto Refused = [](const std::string& Kind, const std::string& Body)
		{
			try
			{
				Server::ReadForm(Kind, Body);
			}
			catch (const Server::FProblem& Problem)
			{
				return Problem.Status() == 400;
			}
			return false;
		};
		Run("public pages: a form as a browser writes it is read into its fields", [&]
		{
			CHECK(Server::IsFormKind(Written) && Server::IsFormKind("Multipart/Form-Data; boundary=x") && Server::IsFormKind(Written + " ; charset=UTF-8"));
			CHECK(!Server::IsFormKind("") && !Server::IsFormKind("text/plain") && !Server::IsFormKind("application/json") && !Server::IsFormKind("text/plain; " + Written));
			CHECK_EQ(Text(Written, ""), "");
			CHECK_EQ(Text(Written, "name=Ann+Lee&&note=a%26b%3Dc%0D%0Ad&empty=&bare&name=second"), "name=Ann Lee\nnote=a&b=c\r\nd\nempty=\nbare=\nname=second\n");
			CHECK_EQ(Text(Written, "caf%C3%A9=%C3%A9"), "caf\xC3\xA9=\xC3\xA9\n");
			for (const char* Bad : {"=x", "a=%00", "a%00=x", "a=%FF", "%FF=x"})
			{
				CHECK(Refused(Written, Bad));
			}
			CHECK(Text(Written, std::string(Server::LongestFieldName, 'n') + "=x").size() == Server::LongestFieldName + 3 && Refused(Written, std::string(Server::LongestFieldName + 1, 'n') + "=x"));
			std::string Many;
			for (size_t Index = 0; Index < Server::MostFormFields; ++Index)
			{
				Many += "a=1&";
			}
			CHECK(Server::ReadForm(Written, Many).size() == Server::MostFormFields && Refused(Written, Many + "a=1"));
		});
		Run("public pages: a form with files is read whole or refused, and a file's name is no path", [&]
		{
			const std::string End = "--cut--\r\n";
			CHECK_EQ(Text(InParts, Part("name=\"name\"", "Ann") + Part("name=\"cv\"; filename=\"cv.pdf\"", std::string("a\0\xFF", 3), "application/pdf") + End), "name=Ann\ncv=" + std::string("a\0\xFF", 3) + " (cv.pdf, application/pdf)\n");
			CHECK_EQ(Text(InParts, Part("name=\"cv\"; filename=\"C:\\files\\..\\cv.pdf\"", "x") + Part("name=\"cv\"; filename=\"../../etc/passwd\"", "x", std::string(101, 'k')) + Part("name=\"cv\"; filename=\"..\"", "x") + End),
			         "cv=x (cv.pdf, application/octet-stream)\ncv=x (passwd, application/octet-stream)\ncv=x (file, application/octet-stream)\n");
			for (const char* const Hidden : {"%1e%2e", "%1e%2e%2e", "%2e%1e%2e", "%2e%2e%0a", " %1e%2e%2e"}) // a control character in it does not hide what is left without it
			{
				CHECK_EQ(Server::ReadForm(InParts, Part("name=\"cv\"; filename*=UTF-8''" + std::string(Hidden), "x") + End).at(0).FileName, "file");
			}
			CHECK_EQ(Text(InParts, Part("name=\"cv\"; filename=\"\"", "", "application/octet-stream") + Part("name=\"note\"", "") + Part("name=\"kind\"", "x", "text/plain") + End), "note=\nkind=x\n"); // no file was chosen
			CHECK_EQ(Server::ReadForm(InParts, Part("name=\"kind\"", "x", "text/plain") + End).at(0).ContentType, "");
			CHECK_EQ(Server::ReadForm(InParts, Part("name=\"cv\"; filename=\"" + std::string(300, 'n') + "\"", "x") + End).at(0).FileName.size(), Server::LongestFieldName);
			CHECK(Refused(InParts, Part("name=\"name\"", "Ann"))); // it breaks off
			CHECK(Refused("multipart/form-data", Part("name=\"name\"", "Ann") + End));
			CHECK(Refused(InParts, "") && Refused(InParts, "name=Ann"));
			// A line of a part's head is as long as one of a request may be, the first and every other: each of its words is kept.
			const auto WithLine = [&](size_t Letters)
			{ return "--cut\r\nContent-Disposition: form-data; name=\"note\"\r\nX-Other: " + std::string(Letters, 'x') + "\r\n\r\nhello\r\n" + End; };
			CHECK_EQ(Text(InParts, WithLine(8192 - 9)), "note=hello\n");
			CHECK(Refused(InParts, WithLine(8193 - 9)));
			CHECK(Refused(InParts, Part("name=\"\"", "x") + End) && Refused(InParts, Part("name=\"note\"", "\xFF") + End));
			std::string Many;
			for (size_t Index = 0; Index < Server::MostFormFields; ++Index)
			{
				Many += Part("name=\"a\"", "1");
			}
			CHECK(Server::ReadForm(InParts, Many + End).size() == Server::MostFormFields && Refused(InParts, Many + Part("name=\"a\"", "1") + End));
		});
		Run("public pages: a route that takes forms is given their fields, and only from a page of this server", []
		{
			const FLoginWorld World(true, {"sale", "tpage"});
			std::string ErrorText;
			Server::FServer Server;
			Server.TrustProxies({"127.0.0.1"});
			CHECK(Server.Start("127.0.0.1", 0, ErrorText));
			const std::string Own = "http://127.0.0.1:" + std::to_string(Server.Port());
			const auto Send = [&](const std::string& Path, const std::string& Body, const std::string& Kind = Written, const std::string& Page = "own", Server::FHeaders More = {})
			{
				if (!Page.empty())
				{
					More.emplace_back("Origin", Page == "own" ? Own : Page);
				}
				return Server::Request("127.0.0.1", Server.Port(), "POST", Path, Body, More, Kind);
			};
			const FJsonDoc Said = JsonOf(Send("/tform/x", "name=Ann&note=hello"));
			CHECK_EQ(Said.dump(), R"({"body":"","fields":[["name","Ann","",""],["note","hello","",""]],"file":false,"name":"Ann"})");
			const std::string Files = Part(R"(name="name"; filename="cv.pdf")", std::string(90000, 'x'), "application/pdf") + "--cut--\r\n"; // more than a stranger may send of JSON
			const FJsonDoc Large = JsonOf(Send("/tform", Files, InParts));
			CHECK(Large["fields"].dump() == R"([["name","90000","cv.pdf","application/pdf"]])" && Large["file"] == true && Server::LargeForms().Held() == 0);
			CHECK_EQ(Send("/tform", Part("name=\"name\"", "Ann") + "--cut--\r\n", InParts).Body, R"({"body":"","fields":[["name","Ann","",""]],"file":false,"name":"Ann"})");
			CHECK_EQ(Send("/tform", Part("name=\"name\"", "Ann"), InParts).Status, 400); // it does not end
			// JSON is taken as ever, and is no form.
			CHECK_EQ(Send("/tform", "{\"a\": 1}", "application/json", "").Body, R"({"body":"{\"a\": 1}","fields":[],"file":false,"name":"none"})");
			// A page elsewhere, a page that does not say what it is (a frame without an origin), and no page at all.
			for (const char* Page : {"https://elsewhere.example", "null", ""})
			{
				CHECK_EQ(Send("/tform", "name=Ann", Written, Page).Status, 403);
				CHECK_EQ(Send("/tform", Files, InParts, Page).Status, 403);
			}
			CHECK_EQ(Send("/tform", "name=" + std::string(100000 - 5, 'x')).Status, 200);
			const Server::FReply TooLarge = Send("/tform", "name=" + std::string(100000 - 4, 'x'));
			CHECK(TooLarge.Status == 413 && Has(TooLarge.Body, "the form is too large"));
			for (const char* Elsewhere : {"/tpage", "/nothing", "/", "/api/tpage", "/api/session/login", "/api/models/res.users/search"}) // none takes any
			{
				CHECK_EQ(Send(Elsewhere, "name=Ann").Status, 415);
			}
			CHECK_EQ(Send("/tform", "=x").Status, 400);
			CHECK_EQ(Send("/tform", "name=Ann", "text/plain").Status, 415);
			// A sender who may not ask again is told before the form is read; a proxy that is trusted says who it is.
			const auto SendAs = [&](const char* Address)
			{ return Send("/tfew", "a=1", Written, "own", {{"X-Forwarded-For", Address}}).Status; };
			CHECK_EQ(SendAs("198.51.100.1"), 200);
			CHECK_EQ(SendAs("198.51.100.1"), 200); // the second is the last it may send
			CHECK_EQ(SendAs("198.51.100.1"), 429);
			CHECK_EQ(SendAs("198.51.100.2"), 200);
			const Server::FHeaders Asker = {{Server::RemoteAddress, "198.51.100.1"}};
			CHECK(Server::Handle("GET", "/tfew", "", Asker).Status == 429);
		});
		Run("public pages: a form counts for the memory it takes, its fields too, and where that is not there nothing is done", []
		{
			const FLoginWorld World(true, {"sale", "tpage"});
			const std::string Body = "name=" + std::string(100000 - 5, 'x');
			const auto SendWith = [&](size_t Room)
			{
				Core::GWholeMemoryLimit = Core::FMemoryShare::AllHeld() + Room;
				const Server::FReply Said = Server::Handle("POST", "/tform", Body, {{Server::BodyKind, Written}, {Server::RemoteAddress, "203.0.113.7"}});
				Core::GWholeMemoryLimit = 0;
				return Said;
			};
			const size_t Before = Core::FMemoryShare::AllHeld();
			const Server::FReply Full = SendWith((2 * Body.size()) - 1);
			CHECK(Full.Status == 503 && Has(Full.Body, "holding as much as it may") && !Full.Header("Retry-After").empty());
			CHECK_EQ(SendWith(size_t{16} * 1024 * 1024).Status, 200);
			CHECK(Becomes([&]() noexcept
			{ return Core::FMemoryShare::AllHeld() == Before; }));
		});
		Run("public pages: only so many large forms are read at once, and few of one network", []
		{
			const FLoginWorld World(true, {"sale", "tpage"});
			std::string ErrorText;
			Server::FServer Server;
			Server.TrustProxies({"127.0.0.1"});
			CHECK(Server.Start("127.0.0.1", 0, ErrorText));
			const std::string Own = "http://127.0.0.1:" + std::to_string(Server.Port());
			static constexpr size_t Length = 90000;
			Server::SetLargeBodyStretch(std::chrono::minutes(10)); // so slow a form is not waited for else
			// Forms that arrive a letter at a time until all may end.
			std::mutex Mutex;
			std::vector<BIO*> Slow;
			std::atomic<bool> bEnd = false;
			std::thread Dripping([&]
			{
				for (; !bEnd; std::this_thread::sleep_for(std::chrono::milliseconds(20)))
				{
					const std::scoped_lock<std::mutex> Lock(Mutex);
					for (BIO* const One : Slow)
					{
						BIO_write(One, "x", 1);
					}
				}
			});
			const auto AtOnce = [&](const std::string& Address, Server::FHeaders Who = {})
			{
				Who.insert(Who.end(), {{"Origin", Own}, {"X-Forwarded-For", Address}});
				return Server::Request("127.0.0.1", Server.Port(), "POST", "/tform", "name=" + std::string(Length, 'x'), Who, Written).Status;
			};
			const auto Hold = [&](const std::string& Address)
			{
				BIO* const Connection = BIO_new_connect(("127.0.0.1:" + std::to_string(Server.Port())).c_str());
				CHECK_EQ(BIO_do_connect(Connection), 1);
				const std::string Head = "POST /tform HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\nOrigin: http://127.0.0.1\r\nX-Forwarded-For: " + Address + "\r\nContent-Type: " + Written + "\r\nContent-Length: " + std::to_string(Length) + "\r\n\r\nname=";
				BIO_write(Connection, Head.data(), NumberAs<int>(Head.size()));
				const std::scoped_lock<std::mutex> Lock(Mutex);
				Slow.push_back(Connection);
				while (Server::LargeForms().Held() < NumberAs<int>(Slow.size()))
				{
					std::this_thread::sleep_for(std::chrono::milliseconds(5));
				}
			};
			Hold("198.51.100.1");
			CHECK_EQ(AtOnce("198.51.100.1"), 200);
			Hold("198.51.100.1");
			CHECK(AtOnce("198.51.100.1") == 503 && AtOnce("198.51.100.2") == 200);
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			CHECK_EQ(AtOnce("198.51.100.1", Sal), 200); // somebody who is logged in takes a turn of their own, whoever else is there
			for (const char* Address : {"198.51.100.2", "198.51.100.2", "198.51.100.3", "198.51.100.3", "198.51.100.4", "198.51.100.4"})
			{
				Hold(Address);
			}
			CHECK_EQ(AtOnce("198.51.100.5"), 503);
			CHECK_EQ(Server::Request("127.0.0.1", Server.Port(), "POST", "/tform", "name=Ann", {{"Origin", Own}, {"X-Forwarded-For", "198.51.100.5"}}, Written).Status, 200); // a small one waits for nobody
			bEnd = true;
			Dripping.join();
			for (BIO* const One : Slow)
			{ // it leaves without the rest: its turn comes free all the same
				BIO_free_all(One);
			}
			while (Server::LargeForms().Held() > 0)
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(5));
			}
			CHECK_EQ(AtOnce("198.51.100.5"), 200);
			{ // the networks of one customer are read half of all there are, and the rest is for others
				std::vector<std::unique_ptr<FTurnsTaken>> Theirs;
				for (const char* Network : {"2001:db8:5:1::1", "2001:db8:5:2::1"})
				{
					Theirs.push_back(std::make_unique<FTurnsTaken>(Server::LargeForms(), Server::StrangerOf({{Server::RemoteAddress, Network}}), 2));
				}
				CHECK(AtOnce("2001:db8:5:3::1") == 503 && AtOnce("2001:db8:6::1") == 200);
			}
			Server::SetLargeBodyStretch(std::chrono::milliseconds(0)); // each piece is late: a stranger's form is held to the pace as well
			CHECK_EQ(AtOnce("198.51.100.5"), 408);
			CHECK_EQ(Server::Request("127.0.0.1", Server.Port(), "POST", "/tform", std::string(Length, 'x'), {{"Origin", Own}}, InParts).Status, 408); // also before its first part has come
			Server::SetLargeBodyStretch(Server::FBodyPace::Stretch);
		});
	}

	void KeptTests()
	{
		Run("public pages: an answer says for how long it is kept when it is a public page that was found, and no other does", []
		{
			const FLoginWorld World(true, {"sale", "tpage"});
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const auto Kept = [](const std::string& Path, const std::string& Method = "GET", const Server::FHeaders& In = {})
			{ return Server::Handle(Method, Path, "", In).Header("cache-control"); };
			CHECK_EQ(Kept("/tpage/x"), "public, max-age=60");
			CHECK_EQ(Kept("/tpage/x", "HEAD"), "public, max-age=60");
			CHECK_EQ(Kept("/tpage/status/399"), "public, max-age=60");
			CHECK_EQ(Kept("/tpage/status/400"), "");
			CHECK_EQ(Kept("/tpage/x", "POST"), "");
			CHECK_EQ(Kept("/api/tpage", "GET", Sal), ""); // what a person is given
			// Over the network an answer that says nothing is not kept, and one that does says so once.
			std::string ErrorText;
			Server::FServer Server;
			CHECK(Server.Start("127.0.0.1", 0, ErrorText));
			const auto Get = [&](const std::string& Path, const Server::FHeaders& In = {})
			{ return Server::Request("127.0.0.1", Server.Port(), "GET", Path, "", In); };
			const auto Count = [](const Server::FReply& Reply, const std::string& Name)
			{ return std::ranges::count_if(Reply.Headers, [&](const auto& One)
			  { return Core::Lower(One.first) == Name; }); };
			const Server::FReply Page = Get("/tpage/x");
			const Server::FReply Plain = Get("/tpage/plain");
			const Server::FReply Persons = Get("/api/tpage", Sal);
			const Server::FReply Json = Get("/api/tpage/json", Sal);
			const Server::FReply RulesOf = Get("/tpage/ruled");
			CHECK(Page.Header("Cache-Control") == "public, max-age=60" && Plain.Header("Cache-Control") == "no-store" && Persons.Header("Cache-Control") == "no-store");
			for (const char* Name : {"cache-control", "content-security-policy", "x-frame-options", "referrer-policy", "x-content-type-options"})
			{
				CHECK(Count(Page, Name) == 1 && Count(Plain, Name) == 1 && Count(Persons, Name) == 1 && Count(RulesOf, Name) == 1);
			}
			CHECK(Page.Header("Content-Security-Policy") == Server::UsualPageRules && Persons.Header("Content-Security-Policy") == Server::UsualPageRules && Json.Header("Content-Security-Policy").empty());
			CHECK_EQ(RulesOf.Header("Content-Security-Policy"), "default-src 'self'; img-src data:; object-src 'none'; base-uri 'none'; form-action 'self'; frame-ancestors 'self'");
			CHECK(RulesOf.Header("X-Frame-Options") == "SAMEORIGIN" && RulesOf.Header("Referrer-Policy") == "strict-origin");
		});
	}

	void FrontPageTests()
	{
		Run("public pages: the app an administrator chose answers the server's own address, and the client keeps one of its own", []
		{
			namespace fs = std::filesystem;
			const FLoginWorld World(true, {"sale", "tpage", "tpageother"});
			const fs::path Folder = OwnTempPath("front_page");
			fs::remove_all(Folder);
			fs::create_directories(Folder);
			std::ofstream(Folder / "index.html") << "<title>The client</title>";
			std::string ErrorText;
			Server::FServer Server;
			CHECK(Server.ServeClient(Folder.string(), ErrorText) && Server.Start("127.0.0.1", 0, ErrorText));
			const auto Get = [&](const std::string& Path, const std::string& Method = "GET", const std::string& Host = "")
			{ return Server::Request("127.0.0.1", Server.Port(), Method, Path, "", Host.empty() ? Server::FHeaders() : Server::FHeaders{{"Host", Host}}); };
			const auto IsClient = [&](const std::string& Path)
			{
				const Server::FReply Reply = Get(Path);
				return Reply.Status == 200 && Has(Reply.Body, "The client") && Reply.Header("Cache-Control") == "no-cache" && Reply.Header("Content-Security-Policy") == Server::UsualPageRules && Has(Reply.Header("Content-Type"), "text/html");
			};
			CHECK(IsClient("/") && IsClient("/web") && IsClient("/web/")); // nothing is chosen
			CHECK(Get("/web/tpage").Status == 404 && Get("/webs").Status == 404);
			CHECK(Get("/web", "HEAD").Status == 200 && Get("/web", "HEAD").Header("Content-Security-Policy") == Server::UsualPageRules);
			ChooseFrontPage("tpageother"); // which has no such page
			CHECK(IsClient("/"));
			ChooseFrontPage("tpage");
			const Server::FReply Page = Get("/");
			CHECK(Page.Status == 200 && Page.Body == "<p>GET /</p>" && Page.Header("Cache-Control") == "public, max-age=60" && Page.Header(Server::Behind::FrontPage).empty());
			CHECK(Get("/?a=1").Body == "<p>GET /?a=1</p>" && Get("/", "HEAD").Header("Cache-Control") == "public, max-age=60");
			CHECK(Get("/?lost").Status == 404 && Has(Get("/?lost").Body, "<p>GET")); // the app's own word, not the client's page
			CHECK_EQ(Get("/", "GET", "elsewhere.example").Status, 403);
			CHECK(IsClient("/web") && IsClient("/index.html"));
			// Who comes back from signing in at a mail provider brings what only the client may see.
			CHECK(IsClient("/?state=s&code=c") && IsClient("/?error=no&state=s"));
			CHECK(!IsClient("/?state=s") && !IsClient("/?code=c&statement=s"));
			CHECK_EQ(Server::Request("127.0.0.1", Server.Port(), "POST", "/", "{}").Status, 404);
			AsSystem([](FEnv& Env)
			{
				CHECK_EQ(NamesOf(Base::Search(Env["ir.module.module"], FDomain{{"front_page", ST_EQ, true}})), FStrings{"tpage"});
			});
			CHECK(Host::Uninstall("tpage", ErrorText));
			CHECK(IsClient("/"));
			Server.Stop();
			fs::remove_all(Folder);
		});
		Run("public pages: a route that says what no route may refuses its app", []
		{
			const st_host_api& Api = Core::FRuntime::AppApi();
			constexpr auto Answer = [](st_env*, const st_route_request*, st_route_reply*) noexcept {};
			const auto Define = [&](const std::string& Prefix, uint32_t Flags, uint64_t Bytes, uint32_t Most, uint32_t Seconds, st_route_fn With)
			{
				Core::FAppDef App;
				App.Name = "tpagebad";
				const Core::FOpenDefinition Open(App, Core::FOpenDefinition::EAsked::Code);
				Api.def_public_route(Core::AppSide<st_appdef>(&App), Prefix.data(), Prefix.size(), Flags, Bytes, Most, Seconds, With);
				CHECK(App.Error.empty() == (App.Routes.size() == 1));
				return App.Error.empty() ? "taken" : App.Error;
			};
			constexpr uint64_t Largest = uint64_t{10} * 1024 * 1024;
			CHECK(Define("/a", 0, 0, 0, 0, Answer) == "taken" && Define("/a", uint32_t{ST_ROUTE_FRONT_PAGE} | uint32_t{ST_ROUTE_FORMS}, Largest, 1, 86400, Answer) == "taken" && Define("/a", ST_ROUTE_FORMS, 1, 5, 1, Answer) == "taken");
			CHECK(Has(Define("a", 0, 0, 0, 0, Answer), "a clean path prefix") && Has(Define("/a", 0, 0, 0, 0, nullptr), "a clean path prefix"));
			CHECK(Has(Define("/a", 4, 0, 0, 0, Answer), "a public route takes forms of"));
			CHECK(Has(Define("/a", ST_ROUTE_FORMS, 0, 0, 0, Answer), "1 byte to 10 MB") && Has(Define("/a", ST_ROUTE_FORMS, Largest + 1, 0, 0, Answer), "1 byte to 10 MB") && Has(Define("/a", 0, 1, 0, 0, Answer), "1 byte to 10 MB"));
			CHECK(Has(Define("/a", 0, 0, 1, 0, Answer), "limits a sender") && Has(Define("/a", 0, 0, 0, 1, Answer), "limits a sender") && Has(Define("/a", 0, 0, 1, 86401, Answer), "limits a sender"));
		});
	}

	void ServerPublicPageTestsEach()
	{
		PageRuleTests();
		SenderTests();
		FormTests();
		KeptTests();
		FrontPageTests();
	}
} // namespace

extern const FArea ServerPublicPageTests;
constinit const FArea ServerPublicPageTests("public pages", {&AppTpage, &AppTpageOther}, ServerPublicPageTestsEach);
