// How long a page of the website may get once it is drawn (apps/website/Render.h, PageDrawing.h): a small text can stand on it
// very often. What gets too long is refused before visitors see it, and answered with a short page where it is there all the same.
#include "WebsiteWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "worlds/FixedText.h"
#include "worlds/LoginWorld.h"

#include <website/Render.h>

#include <cstddef>
#include <string>
#include <string_view>

using namespace Strata;
using namespace WebsiteTests;

namespace
{
	constexpr FFixedText TooLong = "This page gets too long to be shown. Take something away from it, or make two pages of it.";

	// A page of so many full tables, with a tick in every cell, and `Words` below them.
	FJsonDoc Ticked(int Tables, const std::string& Words = "End")
	{
		FJsonDoc Table = PieceOf("table");
		Table["list"] = FJsonDoc::array();
		for (int Line = 0; Line < 40; ++Line)
		{
			Table["list"].push_back({{"cells", {"+", "+", "+", "+", "+", "+", "+", "+"}}});
		}
		FJsonDoc Pieces = FJsonDoc::array();
		for (int Nth = 0; Nth < Tables; ++Nth)
		{
			Pieces.push_back(Table);
		}
		Pieces.push_back({{"type", "words"}, {"text", FJsonDoc::array({{{"t", Words}}})}});
		return PageOf(Pieces);
	}

	// So many bytes of HTML, in as few letters as can be.
	std::string Written(size_t Bytes)
	{
		return std::string(Bytes / 5, '&') + std::string(Bytes % 5, 'a');
	}

	struct FLengthWorld : FWebsiteWorld
	{
		FLengthWorld() = default;
		FLengthWorld(const FLengthWorld&) = delete;
		FLengthWorld& operator=(const FLengthWorld&) = delete;
		FLengthWorld(FLengthWorld&&) = delete;
		FLengthWorld& operator=(FLengthWorld&&) = delete;
		~FLengthWorld() = default;
		// What all pages share, in two languages, the word behind each tick in this one as long as it may be: 450 letters of which each
		// is written as four.
		[[nodiscard]] FJsonDoc LongYes(const char* Language) const
		{
			FJsonDoc Out = Shared();
			Out["languages"] = ParseJson(R"([{"code": "en", "name": "English"}, {"code": "fr", "name": "Français"}])");
			Out["own_words"] = {{Language, {{"Yes", std::string(450, '<')}}}};
			return Out;
		}
		[[nodiscard]] std::string PublishShared(const FJsonDoc& Common, int Based) const
		{
			CHECK_EQ(KeepShared(Writer, Site, Common, Based).Error(), std::string());
			return AskShared(Writer, "publish", FJsonDoc::array({Site, "", Based})).Error();
		}
		// Puts the front page and what all pages share into the database past every check.
		void PutHome(const FJsonDoc& Content) const
		{
			PutRaw("website_page", Home, "content", FValue(std::string_view(Content.dump())));
		}
		void PutShared(const FJsonDoc& Common) const
		{
			PutRaw("website", Site, "content", FValue(std::string_view(Common.dump())));
		}
	};
	constexpr int Many = 13; // tables, as many as a page holds: too long with a long word in them, and with a short one not

	// So many links in the menu that it is too long by itself: each is written twice, and its letters as four.
	FJsonDoc LongMenu(int Entries = 30)
	{
		FJsonDoc Out = FJsonDoc::array();
		for (int Nth = 0; Nth < Entries; ++Nth)
		{
			Out.push_back({{"id", "m" + std::to_string(Nth)}, {"title", "More"}, {"list", FJsonDoc::array()}});
			for (int Line = 0; Line < 24; ++Line)
			{
				Out.back().at("list").push_back({{"title", std::string(1000, '<')}, {"to", "/site"}});
			}
		}
		return Out;
	}

	// Whether an editor is shown why there is no page, in the look of the website, and with something to pick.
	bool IsNote(const std::string& Html)
	{
		return Html.size() < 5000 && Has(Html, TooLong) && Has(Html, "href=\"/site/assets/theme/") && Has(Html, "data-part=\"header\"") && Has(Html, "data-part=\"footer\"") && !Has(Html, "data-section");
	}

	void DrawnTests()
	{
		Run("website length: an editor is drawn a page up to what anybody is shown, and not a byte past it", []
		{
			const FLengthWorld World;
			const FJsonDoc Common = World.LongYes("en");
			const size_t Before = World.Drawn(Ticked(Many, "a"), Common).size();
			CHECK(Before > Website::LongestPage && Before < Website::LongestShown);
			const size_t Room = Website::LongestShown - Before + 1;
			CHECK_EQ(World.Drawn(Ticked(Many, Written(Room)), Common).size(), Website::LongestShown);
			CHECK(IsNote(World.Drawn(Ticked(Many, Written(Room + 1)), Common)));
		});

		Run("website length: an editor of a page that is too long, and its menu too, is still shown a header and a footer to pick", []
		{
			const FLengthWorld World;
			FJsonDoc Common = World.LongYes("ar");
			Common["menu"] = LongMenu();
			Common["languages"] = ParseJson(R"([{"code": "ar", "name": "العربية"}])");
			const std::string Note = World.Drawn(Ticked(Many, Written(4000000)), Common);
			CHECK(IsNote(Note) && !Has(Note, "&lt;&lt;") && Has(Note, "<html lang=\"ar\" dir=\"rtl\">") && Has(Note, "<title>Home</title>"));
		});
	}

	void PublishedTests()
	{
		Run("website length: a page that gets too long is not published, and its draft is kept", []
		{
			const FLengthWorld World;
			const FJsonDoc Before = World.Shared();
			World.Share(World.LongYes("en"), 0);
			CHECK_EQ(Keep(World.Writer, World.Home, Ticked(Many)).Error(), std::string());
			CHECK_EQ(Publish(World.Writer, World.Home, "", 0).Error(), TooLong);
			CHECK_EQ(Visit("/site").Status, 404);
			CHECK(!WorkOn(World.Writer, World.Home)["draft"].is_null());
			World.Share(Before, 1);
			CHECK_EQ(Publish(World.Writer, World.Home, "", 0).Error(), std::string());
			CHECK_EQ(Visit("/site").Status, 200);
		});

		Run("website length: a page is published up to its limit, and not a byte past it", []
		{
			const FLengthWorld World;
			World.Release(World.Home, Ticked(1, "a"), 0);
			const size_t Room = Website::LongestPage - Visit("/site").Body.size() + 1;
			World.Release(World.Home, Ticked(1, Written(Room)), 1);
			CHECK_EQ(Visit("/site").Body.size(), Website::LongestPage);
			CHECK_EQ(Keep(World.Writer, World.Home, Ticked(1, Written(Room + 1)), 2).Error(), std::string());
			CHECK_EQ(Publish(World.Writer, World.Home, "", 2).Error(), TooLong);
		});

		Run("website length: a page is looked at in every language before it is published", []
		{
			const FLengthWorld World;
			World.Share(World.LongYes("fr"), 0);
			CHECK_EQ(Keep(World.Writer, World.Home, Ticked(Many)).Error(), std::string());
			CHECK_EQ(Publish(World.Writer, World.Home, "", 0).Error(), std::string("In \"Français\" this page gets too long to be shown. Take something away from it, or make two pages of it."));
			CHECK_EQ(Visit("/site").Status, 404);
		});

		Run("website length: what all pages share is not published where it makes a page too long that visitors see", []
		{
			const FLengthWorld World;
			const st_id Unseen = On(World.Writer, "website.page", "create", {{"values", {{"name", "Unseen"}}}}).Body.at("id").get<st_id>();
			PutRaw("website_page", Unseen, "content", FValue(std::string_view(Ticked(Many).dump())));
			CHECK_EQ(World.PublishShared(World.LongYes("en"), 0), std::string()); // nobody sees that page
			World.Share(World.LongYes("de"), 1);
			World.Release(World.Home, Ticked(Many), 0);
			for (const char* const Language : {"en", "fr"})
			{
				CHECK_EQ(World.PublishShared(World.LongYes(Language), 2), std::string("With this the page \"Home\" gets too long to be shown. Take something away from the menu, the footer or the website's own words."));
			}
			CHECK(Visit("/site").Status == 200 && Visit("/site/fr").Status == 200);
			// A page that is too long already keeps nobody from changing something else.
			World.PutShared(World.LongYes("en"));
			FJsonDoc Renamed = World.LongYes("en");
			Renamed["header"]["name"] = "Mill Bikes";
			CHECK_EQ(World.PublishShared(Renamed, 2), std::string());
			// But not from having it shown.
			World.PutHome(Ticked(Many, Written(3000000)));
			CHECK_EQ(Visit("/site").Status, 200);
			Renamed["menu"] = LongMenu(12);
			CHECK_EQ(World.PublishShared(Renamed, 3), std::string("With this the page \"Home\" gets too long to be shown. Take something away from the menu, the footer or the website's own words."));
			World.PutHome(Ticked(Many, Written(4800000)));
			CHECK_EQ(World.PublishShared(World.LongYes("en"), 3), std::string()); // it is not shown now either
		});

		Run("website length: a menu is not published where it takes a page away in one language, though it was away in another before", []
		{
			const FLengthWorld World;
			FJsonDoc Common = World.LongYes("fr");
			World.Share(Common, 0);
			World.Release(World.Home, GoodContent(), 0);
			const size_t Room = Website::LongestShown - World.Drawn(Ticked(Many, "a"), Common).size();
			World.PutHome(Ticked(Many, Written(Room - 500000)));
			CHECK(Visit("/site").Status == 200 && Visit("/site/fr").Status == 503);
			Common["menu"] = LongMenu(12);
			CHECK_EQ(World.PublishShared(Common, 1), std::string("With this the page \"Home\" gets too long to be shown. Take something away from the menu, the footer or the website's own words."));
			CHECK_EQ(Visit("/site").Status, 200);
			Common["menu"] = LongMenu(1);
			CHECK_EQ(World.PublishShared(Common, 1), std::string());
			CHECK(Visit("/site").Status == 200 && Visit("/site/fr").Status == 503);
		});

		Run("website length: a menu that is too long by itself is not published", []
		{
			const FLengthWorld World;
			FJsonDoc Common = World.Shared();
			Common["menu"] = LongMenu();
			CHECK_EQ(World.PublishShared(Common, 0), std::string("The header, the menu or the footer gets too long to be shown. Take something away from it."));
		});
	}

	void VisitedTests()
	{
		Run("website length: a page that was published before there was a limit is shown to visitors and to its editor, and only not published again", []
		{
			const FLengthWorld World;
			World.Release(World.Home, GoodContent(), 0);
			const FJsonDoc Long = Ticked(1, Written(4800000));
			World.PutHome(Long);
			const Server::FReply Shown = Visit("/site");
			CHECK(Shown.Status == 200 && Shown.Body.size() > Website::LongestPage && Has(Shown.Body, "</html>"));
			CHECK(Has(World.Drawn(Long, World.Shared()), "data-section"));
			CHECK_EQ(Keep(World.Writer, World.Home, Long, 1).Error(), std::string());
			CHECK_EQ(Publish(World.Writer, World.Home, "", 1).Error(), TooLong);
			CHECK_EQ(Visit("/site").Status, 200);
		});

		Run("website length: a visitor of a page that got too long is told in a few words that it is not shown now", []
		{
			const FLengthWorld World;
			const auto IsShort = [](const char* Path)
			{
				const Server::FReply Answer = Visit(Path);
				return Answer.Status == 503 && Answer.Body.size() < 1000 && Has(Answer.Body, "<h1>This page cannot be shown at the moment.</h1>") && Has(Answer.Header("Content-Type"), "text/html") && Has(Answer.Header("Content-Security-Policy"), "default-src 'none'") && !Has(Answer.Header("Content-Security-Policy"), "script-src");
			};
			World.Share(World.LongYes("de"), 0);
			World.Release(World.Home, GoodContent(), 0);
			World.PutHome(Ticked(Many, Written(4600000)));
			CHECK_EQ(Visit("/site").Status, 200);
			World.PutShared(World.LongYes("fr"));
			CHECK(Visit("/site").Status == 200 && IsShort("/site/fr"));
			World.PutShared(World.LongYes("en"));
			CHECK(IsShort("/site") && Visit("/site/none").Status == 404);
			// Where there is no page that is said with the whole menu, for as long as any page is shown with it.
			FJsonDoc Common = World.Shared();
			Common["menu"] = LongMenu();
			World.PutShared(Common);
			const Server::FReply Missing = Visit("/site/none");
			CHECK(Missing.Status == 404 && Missing.Body.size() > Website::LongestPage && Has(Missing.Body, "</html>"));
			Common["menu"] = LongMenu(90);
			World.PutShared(Common);
			CHECK(IsShort("/site/none"));
		});
	}

	void AppsWebsiteLengthTestsEach()
	{
		DrawnTests();
		PublishedTests();
		VisitedTests();
	}
} // namespace

extern const FArea AppsWebsiteLengthTests;
constinit const FArea AppsWebsiteLengthTests("website length", {}, AppsWebsiteLengthTestsEach);
