// The stylesheets of the website (Stylesheet.h). A theme is a set of names for colours and letters; every place on the grid is
// a class, since a page carries no styles of its own (its Content-Security-Policy lets none in).
#include "Stylesheet.h"
#include "Content.h"
#include "Pieces.h"
#include "Strata/Sdk.h"
#include "StylesheetPieces.h"
#include "website/Theme.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <utility>

namespace
{
	// What a theme gives every piece; the mixtures are those the drawings use. `strong`: what stands out on the page.
	constexpr std::string_view ThemePattern = ":root{--main:[main];--second:[second];--spark:[spark];--ground:[ground];--ink:[ink];--on-main:[on main];--on-spark:[on spark];--soft:[second 22 ground];--card:[ground 92 ink];--card-soft:[second 40 ground];--strong:[main];--head:[heading];--text:[text];--round:[corner]px;--usual-room:[room]px;";

	// Its dark sections: nearly the colour of its words, or, where the page is dark itself, darker than that.
	constexpr std::string_view OnLight = "--dark:[ink 92 main];--on-dark:[ground];--behind-art:[ink 75 main]}\n";
	constexpr std::string_view OnDark = "--dark:[ground 45 black];--on-dark:[ink];--behind-art:[ground 45 black]}\n";

	constexpr std::string_view Letters = R"css(*,*::before,*::after{box-sizing:border-box}
html{scroll-behavior:smooth;-webkit-text-size-adjust:100%;text-size-adjust:100%}
body{margin:0;background:var(--ground);color:var(--ink);font:16px/1.55 var(--text);font-variant-numeric:lining-nums;overflow-wrap:break-word}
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
mark{padding:0 .1em;background:linear-gradient(transparent 58%,color-mix(in srgb,var(--marker,var(--spark)) 78%,transparent) 58% 94%,transparent 94%);color:inherit}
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
.bg-spark{--marker:var(--ground)}
.fades.bg-ground{background:linear-gradient(var(--ground),var(--soft))}
.fades.bg-soft{background:linear-gradient(var(--soft),var(--ground))}
.fades.bg-main{background:linear-gradient(var(--main),color-mix(in oklab,var(--main) 72%,var(--second)))}
.fades.bg-spark{background:linear-gradient(var(--spark),color-mix(in oklab,var(--spark) 72%,var(--ground)))}
.fades.bg-dark{background:linear-gradient(var(--dark),color-mix(in oklab,var(--dark) 78%,var(--main)))}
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
.bg-art::after{content:'';position:absolute;inset:0;z-index:-1;background:linear-gradient(var(--begin,90deg),rgb(0 0 0/.62),rgb(0 0 0/.18) 65%,transparent)}
.bg-art.ink-dark{color:#15120c}
.ink-dark::after{background:linear-gradient(var(--begin,90deg),rgb(255 255 255/.8),rgb(255 255 255/.4) 65%,transparent)}
.still{clip-path:inset(0)}
.still .backdrop{position:fixed}
.arranged .still .backdrop{position:absolute}
.arranged footer{min-height:40px}
.edge{position:absolute;left:0;bottom:-1px;width:100%;height:clamp(24px,5vw,72px);pointer-events:none}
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
@media(prefers-reduced-motion:no-preference){@supports(animation-timeline:view()){
.appear-rise>.grid,.appear-fade>.grid,.appear-side>.grid{animation:both linear;animation-timeline:view();animation-range:entry 0% entry 60%}
.appear-rise>.grid{animation-name:rise}.appear-fade>.grid{animation-name:fade}.appear-side>.grid{animation-name:side}}}
@keyframes rise{from{opacity:0;transform:translateY(60px)}}
@keyframes fade{from{opacity:0}}
@keyframes side{from{opacity:0;transform:translateX(-60px)}}
)css";

	constexpr std::string_view Frame = R"css(.notice{position:relative;padding:9px 52px;background:var(--spark);color:var(--on-spark);text-align:center;font-weight:600}
.notice button{position:absolute;inset-inline-end:8px;top:0;bottom:0;width:44px;border:0;background:none;color:inherit;font-size:24px;cursor:pointer}
.head{position:relative;z-index:5;background:var(--ground);border-bottom:1px solid color-mix(in srgb,var(--ink) 12%,transparent)}
.head.sticky{position:sticky;top:0}
.sticky~main .section{scroll-margin-top:72px}
.head>div{display:flex;align-items:center;gap:22px;max-width:1144px;min-height:68px;margin:auto;padding:8px 28px}
.head>div>.button{align-self:center}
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
.sheet nav{position:absolute;left:0;right:0;top:100%;max-height:calc(100vh - 68px);overflow-y:auto;display:grid;gap:14px;padding:14px 28px 24px;background:var(--ground);box-shadow:0 18px 30px rgb(0 0 0/.2)}
.sheet nav>ul{flex-direction:column}
.sheet .more ul{flex-direction:column;padding-inline-start:16px}
.copyright{padding:14px 28px;background:var(--dark);color:var(--on-dark);font-size:14px;text-align:center}
)css";

	// One column, in the order the page is written; small pictures and numbers stand in twos. A picture behind a section is seen below its
	// words, not under them.
	// Between a phone and a desk the cards are narrow: their drawings keep their shape instead of growing with the rows.
	constexpr std::string_view OnPhone = R"css(@media(max-width:940px){.card-art{flex:none;min-height:0;aspect-ratio:4/3}}
@media(max-width:760px){.head:not(.head-bare) nav.line,.head>div>:is(.button,.languages){display:none}.head>div{justify-content:space-between;min-height:60px;padding:6px 16px}.head .brand{flex:0 1 auto;padding:0}.sheet{display:block}.sheet nav{padding-inline:16px}}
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
.item p a:not(.whole-card){padding-block:10px}
.picture>.frame{flex:none;aspect-ratio:4/3}
.picture>.shape-round{aspect-ratio:1;width:min(100%,230px);height:auto}
.card-art{flex:none;min-height:0;aspect-ratio:8/5}
:is(.slides,.compare,.film){aspect-ratio:4/3}
.wall{grid-template-columns:1fr 1fr;gap:8px}
.button,.button.align-middle,.button.align-right{align-self:stretch}
.room-small:not(.bg-ground){--room:40px}
.with-edge{padding-bottom:calc(var(--room)*.6 + 32px)}
.bg-art{padding-bottom:62vw}
.backdrop{top:auto;bottom:0;height:min(100%,100vw);object-position:78% 100%;mask-image:linear-gradient(transparent,#000 38%)}
.still .backdrop{position:absolute}
.bg-art::after{background:linear-gradient(rgb(0 0 0/.55) calc(100% - 64vw),transparent calc(100% - 36vw))}
.ink-dark::after{background:linear-gradient(rgb(255 255 255/.75) calc(100% - 64vw),transparent calc(100% - 36vw))}
}
@media(prefers-reduced-motion:reduce){html{scroll-behavior:auto}*,*::before,*::after{transition:none!important;animation:none!important}}
)css";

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
			static_assert(Website::Columns < 100 && Website::LastRow < 100 && Website::MostRows < 100 && Website::MostTabs < 100);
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
		To.Append(Frame);
		Places(".col-", "{grid-column-start:", "}\n", Website::Columns);
		Places(".span-", "{grid-column-end:span ", "}\n", Website::Columns);
		Places(".row-", "{grid-row-start:", "}\n", Website::LastRow);
		Places(".rows-", "{grid-row-end:span ", "}\n", Website::MostRows);
		To.Append(Website::PieceStyles);
		To.Append(Website::ListStyles);
		To.Append(Website::MovingStyles);
		Places(".tabs input:nth-of-type(", "):checked~p:nth-of-type(", "){display:block}\n", Website::MostTabs);
		To.Append(OnPhone);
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
} // namespace

std::string_view Website::Stylesheet() noexcept
{
	return {Whole.Text.data(), Whole.Text.size()};
}

std::string Website::ThemeStylesheet(const FTheme& Theme)
{
	return Painted(ThemePattern, Theme) + Painted(IsDark(Theme) ? OnDark : OnLight, Theme);
}

std::string Website::VersionOf(std::string_view Text)
{
	uint32_t Sum = 2166136261U; // FNV-1a
	for (const char Letter : Text)
	{
		Sum = (Sum ^ Strata::NumberCutTo<unsigned char>(Letter)) * 16777619U; // untested: any sum that changes with the text would do
	}
	return std::format("{:08x}", Sum);
}
