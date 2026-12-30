// How words within a text look on the page: their sizes and colours, underlined and struck out, links into a tab of their own, and
// lines that are lists; and that a colour of the look can be read on whatever the words stand on.
#include "WebsiteWorld.h"
#include "Harness.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"

#include <Strata/TextPatterns.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace WebsiteTests;

namespace
{
	// The one piece of a page with these runs in it, as visitors get it, whatever they say: they are put past every check.
	std::string SaidIn(const FWebsiteWorld& World, const char* Type, const std::string& Runs)
	{
		const FJsonDoc Piece{{"type", Type}, {"text", ParseJson(Runs.c_str())}};
		const std::string Main = InTag(Shown(World, PageOf(FJsonDoc::array({Piece})).dump()), "main");
		const std::string Before = R"(rows-1">)";
		const size_t From = Main.find(Before) + Before.size();
		return Main.substr(From, Main.rfind("</div></div></section>") - From);
	}
	std::string Paragraph(const std::string& Html)
	{
		return R"(<p class="align-left">)" + Html + "</p>";
	}
	std::string Block(const std::string& Html)
	{
		return R"(<div class="said align-left">)" + Html + "</div>";
	}

	void LookTests()
	{
		Run("website words: each look of a run is an element or a class of its own, and all together stand in one order", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			const std::vector<std::pair<std::string, std::string>> Runs = {
				{R"({"t": "a"})", "a"},
				{R"({"t": "a", "u": true})", "<u>a</u>"},
				{R"({"t": "a", "s": true})", "<s>a</s>"},
				{R"({"t": "a", "size": "small"})", R"(<span class="words-small">a</span>)"},
				{R"({"t": "a", "size": "largest"})", R"(<span class="words-largest">a</span>)"},
				{R"({"t": "a", "colour": "main"})", R"(<span class="in-main">a</span>)"},
				{R"({"t": "a", "colour": "spark", "size": "", "u": false})", R"(<span class="in-spark">a</span>)"},
				{R"({"t": "a\nb<", "b": true, "i": true, "m": true, "u": true, "s": true, "size": "larger", "colour": "second", "to": "/site/x"})", R"(<span class="words-larger in-second"><a href="/site/x"><u><s><strong><em><mark>a<br>b&lt;</mark></em></strong></s></u></a></span>)"},
				{R"json({"t": "a", "u": "yes", "s": 1, "size": "\"><b", "colour": "#ff0000", "new_tab": true})json", "a"},
				{R"({"t": "a", "size": 3, "colour": null})", "a"}};
			for (const auto& [Run, Expected] : Runs)
			{
				CHECK_EQ(SaidIn(World, "words", "[" + Run + "]"), Paragraph(Expected));
				CHECK_EQ(SaidIn(World, "title", "[" + Run + "]"), R"(<h2 class="align-left">)" + Expected + "</h2>");
			}
		});

		Run("website words: a link opens a tab of its own only where it leads to a page, and says so to who has it read out", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			const std::string Note = R"(<span class="unseen"> (opens in a new tab)</span>)";
			const auto Linked = [&](const std::string& To, const char* NewTab)
			{ return SaidIn(World, "words", std::format(R"([{{"t": "a", "to": "{}", "new_tab": {}}}])", To, NewTab)); };
			for (const std::string To : {"/site", "/site/x#part", "https://example.com/", "http://example.com"})
			{
				CHECK_EQ(Linked(To, "true"), Paragraph("<a href=\"" + To + R"(" target="_blank" rel="noopener">a)" + Note + "</a>"));
				CHECK_EQ(Linked(To, "false"), Paragraph("<a href=\"" + To + "\">a</a>"));
			}
			for (const std::string To : {"#part", "mailto:a@example.com", "tel:+15550100"})
			{
				CHECK_EQ(Linked(To, "true"), Paragraph("<a href=\"" + To + "\">a</a>"));
			}
			for (const std::string None : {"", "javascript:alert(1)", "//example.com"})
			{
				CHECK_EQ(Linked(None, "true"), Paragraph("a"));
			}
			const auto Card = [&](const std::string& More)
			{ return PageOf(ParseJson((R"([{"type": "card", "title": "Cargo", "text": [], "to": "/site/x")" + More + "}]").c_str())); };
			const std::string Whole = R"(<h3><a class="whole-card" href="/site/x")";
			CHECK(Has(Shown(World, Card(R"(, "new_tab": true)").dump()), Whole + R"( target="_blank" rel="noopener">Cargo)" + Note + "</a></h3>"));
			CHECK(Has(Shown(World, Card("").dump()), Whole + ">Cargo</a></h3>"));
			// In the editor the words of a card are what somebody types there, and nothing beside them.
			const std::string Arranged = World.Drawn(Card(R"(, "new_tab": true)"));
			CHECK(Has(Arranged, R"( target="_blank" rel="noopener">Cargo</a></h3>)") && !Has(Arranged, "opens in a new tab"));
		});

		Run("website words: a list in another language has the looks of the first one, and says there what opens a tab", []
		{
			const FWebsiteWorld World;
			FJsonDoc Shared = World.Shared();
			Shared["languages"] = ParseJson(R"([{"code": "en", "name": "English"}, {"code": "de", "name": "Deutsch"}, {"code": "ar", "name": "AR"}])");
			World.Share(Shared, 0);
			FJsonDoc Page = PageOf(ParseJson(R"([{"type": "words", "text": [{"t": "Wheels.", "begins": "dot", "b": true, "to": "/site/w", "new_tab": true}, {"t": "Bells.", "begins": "dot", "colour": "main"}]}])"));
			Page["texts"] = ParseJson(R"({"de": {"Wheels.": "R\u00e4der."}, "ar": {"Bells.": "\u0623\u062c\u0631\u0627\u0633."}})");
			World.Release(World.Home, Page, 0);
			const std::string German = R"(<ul><li><a href="/site/de/w" target="_blank" rel="noopener"><strong>Räder.</strong><span class="unseen"> (öffnet sich in einem neuen Tab)</span></a></li><li><span class="in-main">Bells.</span></li></ul>)";
			CHECK_EQ(Drawn(Visit("/site/de").Body, German), German);
			// From the right each line has a direction of its own.
			const std::string Arabic = Visit("/site/ar").Body;
			CHECK(Has(Arabic, R"(<ul><li><bdi dir="ltr"><a )") && Has(Arabic, "</a></bdi></li><li><span class=\"in-main\">\u0623\u062c\u0631\u0627\u0633.</span></li></ul>"));
		});
	}

	void ListTests()
	{
		Run("website words: lines that begin with a dot or a number are lists, and all others stand in paragraphs", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			const std::vector<std::pair<std::string, std::string>> Texts = {
				{"[]", Paragraph("")},
				{R"([{"t": ""}])", Paragraph("")},
				{R"([{"t": "a"}, {"t": "b", "begins": ""}])", Paragraph("ab")},
				{R"([{"t": "a"}, {"t": "b", "begins": "square"}])", Paragraph("ab")}, // no such line
				{R"([{"t": "a"}, {"t": "b", "begins": "dot"}, {"t": "c", "begins": "words"}])", Block("<p>a</p><ul><li>b</li></ul><p>c</p>")},
				{R"([{"t": "a", "begins": "dot"}, {"t": "b", "begins": "number"}, {"t": "c", "begins": "number"}])", Block("<ul><li>a</li></ul><ol><li>b</li><li>c</li></ol>")},
				{R"([{"t": "a", "begins": "dot"}, {"t": "b", "b": true}, {"t": "\nc"}, {"t": "d", "begins": "dot"}])", Block("<ul><li>a<strong>b</strong><br>c</li><li>d</li></ul>")},
				{R"([{"t": "", "begins": "dot"}, {"t": "a", "i": true}])", Block("<ul><li><em>a</em></li></ul>")},
				{R"([{"t": ""}, {"t": "", "begins": "dot", "b": true}, {"t": "a", "begins": "number"}, {"t": "", "begins": "words"}])", Block("<ol><li>a</li></ol>")},
				{R"([{"t": "a"}, {"t": "b", "begins": "words"}])", Block("<p>a</p><p>b</p>")}};
			for (const auto& [Runs, Expected] : Texts)
			{
				CHECK_EQ(SaidIn(World, "words", Runs), Expected);
			}
			const std::string Listed = R"([{"t": "a"}, {"t": "b", "begins": "dot"}])";
			CHECK(Has(SaidIn(World, "card", Listed), R"(<h3></h3><div class="said"><p>a</p><ul><li>b</li></ul></div></article>)"));
			CHECK(Has(SaidIn(World, "quote", Listed), R"(<blockquote class="said"><p>a</p><ul><li>b</li></ul></blockquote>)"));
			CHECK_EQ(SaidIn(World, "title", Listed), std::string(R"(<h2 class="align-left">ab</h2>)")); // a heading has none, whatever it says
			CHECK(Has(World.Drawn(PageOf(ParseJson(R"([{"type": "words", "align": "right", "text": [{"t": "a", "begins": "dot"}]}])"))), R"(<div class="said align-right" data-words="text"><ul><li>a</li></ul></div>)"));
		});
	}

	// The colours of a theme by their names, of the first it says of each.
	std::map<std::string, std::string> NamesIn(const std::string& Theme)
	{
		const std::regex OneColour(R"re(--([a-z-]+):(#[0-9a-f]{6}))re");
		std::map<std::string, std::string> Out;
		for (std::sregex_iterator Colour(Theme.begin(), Theme.end(), OneColour), End; Colour != End; ++Colour)
		{
			Out.emplace(Colour->str(1), Colour->str(2));
		}
		return Out;
	}

	// What the strongest rule of a stylesheet that is about a thing says behind `What`; of two as strong the later one. `Around`: the
	// classes of what is around the thing, from the outside in, and of the thing itself. Rules of classes alone are looked at.
	std::string SaidOf(const std::string& Sheet, const std::string& What, const std::vector<std::string>& Around)
	{
		const auto Matches = [&](std::istringstream Parts)
		{
			size_t From = 0;
			std::string Part;
			while (Parts >> Part)
			{
				const auto HasAll = [&](const std::string& Classes)
				{
					std::istringstream Each(Part.substr(1));
					std::string Class;
					while (std::getline(Each, Class, '.'))
					{
						if (!Has(" " + Classes + " ", " " + Class + " "))
						{
							return false;
						}
					}
					return true;
				};
				while (From < Around.size() && !HasAll(Around[From]))
				{
					++From;
				}
				if (From++ == Around.size())
				{
					return false;
				}
			}
			return From == Around.size();
		};
		std::string Out;
		std::ptrdiff_t Strongest = 0;
		std::istringstream Lines(Sheet);
		std::string Line;
		while (std::getline(Lines, Line))
		{
			const size_t Open = Line.find('{');
			const size_t Said = Line.find(What);
			if (!Line.starts_with('.') || Open == std::string::npos || Said == std::string::npos)
			{
				continue;
			}
			std::istringstream Selectors(Line.substr(0, Open));
			std::string Selector;
			while (std::getline(Selectors, Selector, ','))
			{
				const std::ptrdiff_t Weight = std::ranges::count(Selector, '.');
				if (Weight >= Strongest && Selector.starts_with('.') && Selector.find_first_of(":>[*") == std::string::npos && Matches(std::istringstream(Selector)))
				{
					Strongest = Weight;
					const size_t Begins = Said + What.size();
					Out = Line.substr(Begins, Line.find_first_of(");}", Begins) - Begins);
				}
			}
		}
		return Out;
	}

	void ColourTests()
	{
		Run("website words: a colour of the look is read on everything words stand on, or is the words' own", []
		{
			const FWebsiteWorld World;
			struct FStood
			{
				std::string Where, Ground, Words; // names of the theme, or a colour
			};
			const std::array<FStood, 8> Surfaces{{{.Where = ".bg-ground,.box-ground,.bg-soft .card.fill-plain,.box-soft .card.fill-plain", .Ground = "ground", .Words = "ink"}, {.Where = ".bg-soft,.box-soft", .Ground = "soft", .Words = "ink"}, {.Where = ".bg-main,.box-main,.card.fill-main,.price.best", .Ground = "main", .Words = "on-main"}, {.Where = ".bg-spark,.box-spark,.card.fill-spark", .Ground = "spark", .Words = "on-spark"}, {.Where = ".bg-dark,.box-dark", .Ground = "dark", .Words = "on-dark"}, {.Where = ".card,.box-ground .card.fill-plain", .Ground = "card", .Words = "ink"}, {.Where = ".card.fill-soft", .Ground = "card-soft", .Words = "ink"}, {.Where = ".bg-art", .Ground = "behind-art", .Words = "#ffffff"}}};
			std::vector<std::string> All(Looks.begin(), Looks.end());
			All.emplace_back("777777-777777-777777-777777-777777-georgia-segoe-14-48"); // five times the same: nothing can be read
			for (const std::string& Look : All)
			{
				const std::string Theme = Visit("/site/assets/theme/" + Look + ".css").Body;
				std::map<std::string, std::string> Names = NamesIn(Theme);
				Names.emplace("#ffffff", "#ffffff");
				for (const FStood& On : Surfaces)
				{
					const std::string Start = "\n" + On.Where + "{--here:" + Names.at(On.Ground);
					const size_t At = Theme.find(Start);
					CHECK_EQ(At == std::string::npos ? Look + " says nothing of " + On.Where : "", std::string());
					const std::map<std::string, std::string> Here = NamesIn(At == std::string::npos ? "" : Theme.substr(At, Theme.find('}', At) - At));
					for (const std::string Colour : {"main", "second", "spark"})
					{
						const auto Found = Here.find("in-" + Colour);
						const std::string Written = Found == Here.end() ? "none" : Found->second;
						const std::string Own = Names.at(Colour);
						const bool bReadable = Contrast(Own, Names.at(On.Ground)) >= 4.5;
						const bool bRight = bReadable ? Written == Own : Written == Names.at(On.Words) || (Written != "none" && Contrast(Written, Names.at(On.Ground)) >= 4.5);
						CHECK_EQ(std::format("{} {} {}{}", Look, On.Where, Colour, bRight ? "" : " cannot be " + Written), std::format("{} {} {}", Look, On.Where, Colour));
					}
				}
			}
		});

		Run("website words: the colours of a card are those for the ground it is painted with, in any box on any section", []
		{
			const FWebsiteWorld World;
			const std::string Styles = Visit("/site/assets/site.css").Body;
			const std::string Theme = Visit("/site/assets/theme/" + std::string(Looks.front()) + ".css").Body;
			const std::map<std::string, std::string> Names = NamesIn(Theme);
			CHECK_EQ((std::set<std::string>{Names.at("ground"), Names.at("soft"), Names.at("card"), Names.at("card-soft")}).size(), size_t{4});
			for (const std::string Section : {"bg-ground", "bg-soft", "bg-main", "bg-spark", "bg-dark", "bg-art"})
			{
				for (const std::string Box : {"none", "box-ground", "box-soft", "box-main", "box-spark", "box-dark"})
				{
					for (const std::string Card : {"card fill-plain", "card fill-soft", "card fill-main", "card fill-spark", "card price", "card price best"})
					{
						const std::vector<std::string> Around{Section, Box, Card};
						const std::string Where = std::format("{}, {}, {}: ", Section, Box, Card);
						const std::string Painted = SaidOf(Styles, "background:var(--", Around);
						CHECK_EQ(Where + SaidOf(Theme, "--here:", Around), Where + (Names.contains(Painted) ? Names.at(Painted) : "is painted with nothing"));
					}
				}
			}
		});

		Run("website words: a colour that cannot be read goes no further towards that of the words than it has to", []
		{
			const FWebsiteWorld World;
			const auto Theme = [](const std::string& Colours)
			{ return Visit("/site/assets/theme/" + Colours + "-georgia-segoe-14-48.css").Body; };
			const std::string First = Theme("1f5c4a-8fb996-f2b441-fbf7ee-1b2a26");
			CHECK(Has(First, "\n.bg-ground,.box-ground,.bg-soft .card.fill-plain,.box-soft .card.fill-plain{--here:#fbf7ee;--in-main:#1f5c4a;--in-second:#5b7964;--in-spark:#876f34}\n")); // as it is, 55 and 50 parts of a hundred
			CHECK(Has(First, "\n.bg-main,.box-main,.card.fill-main,.price.best{--here:#1f5c4a;--in-main:#bccec9;--in-second:#b1ceb6;--in-spark:#f3bc54}\n"));
			CHECK(Has(Theme("cf3a29-2b4c7e-ffd23f-ffffff-1a1d29"), "{--here:#cf3a29;--in-main:#fdf5f4;--in-second:#f4f6f9;--in-spark:#fff6d9}\n")); // the least there is, 5
			const std::string Grey = Theme("777777-777777-777777-777777-777777");
			CHECK(Has(Grey, "\n.bg-ground,.box-ground,.bg-soft .card.fill-plain,.box-soft .card.fill-plain{--here:#777777;--in-main:#777777;--in-second:#777777;--in-spark:#777777}\n"));
		});

		Run("website words: the stylesheet has every size and colour, and none where a ground runs into another", []
		{
			const FWebsiteWorld World;
			const std::string Styles = Visit("/site/assets/site.css").Body;
			for (const char* const Rule : {"\n.words-large{font-size:1.25em}\n", "\n:is(h1,h2) .words-largest{font-size:1.6em}\n", "\n.in-main{color:var(--in-main)}\n.in-second{color:var(--in-second)}\n.in-spark{color:var(--in-spark)}\n",
			                               "\n:is(.in-main,.in-second,.in-spark) mark{color:var(--on-marked,var(--ink))}\n", // what is marked is read on its mark
			                               "\n:is(.fades,[class*=\" mix-\"],[class*=\" figure-\"],[class*=\" shade-in-\"],.bg-art.ink-dark){--in-main:currentColor;--in-second:currentColor;--in-spark:currentColor}\n.bg-art.ink-dark{--here:#fff}\n",
			                               "\n.said :is(ul,ol){padding-inline-start:1.4em}\n", "\n.card .said a{position:relative;z-index:1}\n", "\n@media(max-width:640px){.said li a{padding-block:10px}}\n"})
			{
				CHECK_EQ(Drawn(Styles, Rule), std::string(Rule));
			}
		});
	}

	void AppsWebsiteWordsTestsEach()
	{
		LookTests();
		ListTests();
		ColourTests();
	}
} // namespace

extern const FArea AppsWebsiteWordsTests;
constinit const FArea AppsWebsiteWordsTests("website words", {}, AppsWebsiteWordsTestsEach);
