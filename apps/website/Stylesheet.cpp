// The stylesheets of the website (Stylesheet.h). A theme is a set of names for colours and letters; every place on the grid is
// a class, since a page carries no styles of its own (its Content-Security-Policy lets none in).
#include "Stylesheet.h"
#include "Content.h"
#include "Pieces.h"
#include "Strata/Sdk.h"
#include "StylesheetControls.h"
#include "StylesheetGrounds.h"
#include "StylesheetPictures.h"
#include "StylesheetPieces.h"
#include "StylesheetSections.h"
#include "StylesheetWords.h"
#include "website/Theme.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
	// What a theme gives every piece; the mixtures are those the drawings use. `strong`: what stands out on the page.
	constexpr std::string_view ThemePattern = ":root{--main:[main];--second:[second];--spark:[spark];--ground:[ground];--ink:[ink];--on-main:[on main];--on-spark:[on spark];--soft:[second 22 ground];--card:[ground 92 ink];--card-soft:[second 40 ground];--strong:[main];--head:[heading];--text:[text];--round:[corner]px;--usual-room:[room]px;";

	// Its dark sections: nearly the colour of its words, or, where the page is dark itself, darker than that. `marked`: marked words are
	// underlined broadly with the bright colour, on which pale ones cannot be read. Where words are pale, as everywhere on a dark page, it
	// stands behind them whole, and they are written as words on it are. On the bright colour itself the page's own stands behind them.
	constexpr std::string_view OnLight = "--dark:[ink 92 main];--on-dark:[ground];--behind-art:[ink 75 main]}\n";
	constexpr std::string_view OnDark = "--dark:[ground 45 black];--on-dark:[ink];--behind-art:[ground 45 black];--marked:var(--spark);--on-marked:var(--on-spark)}\n";

	// The grounds a section can stand on without a picture, and the names a theme has for each and for the words on it.
	struct FGroundNames
	{
		std::string_view Ground, Colour, Words;
	};
	constexpr auto Grounds = std::to_array<FGroundNames>({{.Ground = "ground", .Colour = "--ground:", .Words = "--ink:"}, {.Ground = "soft", .Colour = "--soft:", .Words = "--ink:"}, {.Ground = "main", .Colour = "--main:", .Words = "--on-main:"}, {.Ground = "spark", .Colour = "--spark:", .Words = "--on-spark:"}, {.Ground = "dark", .Colour = "--dark:", .Words = "--on-dark:"}});

	// Everything words of a page stand on, and which names a theme has for its colour and for that of the words on it; one is said as it
	// is. A later one goes before an earlier one of the same weight, as the rules do that paint a card in a box (BoxStyles). There
	// `--here` is the ground, and the colours of the look have a name each that words can wear (StylesheetWords.h).
	constexpr auto Surfaces = std::to_array<FGroundNames>({
		{.Ground = ".bg-ground,.box-ground,.bg-soft .card.fill-plain,.box-soft .card.fill-plain", .Colour = "--ground:", .Words = "--ink:"},
		{.Ground = ".bg-soft,.box-soft", .Colour = "--soft:", .Words = "--ink:"},
		{.Ground = ".bg-main,.box-main,.card.fill-main,.price.best", .Colour = "--main:", .Words = "--on-main:"},
		{.Ground = ".bg-spark,.box-spark,.card.fill-spark", .Colour = "--spark:", .Words = "--on-spark:"},
		{.Ground = ".bg-dark,.box-dark", .Colour = "--dark:", .Words = "--on-dark:"},
		{.Ground = ".card,.box-ground .card.fill-plain", .Colour = "--card:", .Words = "--ink:"},
		{.Ground = ".card.fill-soft", .Colour = "--card-soft:", .Words = "--ink:"},
		{.Ground = ".bg-art", .Colour = "--behind-art:", .Words = "#ffffff"},
	});

	constexpr std::string_view Letters = R"css(*,*::before,*::after{box-sizing:border-box}
html{scroll-behavior:smooth;-webkit-text-size-adjust:100%;text-size-adjust:100%}
body{margin:0;background:var(--ground);color:var(--ink);font:16px/1.55 var(--text);font-variant-numeric:lining-nums;overflow-wrap:break-word;display:flex;flex-direction:column;min-height:100svh}
.arranged{min-height:400px}
main{flex:1 0 auto;display:flex;flex-direction:column}
main>.section:not(:has(~.section:not([data-window]))){flex:1 0 auto}
h1,h2,h3,p{margin:0}
h1,h2,h3{font-family:var(--head);line-height:1.12;text-wrap:balance}
h1{font-size:clamp(32px,5.4vw,64px)}
h2{font-size:clamp(25px,3.3vw,38px)}
h3{font-size:22px}
a{color:inherit;text-underline-offset:.18em}
a:hover{text-decoration-thickness:2px}
:focus-visible{outline:3px solid currentColor;outline-offset:3px}
.align-middle{text-align:center}
.align-right{text-align:end}
mark{padding:0 .1em;background:var(--marked,linear-gradient(transparent 58%,color-mix(in srgb,var(--spark) 78%,transparent) 58% 94%,transparent 94%));color:var(--on-marked,inherit)}
)css";

	constexpr std::string_view Sections = R"css(.section{position:relative;isolation:isolate;padding:var(--room) 28px}
.room-small{--room:calc(var(--usual-room)*.34)}
.room-normal{--room:var(--usual-room)}
.room-large{--room:calc(var(--usual-room)*2.5)}
.with-edge{padding-bottom:calc(var(--room) + clamp(24px,5vw,72px))}
.bg-soft{background:var(--soft)}
.bg-main{background:var(--main);color:var(--on-main);--strong:var(--spark)}
.bg-spark{background:var(--spark);color:var(--on-spark);--strong:var(--on-spark)}
.bg-dark{background:var(--dark);color:var(--on-dark);--strong:var(--spark)}
.bg-art{background:var(--behind-art);color:#fff;--strong:var(--spark)}
:is(.bg-spark,.fill-spark){--marked:var(--ground);--on-marked:var(--ink)}
.bg-spark .card:not(.fill-spark){--marked:var(--spark);--on-marked:var(--on-spark)}
:is(.bg-main,.bg-dark,.bg-art:not(.ink-dark),.fill-main,.price.best){--marked:var(--spark);--on-marked:var(--on-spark)}
[class*=" pattern-"]::before{content:'';position:absolute;inset:0;z-index:-1;opacity:.1;pointer-events:none}
.pattern-dots::before{background:radial-gradient(currentColor 2px,transparent 2.5px) 0 0/22px 22px}
.pattern-lines::before{background:repeating-linear-gradient(45deg,currentColor 0 2px,transparent 2px 14px)}
.pattern-squares::before{background:linear-gradient(currentColor 1px,transparent 1px) 0 0/28px 28px,linear-gradient(90deg,currentColor 1px,transparent 1px) 0 0/28px 28px}
.pattern-zigzag::before{background:linear-gradient(135deg,currentColor 25%,transparent 25%) 0 0/24px 24px,linear-gradient(225deg,currentColor 25%,transparent 25%) 0 0/24px 24px}
.pattern-rings::before{background:repeating-radial-gradient(circle at 85% 20%,currentColor 0 2px,transparent 2px 34px)}
@media(scripting:enabled){[data-window]:not(dialog>*){display:none}}
.window{width:min(94vw,860px);max-height:90vh;padding:0;overflow:auto;border:0;border-radius:var(--round);background:var(--ground);color:var(--ink);box-shadow:0 30px 90px rgb(0 0 0/.4)}
.window::backdrop{background:rgb(0 0 0/.6)}
.window.asks::backdrop{background:rgb(0 0 0/.8);backdrop-filter:blur(14px)}
.window>.close{position:absolute;top:8px;inset-inline-end:8px;z-index:1;width:44px;height:44px;border:0;border-radius:50%;background:var(--ground);color:var(--ink);font-size:24px;line-height:1;cursor:pointer}
.window>.answers{display:flex;flex-wrap:wrap;justify-content:center;gap:12px;padding:18px}
.as-window{position:absolute;top:8px;inset-inline-end:8px;z-index:1;padding:4px 12px;border-radius:999px;background:var(--ink);color:var(--ground);font-size:12px}
.backdrop{position:absolute;inset:0;width:100%;height:100%;object-fit:cover;z-index:-2}
[dir=rtl]{--begin:-90deg}
.bg-art.ink-dark{color:#15120c}
.arranged footer{min-height:40px}
.arranged main:not(:has(section)){min-height:360px}
.edge{position:absolute;left:0;bottom:-2px;width:100%;height:clamp(24px,5vw,72px);pointer-events:none}
.to-ground{color:var(--ground)}
.to-soft{color:var(--soft)}
.to-main{color:var(--main)}
.to-spark{color:var(--spark)}
.to-dark{color:var(--dark)}
.to-art{color:var(--behind-art)}
.grid{display:grid;grid-template-columns:repeat(12,minmax(0,1fr));grid-auto-rows:minmax(3rem,auto);max-width:1100px;margin:auto}
.item{position:relative;display:flex;flex-direction:column;min-width:0;padding:6px 8px}
.rows-1{justify-content:center}
.only-on-phone{display:none}
.arranged .only-on-phone{display:revert;opacity:.4}
.arranged .item.only-on-phone{display:flex}
)css";

	constexpr std::string_view Frame = R"css(.notice{position:relative;padding:9px 52px;background:var(--spark);color:var(--on-spark);text-align:center;font-weight:600}
.notice button{position:absolute;inset-inline-end:8px;top:0;bottom:0;width:44px;border:0;background:none;color:inherit;font-size:24px;cursor:pointer}
.head{position:relative;z-index:5;background:var(--ground);border-bottom:1px solid color-mix(in srgb,var(--ink) 12%,transparent)}
.head.sticky{position:sticky;top:0}
.sticky~main .section{scroll-margin-top:72px}
.head>div{display:flex;align-items:center;gap:22px;max-width:1144px;min-height:68px;margin:auto;padding:8px 28px}
.head>div>.button{flex:none;align-self:center}
.head>div>.languages{align-self:center;white-space:nowrap}
.head>div>.languages ul{min-width:150px}
.languages a[aria-current]{font-weight:700}
.brand{display:flex;align-items:center;gap:12px;font:700 21px/1.2 var(--head);text-decoration:none}
.brand .frame{flex:none;width:58px;height:44px;min-height:0;border-radius:calc(var(--round)*.5)}
.head ul{display:flex;gap:4px;margin:0;padding:0;list-style:none}
.head nav.line{flex:1}
.head nav.line>ul{justify-content:flex-end;flex-wrap:wrap}
.head li a,.head summary{display:block;padding:10px 12px;border-radius:8px;text-decoration:none;cursor:pointer;list-style:none}
.head summary::-webkit-details-marker{display:none}
.head :is(li a,.more summary):hover{background:color-mix(in srgb,var(--ink) 8%,transparent)}
.head [aria-current]{text-decoration:underline;text-decoration-color:var(--main);text-decoration-thickness:3px;text-underline-offset:7px}
.more summary::after{content:'';display:inline-block;width:7px;height:7px;margin-block:0 3px;margin-inline:8px 0;border:solid;border-width:0 2px 2px 0;transform:rotate(45deg)}
.more{position:relative}
.more b{font-weight:600}
.more small{display:block;opacity:.8}
:is(.line .more,.head>div>.languages) ul{position:absolute;inset-inline-end:0;top:calc(100% + 6px);z-index:1;flex-direction:column;width:max-content;min-width:200px;max-width:320px;padding:8px;border-radius:var(--round);background:var(--ground);box-shadow:0 14px 36px rgb(0 0 0/.24)}
.line .more.wide{position:static}
.line .more.wide ul{left:28px;right:28px;top:calc(100% - 4px);width:auto;max-width:1088px;margin:auto;display:grid;grid-template-columns:repeat(auto-fit,minmax(200px,1fr));gap:8px;padding:18px}
.wide .frame{height:110px;margin-bottom:8px;border-radius:calc(var(--round)*.6)}
.sheet{display:none}
.head-middle>div{flex-wrap:wrap;justify-content:center}
.head-middle .brand{flex:0 0 100%;justify-content:center;padding-top:8px}
.head-middle nav.line{flex:0 1 auto}
.head-bare nav.line{display:none}
.head-bare>div{justify-content:space-between}
.head-bare .sheet{display:block}
.sheet>summary{width:46px;height:46px;padding:12px 10px;background:linear-gradient(currentColor 0 3px,transparent 3px 10px,currentColor 10px 13px,transparent 13px 20px,currentColor 20px) content-box}
.sheet nav{position:absolute;left:0;right:0;top:100%;max-height:calc(100vh - 68px);overflow-y:auto;display:grid;grid-template-columns:minmax(0,1fr);gap:14px;padding:14px max(28px,50% - 544px) 24px;background:var(--ground);box-shadow:0 18px 30px rgb(0 0 0/.2)}
.sheet nav>ul{flex-direction:column}
.sheet nav>.button{justify-self:start;width:min(100%,360px)}
.sheet .more ul{flex-direction:column;padding-inline-start:16px}
.measured>div{width:max-content;max-width:none}
.measured>div *{white-space:nowrap;flex-wrap:nowrap}
.copyright{padding:14px 28px;background:var(--dark);color:var(--on-dark);font-size:14px;text-align:center}
)css";

	// One column, in the order the page is written; small pictures and numbers stand in twos. A picture behind a section is seen below its
	// words, not under them; in one that is as high as the screen it fills the whole of it (PlaceStyles).
	// Between a phone and a desk the cards are narrow: their drawings keep their shape instead of growing with the rows.
	constexpr std::string_view OnPhone = R"css(@media(max-width:940px){.card-art{flex:none;min-height:0;aspect-ratio:4/3}}
@media(max-width:760px){.head>div{min-height:60px;padding:6px 16px}.sheet nav{padding-inline:16px}}
@media(max-width:640px){
.grid{display:flex;flex-flow:row wrap;gap:12px}
.section{padding:calc(var(--room)*.6) 16px}
.not-on-phone{display:none}
.only-on-phone{display:block}
.item.only-on-phone{display:flex}
.arranged .not-on-phone{display:revert;opacity:.4}
.arranged .item.not-on-phone{display:flex}
.arranged .only-on-phone{opacity:1}
.item{padding:0;flex:0 0 100%}
.half-on-phone{flex-basis:calc(50% - 6px)}
.align-right{text-align:start}
.social.align-right{justify-content:flex-start}
.item p a:not(.whole-card){padding-block:10px}
.picture>.frame{flex:none;aspect-ratio:4/3}
.picture>.round-room:not(.mount){flex:none;aspect-ratio:1;width:min(100%,230px);margin:auto}
.card-art{flex:none;min-height:0;aspect-ratio:8/5}
:is(.slides,.compare,.film){aspect-ratio:4/3}
.wall{grid-template-columns:1fr 1fr;gap:8px}
.button,.button.align-middle,.button.align-right{align-self:stretch}
.step-acts .button{flex:1 1 130px}
.room-small:not(.bg-ground){--room:40px}
.with-edge{padding-bottom:calc(var(--room)*.6 + 32px)}
.bg-art{padding-bottom:62vw}
.backdrop{top:auto;bottom:0;height:min(100%,100vw);object-position:78% 100%;mask-image:linear-gradient(transparent,#000 38%)}
.still .backdrop{position:absolute}
.shaded::after{background:linear-gradient(var(--shade) calc(100% - 62vw),transparent calc(100% - 36vw))}
}
@media(prefers-reduced-motion:reduce){html{scroll-behavior:auto}*,*::before,*::after{transition:none!important;animation:none!important}.running{white-space:normal}.running span{flex:0 1 auto;min-width:0;padding:0}.running [aria-hidden]{display:none}}
)css";

	// A header whose menu does not fit in a line: `&` stands for it. The sheet that opens says all that is left out of the line.
	constexpr std::string_view Folded = R"css(& nav.line,&>div>:is(.button,.languages){display:none}
& .brand{flex:0 1 auto;margin-inline-end:auto;padding:0}
& .sheet{display:block}
)css";
	constexpr void WriteFolded(auto& To, std::string_view Header)
	{
		std::string_view Rest = Folded;
		for (size_t At = Rest.find('&'); At != std::string_view::npos; At = Rest.find('&'))
		{
			To.Append(Rest.substr(0, At));
			To.Append(Header);
			Rest.remove_prefix(At + 1);
		}
		To.Append(Rest);
	}

	// The parts of the stylesheet, one after the other, to `To`.
	constexpr void WriteAll(auto& To)
	{
		// One place of the grid, or one tab, after the other: "<Before>1<Between>1<After>" and on to `Last`.
		const auto Places = [&To](std::string_view Before, std::string_view Between, std::string_view After, int64_t Last)
		{
			const auto Number = [&To](int64_t Nth)
			{
				To.Append(Nth < 10 ? size_t{0} : size_t{1}, Strata::NumberAs<char>('0' + (Nth / 10)));
				To.Append(1, Strata::NumberAs<char>('0' + (Nth % 10)));
			};
			static_assert(Website::Columns < 100 && Website::LastRow < 100 && Website::MostRows < 100 && Website::MostTabs < 100 && Website::LongestDelay < 100);
			for (int64_t Nth = 1; Nth <= Last; ++Nth)
			{
				To.Append(Before);
				Number(Nth);
				To.Append(Between);
				Number(Nth);
				To.Append(After);
			}
		};
		To.Append(Letters);
		To.Append(Sections);
		To.Append(Website::ShadeStyles);
		Places(".words-from-", "{--words-from:", "}\n", Website::Columns);
		Places(".words-to-", "{--words-to:", "}\n", Website::Columns);
		To.Append(Website::GradientStyles);
		To.Append(Website::FigureStyles);
		To.Append(Website::PaleWordStyles);
		To.Append(Website::DriftStyles);
		To.Append(Website::ArrivalStyles);
		To.Append(Website::DoorStyles);
		To.Append(Website::BroughtStyles);
		Places(".after-", "{--after:", "}\n", Website::LongestDelay);
		To.Append(Frame);
		To.Append("@media(max-width:760px){");
		WriteFolded(To, ".head"); // on a phone at once, and wherever the script finds that the line is too long (Script.cpp)
		To.Append("}\n");
		WriteFolded(To, ".folded");
		Places(".col-", "{grid-column-start:", "}\n", Website::Columns);
		Places(".span-", "{grid-column-end:span ", "}\n", Website::Columns);
		Places(".row-", "{grid-row-start:", "}\n", Website::LastRow);
		Places(".rows-", "{grid-row-end:span ", "}\n", Website::MostRows);
		To.Append(Website::PieceStyles);
		To.Append(Website::ListStyles);
		To.Append(Website::MovingStyles);
		Places(".tabs input:nth-of-type(", "):checked~p:nth-of-type(", "){display:block}\n", Website::MostTabs);
		To.Append(OnPhone);
		To.Append(Website::WordStyles);
		To.Append(Website::WallStyles);
		To.Append(Website::ControlStyles);
		To.Append(Website::PlaceStyles);
		To.Append(Website::BoxStyles);
	}
	// Two that take what is written while the program is built: one counts it, one keeps it.
	struct FCounted
	{
		size_t Length = 0;
		constexpr explicit FCounted(std::in_place_t /*Whole*/)
		{
			WriteAll(*this);
		}
		constexpr void Append(std::string_view Text)
		{
			Length += Text.size();
		}
		constexpr void Append(size_t Times, char /*unused*/)
		{
			Length += Times;
		}
	};
	template <size_t Size>
	struct TKept
	{
		std::array<char, Size> Text{};
		size_t Length = 0;
		constexpr explicit TKept(std::in_place_t /*Whole*/)
		{
			WriteAll(*this);
		}
		constexpr void Append(std::string_view More)
		{
			std::ranges::copy(More, Strata::TListView<char>(Text).subspan(Length).first(More.size()).begin());
			Length += More.size();
		}
		constexpr void Append(size_t Times, char Letter)
		{
			std::ranges::fill(Strata::TListView<char>(Text).subspan(Length).first(Times), Letter);
			Length += Times;
		}
	};
	constexpr TKept<FCounted(std::in_place).Length> Whole(std::in_place);

	// What a theme says about itself, before what its colours run into.
	std::string NamesOf(const Website::FTheme& Theme)
	{
		return Painted(ThemePattern, Theme) + Painted(Website::IsDark(Theme) ? OnDark : OnLight, Theme);
	}

	// A ground, a colour of the look it can run into, and what it runs into then: as near to that colour as lets words be read,
	// empty where they allow none of it.
	struct FTintOnGround
	{
		Website::FUnreadable Of;
		std::string Mix, Shade; // the shade stands where there is no mixture
	};

	// The colour of this name among the names of a theme, where each is said once ("--main:"); one that is written in full is itself.
	std::string_view ColourIn(std::string_view Theme, std::string_view Name)
	{
		return Name.starts_with('#') ? Name : Theme.substr(Theme.find(Name) + Name.size(), std::string_view("#rrggbb").size());
	}

	std::vector<FTintOnGround> TintsOf(std::string_view Theme)
	{
		std::vector<FTintOnGround> Out;
		for (const FGroundNames& On : Grounds)
		{
			for (const std::string_view Tint : Strata::TListView<const std::string_view>(Website::Tints).subspan(1)) // the first is none
			{
				const std::string_view From = ColourIn(Theme, On.Colour);
				const std::string_view Words = ColourIn(Theme, On.Words);
				Out.push_back({.Of = {.Ground = On.Ground, .Tint = Tint}, .Mix = Website::ReadableMix(From, ColourIn(Theme, std::format("--{}:", Tint)), Words), .Shade = Website::ShadeAwayFrom(From, Words)});
			}
		}
		return Out;
	}

	// What words in a colour of the look are written in on each surface.
	std::string WordsOnSurfaces(std::string_view Theme)
	{
		std::string Out;
		for (const FGroundNames& On : Surfaces)
		{
			const std::string_view Ground = ColourIn(Theme, On.Colour);
			const std::string_view Words = ColourIn(Theme, On.Words);
			Out += std::format("{}{{--here:{}", On.Ground, Ground);
			for (const std::string_view Colour : Strata::TListView<const std::string_view>(Website::WordColours).subspan(1)) // the first is none
			{
				Out += std::format(";--in-{}:{}", Colour, Website::ReadableWords(ColourIn(Theme, std::format("--{}:", Colour)), Words, Ground));
			}
			Out += "}\n";
		}
		return Out;
	}

	// A number that changes with a text (FNV-1a).
	constexpr uint32_t SumOf(std::string_view Text) noexcept
	{
		uint32_t Sum = 2166136261U;
		for (const char Letter : Text)
		{
			Sum = (Sum ^ Strata::NumberCutTo<unsigned char>(Letter)) * 16777619U; // untested: any sum that changes with the text would do
		}
		return Sum;
	}
} // namespace

std::string_view Website::Stylesheet() noexcept
{
	return {Whole.Text.data(), Whole.Text.size()};
}

std::string Website::ThemeStylesheet(const FTheme& Theme)
{
	const std::string Names = NamesOf(Theme);
	std::string Out = Names;
	for (const auto& [Of, Mix, Shade] : TintsOf(Names)) // where each ends, and a shape of that colour on it
	{
		Out += std::format(".bg-{0}.mix-{1}{{--mix:{2}}}\n.bg-{0}.figure-{1}{{--figure:{2}}}\n", Of.Ground, Of.Tint, Mix.empty() ? Shade : Mix);
	}
	Out += WordsOnSurfaces(Names);
	return Out;
}

std::vector<Website::FUnreadable> Website::UnreadableTints(const FTheme& Theme)
{
	std::vector<FUnreadable> Out;
	for (const FTintOnGround& One : TintsOf(NamesOf(Theme)))
	{
		if (One.Mix.empty())
		{
			Out.push_back(One.Of);
		}
	}
	return Out;
}

std::string Website::VersionOf(std::string_view Text)
{
	return std::format("{:08x}", SumOf(Text));
}

std::string Website::VersionOfThemes()
{
	static const uint32_t Sum = []
	{
		FTheme Dark; // a dark page has some names of its own
		std::swap(Dark.Ground, Dark.Ink);
		return SumOf(ThemeStylesheet(FTheme()) + ThemeStylesheet(Dark));
	}();
	return std::format("{:08x}", Sum);
}
