// What stands behind the words of a section and behind a picture, and what moves: colours that run into each other, shapes, a
// picture slower than its page, and how things come into view; and pages saved before there was a choice, which say `fades`
// and `still`.
#include "WebsiteWorld.h"
#include "Harness.h"
#include "Strata/Server.h"
#include "worlds/FixedText.h"
#include "worlds/LoginWorld.h"

#include <Strata/TextPatterns.h>
#include <website/Content.h>

#include <algorithm>
#include <cstddef>
#include <format>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace WebsiteTests;

namespace
{
	// A page of one section that says this, with these pieces on it.
	FJsonDoc SectionThat(const std::string& Says, const FJsonDoc& Pieces = FJsonDoc::array())
	{
		return PageOf(Pieces, ParseJson(Says.c_str()));
	}

	// The start of the one section a visitor gets, up to its grid.
	std::string SectionShown(const FWebsiteWorld& World, const std::string& Says)
	{
		const std::string Main = InTag(Shown(World, SectionThat(Says).dump()), "main");
		const size_t From = Main.find("<section");
		return From == std::string::npos ? Main : Main.substr(From, Main.find("<div class=\"grid\">", From) - From);
	}

	// As a visitor gets it, the classes of the section and those of each piece on it, without what says where a piece stands.
	std::vector<std::string> MovementsShown(const FWebsiteWorld& World, const FJsonDoc& Page)
	{
		const std::regex OneClass(R"re(<section id="s1" class="section bg-ground room-normal([^"]*)"|<div class="item col-1 span-12 row-\d+ rows-1([^"]*)")re");
		const std::string Main = InTag(Shown(World, Page.dump()), "main");
		std::vector<std::string> Out;
		for (std::sregex_iterator At(Main.begin(), Main.end(), OneClass), End; At != End; ++At)
		{
			Out.push_back(At->str(1) + At->str(2));
		}
		return Out;
	}

	// What a picture that says this is drawn as.
	std::string PictureShown(const FWebsiteWorld& World, const FJsonDoc& Says)
	{
		FJsonDoc Piece{{"type", "picture"}};
		Piece.update(Says);
		const std::string Main = InTag(Shown(World, PageOf(FJsonDoc::array({Piece})).dump()), "main");
		const size_t From = Main.find("<figure");
		const size_t To = Main.find("</figure>");
		return From == std::string::npos ? Main : Main.substr(From, To - From);
	}

	// Two colours mixed, `Percent` parts of a hundred of the first, as a browser goes from one to the other.
	std::string Halfway(const std::string& One, int Percent, const std::string& Other)
	{
		std::string Out = "#";
		for (const size_t At : {size_t{1}, size_t{3}, size_t{5}})
		{
			const int First = std::stoi(One.substr(At, 2), nullptr, 16) * Percent;
			const int Second = std::stoi(Other.substr(At, 2), nullptr, 16) * (100 - Percent);
			Out += std::format("{:02x}", (First + Second + 50) / 100);
		}
		return Out;
	}

	constexpr FFixedText Shape = R"( viewBox="0 0 600 600" preserveAspectRatio="xMaxYMid slice" fill="currentColor" aria-hidden="true">)";
	constexpr const char* OldPage = R"({"sections": [{"id": "s1", "background": "main", "fades": true, "items": []}, {"id": "s2", "background": "art:hills", "still": true, "items": []}]})";
	constexpr const char* OldMain = R"(<section id="s1" class="section bg-main room-normal fades"><div class="grid"></div></section>)";
	constexpr const char* OldArt = R"(<section id="s2" class="section bg-art room-normal ink-light still"><div class="sight"><img class="backdrop" src=")";

	void OldPageTests()
	{
		Run("website: a page saved before there was a choice is still taken, published, and drawn as it was", []
		{
			const FWebsiteWorld World;
			const FJsonDoc Old = ParseJson(OldPage);
			CHECK_EQ(Keep(World.Writer, World.Home, Old).Error(), std::string());
			CHECK(WorkOn(World.Writer, World.Home)["draft"]["content"] == Old);
			CHECK_EQ(Publish(World.Writer, World.Home, "", 0).Status, 200);
			const std::string Page = Visit("/site").Body;
			CHECK_EQ(Drawn(Page, OldMain), std::string(OldMain));
			CHECK_EQ(Drawn(Page, OldArt), std::string(OldArt));
			const std::string Arranged = World.Drawn(Old);
			CHECK(Has(Arranged, R"(class="section bg-main room-normal fades" data-section="s1">)") && Has(Arranged, R"(class="section bg-art room-normal ink-light still" data-section="s2">)"));
			// Put back from the history after a page that says it in today's way.
			World.Release(World.Home, SectionThat(R"({"background": "main", "mix": "second"})"), 1);
			CHECK(!Has(Visit("/site").Body, "fades"));
			const FRemote First = Ask(World.Writer, "content_of", FJsonDoc::array({World.Home, 1}));
			World.Release(World.Home, FJsonDoc::parse(First.Body["result"].get<std::string>()), 2);
			CHECK(Has(Visit("/site").Body, OldMain) && Has(Visit("/site").Body, OldArt));
		});

		Run("website: a section, a template and a footer kept before there was a choice are still taken as they are", []
		{
			const FWebsiteWorld World;
			const FJsonDoc Old = ParseJson(OldPage);
			for (const FJsonDoc& Section : Old["sections"])
			{
				CHECK_EQ(On(World.Writer, "website.section", "create", {{"values", {{"name", "Old"}, {"content", Section}}}}).Error(), std::string());
			}
			CHECK_EQ(On(World.Writer, "website.template", "create", {{"values", {{"name", "Old"}, {"content", Old}}}}).Error(), std::string());
			for (const auto& [Model, Content] : {std::pair{"website.section", Old["sections"][0]}, std::pair{"website.template", Old}})
			{
				const FJsonDoc Found = On(World.Second, Model, "search", {{"fields", {"name", "content"}}}).Body.at("records");
				CHECK(std::ranges::any_of(Found, [&](const FJsonDoc& One)
				{ return One["content"] == Content; }));
			}
			World.Release(World.Home, PageOf(FJsonDoc::array(), {{"id", "top"}}), 0);
			FJsonDoc Shared = World.Shared();
			Shared["footer"] = Old["sections"];
			World.Share(Shared, 0);
			const std::string Page = Visit("/site").Body;
			CHECK_EQ(Drawn(Page, OldMain), std::string(OldMain));
			CHECK_EQ(Drawn(Page, OldArt), std::string(OldArt));
		});

		Run("website: what a page said at first is drawn on every ground as it was, until something is chosen", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			for (const std::string_view Ground : Website::Backgrounds)
			{
				CHECK_EQ(SectionShown(World, std::format(R"({{"background": "{}", "fades": true, "still": true}})", Ground)), std::format(R"(<section id="s1" class="section bg-{} room-normal fades">)", Ground));
			}
			CHECK(SectionShown(World, R"({"background": "art:hills", "fades": true})").starts_with(R"(<section id="s1" class="section bg-art room-normal fades ink-light"><img )"));
			CHECK_EQ(SectionShown(World, R"({"fades": false, "still": false})"), std::string(R"(<section id="s1" class="section bg-ground room-normal">)"));
			CHECK_EQ(SectionShown(World, R"({"fades": true, "mix": ""})"), std::string(R"(<section id="s1" class="section bg-ground room-normal fades">)"));
			CHECK_EQ(SectionShown(World, R"({"fades": true, "mix": "spark"})"), std::string(R"(<section id="s1" class="section bg-ground room-normal mix-spark way-down mixed-usual">)"));
			CHECK(Has(SectionShown(World, R"({"background": "art:hills", "still": true, "drift": "much"})"), R"(ink-light drift-much"><div class="sight"><img )"));
			CHECK(Has(SectionShown(World, R"({"background": "art:hills", "drift": "still"})"), R"(ink-light still"><div class="sight"><img )")); // the same as it was
			const std::string Styles = Visit("/site/assets/site.css").Body;
			for (const char* const Rule : {".fades.bg-ground{background:linear-gradient(var(--ground),var(--soft))}", ".fades.bg-soft{background:linear-gradient(var(--soft),var(--ground))}", ".fades.bg-main{background:linear-gradient(var(--main),color-mix(in oklab,var(--main) 72%,var(--second)))}", ".fades.bg-spark{background:linear-gradient(var(--spark),color-mix(in oklab,var(--spark) 72%,var(--ground)))}", ".fades.bg-dark{background:linear-gradient(var(--dark),color-mix(in oklab,var(--dark) 78%,var(--main)))}", ".sight{position:absolute;inset:0;z-index:-2;clip-path:inset(0)}", ".still .backdrop{position:fixed}", ".arranged .still .backdrop{position:absolute}"})
			{
				CHECK_EQ(Drawn(Styles, Rule), std::string(Rule));
			}
		});
	}

	void ContentTests()
	{
		Run("website: every choice of what stands behind and what moves is taken, and nothing else", []
		{
			const FWebsiteWorld World;
			const auto Refusal = [&](const FJsonDoc& Content)
			{ return Keep(World.Writer, World.Home, Content).Error(); };
			const auto Section = [&](std::string_view Key, const FJsonDoc& Value)
			{ return Refusal(PageOf(FJsonDoc::array(), {{Key, Value}})); };
			const auto Picture = [&](std::string_view Key, const FJsonDoc& Value)
			{ return Refusal(PageOf(FJsonDoc::array({{{"type", "picture"}, {Key, Value}}}))); };
			const std::vector<std::pair<std::string_view, Website::FChoices>> OfSection = {{"mix", Website::Tints}, {"mix_way", Website::TintWays}, {"mix_by", Website::Strengths}, {"figure", Website::SectionFigures}, {"figure_in", Website::FigureColours}, {"figure_at", Website::FigurePlaces}, {"drift", Website::Drifts}, {"appear", Website::Appearances}, {"appear_by", Website::Strengths}};
			const std::vector<std::pair<std::string_view, Website::FChoices>> OfPicture = {{"figure", Website::PictureFigures}, {"figure_in", Website::FigureColours}, {"shape", Website::Shapes}, {"appear", Website::Appearances}, {"appear_by", Website::Strengths}};
			for (const auto& [Key, Choices] : OfSection)
			{
				for (const std::string_view Word : Choices)
				{
					CHECK_EQ(Section(Key, Word), std::string());
				}
				CHECK_EQ(Section(Key, "purple"), std::format("Section 1: \"{}\" cannot be \"purple\".", Key));
				CHECK_EQ(Section(Key, 1), std::format("Section 1: \"{}\" cannot be read.", Key));
			}
			for (const auto& [Key, Choices] : OfPicture)
			{
				for (const std::string_view Word : Choices)
				{
					CHECK_EQ(Picture(Key, Word), std::string());
				}
				CHECK_EQ(Picture(Key, "purple"), std::format("Section 1, item 1: \"{}\" cannot be \"purple\".", Key));
				CHECK_EQ(Picture(Key, true), std::format("Section 1, item 1: \"{}\" cannot be read.", Key));
			}
			CHECK_EQ(Section("in_turn", true), std::string());
			CHECK_EQ(Section("in_turn", "yes"), std::string("Section 1: \"in_turn\" cannot be read."));
			CHECK_EQ(Section("figure", "blob"), std::string("Section 1: \"figure\" cannot be \"blob\"."));       // that is one of a picture
			CHECK_EQ(Section("appear_after", 1), std::string("Section 1: \"appear_after\" is not known here.")); // a section begins when it is seen
			CHECK_EQ(Refusal(PageOf(FJsonDoc::array({{{"type", "words"}, {"figure", "blob"}}}))), std::string("Section 1, item 1: \"figure\" is not known here."));
		});

		Run("website: a piece of any kind may come into view, after two seconds at the most", []
		{
			const FWebsiteWorld World;
			const auto After = [&](const FJsonDoc& Value)
			{ return Keep(World.Writer, World.Home, PageOf(FJsonDoc::array({{{"type", "line"}, {"appear", "rise"}, {"appear_after", Value}}}))).Error(); };
			const std::string Refused = "Section 1, item 1: \"appear_after\" is a whole number from 0 to 20.";
			CHECK_EQ(After(0), std::string());
			CHECK_EQ(After(20), std::string());
			for (const FJsonDoc& Value : {FJsonDoc(21), FJsonDoc(-1), FJsonDoc(1.5), FJsonDoc("3")})
			{
				CHECK_EQ(After(Value), Refused);
			}
			for (FJsonDoc Piece : EveryPiece())
			{
				Piece.update(ParseJson(R"({"appear": "grow", "appear_by": "much", "appear_after": 6})"));
				CHECK_EQ(Keep(World.Writer, World.Home, PageOf(FJsonDoc::array({Piece}))).Error(), std::string());
			}
		});
	}

	void GroundTests()
	{
		Run("website: the colour of a section runs into another, which way and how strongly, but not a picture's", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			CHECK_EQ(SectionShown(World, R"({"mix": "second"})"), std::string(R"(<section id="s1" class="section bg-ground room-normal mix-second way-down mixed-usual">)"));
			CHECK_EQ(SectionShown(World, R"({"background": "dark", "pattern": "dots", "mix": "main", "mix_way": "corner", "mix_by": "much"})"), std::string(R"(<section id="s1" class="section bg-dark room-normal pattern-dots mix-main way-corner mixed-much">)"));
			CHECK_EQ(SectionShown(World, R"({"mix_way": "corner", "mix_by": "much"})"), std::string(R"(<section id="s1" class="section bg-ground room-normal">)"));
			const std::string OnPicture = SectionShown(World, R"({"background": "art:hills", "mix": "main", "figure": "rings"})");
			CHECK(OnPicture.starts_with(R"(<section id="s1" class="section bg-art room-normal ink-light"><img class="backdrop")") && !Has(OnPicture, "<svg"));
			const std::string Odd = SectionShown(World, R"json({"mix": "\"><b", "mix_way": 5, "mix_by": [], "figure": "\"><b", "figure_in": {}, "figure_at": 1, "drift": "\"><b", "appear": "\"><b", "appear_by": 7, "in_turn": "yes"})json");
			CHECK_EQ(Odd, std::string(R"(<section id="s1" class="section bg-ground room-normal">)"));
			CHECK_EQ(SectionShown(World, R"({"mix": "main", "mix_way": 5, "mix_by": "x"})"), std::string(R"(<section id="s1" class="section bg-ground room-normal mix-main way-down mixed-usual">)"));
		});

		Run("website: a picture behind a section moves with the page, slower, or not at all, and a colour does none of it", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			for (const auto& [Drift, Class] : {std::pair{"", ""}, std::pair{"little", " drift-little"}, std::pair{"much", " drift-much"}, std::pair{"still", " still"}, std::pair{"fast", ""}})
			{
				const std::string Html = SectionShown(World, std::format(R"({{"background": "art:hills", "ink": "dark", "drift": "{}"}})", Drift));
				// One that reaches out of its section is cut off by itself: a section that were would show a line below its lower edge.
				const bool bReachesOut = !std::string_view(Class).empty();
				CHECK(Html.starts_with(std::format(R"(<section id="s1" class="section bg-art room-normal ink-dark{}">{}<img class="backdrop")", Class, bReachesOut ? R"(<div class="sight">)" : "")));
				CHECK(Html.ends_with(bReachesOut ? R"(alt=""></div>)" : R"(alt="">)"));
				CHECK_EQ(SectionShown(World, std::format(R"({{"drift": "{}"}})", Drift)), std::string(R"(<section id="s1" class="section bg-ground room-normal">)"));
			}
		});

		Run("website: a shape stands behind the words of a section, at the end, the beginning or both", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			const std::string AtEnd = R"(<svg class="figure at-end")" + Shape;
			const std::string AtStart = R"(<svg class="figure at-start")" + Shape;
			const std::string Steps = R"(<path d="M480 0h120v600H480zM360 200h120v400H360zM240 400h120v200H240z"/></svg>)";
			CHECK_EQ(SectionShown(World, R"({"figure": "steps"})"), R"(<section id="s1" class="section bg-ground room-normal figure-second">)" + AtEnd + Steps);
			CHECK_EQ(SectionShown(World, R"({"figure": "steps", "figure_in": "spark", "figure_at": "start", "mix": "main"})"), R"(<section id="s1" class="section bg-ground room-normal mix-main way-down mixed-usual figure-spark">)" + AtStart + Steps);
			CHECK_EQ(SectionShown(World, R"({"figure": "steps", "figure_at": "both"})"), R"(<section id="s1" class="section bg-ground room-normal figure-second">)" + AtEnd + Steps + AtStart + Steps);
			CHECK_EQ(SectionShown(World, R"({"figure_in": "spark", "figure_at": "both"})"), std::string(R"(<section id="s1" class="section bg-ground room-normal">)"));
			CHECK(Has(World.Drawn(SectionThat(R"({"figure": "steps"})")), AtEnd + Steps)); // an editor sees it as everybody does
		});

		Run("website: every shape there is to choose is drawn in the colour it is given, and is a file for the editor to show", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			std::vector<std::string_view> Names;
			for (const std::string_view Name : std::span(Website::SectionFigures).subspan(1))
			{
				CHECK(Has(SectionShown(World, std::format(R"({{"figure": "{}"}})", Name)), "at-end\"" + Shape));
				Names.push_back(Name);
			}
			for (const std::string_view Name : std::span(Website::PictureFigures).subspan(1))
			{
				CHECK(Has(PictureShown(World, {{"art", "bike"}, {"figure", Name}}), "<svg class=\"figure\" viewBox=\"0 0 400 300\""));
				Names.push_back(Name);
			}
			CHECK_EQ(Names.size(), size_t{11});
			for (const std::string_view Name : Names)
			{
				const Server::FReply File = Visit(std::format("/site/assets/figure/{}.svg", Name));
				CHECK_EQ(File.Status, 200);
				CHECK(Has(File.Header("Content-Type"), "image/svg+xml") && Has(File.Header("Content-Security-Policy"), "default-src 'none'"));
				CHECK(File.Body.starts_with("<svg xmlns=\"http://www.w3.org/2000/svg\" class=\"figure\" viewBox=\"") && File.Body.ends_with("</svg>") && !Has(File.Body, "#"));
			}
			for (const char* const None : {"figure/none.svg", "figure/.svg", "figure/blob", "figure/blob.png", "figure.svg", "icon/blob.svg", "figure/tick.svg", "figure/BLOB.svg"})
			{
				CHECK_EQ(Visit(std::string("/site/assets/") + None).Status, 404);
			}
			CHECK_EQ(Visit("/site/assets/icon/tick.svg").Status, 200);
		});

		Run("website: a shape behind a picture frames the picture and not the words below it, and a picture without one is as before", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			const std::string Bike = R"(<span class="frame shape-hexagon"><img src="/site/assets/art/1f5c4a-8fb996-f2b441-fbf7ee-1b2a26/bike.svg" alt="" loading="lazy"></span>)";
			const std::string Slab = R"(<svg class="figure" viewBox="0 0 400 300" preserveAspectRatio="none" fill="currentColor" aria-hidden="true"><path d="M14 40L380 6L392 262L26 294z"/></svg>)";
			const FJsonDoc Plain{{"art", "bike"}, {"shape", "hexagon"}, {"below", "Ours"}};
			const auto With = [&](const char* More)
			{
				FJsonDoc Out = Plain;
				Out.update(ParseJson(More));
				return PictureShown(World, Out);
			};
			const std::string AsBefore = R"(<figure class="picture">)" + Bike + "<figcaption>Ours</figcaption>";
			CHECK_EQ(With("{}"), AsBefore);
			CHECK_EQ(With(R"({"figure": "", "figure_in": "main"})"), AsBefore);
			const char* const Leaving = R"json({"figure": "\"><b", "figure_in": "\"><b"})json";
			CHECK_EQ(With(Leaving), AsBefore);
			CHECK_EQ(With(R"({"figure": "slab"})"), R"(<figure class="picture"><span class="mount figure-second">)" + Slab + Bike + "</span><figcaption>Ours</figcaption>");
			CHECK(Has(With(R"({"figure": "slab", "figure_in": "main"})"), R"(<span class="mount figure-main"><svg )"));
			CHECK(Has(With(R"({"figure": "slab", "figure_in": "none"})"), R"(<span class="mount figure-second"><svg )"));
			CHECK_EQ(With(R"({"figure": "slab", "art": ""})"), std::string(R"(<figure class="picture"><figcaption>Ours</figcaption>)")); // behind no picture there is nothing
			// A round one stands in a room of its own, so that it is as large as that lets a circle be.
			CHECK(Has(With(R"({"shape": "round"})"), R"(<figure class="picture"><span class="round-room"><span class="frame shape-round"><img )"));
			CHECK(Has(With(R"({"shape": "round", "figure": "slab"})"), R"(<span class="mount round-room figure-second"><svg )"));
			CHECK_EQ(With(R"({"shape": "round", "art": ""})"), std::string(R"(<figure class="picture"><figcaption>Ours</figcaption>)"));
			CHECK(Has(With(R"({"shape": "blob"})"), "shape-blob") && Has(With(R"({"shape": "slant"})"), "shape-slant"));
		});
	}

	void ColourTests()
	{
		Run("website: words can be read on every colour a ground runs into, all the way, and on every shape", []
		{
			const std::regex OneTint(R"re(\.bg-([a-z]+)\.(mix|figure)-([a-z]+)\{--\2:(#[0-9a-f]{6})\}\n)re");
			const std::regex OneColour(R"re(--([a-z-]+):(#[0-9a-f]{6}))re");
			const FWebsiteWorld World;
			const std::map<std::string, std::string> WordsOn = {{"ground", "ink"}, {"soft", "ink"}, {"main", "on-main"}, {"spark", "on-spark"}, {"dark", "on-dark"}};
			for (const char* const Look : Looks)
			{
				const std::string Theme = Visit("/site/assets/theme/" + std::string(Look) + ".css").Body;
				std::map<std::string, std::string> Colours;
				for (std::sregex_iterator Colour(Theme.begin(), Theme.end(), OneColour), End; Colour != End; ++Colour)
				{
					Colours.emplace(Colour->str(1), Colour->str(2));
				}
				int Met = 0;
				for (std::sregex_iterator Tint(Theme.begin(), Theme.end(), OneTint), End; Tint != End; ++Tint)
				{
					const std::string Ground = Tint->str(1);
					const std::string From = Colours.at(Ground);
					const std::string Words = Colours.at(WordsOn.at(Ground));
					const std::string To = Tint->str(4);
					++Met;
					for (int Percent = 0; Percent <= 100; Percent += 10)
					{
						CHECK_EQ(std::format("{} {}{}", Look, Tint->str(0), Contrast(Halfway(To, Percent, From), Words) >= 4.5 ? "" : std::format(" is too close to its words at {}", Percent)), std::format("{} {}", Look, Tint->str(0)));
					}
				}
				CHECK_EQ(Met, 40); // five grounds, four colours, a gradient and a shape
			}
		});

		Run("website: marked words can be read in every look, on a dark page and where words are pale too", []
		{
			const std::regex OneColour(R"re(--([a-z-]+):(#[0-9a-f]{6}))re");
			const FWebsiteWorld World;
			int DarkOnes = 0;
			for (const char* const Look : Looks)
			{
				const std::string Theme = Visit("/site/assets/theme/" + std::string(Look) + ".css").Body;
				std::map<std::string, std::string> Colours;
				for (std::sregex_iterator Colour(Theme.begin(), Theme.end(), OneColour), End; Colour != End; ++Colour)
				{
					Colours.emplace(Colour->str(1), Colour->str(2));
				}
				const auto Expect = [&](const std::string& Behind, const std::string& Words, const char* Place)
				{ CHECK_EQ(std::format("{} {}{}", Look, Place, Contrast(Behind, Colours.at(Words)) >= 4.5 ? "" : " is too close to marked words"), std::format("{} {}", Look, Place)); };
				Expect(Colours.at("spark"), "on-spark", "marked");
				Expect(Colours.at("ground"), "ink", "marked on the bright colour");
				CHECK(Contrast(Colours.at("ground"), Colours.at("spark")) >= 1.3); // there the mark itself is seen
				if (Has(Theme, "--marked:var(--spark);--on-marked:var(--on-spark)"))
				{
					++DarkOnes;
					continue;
				}
				for (const char* const Ground : {"ground", "soft", "card"})
				{
					Expect(Halfway(Colours.at("spark"), 78, Colours.at(Ground)), "ink", Ground); // the broad line below them
				}
			}
			CHECK(DarkOnes > 0);
			const std::string Pale = ":is(.bg-main,.bg-dark,.bg-art:not(.ink-dark),.fill-main,.price.best){--marked:var(--spark);--on-marked:var(--on-spark)}";
			const std::string Bright = ":is(.bg-spark,.fill-spark){--marked:var(--ground);--on-marked:var(--ink)}\n.bg-spark .card:not(.fill-spark){--marked:var(--spark);--on-marked:var(--on-spark)}\n";
			CHECK(Has(Visit("/site/assets/site.css").Body, Bright + Pale));
		});

		Run("website: a ground runs as far into another colour as words allow, and away from its words where they allow nothing", []
		{
			const FWebsiteWorld World;
			const auto Theme = [](const std::string& Colours)
			{ return Visit("/site/assets/theme/" + Colours + "-georgia-segoe-14-48.css").Body; };
			const std::string First = Theme("1f5c4a-8fb996-f2b441-fbf7ee-1b2a26");
			const std::string Sky = Theme("3056d3-9bc4ff-ffb020-f7faff-141c3a");
			CHECK(Has(First, ".bg-ground.mix-second{--mix:#8fb996}\n.bg-ground.figure-second{--figure:#8fb996}\n")); // all of it
			CHECK(Has(First, ".bg-ground.mix-main{--mix:#779a8c}"));                                                 // 60 parts of a hundred
			CHECK(Has(Sky, ".bg-main.mix-ground{--mix:#4e6fda}"));                                                   // the least there is, 15
			CHECK(Has(First, ".bg-main.mix-main{--mix:#1f5c4a}"));
			// Dark words can be read on the green and on the pink, but not halfway.
			const std::string Both = Theme("f40eb3-8fb996-f2b441-0ddbaf-30061d");
			CHECK(Contrast("#0ddbaf", "#30061d") >= 4.5 && Contrast("#f40eb3", "#30061d") >= 4.5 && Contrast(Halfway("#f40eb3", 50, "#0ddbaf"), "#30061d") < 4.5);
			CHECK(Has(Both, ".bg-ground.mix-main{--mix:#757fb1}"));
			// Grey on grey is read badly as it is: then the ground runs away from its words, into the dark or into the light.
			CHECK(Has(Theme("ffffff-8fb996-f2b441-777777-888888"), ".bg-ground.mix-main{--mix:#656565}"));
			CHECK(Has(Theme("ffffff-8fb996-f2b441-888888-777777"), ".bg-ground.mix-main{--mix:#9a9a9a}"));
		});

		Run("website: the editor is told which colours of a look are none for a ground, and the smallest words are written in full", []
		{
			const FWebsiteWorld World;
			const auto Unreadable = [&](const char* Colours)
			{
				FJsonDoc Shared = World.Shared();
				Shared["theme"].update(ParseJson(Colours));
				const FRemote Drawing = Draw(World.Writer, World.Home, GoodContent(), Shared);
				CHECK_EQ(Drawing.Error(), std::string());
				return Drawing.Body["unreadable"].dump();
			};
			CHECK_EQ(Unreadable("{}"), std::string("{}"));
			CHECK_EQ(Unreadable(R"({"main": "#cf3a29", "second": "#2b4c7e", "spark": "#ffd23f", "ground": "#ffffff", "ink": "#1a1d29"})"), std::string(R"({"main":["spark","ground"]})"));
			CHECK_EQ(Unreadable(R"({"main": "#2c2c2c", "second": "#a8a29a", "spark": "#d9573b", "ground": "#f6f4ef", "ink": "#1c1b19"})"), std::string(R"({"spark":["main"]})"));
			CHECK_EQ(Unreadable(R"({"main": "#0f766e", "second": "#99d5c9", "spark": "#f97362", "ground": "#f1fbf8", "ink": "#0f2f2b"})"), std::string(R"({"main":["ground"]})"));
			// Grey on grey: every colour, on all that has these words.
			CHECK_EQ(Unreadable(R"({"main": "#ffffff", "ground": "#777777", "ink": "#888888"})"), std::string(R"({"dark":["main","second","spark","ground"],"ground":["main","second","spark","ground"],"soft":["main","second","spark","ground"]})"));
			// What a visitor gets there is the shade the editor speaks of.
			CHECK(Has(Visit("/site/assets/theme/" + std::string(Looks[1]) + ".css").Body, ".bg-main.mix-spark{--mix:#b03123}\n.bg-main.figure-spark{--figure:#b03123}\n"));
			// A colour goes as far as words in full allow: what is written paler elsewhere is not, on it.
			const std::string InFull = R"(.section:is([class*=" mix-"],[class*=" figure-"],.bg-art) :is(.question :is(i,small),.steps-said,figcaption){color:inherit;opacity:1})";
			CHECK_EQ(Drawn(Visit("/site/assets/site.css").Body, InFull), InFull);
		});
	}

	void MovementTests()
	{
		Run("website: a section or a piece says how it comes into view, how strongly and when, and stands still in the editor", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			const FJsonDoc Pieces = ParseJson(R"([{"type": "line"}, {"type": "line", "appear": "grow"}, {"type": "line", "appear": "far", "appear_by": "little", "appear_after": 20}, {"type": "line", "appear_by": "much", "appear_after": 5}])");
			const std::vector<std::string> Own = {"", " appear-grow", " appear-far moves-little after-20", ""};
			const auto Expect = [&](const char* Section, const std::string& First, const std::vector<std::string>& Rest)
			{
				std::vector<std::string> Expected{First};
				Expected.insert(Expected.end(), Rest.begin(), Rest.end());
				const std::vector<std::string> Shown = MovementsShown(World, SectionThat(Section, Pieces));
				CHECK(Shown == Expected);
			};
			Expect("{}", "", Own);
			Expect(R"({"appear": "side"})", " appear-side", Own);
			Expect(R"({"appear": "drop", "appear_by": "much"})", " appear-drop moves-much", Own);
			Expect(R"({"appear_by": "much", "in_turn": true})", "", Own);
			// One after the other: a piece with a way of its own keeps it.
			Expect(R"({"appear": "rise", "appear_by": "little", "in_turn": true})", "", {" appear-rise moves-little in-turn", " appear-grow", " appear-far moves-little after-20", " appear-rise moves-little in-turn"});
			const std::string Arranged = InTag(World.Drawn(SectionThat(R"({"appear": "rise", "in_turn": true})", Pieces)), "main");
			CHECK(Has(Arranged, "<hr") && !Has(Arranged, "appear-") && !Has(Arranged, "after-") && !Has(Arranged, "moves-") && !Has(Arranged, "in-turn"));
			CHECK(!Has(World.Drawn(SectionThat(R"({"appear": "rise"})")), "appear-"));
		});

		Run("website: pieces that come one after the other wait for nothing the page says, and stand in the order they are read", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			// Which of them are seen together, and so wait for each other, is the script's to find out: a fixed delay kept the last of
			// many away from whoever scrolled to it.
			std::vector<std::string> Expected(14, " appear-fade in-turn");
			Expected.front().clear(); // the section as a whole stands still then
			CHECK(MovementsShown(World, SectionThat(R"({"appear": "fade", "in_turn": true})", FJsonDoc(13, {{"type", "line"}}))) == Expected);
			CHECK(MovementsShown(World, SectionThat(R"({"in_turn": true})", FJsonDoc(2, {{"type", "line"}}))) == std::vector<std::string>(3)); // no way was chosen
			// The last on the page is the first to be read, and to come.
			const FJsonDoc Turned = PageOf(ParseJson(R"([{"type": "words", "row": 2}, {"type": "title", "row": 1}])"), ParseJson(R"({"appear": "fade", "in_turn": true})"));
			const std::string Main = InTag(Shown(World, Turned.dump()), "main");
			CHECK(Has(Main, R"(row-1 rows-1 appear-fade in-turn"><h2)") && Has(Main, R"(row-2 rows-1 appear-fade in-turn"><p)") && Main.find("<h2") < Main.find("<p"));
		});

		Run("website: a window comes as a window does, but its pieces may come into view in it", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			for (const char* const InTurn : {"true", "false"})
			{
				const FJsonDoc Page = SectionThat(std::format(R"({{"window": "wait", "appear": "rise", "in_turn": {}}})", InTurn), ParseJson(R"([{"type": "line"}, {"type": "line", "appear": "grow"}])"));
				CHECK(MovementsShown(World, Page) == std::vector<std::string>({"", "", " appear-grow"}));
			}
		});

		Run("website: the stylesheet has every way, strength and delay, and hides nothing where no script runs", []
		{
			const FWebsiteWorld World;
			const std::string Styles = Visit("/site/assets/site.css").Body;
			const std::string Script = Visit("/site/assets/site.js").Body;
			for (const std::string_view Way : {"rise", "drop", "side", "far", "grow"}) // to fade needs no more
			{
				CHECK(Has(Styles, std::format(".appear-{}{{--", Way)));
			}
			for (const char* const Rule : {".moves-little{", ".moves-much{", ".after-1{--after:1}", ".after-20{--after:20}", ".drift-little .backdrop{", ".drift-much .backdrop{", ".way-down{", ".way-corner{", ".way-middle{", ".mixed-little{", ".mixed-usual{", ".mixed-much{", ".shape-blob{", ".shape-hexagon img{", ".shape-slant img{", "@media(scripting:enabled) and (prefers-reduced-motion:no-preference){\n:is(.section[class*=\" appear-\"]>.grid,.item[class*=\" appear-\"]):not(.seen){opacity:0}", "{animation:show 1ms 3s both}", "@media print{"})
			{
				CHECK_EQ(Drawn(Styles, Rule), std::string(Rule));
			}
			CHECK(Has(Script, "matches('.in-turn')") && Has(Script, "setProperty('--after', Math.min(2 * nth, 20))"));
			CHECK(!Has(Styles, ".after-21{") && Has(Script, "classList.add('seen')") && Has(Script, "classList.add('runs')"));
			CHECK(Styles.find(".after-1{") > Styles.find("--after:0}")); // the delay a piece is given goes before none
			CHECK(Styles.find(".way-down{") > Styles.find(".bg-main{"));
		});
	}

	void AppsWebsiteLooksTestsEach()
	{
		OldPageTests();
		ContentTests();
		GroundTests();
		ColourTests();
		MovementTests();
	}
} // namespace

extern const FArea AppsWebsiteLooksTests;
constinit const FArea AppsWebsiteLooksTests("website looks", {}, AppsWebsiteLooksTestsEach);
