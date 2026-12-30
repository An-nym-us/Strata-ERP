// Buttons, signs and links on the website's pages: buttons beside each other, a sign that stands alone, a sign for each line of a
// list, links to where the owner is elsewhere and buttons for sharing as names, signs or both; and the signs the editor is given.
#include "WebsiteWorld.h"
#include "Harness.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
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
	// What is written in the one piece of a page, each sign in it as "{its name}" and one that is no sign of ours as "{mark}".
	class FPieceWorld : public FWebsiteWorld
	{
	public:
		FPieceWorld()
		{
			Release(Home, GoodContent(), 0);
			const FJsonDoc Kit = AskAs(Writer, "GET", "/api/website/kit").Body;
			for (const auto& [Name, Line] : Kit.at("icon_lines").items())
			{
				Names["d=\"" + Line.get<std::string>() + "\""] = Name;
			}
		}

		FPieceWorld(const FPieceWorld&) = delete;
		FPieceWorld& operator=(const FPieceWorld&) = delete;
		FPieceWorld(FPieceWorld&&) = delete;
		FPieceWorld& operator=(FPieceWorld&&) = delete;
		~FPieceWorld() = default;

		// For visitors, past every check: what stands in the database may be older than the lists of today.
		[[nodiscard]] std::string Visited(const char* Says) const
		{
			return InPiece(Shown(*this, PageOf(FJsonDoc::array({ParseJson(Says)})).dump()));
		}
		// For the editor.
		[[nodiscard]] std::string Edited(const char* Says) const
		{
			return InPiece(Drawn(PageOf(FJsonDoc::array({ParseJson(Says)}))));
		}

	private:
		[[nodiscard]] std::string InPiece(const std::string& Html) const
		{
			const size_t From = Html.find('>', Html.find(R"(<div class="item )")) + 1;
			std::string Out = Html.substr(From, Html.find("</div></div></section>", From) - From);
			for (size_t At = Out.find("<svg "); At != std::string::npos; At = Out.find("<svg ", At + 1))
			{
				const size_t End = Out.find("</svg>", At) + 6;
				const std::string Svg = Out.substr(At, End - At);
				CHECK(Has(Svg, "aria-hidden=\"true\"")); // nobody is read a sign
				std::string Said = "{mark}";
				for (const auto& [Line, Name] : Names)
				{
					Said = Has(Svg, Line) ? "{" + Name + "}" : Said;
				}
				Out.replace(At, End - At, Said);
			}
			return Out;
		}

		std::map<std::string, std::string> Names{}; // of the signs, by what is written of each in a page
	};
	using FCases = std::vector<std::pair<const char*, std::string>>;

	void ButtonTests()
	{
		Run("website signs: a button that says nothing new is as before, and its size, width, sign and tab are said only when they are chosen", []
		{
			const FPieceWorld World;
			const std::string Note = R"(<span class="unseen"> (opens in a new tab)</span>)";
			for (const auto& [Says, Html] : FCases{
					 {R"({"type": "button", "label": "Go", "to": "/a"})", R"(<a class="button full align-left" href="/a">Go</a>)"},
					 {R"({"type": "button", "label": "Go", "size": "usual", "wide": false, "icon": "", "icon_after": true, "new_tab": false, "list": []})", R"(<a class="button full align-left">Go</a>)"},
					 {R"({"type": "button", "label": "Go", "size": "small"})", R"(<a class="button full align-left button-small">Go</a>)"},
					 {R"({"type": "button", "label": "Go", "size": "large", "wide": true, "align": "right"})", R"(<a class="button full align-right button-large button-wide">Go</a>)"},
					 {R"({"type": "button", "label": "Go", "size": "\"><b"})", R"(<a class="button full align-left">Go</a>)"},
					 {R"({"type": "button", "label": "<b>", "icon": "star"})", R"(<a class="button full align-left with-icon">{star}&lt;b&gt;</a>)"},
					 {R"({"type": "button", "label": "Go", "icon": "star", "icon_after": true})", R"(<a class="button full align-left with-icon">Go{star}</a>)"},
					 {R"({"type": "button", "label": "Go", "icon": "dragon"})", R"(<a class="button full align-left">Go</a>)"},
					 {R"({"type": "button", "label": "Go", "to": "https://example.com/", "new_tab": true})", R"(<a class="button full align-left" href="https://example.com/" target="_blank" rel="noopener">Go)" + Note + "</a>"},
					 {R"({"type": "button", "label": "Go", "icon": "star", "to": "/a", "new_tab": true})", R"(<a class="button full align-left with-icon" href="/a" target="_blank" rel="noopener">{star}Go)" + Note + "</a>"},
					 {R"({"type": "button", "label": "Go", "to": "tel:123", "new_tab": true})", R"(<a class="button full align-left" href="tel:123">Go</a>)"},
					 {R"({"type": "button", "label": "Go", "to": "javascript:x", "new_tab": true})", R"(<a class="button full align-left">Go</a>)"},
				 })
			{
				CHECK_EQ(World.Visited(Says), Html);
			}
			CHECK_EQ(World.Edited(R"({"type": "button", "label": "Go"})"), std::string(R"(<a class="button full align-left" data-label="label">Go</a>)"));
			// The words are typed in an element of their own where a sign shares the link with them.
			CHECK_EQ(World.Edited(R"({"type": "button", "label": "Go", "icon": "star"})"), std::string(R"(<a class="button full align-left with-icon">{star}<typed-words data-label="label">Go</typed-words></a>)"));
		});

		Run("website signs: buttons beside a button share its size, width and side, and one without words is only there to be written", []
		{
			const FPieceWorld World;
			for (const auto& [Says, Html] : FCases{
					 {R"({"type": "button", "label": "Go", "to": "/a", "list": [{"label": "More", "to": "/b", "style": "line"}]})", R"(<div class="buttons align-left"><a class="button full" href="/a">Go</a><a class="button line" href="/b">More</a></div>)"},
					 {R"({"type": "button", "label": "Go", "size": "large", "wide": true, "align": "middle", "list": [{"label": "More", "icon": "heart", "icon_after": true, "to": "/b", "new_tab": true}]})", R"(<div class="buttons align-middle"><a class="button full button-large button-wide">Go</a><a class="button full button-large button-wide with-icon" href="/b" target="_blank" rel="noopener">More{heart}<span class="unseen"> (opens in a new tab)</span></a></div>)"},
					 {R"({"type": "button", "label": "Go", "list": [{"label": ""}, {"label": "More", "to": "javascript:x"}]})", R"(<div class="buttons align-left"><a class="button full">Go</a><a class="button full">More</a></div>)"},
					 {R"({"type": "button", "label": "Go", "list": [{"label": ""}, {"to": "/b"}, 5]})", R"(<a class="button full align-left">Go</a>)"},
				 })
			{
				CHECK_EQ(World.Visited(Says), Html);
			}
			CHECK_EQ(World.Edited(R"({"type": "button", "label": "Go", "list": [{"label": ""}, {"label": "More", "icon": "heart"}]})"),
			         std::string(R"(<div class="buttons align-left"><a class="button full" data-label="label">Go</a><a class="button full" data-line="list.0" data-label="list.0.label"></a>)"
			                     R"(<a class="button full with-icon" data-line="list.1">{heart}<typed-words data-label="list.1.label">More</typed-words></a></div>)"));
		});
	} // namespace

	void SignTests()
	{
		Run("website signs: a sign that stands alone says its size, its colour, what is behind it and where it leads, and an unknown one is not drawn", []
		{
			const FPieceWorld World;
			for (const auto& [Says, Html] : FCases{
					 {R"({"type": "icon", "icon": "star"})", R"(<span class="sign-alone in-main align-left">{star}</span>)"},
					 {R"({"type": "icon", "icon": "star", "size": "mid", "colour": "main", "ground": "none", "shape": "rounded"})", R"(<span class="sign-alone in-main align-left">{star}</span>)"},
					 {R"({"type": "icon", "icon": "bell", "size": "small", "colour": "ink", "align": "middle"})", R"(<span class="sign-alone sign-small align-middle">{bell}</span>)"},
					 {R"({"type": "icon", "icon": "bell", "size": "big", "colour": "spark", "ground": "soft", "alt": "<b>"})", R"(<span class="sign-alone sign-big sign-soft sign-round in-spark align-left">{bell}<span class="unseen">&lt;b&gt;</span></span>)"},
					 {R"({"type": "icon", "icon": "bell", "size": "huge", "colour": "second", "ground": "line", "shape": "plain"})", R"(<span class="sign-alone sign-huge sign-line sign-plain in-second align-left">{bell}</span>)"},
					 {R"({"type": "icon", "icon": "star", "ground": "full", "shape": "rounded", "align": "right", "to": "/a", "alt": "Our best"})", R"(<a class="sign-alone sign-full sign-rounded in-main align-right" href="/a">{star}<span class="unseen">Our best</span></a>)"},
					 {R"({"type": "icon", "icon": "star", "to": "/a", "alt": "Our best", "new_tab": true})", R"(<a class="sign-alone in-main align-left" href="/a" target="_blank" rel="noopener">{star}<span class="unseen">Our best</span><span class="unseen"> (opens in a new tab)</span></a>)"},
					 {R"({"type": "icon", "icon": "star", "to": "javascript:x", "new_tab": true})", R"(<span class="sign-alone in-main align-left">{star}</span>)"},
					 {R"({"type": "icon"})", ""},
					 {R"({"type": "icon", "icon": "dragon", "to": "/a", "alt": "A dragon"})", ""},
				 })
			{
				CHECK_EQ(World.Visited(Says), Html);
			}
		});

		Run("website signs: the sign of a line stands before that of its list, and that before a tick, in a price as well", []
		{
			const FPieceWorld World;
			CHECK_EQ(World.Visited(R"({"type": "ticks", "list": [{"title": "a", "icon": "heart"}, {"title": "b"}, {"title": "c", "icon": "dragon"}]})"),
			         std::string(R"(<ul class="ticks"><li>{heart}<span>a</span></li><li>{tick}<span>b</span></li><li>{tick}<span>c</span></li></ul>)"));
			CHECK_EQ(World.Visited(R"({"type": "ticks", "icon": "star", "list": [{"title": "a", "icon": "heart"}, {"title": "b"}]})"),
			         std::string(R"(<ul class="ticks"><li>{heart}<span>a</span></li><li>{star}<span>b</span></li></ul>)"));
			CHECK(Has(World.Visited(R"({"type": "price", "list": [{"title": "a", "icon": "heart"}, {"title": "b"}]})"), "<li>{heart}<span>a</span></li><li>{tick}<span>b</span></li>"));
		});

		Run("website signs: an editor is given each sign with the line it is drawn with, and nobody else is", []
		{
			const FWebsiteWorld World;
			CHECK_EQ(AskAs(World.Reader, "GET", "/api/website/kit").Status, 403);
			const FJsonDoc Kit = AskAs(World.Writer, "GET", "/api/website/kit").Body;
			CHECK(Kit.at("icons").size() >= 150);
			CHECK_EQ(Kit.at("icon_lines").size(), Kit.at("icons").size());
			for (const FJsonDoc& Name : Kit.at("icons"))
			{
				const auto Line = Kit.at("icon_lines").find(Name.get<std::string>());
				CHECK(Line != Kit.at("icon_lines").end() && Has(Visit("/site/assets/icon/" + Name.get<std::string>() + ".svg").Body, "d=\"" + Line->get<std::string>() + "\""));
			}
		});
	}

	void SocialTests()
	{
		Run("website signs: links to where the owner is elsewhere are names as before, or signs with the names read out, or both", []
		{
			const FPieceWorld World;
			for (const auto& [Says, Html] : FCases{
					 {R"({"type": "social", "list": [{"site": "Mastodon", "to": "https://example.com/@a", "title": "Ours"}, {"site": "X"}]})", R"(<ul class="social align-left"><li><a href="https://example.com/@a" rel="me">Mastodon</a></li><li><a rel="me">X</a></li></ul>)"},
					 {R"({"type": "social", "looks": "signs", "align": "right", "list": [{"site": "Xing", "to": "https://example.com/"}]})", R"(<ul class="social align-right social-signs"><li><a href="https://example.com/" rel="me">{mark}<span class="unseen">Xing</span></a></li></ul>)"},
					 {R"({"type": "social", "looks": "both", "new_tab": true, "list": [{"site": "Xing", "to": "https://example.com/"}, {"site": "X", "to": "mailto:a@example.com"}]})", R"(<ul class="social align-left social-both"><li><a href="https://example.com/" target="_blank" rel="me noopener">{mark}<span>Xing</span><span class="unseen"> (opens in a new tab)</span></a></li><li><a href="mailto:a@example.com" rel="me">{mark}<span>X</span></a></li></ul>)"},
				 })
			{
				CHECK_EQ(World.Visited(Says), Html);
			}
		});

		Run("website signs: another place is called what its line says, or by its address, and is not drawn where neither says it", []
		{
			const FPieceWorld World;
			const auto Called = [&](const std::string& Line)
			{
				const std::string Html = World.Visited((R"({"type": "social", "looks": "both", "list": [{"site": "Other", )" + Line + "}]}").c_str());
				const std::string Start = "{globe}<span>";
				const size_t From = Html.find(Start);
				return From == std::string::npos ? Html : Html.substr(From + Start.size(), Html.find("</span>", From) - From - Start.size());
			};
			const std::string Nothing = R"(<ul class="social align-left social-both"></ul>)";
			for (const auto& [Line, Name] : std::vector<std::pair<std::string, std::string>>{
					 {R"("to": "https://example.com/@a", "title": "Our <corner>")", "Our &lt;corner&gt;"},
					 {R"("title": "Soon")", "Soon"},
					 {R"("to": "https://www.example.com/@a?b#c")", "example.com"},
					 {R"("to": "http://example.com:8080?a")", "example.com:8080"},
					 {R"("to": "https://example.com#a/b")", "example.com"},
					 {R"("to": "https://good.example@bad.example/x")", "bad.example"},
					 {R"("to": "https://wwwhere.example/")", "wwwhere.example"},
					 {R"("to": "mailto:a@example.com?subject=b")", "a@example.com"},
					 {R"("to": "tel:+123")", "+123"},
					 {R"("to": "/site/more?u=http://b.example/")", "/site/more"},
					 {R"("to": "")", Nothing},
					 {R"("to": "javascript:x")", Nothing},
				 })
			{
				CHECK_EQ(Called(Line), Name);
			}
			// The editor gets each line, or it would not know which one is which.
			CHECK_EQ(World.Edited(R"({"type": "social", "list": [{"site": "Other"}, {"site": "Other", "title": "Ours"}, {"site": "X", "title": "Not said"}]})"),
			         std::string(R"(<ul class="social align-left"><li data-line="list.0"><a rel="me">Other</a></li><li data-line="list.1"><a rel="me"><typed-words data-label="list.1.title">Ours</typed-words></a></li><li data-line="list.2"><a rel="me">X</a></li></ul>)"));
			// Words that are only read out are not typed on the page.
			CHECK_EQ(World.Edited(R"({"type": "social", "looks": "signs", "list": [{"site": "Other", "title": "Ours"}]})"),
			         std::string(R"(<ul class="social align-left social-signs"><li data-line="list.0"><a rel="me">{globe}<span class="unseen">Ours</span></a></li></ul>)"));
		});

		Run("website signs: every place there is has a sign of its own, and the globe stands for the others alone", []
		{
			const FPieceWorld World;
			std::map<std::string, std::string> Seen;
			for (const char* const Place : {"Facebook", "Instagram", "LinkedIn", "Mastodon", "Pinterest", "TikTok", "WhatsApp", "X", "YouTube", "Bluesky", "Discord", "GitHub", "Reddit", "Snapchat", "Telegram", "Threads", "Vimeo", "Xing"})
			{
				const std::string Html = World.Drawn(PageOf(FJsonDoc::array({{{"type", "social"}, {"looks", "signs"}, {"list", FJsonDoc::array({{{"site", Place}}})}}})));
				const size_t From = Html.find(" d=\"", Html.find("social-signs"));
				const std::string Line = Html.substr(From, Html.find("/>", From) - From);
				CHECK_EQ(Seen.contains(Line) ? Seen.at(Line) : std::string(), std::string());
				Seen[Line] = Place;
				CHECK_EQ(World.Edited((R"({"type": "social", "looks": "signs", "list": [{"site": ")" + std::string(Place) + "\"}]}").c_str()), R"(<ul class="social align-left social-signs"><li data-line="list.0"><a rel="me">{mark}<span class="unseen">)" + std::string(Place) + "</span></a></li></ul>");
			}
			// Some are drawn along their line and some are filled.
			CHECK(Has(World.Drawn(PageOf(ParseJson(R"([{"type": "social", "looks": "signs", "list": [{"site": "Facebook"}]}])"))), R"(height="24" fill="currentColor" aria-hidden="true"><path d="M14 21)"));
			CHECK(Has(World.Drawn(PageOf(ParseJson(R"([{"type": "social", "looks": "signs", "list": [{"site": "TikTok"}]}])"))), R"(height="24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M14 3)"));
		});

		Run("website signs: only the arrow is turned round where one reads from the right", []
		{
			const FPieceWorld World;
			CHECK(Has(World.Drawn(PageOf(ParseJson(R"([{"type": "icon", "icon": "arrow"}])"))), R"(<svg class="icon ahead" viewBox)"));
			CHECK(Has(World.Drawn(PageOf(ParseJson(R"([{"type": "icon", "icon": "truck"}])"))), R"(<svg class="icon" viewBox)"));
			CHECK(Has(Visit("/site/assets/site.css").Body, "\n[dir=rtl] .ahead{scale:-1 1}\n"));
		});

		Run("website signs: buttons for sharing show our link, our letter and the signs of the places", []
		{
			const FPieceWorld World;
			const std::string Start = R"(<li><button type="button" data-share=")";
			CHECK_EQ(World.Visited(R"({"type": "share", "looks": "signs", "list": [{"way": "copy"}, {"way": "email"}, {"way": "WhatsApp"}]})"),
			         R"(<ul class="social align-left social-signs" data-copied="Copied">)" + Start + R"(copy">{link}<span class="unseen">Copy the link</span></button></li>)" + Start + R"(email">{mail}<span class="unseen">E-mail</span></button></li>)" + Start + R"(WhatsApp">{mark}<span class="unseen">WhatsApp</span></button></li></ul>)");
			CHECK_EQ(World.Visited(R"({"type": "share", "looks": "both", "list": [{"way": "copy"}]})"), R"(<ul class="social align-left social-both" data-copied="Copied">)" + Start + R"(copy">{link}<span>Copy the link</span></button></li></ul>)");
			CHECK_EQ(World.Visited(R"({"type": "share", "looks": "loud", "list": [{"way": "copy"}]})"), R"(<ul class="social align-left" data-copied="Copied">)" + Start + R"(copy">Copy the link</button></li></ul>)");
		});
	}

	void NarrowTests()
	{
		Run("website signs: a sign is never wider than its place, and neither is the name in a link to elsewhere", []
		{
			const FWebsiteWorld World;
			const std::string Styles = Visit("/site/assets/site.css").Body;
			for (const char* const Rule : {"flex:none;max-width:100%;align-self:flex-start;", "{padding:min(calc(var(--side)*.4),22%)}", "\n.sign-alone .icon{width:var(--side);max-width:100%;height:auto;aspect-ratio:1}\n", "\n.social :is(a,button)>span:not(.unseen){min-width:0;overflow-wrap:anywhere}\n"})
			{
				CHECK_EQ(Drawn(Styles, Rule), std::string(Rule));
			}
		});
	}

	void AppsWebsiteSignTestsEach()
	{
		ButtonTests();
		SignTests();
		SocialTests();
		NarrowTests();
	}
} // namespace

extern const FArea AppsWebsiteSignTests;
constinit const FArea AppsWebsiteSignTests("website signs", {}, AppsWebsiteSignTestsEach);
