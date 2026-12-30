// How high and wide a section is, where its content stands and how much room it has; how its picture is shaded and what of it stays
// in sight; and the box behind a piece: each is drawn when somebody chose it, and never else.
#include "WebsiteWorld.h"
#include "Harness.h"
#include "worlds/FixedText.h"
#include "worlds/LoginWorld.h"

#include <Strata/TextPatterns.h>
#include <website/Content.h>
#include <website/Pieces.h>

#include <algorithm>
#include <cstddef>
#include <format>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace WebsiteTests;

namespace
{
	constexpr FFixedText Plain = "section bg-ground room-normal";
	constexpr FFixedText OnArt = "section bg-art room-normal ink-light";
	constexpr FFixedText PieceItself = "<hr class=\"line-thin\">"; // the smallest there is

	// The classes of the first element whose start begins with `Start`, or everything where there is none.
	std::string ClassesAfter(const std::string& Html, const std::string& Start)
	{
		const size_t From = Html.find(Start + " class=\"");
		const size_t Begin = From + Start.size() + std::string_view(" class=\"").size();
		return From == std::string::npos ? Html : Html.substr(Begin, Html.find('"', Begin) - Begin);
	}

	// The classes of the one section of a page that says this, with these pieces.
	std::string SectionClasses(const FWebsiteWorld& World, const std::string& Says, const FJsonDoc& Pieces = FJsonDoc::array())
	{
		return ClassesAfter(Shown(World, PageOf(Pieces, ParseJson(Says.c_str())).dump()), "<section id=\"s1\"");
	}

	// The one piece of a page as it is drawn, from its place on, in a section that says this.
	std::string PieceShown(const FWebsiteWorld& World, const std::string& Says, const std::string& SectionSays = "{}")
	{
		const std::string Main = InTag(Shown(World, PageOf(FJsonDoc::array({ParseJson(Says.c_str())}), ParseJson(SectionSays.c_str())).dump()), "main");
		const size_t From = Main.find("<div class=\"item ");
		const size_t To = Main.find("</div></div></section>", From);
		return From == std::string::npos || To == std::string::npos ? Main : Main.substr(From, To - From);
	}

	// The classes of the box behind a piece of this kind that says this, "none" where it has no box.
	std::string BoxOf(const FWebsiteWorld& World, const std::string& Type, const std::string& Says)
	{
		const std::string Piece = PieceShown(World, std::format(R"({{"type": "{}", {}}})", Type, Says));
		const std::string Start = "<div class=\"box";
		const size_t From = Piece.find(Start);
		return From == std::string::npos ? "none" : Piece.substr(From + 12, Piece.find('"', From + 12) - From - 12);
	}

	void PlaceTests()
	{
		Run("website: a section is as high, as wide and as roomy as somebody chose, and nothing is said of what nobody did", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			const std::vector<std::pair<const char*, const char*>> Cases = {
				{R"({})", ""},
				{R"({"height": "", "stands": "middle", "width": "page", "apart": "usual"})", ""},
				{R"({"height": "half"})", " high-half"},
				{R"({"height": "most", "stands": "middle"})", " high-most"},
				{R"({"height": "whole", "stands": "bottom"})", " high-whole stands-bottom"},
				{R"({"height": "whole", "stands": "top"})", " high-whole stands-top"},
				{R"({"stands": "top"})", ""}, // as high as its content it has no place to stand at
				{R"({"width": "narrow"})", " width-narrow"},
				{R"({"width": "edge", "apart": "none"})", " width-edge apart-none"},
				{R"({"room_above": 0, "room_below": 8})", " above-0 below-8"},
				{R"({"room_above": 3})", " above-3"},
				{R"({"room_below": 0})", " below-0"},
				{R"json({"height": "\"><b", "stands": 1, "width": "full", "apart": [], "room_above": 9, "room_below": -1})json", ""},
				{R"({"room_above": "3", "room_below": 1.5})", ""},
			};
			for (const auto& [Says, Classes] : Cases)
			{
				CHECK_EQ(SectionClasses(World, Says), Plain + Classes);
			}
			CHECK_EQ(SectionClasses(World, R"({"room": "small", "edge": "wave", "room_below": 2, "width": "wide"})"), std::string("section bg-ground room-small with-edge width-wide below-2"));
			CHECK(Has(World.Drawn(PageOf(FJsonDoc::array(), {{"height", "half"}})), "class=\"section bg-ground room-normal high-half\" data-section=\"s1\"")); // the editor sees it too
		});

		Run("website: a window over the page is as high and wide as windows are", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			const FJsonDoc Window = PageOf(FJsonDoc::array({{{"type", "map"}}}), ParseJson(R"({"window": "end", "height": "whole", "stands": "top", "width": "edge", "apart": "none", "room_above": 0})"));
			const std::string Page = Shown(World, Window.dump());
			CHECK(Has(Page, "class=\"section bg-ground room-normal\""));
			CHECK(!Has(Page, " bleeds") && Has(Page, "<div class=\"item col-1 span-12 row-1 rows-1\">"));
		});

		Run("website: from edge to edge only pictures go to the very edge, but for one in a box", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			const std::string Edge = R"({"width": "edge"})";
			for (const FJsonDoc& Piece : EveryPiece())
			{
				const std::string Type = Piece["type"].get<std::string>();
				const bool bPicture = Type == "picture" || Type == "slides" || Type == "wall" || Type == "compare" || Type == "film" || Type == "map";
				CHECK_EQ(Type + (Has(PieceShown(World, Piece.dump(), Edge), " rows-1 bleeds\"") ? " bleeds" : ""), Type + (bPicture ? " bleeds" : ""));
				CHECK(!Has(PieceShown(World, Piece.dump(), R"({"width": "wide"})"), " bleeds"));
			}
			CHECK(Has(PieceShown(World, R"({"type": "map", "box_corner": "square"})", Edge), " bleeds\"><div class=\"box box-corner-square\">"));
			for (const char* const Boxed : {R"({"type": "map", "box": "soft"})", R"({"type": "map", "box_line": "thin"})", R"({"type": "map", "box_corner": "much"})"})
			{
				CHECK(!Has(PieceShown(World, Boxed, Edge), " bleeds"));
			}
		});
	}

	void ShadeTests()
	{
		Run("website: a picture is shaded as much and in the colour somebody chose, where its words are", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			const FJsonDoc Title = FJsonDoc::array({ParseJson(R"({"type": "title", "text": [{"t": "Hello"}], "col": 3, "span": 5})")});
			const auto Shade = [&](const std::string& Says, const FJsonDoc& Pieces)
			{ return SectionClasses(World, R"({"background": "art:hills")" + Says + "}", Pieces); };
			const std::vector<std::pair<const char*, const char*>> WithWords = {
				{"", " shaded words-from-3 words-to-7"},
				{R"(, "shade": "usual", "shade_in": "", "focus": "")", " shaded words-from-3 words-to-7"},
				{R"(, "shade": "none")", ""},
				{R"(, "shade": "none", "shade_in": "main")", ""},
				{R"(, "shade": "little")", " shaded words-from-3 words-to-7 shade-little"},
				{R"(, "shade_in": "main")", " shaded words-from-3 words-to-7 shade-usual shade-in-main"},
				{R"(, "shade": "much", "shade_in": "ground")", " shaded words-from-3 words-to-7 shade-much shade-in-ground"},
				{R"(, "shade": "full")", " shaded words-from-1 words-to-12 shade-full"},
				{R"(, "shade": "dark", "shade_in": 5, "focus": "corner")", " shaded words-from-3 words-to-7"},
				{R"(, "focus": "left")", " shaded words-from-3 words-to-7 view-left"},
			};
			for (const auto& [Says, Classes] : WithWords)
			{
				CHECK_EQ(Shade(Says, Title), OnArt + Classes);
			}
			// Without words there is a shade only for who asks for one, and it goes from side to side.
			CHECK_EQ(Shade("", FJsonDoc::array()), std::string(OnArt));
			CHECK_EQ(Shade(R"(, "shade": "little")", FJsonDoc::array()), OnArt + " shaded words-from-1 words-to-12 shade-little");
			CHECK_EQ(Shade(R"(, "shade_in": "spark")", FJsonDoc::array()), OnArt + " shaded words-from-1 words-to-12 shade-usual shade-in-spark");
			// What stands on a colour has neither.
			CHECK_EQ(SectionClasses(World, R"({"shade": "full", "shade_in": "main", "focus": "top"})", Title), std::string(Plain));
		});

		Run("website: words on a box of their own need no shade of the picture behind them", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			const auto Boxed = [&](const char* Key, const char* Value)
			{ return SectionClasses(World, R"({"background": "art:hills"})", FJsonDoc::array({{{"type", "title"}, {"text", {{{"t", "Hello"}}}}, {Key, Value}}})); };
			CHECK_EQ(Boxed("box", "soft"), std::string(OnArt));
			CHECK_EQ(Boxed("box", ""), OnArt + " shaded words-from-1 words-to-12");
			CHECK_EQ(Boxed("box_line", "thin"), OnArt + " shaded words-from-1 words-to-12"); // the picture is seen through that
		});
	}

	void BoxTests()
	{
		Run("website: a piece stands in its place and in a box as somebody chose, and is drawn as before where nobody did", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			const std::string Place = "<div class=\"item col-1 span-12 row-1 rows-1";
			CHECK_EQ(PieceShown(World, R"({"type": "line"})"), Place + "\">" + PieceItself);
			CHECK_EQ(PieceShown(World, R"({"type": "line", "stands": "", "box": "", "box_line": "", "box_corner": "", "box_shadow": "", "box_room": "large"})"), Place + "\">" + PieceItself);
			CHECK_EQ(PieceShown(World, R"json({"type": "line", "stands": "\"><b", "box": "\"><b", "box_line": 1, "box_corner": [], "box_shadow": "x"})json"), Place + "\">" + PieceItself);
			CHECK_EQ(PieceShown(World, R"({"type": "line", "stands": "bottom"})"), Place + " stands-bottom\">" + PieceItself);
			CHECK_EQ(PieceShown(World, R"({"type": "line", "stands": "top", "box": "main"})"), Place + " stands-top\"><div class=\"box box-main box-room-usual\">" + PieceItself + "</div>");
			CHECK(Has(World.Drawn(PageOf(FJsonDoc::array({{{"type", "line"}, {"box", "soft"}}}))), "data-item=\"p1\"><div class=\"box box-soft box-room-usual\">" + PieceItself + "</div>"));
		});

		Run("website: there is room inside a box, but not between a picture or a card and the line around it, until somebody says so", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			const std::string All = R"("box": "dark", "box_line": "thick", "box_shadow": "strong", "box_corner": "much", "box_room": )";
			CHECK_EQ(BoxOf(World, "line", All + R"("large")"), std::string("box box-dark box-line-thick box-shadow-strong box-corner-much box-room-large"));
			CHECK_EQ(BoxOf(World, "line", All + R"("none")"), std::string("box box-dark box-line-thick box-shadow-strong box-corner-much"));
			CHECK_EQ(BoxOf(World, "line", R"("box_line": "thin")"), std::string("box box-line-thin box-room-usual"));
			CHECK_EQ(BoxOf(World, "line", R"("box_shadow": "soft", "box_room": "small")"), std::string("box box-shadow-soft box-room-small"));
			CHECK_EQ(BoxOf(World, "line", R"("box_corner": "little", "box_room": "large")"), std::string("box box-corner-little"));
			CHECK_EQ(BoxOf(World, "line", R"("box_room": "large")"), std::string("none"));
			CHECK_EQ(BoxOf(World, "nobody.knows", R"("box": "dark")"), std::string("none")); // where nothing is drawn there is no empty box either
			for (const char* const OwnFace : {"card", "price", "map"})
			{
				CHECK_EQ(BoxOf(World, OwnFace, R"("box_line": "thin")"), std::string("box box-line-thin"));
				CHECK_EQ(BoxOf(World, OwnFace, R"("box_line": "thin", "box_room": "small")"), std::string("box box-line-thin box-room-small"));
				CHECK_EQ(BoxOf(World, OwnFace, R"("box": "soft")"), std::string("box box-soft box-room-usual"));
			}
		});
	}

	// The names of a look with their colours, as its stylesheet says them.
	std::map<std::string, std::string> ColoursOf(const std::string& Look)
	{
		const std::regex OneColour(R"re(--([a-z-]+):(#[0-9a-f]{6}))re");
		const std::string Theme = Visit("/site/assets/theme/" + Look + ".css").Body;
		std::map<std::string, std::string> Out;
		for (std::sregex_iterator Colour(Theme.begin(), Theme.end(), OneColour), End; Colour != End; ++Colour)
		{
			Out.emplace(Colour->str(1), Colour->str(2));
		}
		return Out;
	}

	void StyleTests()
	{
		Run("website: everything that can be chosen of a section's place, its shade and a box is drawn by the stylesheet", []
		{
			const FWebsiteWorld World;
			const std::string Styles = Visit("/site/assets/site.css").Body;
			const std::vector<std::pair<const char*, Website::FChoices>> Lists = {{"high-", Website::Heights}, {"stands-", Website::Stands}, {"width-", Website::Widths}, {"apart-", Website::Gaps}, {"shade-in-", Website::Tints}, {"view-", Website::SectionFocuses}, {"stands-", Website::ItemStands}, {"box-", Website::BoxGrounds}, {"box-line-", Website::BoxLines}, {"box-corner-", Website::BoxCorners}, {"box-shadow-", Website::BoxShadows}};
			for (const auto& [Name, Choices] : Lists)
			{
				for (const std::string_view Word : Choices.subspan(1))
				{
					CHECK_EQ(Drawn(Styles, std::format(".{}{}", Name, Word)), std::format(".{}{}", Name, Word));
				}
			}
			for (const char* const Class : {".shade-usual{", ".shade-little{", ".shade-much{", ".shade-full{", ".box-room-usual{", ".box-room-small{", ".box-room-large{"})
			{
				CHECK_EQ(Drawn(Styles, Class), std::string(Class));
			}
			for (int Step = 0; Step <= Website::MostRoomStep; ++Step)
			{
				CHECK(Has(Styles, std::format(".above-{}{{--above:", Step)) && Has(Styles, std::format(".below-{}{{--below:", Step)));
			}
			CHECK(!Has(Styles, std::format(".above-{}", Website::MostRoomStep + 1)));
		});

		Run("website: no section is as high as the window of the editor, which is as high as its page", []
		{
			const FWebsiteWorld World;
			const std::string Styles = Visit("/site/assets/site.css").Body;
			const std::string Named = "var(--screen,100svh)";
			CHECK(Has(Styles, ".arranged{--screen:800px}") && Has(Styles, ".arranged{--screen:700px}"));
			CHECK(Has(World.Drawn(GoodContent()), "<body class=\"arranged"));
			size_t Met = 0;
			for (size_t At = Styles.find("vh"); At != std::string::npos; At = Styles.find("vh", At + 1))
			{
				const std::string Line = Styles.substr(Styles.rfind('\n', At) + 1, 12);
				const bool bNamed = At > Named.size() && Styles.substr(At + 3 - Named.size(), Named.size()) == Named;
				const bool bNoSection = Line.starts_with("body{") || Line.starts_with(".window{") || Line.starts_with(".sheet nav{") || Line.starts_with(".large{");
				CHECK_EQ(bNamed || bNoSection ? "" : Line, std::string());
				Met += bNamed ? 1 : 0;
			}
			CHECK_EQ(Met, size_t{2});
		});

		Run("website: buttons in a box can be read in every look, and the box's own words too", []
		{
			const FWebsiteWorld World;
			const std::string Styles = Visit("/site/assets/site.css").Body;
			const std::regex OneRule(R"re((\.box[^{]*)\{background:var\(--([a-z-]+)\);(?:border-color:var\(--[a-z-]+\);)?color:var\(--([a-z-]+)\))re");
			for (const char* const Look : Looks)
			{
				const std::map<std::string, std::string> Colours = ColoursOf(Look);
				int Met = 0;
				for (std::sregex_iterator Rule(Styles.begin(), Styles.end(), OneRule), End; Rule != End; ++Rule)
				{
					++Met;
					CHECK_EQ(std::format("{} {}{}", Look, Rule->str(1), Contrast(Colours.at(Rule->str(2)), Colours.at(Rule->str(3))) >= 4.5 ? "" : " cannot be read"), std::format("{} {}", Look, Rule->str(1)));
				}
				CHECK_EQ(Met, 8); // five grounds and the three rules of buttons on them
			}
		});
	}

	void AppsWebsiteGroundTestsEach()
	{
		PlaceTests();
		ShadeTests();
		BoxTests();
		StyleTests();
	}
} // namespace

extern const FArea AppsWebsiteGroundTests;
constinit const FArea AppsWebsiteGroundTests("website grounds", {}, AppsWebsiteGroundTestsEach);
