// The part of the stylesheet for the sizes of buttons and buttons beside each other, signs that stand alone, and links shown
// as signs (Stylesheet.cpp). It stands behind the rules for a phone, so that a rule of the same weight wins, and ends with its
// own for a phone.
#pragma once

#include <string_view>

namespace Website
{
	inline constexpr std::string_view ControlStyles = R"css(.button .icon{width:1.25em;height:1.25em}
.with-icon{gap:.55em}
[dir=rtl] .ahead{scale:-1 1}
.button-small{min-height:36px;padding:3px 14px;font-size:14px}
.button-large{min-height:56px;padding:12px 32px;font-size:19px}
.button.button-wide{align-self:stretch}
.buttons{display:flex;flex-wrap:wrap;gap:12px}
.buttons.align-middle{justify-content:center}
.buttons.align-right{justify-content:flex-end}
.buttons>.button-wide{flex:1 1 160px}
.sign-alone{--side:48px;display:grid;place-items:center;flex:none;max-width:100%;align-self:flex-start;text-decoration:none}
.sign-small{--side:28px}
.sign-big{--side:72px}
.sign-huge{--side:112px}
.sign-alone .icon{width:var(--side);max-width:100%;height:auto;aspect-ratio:1}
.sign-soft{background:color-mix(in srgb,currentColor 14%,transparent)}
.sign-line{border:2px solid}
.sign-full{background:currentColor}
.sign-full .icon{color:var(--here,var(--ground))}
:is(.sign-soft,.sign-line,.sign-full){padding:min(calc(var(--side)*.4),22%)}
.sign-round{border-radius:50%}
.sign-rounded{border-radius:calc(var(--round)*.7)}
.sign-alone.align-middle{align-self:center}
.sign-alone.align-right{align-self:flex-end}
.social .icon{width:20px;height:20px}
.social:is(.social-signs,.social-both) :is(a,button){display:flex;align-items:center;justify-content:center;gap:8px;min-width:44px;min-height:44px}
.social :is(a,button)>span:not(.unseen){min-width:0;overflow-wrap:anywhere}
.social-signs :is(a,button){padding:0 11px}
@media(max-width:640px){
.button-small{min-height:44px}
.buttons{flex-direction:column}
.buttons>.button-wide{flex:none}
.sign-alone.align-right{align-self:flex-start}
}
)css";
} // namespace Website
