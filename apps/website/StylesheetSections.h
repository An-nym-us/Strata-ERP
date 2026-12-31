// What stands behind the words of a section and behind a picture, and what moves (Stylesheet.cpp): colours that run into each
// other, shapes (Figures.h), a picture slower than its page, and how things come into view (Script.cpp says when).
#pragma once

#include <string_view>

namespace Website
{
	// A picture can be anything, white here and black there, so it is shaded behind the words of its section until they are read
	// on both (4.5): from the first to the last of the twelve columns they stand on, and from there out to nothing.
	inline constexpr std::string_view ShadeStyles = R"css(.ink-light{--shade:rgb(0 0 0/.62)}
.ink-dark{--shade:rgb(255 255 255/.8)}
.shaded{--column:calc(min(100% - 56px,1100px)/12)}
.shaded::after{content:'';position:absolute;inset:0;z-index:-1;background:linear-gradient(var(--begin,90deg),var(--shade-begins,transparent),var(--shade) calc(50% + (var(--words-from) - 7)*var(--column) - 24px) calc(50% + (var(--words-to) - 6)*var(--column) + 24px),var(--shade-ends,transparent))}
.words-from-1{--shade-begins:var(--shade)}
.words-to-12{--shade-ends:var(--shade)}
)css";

	// All three ways have the section's own colour at their top, so that the lower edge of what is above it joins without a
	// seam. `.fades` is what a page saved before there was a choice says; where its colour ends was not worked out then.
	inline constexpr std::string_view GradientStyles = R"css(.fades.bg-ground{background:linear-gradient(var(--ground),var(--soft))}
.fades.bg-soft{background:linear-gradient(var(--soft),var(--ground))}
.fades.bg-main{background:linear-gradient(var(--main),color-mix(in oklab,var(--main) 72%,var(--second)))}
.fades.bg-spark{background:linear-gradient(var(--spark),color-mix(in oklab,var(--spark) 72%,var(--ground)))}
.fades.bg-dark{background:linear-gradient(var(--dark),color-mix(in oklab,var(--dark) 78%,var(--main)))}
.bg-ground{--from:var(--ground)}
.bg-soft{--from:var(--soft)}
.bg-main{--from:var(--main)}
.bg-spark{--from:var(--spark)}
.bg-dark{--from:var(--dark)}
.mixed-usual{--share:60%}
.mixed-little{--share:30%}
.mixed-much{--share:100%}
[class*=" mix-"]{--to:color-mix(in srgb,var(--mix) var(--share),var(--from))}
.way-down{background:linear-gradient(var(--from),var(--to))}
.way-corner{background:radial-gradient(farthest-side at var(--corner,100%) 100%,var(--to),var(--from))}
.way-middle{background:radial-gradient(farthest-side,var(--to),var(--from))}
[dir=rtl]{--corner:0%}
)css";

	// A shape stands at the end of the line, or mirrored at its beginning. Behind a picture it keeps to the piece's own cells,
	// so that it lies over no neighbour and under no words. What cuts a picture cuts the picture alone, not the ring around a
	// link that is reached with the keyboard.
	inline constexpr std::string_view FigureStyles = R"css(.figure{position:absolute;inset-block:0;inset-inline-end:0;z-index:-1;width:min(58%,760px);height:100%;color:var(--figure);pointer-events:none}
.at-start{inset-inline:0 auto;scale:-1 1}
[dir=rtl] .figure{scale:-1 1}
[dir=rtl] .at-start{scale:1 1}
.mount{position:relative;isolation:isolate;flex:1;display:flex;flex-direction:column;min-height:3rem}
.mount>.figure{width:100%}
.mount>.frame{margin:min(8%,40px)}
.mount.round-room>.frame{width:min(84cqw,84cqh)}
.mount.figure-main{--figure:var(--main)}
.mount.figure-second{--figure:var(--second)}
.mount.figure-spark{--figure:var(--spark)}
.mount.figure-ground{--figure:var(--ground)}
.shape-blob{border-radius:58% 42% 38% 62%/52% 60% 40% 48%}
.shape-hexagon img{clip-path:polygon(25% 0,75% 0,100% 50%,75% 100%,25% 100%,0 50%)}
.shape-slant img{clip-path:polygon(12% 0,100% 0,88% 100%,0 100%)}
.hover-lift:is(.shape-hexagon,.shape-slant):hover{box-shadow:none;filter:drop-shadow(0 12px 14px rgb(0 0 0/.25))}
@media(max-width:640px){
.section>.figure{inset-block:0 auto;width:100%;height:min(100%,110vw)}
.at-end~.at-start{display:none}
.picture>.mount{flex:none;aspect-ratio:4/3}
}
)css";

	// Small words beside others are written paler. A colour that a section runs into, and a shape on it, go as far as words in
	// full can be read (ReadableMix in Theme.h) and no further, and so does the shade on a picture: there these are written in
	// full too.
	inline constexpr std::string_view PaleWordStyles = R"css(.section:is([class*=" mix-"],[class*=" figure-"],.bg-art) :is(.question :is(i,small),.steps-said,figcaption){color:inherit;opacity:1}
)css";

	// A picture that moves slower than the page is higher than its section by what it moves. In the editor, on a phone and for
	// who wants nothing to move it stands as any other. What is cut off is the picture and not its section: where that ends at a
	// fraction of a pixel, its dark ground would be seen as a thin line through a lower edge that is cut off there too.
	inline constexpr std::string_view DriftStyles = R"css(.sight{position:absolute;inset:0;z-index:-2;clip-path:inset(0)}
.still .backdrop{position:fixed}
.arranged .still .backdrop{position:absolute}
@media(min-width:641px) and (prefers-reduced-motion:no-preference){@supports(animation-timeline:view()){
body:not(.arranged) :is(.drift-little,.drift-much) .backdrop{animation:drift both linear;animation-timeline:view()}
body:not(.arranged) .drift-little .backdrop{top:-12%;height:124%;--way:9.6%}
body:not(.arranged) .drift-much .backdrop{top:-30%;height:160%;--way:18.7%}}}
@keyframes drift{from{transform:translateY(calc(var(--way)*-1))}to{transform:translateY(var(--way))}}
)css";

	// Where there is no page, but one for people who log in could be (DrawDoor in Render.cpp): the words wait a moment for what the
	// script is told, so that nobody who may open the page reads first that there is none. They show without the script too.
	inline constexpr std::string_view DoorStyles = R"css(.door{display:flex;flex-wrap:wrap;align-items:center;justify-content:center;gap:12px 20px;padding:28px}
.door .button{align-self:center}
main:has(>.door){animation:shown 0s .6s both}
@keyframes shown{from{visibility:hidden}}
)css";

	// The pieces of a section, or one of them, come into view once, when the script has seen them (`seen`). It says `runs` as
	// soon as it looks after them; where it does not come, everything shows after three seconds, and without scripts at once.
	inline constexpr std::string_view ArrivalStyles = R"css([class*=" appear-"]{--up:0px;--across:0px;--size:1;--much:1;--after:0}
.appear-rise{--up:60px}
.appear-drop{--up:-60px}
.appear-side{--across:-60px}
.appear-far{--across:60px}
.appear-grow{--size:.8}
.moves-little{--much:.4}
.moves-much{--much:2}
.moves-little.appear-grow{--size:.93}
.moves-much.appear-grow{--size:.5}
[dir=rtl]{--onward:-1}
main,footer{overflow-x:clip}
@media(scripting:enabled) and (prefers-reduced-motion:no-preference){
:is(.section[class*=" appear-"]>.grid,.item[class*=" appear-"]):not(.seen){opacity:0}
html:not(.runs) :is(.section[class*=" appear-"]>.grid,.item[class*=" appear-"]):not(.seen){animation:show 1ms 3s both}
}
@media(prefers-reduced-motion:no-preference){
:is(.section[class*=" appear-"]>.grid,.item[class*=" appear-"]).seen{animation:arrive .8s cubic-bezier(.2,.7,.3,1) calc(var(--after)*.1s) backwards}
}
@media print{:is(.section[class*=" appear-"]>.grid,.item[class*=" appear-"]){opacity:1!important;animation:none!important}}
@keyframes show{to{opacity:1}}
@keyframes arrive{from{opacity:0;transform:translate(calc(var(--across)*var(--much)*var(--onward,1)),calc(var(--up)*var(--much))) scale(var(--size))}}
)css";

	// What other apps bring: their signs beside the menu, pieces that are drawn anew, and what an editor reads in the place of
	// a piece that shows nothing. How the pieces themselves look is said by the app (`_look` in Part.h).
	inline constexpr std::string_view BroughtStyles = R"css(.head-sign{position:relative;flex:none;align-self:center;display:grid;place-items:center;width:44px;height:44px;border-radius:50%;transition:background .2s}
.head-sign:hover{background:color-mix(in srgb,currentColor 12%,transparent)}
.count{min-width:18px;height:18px;padding:0 5px;border-radius:9px;background:var(--spark);color:var(--on-spark);font:700 11px/18px var(--text);text-align:center}
.head-sign .count{position:absolute;top:2px;inset-inline-end:0}
.count[hidden]{display:none}
.changed{animation:grow .35s cubic-bezier(.3,1.6,.6,1)}
.renewed{animation:fade .3s}
[aria-busy=true]{opacity:.55;transition:opacity .2s .15s}
.swatch{display:inline-block;flex:none;width:1.6em;height:1.6em;border-radius:50%;box-shadow:inset 0 0 0 1px rgb(0 0 0/.2);vertical-align:middle}
.brought-note{padding:18px;border:2px dashed color-mix(in srgb,currentColor 40%,transparent);border-radius:var(--round);text-align:center}
[data-to]>.problem{margin:0;padding:10px 14px;border-inline-start:4px solid currentColor;font-weight:600}
@keyframes grow{from{transform:scale(.4)}}
)css";
} // namespace Website
