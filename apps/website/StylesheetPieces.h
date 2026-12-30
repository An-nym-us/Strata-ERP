// How each kind of piece on a page of the website looks (Stylesheet.cpp), in the names a theme gives its colours.
#pragma once

#include <string_view>

namespace Website
{
	inline constexpr std::string_view PieceStyles = R"css(.button{align-self:flex-start;display:inline-flex;align-items:center;justify-content:center;max-width:100%;min-height:44px;padding:6px 22px;border:2px solid var(--main);border-radius:var(--round);background:var(--main);color:var(--on-main);font:600 16px/1.2 var(--text);text-align:center;text-decoration:none;overflow-wrap:anywhere;transition:transform .2s,filter .2s}
.button.align-middle{align-self:center}
.button.align-right{align-self:flex-end}
.button.line{background:none;border-color:currentColor;color:inherit}
.button.spark,:is(.bg-main,.bg-dark,.bg-art) .button.full{background:var(--spark);border-color:var(--spark);color:var(--on-spark)}
.bg-spark :is(.button.full,.button.spark){background:var(--on-spark);border-color:var(--on-spark);color:var(--spark)}
.button:hover{transform:translateY(-2px);filter:brightness(1.07)}
.frame{position:relative;display:block;flex:1;min-height:3rem;overflow:hidden}
.filter-grey img{filter:grayscale(1)}
.filter-warm img{filter:sepia(.35) saturate(1.2)}
.filter-soft img{filter:contrast(.86) brightness(1.08) saturate(.8)}
.filter-dark img{filter:brightness(.7)}
.focus-top img{object-position:top}
.focus-bottom img{object-position:bottom}
.focus-left img{object-position:left}
.focus-right img{object-position:right}
.mirrored img{scale:-1 1}
.frame img{position:absolute;inset:0;width:100%;height:100%;object-fit:cover;transition:transform .4s}
.picture{flex:1;display:flex;flex-direction:column;gap:6px;margin:0}
figure{margin:0}
figcaption{font-size:14px;opacity:.8}
.shape-rounded{border-radius:var(--round)}
.round-room{flex:1;display:flex;min-height:3rem;container-type:size}
.round-room>.frame{flex:none;width:min(100cqw,100cqh);min-height:0;margin:auto}
.shape-round{border-radius:50%;aspect-ratio:1}
.shape-leaf{border-radius:0 38% 0 38%}
.shape-arch{border-radius:50vw 50vw var(--round) var(--round)}
.hover-closer:hover img{transform:scale(1.06)}
.hover-lift,.hover-tilt{transition:transform .3s,box-shadow .3s}
.hover-lift:hover{transform:translateY(-5px);box-shadow:0 14px 28px rgb(0 0 0/.2)}
.hover-tilt:hover{transform:rotate(-1.5deg) scale(1.02)}
[data-large]{cursor:zoom-in}
.large{width:min(96vw,1400px);height:92vh;max-width:none;max-height:none;padding:0;border:0;background:none;cursor:zoom-out}
.large::backdrop{background:rgb(0 0 0/.82)}
.large img{width:100%;height:100%;object-fit:contain}
.card{--strong:var(--main);position:relative;flex:1;display:flex;flex-direction:column;gap:8px;padding:18px;border-radius:var(--round);background:var(--card);color:var(--ink);transition:transform .25s,box-shadow .25s}
.card:hover{transform:translateY(-3px);box-shadow:0 10px 24px rgb(0 0 0/.14)}
.card h3{font-size:20px}
.card p a{position:relative;z-index:1}
.card-art{flex:1 1 130px;min-height:130px;border-radius:calc(var(--round)*.7)}
.sign{display:grid;place-items:center;flex:none;min-width:46px;height:46px;padding:0 8px;align-self:flex-start;border-radius:calc(var(--round)*.7);background:var(--main);color:var(--on-main);font:700 20px/1 var(--head)}
.whole-card{text-decoration:none}
.whole-card::after{content:'';position:absolute;inset:0;border-radius:var(--round)}
.fill-soft{background:var(--card-soft)}
.bg-soft .card.fill-plain{background:var(--ground)}
.fill-main{background:var(--main);color:var(--on-main);justify-content:flex-end}
.fill-spark{background:var(--spark);color:var(--on-spark);justify-content:flex-end}
.in-row>.card{justify-content:flex-start}
.fill-main .sign{background:var(--on-main);color:var(--main)}
.fill-spark .sign{background:var(--on-spark);color:var(--spark)}
)css";

	inline constexpr std::string_view ListStyles = R"css(.icon{flex:none}
.ticks{display:grid;grid-template-columns:minmax(0,1fr);gap:10px;margin:0;padding:0;list-style:none}
.ticks li{display:flex;gap:10px;align-items:flex-start}
.ticks .icon{color:var(--strong)}
:is(.ticks li,.tick,.quote figcaption)>span:not(.frame){min-width:0}
.number{display:flex;flex-direction:column;gap:4px;margin:auto 0}
.in-row>.number{margin:0 0 auto}
.number b{font:700 clamp(38px,5vw,60px)/1 var(--head);font-variant-numeric:tabular-nums lining-nums}
.bars{display:grid;grid-template-columns:minmax(0,1fr);gap:16px;margin:auto 0}
.bars label{display:grid;grid-template-columns:minmax(0,1fr);gap:6px}
.bars span{display:flex;justify-content:space-between;gap:12px;overflow-wrap:anywhere}
.bars b{flex:none}
progress{appearance:none;display:block;width:100%;height:12px;border:0;border-radius:6px;overflow:hidden;background:color-mix(in srgb,currentColor 16%,transparent)}
progress::-webkit-progress-bar{background:none}
progress::-webkit-progress-value{border-radius:6px;background:var(--strong)}
progress::-moz-progress-bar{border-radius:6px;background:var(--strong)}
.quote{flex:1;display:flex;flex-direction:column;justify-content:center;gap:14px;padding-block:6px;padding-inline-start:22px;border-inline-start:4px solid var(--strong)}
.quote blockquote{margin:0;font:400 clamp(19px,2.2vw,25px)/1.4 var(--head)}
.quote figcaption{display:flex;align-items:center;gap:12px;font-size:16px;opacity:1}
.face{flex:none;width:48px;height:48px;min-height:0;border-radius:50%}
.price{gap:12px;padding:24px}
.price.best{background:var(--main);color:var(--on-main)}
.price.best .ticks .icon{color:inherit}
.price .amount b{font:700 36px/1.1 var(--head)}
.price .amount small{margin-inline-start:8px;unicode-bidi:isolate;opacity:.8}
.price .ticks{flex:1;align-content:start}
.price .button{align-self:stretch}
.pairs h3{margin-bottom:8px}
.pairs dl{margin:0}
.pairs dl div{display:flex;justify-content:space-between;gap:18px;padding:10px 0;border-bottom:1px solid color-mix(in srgb,currentColor 20%,transparent)}
.pairs dt{min-width:0}
.pairs dd{max-width:calc(100% - 18px - 3em);margin:0;font-weight:600;text-align:end;font-variant-numeric:tabular-nums lining-nums}
.table{overflow-x:auto}
.table table{width:100%;border-collapse:collapse}
.table :is(th,td){padding:12px 10px;text-align:center;border-bottom:1px solid color-mix(in srgb,currentColor 20%,transparent)}
.table :is(th,td):first-child{text-align:start}
.table tr:first-child th{font-family:var(--head);border-bottom-width:2px}
.table .icon{color:var(--strong);vertical-align:middle}
.unseen{position:absolute;width:1px;height:1px;overflow:hidden;clip-path:inset(50%)}
:is(.form,.question,.stage){grid-template-columns:minmax(0,1fr)}
.form{display:grid;align-content:start;gap:16px}
.question{display:grid;gap:6px;min-width:0;margin:0;padding:0;border:0}
.question>label,.question legend{padding:0;font-weight:600}
.question i{font-style:normal;color:color-mix(in srgb,currentColor 60%,transparent)}
.question small{color:color-mix(in srgb,currentColor 72%,transparent)}
.question :is(input:not([type=checkbox]),select,textarea){width:100%;min-height:46px;padding:9px 13px;border:1px solid color-mix(in srgb,var(--ink) 42%,transparent);border-radius:min(var(--round),14px);background:var(--ground);color:var(--ink);font:inherit}
.question textarea{resize:vertical}
.question :is(input,select,textarea):focus-visible{outline:3px solid color-mix(in srgb,var(--main) 55%,transparent);outline-offset:1px}
.question .tick{display:flex;align-items:flex-start;gap:10px;padding:5px 0;font-weight:400;cursor:pointer}
.question .tick input{flex:none;width:20px;height:20px;margin:2px 0 0;accent-color:var(--main)}
.form .problem{margin:0;padding:10px 14px;border-inline-start:4px solid currentColor;font-weight:600}
.form .button{cursor:pointer;font:inherit;font-weight:600}
.form .button:disabled{opacity:.55;cursor:default}
.form [hidden]{display:none}
.stage{display:grid;align-content:start;gap:16px;min-width:0;margin:0;padding:0;border:0}
.stage>legend{padding:0 0 10px;font:700 22px/1.25 var(--head)}
.stage>legend:focus{outline:none}
.form:not(.paged) .stage+.stage{margin-top:14px;padding-top:22px;border-top:1px solid color-mix(in srgb,currentColor 22%,transparent)}
:is(.paged .stage,.question[data-if]){animation:fade .25s}
@keyframes fade{from{opacity:0}}
.steps-at{display:flex;gap:8px;margin:0;padding:0;list-style:none;scroll-margin-top:90px}
.steps-at li{position:relative;flex:1;height:6px;border-radius:3px;background:color-mix(in srgb,currentColor 18%,transparent)}
.steps-at li::before{content:'';position:absolute;inset:0;border-radius:3px;background:currentColor;opacity:0;transition:opacity .25s}
.steps-at :is(.done,[aria-current])::before{opacity:.85}
.steps-said{margin:0;font-size:.9em;color:color-mix(in srgb,currentColor 72%,transparent)}
.step-acts{display:flex;flex-wrap:wrap-reverse;gap:12px}
.step-acts [type=submit]{margin-inline-start:auto}
[dir=rtl] .question input:is([type=email],[type=tel],[type=number]){direction:ltr;text-align:end}
.arranged .stage>.unseen{position:static;width:auto;height:auto;clip-path:none;opacity:.6}
.thanks{padding:22px;border:1px solid color-mix(in srgb,currentColor 25%,transparent);border-radius:min(var(--round),14px);font-size:1.15em;white-space:pre-line}
.questions{display:grid;grid-template-columns:minmax(0,1fr);align-content:start}
.questions details{border-bottom:1px solid color-mix(in srgb,currentColor 20%,transparent)}
.questions summary{display:flex;justify-content:space-between;gap:14px;padding:14px 0;font-weight:600;cursor:pointer;list-style:none;overflow-wrap:anywhere}
.questions summary::-webkit-details-marker{display:none}
.questions summary::after{content:'+';font-size:24px;line-height:1;transition:transform .2s}
.questions [open] summary::after{transform:rotate(45deg)}
.questions p{padding:0 0 16px;padding-inline-end:40px}
.years{margin:0;padding:0;padding-inline-start:24px;list-style:none;border-inline-start:3px solid var(--strong)}
.years li{position:relative;padding-bottom:22px}
.years li::before{content:'';position:absolute;inset-inline-start:-33px;top:5px;width:15px;height:15px;border-radius:50%;background:var(--strong)}
.years b{font:700 21px/1.2 var(--head)}
.tabs{display:flex;flex-wrap:wrap;gap:0 4px}
.tabs input{position:absolute;opacity:0;pointer-events:none}
.tabs label{max-width:100%;padding:12px 18px;border-bottom:3px solid transparent;font-weight:600;cursor:pointer}
.tabs :checked+label{border-color:var(--strong)}
.tabs :focus-visible+label{outline:3px solid currentColor;outline-offset:-3px}
.tabs p{display:none;order:1;flex:0 0 100%;min-width:0;padding:18px;border-top:1px solid color-mix(in srgb,currentColor 20%,transparent)}
)css";

	inline constexpr std::string_view MovingStyles = R"css(.slides{position:relative;flex:1;display:flex;border-radius:var(--round);overflow:hidden}
.slides ul{flex:1;display:flex;min-width:0;margin:0;padding:0;list-style:none;overflow-x:auto;scroll-snap-type:x mandatory;scrollbar-width:none}
.slides li{position:relative;flex:0 0 100%;min-height:260px;display:flex;scroll-snap-align:start;background:var(--dark);color:#fff}
.slides h2{position:absolute;left:0;right:0;bottom:0;padding:70px 32px 46px;background:linear-gradient(transparent,rgb(0 0 0/.62) 62px);pointer-events:none}
.slides button{padding:0;border:0;cursor:pointer}
.step{position:absolute;top:calc(50% - 23px);width:46px;height:46px;border-radius:50%;background:rgb(255 255 255/.9)}
.step::before{content:'';display:block;width:12px;height:12px;margin:auto;border:solid #111;border-width:3px 3px 0 0;transform:translateX(-2px) rotate(45deg)}
.step.back{inset-inline-start:14px}
.step.on{inset-inline-end:14px}
.step.back::before,[dir=rtl] .step.on::before{transform:translateX(2px) rotate(-135deg)}
[dir=rtl] .step.back::before{transform:translateX(-2px) rotate(45deg)}
.slides nav{position:absolute;bottom:10px;left:0;right:0;display:flex;justify-content:center}
.slides nav button{width:26px;height:26px;background:radial-gradient(circle,rgb(255 255 255/.55) 0 5px,transparent 6px)}
.slides nav [aria-current=true]{background:radial-gradient(circle,#fff 0 7px,transparent 8px)}
.wall{flex:1;display:grid;grid-template-columns:repeat(auto-fill,minmax(min(210px,100%),1fr));grid-auto-rows:minmax(150px,1fr);gap:12px}
.wall figure{display:flex;flex-direction:column;gap:4px}
.compare{position:relative;flex:1;display:flex;gap:8px;min-height:220px;border-radius:var(--round);overflow:hidden}
.compare.over .frame{position:absolute;inset:0}
.compare.over .frame:nth-of-type(2){clip-path:inset(0 0 0 var(--cut))}
.compare.over::after{content:'';position:absolute;top:0;bottom:0;left:calc(var(--cut) - 2px);width:4px;background:#fff;pointer-events:none}
.compare input{direction:ltr;position:absolute;inset:0;width:100%;height:100%;margin:0;opacity:0;cursor:ew-resize}
.compare:focus-within{outline:3px solid currentColor;outline-offset:3px}
.film{position:relative;flex:1;display:flex;min-height:200px;border-radius:var(--round);overflow:hidden;background:var(--dark);color:#fff}
.film a{position:absolute;inset:0;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:8px;padding:16px;text-align:center;text-decoration:none;color:#fff;background:rgb(0 0 0/.62);transition:background .2s}
.film a:hover{background:rgb(0 0 0/.55)}
.film :is(b,small),.social li,.badge,legend{max-width:100%}
.play{display:grid;place-items:center;width:72px;height:72px;border-radius:50%;background:var(--spark);color:var(--on-spark)}
.film small{font-size:13px}
.countdown{display:flex;flex-wrap:wrap;gap:12px}
.countdown span{display:grid;justify-items:center;min-width:74px;padding:10px;border-radius:calc(var(--round)*.7);background:color-mix(in srgb,currentColor 12%,transparent);font-size:14px}
.countdown b{font:700 32px/1.1 var(--head);font-variant-numeric:tabular-nums lining-nums}
hr{width:100%;margin:auto 0;border:0;color:inherit}
.line-thin{height:1px;background:color-mix(in srgb,currentColor 30%,transparent)}
.line-thick{height:5px;border-radius:3px;background:var(--strong)}
.line-dots{height:8px;background:radial-gradient(circle,var(--strong) 0 3px,transparent 4px) center/18px 8px repeat-x}
.line-wave{height:12px;background:radial-gradient(circle at 12px -4px,transparent 10px,var(--strong) 11px 13px,transparent 14px) 0 0/24px 12px repeat-x}
.social{display:flex;flex-wrap:wrap;gap:8px;margin:0;padding:0;list-style:none}
.social.align-middle{justify-content:center}
.social.align-right{justify-content:flex-end}
.social :is(a,button){display:block;background:none;color:inherit;font:inherit;cursor:pointer;padding:9px 16px;border:1px solid currentColor;border-radius:999px;font-size:15px;text-decoration:none}
.badge{display:inline-block;padding:5px 14px;border-radius:999px;font-size:14px;font-weight:600}
.badge.fill-plain{border:1px solid currentColor}
.badge.fill-soft{color:var(--ink)}
.running{display:flex;overflow:hidden;white-space:nowrap;font:600 18px/1.6 var(--head)}
.running span{flex:none;min-width:100%;padding-inline-end:3em;animation:running 26s linear infinite}
[dir=rtl] .running{--away:100%}
@keyframes running{to{transform:translateX(var(--away,-100%))}}
.contents ol{margin:8px 0 0;padding:0;padding-inline-start:20px}
.contents li{padding:4px 0}
)css";
} // namespace Website
