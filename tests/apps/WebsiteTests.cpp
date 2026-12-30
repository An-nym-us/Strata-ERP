// The website app (apps/website): who reads a page and who arranges it, publishing with its history, what all pages share, and
// the addresses the public asks for. What a page may hold is in WebsiteContentTests.cpp, how it is drawn in
// WebsiteDrawingTests.cpp.
#include "WebsiteWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace WebsiteTests;

// What an app that builds on the website does wrong: for one page, asking who may arrange it ends in a mistake of its own.
constexpr int64_t FaultyPage = 987654;

struct FWebsiteFault : TModel<FWebsiteFault>
{
	STRATA_MODEL_CLASS(FWebsiteFault)
	static constexpr auto _inherit = "website.page.version";

	STRATA_METHOD("_require_editor", RequireEditor)
	void RequireEditor_Implementation(FSuper Super, int64_t Page)
	{
		if (Page == FaultyPage)
		{
			throw std::runtime_error("the drawing board is gone");
		}
		Super(Page);
	}
};

STRATA_STATIC_APP(AppTwebfault, "twebfault", "1.0", "website")
{
	App.Register<FWebsiteFault>();
}

static constexpr TMethod<void()> MakeFirstPage{"_make_first_page"}, MakeWebsite{"_make_website"};

namespace
{
	void ReadingTests()
	{
		Run("website: a visitor reads a published page and no other, whoever they are signed in as", []
		{
			const FWebsiteWorld World;
			CHECK_EQ(Visit("/site").Status, 404);
			CHECK_EQ(Visit("/site", World.Writer).Status, 404); // the public address answers as the public, an editor too
			World.Release(World.Home, WorkOn(World.Writer, World.Home).at("content"), 0);
			for (const char* const Path : {"/site", "/site/"})
			{
				const Server::FReply Page = Visit(Path);
				CHECK_EQ(Page.Status, 200);
				CHECK(Has(Page.Body, "<title>Home</title>") && Has(Page.Body, "Your name") && Has(Page.Body, "/site/assets/theme/1f5c4a-"));
				CHECK(!Has(Page.Body, "data-section") && !Has(Page.Body, "data-item") && !Has(Page.Body, "data-words") && !Has(Page.Body, "data-label") && !Has(Page.Body, "data-part") && !Has(Page.Body, "data-entry"));
				CHECK(!Has(Page.Body, "data-line") && !Has(Page.Body, "data-long") && !Has(Page.Body, "data-number") && !Has(Page.Body, "data-picture") && !Has(Page.Body, "typed-words"));
			}
			CHECK_EQ(Visit("/site", World.Reader).Status, 200);
			CHECK_EQ(Visit("/site", {{Server::QueryString, "from=a&b=/site/none"}}).Status, 200);
			CHECK_EQ(Visit("/site/assets/site.js", {{Server::QueryString, "12345678"}}).Status, 200);
			CHECK_EQ(Server::Handle("HEAD", "/site", "", {}).Status, 200);
			CHECK_EQ(Server::Handle("POST", "/site", "", {}).Status, 405);
		});

		Run("website: once chosen as the server's front page it answers there too, and the program stays at its own address", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, WorkOn(World.Writer, World.Home).at("content"), 0);
			CHECK(!Has(Visit("/").Body, "<header class=\"head"));
			CHECK(!Has(Visit("/robots.txt").Body, "Allow: /$"));
			AsSystem([](FEnv& Env)
			{
				Env.SetSetting("front_page_id", FValue::Ref(Base::Search(Env["ir.module.module"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "website"}}).Id()));
				Env.Commit();
			});
			for (const Server::FHeaders& More : {Server::FHeaders(), Server::FHeaders{{Server::QueryString, "from=a"}}})
			{
				const Server::FReply Front = Visit("/", More);
				CHECK_EQ(Front.Status, 200);
				CHECK_EQ(Front.Body, Visit("/site").Body);
			}
			CHECK_EQ(Server::Handle("POST", "/", "", {}).Status, 404);
			CHECK(!Has(Visit("/web").Body, "<header class=\"head"));
			CHECK(Visit("/robots.txt").Body.starts_with("User-agent: *\nAllow: /site\nAllow: /$\nDisallow: /\n"));
		});

		Run("website: a page says what may be loaded into it and shown around it, and holds no script and no style of its own", []
		{
			const FWebsiteWorld World;
			const std::string OnPages = "default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self'; font-src 'self'; object-src 'none'; base-uri 'none'; form-action 'self'; frame-ancestors 'self'";
			const std::string OnFiles = "default-src 'none'; style-src 'self'; object-src 'none'; base-uri 'none'; form-action 'self'; frame-ancestors 'self'";
			World.Release(World.Home, GoodContent(), 0);
			const auto Expect = [](const char* Path, const std::string& Policy, const char* Kept)
			{
				const Server::FReply Answer = Visit(Path);
				CHECK_EQ(Answer.Header("Content-Security-Policy"), Policy);
				CHECK_EQ(Answer.Header("X-Frame-Options"), std::string("SAMEORIGIN"));
				CHECK_EQ(Answer.Header("Referrer-Policy"), std::string("strict-origin-when-cross-origin"));
				CHECK_EQ(Answer.Header("Cache-Control"), std::string(Kept));
				return Answer.Body;
			};
			const char* const ForGood = "public, max-age=31536000, immutable";
			for (const char* const Path : {"/site", "/site/none"})
			{
				const std::string Page = Expect(Path, OnPages, std::string_view(Path) == "/site" ? "no-cache" : "" /* the server keeps no refusal */);
				CHECK(!Has(Page, "<style") && !Has(Page, " style="));
				CHECK(Has(Page, "<script src=\"/site/assets/site.js?") && Page.find("<script") == Page.rfind("<script")); // the website's own, and no other
			}
			Expect("/site/assets/site.css", OnFiles, "no-cache");
			Expect("/site/assets/site.js", OnFiles, "no-cache");
			Expect("/site/assets/icon/tick.svg", OnFiles, ForGood);
			Expect("/site/assets/theme/1f5c4a-8fb996-f2b441-fbf7ee-1b2a26-georgia-segoe-14-48.css", OnFiles, "no-cache");
			Expect("/site/assets/art/1f5c4a-8fb996-f2b441-fbf7ee-1b2a26/bike.svg", OnFiles, ForGood);
			// A film or a map opens in a tab of its own, so a page with one may do no more than any other.
			int Based = 0;
			for (const char* const Type : {"film", "map"})
			{
				++Based;
				World.Release(World.Home, PageOf(FJsonDoc::array({PieceOf(Type)})), Based);
				Expect("/site", OnPages, "no-cache");
			}
		});

		Run("website: a browser keeps a file of the website for good only by the address of the version it was given", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			const std::string Page = Visit("/site").Body;
			for (const std::string File : {"/site/assets/site.css", "/site/assets/site.js", "/site/assets/theme/1f5c4a-8fb996-f2b441-fbf7ee-1b2a26-georgia-segoe-14-48.css"})
			{
				const size_t At = Page.find(File + "?");
				CHECK(At != std::string::npos);
				const std::string Version = At == std::string::npos ? std::string() : Page.substr(At + File.size() + 1, 8);
				const auto Kept = [&](const std::string& Asked)
				{
					const Server::FReply Answer = Visit(File, {{Server::QueryString, Asked}});
					CHECK(Answer.Status == 200 && !Answer.Body.empty() && Has(Answer.Header("Content-Security-Policy"), "default-src 'none'"));
					return Answer.Header("Cache-Control");
				};
				CHECK_EQ(Kept(Version), std::string("public, max-age=31536000, immutable"));
				CHECK_EQ(Kept("00000000"), std::string("no-cache")); // a page of another server, which is upgraded already or not yet
				CHECK_EQ(Kept(""), std::string("no-cache"));
			}
		});

		Run("website: where there is no page, a page says so", []
		{
			const FWebsiteWorld World;
			const std::string Assets = "/site/assets/";
			const std::string Art = Assets + "art/1f5c4a-8fb996-f2b441-fbf7ee-1b2a26";
			FStrings Nowhere = {"/site/none", "/site/assets", "/site/A", "/site/a//b", "/site//a", "/site/a%20b", "/site/a%00b", "/site/\xff", "/site/assets/picture/" + std::string(32, '\xff')};
			for (const char* const Name : {"", "none.css", "site.css/", "icon/none.svg", "icon/tick", "icon/.svg", "icon.svg", "picture/1", "art/none/bike.svg", "art/.svg", "art/bike.svg", "art.svg", "art/1F5C4A-8fb996-f2b441-fbf7ee-1b2a26/bike.svg", "art/1f5c4a-8fb996-f2b441-fbf7ee-1b2a2/bike.svg",
			                               "icon/tick.png", "none/tick.svg", "bar/1f5c4a-8fb996-f2b441-fbf7ee-1b2a26/bike.svg", "theme/1f5c4a-8fb996-f2b441-fbf7ee-1b2a26-georgia-segoe-14-48.txt", "other/1f5c4a-8fb996-f2b441-fbf7ee-1b2a26-georgia-segoe-14-48.css"})
			{
				Nowhere.push_back(Assets + Name);
			}
			for (const char* const Name : {"/none.svg", "/bike", "/bike.png", ".svg", "/.svg", "-1b2a26/bike.svg"})
			{
				Nowhere.push_back(Art + Name);
			}
			for (const std::string& Path : Nowhere)
			{
				const Server::FReply Answer = Visit(Path);
				CHECK_EQ(Answer.Status, 404);
				CHECK(Has(Answer.Body, "There is no page here</h1>") && Has(Answer.Body, "href=\"/site\"") && Has(Answer.Body, ">To the front page</a>"));
			}
		});
	}

	void ContentTests()
	{
		Run("website: after the lines of a list, what is wrong further on is said of the item and not of its last line", []
		{
			const FWebsiteWorld World;
			const FJsonDoc Ticks = PageOf(ParseJson(R"([{"type": "ticks", "list": [{"title": "Light"}, {"title": "Quiet"}], "icon": "dragon"}])"));
			CHECK_EQ(Keep(World.Writer, World.Home, Ticks).Error(), std::string("Section 1, item 1: \"icon\" cannot be \"dragon\"."));
		});

		Run("website: a link leads to a host in any letters, and holds nothing no keyboard types", []
		{
			const FWebsiteWorld World;
			const auto Answer = [&](const std::string& Link)
			{ return Keep(World.Writer, World.Home, Saying(FJsonDoc::array({{{"t", "here"}, {"to", Link}}}))).Status; };
			CHECK_EQ(Answer("https://\xc3\xa9t\xc3\xa9.example.com/"), 200);
			CHECK_EQ(Answer("https://-example.com/"), 422);
			CHECK_EQ(Answer("/a\x7f"), 422);
		});

		Run("website: a question offers the lines that say something, and no empty one between or behind them", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, PageOf(ParseJson(R"([{"type": "form", "list": [{"title": "Size", "kind": "one", "choices": "\nSmall\n \t\n\nLarge\n"}, {"title": "Extras", "kind": "many", "choices": "\nBell\n \t\n\nLock\n"}]}])")), 0);
			const std::string Body = Visit("/site").Body;
			CHECK(Has(Body, "</option><option>Small</option><option>Large</option></select>"));
			CHECK(Has(Body, R"(<label class="tick"><input type="checkbox" value="Bell"><span>Bell</span></label><label class="tick"><input type="checkbox" value="Lock"><span>Lock</span></label></fieldset>)"));
		});

		Run("website: the name of a page that stands on it as well is one text to translate", []
		{
			const FWebsiteWorld World;
			const FRemote Drawn = AskAs(World.Writer, "POST", "/api/website/draw", {{"page", World.Home}, {"content", Saying(ParseJson(R"([{"t": "Home"}])"))}, {"language", "fr"}});
			CHECK_EQ(Drawn.Error(), std::string());
			CHECK(Drawn.Body["words"]["page"] == ParseJson(R"(["Home"])"));
		});

		Run("website: a mistake in an app is no refusal when a page is drawn, and nobody is told its words", []
		{
			const FWebsiteWorld World;
			std::string Why;
			CHECK(Install({"twebfault"}, &Why));
			CHECK_EQ(Why, std::string());
			const Server::FHeaders Writer = LogIn("sal", SalPw);
			CHECK_EQ(Draw(Writer, World.Home, GoodContent()).Status, 200);
			const FRemote Broken = Draw(Writer, FaultyPage, GoodContent());
			CHECK(Broken.Status == 500 && !Has(Broken.Body.dump(), "drawing board"));
		});
	}

	void RightsTests()
	{
		Run("website: who has not the role is refused by every method, by the drawing and by the generic routes", []
		{
			const FWebsiteWorld World;
			const st_id Home = World.Home;
			const std::string Content = GoodContent().dump();
			CHECK_EQ(Keep(World.Writer, Home, GoodContent()).Status, 200);
			const std::vector<std::pair<const char*, FJsonDoc>> Methods = {{"work_on", FJsonDoc::array({Home})}, {"keep_draft", FJsonDoc::array({Home, Content, 0, ""})}, {"drop_draft", FJsonDoc::array({Home, ""})}, {"publish", FJsonDoc::array({Home, "", 0})}, {"content_of", FJsonDoc::array({Home, 1})}};
			for (const auto& [Method, Args] : Methods)
			{ // the versions are a model that is not there for them
				CHECK_EQ(Ask(World.Reader, Method, Args).Status, 404);
				CHECK_EQ(Ask({}, Method, Args).Status, 401);
			}
			{ // and the methods refuse by themselves, however they are reached
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.Nia);
				const FRecordset Versions = FEnv(Handle.get())["website.page.version"];
				CHECK_ACCESS("Only an editor of the website", Versions.CallDynamic("work_on", {Home}));
				CHECK_ACCESS("Only an editor of the website", Versions.CallDynamic("keep_draft", {Home, Content, 0, ""}));
				CHECK_ACCESS("Only an editor of the website", Versions.CallDynamic("drop_draft", {Home, ""}));
				CHECK_ACCESS("Only an editor of the website", Versions.CallDynamic("publish", {Home, "", 0}));
				CHECK_ACCESS("Only an editor of the website", Versions.CallDynamic("content_of", {Home, 1}));
				CHECK_ACCESS("Only an editor of the website", FEnv(Handle.get())["website.page"].CallDynamic("take_down"));
				CHECK_ACCESS("Only an editor of the website", FEnv(Handle.get())["website.page"].CallDynamic("make_front_page"));
			}
			const FJsonDoc Ids = FJsonDoc::array({Home});
			CHECK_EQ(Draw(World.Reader, Home, GoodContent()).Status, 403);
			CHECK_EQ(Draw({}, Home, GoodContent()).Status, 401);
			CHECK_EQ(On(World.Reader, "website.page", "create", {{"values", {{"name", "Mine"}}}}).Status, 403);
			CHECK(On(World.Reader, "website.page", "write", {{"ids", Ids}, {"values", {{"is_published", true}}}}).Status != 200);
			CHECK(On(World.Reader, "website.page", "unlink", {{"ids", Ids}}).Status != 200);
			CHECK_EQ(On(World.Reader, "website.page.version", "search", FJsonDoc::object()).Status, 404);
			CHECK_EQ(Visit("/site").Status, 404); // nothing of it was done
		});

		Run("website: what all pages share is arranged by an editor alone, and by publishing alone", []
		{
			const FWebsiteWorld World;
			FJsonDoc Renamed = World.Shared();
			Renamed["header"]["name"] = "Mill Bikes";
			const std::string Text = Renamed.dump();
			const std::vector<std::pair<const char*, FJsonDoc>> Methods = {{"work_on", FJsonDoc::array({World.Site})}, {"keep_draft", FJsonDoc::array({World.Site, Text, 0, ""})}, {"drop_draft", FJsonDoc::array({World.Site, ""})}, {"publish", FJsonDoc::array({World.Site, "", 0})}, {"content_of", FJsonDoc::array({World.Site, 1})}};
			for (const auto& [Method, Args] : Methods)
			{
				CHECK_EQ(AskShared(World.Reader, Method, Args).Status, 404);
				CHECK_EQ(AskShared({}, Method, Args).Status, 401);
			}
			{ // and the methods refuse by themselves, however they are reached
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.Nia);
				const FRecordset Versions = FEnv(Handle.get())["website.version"];
				CHECK_ACCESS("Only an editor of the website", Versions.CallDynamic("work_on", {World.Site}));
				CHECK_ACCESS("Only an editor of the website", Versions.CallDynamic("keep_draft", {World.Site, Text, 0, ""}));
				CHECK_ACCESS("Only an editor of the website", Versions.CallDynamic("publish", {World.Site, "", 0}));
			}
			CHECK_EQ(On(World.Reader, "website", "search", FJsonDoc::object()).Status, 404);
			CHECK_EQ(On(World.Writer, "website", "write", {{"ids", {World.Site}}, {"values", {{"content", Renamed}}}}).Status, 403);
			CHECK_EQ(On(World.Writer, "website", "write", {{"ids", {World.Site}}, {"values", {{"name", "Ours"}}}}).Status, 200);
			CHECK_EQ(On(World.Writer, "website", "create", {{"values", {{"name", "Another"}, {"content", Renamed}}}}).Status, 403);
			CHECK(On(World.Writer, "website", "unlink", {{"ids", {World.Site}}}).Status != 200);
			CHECK_EQ(On(World.Writer, "website", "call/_make_website", FJsonDoc::object()).Status, 403);
			CHECK_EQ(AskShared(World.Writer, "_put_in_place", FJsonDoc::array({World.Site, Text})).Status, 403);
			CHECK_EQ(AskShared(World.Writer, "work_on", FJsonDoc::array({World.Site + 999})).Status, 404);
			CHECK(Has(Visit("/site").Body, "Your name"));
			// Nor by making another website, for whoever is given the right to make one.
			AsSystem([](FEnv& Env)
			{
				Base::Create(Env["ir.model.access"], Env.Vals({{"name", "new websites"}, {"model_id", FValue::Ref(Env.Ref("website.model_website").Id())}, {"group_id", FValue::Ref(Env.Ref("website.group_website_editor").Id())}, {"perm_create", true}}));
				Env.Commit();
			});
			const FRemote Another = On(World.Writer, "website", "create", {{"values", {{"name", "Another"}, {"content", Renamed}}}});
			CHECK(Another.Status == 403 && Has(Another.Error(), "changed in Studio and published there"));
		});

		Run("website: what everybody sees changes by publishing alone, never by writing the page", []
		{
			const FWebsiteWorld World;
			const auto Written = [&](const FJsonDoc& Values)
			{ return On(World.Writer, "website.page", "write", {{"ids", {World.Home}}, {"values", Values}}).Status; };
			CHECK_EQ(Written({{"content", GoodContent()}}), 403);
			CHECK_EQ(Written({{"is_published", true}}), 403);
			CHECK_EQ(Written({{"name", "Start"}, {"is_published", false}}), 200);
			CHECK_EQ(On(World.Writer, "website.page", "create", {{"values", {{"name", "x"}, {"content", GoodContent()}}}}).Status, 403);
			CHECK_EQ(On(World.Writer, "website.page", "create", {{"values", {{"name", "x"}, {"is_published", true}}}}).Status, 403);
			CHECK_EQ(Visit("/site").Status, 404);
		});

		Run("website: a draft is read by the one who made it alone, and versions are not written even with every right", []
		{
			const FWebsiteWorld World;
			CHECK_EQ(Keep(World.Writer, World.Home, GoodContent()).Status, 200);
			const auto Seen = [&](const Server::FHeaders& Who)
			{ return On(Who, "website.page.version", "search", {{"fields", {"content"}}}).Body.at("records").size(); };
			CHECK(Seen(World.Writer) == 1U && Seen(World.Second) == 0U);
			CHECK_EQ(Publish(World.Writer, World.Home, "", 0).Status, 200);
			CHECK_EQ(Seen(World.Second), 1U);
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["ir.model.access"], Env.Vals({{"name", "everything"}, {"model_id", FValue::Ref(Env.Ref("website.model_website_page_version").Id())}, {"group_id", FValue::Ref(Env.Ref("website.group_website_editor").Id())}, {"perm_read", true}, {"perm_write", true}, {"perm_create", true}, {"perm_unlink", true}}));
				Env.Commit();
			});
			const FJsonDoc Ids = On(World.Writer, "website.page.version", "search", FJsonDoc::object()).Body.at("ids").at(0);
			CHECK_EQ(On(World.Writer, "website.page.version", "write", {{"ids", {Ids}}, {"values", {{"note", "forged"}}}}).Status, 403);
			CHECK_EQ(On(World.Writer, "website.page.version", "unlink", {{"ids", {Ids}}}).Status, 403);
			CHECK_EQ(On(World.Writer, "website.page.version", "create", {{"values", {{"page_id", World.Home}, {"content", GoodContent().dump()}}}}).Status, 403);
		});

		Run("website: a user without the role reads the pages that are published and no other", []
		{
			const FWebsiteWorld World;
			const auto Seen = [&](st_id Who)
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(Who);
				return Base::SearchCount(FEnv(Handle.get())["website.page"], FDomain());
			};
			CHECK_EQ(Seen(World.Nia), 0);
			CHECK_EQ(Seen(World.Sal), 1);
			CHECK_EQ(Seen(Administrator()), 1); // holds the role from the start
			CHECK(!Has(On(World.Reader, "website.page", "read", {{"ids", {World.Home}}}).Body.dump(), "sections"));
			World.Release(World.Home, GoodContent(), 0);
			CHECK_EQ(Seen(World.Nia), 1);
		});

		Run("website: versions are made by publishing alone, and what the app keeps to itself is not called from outside", []
		{
			const FWebsiteWorld World;
			CHECK(On(World.Writer, "website.page.version", "create", {{"values", {{"page_id", World.Home}, {"content", GoodContent().dump()}}}}).Status != 200);
			for (const char* const Method : {"_put_in_place", "_check_content"})
			{
				CHECK_EQ(Ask(World.Writer, Method, FJsonDoc::array({World.Home, GoodContent().dump()})).Status, 403);
			}
			CHECK_EQ(On(World.Writer, "website.page", "call/_make_first_page", FJsonDoc::object()).Status, 403);
			CHECK_EQ(Visit("/site").Status, 404);
		});
	}

	void SideTests()
	{
		Run("website: Studio shows each person the sides they may work on, and nobody else any", []
		{
			const FWebsiteWorld World;
			const auto Sides = [](const Server::FHeaders& Who)
			{
				FStrings Out;
				for (const FJsonDoc& Side : AskAs(Who, "GET", "/api/studio/sides").Body)
				{
					Out.push_back(Side["key"].get<std::string>());
				}
				return Out;
			};
			CHECK_EQ(AskAs({}, "GET", "/api/studio/sides").Status, 401);
			CHECK_EQ(Sides(World.Reader), FStrings());
			CHECK_EQ(Sides(World.Writer), FStrings{"website"});
			CHECK_EQ(Sides(LogIn("admin", AdminPw)), (FStrings{"screens", "apps", "dashboards", "website"}));
			const FJsonDoc Side = AskAs(World.Writer, "GET", "/api/studio/sides").Body.at(0);
			CHECK(Side["module"] == "/website-editor/side.js" && Side["style"] == "/website-editor/side.css");
			const Server::FReply NoFile = Visit("/website-editor/nothing.js");
			CHECK_EQ(NoFile.Status, 404);
			CHECK_EQ(NoFile.Header("Content-Type"), std::string("text/plain; charset=utf-8")); // said by what gives out the editor's files
		});
	}

	void PublishingTests()
	{
		Run("website: two windows of one person do not write over each other's draft", []
		{
			const FWebsiteWorld World;
			const auto KeepOn = [&](const char* Words, const std::string& Mark)
			{
				const FJsonDoc Said = Saying(FJsonDoc::array({{{"t", Words}}}));
				return Ask(World.Writer, "keep_draft", FJsonDoc::array({World.Home, Said.dump(), 0, Mark})).Body.at("result").get<std::string>();
			};
			const auto Kept = [&]
			{ return WorkOn(World.Writer, World.Home).at("draft"); };
			const std::string First = KeepOn("one", "");
			CHECK(!First.empty() && Kept()["mark"] == First);
			CHECK_EQ(KeepOn("another", ""), std::string()); // a window that knows of no draft
			const std::string Second = KeepOn("two", First);
			CHECK(!Second.empty() && Second != First && Kept()["mark"] == Second);
			CHECK_EQ(KeepOn("late", First), std::string());
			CHECK(Has(Kept().dump(), "two"));
			// Another draft is another one, however often it was kept.
			CHECK_EQ(Drop(World.Writer, World.Home).Body.at("result"), true);
			CHECK_EQ(KeepOn("late", Second), std::string());
			CHECK(Kept().is_null());
			CHECK(!KeepOn("new", "").empty() && KeepOn("late", First).empty());
		});

		Run("website: a page and what all pages share are drawn together, each as long as it may be", []
		{
			const FWebsiteWorld World;
			const auto Long = [](size_t Bytes)
			{ return PageOf(FJsonDoc::array({{{"type", "words"}, {"text", FJsonDoc::array({{{"t", std::string(Bytes, 'a')}}})}}})); };
			FJsonDoc Shared = World.Shared();
			Shared["footer"] = Long(700000).at("sections");
			Shared["footer"][0]["id"] = "foot";
			CHECK_EQ(Draw(World.Writer, World.Home, Long(700000), Shared).Status, 200);
			CHECK_EQ(Draw(World.Writer, World.Home, Long(1400000), Shared).Status, 422);
		});

		Run("website: of two who publish, the second is told, keeps the draft, and publishes on top once they looked", []
		{
			const FWebsiteWorld World;
			CHECK_EQ(Keep(World.Writer, World.Home, Saying(ParseJson(R"([{"t": "from sal"}])"))).Status, 200);
			CHECK_EQ(Keep(World.Second, World.Home, Saying(ParseJson(R"([{"t": "from eva"}])"))).Status, 200);
			CHECK(Publish(World.Writer, World.Home, "first", 0).Body.at("result") == 1);
			const FRemote Late = Publish(World.Second, World.Home, "second", 0);
			CHECK_EQ(Late.Status, 422);
			CHECK(Has(Late.Error(), "sal published a newer version while you were working"));
			CHECK(Has(Visit("/site").Body, "from sal") && !Has(Visit("/site").Body, "from eva"));
			CHECK(!WorkOn(World.Second, World.Home)["draft"].is_null());
			CHECK(Publish(World.Second, World.Home, "second", 1).Body.at("result") == 2);
			CHECK(Has(Visit("/site").Body, "from eva") && !Has(Visit("/site").Body, "from sal"));
		});

		Run("website: what all pages share is published for every page at once, the page nobody finds too", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			FJsonDoc Shared = World.Shared();
			CHECK_EQ(Shared["header"]["name"], "Your name"); // the one the website brought
			Shared["header"]["name"] = "Mill Bikes";
			Shared["theme"]["main"] = "#a8321e";
			const FJsonDoc Kept = FJsonDoc::array({World.Site, Shared.dump(), 0, ""});
			CHECK_EQ(AskShared(World.Writer, "keep_draft", Kept).Status, 200);
			CHECK_EQ(AskShared(World.Second, "keep_draft", Kept).Status, 200);
			CHECK_EQ(On(World.Second, "website.version", "search", {{"fields", {"content"}}}).Body.at("records").size(), 1U); // one's own draft alone
			CHECK(Has(Visit("/site").Body, "Your name"));
			CHECK_EQ(AskShared(World.Writer, "publish", FJsonDoc::array({World.Site, "", 0})).Status, 200);
			for (const char* const Path : {"/site", "/site/none"})
			{
				const std::string Page = Visit(Path).Body;
				CHECK(Has(Page, "<span>Mill Bikes</span>") && Has(Page, "/site/assets/theme/a8321e-") && !Has(Page, "1f5c4a"));
			}
			CHECK_EQ(AskShared(World.Second, "publish", FJsonDoc::array({World.Site, "", 0})).Status, 422); // overtaken
			// Where there is none any more, a page is drawn as in a new website.
			AsSystem([](FEnv& Env)
			{
				Base::Unlink(Base::Search(Env["website"], FDomain()));
				Env.Commit();
			});
			CHECK(Has(Visit("/site").Body, "<span>Your name</span>"));
		});

		Run("website: an older version is put back from the history", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, Saying(ParseJson(R"([{"t": "the old one"}])")), 0);
			World.Release(World.Home, Saying(ParseJson(R"([{"t": "the new one"}])")), 1);
			CHECK(Has(Visit("/site").Body, "the new one"));
			const FRemote Old = Ask(World.Writer, "content_of", FJsonDoc::array({World.Home, 1}));
			CHECK_EQ(Old.Status, 200);
			World.Release(World.Home, FJsonDoc::parse(Old.Body["result"].get<std::string>()), 2);
			CHECK(Has(Visit("/site").Body, "the old one") && !Has(Visit("/site").Body, "the new one"));
			const FJsonDoc History = WorkOn(World.Writer, World.Home).at("history");
			CHECK(History.size() == 3 && History[0]["number"] == 3 && History[2]["number"] == 1);
			CHECK_EQ(Ask(World.Writer, "content_of", FJsonDoc::array({World.Home, 4})).Status, 404);
			CHECK_EQ(Ask(World.Writer, "work_on", FJsonDoc::array({World.Home + 999})).Status, 404);
		});

		Run("website: a page taken down is gone for visitors, and keeps what it holds and its history", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			CHECK_EQ(Visit("/site").Status, 200);
			CHECK_EQ(On(World.Reader, "website.page", "call/take_down", {{"ids", {World.Home}}}).Status, 403);
			CHECK_EQ(Visit("/site").Status, 200);
			CHECK_EQ(On(World.Writer, "website.page", "call/take_down", {{"ids", {World.Home}}}).Status, 200);
			CHECK_EQ(Visit("/site").Status, 404);
			const FJsonDoc Work = WorkOn(World.Writer, World.Home);
			CHECK(Work["content"] == GoodContent() && Work["history"].size() == 1);
		});
	}

	void PageTests()
	{
		Run("website: a page stands at its address, which is one page's alone", []
		{
			const FWebsiteWorld World;
			const auto Make = [&](const FJsonDoc& Values)
			{ return On(World.Writer, "website.page", "create", {{"values", Values}}); };
			const auto PathOf = [&](const FJsonDoc& Values)
			{
				const FRemote Made = Make(Values);
				CHECK_EQ(Made.Status, 200);
				std::string Out;
				AsSystem([&](FEnv& Env)
				{ Out = Env["website.page"].Browse({Made.Body["id"].get<st_id>()}).Get("path").AsStr(); });
				return Out;
			};
			CHECK_EQ(PathOf({{"name", "  About us, and more! "}}), std::string("about-us-and-more"));
			CHECK_EQ(PathOf({{"name", "-Rides - in spring"}}), std::string("rides-in-spring"));
			CHECK_EQ(PathOf({{"name", "Assets"}}), std::string("assets-2"));               // the first is the website's own
			CHECK_EQ(PathOf({{"name", "\xe5\x85\xac\xe5\x8f\xb8"}}), std::string("page")); // nothing of it can stand in an address
			CHECK_EQ(PathOf({{"name", std::string(90, 'a')}}), std::string(80, 'a'));
			CHECK_EQ(PathOf({{"name", "x"}, {"path", "rides/spring-2"}, {"is_published", false}}), std::string("rides/spring-2"));
			CHECK_EQ(PathOf({{"name", "x"}, {"path", "rides/assets"}}), std::string("rides/assets"));
			CHECK_EQ(PathOf({{"name", "x"}, {"path", std::string(200, 'b')}}), std::string(200, 'b'));
			const auto Released = [](const char* Path)
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Base::Search(Env["website.page"], FDomain{{.Field = "path", .OperatorCode = ST_EQ, .Value = Path}}), Env.Vals({{"is_published", true}}));
					Env.Commit();
				});
			};
			Released("rides/spring-2");
			CHECK_EQ(Visit("/site/rides/spring-2").Status, 200);
			CHECK_EQ(Visit("/site/rides/spring-2/").Status, 200);
			CHECK_EQ(Visit("/site/rides").Status, 404);
			CHECK_EQ(Visit("/site/about-us-and-more").Status, 404);
			for (const std::string Bad : {"/a", "a/", "a//b", "A", "a b", "a.b", "assets", "assets/a", "\xc3\xa4"})
			{
				const FRemote Denied = Make({{"name", "x"}, {"path", Bad}});
				CHECK(Denied.Status == 422 && Has(Denied.Error(), "An address is made of small letters"));
			}
			CHECK_EQ(Make({{"name", "x"}, {"path", std::string(201, 'b')}}).Status, 422);
			const FRemote Twice = Make({{"name", "x"}, {"path", "rides/spring-2"}});
			const st_id Id = Make({{"name", "Another"}}).Body.at("id").get<st_id>();
			CHECK(Twice.Status != 200 && Has(Twice.Error(), "There is a page at this address already."));
			// Taking an address away means the front page, which there is.
			const FRemote Emptied = On(World.Writer, "website.page", "write", {{"ids", {Id}}, {"values", {{"path", nullptr}}}});
			CHECK(Emptied.Status != 200 && Has(Emptied.Error(), "There is a page at this address already."));
			CHECK_EQ(On(World.Writer, "website.page", "write", {{"ids", {World.Home}}, {"values", {{"path", "start"}}}}).Status, 200);
			CHECK_EQ(On(World.Writer, "website.page", "write", {{"ids", {Id}}, {"values", {{"path", nullptr}}}}).Status, 200);
			Released("");
			CHECK_EQ(Visit("/site").Status, 200);
		});

		Run("website: a copy of a page holds the same under a name and an address of its own, and is not published", []
		{
			const FWebsiteWorld World;
			CHECK_EQ(On(World.Writer, "website.page", "write", {{"ids", {World.Home}}, {"values", {{"name", "About us"}, {"path", "about-us-copy"}}}}).Status, 200);
			World.Release(World.Home, GoodContent(), 0);
			CHECK_EQ(On(World.Writer, "website.page", "write", {{"ids", {World.Home}}, {"values", {{"description", "Who we are"}, {"is_unlisted", true}}}}).Status, 200);
			const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
			const FEnv Env(Handle.get());
			const FRecordset Page = Env["website.page"].Browse({World.Home});
			const FRecordset Copy = Base::Copy(Page, Env.Vals({}));
			CHECK_EQ(NamesOf(Copy), (FStrings{"About us (copy)"}));
			CHECK_EQ(std::string(Copy.Get("path").AsStr()), std::string("about-us-copy-2"));
			CHECK(!Copy.Get("is_published").AsBool() && FJsonDoc::parse(std::string(Copy.Get("content").AsStr())) == GoodContent());
			CHECK(Copy.Get("is_unlisted").AsBool() && Copy.Get("description").AsStr() == "Who we are");
			CHECK(!Base::Copy(Page, Env.Vals({{"is_unlisted", false}})).Get("is_unlisted").AsBool());
			CHECK_ACCESS("published there", Base::Copy(Page, Env.Vals({{"is_published", true}})));
			CHECK_EQ(std::string(Base::Copy(Page, Env.Vals({{"path", "about-us/again"}})).Get("path").AsStr()), std::string("about-us/again"));
			const Host::FEnvPtr OfReader = Host::NewEnvAs(World.Nia); // who reads the page, and arranges none
			const FEnv Reading(OfReader.get());
			CHECK_ACCESS("Only an editor of the website", Base::Copy(Reading["website.page"].Browse({World.Home}), Reading.Vals({})));
		});

		Run("website: an editor who may not change pages, or make any, cannot do it by publishing or copying either", []
		{
			const FWebsiteWorld World;
			const auto Forbid = [&](const char* Right)
			{
				AsSystem([&](FEnv& Env)
				{
					const FRecordset Careful = Base::Create(Env["res.groups"], Env.Vals({{"name", std::string("No ") + Right}}));
					Base::Create(Env["ir.model.access"], Env.Vals({{"name", Right}, {"model_id", FValue::Ref(Env.Ref("website.model_website_page").Id())}, {"group_id", FValue::Ref(Careful.Id())}, {"mode", "forbid"}, {Right, true}}));
					const st_id Role = Careful.Id();
					Base::Write(Env["res.users"].Browse({World.Eva}), Env.Vals({{"group_ids", FValue::Ids(&Role, 1, ST_IDS_ADD)}}));
					Env.Commit();
				});
			};
			const auto CopyHome = [&]
			{ return On(World.Second, "website.page", "call/copy", {{"ids", {World.Home}}, {"args", {FJsonDoc::object()}}}).Status; };
			CHECK_EQ(CopyHome(), 200);
			CHECK_EQ(Keep(World.Second, World.Home, GoodContent()).Status, 200);
			Forbid("perm_create");
			CHECK_EQ(CopyHome(), 403);
			Forbid("perm_write");
			CHECK_EQ(Keep(World.Second, World.Home, GoodContent()).Status, 403);
			CHECK_EQ(Publish(World.Second, World.Home, "", 0).Status, 403);
			CHECK_EQ(Visit("/site").Status, 404);
		});

		Run("website: a page is not published by a default of the request's own", []
		{
			const FWebsiteWorld World;
			const FRemote Made = On(World.Writer, "website.page", "create", {{"values", {{"name", "Quick"}}}, {"context", {{"default_is_published", true}, {"default_content", GoodContent().dump()}}}});
			CHECK_EQ(Made.Status, 200);
			CHECK_EQ(Visit("/site/quick").Status, 404);
			CHECK_EQ(WorkOn(World.Writer, Made.Body["id"].get<st_id>())["content"]["sections"].size(), size_t{0});
		});

		Run("website: a published page is made the front page, and the one that was gets an address from its name", []
		{
			const FWebsiteWorld World;
			const auto MakeFront = [&](int64_t Page)
			{ return On(World.Writer, "website.page", "call/make_front_page", {{"ids", {Page}}}); };
			const FRemote Made = On(World.Writer, "website.page", "create", {{"values", {{"name", "Workshop"}}}});
			const int64_t Page = Made.Body["id"].get<int64_t>();
			CHECK_EQ(On(World.Writer, "website.page", "create", {{"values", {{"name", "Taken"}, {"path", "home"}}}}).Status, 200);
			const FRemote Early = MakeFront(Page);
			CHECK_EQ(Early.Status, 422);
			CHECK(Has(Early.Body.dump(), "Publish this page first."));
			World.Release(Page, GoodContent(), 0);
			CHECK_EQ(MakeFront(Page).Status, 200);
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(std::string(Env["website.page"].Browse({Page}).Get("path").AsStr()), std::string());
				CHECK_EQ(std::string(Env["website.page"].Browse({World.Home}).Get("path").AsStr()), std::string("home-2"));
			});
			CHECK(Has(Visit("/site").Body, "<title>Workshop</title>"));
			CHECK_EQ(MakeFront(Page).Status, 200); // it is already
			CHECK_EQ(On(World.Reader, "website.page", "call/make_front_page", {{"ids", {Page}}}).Status, 403);
			CHECK_EQ(Visit("/site").Status, 200);
		});

		Run("website: the first page is made where there is none, and never put back over what people made", []
		{
			const FWebsiteWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Pages = Env["website.page"];
				Base::Write(Pages.Browse({World.Home}), Env.Vals({{"name", "Ours"}}));
				MakeFirstPage(Pages);
				CHECK_EQ(NamesOf(Base::Search(Pages, FDomain())), (FStrings{"Ours"}));
				Base::Unlink(Pages.Browse({World.Home}));
				MakeFirstPage(Pages);
				const FRecordset Made = Base::Search(Pages, FDomain());
				CHECK_EQ(NamesOf(Made), (FStrings{"Home"}));
				CHECK(!Made.Get("path").IsNull() && Made.Get("path").AsStr().empty() && !Made.Get("is_published").AsBool());
			});
		});

		Run("website: what all pages share is made where there is none, and never put back over what people made", []
		{
			const FWebsiteWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Sites = Env["website"];
				Base::Write(Sites.Browse({World.Site}), Env.Vals({{"name", "Ours"}}));
				MakeWebsite(Sites);
				CHECK_EQ(NamesOf(Base::Search(Sites, FDomain())), (FStrings{"Ours"}));
				Base::Unlink(Sites.Browse({World.Site}));
				MakeWebsite(Sites);
				CHECK_EQ(NamesOf(Base::Search(Sites, FDomain())), (FStrings{"Website"}));
			});
		});

		Run("website: a page that is deleted takes its versions along, and the app its pages and addresses", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			CHECK_EQ(On(World.Writer, "website.page", "unlink", {{"ids", {World.Home}}}).Status, 200);
			AsSystem([](FEnv& Env)
			{
				CHECK_EQ(Base::SearchCount(Env["website.page.version"], FDomain()), 0);
				MakeFirstPage(Env["website.page"]);
				Env.Commit();
			});
			std::string Why;
			std::vector<Host::FDeletedRecords> Deleted;
			CHECK(Host::WhatUninstallDeletes("website", Deleted, Why));
			CHECK(std::ranges::any_of(Deleted, [](const Host::FDeletedRecords& One)
			{ return One.Model == "website.page" && One.Count == 1; }));
			CHECK(Host::Uninstall("website", Why));
			CHECK_EQ(Why, std::string());
			CHECK(!Has(Visit("/site").Body, "<main>"));
			CHECK_EQ(Draw(LogIn("sal", SalPw), 1, GoodContent()).Status, 404);
			if (OnPostgres())
			{
				CHECK(StoredColumns(Program().Opened, "website_page").empty() && StoredColumns(Program().Opened, "website_page_version").empty() && StoredColumns(Program().Opened, "website").empty() && StoredColumns(Program().Opened, "website_version").empty());
			}
			CHECK(Install({"website"}, &Why));
			CHECK_EQ(Visit("/site").Status, 404);
			CHECK(Has(Visit("/site").Body, "There is no page here") && !Has(Visit("/site").Body, "To the front page")); // that is where they are
		});
	}

	void KeptSectionTests()
	{
		Run("website: a section is kept for every editor and nobody else, and holds only what a page can", []
		{
			const FWebsiteWorld World;
			const FJsonDoc Section = GoodContent().at("sections").at(0);
			const auto KeepSection = [&](const Server::FHeaders& Who, const FJsonDoc& Content)
			{ return On(Who, "website.section", "create", {{"values", {{"name", "Morning"}, {"content", Content}}}}); };
			const FRemote Kept = KeepSection(World.Writer, Section);
			CHECK_EQ(Kept.Error(), std::string());
			const FJsonDoc Found = On(World.Second, "website.section", "search", {{"fields", {"name", "content"}}}).Body.at("records");
			CHECK(Found.size() == 1 && Found[0]["name"] == "Morning" && Found[0]["content"] == Section);
			CHECK(KeepSection(World.Reader, Section).Status != 200);
			CHECK(On(World.Reader, "website.section", "search", FJsonDoc::object()).Status != 200);
			CHECK(Has(KeepSection(World.Writer, Changed("/sections/0/room", "vast")["sections"][0]).Error(), "\"room\" cannot be \"vast\""));
			CHECK(KeepSection(World.Writer, FJsonDoc::array()).Status != 200);
			CHECK_EQ(KeepSection(World.Writer, std::string(1000000, 'x')).Error(), std::string("This arrangement cannot be read.")); // longer than any page may be
			CHECK_EQ(KeepSection(World.Writer, "x").Error(), std::string("Section 1 cannot be read."));
			const FRemote Written = On(World.Second, "website.section", "write", {{"ids", {Kept.Body["id"]}}, {"values", {{"content", FJsonDoc::array()}}}});
			CHECK(Written.Status != 200);
			CHECK_EQ(On(World.Second, "website.section", "unlink", {{"ids", {Kept.Body["id"]}}}).Status, 200);
		});

		Run("website: a page is kept as a template for every editor and nobody else, and holds only what a page can", []
		{
			const FWebsiteWorld World;
			const auto KeepTemplate = [&](const Server::FHeaders& Who, const FJsonDoc& Values)
			{ return On(Who, "website.template", "create", {{"values", Values}}); };
			const auto Templates = [&]
			{ return On(World.Second, "website.template", "search", {{"fields", {"name", "content"}}}).Body.at("records"); };
			const FRemote Workshop = KeepTemplate(World.Writer, {{"name", "Workshop"}, {"content", GoodContent()}});
			CHECK_EQ(Workshop.Error(), std::string());
			CHECK_EQ(KeepTemplate(World.Second, {{"name", "Bare"}}).Error(), std::string());
			const FJsonDoc Found = Templates();
			CHECK(Found.size() == 2 && Found[0]["name"] == "Bare" && Found[0]["content"] == ParseJson(R"({"sections": []})") && Found[1]["name"] == "Workshop" && Found[1]["content"] == GoodContent());
			CHECK(KeepTemplate(World.Reader, {{"name", "Mine"}}).Status != 200);
			CHECK(On(World.Reader, "website.template", "search", FJsonDoc::object()).Status != 200);
			CHECK(Has(KeepTemplate(World.Writer, {{"name", "Vast"}, {"content", Changed("/sections/0/room", "vast")}}).Error(), "\"room\" cannot be \"vast\""));
			CHECK_EQ(KeepTemplate(World.Writer, {{"name", "Long"}, {"content", std::string(2000000, 'x')}}).Error(), std::string("This arrangement cannot be read.")); // longer than any page may be
			// The database writes a page with more spaces than it came with: one may read longer here than an editor could send it.
			FJsonDoc Longest = PageOf(ParseJson(R"([{"type": "words"}])"));
			Longest["sections"][0]["items"][0]["text"] = FJsonDoc::array({{{"t", std::string(1200000, 'x')}}});
			const FRemote Large = KeepTemplate(World.Writer, {{"name", "Large"}, {"content", Longest}});
			CHECK_EQ(Large.Error(), std::string());
			CHECK_EQ(On(World.Writer, "website.template", "unlink", {{"ids", {Large.Body["id"]}}}).Status, 200);
			const FJsonDoc Which = FJsonDoc::array({Workshop.Body["id"]});
			CHECK(On(World.Second, "website.template", "write", {{"ids", Which}, {"values", {{"content", FJsonDoc::array()}}}}).Status != 200);
			CHECK_EQ(On(World.Second, "website.template", "write", {{"ids", Which}, {"values", {{"name", "Atelier"}}}}).Status, 200);
			CHECK_EQ(On(World.Writer, "website.template", "unlink", {{"ids", Which}}).Status, 200);
			CHECK_EQ(Templates().size(), 1U);
		});
	}

	void AppsWebsiteTestsEach()
	{
		KeptSectionTests();
		ReadingTests();
		ContentTests();
		RightsTests();
		SideTests();
		PublishingTests();
		PageTests();
	}
} // namespace

extern const FArea AppsWebsiteTests;
constinit const FArea AppsWebsiteTests("website", {&AppTwebfault}, AppsWebsiteTestsEach);
