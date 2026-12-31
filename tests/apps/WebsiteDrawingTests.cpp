// How the website is drawn: each kind of piece as HTML, sections, header, menu and footer, what somebody wrote staying text,
// the order on a phone, the marks for the editor, and the stylesheets, drawings and signs a page asks for.
#include "WebsiteWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "worlds/FixedText.h"
#include "worlds/LoginWorld.h"

#include <Strata/TextPatterns.h>

#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <iterator>
#include <map>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;
using namespace WebsiteTests;

namespace
{
	constexpr FFixedText FirstColours = "1f5c4a-8fb996-f2b441-fbf7ee-1b2a26"; // those a website begins with
	constexpr FFixedText Art = "/site/assets/art/1f5c4a-8fb996-f2b441-fbf7ee-1b2a26/";

	// Everything in a document that is no list and no object, one after the other. The kinds and ids of parts are left out.
	void ForEachValue(FJsonDoc& Document, const std::function<void(FJsonDoc&)>& Do)
	{
		for (const auto& [Key, Value] : Document.items())
		{
			if (Value.is_structured())
			{
				ForEachValue(Value, Do);
			}
			else if (Key != "type" && Key != "id")
			{
				Do(Value);
			}
		}
	}

	void PieceTests()
	{
		Run("website: a piece of every kind is drawn with all it says", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, PageOf(EveryPiece()), 0);
			const std::string Page = InTag(Visit("/site").Body, "main");
			const auto Framed = [](const std::string& Name, const std::string& Alt, const std::string& Class = "")
			{ return "<span class=\"frame" + Class + "\"><img src=\"" + Art + Name + ".svg\" alt=\"" + Alt + R"(" loading="lazy"></span>)"; };
			const std::string InNewTab = R"(<span class="unseen"> (opens in a new tab)</span>)";
			const std::vector<std::string> Expected = {
				R"(<h2 class="align-middle">Our workshop</h2>)",
				R"(<div class="said align-right"><p>Plain, <strong>bold</strong> and <a href="https://example.com/" target="_blank" rel="noopener"><strong><em>both</em></strong>)" + InNewTab + "</a></p>",
				R"(<ul><li><span class="words-large in-main"><u><s>.</s></u></span></li></ul></div>)",
				R"(<div class="buttons align-middle"><a class="button spark button-large button-wide with-icon" href="/site/more" target="_blank" rel="noopener">Go<svg )",
				"</svg>" + InNewTab + R"(</a><a class="button line button-large button-wide with-icon" href="/site/about" target="_blank" rel="noopener">More about it<svg )",
				"</svg>" + InNewTab + "</a></div>",
				R"(<figure class="picture" data-close="Close"><span class="frame shape-plain whole hover-tilt phone-wide" data-large><img src=")" + Art + R"(bike.svg" alt="A bicycle" loading="lazy"></span><figcaption>Built here</figcaption></figure>)",
				R"(<article class="card fill-soft">)" + Framed("cargo", "", " card-art") + R"(<span class="sign"><svg )",
				R"(</svg></span><h3><a class="whole-card" href="/site/cargo" target="_blank" rel="noopener">Cargo)" + InNewTab + "</a></h3><p>Carries a sofa.</p></article>",
				R"(<ul class="ticks"><li><svg )",
				R"(</svg><span>Light</span></li><li><svg )",
				R"(<div class="number align-middle"><b>over <span data-count>1200</span>+</b><span>bikes mended</span></div>)",
				R"(<div class="bars"><label><span>Repairs<b>70%</b></span><progress max="100" value="70">70%</progress></label></div>)",
				R"(<figure class="quote"><blockquote>Rides like new.</blockquote><figcaption>)" + Framed("kids", "", " face") + "<span>A rider</span></figcaption></figure>",
				R"(<article class="card price best"><h3>Yearly care</h3><p class="amount"><b>90</b><small>a year</small></p><ul class="ticks">)",
				R"(<span>Two services</span></li></ul><a class="button spark" href="#s1">Choose</a></article>)",
				R"(<div class="pairs"><h3>Opening hours</h3><dl><div><dt>Tuesday</dt><dd>9 to 18</dd></div></dl></div>)",
				R"(<div class="table"><table><tr><th scope="col">Bike</th><th scope="col">Lights</th></tr><tr><th scope="row">City</th><td><svg )",
				R"(</svg><span class="unseen">Yes</span></td></tr><tr><th scope="row">Child</th><td><span aria-hidden="true">–</span><span class="unseen">No</span></td></tr></table></div>)",
				R"(<div class="questions"><details><summary>How long?</summary><p>Two days.<br>Often one.</p></details></div>)",
				R"(<ol class="years"><li><b>1987</b><p>The first frame.</p></li></ol>)",
				R"(<div class="tabs"><input type="radio" name="tabs-1" id="tabs-1-1" checked><label for="tabs-1-1">Rent</label><input type="radio" name="tabs-1" id="tabs-1-2"><label for="tabs-1-2">Buy</label><p>By the day.</p><p>For good.</p></div>)",
				R"(<div class="slides" data-moves data-back="Back" data-on="On"><ul><li><a class="frame whole" href="/site/rides"><img src=")" + Art + R"(hills.svg" alt="Hills" loading="lazy"></a><h2>Out there</h2></li></ul></div>)",
				R"(<div class="wall wall-row beside-3 gap-small" tabindex="0" data-close="Close" data-back="Back" data-on="On"><figure><span class="frame shape-plain hover-closer whole" data-large><img src=")" + Art + R"(parts.svg" alt="Parts" loading="lazy"></span><figcaption>Spares</figcaption></figure></div>)",
				R"(<div class="compare" data-label-of="How much of each picture shows">)" + Framed("bike", "Before and after") + Framed("cargo", "") + "</div>",
				R"(<div class="film">)" + Framed("workshop", "") + R"(<a href="https://www.youtube.com/watch?v=abc_DEF-123" target="_blank" rel="noopener">)",
				R"(<b>How a frame is made</b><small>Plays at YouTube in a new tab. YouTube then knows of your visit.</small></a></div>)",
				R"(<div class="film map">)" + Framed("streets", "") + R"(<a href="https://www.google.com/maps/search/?api=1&amp;query=Mill%20Lane%201%2C%20Fernhill" target="_blank" rel="noopener">)",
				R"(<b>Mill Lane 1, Fernhill</b><small>Shows the map at Google in a new tab. Google then knows of your visit.</small></a></div>)",
				R"(<p class="countdown" data-until="2027-02-28 18:00" data-units="days|hours|minutes|seconds" data-over="It has begun."><b>2027-02-28 18:00</b></p>)",
				R"(<hr class="line-wave">)",
				R"(<ul class="social align-right social-both"><li><a href="https://example.com/@bikes" target="_blank" rel="me noopener"><svg )",
				"</svg><span>Mastodon</span>" + InNewTab + R"(</a></li><li><a href="/site/corner" target="_blank" rel="me noopener"><svg )",
				"</svg><span>Our corner</span>" + InNewTab + "</a></li></ul>",
				R"(<ul class="social align-left social-signs" data-copied="Copied"><li><button type="button" data-share="email"><svg )",
				R"(</svg><span class="unseen">E-mail</span></button></li></ul>)",
				R"(<p class="align-middle"><span class="badge fill-spark">New</span></p>)",
				R"(<p class="running"><span>Open on Sundays in May</span><span aria-hidden="true">Open on Sundays in May</span></p>)",
				R"(<nav class="contents"><h3>On this page</h3><ol><li><a href="#s1">Our workshop</a></li></ol></nav>)",
				R"(<a class="sign-alone sign-big sign-soft sign-rounded in-spark align-middle" href="/site/more" target="_blank" rel="noopener"><svg )",
				R"(</svg><span class="unseen">Our best</span>)" + InNewTab + "</a>",
			};
			size_t At = 0;
			for (const std::string& Piece : Expected)
			{
				CHECK_EQ(Drawn(Page, Piece), Piece);
				const size_t Found = Page.find(Piece, At);
				At = Found == std::string::npos ? At : Found + 1;
				CHECK(Found != std::string::npos); // in the order of the page
			}
		});

		Run("website: a piece that says nothing is drawn plain, and nothing stands in for what is missing", []
		{
			const FWebsiteWorld World;
			const auto Plain = [&](const FJsonDoc& Piece)
			{
				std::ignore = World.Drawn(PageOf(FJsonDoc::array({Piece})));
				const std::string Html = Shown(World, PageOf(FJsonDoc::array({Piece})).dump());
				const std::string Before = R"(<div class="item col-1 span-12 row-1 rows-1">)";
				const size_t From = Html.find(Before) + Before.size();
				return Html.substr(From, Html.find("</div></div></section>", From) - From);
			};
			World.Release(World.Home, GoodContent(), 0);
			CHECK_EQ(Plain({{"type", "title"}, {"size", "big"}, {"text", {{{"t", "a"}}}}}), std::string(R"(<h1 class="align-left">a</h1>)"));
			CHECK_EQ(Plain({{"type", "title"}, {"size", "small"}}), std::string(R"(<h3 class="align-left"></h3>)"));
			CHECK_EQ(Plain({{"type", "button"}}), std::string(R"(<a class="button full align-left"></a>)"));
			CHECK_EQ(Plain({{"type", "picture"}}), std::string(R"(<figure class="picture"></figure>)"));
			CHECK_EQ(Plain({{"type", "picture"}, {"art", "file:0123456789abcdef0123456789abcdef"}, {"large", true}, {"to", "/a"}}), std::string(R"(<figure class="picture"><a class="frame shape-rounded" href="/a"><img src="/site/assets/picture/0123456789abcdef0123456789abcdef" alt="" loading="lazy"></a></figure>)"));
			CHECK_EQ(Plain({{"type", "card"}, {"title", "a"}, {"mark", "1"}}), std::string(R"(<article class="card fill-plain"><span class="sign">1</span><h3>a</h3><p></p></article>)"));
			CHECK_EQ(Plain({{"type", "price"}, {"to", "/a"}}), std::string(R"(<article class="card price"><h3></h3><p class="amount"><b></b></p><ul class="ticks"></ul></article>)"));
			CHECK_EQ(Plain({{"type", "price"}, {"label", "a"}}), std::string(R"(<article class="card price"><h3></h3><p class="amount"><b></b></p><ul class="ticks"></ul><a class="button line">a</a></article>)"));
			CHECK_EQ(Plain({{"type", "number"}}), std::string(R"(<div class="number align-left"><b><span data-count>0</span></b><span></span></div>)"));
			CHECK_EQ(Plain({{"type", "pairs"}}), std::string(R"(<div class="pairs"><dl></dl></div>)"));
			CHECK_EQ(Plain({{"type", "slides"}}), std::string(R"(<div class="slides" data-back="Back" data-on="On"><ul></ul></div>)"));
			CHECK_EQ(Plain({{"type", "countdown"}, {"over", "a"}}), std::string(R"(<p class="countdown" data-units="days|hours|minutes|seconds" data-over="a"><b></b></p>)"));
			CHECK_EQ(Plain({{"type", "line"}}), std::string(R"(<hr class="line-thin">)"));
			CHECK_EQ(Plain({{"type", "contents"}}), std::string(R"(<nav class="contents"><ol></ol></nav>)"));
			const std::string NoFilm = Plain({{"type", "film"}});
			CHECK(NoFilm.starts_with(R"(<div class="film"><a><span class="play">)") && !Has(NoFilm, "http") && Has(NoFilm, "Plays at YouTube"));
			const std::string Vimeo = Plain({{"type", "film"}, {"from", "vimeo"}, {"film", "76979871"}});
			CHECK(Has(Vimeo, R"(<a href="https://vimeo.com/76979871" target="_blank" rel="noopener">)") && Has(Vimeo, "Plays at Vimeo"));
			CHECK(Has(Plain({{"type", "map"}, {"art", "hills"}, {"place", "a&b.c-d\xc3\xa9"}}), "query=a%26b.c-d%C3%A9\"") && Has(Plain({{"type", "map"}, {"art", "hills"}}), "/hills.svg"));
			CHECK_EQ(Plain({{"type", "ticks"}, {"list", {{{"title", "a"}}}}}), Plain({{"type", "ticks"}, {"icon", "tick"}, {"list", {{{"title", "a"}}}}}));
		});

		Run("website: two pieces with tabs do not share their choice", []
		{
			const FWebsiteWorld World;
			const std::string Html = World.Drawn(PageOf(FJsonDoc::array({PieceOf("tabs"), PieceOf("tabs")})));
			CHECK(Has(Html, R"(name="tabs-1" id="tabs-1-2")") && Has(Html, R"(name="tabs-2" id="tabs-2-1" checked)"));
		});

		Run("website: the contents of a page name the sections that have a heading", []
		{
			const FWebsiteWorld World;
			FJsonDoc Page = PageOf(FJsonDoc::array({{{"type", "contents"}}, {{"type", "title"}, {"text", ParseJson(R"([{"t": "One "}, {"t": "<two>", "b": true}])")}}, {{"type", "title"}, {"text", ParseJson(R"([{"t": "not the first"}])")}}}));
			FJsonDoc Silent = Page["sections"][0];
			FJsonDoc Last = Page["sections"][0];
			Silent["id"] = "silent";
			Silent["items"] = FJsonDoc::array({{{"id", "w"}, {"type", "words"}, {"col", 1}, {"span", 1}, {"row", 1}, {"rows", 1}, {"text", ParseJson(R"([{"t": "words"}])")}}});
			Last["id"] = "last";
			Last["items"] = FJsonDoc::array({{{"id", "t"}, {"type", "title"}, {"col", 1}, {"span", 1}, {"row", 1}, {"rows", 1}, {"text", ParseJson(R"([{"t": "Three"}])")}}});
			Page["sections"].push_back(Silent);
			Page["sections"].push_back(Last);
			const std::string Expected = R"(<nav class="contents"><ol><li><a href="#s1">One &lt;two&gt;</a></li><li><a href="#last">Three</a></li></ol></nav>)";
			CHECK_EQ(Drawn(World.Drawn(Page), Expected), Expected);
		});
	}

	void TrustTests()
	{
		Run("website: what somebody writes is text to a visitor in every kind of piece, header, menu and footer, whatever it looks like", []
		{
			const FWebsiteWorld World;
			const std::string Nasty = "<script>alert(1)</script>\"'&\x01";
			const std::string Harmless = "&lt;script&gt;alert(1)&lt;/script&gt;&quot;&#39;&amp;";
			// Wherever a text is free, this one is taken: the rest is refused by the checks (WebsiteContentTests.cpp).
			int Written = 0;
			const auto Overwrite = [&](FJsonDoc& Holder, const std::function<std::string(const FJsonDoc&)>& Kept)
			{
				ForEachValue(Holder, [&](FJsonDoc& Value)
				{
					const FJsonDoc Before = Value;
					if (Value.is_string())
					{
						Value = Nasty;
						if (Kept(Holder).empty())
						{
							++Written;
							return;
						}
						Value = Before;
					}
				});
			};
			FJsonDoc Pieces = EveryPiece();
			for (FJsonDoc& Piece : Pieces)
			{
				Overwrite(Piece, [&](const FJsonDoc& One)
				{ return Draw(World.Writer, World.Home, PageOf(FJsonDoc::array({One}))).Error(); });
			}
			FJsonDoc Shared = World.Shared();
			Shared["notice"]["title"] = "a";
			Shared["menu"][0]["wide"] = true;
			Shared["menu"][0]["list"] = ParseJson(R"([{"title": "a", "text": "b", "art": "bike"}])");
			Overwrite(Shared, [&](const FJsonDoc& One)
			{ return Draw(World.Writer, World.Home, PageOf(FJsonDoc::array()), One).Error(); });
			CHECK_EQ(Written, 88); // of the pieces 77 and one name of a section, of what all pages share 10
			World.Release(World.Home, PageOf(Pieces), 0);
			World.Share(Shared, 0);
			CHECK_EQ(On(World.Writer, "website.page", "write", {{"ids", {World.Home}}, {"values", {{"name", "</title>" + Nasty}}}}).Status, 200);
			const std::string Page = Visit("/site").Body;
			CHECK(!Has(Page, "<script>") && !Has(Page, "\x01") && !Has(Page, "alert(1)<") && !Has(Page, "&\""));
			CHECK(Has(Page, "<title>&lt;/title&gt;" + Harmless + "</title>"));
			for (const std::string Place : {"<h2 class=\"align-middle\">", "alt=\"", "<figcaption>", "<dt>", "<dd>", "<th scope=\"col\">", "<td>", "<summary>", "<small>", "data-over=\"", "<p class=\"copyright\">", "<legend>", "<fieldset class=\"stage\"><legend>", "<option>", R"(type="checkbox" value=")", "type=\"checkbox\"><span>", "type=\"submit\">", R"(target="_blank" rel="noopener">)", R"(</svg><span class="unseen">)", "</svg><span>", R"(data-kind="line"><label for="p28-2">)"})
			{
				CHECK_EQ(Has(Page, Place + Harmless) ? Place : Place + " is not followed by it", Place);
			}
		});

		Run("website: the renderer trusts nothing, content that came past every check neither", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			const std::string Bad = Shown(World, R"json({"look": "\"><b", "sections": [{"id": "\"><b", "background": "\"><b", "room": "\"><b", "edge": "\"><b", "appear": "\"><b", "items": [
			{"id": "\"><b", "type": "title", "col": 99, "span": 99, "row": -5, "rows": "9", "hide_on": "\"><b", "text": [{"t": "still here", "b": 1, "to": "javascript:alert(1)"}, 7, null], "size": "\"><b", "align": "\"><b"},
			{"type": "\"><b"}, {"type": "picture", "art": "../\"><b", "shape": "\"><b"}, {"type": "button", "to": "data:text/html,x", "label": 5, "style": "\"><b"}, 5]}, "text", {}]})json");
			CHECK(!Has(Bad, "><b\"") && !Has(Bad, "\"><b ") && !Has(Bad, "javascript:") && !Has(Bad, "data:"));
			CHECK(Has(Bad, R"(<section class="section bg-ground room-normal">)") && Has(Bad, R"(class="item col-12 span-1 row-1 rows-1")") && Has(Bad, R"(<h2 class="align-left">still here</h2>)"));
			// Nothing leads to a section whose id is none.
			const std::string Unnamed = Shown(World, R"json({"sections": [{"id": "\"><b", "items": [{"type": "contents"}, {"type": "title", "text": [{"t": "Odd"}]}]}]})json");
			CHECK(Has(Unnamed, R"(<nav class="contents"><ol></ol></nav>)"));
			for (const char* const Odd : {"null", "[]", "\"text\"", "{}", R"({"sections": 5})", R"({"sections": {"a": {"items": {"b": 1}}}})"})
			{
				CHECK(Has(Shown(World, Odd), "<main>"));
			}
			// Every value of every piece, and of what all pages share, as something else: the page stays whole and holds none of it.
			const FJsonDoc Shared = World.Shared();
			for (const FJsonDoc& Value : {FJsonDoc("\"><i x=\""), FJsonDoc("javascript:alert(1)"), FJsonDoc(-1), FJsonDoc(UINT64_MAX), FJsonDoc(1.5), FJsonDoc(), FJsonDoc::array({FJsonDoc::array({1})}), FJsonDoc{{"a", "b"}}})
			{
				FJsonDoc Pieces = EveryPiece();
				FJsonDoc Other = Shared;
				const auto Put = [&](FJsonDoc& One)
				{ One = Value; };
				for (FJsonDoc& Piece : Pieces)
				{
					ForEachValue(Piece, Put);
				}
				ForEachValue(Other, Put);
				PutRaw("website", World.Site, "content", FValue(std::string_view(Other.dump())));
				const std::string Page = Shown(World, PageOf(Pieces).dump());
				CHECK(!Has(Page, "<i x") && !Has(Page, "href=\"javascript:") && !Has(Page, "src=\"javascript:"));
				CHECK(Has(Page, "/site/assets/theme/" + std::string(Looks.front()) + ".css?") && Has(Page, "<header class=\"head head-side\">") && Page.ends_with("</footer></body></html>\n"));
			}
			for (const char* const Odd : {"null", "[]", "5", "{}"})
			{
				PutRaw("website", World.Site, "content", FValue(std::string_view(Odd)));
				CHECK(Has(Visit("/site").Body, "<main>"));
			}
		});
	}

	void SectionTests()
	{
		Run("website: a section says its ground, its room, its lower edge and how it appears", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			const auto Sections = [&](const char* First, const char* Second)
			{
				FJsonDoc Page = PageOf(FJsonDoc::array(), ParseJson(First));
				FJsonDoc Other = PageOf(FJsonDoc::array(), ParseJson(Second)).at("sections").at(0);
				Other["id"] = "s2";
				Page["sections"].push_back(Other);
				return InTag(Shown(World, Page.dump()), "main");
			};
			const std::string Plain = Sections("{}", R"({"background": "soft"})");
			CHECK(Has(Plain, R"(<section id="s1" class="section bg-ground room-normal"><div class="grid"></div></section>)") && Has(Plain, "bg-soft") && !Has(Plain, "class=\"edge"));
			// An edge has the colour of what follows it, the last one that of the footer.
			CHECK(Has(Sections(R"({"edge": "wave"})", R"({"background": "main"})"), R"(with-edge"><div class="grid"></div><svg class="edge to-main" )"));
			CHECK(Has(Sections(R"({"edge": "slant"})", R"({"background": "art:hills"})"), "class=\"edge to-art\""));
			CHECK(Has(Sections("{}", R"({"edge": "hills"})"), "class=\"edge to-dark\""));
			CHECK(Has(Sections(R"({"appear": "rise", "hide_on": "phone", "room": "small"})", "{}"), R"(class="section bg-ground room-small not-on-phone appear-rise")"));
			CHECK(Has(Sections(R"({"hide_on": "desktop"})", "{}"), R"(class="section bg-ground room-normal only-on-phone")"));
			CHECK(Has(Sections(R"({"background": "art:file:0123456789abcdef0123456789abcdef", "ink": "dark", "still": true})", "{}"), R"(class="section bg-art room-normal ink-dark still"><div class="sight"><img class="backdrop" src="/site/assets/picture/0123456789abcdef0123456789abcdef" alt=""></div>)"));
			CHECK(Has(Sections(R"({"background": "art:hills"})", "{}"), "room-normal ink-light\"><img class=\"backdrop\" src=\"" + Art + "hills.svg\" alt=\"\">"));
			const std::string NoPicture = Sections(R"({"background": "art:none"})", "{}");
			CHECK(Has(NoPicture, R"(<section id="s1" class="section bg-ground room-normal">)") && !Has(NoPicture, "backdrop"));
			CHECK(!Has(World.Drawn(PageOf(FJsonDoc::array(), {{"appear", "rise"}})), "appear-rise")); // what is being arranged stands still
		});

		Run("website: a picture behind a section is shaded from the first to the last column its words stand on, and nowhere else", []
		{
			const FWebsiteWorld World;
			const auto ShadeOf = [&](const char* Pieces, const char* Ground = "art:hills")
			{
				const std::string Html = InTag(World.Drawn(PageOf(ParseJson(Pieces), {{"background", Ground}})), "main");
				const size_t From = Html.find(" shaded");
				return From == std::string::npos ? std::string() : Html.substr(From, Html.find('"', From) - From);
			};
			CHECK_EQ(ShadeOf(R"([{"type": "title", "col": 2, "span": 5}, {"type": "words", "col": 4, "span": 6}])"), std::string(" shaded words-from-2 words-to-9"));
			CHECK_EQ(ShadeOf(R"([{"type": "words", "col": 1, "span": 12}])"), std::string(" shaded words-from-1 words-to-12"));
			CHECK_EQ(ShadeOf(R"([{"type": "words", "col": 1, "span": 12}])", "main"), std::string());
			CHECK_EQ(ShadeOf("[]"), std::string());
			// What has a ground of its own needs none, until it says something beside it.
			CHECK_EQ(ShadeOf(R"([{"type": "card"}, {"type": "price"}, {"type": "slides"}, {"type": "compare"}, {"type": "film"}, {"type": "map"}, {"type": "line"}, {"type": "button"}, {"type": "badge", "fill": "main"}, {"type": "picture", "art": "bike"}, {"type": "wall", "list": [{"art": "bike", "title": ""}]}])"), std::string());
			for (const char* const Bare : {R"([{"type": "button", "style": "line", "col": 3, "span": 2}])", R"([{"type": "badge", "fill": "plain", "col": 3, "span": 2}])", R"([{"type": "picture", "art": "bike", "below": "Ours", "col": 3, "span": 2}])", R"([{"type": "wall", "list": [{"art": "bike", "title": "Ours"}], "col": 3, "span": 2}])"})
			{
				CHECK_EQ(ShadeOf(Bare), std::string(" shaded words-from-3 words-to-4"));
			}
			const std::string Styles = Visit("/site/assets/site.css").Body;
			for (const char* const Rule : {".words-from-12{--words-from:12}", ".words-to-12{--words-to:12}", "@media(max-width:760px){.head nav.line,.head>div>:is(.button,.languages){display:none}", "\n.folded nav.line,.folded>div>:is(.button,.languages){display:none}"})
			{
				CHECK_EQ(Drawn(Styles, Rule), std::string(Rule));
			}
			// A visitor who is lost can read that they are.
			CHECK(Has(Visit("/site/none").Body, "ink-light shaded words-from-1 words-to-9\"><img"));
		});

		Run("website: a section can have a pattern, fade, or open as a window that the script makes and nothing follows", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			const auto Sections = [&](const char* First, bool bArranged = false)
			{
				FJsonDoc Page = PageOf(FJsonDoc::array(), ParseJson(First));
				FJsonDoc Before = Page["sections"][0];
				FJsonDoc After = Before;
				Page["sections"][0]["id"] = "s2";
				Before = {{"id", "s1"}, {"background", "ground"}, {"items", FJsonDoc::array()}, {"edge", "wave"}};
				After = {{"id", "s3"}, {"background", "main"}, {"items", FJsonDoc::array()}};
				Page["sections"] = FJsonDoc::array({Before, Page["sections"][0], After});
				return InTag(bArranged ? World.Drawn(Page) : Shown(World, Page.dump()), "main");
			};
			CHECK(Has(Sections(R"({"pattern": "dots", "fades": true})"), R"(class="section bg-ground room-normal pattern-dots fades">)"));
			CHECK(Has(Sections(R"({"background": "soft"})"), "class=\"edge to-soft\"") && !Has(Sections("{}"), "data-window"));
			// What comes before it has the colour of what comes behind it at its lower edge, and it has no edge and no movement of its own.
			const std::string Offer = Sections(R"({"window": "wait", "wait": 7, "background": "soft", "edge": "slant", "appear": "rise", "yes": "\"a\""})");
			CHECK_EQ(Drawn(Offer, R"(<section id="s2" class="section bg-soft room-normal" data-window="wait" data-wait="7" data-close="Close" data-yes="&quot;a&quot;" data-no="Leave"><div class="grid"></div></section>)"), R"(<section id="s2" class="section bg-soft room-normal" data-window="wait" data-wait="7" data-close="Close" data-yes="&quot;a&quot;" data-no="Leave"><div class="grid"></div></section>)");
			CHECK(Has(Offer, "class=\"edge to-main\"") && !Has(Offer, "to-soft"));
			CHECK(Has(Sections(R"({"window": "age", "no": "Away"})"), R"(data-window="age" data-wait="0" data-close="Close" data-yes="I am old enough" data-no="Away")"));
			// An editor sees it where it was put, and is told when it opens.
			for (const auto& [Window, Note] : {std::pair{"wait", "Opens over the page after a while"}, std::pair{"end", "Opens over the page near its end"}, std::pair{"link", "Opens over the page by a link to it"}, std::pair{"age", "Has to be agreed to before the page is seen"}})
			{
				const std::string Arranged = Sections(std::format(R"({{"window": "{}"}})", Window).c_str(), true);
				CHECK(Has(Arranged, std::format("<p class=\"as-window\">{}</p>", Note)) && !Has(Arranged, "data-window"));
			}
		});

		Run("website: words can be marked or typed out, a picture cut, turned and coloured, and a page shared", []
		{
			const FWebsiteWorld World;
			const std::string Html = World.Drawn(PageOf(ParseJson(R"([
			{"type": "title", "typed": true, "text": [{"t": "Now ", "b": true, "i": true, "m": true}, {"t": "or never", "m": true, "to": "/site"}]},
			{"type": "picture", "art": "bike", "filter": "grey", "focus": "top", "mirrored": true},
			{"type": "picture", "art": "bike", "focus": "middle"},
			{"type": "share", "align": "right", "list": [{"way": "copy"}, {"way": "email"}, {"way": "WhatsApp"}]}])")));
			CHECK(Has(Html, R"(<h2 class="align-left" data-typed data-words="text"><strong><em><mark>Now </mark></em></strong><a href="/site"><mark>or never</mark></a></h2>)"));
			CHECK(Has(Html, R"(class="frame shape-rounded filter-grey focus-top mirrored")") && Has(Html, R"(class="frame shape-rounded")"));
			CHECK(Has(Html, R"(<ul class="social align-right" data-copied="Copied"><li><button type="button" data-share="copy">Copy the link</button></li><li><button type="button" data-share="email">E-mail</button></li><li><button type="button" data-share="WhatsApp">WhatsApp</button></li></ul>)"));
		});

		Run("website: on a phone the words follow their heading, small pictures or numbers share a line, and a given place counts first", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			const auto Item = [](const char* Type, int Column, int Row, int Span, const FJsonDoc& More = FJsonDoc::object())
			{
				FJsonDoc Out{{"type", Type}, {"col", Column}, {"row", Row}, {"span", Span}, {"rows", 1}};
				Out.update(More);
				return Out;
			};
			// The items as they are written: the first letter of what each is, and "h" behind one that has half a line.
			const auto Order = [&](const std::vector<FJsonDoc>& Items)
			{
				FJsonDoc Section = FJsonDoc::object();
				FJsonDoc Content = FJsonDoc::object();
				Section["items"] = Items;
				Content["sections"] = std::vector<FJsonDoc>{Section};
				const std::string Page = InTag(Shown(World, Content.dump()), "main");
				const std::regex OneItem(R"re(<div class="item [^"]*?( half-on-phone)?"><(h2|p|a|figure|div|span)\b)re");
				static constexpr auto Letters = FixedMap<std::string_view, std::string_view>({{"h2", "t"}, {"p", "w"}, {"a", "b"}, {"figure", "p"}, {"div", "n"}, {"span", "s"}});
				std::string Out;
				for (std::sregex_iterator At(Page.begin(), Page.end(), OneItem), End; At != End; ++At)
				{
					Out += Letters.at(At->str(2));
					Out += At->length(1) > 0 ? "h" : "";
				}
				return Out;
			};
			const FJsonDoc First{{"phone", 1}};
			const FJsonDoc Second{{"phone", 2}};
			const FJsonDoc Last{{"phone", 200}};
			const FJsonDoc NoPhone{{"hide_on", "phone"}};
			CHECK_EQ(Order({Item("words", 1, 2, 8), Item("button", 10, 1, 3), Item("title", 1, 1, 8)}), std::string("twb"));
			CHECK_EQ(Order({Item("title", 1, 1, 8), Item("button", 10, 1, 3), Item("title", 1, 2, 8), Item("button", 10, 2, 3)}), std::string("tbtb"));
			CHECK_EQ(Order({Item("title", 1, 1, 8), Item("button", 1, 2, 3), Item("words", 1, 3, 8)}), std::string("tbw"));   // it stands between them
			CHECK_EQ(Order({Item("title", 1, 1, 6), Item("button", 7, 1, 3), Item("words", 7, 2, 6)}), std::string("tbw"));   // other words
			CHECK_EQ(Order({Item("picture", 1, 1, 6), Item("button", 7, 1, 3), Item("words", 1, 2, 6)}), std::string("pbw")); // no heading
			CHECK_EQ(Order({Item("title", 1, 1, 8), Item("button", 10, 1, 3)}), std::string("tb"));
			CHECK_EQ(Order({Item("title", 1, 1, 8, First), Item("button", 10, 1, 3, Second), Item("words", 1, 2, 8, Last)}), std::string("tbw")); // as somebody wants it
			CHECK_EQ(Order({Item("title", 1, 1, 8), Item("words", 1, 2, 8), Item("button", 1, 3, 3, Last)}), std::string("btw"));
			CHECK_EQ(Order({Item("title", 1, 1, 8, Second), Item("words", 1, 2, 8, First)}), std::string("wt"));
			CHECK_EQ(Order({Item("picture", 1, 1, 4), Item("picture", 5, 1, 4), Item("picture", 9, 1, 4)}), std::string("phphp"));
			CHECK_EQ(Order({Item("number", 1, 1, 3), Item("number", 4, 1, 3), Item("number", 7, 1, 3), Item("number", 10, 1, 3)}), std::string("nhnhnhnh"));
			CHECK_EQ(Order({Item("number", 1, 1, 3), Item("picture", 4, 1, 3)}), std::string("np"));
			CHECK_EQ(Order({Item("picture", 1, 1, 4), Item("picture", 5, 1, 5)}), std::string("pp"));
			CHECK_EQ(Order({Item("picture", 1, 1, 3), Item("picture", 4, 1, 3, NoPhone), Item("picture", 7, 1, 3)}), std::string("ppp"));
			CHECK_EQ(Order({Item("picture", 1, 1, 3), Item("words", 4, 1, 3)}), std::string("pw"));
			// What stands beside something higher is read column by column, and what is below both comes after them.
			const FJsonDoc High{{"rows", 4}};
			CHECK_EQ(Order({Item("title", 1, 1, 5), Item("picture", 7, 1, 6, High), Item("words", 1, 2, 5), Item("button", 1, 5, 3)}), std::string("twpb"));
			CHECK_EQ(Order({Item("title", 1, 1, 5), Item("picture", 7, 1, 6, High), Item("words", 1, 2, 5), Item("button", 1, 4, 3)}), std::string("twbp"));
			CHECK_EQ(Order({Item("picture", 1, 1, 6, High), Item("title", 7, 1, 6), Item("words", 7, 2, 6)}), std::string("ptw"));
			CHECK_EQ(Order({Item("words", 1, 2, 12), Item("title", 1, 1, 7, {{"rows", 2}}), Item("picture", 6, 1, 6, High)}), std::string("tpw"));           // over each other
			CHECK_EQ(Order({Item("words", 1, 1, 6), Item("title", 1, 1, 6)}), std::string("wt"));                                                            // in one place: as they were written
			CHECK_EQ(Order({Item("title", 1, 1, 12), Item("picture", 7, 2, 6, High), Item("title", 1, 2, 5), Item("words", 1, 3, 5)}), std::string("ttwp")); // below a line of its own
			CHECK_EQ(Order({}), std::string());
			// What stands in one column below each other stays together: a sign, its heading and its words.
			const FJsonDoc Star{{"icon", "star"}};
			const auto Beside = [&](const char* Type, int Row, const FJsonDoc& More = FJsonDoc::object())
			{ return std::vector<FJsonDoc>{Item(Type, 9, Row, 4, More), Item(Type, 1, Row, 4, More), Item(Type, 5, Row, 4, More)}; };
			const auto Together = [](const std::vector<std::vector<FJsonDoc>>& Rows)
			{
				std::vector<FJsonDoc> Out;
				for (const std::vector<FJsonDoc>& Row : Rows)
				{
					Out.insert(Out.end(), Row.begin(), Row.end());
				}
				return Out;
			};
			CHECK_EQ(Order(Together({Beside("words", 3), Beside("icon", 1, Star), Beside("title", 2)})), std::string("stwstwstw"));
			CHECK_EQ(Order(Together({Beside("title", 1), Beside("words", 2), Beside("words", 3), Beside("button", 4)})), std::string("twwbtwwbtwwb"));
			CHECK_EQ(Order(Together({Beside("words", 1), Beside("title", 2), Beside("title", 3)})), std::string("wttwttwtt"));
			// The lower three come after the upper ones, and what is above or below all of them stays there. No picture shares a line then.
			CHECK_EQ(Order(Together({Beside("title", 1), Beside("words", 2), Beside("title", 3), Beside("words", 4), Beside("button", 5)})), std::string("twtwtwtwbtwbtwb"));
			CHECK_EQ(Order({Item("title", 1, 1, 6), Item("title", 7, 1, 6), Item("words", 1, 2, 6), Item("words", 7, 2, 6), Item("title", 1, 3, 6), Item("button", 7, 3, 6)}), std::string("twtwtb"));
			CHECK_EQ(Order(Together({{Item("title", 1, 1, 12)}, Beside("picture", 2), Beside("words", 3), {Item("button", 5, 4, 4)}})), std::string("tpwpwpwb"));
			// A sign in the middle of its column.
			CHECK_EQ(Order({Item("icon", 2, 1, 2, Star), Item("icon", 8, 1, 2, Star), Item("title", 1, 2, 6), Item("title", 7, 2, 6)}), std::string("stst"));
			// Pieces that are not in such columns keep their order: those of one kind, rows of several kinds, of another number or shifted, and one column alone.
			CHECK_EQ(Order(Together({Beside("title", 1), Beside("title", 2), Beside("words", 3)})), std::string("ttttwtwtw"));
			CHECK_EQ(Order({Item("title", 1, 1, 6), Item("title", 7, 1, 6), Item("words", 1, 2, 4), Item("words", 5, 2, 4), Item("words", 9, 2, 4)}), std::string("ttwww"));
			CHECK_EQ(Order({Item("title", 1, 1, 6), Item("title", 7, 1, 6), Item("words", 1, 2, 6), Item("button", 7, 2, 3)}), std::string("ttwb"));
			CHECK_EQ(Order({Item("title", 1, 1, 6), Item("title", 7, 1, 6), Item("words", 1, 2, 12), Item("button", 1, 3, 3)}), std::string("ttwb"));
			CHECK_EQ(Order({Item("title", 1, 1, 3), Item("title", 4, 1, 3), Item("title", 7, 1, 3), Item("words", 4, 2, 3), Item("words", 7, 2, 3), Item("words", 10, 2, 3)}), std::string("tttwww"));
			CHECK_EQ(Order({Item("title", 5, 1, 4), Item("title", 9, 1, 4), Item("words", 1, 2, 4), Item("words", 5, 2, 4)}), std::string("ttww"));
			CHECK_EQ(Order({Item("title", 7, 1, 6), Item("words", 7, 2, 6, {{"rows", 3}}), Item("picture", 1, 3, 5, {{"rows", 3}}), Item("button", 7, 5, 3)}), std::string("tpwb"));
		});

		Run("website: cards and numbers beside others of their kind are marked, and one that stands alone is not", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			// Which of the pieces on the page, in the order they are read, stand in a row of their kind.
			const auto InRow = [&](const char* Items)
			{
				const std::string Page = InTag(Shown(World, std::format(R"({{"sections": [{{"items": {}}}]}})", Items)), "main");
				const std::regex OneItem(R"re(<div class="item col-\d+ span-\d+ row-\d+ rows-\d+( in-row)?[ "])re");
				std::string Out;
				for (std::sregex_iterator At(Page.begin(), Page.end(), OneItem), End; At != End; ++At)
				{
					Out += At->length(1) > 0 ? "r" : "-";
				}
				return Out;
			};
			CHECK_EQ(InRow(R"([{"type": "card", "col": 1, "span": 4, "row": 1}, {"type": "card", "col": 5, "span": 4, "row": 1}, {"type": "card", "col": 9, "span": 4, "row": 1}])"), std::string("rrr"));
			CHECK_EQ(InRow(R"([{"type": "number", "col": 1, "span": 3, "row": 1}, {"type": "number", "col": 4, "span": 3, "row": 1}, {"type": "number", "col": 1, "span": 3, "row": 2}])"), std::string("rr-"));
			CHECK_EQ(InRow(R"([{"type": "card", "col": 1, "span": 6, "row": 1}, {"type": "picture", "col": 7, "span": 6, "row": 1}])"), std::string("--"));
			CHECK_EQ(InRow(R"([{"type": "card", "col": 1, "span": 6, "row": 1}, {"type": "number", "col": 7, "span": 6, "row": 1}])"), std::string("--"));
			CHECK_EQ(InRow(R"([{"type": "words", "col": 1, "span": 6, "row": 1}, {"type": "words", "col": 7, "span": 6, "row": 1}])"), std::string("--"));
		});

		Run("website: items stand in the order of their rows, then of their columns, and as they were written", []
		{
			const FWebsiteWorld World;
			const std::string Html = World.Drawn(GoodContent());
			size_t Last = 0;
			for (const char* const Item : {"i4", "i3", "i5", "i1", "i2"})
			{
				const size_t At = Html.find(std::string("data-item=\"") + Item + "\"");
				CHECK(At != std::string::npos && At > Last);
				Last = At;
			}
			CHECK(Has(Html, R"(<section id="s1" class="section bg-art room-large ink-light shaded words-from-1 words-to-12" data-section="s1"><img class="backdrop" src=")" + Art + R"(hills.svg" alt=""><div class="grid">)"));
			CHECK(Has(Html, R"(<div class="item col-1 span-12 row-2 rows-1" data-item="i1"><h1 class="align-left" data-words="text">Good morning</h1></div>)"));
			CHECK(Has(Html, R"(<div class="item col-1 span-6 row-3 rows-2 not-on-phone" data-item="i2"><p class="align-middle" data-words="text"><a href="/site/more"><strong>one<br>two</strong></a></p></div>)"));
			CHECK(Has(Html, R"(<a class="button line align-left" href="#s1" data-label="label">Go on</a>)"));
			CHECK(Has(Html, R"(rows-4" data-item="i4"><figure class="picture"><span class="round-room"><span class="frame shape-round" data-picture="art"><img src=")" + Art + R"(bike.svg" alt="A bicycle" loading="lazy"></span></span></figure>)"));
			CHECK(Has(Html, R"(<article class="card fill-main"><h3 data-label="title">Cargo</h3><p data-words="text"></p></article>)"));
		});
	}

	void FrameTests()
	{
		Run("website: the header has the name, the menu in a line and as a sheet, and a button", []
		{
			const FWebsiteWorld World;
			FJsonDoc Shared = World.Shared();
			Shared["header"] = ParseJson(R"({"arrangement": "middle", "sticky": true, "name": "Mill Bikes", "art": "", "label": "Write", "to": "mailto:hello@example.com"})");
			Shared["menu"] = ParseJson(R"([{"id": "m1", "title": "Home", "to": "/site"}, {"id": "m2", "title": "About", "to": "/site/about"},
			{"id": "m3", "title": "More", "to": "/site/unused", "list": [{"title": "Rent", "to": "/site/rent", "text": "not here", "art": "bike"}]},
			{"id": "m4", "title": "Wide", "wide": true, "list": [{"title": "Rent", "to": "/site/rent", "text": "By the day", "art": "bike"}]}])");
			World.Release(World.Home, GoodContent(), 0);
			World.Share(Shared, 0);
			const std::string Menu = R"(<ul><li><a href="/site" aria-current="page">Home</a></li><li><a href="/site/about">About</a></li><li><details class="more"><summary>More</summary><ul><li><a href="/site/rent"><b>Rent</b></a></li></ul></details></li>)"
			                         R"(<li><details class="more wide"><summary>Wide</summary><ul><li><a href="/site/rent"><span class="frame"><img src=")" +
			                         Art + R"(bike.svg" alt="" loading="lazy"></span><b>Rent</b><small>By the day</small></a></li></ul></details></li></ul>)";
			const std::string Button = R"(<a class="button full" href="mailto:hello@example.com">Write</a>)";
			const std::string Expected = R"(<header class="head head-middle sticky"><div><a class="brand" href="/site"><span>Mill Bikes</span></a><nav class="line" aria-label="Menu">)" + Menu + "</nav>" + Button + R"(<details class="sheet"><summary><span class="unseen">Menu</span></summary><nav aria-label="Menu">)" + Menu + Button + "</nav></details></div>";
			CHECK_EQ(InTag(Visit("/site").Body, "header"), Expected);
			CHECK(!Has(Visit("/site/none").Body, "aria-current"));
			// A line's id is for the editor alone: nothing is drawn from it.
			FJsonDoc Named = Shared;
			Named["menu"][3]["list"][0]["id"] = "line-1";
			CHECK_EQ(World.Drawn(GoodContent(), Named), World.Drawn(GoodContent(), Shared));
			// Which entry is the page one is on goes by where the page stands.
			CHECK_EQ(On(World.Writer, "website.page", "write", {{"ids", {World.Home}}, {"values", {{"path", "about"}}}}).Status, 200);
			CHECK(Has(Visit("/site/about").Body, R"(<a href="/site/about" aria-current="page">About</a>)") && !Has(Visit("/site/about").Body, R"(<a href="/site" aria-current)"));
			Shared["menu"] = FJsonDoc::array();
			CHECK(Has(World.Drawn(GoodContent(), Shared), "<details class=\"sheet\">") && !Has(World.Drawn(GoodContent(), Shared), "<nav class=\"line\""));
			Shared["header"]["label"] = "";
			const std::string Bare = InTag(World.Drawn(GoodContent(), Shared), "header");
			CHECK(!Has(Bare, "<details") && !Has(Bare, "button"));
		});

		Run("website: a page names the picture a browser shows beside its name, the header's or else one of ours, and it is there", []
		{
			const FWebsiteWorld World;
			FJsonDoc Shared = World.Shared();
			World.Release(World.Home, GoodContent(), 0);
			int Based = 0;
			// The one chosen for it, the one beside the website's name, and what is shown then; without a choice as with an empty one.
			for (const auto& [Chosen, Own, Named] : {std::tuple{"-", "cargo", "cargo"}, std::tuple{"-", "", "fields"}, std::tuple{"", "cargo", "cargo"}, std::tuple{"", "", "fields"}, std::tuple{"kids", "cargo", "kids"}, std::tuple{"kids", "", "kids"}})
			{
				Shared["header"]["art"] = Own;
				if (std::string_view(Chosen) != "-")
				{
					Shared["header"]["tab"] = Chosen;
				}
				World.Share(Shared, Based++);
				const std::string Address = std::string(Art) + Named + ".svg";
				const std::string Link = R"(<link rel="icon" href=")" + Address + R"(">)";
				for (const char* const Path : {"/site", "/site/none"})
				{
					CHECK_EQ(Drawn(Visit(Path).Body, Link), Link);
				}
				CHECK_EQ(Visit(Address).Status, 200);
			}
		});

		Run("website: a notice stands above the header where there is something to say, and the footer under every page", []
		{
			const FWebsiteWorld World;
			FJsonDoc Shared = World.Shared();
			CHECK(!Has(World.Drawn(GoodContent(), Shared), "class=\"notice\"") && !Has(World.Drawn(GoodContent(), Shared), "class=\"copyright\""));
			Shared["notice"]["title"] = "Closed on Friday";
			Shared["copyright"] = "Fernhill Cycles 2026";
			World.Release(World.Home, GoodContent(), 0);
			World.Share(Shared, 0);
			const std::string Page = Visit("/site").Body;
			CHECK(Has(Page, R"(<body><div class="notice" data-close="Close"><p>Closed on Friday</p></div><header )"));
			CHECK(Has(Page, "<footer>\n<section id=\"foot\" class=\"section bg-dark room-small\">") && Has(Page, R"(<p class="copyright">Fernhill Cycles 2026</p></footer></body>)"));
			CHECK(Has(Visit("/site/none").Body, "Closed on Friday") && Has(Visit("/site/none").Body, "Fernhill Cycles 2026"));
			Shared["notice"]["to"] = "/site/rides";
			CHECK(Has(World.Drawn(GoodContent(), Shared), R"(data-part="notice"><p><a href="/site/rides"><typed-words data-label="title">Closed on Friday</typed-words></a></p></div>)"));
		});

		Run("website: the editor is drawn the page everybody will see, with the marks of its parts and no script", []
		{
			const FWebsiteWorld World;
			const FJsonDoc Content = PageOf(EveryPiece());
			FJsonDoc Shared = World.Shared();
			Shared["notice"]["title"] = "Closed on Friday";
			const std::string Html = World.Drawn(Content, Shared);
			CHECK(Html.starts_with("<!doctype html>") && Has(Html, "data-section=\"s1\"") && Has(Html, "data-section=\"foot\"") && !Has(Html, "<script") && Has(Html, "<body class=\"arranged\">"));
			for (const char* const Mark : {R"(data-part="notice")", R"(data-part="header")", R"(data-part="footer")", R"(data-entry="menu-offer")", R"(data-item="p1")", R"(data-item="p26")", R"(data-item="foot-name")"})
			{
				CHECK_EQ(Drawn(Html, Mark), std::string(Mark));
			}
			CHECK_EQ(Visit("/site").Status, 404); // drawing keeps nothing
			CHECK(WorkOn(World.Writer, World.Home)["draft"].is_null());
			CHECK(!Has(World.Drawn(Content), "Closed on Friday")); // what was not sent is as published
			World.Release(World.Home, Content, 0);
			World.Share(Shared, 0);
			// But for a form, which sends nothing there, and says in words what the script does with a question that waits; and nobody is told
			// of a new tab, or that would stand among the words that are typed.
			const std::string Page = std::regex_replace(std::regex_replace(Visit("/site").Body, std::regex(R"re(<noscript>.*?</noscript>|<span class="unseen"> \(opens in a new tab\)</span>)re"), ""), std::regex("type=\"submit\""), "type=\"button\"");
			const std::string Unmarked = std::regex_replace(Html.substr(Html.find("<body")), std::regex(R"( data-(section|item|entry|part|words|label|long|number|line|picture)="[^"]*"|</?typed-words[^>]*>| class="arranged"| open(?=>)|<small class="only-after">.*?</small>)"), "");
			CHECK_EQ(Unmarked, Page.substr(Page.find("<body")));
		});

		Run("website: only a page that is there is drawn, from content it could have", []
		{
			const FWebsiteWorld World;
			CHECK_EQ(Draw(World.Writer, World.Home + 999, GoodContent()).Status, 404);
			CHECK_EQ(Draw(World.Writer, "1", GoodContent()).Status, 404);
			const FRemote Denied = Draw(World.Writer, World.Home, Changed("/sections/0/room", "red"));
			CHECK(Denied.Status == 422 && Has(Denied.Error(), "\"room\" cannot be \"red\""));
			const FRemote DeniedShared = Draw(World.Writer, World.Home, GoodContent(), FJsonDoc::object());
			CHECK(DeniedShared.Status == 422 && Has(DeniedShared.Error(), "\"theme\" is missing"));
			CHECK_EQ(AskAs(World.Writer, "POST", "/api/website/draw", {{"page", World.Home}}).Status, 422);
			CHECK_EQ(Server::Handle("POST", "/api/website/draw", "no JSON", World.Writer).Status, 422);
			CHECK_EQ(AskAs(World.Writer, "GET", "/api/website/draw").Status, 405);
		});
	}

	void AssetTests()
	{
		Run("website: the stylesheet has every place on the grid, and a theme's own its colours, letters, corners and room", []
		{
			const FWebsiteWorld World;
			const Server::FReply Styles = Visit("/site/assets/site.css");
			const Server::FReply Theme = Visit("/site/assets/theme/" + std::string(Looks.front()) + ".css");
			CHECK(Styles.Status == 200 && Has(Styles.Header("Content-Type"), "text/css") && Theme.Status == 200 && Has(Theme.Header("Content-Type"), "text/css"));
			for (const char* const Rule : {".col-1{grid-column-start:1}", ".col-12{", ".span-12{grid-column-end:span 12}", ".row-60{grid-row-start:60}", ".rows-30{grid-row-end:span 30}", "@media(max-width:640px)", ".tabs input:nth-of-type(12):checked~p:nth-of-type(12){display:block}", ".slides", ".ticks", ".button", ".step.back{inset-inline-start:14px}", ".step.on{inset-inline-end:14px}", ".step.back::before,[dir=rtl] .step.on::before{transform:translateX(2px) rotate(-135deg)}", "[dir=rtl] .step.back::before{transform:translateX(-2px) rotate(45deg)}", "[dir=rtl] .running{--away:100%}", "@keyframes running{to{transform:translateX(var(--away,-100%))}}", ".align-right{text-align:start}", ".price .amount small{margin-inline-start:8px;unicode-bidi:isolate;", ".questions p{padding:0 0 16px;padding-inline-end:40px}"})
			{
				CHECK_EQ(Drawn(Styles.Body, Rule), std::string(Rule));
			}
			for (const char* const Side : {"margin-left", "margin-right", "padding-left", "padding-right", "border-left", "border-right", "text-align:left", "text-align:right"})
			{
				CHECK_EQ(std::string(Has(Styles.Body, Side) ? Side : ""), std::string()); // a page may be read from the right
			}
			CHECK(!Has(Styles.Body, ".col-13{") && !Has(Styles.Body, ".row-61{") && !Has(Styles.Body, ".rows-31{") && !Has(Styles.Body, "nth-of-type(13)"));
			CHECK(Theme.Body.starts_with(":root{--main:#1f5c4a;--second:#8fb996;--spark:#f2b441;--ground:#fbf7ee;--ink:#1b2a26;--on-main:#ffffff;--on-spark:#1c1405;--soft:#e3e9db;"));
			CHECK(Has(Theme.Body, "--strong:#1f5c4a;--head:Georgia, serif;--text:'Segoe UI', system-ui, sans-serif;--round:14px;--usual-room:48px;"));
			CHECK_EQ(Visit("/site/assets/theme/" + FirstColours + "-georgia-segoe-0-16.css").Status, 200);
			CHECK_EQ(Visit("/site/assets/theme/" + FirstColours + "-georgia-segoe-40-96.css").Status, 200);
			for (const std::string Bad : {"georgia-segoe-41-48", "georgia-segoe-14-97", "georgia-segoe-14-15", "georgia-segoe--1-48", "georgia-segoe-14", "georgia-segoe-14-48-1", "comic-segoe-14-48", "georgia-comic-14-48", "georgia-segoe-14-4x", "georgia-segoe-14-48x", "georgia-segoe-14x-48", "georgia-segoe-x-48", "georgia-segoe-14-", ""})
			{
				CHECK_EQ(Visit("/site/assets/theme/" + FirstColours + "-" + Bad + ".css").Status, 404);
			}
			CHECK_EQ(Visit("/site/assets/theme/1f5c4a-8fb996-f2b441-fbf7ee-red-georgia-segoe-14-48.css").Status, 404);
			CHECK(Has(Visit("/site/assets/theme/" + FirstColours + "-arialblack-verdana-14-48.css").Body, "--head:'Arial Black', Arial, sans-serif;--text:Verdana, Geneva, sans-serif;"));
			CHECK(Has(Visit("/site/assets/theme/1f5c4a-8fb996-f2b441-fbf7ee-fbf7ee-georgia-segoe-14-48.css").Body, "--dark:#e9ebe1;")); // words no lighter than the page: it is no dark one
			// What an editor chose for all pages is what they ask for.
			FJsonDoc Shared = World.Shared();
			Shared["theme"].update(ParseJson(R"({"heading": "times", "text": "verdana", "corner": 0, "room": 96})"));
			CHECK(Has(World.Drawn(GoodContent(), Shared), "/site/assets/theme/" + FirstColours + "-times-verdana-0-96.css?"));
			// The address of the one for all changes with what is in it, and that of a page is the one of its theme.
			const std::string Page = Visit("/site/none").Body;
			const std::regex Style(R"re(href="/site/assets/site\.css\?[0-9a-f]{8}">)re");
			const std::regex Script(R"re(src="/site/assets/site\.js\?[0-9a-f]{8}" defer>)re");
			const std::regex OfTheme("href=\"/site/assets/theme/" + std::string(Looks.front()) + R"re(\.css\?[0-9a-f]{8}">)re");
			CHECK(std::regex_search(Page, Style) && std::regex_search(Page, Script));
			CHECK(std::regex_search(Page, OfTheme) && Has(Page, "<html lang=\"en"));
		});

		Run("website: words can be read on every ground of every look there is to choose", []
		{
			const FWebsiteWorld World;
			const std::regex OneColour(R"re(--([a-z-]+):(#[0-9a-f]{6}))re");
			for (const char* const Look : Looks)
			{
				const Server::FReply Theme = Visit("/site/assets/theme/" + std::string(Look) + ".css");
				CHECK_EQ(Theme.Status, 200);
				CHECK(!Has(Theme.Body, "["));
				std::map<std::string, std::string> Colours{{"on-art", "#ffffff"}};
				for (std::sregex_iterator Colour(Theme.Body.begin(), Theme.Body.end(), OneColour), End; Colour != End; ++Colour)
				{
					Colours[Colour->str(1)] = Colour->str(2);
				}
				for (const auto& [Ground, Words] : {std::pair{"ground", "ink"}, std::pair{"soft", "ink"}, std::pair{"card", "ink"}, std::pair{"card-soft", "ink"}, std::pair{"main", "on-main"}, std::pair{"spark", "on-spark"}, std::pair{"dark", "on-dark"}, std::pair{"behind-art", "on-art"}})
				{
					CHECK_EQ(std::string(Look) + " " + Ground + (Contrast(Colours.at(Ground), Colours.at(Words)) >= 4.5 ? "" : " is too close to its words"), std::string(Look) + " " + Ground);
				}
			}
		});

		Run("website: what the editor offers to draw with is there, each drawing in the colours of its address", []
		{
			const FWebsiteWorld World;
			CHECK_EQ(AskAs({}, "GET", "/api/website/kit").Status, 401);
			const FJsonDoc Kit = AskAs(World.Writer, "GET", "/api/website/kit").Body;
			CHECK_EQ(Kit["pictures"], ParseJson(R"(["hills", "bike", "cargo", "kids", "workshop", "street", "parts", "streets", "fields", "counter", "table", "bench", "desk", "garden", "gathering"])"));
			CHECK(Kit["icons"].size() >= 30 && Kit["icons"][0] == "tick" && Kit["fonts"].size() == 12 && Kit["fonts"][1] == ParseJson(R"(["georgia", "Georgia, serif"])"));
			for (const FJsonDoc& Icon : Kit["icons"])
			{
				const Server::FReply Sign = Visit("/site/assets/icon/" + Icon.get<std::string>() + ".svg");
				CHECK(Sign.Status == 200 && Has(Sign.Header("Content-Type"), "image/svg+xml") && Sign.Body.starts_with("<svg xmlns=\"http://www.w3.org/2000/svg\" ") && Sign.Body.ends_with("</svg>"));
				FJsonDoc Piece = PieceOf("ticks");
				Piece["icon"] = Icon;
				CHECK_EQ(Draw(World.Writer, World.Home, PageOf(FJsonDoc::array({Piece}))).Status, 200);
			}
			for (const FJsonDoc& Name : Kit["pictures"])
			{
				for (const char* const Look : Looks)
				{
					const Server::FReply Drawing = Visit("/site/assets/art/" + std::string(Look).substr(0, FirstColours.size()) + "/" + Name.get<std::string>() + ".svg");
					CHECK(Drawing.Status == 200 && Has(Drawing.Header("Content-Type"), "image/svg+xml") && Drawing.Body.starts_with("<svg ") && Drawing.Body.ends_with("</svg>"));
					CHECK(!Has(Drawing.Body, "[") && !Has(Drawing.Body, "var(") && !Has(Drawing.Body, "fill=\"\"") && !Has(Drawing.Body, "stroke=\"\""));
				}
			}
			for (const FJsonDoc& Name : Kit["pictures"])
			{ // in a look of one colour alone there is no other in it
				std::string Drawing = Visit("/site/assets/art/102030-102030-102030-102030-102030/" + Name.get<std::string>() + ".svg").Body;
				CHECK(Has(Drawing, "#102030"));
				Drawing = std::regex_replace(Drawing, std::regex("\"#102030\"|\"none\"|href=\"#[a-z]+\"|url\\(#[a-z]+\\)"), "");
				CHECK_EQ(Name.get<std::string>() + (Has(Drawing, "#") || Has(Drawing, "rgb(") ? " has a colour of its own" : ""), Name.get<std::string>());
			}
			CHECK(Has(Visit(Art + "bike.svg").Body, "#1f5c4a") && !Has(Visit("/site/assets/art/3056d3-9bc4ff-ffb020-f7faff-141c3a/bike.svg").Body, "#1f5c4a"));
			const Server::FReply Script = Visit("/site/assets/site.js");
			CHECK(Script.Status == 200 && Has(Script.Header("Content-Type"), "text/javascript") && Has(Script.Body, "'use strict'"));
			CHECK(!Has(Script.Body, "document.cookie"));      // the ready page on privacy says so
			CHECK(Has(Script.Body, "a[href]:not([target])")); // a film in a window opens a tab of its own and leaves the window open
		});

		Run("website: a drawing has every spoke, tree, flag, window and arm it is made of", []
		{
			const FWebsiteWorld World;
			for (const auto& [Name, Part, Times] : {std::tuple{"bike", "M-27 0H27", 6}, std::tuple{"hills", "l19 62h-38z", 5}, std::tuple{"kids", "h44l-22 36z", 6}, std::tuple{"street", R"(width="18" height="28")", 54}, std::tuple{"parts", "M135 150h50", 5}})
			{
				const std::string Drawing = Visit(Art + Name + ".svg").Body;
				const std::regex One(Part);
				CHECK_EQ(static_cast<int>(std::distance(std::sregex_iterator(Drawing.begin(), Drawing.end(), One), std::sregex_iterator())), Times);
			}
		});
	}

	void AppsWebsiteDrawingTestsEach()
	{
		PieceTests();
		TrustTests();
		SectionTests();
		FrameTests();
		AssetTests();
	}
} // namespace

extern const FArea AppsWebsiteDrawingTests;
constinit const FArea AppsWebsiteDrawingTests("website drawing", {}, AppsWebsiteDrawingTestsEach);
