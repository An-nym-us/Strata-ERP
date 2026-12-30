// Where the pages of the website are found: at their moment, by an old address, by search engines, and as a shared link.
#include "WebsiteWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"

#include <base/models/ir_attachment.h>
#include <base/models/ir_config_parameter.h>

#include <cstdint>
#include <string>
#include <string_view>

using namespace Strata;
using namespace WebsiteTests;

namespace
{
	struct FAddressWorld : FWebsiteWorld
	{
		FAddressWorld() = default;
		FAddressWorld(const FAddressWorld&) = delete;
		FAddressWorld& operator=(const FAddressWorld&) = delete;
		FAddressWorld(FAddressWorld&&) = delete;
		FAddressWorld& operator=(FAddressWorld&&) = delete;
		~FAddressWorld() = default;

		FRemote Write(st_id Page, const FJsonDoc& Values, const Server::FHeaders* Who = nullptr) const
		{
			return On((Who != nullptr) ? *Who : Writer, "website.page", "write", {{"ids", {Page}}, {"values", Values}});
		}
		st_id NewPage(const char* Name) const
		{
			const FRemote Made = On(Writer, "website.page", "create", {{"values", {{"name", Name}}}});
			CHECK_EQ(Made.Error(), std::string());
			return Made.Body["id"].get<st_id>();
		}
		[[nodiscard]] FJsonDoc Read(st_id Page) const
		{
			return On(Writer, "website.page", "read", {{"ids", {Page}}, {"fields", {"path", "is_published", "publish_at"}}}).Body.at("records").at(0);
		}
		static void SetOwnAddress(const char* Address)
		{
			AsSystem([&](FEnv& Env)
			{
				Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("web.base.url", Address);
				Env.Commit();
			});
		}
		// Runs what looks every minute for pages whose moment has come.
		static void ShowDue()
		{
			AsSystem([&](FEnv& Env)
			{
				Env["website.page"].CallDynamic("_cron_publish");
				Env.Commit();
			});
		}
	};
	std::string LeadsTo(const std::string& Path)
	{
		const Server::FReply Reply = Visit(Path);
		return Reply.Status == 301 ? Reply.Header("Location") : std::to_string(Reply.Status);
	}
	std::string Moment(int64_t SecondsFromNow)
	{
		return FDatetimeValue{FDatetimeValue::Now().Micros + (SecondsFromNow * 1000000)}.ToString();
	}

	void MomentTests()
	{
		Run("website addresses: a page published before its moment waits for it, and is shown when it has come", []
		{
			const FAddressWorld World;
			const st_id Rides = World.NewPage("Rides");
			const st_id Unseen = World.NewPage("Unseen");
			CHECK_EQ(World.Write(Rides, {{"publish_at", Moment(3600)}}).Error(), std::string());
			World.Release(Rides, GoodContent(), 0);
			FAddressWorld::ShowDue();
			CHECK(World.Read(Rides)["is_published"] == false && !World.Read(Rides)["publish_at"].is_null());
			CHECK_EQ(Visit("/site/rides").Status, 404);
			CHECK_EQ(World.Write(Rides, {{"publish_at", Moment(-1)}}).Status, 200);
			CHECK_EQ(World.Write(Unseen, {{"publish_at", Moment(-1)}}).Status, 200);
			CHECK_EQ(Visit("/site/rides").Status, 404); // until somebody looks
			FAddressWorld::ShowDue();
			CHECK_EQ(Visit("/site/rides").Status, 200);
			CHECK(World.Read(Rides)["publish_at"].is_null());
			// What nobody ever published is not shown by a clock.
			CHECK(World.Read(Unseen)["is_published"] == false && World.Read(Unseen)["publish_at"].is_null());
			// A moment that is past is none to wait for. Clocks may differ by two minutes.
			CHECK_EQ(World.Write(Unseen, {{"publish_at", Moment(3600)}}).Status, 200);
			const FJsonDoc Waiting = World.Read(Unseen).at("publish_at");
			for (const std::string& Past : {Moment(-125), std::string("2020-02-29")})
			{
				CHECK_EQ(World.Write(Unseen, {{"publish_at", Past}}).Error(), std::string("This time is past. Choose a later one."));
			}
			CHECK(!Waiting.is_null() && World.Read(Unseen)["publish_at"] == Waiting);
			CHECK_EQ(World.Write(Unseen, {{"publish_at", "soon"}}).Status, 422);
		});

		Run("website addresses: a page visitors see waits for no moment, and one taken down forgets its own", []
		{
			const FAddressWorld World;
			World.Release(World.Home, GoodContent(), 0);
			CHECK(Has(World.Write(World.Home, {{"publish_at", Moment(3600)}}).Error(), "Visitors see this page already"));
			CHECK_EQ(World.Write(World.Home, {{"publish_at", nullptr}}).Status, 200);
			const auto TakeDown = [&]
			{ CHECK_EQ(On(World.Writer, "website.page", "call/take_down", {{"ids", {World.Home}}, {"args", FJsonDoc::array()}}).Status, 200); };
			TakeDown();
			CHECK_EQ(World.Write(World.Home, {{"publish_at", Moment(3600)}}).Status, 200);
			TakeDown();
			CHECK(World.Read(World.Home)["publish_at"].is_null());
			// A moment that is over already holds nothing back.
			CHECK_EQ(World.Write(World.Home, {{"publish_at", Moment(-1)}}).Status, 200);
			World.Release(World.Home, GoodContent(), 1);
			CHECK(World.Read(World.Home)["is_published"] == true && World.Read(World.Home)["publish_at"].is_null());
		});
	}

	void ForwardTests()
	{
		Run("website addresses: links to the address a published page had lead to where it stands now", []
		{
			const FAddressWorld World;
			const st_id Rides = World.NewPage("Rides");
			CHECK_EQ(World.Write(Rides, {{"path", "tours"}}).Status, 200);
			World.Release(Rides, GoodContent(), 0);
			CHECK_EQ(LeadsTo("/site/rides"), std::string("404")); // nobody had seen it there
			CHECK_EQ(World.Write(Rides, {{"name", "Our tours"}}).Status, 200);
			CHECK(On(World.Writer, "website.forward", "search", FJsonDoc::object()).Body.at("ids").empty()); // it did not move
			CHECK_EQ(World.Write(Rides, {{"path", "tours"}, {"name", "Tours"}}).Status, 200);
			CHECK_EQ(LeadsTo("/site/tours"), std::string("200")); // the same address is no old one
			CHECK_EQ(World.Write(Rides, {{"path", "summer/tours"}}).Status, 200);
			CHECK_EQ(World.Write(Rides, {{"path", "trips"}}).Status, 200);
			CHECK_EQ(LeadsTo("/site/tours"), std::string("/site/trips"));
			CHECK_EQ(LeadsTo("/site/summer/tours/"), std::string("/site/trips"));
			CHECK_EQ(LeadsTo("/site/TOURS"), std::string("404"));
			CHECK_EQ(World.Write(Rides, {{"path", "tours"}}).Status, 200); // back again: its own address leads nowhere else
			CHECK_EQ(LeadsTo("/site/tours"), std::string("200"));
			CHECK_EQ(LeadsTo("/site/trips"), std::string("/site/tours"));
			CHECK_EQ(On(World.Writer, "website.page", "call/take_down", {{"ids", {Rides}}, {"args", FJsonDoc::array()}}).Status, 200);
			CHECK_EQ(LeadsTo("/site/trips"), std::string("404"));             // it does not tell of a page nobody sees
			CHECK_EQ(World.Write(Rides, {{"path", "journeys"}}).Status, 200); // moved while nobody sees it, and shown again
			World.Release(Rides, GoodContent(), 1);
			CHECK_EQ(LeadsTo("/site/tours"), std::string("/site/journeys"));
		});

		Run("website addresses: a page that takes an old address has it, and the front page leaves one behind", []
		{
			const FAddressWorld World;
			const st_id Rides = World.NewPage("Rides");
			World.Release(Rides, GoodContent(), 0);
			World.Release(World.Home, GoodContent(), 0);
			CHECK_EQ(World.Write(Rides, {{"path", "tours"}}).Status, 200);
			CHECK_EQ(LeadsTo("/site/rides"), std::string("/site/tours"));
			const st_id Another = World.NewPage("Rides");
			CHECK_EQ(LeadsTo("/site/rides"), std::string("404"));
			World.Release(Another, GoodContent(), 0);
			CHECK_EQ(LeadsTo("/site/rides"), std::string("200"));
			CHECK_EQ(World.Write(World.Home, {{"path", "welcome"}}).Status, 200);
			CHECK_EQ(LeadsTo("/site"), std::string("/site/welcome"));
			CHECK_EQ(On(World.Writer, "website.page", "call/make_front_page", {{"ids", {Rides}}, {"args", FJsonDoc::array()}}).Status, 200);
			CHECK_EQ(LeadsTo("/site"), std::string("200"));
			CHECK_EQ(LeadsTo("/site/tours"), std::string("/site"));
			CHECK_EQ(World.Write(World.NewPage("Third"), {{"path", "tours"}}).Status, 200); // moved there, and not published yet
			CHECK_EQ(LeadsTo("/site/tours"), std::string("404"));
		});

		Run("website addresses: who may not arrange pages moves no address, not even until the refusal", []
		{
			const FAddressWorld World;
			const st_id Rides = World.NewPage("Rides");
			World.Release(Rides, GoodContent(), 0);
			CHECK_EQ(World.Write(Rides, {{"path", "tours"}}).Status, 200);
			const Host::FEnvPtr Handle = Host::NewEnvAs(World.Nia);
			const FEnv Env(Handle.get());
			const auto Forwards = [&]
			{
				std::string Out;
				for (const FRecordset&& One : Base::Search(Env.Sudo()["website.forward"], FDomain().OrderBy("path")))
				{
					Out += std::string(One.Get("path").AsStr()) + " ";
				}
				return Out;
			};
			CHECK_EQ(Forwards(), std::string("rides "));
			CHECK_ACCESS("", Base::Write(Env["website.page"].Browse({Rides}), Env.Vals({{"path", "trips"}})));
			CHECK_ACCESS("", Base::Create(Env["website.page"], Env.Vals({{"name", "Mine"}, {"path", "rides"}})));
			CHECK_EQ(Forwards(), std::string("rides "));
		});

		Run("website addresses: a page that moves away has its address lead to it, though the address led elsewhere meanwhile", []
		{
			const FAddressWorld World;
			const st_id Rides = World.NewPage("Rides");
			World.Release(Rides, GoodContent(), 0);
			// As two people leave it who move pages at the same moment.
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["website.forward"], Env.Vals({{"path", "rides"}, {"page_id", FValue::Ref(World.Home)}}));
				Env.Commit();
			});
			CHECK_EQ(World.Write(Rides, {{"path", "tours"}}).Error(), std::string());
			CHECK_EQ(LeadsTo("/site/rides"), std::string("/site/tours"));
		});

		Run("website addresses: an editor lists and removes old addresses, and nobody writes one by hand", []
		{
			const FAddressWorld World;
			const st_id Rides = World.NewPage("Rides");
			World.Release(Rides, GoodContent(), 0);
			CHECK_EQ(World.Write(Rides, {{"path", "tours"}}).Status, 200);
			const FJsonDoc Olds = On(World.Second, "website.forward", "search", {{"fields", {"path", "page_id"}}}).Body.at("records");
			CHECK(Olds.size() == 1 && Olds[0]["path"] == "rides" && Olds[0]["page_id"]["id"] == Rides);
			CHECK(On(World.Second, "website.forward", "create", {{"values", {{"path", "x"}, {"page_id", Rides}}}}).Status != 200);
			CHECK(On(World.Second, "website.forward", "write", {{"ids", {Olds[0]["id"]}}, {"values", {{"path", "x"}}}}).Status != 200);
			CHECK(On(World.Reader, "website.forward", "search", FJsonDoc::object()).Status != 200);
			CHECK_EQ(On(World.Second, "website.forward", "unlink", {{"ids", {Olds[0]["id"]}}}).Status, 200);
			CHECK_EQ(LeadsTo("/site/rides"), std::string("404"));
		});
	}

	void SharingTests()
	{
		Run("website addresses: a shared link says what the page is about and shows its picture", []
		{
			const FAddressWorld World;
			const FKeptFiles Kept;
			World.Release(World.Home, GoodContent(), 0);
			std::string Key;
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
				const FEnv Env(Handle.get());
				const st_id Hills = Base::AddFile(Env, "hills.png", "\x89PNG\r\n\x1a\n more").Id();
				const FRecordset Picture = Base::Create(Env["website.picture"], Env.Vals({{"name", "Hills"}, {"picture", FValue::Ref(Hills)}}));
				Key = Picture.Get("key").AsStr();
				Env.Commit();
			}
			CHECK_EQ(World.Write(World.Home, {{"description", "Rides & <repairs>"}, {"picture", "file:" + Key}}).Error(), std::string());
			const std::string Plain = Visit("/site").Body;
			CHECK(Has(Plain, "<meta name=\"description\" content=\"Rides &amp; &lt;repairs&gt;\">"));
			CHECK(Has(Plain, "<meta property=\"og:title\" content=\"Home\"><meta property=\"og:description\" content=\"Rides &amp; &lt;repairs&gt;\">"));
			CHECK(!Has(Plain, "og:url") && !Has(Plain, "og:image") && !Has(Plain, "canonical") && !Has(Plain, "robots"));
			FAddressWorld::SetOwnAddress("https://example.com//");
			CHECK(Has(Visit("/site").Body, "<meta property=\"og:url\" content=\"https://example.com/site\"><meta property=\"og:image\" content=\"https://example.com/site/assets/picture/" + Key + "\"><link rel=\"canonical\" href=\"https://example.com/site\">"));
			// An address as long as none is, or that is none of the web's, is as if there were none.
			const std::string Longest = "https://" + std::string(288, 'a') + ".org"; // 300 letters
			FAddressWorld::SetOwnAddress(Longest.c_str());
			CHECK(Has(Visit("/site").Body, "<link rel=\"canonical\" href=\"" + Longest + "/site\">"));
			CHECK_EQ(Visit("/site/sitemap.xml").Status, 200);
			for (const std::string& None : {Longest + "x", std::string("example.com"), std::string("/site"), std::string("mailto:a@example.com"), std::string("https://example.com/a b")})
			{
				FAddressWorld::SetOwnAddress(None.c_str());
				CHECK(!Has(Visit("/site").Body, "canonical"));
				CHECK_EQ(Visit("/site/sitemap.xml").Status, 404);
			}
			FAddressWorld::SetOwnAddress("https://example.com");
			const std::string Missing = Visit("/site/nothing").Body;
			CHECK(!Has(Missing, "og:title") && !Has(Missing, "canonical"));
			CHECK(!Has(World.Drawn(GoodContent()), "og:title"));
			CHECK(Has(On(World.Writer, "website.picture", "unlink", {{"ids", {1}}}).Error(), "\"Hills\" is shown on shared links to the page \"Home\""));
			CHECK_EQ(World.Write(World.Home, {{"description", std::string(1000, 'x')}}).Status, 200);
			CHECK(Has(World.Write(World.Home, {{"description", std::string(1001, 'x')}}).Error(), "a sentence or two"));
			CHECK_EQ(World.Write(World.Home, {{"name", std::string(1000, 'x')}}).Status, 200);
			CHECK(Has(World.Write(World.Home, {{"name", std::string(1001, 'x')}}).Error(), "A page's name is a few words."));
			PutRaw("website_page", World.Home, "name", std::string(1001, 'x')); // one kept before stays, and the page with it
			CHECK_EQ(Visit("/site").Status, 200);
			CHECK_EQ(World.Write(World.Home, {{"is_unlisted", false}}).Status, 200);
			CHECK_EQ(World.Write(World.Home, {{"name", "Home"}}).Status, 200);
			CHECK(Has(World.Write(World.Home, {{"picture", "bike"}}).Error(), "one of the pictures you added"));
			const std::string Gone = "file:" + std::string(32, 'a');
			const std::string WhyNot = "Shared links: this picture is not there any more. Choose another one.";
			CHECK_EQ(World.Write(World.Home, {{"picture", Gone}}).Error(), WhyNot);
			CHECK_EQ(On(World.Writer, "website.page", "create", {{"values", {{"name", "Rides"}, {"picture", Gone}}}}).Error(), WhyNot);
			CHECK_EQ(On(World.Writer, "website.page", "copy", {{"ids", {World.Home}}, {"values", {{"picture", Gone}}}}).Error(), WhyNot);
			PutRaw("website_page", World.Home, "picture", FValue(std::string_view(Gone))); // one that lacks it already is written and copied as ever
			CHECK_EQ(World.Write(World.Home, {{"name", "Front"}, {"picture", Gone}}).Error(), std::string());
			CHECK_EQ(On(World.Writer, "website.page", "copy", {{"ids", {World.Home}}}).Error(), std::string());
			CHECK_EQ(World.Write(World.Home, {{"picture", ""}, {"description", ""}}).Status, 200);
			CHECK(!Has(Visit("/site").Body, "name=\"description\""));
		});

		Run("website addresses: search engines are told of the pages everybody may find, and of nothing else", []
		{
			const FAddressWorld World;
			const st_id Rides = World.NewPage("Rides");
			const st_id Secret = World.NewPage("Secret");
			for (const st_id Page : {World.Home, Rides, Secret})
			{
				World.Release(Page, GoodContent(), 0);
			}
			World.NewPage("Draft");
			CHECK_EQ(World.Write(Secret, {{"is_unlisted", true}}).Status, 200);
			for (const Server::FHeaders& Who : {World.Reader, Server::FHeaders{}}) // whoever has the address
			{
				CHECK(Has(Visit("/site/secret", Who).Body, "<meta name=\"robots\" content=\"noindex\">"));
			}
			const auto Listed = [](const Server::FHeaders& Who)
			{ return On(Who, "website.page", "search", {{"fields", {"name"}}}).Body.dump(); };
			CHECK(Has(Listed(World.Reader), "Rides") && !Has(Listed(World.Reader), "Secret"));
			CHECK(On(World.Reader, "website.page", "read", {{"ids", {Secret}}, {"fields", {"name"}}}).Status != 200);
			CHECK(Has(Listed(World.Writer), "Secret"));
			FAddressWorld::SetOwnAddress("");
			CHECK_EQ(Visit("/site/sitemap.xml").Status, 404);
			CHECK_EQ(Visit("/robots.txt").Body, std::string("User-agent: *\nAllow: /site\nDisallow: /\n"));
			FAddressWorld::SetOwnAddress("https://example.com");
			const Server::FReply Map = Visit("/site/sitemap.xml");
			CHECK_EQ(Map.Header("Content-Type"), std::string("application/xml; charset=utf-8"));
			CHECK_EQ(Map.Body, std::string("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<urlset xmlns=\"http://www.sitemaps.org/schemas/sitemap/0.9\">\n<url><loc>https://example.com/site</loc></url>\n<url><loc>https://example.com/site/rides</loc></url>\n</urlset>\n"));
			CHECK_EQ(Visit("/robots.txt").Body, std::string("User-agent: *\nAllow: /site\nDisallow: /\nSitemap: https://example.com/site/sitemap.xml\n"));
		});
	}

	void AppsWebsiteAddressTestsEach()
	{
		MomentTests();
		ForwardTests();
		SharingTests();
	}
} // namespace

extern const FArea AppsWebsiteAddressTests;
constinit const FArea AppsWebsiteAddressTests("website addresses", {}, AppsWebsiteAddressTestsEach);
