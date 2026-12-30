// The part of the stylesheet for pictures that are shown whole, the ways a wall is arranged, and what stands around a picture
// that opened large (Stylesheet.cpp). It stands behind the rules for a phone, so that a rule of the same weight wins, and ends
// with its own for a phone.
#pragma once

#include <string_view>

namespace Website
{
	// Of a wall whose first picture is large, two stand beside each other in the narrowest place too: that one is as wide as both. In an
	// uneven one every picture keeps its own shape, so they stand in columns, and follow each other from top to bottom.
	inline constexpr std::string_view WallStyles = R"css(.whole img{object-fit:contain}
.brand .whole{width:auto;height:44px;border-radius:0}
.brand .whole.logo-small{height:32px}
.brand .whole.logo-large{height:64px}
.brand .whole img{position:static;width:auto;max-width:min(240px,46vw)}
.gap-none{--gap:0px}
.gap-small{--gap:5px}
.gap-large{--gap:28px}
.beside-1{--beside:1}
.beside-2{--beside:2}
.beside-3{--beside:3}
.beside-4{--beside:4}
.beside-5{--beside:5}
.beside-6{--beside:6}
.wall[class*=" gap-"]{gap:var(--gap)}
.wall-first{grid-template-columns:repeat(auto-fill,minmax(min(210px,50% - var(--gap,12px)/2),1fr))}
.wall[class*=" beside-"]{grid-template-columns:repeat(var(--beside),minmax(0,1fr))}
.wall-first:not(.beside-1)>figure:first-child{grid-area:span 2/span 2}
.wall-uneven{display:block;columns:210px;column-gap:var(--gap,12px)}
.wall-uneven[class*=" beside-"]{columns:var(--beside)}
.wall-uneven>figure{break-inside:avoid;margin-bottom:var(--gap,12px)}
.wall-uneven .frame{flex:none}
.wall-uneven img{position:static;display:block;height:auto}
.wall-row{display:flex;overflow-x:auto;scroll-snap-type:x proximity;scrollbar-width:thin}
.wall-row>figure{flex:0 0 max(180px,(100% + var(--gap,12px))/var(--beside,4) - var(--gap,12px));min-height:200px;scroll-snap-align:start}
.wall-row .frame:focus-visible{outline-offset:-3px}
.large[open]{display:grid;grid-template-rows:minmax(0,1fr) auto auto;overflow:hidden;touch-action:pan-y pinch-zoom;color:#fff;text-align:center}
.large:focus-visible,.large :focus-visible{outline-color:#fff}
.large button{padding:0;border:0;cursor:pointer}
.large .close{position:absolute;top:8px;inset-inline-end:8px;width:44px;height:44px;border-radius:50%;background:rgb(255 255 255/.9);color:#111;font-size:24px;line-height:1}
.large :is(p,output){padding:8px 12px 0}
.large output{font-size:14px}
@media(max-width:640px){
.picture>.phone-own{aspect-ratio:auto}
.picture>.phone-own img{position:static;display:block;height:auto}
.picture>.phone-wide{aspect-ratio:16/9}
.picture>.phone-square{aspect-ratio:1}
.picture>.phone-tall{aspect-ratio:3/4}
.gap-large{--gap:16px}
.wall-first,.wall[class*=" beside-"]:not(.beside-1){grid-template-columns:1fr 1fr}
.wall-uneven,.wall-uneven[class*=" beside-"]:not(.beside-1){columns:2}
.wall-row>figure{flex-basis:72%}
}
)css";
} // namespace Website
