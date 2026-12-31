// The part of the stylesheet for how high and wide a section is, its room, the shade on its picture and the box behind a
// piece (Stylesheet.cpp). It stands behind the rules for a phone, so that a rule of the same weight wins, and ends with
// its own for a phone.
#pragma once

#include <string_view>

namespace Website
{
	// Sections (PlaceClasses in RenderFrame.cpp, ShadeClasses in RenderGround.cpp). How high the screen is has a name: the frame of the editor
	// is as high as its page, so a section that went by the frame would grow for ever. A section that is not shown on a phone stays hidden
	// although it is a high one: those rules come first by `:where`. The steps of the room are those of section-room.js in the editor. A
	// shade in a colour is stronger than one in black or white: that lets words be read on most colours of a look. On a phone the words of a
	// high section can stand anywhere in it: its shade lies behind them and runs out above and below, and is cut off a pixel above the section,
	// as a section that is cut off itself at a fraction of a pixel shows a line there.
	inline constexpr std::string_view PlaceStyles = R"css(.arranged{--screen:800px}
.high-half{--high:.5}
.high-most{--high:.75}
.high-whole{--high:1}
:where([class*=" high-"]){display:flex;flex-direction:column;justify-content:center;min-height:calc(var(--screen,100svh)*var(--high))}
main>.high-whole:first-child,.sticky~main .high-whole{min-height:calc(var(--screen,100svh) - 68px)}
.arranged [class*=" high-"]{display:flex}
[class*=" high-"]>.grid{width:100%}
.stands-top{justify-content:flex-start}
.stands-middle{justify-content:center}
.stands-bottom{justify-content:flex-end}
[class*=" high-"]>.grid,.item[class*=" stands-"]>*,.item[class*=" stands-"]>.box>*{margin-block:0}
.item[class*=" stands-"] :is(.card,.quote){flex:none}
.apart-none .item{padding:0}
.apart-small .item{padding:3px 4px}
.apart-large .item{padding:14px 18px}
.width-narrow{--column:calc(min(100% - 56px,720px)/12)}
.width-wide{--column:calc(min(100% - 56px,1400px)/12)}
.width-edge{--column:calc(100%/12);padding-inline:0}
.width-narrow>.grid{max-width:720px}
.width-wide>.grid{max-width:1400px}
.width-edge>.grid{max-width:none}
.width-edge .item{padding-inline:28px}
.width-edge .bleeds{padding:0}
.width-edge .bleeds :is(.shape-rounded,.slides,.film,.compare){border-radius:0}
.width-edge .bleeds figcaption{padding:0 28px 6px}
.above-0{--above:0}
.above-1{--above:.17}
.above-2{--above:.34}
.above-3{--above:.67}
.above-4{--above:1}
.above-5{--above:1.5}
.above-6{--above:2}
.above-7{--above:2.5}
.above-8{--above:3.5}
.below-0{--below:0}
.below-1{--below:.17}
.below-2{--below:.34}
.below-3{--below:.67}
.below-4{--below:1}
.below-5{--below:1.5}
.below-6{--below:2}
.below-7{--below:2.5}
.below-8{--below:3.5}
[class*=" above-"]{padding-top:calc(var(--usual-room)*var(--above))}
[class*=" below-"]{padding-bottom:calc(var(--usual-room)*var(--below))}
.with-edge[class*=" below-"]{padding-bottom:calc(var(--usual-room)*var(--below) + clamp(24px,5vw,72px))}
[class*=" shade-"]{--toward:#000;--shade:color-mix(in srgb,color-mix(in srgb,var(--tone,var(--toward)) 60%,var(--toward)) var(--most),transparent)}
.ink-dark[class*=" shade-"]{--toward:#fff}
.shade-in-main{--tone:var(--main)}
.shade-in-second{--tone:var(--second)}
.shade-in-spark{--tone:var(--spark)}
.shade-in-ground{--tone:var(--ground)}
.shade-usual{--most:76%}
.shade-little{--most:35%}
.shade-much{--most:80%}
.shade-full{--most:72%}
.ink-dark.shade-usual{--most:88%}
.ink-dark.shade-little{--most:50%}
.ink-dark.shade-much{--most:92%}
.ink-dark.shade-full{--most:86%}
.shade-much:not(.words-from-1){--shade-begins:color-mix(in srgb,var(--shade) 50%,transparent)}
.shade-much:not(.words-to-12){--shade-ends:color-mix(in srgb,var(--shade) 50%,transparent)}
.shade-full::after{background:var(--shade)}
.view-middle .backdrop{object-position:50% 50%}
.view-top .backdrop{object-position:50% 0}
.view-bottom .backdrop{object-position:50% 100%}
.view-left .backdrop{object-position:0 50%}
.view-right .backdrop{object-position:100% 50%}
@media(max-width:640px){
.arranged{--screen:700px}
.only-on-phone[class*=" high-"]{display:flex}
.apart-none{--between:0px}
.apart-small{--between:6px}
.apart-large{--between:26px}
[class*=" apart-"]>.grid{gap:var(--between)}
[class*=" apart-"] .item{padding:0}
[class*=" apart-"] .half-on-phone{flex-basis:calc(50% - var(--between)/2)}
.width-edge .item{padding-inline:16px}
.width-edge .bleeds{padding:0}
.width-edge .bleeds figcaption{padding-inline:16px}
[class*=" above-"]{padding-top:calc(var(--usual-room)*var(--above)*.6)}
[class*=" below-"]{padding-bottom:calc(var(--usual-room)*var(--below)*.6)}
.with-edge[class*=" below-"]{padding-bottom:calc(var(--usual-room)*var(--below)*.6 + 32px)}
.bg-art[class*=" below-"]{padding-bottom:62vw}
[class*=" high-"] .backdrop{height:100%;mask-image:none}
.shaded[class*=" high-"]:not(.shade-full){clip-path:inset(-1px 0 -9px)}
.shaded[class*=" high-"]:not(.shade-full)::after{content:none}
.shaded[class*=" high-"]:not(.shade-full)>.grid{position:relative}
.shaded[class*=" high-"]:not(.shade-full)>.grid::before{content:'';position:absolute;inset:-72px -16px;z-index:-1;background:linear-gradient(transparent,var(--shade) 64px calc(100% - 64px),transparent);pointer-events:none}
}
)css";

	// The box behind a piece (BoxClasses in RenderFrame.cpp): its own ground with the colours that can be read on it, as a section has them.
	inline constexpr std::string_view BoxStyles = R"css(.box{flex:1;display:flex;flex-direction:column;justify-content:inherit;min-width:0;border-radius:var(--round)}
.box-ground{background:var(--ground);color:var(--ink);--strong:var(--main)}
.box-soft{background:var(--soft);color:var(--ink);--strong:var(--main)}
.box-main{background:var(--main);color:var(--on-main);--strong:var(--spark);--marked:var(--spark);--on-marked:var(--on-spark)}
.box-spark{background:var(--spark);color:var(--on-spark);--strong:var(--on-spark);--marked:var(--ground);--on-marked:var(--ink)}
.box-dark{background:var(--dark);color:var(--on-dark);--strong:var(--spark);--marked:var(--spark);--on-marked:var(--on-spark)}
.bg-spark :is(.box-ground,.box-soft),.box-spark .card:not(.fill-spark){--marked:var(--spark);--on-marked:var(--on-spark)}
.box:is(.box-ground,.box-soft) .button.full{background:var(--main);border-color:var(--main);color:var(--on-main)}
.box:is(.box-main,.box-dark) .button.full,.box:is(.box-ground,.box-soft,.box-main,.box-dark) .button.spark{background:var(--spark);border-color:var(--spark);color:var(--on-spark)}
.box.box-spark :is(.button.full,.button.spark){background:var(--on-spark);border-color:var(--on-spark);color:var(--spark)}
.box-soft .card.fill-plain{background:var(--ground)}
.box-ground .card.fill-plain{background:var(--card)}
.in-row>.box>.card{justify-content:flex-start}
.in-row>.box>.number{margin:0 0 auto}
.box-line-thin{border:1px solid color-mix(in srgb,currentColor 28%,transparent)}
.box-line-thick{border:3px solid color-mix(in srgb,currentColor 55%,transparent)}
.box-corner-square{--round:0px}
.box-corner-little{--round:6px}
.box-corner-much{--round:28px}
.box-shadow-soft{box-shadow:0 6px 20px rgb(0 0 0/.12)}
.box-shadow-strong{box-shadow:0 16px 44px rgb(0 0 0/.26)}
.box-room-usual{padding:20px}
.box-room-small{padding:10px}
.box-room-large{padding:36px}
@media(max-width:640px){.box-room-large{padding:22px}}
)css";
} // namespace Website
