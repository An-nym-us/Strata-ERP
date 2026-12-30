// The part of the stylesheet for how words within a text look (Stylesheet.cpp): size, colour, and lists among
// them. It stands behind the rules for a phone, so that a rule of the same weight wins, and ends with its own for a phone.
#pragma once

#include <string_view>

namespace Website
{
	// Sizes are parts of the size around them, with smaller steps in a large heading, or a word would not fit on a phone. The colours are
	// what the theme's stylesheet names for the ground they stand on; where that runs into another, and on a picture that is shaded in a
	// colour or has dark words, nobody knows it: words keep the colour around them. Marked words have the one that is read on the mark.
	// The bar over words being typed says the same once more for its box (editor/src/word-tools.css).
	inline constexpr std::string_view WordStyles = R"css(.words-small{font-size:.85em}
.words-large{font-size:1.25em}
.words-larger{font-size:1.6em;line-height:1.25}
.words-largest{font-size:2.1em;line-height:1.15}
:is(h1,h2) .words-larger{font-size:1.35em}
:is(h1,h2) .words-largest{font-size:1.6em}
.in-main{color:var(--in-main)}
.in-second{color:var(--in-second)}
.in-spark{color:var(--in-spark)}
:is(.in-main,.in-second,.in-spark) mark{color:var(--on-marked,var(--ink))}
:is(.fades,[class*=" mix-"],[class*=" figure-"],[class*=" shade-in-"],.bg-art.ink-dark){--in-main:currentColor;--in-second:currentColor;--in-spark:currentColor}
.bg-art.ink-dark{--here:#fff}
.said>*{margin:0}
.said>*+*{margin-top:.6em}
.said :is(ul,ol){padding-inline-start:1.4em}
.said li+li{margin-top:.25em}
.said:is(.align-middle,.align-right) :is(ul,ol){padding:0;list-style-position:inside}
.card .said a{position:relative;z-index:1}
@media(max-width:640px){.said li a{padding-block:10px}}
)css";
} // namespace Website
