// What the website writes of the tree another app draws (Drawn.h, Drawn.cpp): each tag and attribute on its lists as it was
// said, and nothing that is on none of them, wherever it stands. The app here draws whatever a page tells it to, as an app
// would that puts into its tree what a stranger typed.
#include "WebsiteWorld.h"
#include "Harness.h"
#include "Strata/Model.h"

#include <website/Drawn.h>
#include <website/Part.h>
#include <website/Render.h>

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace WebsiteTests;

namespace
{
	// A tree so many nodes deep, this being the last.
	Studio::FDocument Deep(int Levels)
	{
		Studio::FDocument Out = "deep down";
		for (int Nth = 1; Nth < Levels; ++Nth)
		{
			Out = Website::Node("div", {}, Out);
		}
		return Out;
	}
	Studio::FDocument Wide(int Nodes)
	{
		Studio::FDocument Out = Website::Node("div", {});
		for (int Nth = 1; Nth < Nodes; ++Nth)
		{
			Out.push_back("x");
		}
		return Out;
	}
} // namespace

struct FDrawnPart : TModel<FDrawnPart>
{
	STRATA_MODEL_CLASS(FDrawnPart)
	static constexpr auto _inherit = "website.part";

	STRATA_METHOD("_apps", Apps)
	std::string Apps_Implementation(FSuper Super)
	{
		return Website::Joined(Super(), Studio::FDocument::array({"tdrawn"}));
	}

	STRATA_METHOD("_kinds", Kinds)
	std::string Kinds_Implementation(FSuper Super, std::string_view App)
	{
		if (App != "tdrawn")
		{
			return Super(App);
		}
		const Studio::FDocument Members = Studio::Parsed(R"([{"key": "text", "kind": "long", "label": "Tree"}, {"key": "many", "kind": "number", "label": "How many", "most": 10000000}])");
		Studio::FDocument Mine = Studio::FDocument::array();
		for (const char* const Name : {"tdrawn.tree", "tdrawn.kept", "tdrawn.deep", "tdrawn.wide", "tdrawn.long", "tdrawn.broken"})
		{
			Mine.push_back({{"type", Name}, {"label", "Whatever it is told"}, {"members", Members}, {"from_kept", std::string_view(Name) == "tdrawn.kept"}});
		}
		return Mine.dump();
	}

	STRATA_METHOD("_draw", Draw)
	std::string Draw_Implementation(FSuper Super, std::string_view Type, std::string_view Item, std::string_view Where)
	{
		const Studio::FDocument Said = Studio::Parsed(Item);
		const int Many = static_cast<int>(Studio::NumberOf(Said, "many"));
		if (Type == "tdrawn.deep")
		{
			return Deep(Many).dump();
		}
		if (Type == "tdrawn.wide")
		{
			return Wide(Many).dump();
		}
		if (Type == "tdrawn.long")
		{
			return Website::Node("p", {}, std::string(static_cast<size_t>(Many), 'x')).dump();
		}
		if (Type == "tdrawn.broken") // bytes that are no text, and a zero
		{
			return std::string("[\"p\",{},\"a\xff\xfe") + std::string(1, '\0') + "\"]";
		}
		return Type.starts_with("tdrawn.") ? Studio::TextOf(Said, "text") : Super(Type, Item, Where);
	}
};
STRATA_STATIC_APP(AppTdrawn, "tdrawn", "1.0", "website")
{
	App.Register<FDrawnPart>();
}

namespace
{
	FStrings WithApp()
	{
		return {"tdrawn"};
	}

	// What stands in the page's one piece.
	std::string PieceIn(const std::string& Html)
	{
		const size_t At = Html.find("<div class=\"item");
		const size_t From = Html.find('>', At) + 1;
		const size_t To = Html.find("</div></div></section>", From);
		return At == std::string::npos || To == std::string::npos ? Html : Html.substr(From, To - From);
	}
	std::string Piece(const FWebsiteWorld& World, const FJsonDoc& Says)
	{
		return PieceIn(World.Drawn(PageOf(FJsonDoc::array({Says}))));
	}
	std::string Tree(const FWebsiteWorld& World, const std::string& Said, const char* Type = "tdrawn.tree")
	{
		return Piece(World, {{"type", Type}, {"text", Said}});
	}
	constexpr const char* Failed = R"(<p class="brought-note">This piece could not be drawn. Visitors see nothing here.</p>)";

	void WrittenTests()
	{
		Run("website trees: every tag and attribute there is comes out as it was said", []
		{
			const FWebsiteWorld World(WithApp());
			const std::vector<std::pair<const char*, const char*>> Trees = {
				{R"(["div", {"class": "tdrawn-card button full"}, ["h2", "One"], ["h3", "Two"], ["h4", "Three"], ["p", "Some ", ["strong", "bold"], " and ", ["small", "small"], ["span", {"class": ""}, 12]]])", R"(<div class="tdrawn-card button full"><h2>One</h2><h3>Two</h3><h4>Three</h4><p>Some <strong>bold</strong> and <small>small</small><span class="">12</span></p></div>)"},
				{R"(["ul", ["li", "a"], ["li", ["ol", ["li", "b"]]]])", "<ul><li>a</li><li><ol><li>b</li></ol></li></ul>"},
				{R"(["nav", {"aria-label": "Pages"}, ["a", {"href": "/site/shop?page=2&by=price", "aria-current": true, "rel": "nofollow", "title": "On"}, "2"]])", R"(<nav aria-label="Pages"><a aria-current="true" href="/site/shop?page=2&amp;by=price" rel="nofollow" title="On">2</a></nav>)"},
				{R"(["figure", ["picture", {"of": "bike", "alt": "A \"bike\"", "class": "tdrawn-big", "itemprop": "image"}], ["figcaption", "Below"]])", ""},
				{R"(["table", ["thead", ["tr", ["th", "Size"]]], ["tbody", ["tr", ["td", "M"]]], ["tr", ["td", "L"]]])", "<table><thead><tr><th>Size</th></tr></thead><tbody><tr><td>M</td></tr></tbody><tr><td>L</td></tr></table>"},
				{R"(["dl", ["dt", "Weight"], ["dd", ["p", "9 kg"]]])", "<dl><dt>Weight</dt><dd><p>9 kg</p></dd></dl>"},
				{R"(["details", ["summary", "More"], ["p", "Here"]])", "<details><summary>More</summary><p>Here</p></details>"},
				{R"(["p", ["del", {"datetime": "2026-12-24"}, "120"], ["time", {"datetime": "2026-12-24T10:00:00Z"}, "today"], ["output", {"for": "tdrawn-a", "name": "sum", "hidden": true}, "3"]])", R"(<p><del datetime="2026-12-24">120</del><time datetime="2026-12-24T10:00:00Z">today</time><output for="tdrawn-a" hidden name="sum">3</output></p>)"},
				{R"(["form", {"autocomplete": "off"}, ["fieldset", {"disabled": true}, ["legend", "Size"], ["label", ["input", {"type": "radio", "name": "size", "value": "m", "checked": true, "required": true}], "M"]], ["input", {"type": "number", "name": "amount", "min": 1, "max": 99, "step": "any", "value": 2}], ["input", {"type": "email", "name": "mail", "maxlength": 100, "autocomplete": "email"}], ["button", {"type": "submit", "name": "go", "value": 1}, "Go"]])", R"(<form autocomplete="off"><fieldset disabled><legend>Size</legend><label><input checked name="size" required type="radio" value="m">M</label></fieldset><input max="99" min="1" name="amount" step="any" type="number" value="2"><input autocomplete="email" maxlength="100" name="mail" type="email"><button name="go" type="submit" value="1">Go</button></form>)"},
				{R"(["form", ["select", {"name": "by"}, ["option", {"value": "", "selected": true}, "Any"], ["option", {"disabled": true}, "None"]], ["textarea", {"name": "words", "maxlength": 500}, "a <b>"]])", R"(<form><select name="by"><option selected value="">Any</option><option disabled>None</option></select><textarea maxlength="500" name="words">a &lt;b&gt;</textarea></form>)"},
				{R"(["div", {"itemscope": true, "itemtype": "https://schema.org/Product", "id": "tdrawn-1", "role": "group"}, ["span", {"itemprop": "name"}, "Bike"], ["div", {"itemscope": true, "itemtype": "https://schema.org/Offer"}]])", R"(<div id="tdrawn-1" itemscope itemtype="https://schema.org/Product" role="group"><span itemprop="name">Bike</span><div itemscope itemtype="https://schema.org/Offer"></div></div>)"},
				{R"(["div", ["swatch", {"colours": ["#1f5c4a"]}], ["swatch", {"colours": ["#1f5c4a", "#f2b441"], "label": "Green & gold"}]])", R"(<div><svg class="swatch" viewBox="0 0 24 24" aria-hidden="true"><path d="M0 0h24v24H0z" fill="#1f5c4a"/></svg><svg class="swatch" viewBox="0 0 24 24" role="img" aria-label="Green &amp; gold"><path d="M0 0h24v24H0z" fill="#1f5c4a"/><path d="M24 0v24H0z" fill="#f2b441"/></svg></div>)"},
				{R"("Only words")", "Only words"},
			};
			for (const auto& [Said, Written] : Trees)
			{
				const std::string Out = Tree(World, Said);
				if (std::string_view(Written).empty()) // the picture, whose address has the colours of the look
				{
					CHECK(Out.starts_with(R"(<figure><img class="tdrawn-big" itemprop="image" src="/site/assets/art/)") && Out.ends_with(R"(/bike.svg" alt="A &quot;bike&quot;" loading="lazy"><figcaption>Below</figcaption></figure>)"));
					continue;
				}
				CHECK_EQ(Out, std::string(Written));
			}
		});

		Run("website trees: the marks for the script are those of the app itself, and a form to it has all it needs", []
		{
			const FWebsiteWorld World(WithApp());
			CHECK_EQ(Tree(World, R"(["div", {"data-anew": true, "id": "tdrawn-list"}, ["span", {"data-counts": "tdrawn", "hidden": true}]])"), std::string(R"(<div data-anew id="tdrawn-list"><span data-counts="tdrawn" hidden></span></div>)"));
			CHECK_EQ(Tree(World, R"(["div", {"data-kept": "tdrawn"}, "empty"])", "tdrawn.kept"), std::string(R"(<div data-kept="tdrawn" data-type="tdrawn.kept" data-language="">empty</div>)"));
			CHECK_EQ(Tree(World, R"(["form", {"data-adds": "tdrawn"}, ["button", "Add"]])"), std::string(R"(<form data-adds="tdrawn"><button>Add</button></form>)"));
			CHECK_EQ(Tree(World, R"(["form", {"data-sets": "tdrawn"}])"), std::string(R"(<form data-sets="tdrawn"></form>)"));
			CHECK_EQ(Tree(World, R"(["form", {"data-to": "tdrawn.order", "data-with": "tdrawn"}, ["input", {"name": "person"}]])"), std::string(R"(<form data-to="tdrawn.order" data-failed="This could not be sent. Try again in a while, please." method="post" data-with="tdrawn"><input name="person"><label class="unseen" aria-hidden="true">Website<input name="website" tabindex="-1" autocomplete="off"></label><p class="problem" role="alert" hidden></p></form>)"));
			// Another app's list or method, a kind no browser may have drawn, and what is on no form.
			for (const char* const Said : {R"(["div", {"data-kept": "tdrawn"}])", R"(["div", {"data-counts": "sale"}])", R"(["div", {"data-counts": ""}])", R"(["div", {"data-adds": "tdrawn"}])", R"(["div", {"data-to": "tdrawn.order"}])", R"(["div", {"data-anew": "yes"}])", R"(["div", {"data-anew": false}])", R"(["div", {"data-form": "f1"}])", R"(["div", {"data-window": "age"}])", R"(["div", {"data-large": true}])", R"(["div", {"data-type": "x"}])"})
			{
				CHECK_EQ(Tree(World, Said), std::string("<div></div>"));
			}
			for (const char* const Said : {R"(["form", {"data-to": "sale.order"}])", R"(["form", {"data-to": "tdrawn"}])", R"(["form", {"data-to": "tdrawn."}])", R"(["form", {"data-to": "tdrawn.order", "data-with": "sale"}])", R"(["form", {"data-adds": "sale"}])"})
			{
				const std::string Out = Tree(World, Said);
				CHECK(!Has(Out, "sale") && !Has(Out, "data-to=\"tdrawn\"") && !Has(Out, "data-to=\"tdrawn.\""));
			}
		});
	}

	void AttackTests()
	{
		Run("website trees: no script, style, event or strange address gets onto a page, however it is said", []
		{
			const FWebsiteWorld World(WithApp());
			for (const char* const Said : {R"(["script", "x"])", R"(["style", "p{}"])", R"(["iframe", {"src": "/site"}])", R"(["object"])", R"(["embed"])", R"(["svg", ["script", "x"]])", R"(["img", {"src": "x", "onerror": "x"}])", R"(["link", {"href": "/x"}])", R"(["meta"])", R"(["base", {"href": "/"}])", R"(["template"])", R"(["noscript", "x"])", R"(["html"])", R"(["body"])", R"(["SCRIPT"])", R"(["div onclick=x"])", R"(["div><script"])", R"(["h1", "x"])", R"(["math"])", R"(["video"])", R"([""])", R"([])", R"({})", "null", "true", "1.5", R"([["div"]])", R"([5])"})
			{
				CHECK_EQ(Tree(World, Said), std::string(R"(<p class="brought-note">This piece has nothing to show yet. Visitors see nothing here.</p>)"));
			}
			for (const char* const Name : {"onclick", "onmouseover", "OnClick", "style", "src", "srcdoc", "action", "formaction", "method", "target", "ping", "download", "xlink:href", "is", "slot", "contenteditable", "tabindex", "accesskey", "autofocus", "popover", "nonce", "xmlns", "a b", "x><script", "", "aria-Label", "aria-x=\\\" onclick", "data-x", "CLASS"})
			{
				CHECK_EQ(Tree(World, std::string(R"(["div", {")") + Name + R"(": "x"}, "in"])"), std::string("<div>in</div>"));
			}
			for (const char* const Link : {"javascript:alert(1)", "JavaScript:alert(1)", " javascript:alert(1)", "java\\nscript:alert(1)", "\\u0001javascript:alert(1)", "data:text/html,x", "vbscript:x", "//evil.example", "/\\\\evil.example", R"(\\\\evil.example)", "file:///etc", "blob:x", "ftp://x"})
			{
				CHECK_EQ(Tree(World, std::string(R"(["a", {"href": ")") + Link + R"("}, "in"])"), std::string("<a>in</a>"));
			}
			const std::string Script = R"(["p", "<script>alert(1)</script>", " & \"quotes\" '"])";
			const std::string Leaving = R"(["p", {"title": "\"><script>x</script>", "aria-label": "\" onclick=\"x"}])";
			CHECK_EQ(Tree(World, Script), std::string("<p>&lt;script&gt;alert(1)&lt;/script&gt; &amp; &quot;quotes&quot; &#39;</p>"));
			CHECK_EQ(Tree(World, Leaving), std::string(R"(<p aria-label="&quot; onclick=&quot;x" title="&quot;&gt;&lt;script&gt;x&lt;/script&gt;"></p>)"));
		});

		Run("website trees: an attribute stands only where it can, with what it can say", []
		{
			const FWebsiteWorld World(WithApp());
			for (const char* const Said : {R"("class": "item")", R"("class": "tdrawn-a slides")", R"("class": "tdrawn-")", R"("class": "tdrawn-A")", R"("class": "sale-x")", R"("class": 5)", R"("class": ["tdrawn-a"])", R"("id": "s1")", R"("id": "tdrawn")", R"("id": "tdrawn-a b")", R"("href": "/site")", R"("name": "x")", R"("value": "x")", R"("type": "text")", R"("hidden": "x")", R"("hidden": false)", R"("role": "a b")", R"("role": "Status")", R"("itemtype": "https://example.com/Product")", R"("itemprop": "a b")", R"("datetime": "2026-12-24")", R"("title": null)", R"("title": 1.5)", R"("title": {})"})
			{
				CHECK_EQ(Tree(World, std::string(R"(["div", {)") + Said + "}]"), std::string("<div></div>"));
			}
			for (const char* const Said : {R"("type": "file")", R"("type": "password")", R"("type": "image")", R"("type": "submi")", R"("name": "website")", R"("name": "a b")", R"("min": "x")", R"("max": "")", R"("step": "-")", R"("autocomplete": "cc-number")", R"("autocomplete": "current-password")", R"("required": 1)", R"("form": "f1")", R"("list": "x")", R"("pattern": "(a+)+$")"})
			{
				CHECK_EQ(Tree(World, std::string(R"(["input", {)") + Said + "}]"), std::string("<input>"));
			}
			CHECK_EQ(Tree(World, R"(["button", {"type": "reset"}])"), std::string("<button></button>"));
			CHECK_EQ(Tree(World, R"(["a", {"href": "/site", "rel": "opener"}])"), std::string("<a href=\"/site\"></a>"));
			CHECK_EQ(Tree(World, R"(["div", ["p", {"id": "tdrawn-a"}], ["p", {"id": "tdrawn-a"}]])"), std::string("<div><p id=\"tdrawn-a\"></p><p></p></div>")); // an id is there once
			for (const char* const Said : {R"("colours": ["red"])", R"("colours": ["#1f5c4a", "url(x) "])", R"("colours": [])", R"("colours": ["#1f5c4a", "#1f5c4a", "#1f5c4a"])", R"("colours": "#1f5c4a")", R"("label": "x")"})
			{
				CHECK_EQ(Tree(World, std::string(R"(["p", ["swatch", {)") + Said + "}]]"), std::string("<p></p>"));
			}
			for (const char* const Said : {"", "nothing", "/x.png", "https://example.com/x.png", "/site/assets/picture/../../x", "/site/assets/picture/0123", "/site/assets/picture/0123456789ABCDEF0123456789abcdef", "/site/assets/site.js"})
			{
				CHECK_EQ(Tree(World, std::string(R"(["p", ["picture", {"of": ")") + Said + R"("}]])"), std::string("<p></p>"));
			}
			CHECK_EQ(Tree(World, R"(["p", ["picture", {"of": "/site/assets/picture/0123456789abcdef0123456789abcdef", "onerror": "x"}]])"), std::string(R"(<p><img src="/site/assets/picture/0123456789abcdef0123456789abcdef" alt="" loading="lazy"></p>)"));
		});

		Run("website trees: what stands where it cannot is left out with all that is in it, and the rest stays", []
		{
			const FWebsiteWorld World(WithApp());
			const std::vector<std::pair<const char*, const char*>> Trees = {
				{R"(["p", ["div", "x"], "y"])", "<p>y</p>"},
				{R"(["ul", "x", ["p", "x"], ["li", "y"]])", "<ul><li>y</li></ul>"},
				{R"(["div", ["li", "x"], ["tr"], ["td"], ["option"], ["legend"], ["summary"], ["dt"], ["figcaption"], "y"])", "<div>y</div>"},
				{R"(["table", ["td", "x"], "x", ["tr", ["p", "x"], ["td", "y"]]])", "<table><tr><td>y</td></tr></table>"},
				{R"(["a", {"href": "/site"}, ["a", "x"], ["span", ["button", "x"], ["input"], ["select"], ["textarea"]], ["div", ["details"], "y"]])", R"(<a href="/site"><span></span><div>y</div></a>)"},
				{R"(["p", ["a", ["div", "x"], "y"]])", "<p><a>y</a></p>"}, // a link holds what its own place could
				{R"(["button", ["a", "x"], ["button", "x"], ["div", "x"], ["strong", "y"]])", "<button><strong>y</strong></button>"},
				{R"(["form", ["div", ["form", "x"], "y"]])", "<form><div>y</div></form>"},
				{R"(["label", ["span", ["label", "x"], "y"]])", "<label><span>y</span></label>"},
				{R"(["select", "x", ["div"], ["option", ["strong", "x"], "y"]])", "<select><option>y</option></select>"},
				{R"(["textarea", ["p", "x"], ["picture", {"of": "bike"}], "</textarea>y"])", "<textarea>&lt;/textarea&gt;y</textarea>"},
				{R"(["div", ["input", {"name": "a"}, "x", ["script", "x"]], "y"])", "<div><input name=\"a\">y</div>"},
				{R"(["div", null, 1.5, true, {"class": "x"}, ["p", {}, {}], "y"])", "<div><p></p>y</div>"},
			};
			for (const auto& [Said, Written] : Trees)
			{
				CHECK_EQ(Tree(World, Said), std::string(Written));
			}
		});
	}

	void LimitTests()
	{
		Run("website trees: one that is too deep, too large or no text is not drawn at all, and the page stands without it", []
		{
			const FWebsiteWorld World(WithApp());
			const auto Made = [&](const char* Type, int Many)
			{ return Piece(World, {{"type", Type}, {"many", Many}}); };
			CHECK(Has(Made("tdrawn.deep", Website::DeepestTree), ">deep down<"));
			CHECK_EQ(Made("tdrawn.deep", Website::DeepestTree + 1), std::string(Failed));
			CHECK_EQ(Made("tdrawn.deep", 200), std::string(Failed));
			CHECK(Has(Made("tdrawn.wide", Website::MostNodes), "<div>xxx"));
			CHECK_EQ(Made("tdrawn.wide", Website::MostNodes + 1), std::string(Failed));
			const int Room = static_cast<int>(Website::LongestDrawn - std::string("<p></p>").size());
			CHECK_EQ(Made("tdrawn.long", Room).size(), Website::LongestDrawn);
			CHECK_EQ(Made("tdrawn.long", Room + 1), std::string(Failed));
			CHECK_EQ(Made("tdrawn.long", 5000000), std::string(Failed));
			// Each of these is short enough, and all of them together are too long for a page: its editor sees them, and cannot publish it.
			FJsonDoc Pieces = FJsonDoc::array();
			for (int Nth = 0; Nth < 11; ++Nth)
			{
				Pieces.push_back({{"type", "tdrawn.long"}, {"many", 490000}});
			}
			CHECK(World.Drawn(PageOf(Pieces)).size() > Website::LongestPage);
			CHECK_EQ(Keep(World.Writer, World.Home, PageOf(Pieces)).Error(), std::string());
			CHECK(Has(Publish(World.Writer, World.Home, "", 0).Error(), "This page gets too long to be shown."));
			CHECK_EQ(Made("tdrawn.broken", 1), std::string(Failed));
			for (const char* const Said : {"{", "[\"p\"", "<p>x</p>", "[\"p\"] x", R"(["p", "\ud800"])"})
			{
				CHECK_EQ(Tree(World, Said), std::string(Failed));
			}
			// Visitors read nothing of it, and all else that stands there.
			World.Release(World.Home, PageOf(ParseJson(R"([{"type": "tdrawn.deep", "many": 16}, {"type": "title", "text": [{"t": "Good morning"}]}])")), 0);
			const std::string Page = Visit("/site").Body;
			CHECK(Has(Page, "rows-1\"></div>") && Has(Page, "Good morning") && !Has(Page, "brought-note") && !Has(Page, "deep down"));
		});
	}

	void AppsWebsiteDrawnTestsEach()
	{
		WrittenTests();
		AttackTests();
		LimitTests();
	}
} // namespace

extern const FArea AppsWebsiteDrawnTests;
constinit const FArea AppsWebsiteDrawnTests("website trees", {&AppTdrawn}, AppsWebsiteDrawnTestsEach);
