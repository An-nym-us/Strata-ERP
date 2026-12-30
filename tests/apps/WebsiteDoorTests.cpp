// The ways into the editor of the website: its menu entry, the button of a page, and a page that is drawn before it is made.
#include "WebsiteWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"
#include "worlds/StockWorld.h"

#include <algorithm>
#include <string>

using namespace Strata;
using namespace WebsiteTests;

namespace
{
	// Whether this person is given the screen that leads to the editor.
	bool HasScreen(const Server::FHeaders& Who)
	{
		return std::ranges::any_of(AskAs(Who, "GET", "/api/screens").Body, [](const FJsonDoc& One)
		{ return One["tag"] == "website.edit" && One["module"] == "/studio/open.js"; });
	}
	FRemote Edit(const Server::FHeaders& Who, const FJsonDoc& Pages)
	{
		return On(Who, "website.page", "call/edit_page", {{"ids", Pages}, {"args", FJsonDoc::array()}});
	}
	// A page that is not made yet, as it is drawn to choose what a new one begins with.
	FRemote DrawNew(const Server::FHeaders& Who, const FJsonDoc& More = {{"name", "Our bikes"}})
	{
		FJsonDoc Body{{"page", 0}, {"content", GoodContent()}, {"site", nullptr}};
		Body.update(More);
		return AskAs(Who, "POST", "/api/website/draw", Body);
	}

	void WayTests()
	{
		Run("website door: an editor finds the way to the editor first in the app's menu, and nobody else has it", []
		{
			const FWebsiteWorld World;
			const FJsonDoc Menus = AskAs(World.Writer, "GET", "/api/menus").Body;
			CHECK(HasMenu(Menus, {"Website", "Edit website"}));
			const auto App = std::ranges::find_if(Menus, [](const FJsonDoc& One)
			{ return One["name"] == "Website"; });
			CHECK(App != Menus.end() && App->at("children").at(0).at("name") == "Edit website");
			CHECK(HasScreen(World.Writer));
			CHECK(!HasMenu(AskAs(World.Reader, "GET", "/api/menus").Body, {"Website"}));
			CHECK(!HasScreen(World.Reader));
		});

		Run("website door: the button of a page opens that page in the editor, for who may arrange it", []
		{
			const FWebsiteWorld World;
			const st_id Bikes = On(World.Writer, "website.page", "create", {{"values", {{"name", "Bikes"}}}}).Body.at("id").get<st_id>();
			for (const st_id Page : {World.Home, Bikes})
			{
				const FRemote Opened = Edit(World.Writer, {Page});
				CHECK_EQ(Opened.Error(), std::string());
				CHECK(Opened.Body.at("result") == FJsonDoc({{"type", "ir.actions.act_url"}, {"url", "/studio#/website/" + std::to_string(Page)}, {"target", "self"}}));
			}
			CHECK_EQ(Edit(World.Reader, {World.Home}).Status, 403);
			CHECK_EQ(Edit({}, {World.Home}).Status, 401);
			CHECK(Edit(World.Writer, {Bikes + 1000}).Status >= 400);
			CHECK(Edit(World.Writer, FJsonDoc::array()).Status >= 400);
			const FJsonDoc Views{{"views", FJsonDoc::array({FJsonDoc::array({false, "form"})})}};
			CHECK(Has(On(World.Writer, "website.page", "get_views", Views).Body.at("views").at("form").at("arch").get<std::string>(), "edit_page"));
		});
	}

	void NewPageTests()
	{
		Run("website door: a page is drawn before it is made for who may make one, and none is made by it", []
		{
			const FWebsiteWorld World;
			const auto Pages = [&]
			{ return On(World.Writer, "website.page", "search_count", {{"domain", FJsonDoc::array()}}).Body; };
			const FJsonDoc Before = Pages();
			const FRemote Drawn = DrawNew(World.Writer);
			CHECK_EQ(Drawn.Error(), std::string());
			CHECK(Has(Drawn.Body.at("html").get<std::string>(), "Good morning") && Has(Drawn.Body.at("html").get<std::string>(), "Our bikes"));
			CHECK_EQ(Pages(), Before);
			CHECK_EQ(DrawNew(World.Reader).Status, 403);
			CHECK_EQ(DrawNew({}).Status, 401);
			CHECK_EQ(Server::Handle("POST", "/api/website/draw", "no JSON", World.Reader).Status, 403);
			CHECK_EQ(Server::Handle("POST", "/api/website/draw", "no JSON", World.Writer).Status, 422);
			CHECK_EQ(AskAs(World.Writer, "GET", "/api/website/draw").Status, 405);
		});

		Run("website door: a page that is not made yet has a name a page can have, and what a page may hold", []
		{
			const FWebsiteWorld World;
			const std::string Why = "A page's name is a few words.";
			for (const FJsonDoc& Name : {FJsonDoc(""), FJsonDoc(nullptr), FJsonDoc(5), FJsonDoc(std::string(1001, 'a'))})
			{
				const FRemote Refused = DrawNew(World.Writer, {{"name", Name}});
				CHECK(Refused.Status == 422 && Refused.Error() == Why);
			}
			CHECK_EQ(DrawNew(World.Writer, {{"name", std::string(1000, 'a')}}).Status, 200);
			const FRemote Script = DrawNew(World.Writer, {{"name", "<script>x</script>"}});
			CHECK(Script.Status == 200 && !Has(Script.Body.at("html").get<std::string>(), "<script>x"));
			CHECK_EQ(DrawNew(World.Writer, {{"name", "Bikes"}, {"content", Changed("/sections/0/items/2/to", "javascript:alert(1)")}}).Status, 422);
			CHECK_EQ(DrawNew(World.Writer, {{"name", "Bikes"}, {"language", "xx\"><script>"}}).Status, 422);
			// Only the number 0 says so: anything else is a page that is there, or none.
			for (const FJsonDoc& Page : {FJsonDoc(nullptr), FJsonDoc("0"), FJsonDoc(0.5), FJsonDoc(-1), FJsonDoc(false), FJsonDoc(World.Home + 1000)})
			{
				CHECK_EQ(DrawNew(World.Writer, {{"name", "Bikes"}, {"page", Page}}).Status, 404);
			}
			CHECK_EQ(AskAs(World.Writer, "POST", "/api/website/draw", {{"name", "Bikes"}, {"content", GoodContent()}}).Status, 404);
		});

		Run("website door: a page that is not made yet hides no page of an app, and its name is among its words", []
		{
			const FWebsiteWorld World({"tshop"}); // WebsitePartTests.cpp: the front page is its own
			CHECK(Draw(World.Writer, World.Home, GoodContent()).Body.at("covers") == true);
			const FRemote New = DrawNew(World.Writer);
			CHECK(New.Status == 200 && New.Body.at("covers") == false && !New.Body.contains("words"));
			FJsonDoc Shared = World.Shared();
			Shared["languages"] = ParseJson(R"([{"code": "en", "name": "English"}, {"code": "fr", "name": "Français"}])");
			const FRemote French = DrawNew(World.Writer, {{"name", "Our bikes"}, {"site", Shared}, {"language", "fr"}});
			CHECK_EQ(French.Error(), std::string());
			CHECK(French.Body.at("words").at("page").at(0) == "Our bikes");
		});
	}

	void AppsWebsiteDoorTestsEach()
	{
		WayTests();
		NewPageTests();
	}
} // namespace

extern const FArea AppsWebsiteDoorTests;
constinit const FArea AppsWebsiteDoorTests("website door", {}, AppsWebsiteDoorTestsEach);
