// Deleting pages of the website (apps/website/Removal.h): what is said of the places that lead to them, and what becomes of the menu.
#include "WebsiteWorld.h"
#include "Harness.h"
#include "Strata/Server.h"

#include <string>

using namespace Strata;
using namespace WebsiteTests;

namespace
{
	st_id MakePage(const FWebsiteWorld& World, const char* Name, const char* Path)
	{
		return On(World.Writer, "website.page", "create", {{"values", {{"name", Name}, {"path", Path}}}}).Body.at("id").get<st_id>();
	}
	FJsonDoc ButtonTo(const char* Link)
	{
		return PageOf(FJsonDoc::array({{{"type", "button"}, {"label", "Go"}, {"to", Link}}}));
	}
	// What all pages share, with this menu.
	FJsonDoc WithMenu(const FWebsiteWorld& World, const char* Menu)
	{
		FJsonDoc Out = World.Shared();
		Out["menu"] = ParseJson(Menu);
		return Out;
	}

	// The window that asks before these pages are deleted: what it says, and what is answered in it.
	struct FAsked
	{
		Server::FHeaders Who;
		st_id Id = 0;
		std::string Title{};
		FJsonDoc Said{};

		FAsked(const Server::FHeaders& Person, const FJsonDoc& Pages)
			: Who(Person)
		{
			const FRemote Window = On(Who, "website.page", "call/ask_removal", {{"ids", Pages}, {"args", FJsonDoc::array()}});
			CHECK_EQ(Window.Error(), std::string());
			const FJsonDoc& Action = Window.Body.at("result");
			Id = Action.at("res_id").get<st_id>();
			Title = Action.at("name").get<std::string>();
			Said = On(Who, "website.removal", "read", {{"ids", {Id}}, {"fields", {"led_from", "is_in_menu", "leaves_menu"}}}).Body.at("records").at(0);
		}
		[[nodiscard]] FRemote Delete() const
		{
			return On(Who, "website.removal", "call/delete_pages", {{"ids", {Id}}, {"args", FJsonDoc::array()}});
		}
	};

	void AskedTests()
	{
		Run("website removal: before a page is deleted it is said by name what leads there, and nothing else", []
		{
			const FWebsiteWorld World;
			const st_id Rides = MakePage(World, "Rides", "tours");
			World.Release(Rides, ButtonTo("/site/tours"), 0); // to itself, which goes as well
			CHECK_EQ(On(World.Writer, "website.page", "write", {{"ids", {Rides}}, {"values", {{"path", "rides"}}}}).Status, 200);
			FJsonDoc Shared = WithMenu(World, R"([{"id": "m1", "title": "Out there", "to": "/site/rides/#s1"}, {"id": "m2", "title": "Rides two", "to": "/site/rides-two"},
				{"id": "m3", "title": "More", "to": "/site/rides", "list": [{"title": "Old address", "to": "/site/fr/tours?a=b"}, {"title": "Elsewhere", "to": "https://example.com/site/rides"}]}])");
			Shared["languages"] = ParseJson(R"([{"code": "en", "name": "English"}, {"code": "fr", "name": "Français"}])");
			Shared["header"].update({{"label", "Book"}, {"to", "/site/rides"}});
			Shared["notice"] = {{"title", "Sunday at ten"}, {"to", "/site/rides"}};
			Shared["footer"] = ButtonTo("/site/rides").at("sections");
			World.Share(Shared, 0);
			World.Release(World.Home, ButtonTo("/site/rides"), 0);
			CHECK_EQ(Keep(World.Writer, MakePage(World, "Drafted", "drafted"), ButtonTo("/site/rides")).Status, 200);
			CHECK_EQ(Keep(World.Second, MakePage(World, "Of another", "of-another"), ButtonTo("/site/rides")).Status, 200);
			const FAsked Asked(World.Writer, FJsonDoc::array({Rides}));
			CHECK_EQ(Asked.Title, std::string("Delete \"Rides\"?"));
			std::string Lines = Asked.Said.at("led_from").get<std::string>();
			CHECK(Lines.starts_with("\"Out there\" in the menu\n\"Old address\" in the menu\nThe button \"Book\" beside the menu\nThe notice above every page\nThe footer of every page\nThe page \""));
			CHECK(Has(Lines, "The page \"Home\"") && Has(Lines, "The page \"Drafted\"") && !Has(Lines, "\"Rides\"") && !Has(Lines, "Of another"));
			CHECK_EQ(Asked.Said.at("is_in_menu").get<bool>(), true);
			CHECK_EQ(Visit("/site/rides").Status, 200); // asked, not done
			CHECK(!Has(Lines, "front page"));

			Shared["header"]["label"] = "";
			Shared["notice"]["title"] = "";
			Shared["footer"] = FJsonDoc::array();
			Shared["menu"] = FJsonDoc::array();
			World.Share(Shared, 1);
			Lines = FAsked(World.Second, FJsonDoc::array({Rides})).Said.at("led_from").get<std::string>();
			CHECK(!Has(Lines, "menu") && !Has(Lines, "notice") && !Has(Lines, "footer") && Has(Lines, "Of another") && !Has(Lines, "Drafted")); // what is not shown leads nobody
		});

		Run("website removal: only an editor is asked, and a window is answered by the one it asked", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			CHECK_EQ(On(World.Reader, "website.page", "call/ask_removal", {{"ids", {World.Home}}, {"args", FJsonDoc::array()}}).Status, 403);
			FAsked Asked(World.Writer, FJsonDoc::array({World.Home}));
			CHECK_EQ(On(World.Writer, "website.removal", "write", {{"ids", {Asked.Id}}, {"values", {{"led_from", "nothing"}}}}).Status, 422);
			CHECK(Asked.Said.at("led_from").get<std::string>().starts_with("The address of the website itself, and the name at the top of every page: this is the front page. ")); // also where nothing else leads there
			for (const Server::FHeaders& Other : {World.Second, World.Reader})
			{
				Asked.Who = Other;
				CHECK(Asked.Delete().Status != 200);
			}
			CHECK_EQ(Visit("/site").Status, 200);
		});

		Run("website removal: what leads there is listed up to thirty places", []
		{
			const FWebsiteWorld World;
			const st_id Rides = MakePage(World, "Rides", "rides");
			FJsonDoc Shared = World.Shared();
			Shared["menu"] = FJsonDoc::array();
			for (int Nth = 1; Nth <= 30; ++Nth)
			{
				Shared["menu"].push_back({{"id", "m" + std::to_string(Nth)}, {"title", "Way " + std::to_string(Nth)}, {"to", "/site/rides"}});
			}
			World.Share(Shared, 0);
			std::string Lines = FAsked(World.Writer, FJsonDoc::array({Rides})).Said.at("led_from").get<std::string>();
			CHECK(Lines.ends_with("\"Way 30\" in the menu"));
			World.Release(World.Home, ButtonTo("/site/rides"), 0);
			Lines = FAsked(World.Writer, FJsonDoc::array({Rides})).Said.at("led_from").get<std::string>();
			CHECK(Lines.ends_with("\"Way 30\" in the menu\nAnd 1 more"));
		});
	}

	void DeletedTests()
	{
		Run("website removal: a page leaves the menu together with it, for visitors and in one's own draft, and the history tells it", []
		{
			const FWebsiteWorld World;
			const st_id Rides = MakePage(World, "Rides", "rides");
			World.Release(Rides, GoodContent(), 0);
			const char* const Menu = R"([{"id": "m1", "title": "Rides", "to": "/site/rides"}, {"id": "m2", "title": "Home", "to": "/site"}, {"id": "m3", "title": "More", "list": [{"title": "Rides again", "to": "/site/rides"}]},
				{"id": "m4", "title": "Others", "list": [{"title": "Once more", "to": "/site/rides"}, {"title": "Front", "to": "/site"}]}])";
			World.Share(WithMenu(World, Menu), 0);
			FJsonDoc Drafted = WithMenu(World, Menu);
			Drafted["copyright"] = "Only drafted";
			CHECK_EQ(KeepShared(World.Writer, World.Site, Drafted, 1).Status, 200);
			const FRemote Done = FAsked(World.Writer, FJsonDoc::array({Rides})).Delete();
			CHECK_EQ(Done.Error(), std::string());
			CHECK_EQ(Done.Text("result"), std::string("Deleted: Rides"));
			CHECK_EQ(Visit("/site/rides").Status, 404);

			const FJsonDoc Left = ParseJson(R"([{"id": "m2", "title": "Home", "to": "/site"}, {"id": "m4", "title": "Others", "list": [{"title": "Front", "to": "/site"}]}])");
			const FJsonDoc Work = FJsonDoc::parse(AskShared(World.Writer, "work_on", FJsonDoc::array({World.Site})).Text("result"));
			CHECK_EQ(Work.at("content").at("menu"), Left);
			CHECK(Work.at("content").at("copyright") != "Only drafted"); // a draft is not published with it
			CHECK_EQ(Work.at("published").get<int>(), 2);
			CHECK(Has(Work.at("history").at(0).at("note").get<std::string>(), "Rides"));
			CHECK_EQ(Work.at("draft").at("content").at("menu"), Left);
			CHECK_EQ(Work.at("draft").at("content").at("copyright"), FJsonDoc("Only drafted"));
			CHECK_EQ(Work.at("draft").at("based_on").get<int>(), 2); // so that it can be published
			CHECK_EQ(AskShared(World.Writer, "publish", FJsonDoc::array({World.Site, "", 2})).Status, 200);
		});

		Run("website removal: a draft that somebody overtook stays so, and the menu stays as it is where that is wanted", []
		{
			const FWebsiteWorld World;
			const FJsonDoc Shared = WithMenu(World, R"([{"id": "m1", "title": "Rides", "to": "/site/rides"}, {"id": "m2", "title": "Tours", "to": "/site/tours"}])");
			CHECK_EQ(KeepShared(World.Second, World.Site, Shared).Status, 200);
			World.Share(Shared, 0);
			const auto WorkOfSecond = [&]
			{
				return FJsonDoc::parse(AskShared(World.Second, "work_on", FJsonDoc::array({World.Site})).Text("result"));
			};
			const FAsked Asked(World.Second, FJsonDoc::array({MakePage(World, "Rides", "rides")}));
			CHECK_EQ(On(World.Second, "website.removal", "write", {{"ids", {Asked.Id}}, {"values", {{"leaves_menu", false}}}}).Status, 200);
			CHECK_EQ(Asked.Delete().Status, 200);
			CHECK_EQ(WorkOfSecond().at("published").get<int>(), 1);
			CHECK_EQ(WorkOfSecond().at("content").at("menu").size(), size_t{2});
			CHECK_EQ(FAsked(World.Second, FJsonDoc::array({MakePage(World, "Tours", "tours")})).Delete().Status, 200);
			const FJsonDoc Work = WorkOfSecond();
			CHECK_EQ(Work.at("published").get<int>(), 2);
			CHECK_EQ(Work.at("draft").at("based_on").get<int>(), 0);
			CHECK_EQ(Work.at("draft").at("content").at("menu").size(), size_t{1});
		});

		Run("website removal: an address where an app has a page of its own leads there still, and stays in the menu", []
		{
			const FWebsiteWorld World({"tshop"}); // WebsitePartTests.cpp: it has a page at "shop"
			const auto MenuNow = [&]
			{ return FJsonDoc::parse(AskShared(World.Writer, "work_on", FJsonDoc::array({World.Site})).Text("result")).at("content").at("menu"); };
			World.Share(WithMenu(World, R"([{"id": "m1", "title": "Home", "to": "/site"}, {"id": "m2", "title": "Shop", "to": "/site/shop"}, {"id": "m3", "title": "Rides", "to": "/site/rides"}])"), 0);
			const FJsonDoc Before = MenuNow();
			const st_id Covered = MakePage(World, "Our shop", "shop"); // nobody is shown it, and the app answers
			CHECK(Has(Visit("/site/shop").Body, "The shop"));
			const FAsked Asked(World.Writer, FJsonDoc::array({Covered}));
			CHECK(!Has(Asked.Said.at("led_from").dump(), "Shop"));
			CHECK_EQ(Asked.Said.at("is_in_menu").get<bool>(), false);
			CHECK_EQ(Asked.Delete().Status, 200);
			CHECK_EQ(MenuNow(), Before);

			const st_id Shop = MakePage(World, "Our shop", "shop"); // published it covers the app's page, which is seen again after it
			World.Release(Shop, GoodContent(), 0);
			const FAsked Both(World.Writer, FJsonDoc::array({Shop, MakePage(World, "Rides", "rides")}));
			CHECK_EQ(Both.Said.at("led_from"), FJsonDoc("\"Rides\" in the menu"));
			CHECK_EQ(Both.Delete().Status, 200);
			CHECK_EQ(Visit("/site/shop").Status, 200);
			CHECK_EQ(MenuNow().size(), size_t{2});
			CHECK_EQ(MenuNow().at(1), Before.at(1));
		});

		Run("website removal: several pages go at once, and where nothing leads to them nothing is published", []
		{
			const FWebsiteWorld World;
			CHECK_EQ(KeepShared(World.Writer, World.Site, World.Shared()).Status, 200);
			const std::string Mark = MarkIn(AskShared(World.Writer, "work_on", FJsonDoc::array({World.Site})));
			const st_id One = MakePage(World, "One", "one");
			const FAsked Asked(World.Writer, FJsonDoc::array({One, MakePage(World, "Two", "two")}));
			const FAsked Late(World.Second, FJsonDoc::array({One}));
			CHECK_EQ(Asked.Title, std::string("Delete 2 pages?"));
			CHECK_EQ(Asked.Said.at("is_in_menu").get<bool>(), false);
			CHECK_EQ(Asked.Delete().Text("result"), std::string("Deleted: One, Two"));
			CHECK_EQ(MarkIn(AskShared(World.Writer, "work_on", FJsonDoc::array({World.Site}))), Mark); // a draft without them is not touched
			CHECK_EQ(Late.Delete().Text("result"), std::string("Nothing was deleted: somebody else had done it already."));
			CHECK_EQ(On(World.Writer, "website.page", "count", {{"domain", FJsonDoc::array()}}).Body.at("count").get<int>(), 1);
			CHECK_EQ(FJsonDoc::parse(AskShared(World.Writer, "work_on", FJsonDoc::array({World.Site})).Text("result")).at("published").get<int>(), 0);
		});
	}

	void TakenDownTests()
	{
		Run("website removal: a page that is only taken down leaves the menu where that is wanted, for visitors and in one's own draft, and is still there", []
		{
			const FWebsiteWorld World;
			const st_id Rides = MakePage(World, "Rides", "rides");
			World.Release(Rides, GoodContent(), 0);
			const FJsonDoc Shared = WithMenu(World, R"([{"id": "m1", "title": "Rides", "to": "/site/rides"}, {"id": "m2", "title": "Home", "to": "/site"}])");
			World.Share(Shared, 0);
			FJsonDoc Drafted = Shared;
			Drafted["copyright"] = "Only drafted";
			CHECK_EQ(KeepShared(World.Writer, World.Site, Drafted, 1).Status, 200);
			const auto TakeDown = [&](const Server::FHeaders& Who, const FJsonDoc& Context)
			{ return On(Who, "website.page", "call/take_down", {{"ids", {Rides}}, {"args", FJsonDoc::array()}, {"context", Context}}).Status; };
			const auto WorkNow = [&]
			{ return FJsonDoc::parse(AskShared(World.Writer, "work_on", FJsonDoc::array({World.Site})).Text("result")); };

			CHECK_EQ(TakeDown(World.Reader, {{"leaves_menu", true}}), 403);
			CHECK_EQ(Visit("/site/rides").Status, 200);
			CHECK_EQ(TakeDown(World.Writer, FJsonDoc::object()), 200);
			CHECK_EQ(Visit("/site/rides").Status, 404);
			CHECK_EQ(WorkNow().at("published").get<int>(), 1); // nobody asked for the menu
			CHECK_EQ(WorkNow().at("content").at("menu").size(), size_t{2});

			CHECK_EQ(TakeDown(World.Writer, {{"leaves_menu", true}}), 200);
			const FJsonDoc Work = WorkNow();
			const FJsonDoc Left = ParseJson(R"([{"id": "m2", "title": "Home", "to": "/site"}])");
			CHECK_EQ(Work.at("content").at("menu"), Left);
			CHECK_EQ(Work.at("draft").at("content").at("menu"), Left);
			CHECK_EQ(Work.at("draft").at("content").at("copyright"), FJsonDoc("Only drafted"));
			CHECK_EQ(Work.at("history").at(0).at("note"), FJsonDoc("Taken out of the menu, as the page was taken down: Rides"));
			CHECK_EQ(On(World.Writer, "website.page", "count", {{"domain", FJsonDoc::array()}}).Body.at("count").get<int>(), 2);
		});
	}

	void AppsWebsiteRemovalTestsEach()
	{
		AskedTests();
		DeletedTests();
		TakenDownTests();
	}
} // namespace

extern const FArea AppsWebsiteRemovalTests;
constinit const FArea AppsWebsiteRemovalTests("website removal", {}, AppsWebsiteRemovalTestsEach);
