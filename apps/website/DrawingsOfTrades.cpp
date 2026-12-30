// The drawings for the kinds of website somebody can begin with (editor/src/trades.js): a landscape, a shop, a laid table, a
// workbench, a desk, a garden and a feast. Each stands behind the words of a wide section, where its upper and lower quarter are
// cut off and its left half is shaded, and in a frame of its own; so what tells it from the others stands in the middle and to the right.
// review: how each looks in the ten looks, light and dark; no test can say that
#include "DrawingParts.h"

#include <array>
#include <string>

namespace
{
	// Hills under a high sun, a ploughed field, trees, and a path to a small house.
	std::string Fields()
	{
		return Website::Framed(800, 500, R"svg(<defs><g id="tree"><path d="M-4 0h8v30h-8z" fill="[ink 70 main]"/><ellipse cy="-14" rx="21" ry="27" fill="[main 78 second]"/><ellipse cx="-6" cy="-20" rx="10" ry="14" fill="[main 55 second]"/></g><g id="cloud"><path d="M0 0a16 16 0 0 1 4-31a26 26 0 0 1 49-6a20 20 0 0 1 27 17a10 10 0 0 1 2 20z" fill="[ground]"/></g></defs>
<rect width="800" height="500" fill="[second 32 ground]"/><circle cx="598" cy="138" r="86" fill="[spark 45 ground]"/><circle cx="598" cy="138" r="58" fill="[spark]"/><use href="#cloud" x="120" y="128"/><use href="#cloud" x="408" y="92"/><use href="#cloud" x="690" y="196"/>
<path d="M0 262Q110 186 236 232T470 206T800 240V500H0z" fill="[second 60 ground]"/><path d="M0 312Q150 236 320 290T620 262T800 296V500H0z" fill="[second]"/>
<path d="M640 252v-34l27-21 27 21v38z" fill="[ground]"/><path d="M632 221l35-29 35 29" fill="none" stroke="[main]" stroke-width="9" stroke-linecap="round" stroke-linejoin="round"/><path d="M660 236h13v19h-13z" fill="[ink 70 main]"/>
<path d="M0 372Q210 280 430 338L340 500H0z" fill="[main 48 second]"/><path d="M36 500Q150 380 372 326M112 500Q212 396 392 330M190 500Q276 412 408 333M264 500Q334 424 420 336" fill="none" stroke="[main 78 second]" stroke-width="7"/><path d="M360 500Q420 372 560 330T800 330V500z" fill="[main 64 second]"/>
<path d="M452 500Q530 420 598 388T640 326Q640 300 668 256L676 256Q664 304 672 330T660 398T590 500z" fill="[ground 82 spark]"/>
<use href="#tree" x="470" y="320"/><use href="#tree" x="520" y="310"/><use href="#tree" x="742" y="288"/><use href="#tree" x="776" y="298"/><use href="#tree" x="92" y="300"/><use href="#tree" x="140" y="284"/><path d="M0 470Q240 432 440 478T800 452V500H0z" fill="[main 84 ink]"/><path d="M250 150q10-11 20 0q10-11 20 0M306 126q8-9 16 0q8-9 16 0" fill="none" stroke="[ink]" stroke-width="3" stroke-linecap="round"/>)svg");
	}

	// Shelves with jars and boxes, a counter with a scale and a basket of fruit, and two lamps over it.
	std::string Counter()
	{
		return Website::Framed(400, 300, R"svg(<defs><g id="jar"><rect width="24" height="30" rx="5" fill="[ground]"/><path d="M3 12h18v12a3 3 0 0 1-3 3H6a3 3 0 0 1-3-3z" fill="[spark]"/><rect x="2" y="-5" width="20" height="7" rx="2" fill="[ink 75 main]"/></g><g id="tin"><rect width="22" height="34" rx="2" fill="[second]"/><rect y="10" width="22" height="12" fill="[ground]"/></g><g id="box"><rect width="38" height="28" fill="[main 70 ground]"/><path d="M15 0h8v11h-8z" fill="[ground]"/></g><g id="lamp"><path d="M0-60V0" stroke="[ink]" stroke-width="2.5"/><path d="M-24 18Q-22-6 0-6T24 18z" fill="[main]"/><path d="M-10 18a10 9 0 0 0 20 0z" fill="[spark]"/></g></defs>
<rect width="400" height="300" fill="[main 17 ground]"/><path d="M20 108h360v8H20zM20 164h360v8H20z" fill="[ink 60 main]"/><path d="M34 116v7M366 116v7M34 172v7M366 172v7" stroke="[ink 60 main]" stroke-width="5"/>
<use href="#jar" x="32" y="78"/><use href="#jar" x="62" y="78"/><use href="#tin" x="98" y="74"/><use href="#box" x="130" y="80"/><use href="#tin" x="238" y="74"/><use href="#tin" x="264" y="74"/><use href="#jar" x="298" y="78"/><use href="#box" x="330" y="80"/>
<use href="#box" x="30" y="136"/><use href="#tin" x="78" y="130"/><use href="#jar" x="110" y="134"/><use href="#jar" x="140" y="134"/><use href="#jar" x="236" y="134"/><use href="#box" x="270" y="136"/><use href="#tin" x="318" y="130"/><use href="#tin" x="344" y="130"/>
<path d="M176 40h52v76h-52z" fill="[second 45 ground]"/><path d="M176 40h52v76h-52z" fill="none" stroke="[ink 60 main]" stroke-width="5"/><path d="M189 60h26M189 72h26M189 84h17" stroke="[ink]" stroke-width="3" stroke-linecap="round" opacity=".6"/>
<use href="#lamp" x="110" y="26"/><use href="#lamp" x="292" y="26"/>
<path d="M0 214h400v86H0z" fill="[main]"/><path d="M22 238h76v62H22zM116 238h76v62h-76zM210 238h76v62h-76zM304 238h76v62h-76z" fill="[main 80 ground]"/><path d="M0 206h400v14H0z" fill="[ink 78 main]"/>
<g><circle cx="256" cy="186" r="10" fill="[spark]"/><circle cx="274" cy="184" r="10" fill="[main]"/><circle cx="291" cy="186" r="10" fill="[spark]"/><circle cx="265" cy="176" r="10" fill="[spark 70 main]"/><circle cx="283" cy="175" r="10" fill="[spark]"/><path d="M238 186h72l-9 20h-54z" fill="[ground 60 spark]"/><path d="M243 193h61M247 200h54" stroke="[ink 45 spark]" stroke-width="2"/></g>
<path d="M148 206h52l-7-17h-38z" fill="[ink 70 second]"/><path d="M142 184h64" stroke="[ground]" stroke-width="7" stroke-linecap="round"/><circle cx="174" cy="198" r="5" fill="[ground]"/><path d="M340 206v-34h32v34z" fill="[ground 80 spark]"/><path d="M347 172v-6a9 9 0 0 1 18 0v6" fill="none" stroke="[ink 60 main]" stroke-width="3"/><path d="M356 181c6-6 13 2 0 12c-13-10-6-18 0-12z" fill="[main]"/>)svg");
	}

	// A laid table seen from above: three plates with something on them, coffee, bread on a board, a small vase.
	std::string Table()
	{
		return Website::Framed(400, 300, R"svg(<defs><g id="plate"><circle r="45" cy="4" fill="[ink]" opacity=".16"/><circle r="44" fill="[ground]"/><circle r="31" fill="[second 28 ground]"/></g><g id="fork"><path d="M0-6V34M-6-32v16q0 9 6 9t6-9v-16M0-32v24" fill="none" stroke="[ink 60 second]" stroke-width="3.4" stroke-linecap="round"/></g><g id="knife"><path d="M0-32q8 7 8 27h-8z" fill="[ink 60 second]"/><path d="M1-6V34" stroke="[ink 60 second]" stroke-width="5" stroke-linecap="round"/></g><path id="leaf" d="M0 0q-9-12 0-24q9 12 0 24z"/></defs>
<rect width="400" height="300" fill="[main 58 ground]"/><path d="M0 52h400M0 120h400M0 188h400M0 256h400" stroke="[main 72 ground]" stroke-width="3"/><path d="M84 0h232v300H84z" fill="[second 38 ground]"/><path d="M94 0v300M306 0v300" stroke="[ground]" stroke-width="4" opacity=".8"/>
<use href="#plate" x="286" y="104"/><circle cx="286" cy="104" r="24" fill="[spark]"/><path d="M272 100q8-8 15 0t15 0" fill="none" stroke="[ground]" stroke-width="3" stroke-linecap="round"/><g fill="[main]"><use href="#leaf" transform="translate(290 116) rotate(60) scale(.6)"/><use href="#leaf" transform="translate(290 116) rotate(110) scale(.6)"/></g><use href="#fork" x="226" y="106"/><use href="#knife" x="342" y="106"/>
<use href="#plate" x="126" y="98"/><g fill="[main 70 second]" transform="translate(126 102)"><use href="#leaf"/><use href="#leaf" transform="rotate(60)"/><use href="#leaf" transform="rotate(125)"/><use href="#leaf" transform="rotate(180)"/><use href="#leaf" transform="rotate(240)"/><use href="#leaf" transform="rotate(300)"/></g><circle cx="118" cy="92" r="6" fill="[spark]"/><circle cx="137" cy="100" r="6" fill="[spark]"/><circle cx="123" cy="112" r="5" fill="[spark]"/><use href="#fork" x="66" y="100"/><use href="#knife" x="182" y="100"/>
<g transform="rotate(-14 270 214)"><rect x="214" y="180" width="116" height="66" rx="12" fill="[ink 45 spark]"/><circle cx="318" cy="213" r="5" fill="[second 38 ground]"/><path d="M226 213q0-22 40-22t40 22q0 20-40 20t-40-20z" fill="[spark 72 ink]"/><path d="M240 200q8 6 6 22M258 197q8 7 6 28M276 197q8 7 6 27" fill="none" stroke="[ground 65 spark]" stroke-width="4" stroke-linecap="round"/></g>
<circle cx="150" cy="214" r="34" fill="[ink]" opacity=".14"/><circle cx="150" cy="210" r="33" fill="[ground]"/><circle cx="173" cy="201" r="8" fill="none" stroke="[main]" stroke-width="6"/><circle cx="150" cy="210" r="21" fill="[main]"/><circle cx="150" cy="210" r="16" fill="[ink 78 main]"/><path d="M150 219q-13-8-7-14q5-4 7 1q2-5 7-1q6 6-7 14z" fill="[ground 75 spark]"/>
<g transform="translate(206 34)"><circle r="14" fill="[main]"/><circle r="9" fill="[ink 60 main]"/><g fill="[spark]"><circle cx="-8" cy="-10" r="7"/><circle cx="8" cy="-8" r="7"/><circle cy="4" r="7"/></g><g fill="[ground]"><circle cx="-8" cy="-10" r="2.5"/><circle cx="8" cy="-8" r="2.5"/><circle cy="4" r="2.5"/></g></g><g transform="rotate(-9 42 222)"><path d="M18 184h48v72H18z" fill="[ground]"/><path d="M28 184v72M36 184v72" stroke="[spark]" stroke-width="4"/></g><circle cx="364" cy="214" r="22" fill="[ground]" opacity=".55"/><circle cx="364" cy="214" r="16" fill="[second 60 ground]"/><path d="M356 208a10 10 0 0 1 8-4" fill="none" stroke="[ground]" stroke-width="3" stroke-linecap="round"/>)svg");
	}

	// A workbench with a vice and a box of tools, more of them on the wall, and a window in it.
	std::string Bench()
	{
		return Website::Framed(400, 300, R"svg(<rect width="400" height="300" fill="[second 26 ground]"/><path d="M20 24h252v148H20z" fill="[second 52 ground]"/><g fill="[ink]" opacity=".2"><circle cx="34" cy="38" r="2"/><circle cx="258" cy="38" r="2"/><circle cx="34" cy="158" r="2"/><circle cx="258" cy="158" r="2"/></g>
<g stroke-linecap="round"><path d="M56 76v66" stroke="[spark]" stroke-width="11"/><path d="M36 62h30q9 0 13 12h-43z" fill="[ink 80 main]"/><path d="M104 60v38" stroke="[ink 70 second]" stroke-width="6"/><path d="M104 106v32" stroke="[main]" stroke-width="15"/><path d="M144 66l-6 74" stroke="[ink 70 second]" stroke-width="10"/><path d="M134 50q-2 14 9 16t14-11" fill="none" stroke="[ink 70 second]" stroke-width="8"/><path d="M184 74h34l-6 72h-14zM184 74l5 9-4 7 5 7-4 7 5 7-3 7 5 7-3 7 4 7z" fill="[ground]" stroke="[ink 70 second]" stroke-width="2.5" stroke-linejoin="round"/><path d="M180 76v-20q0-12 12-12h20q14 0 12 14l-2 18z" fill="[main]"/><path d="M193 56h18v9h-18z" fill="[second 52 ground]"/></g>
<path d="M296 34h84v110h-84z" fill="[spark 42 ground]"/><path d="M296 118q20-22 42-8t42-6v40h-84z" fill="[second]"/><path d="M296 34h84v110h-84zM338 34v110M296 88h84" fill="none" stroke="[ground]" stroke-width="7"/>
<path d="M0 204h400v20H0z" fill="[main]"/><path d="M0 224h400v7H0z" fill="[main 70 ink]"/><path d="M28 231h26v69H28zM346 231h26v69h-26z" fill="[main 82 ink]"/><path d="M54 268h292v14H54z" fill="[main 70 ink]"/><path d="M92 246h46v22H92zM148 240h34v28h-34z" fill="[second 70 ink]"/>
<path d="M208 204v-10h54v10zM216 194v-28h38v28z" fill="[ink 78 second]"/><path d="M204 160h28v18h-28zM240 160h28v18h-28z" fill="[ink 60 second]"/><path d="M268 169h26M294 158v22" stroke="[ink 78 second]" stroke-width="6" stroke-linecap="round"/><path d="M226 122h16v40h-16z" fill="[spark 70 ground]"/>
<path d="M306 204v-34h78v34z" fill="[spark]"/><path d="M306 170h78v10h-78z" fill="[spark 70 ink]"/><path d="M328 170v-9q0-7 7-7h20q7 0 7 7v9" fill="none" stroke="[ink 80 main]" stroke-width="5"/><path d="M340 176h10v10h-10z" fill="[ground]"/>
<path d="M30 204l8-9h122l-8 9z" fill="[spark 55 ground]"/><path d="M66 192q-9-3-6-12t12-4q3 5-2 8M112 192q-7-4-4-11t11-2" fill="none" stroke="[spark 70 ink]" stroke-width="3.5" stroke-linecap="round"/><path d="M170 204l-3-26h24l-3 26z" fill="[main 70 ink]"/><path d="M174 178l-4-22M180 178v-28M186 178l6-20" stroke="[spark]" stroke-width="4" stroke-linecap="round"/>)svg");
	}

	// A desk before a window: a screen, papers, a lamp, a cup and a plant.
	std::string Desk()
	{
		return Website::Framed(400, 300, R"svg(<rect width="400" height="300" fill="[main 15 ground]"/><path d="M112 22h196v148H112z" fill="[second 48 ground]"/><circle cx="262" cy="68" r="20" fill="[spark]"/><path d="M112 134q34-30 76-14t120-12v62H112z" fill="[second]"/><path d="M112 156q60-26 104-8t92-10v32H112z" fill="[main 55 second]"/><path d="M112 22h196v148H112zM210 22v148" fill="none" stroke="[ground]" stroke-width="9"/><path d="M102 172h216" stroke="[ground]" stroke-width="9" stroke-linecap="round"/>
<path d="M96 14h36q-2 92-32 146h-14q14-70 10-146zM324 14h-36q2 92 32 146h14q-14-70-10-146z" fill="[main 40 ground]"/><path d="M80 14h260" stroke="[ink 70 main]" stroke-width="6" stroke-linecap="round"/>
<path d="M0 214h400v16H0z" fill="[ink 70 main]"/><path d="M0 230h400v70H0z" fill="[main 28 ground]"/><path d="M22 230h92v70H22z" fill="[ink 55 main]"/><path d="M34 242h68v20H34zM34 270h68v20H34z" fill="[main 60 ground]"/><path d="M60 252h16M60 280h16" stroke="[ground]" stroke-width="4" stroke-linecap="round"/><path d="M372 230h14v70h-14z" fill="[ink 55 main]"/>
<path d="M196 214v-14h28v14zM182 210h56v5h-56z" fill="[ink 78 second]"/><rect x="152" y="126" width="116" height="76" rx="6" fill="[ink 85 main]"/><path d="M159 133h102v62H159z" fill="[ground]"/><path d="M169 144h38M169 154h52M169 164h30" stroke="[second]" stroke-width="4" stroke-linecap="round"/><path d="M226 187v-20h8v20zM238 187v-32h8v32zM250 187v-42h5v42z" fill="[main]"/><path d="M169 187v-12h32v12z" fill="[spark]"/>
<path d="M36 214v-7h34v7zM53 207l-8-52 40-30" fill="none" stroke="[ink 75 main]" stroke-width="5" stroke-linecap="round" stroke-linejoin="round"/><path d="M70 122l24-14 18 32-34 8z" fill="[spark]"/><path d="M34 214a19 7 0 0 1 38 0z" fill="[ink 75 main]"/>
<path d="M92 214l6-8h48l-6 8zM96 206l5-6h46l-5 6z" fill="[ground]"/><path d="M92 214h48M96 206h46" stroke="[ink]" stroke-width="1.5" opacity=".4"/><path d="M284 214v-22h20v22z" fill="[main]"/><path d="M304 197h5q5 0 5 5t-5 5h-5" fill="none" stroke="[main]" stroke-width="4"/><path d="M290 186q-4-6 0-11M298 186q-4-6 0-11" fill="none" stroke="[ink]" stroke-width="2" stroke-linecap="round" opacity=".35"/>
<path d="M330 214l-6-34h44l-6 34z" fill="[spark 75 main]"/><path d="M346 180q-34-10-32-44q30 8 32 44zM346 180q-8-44 14-66q16 32-14 66zM346 180q2-36 38-42q4 34-38 42z" fill="[main 72 second]"/><path d="M346 180q-10-22-24-34M346 180q2-34 11-54M346 180q12-22 28-32" fill="none" stroke="[ground]" stroke-width="2" opacity=".6"/>)svg");
	}

	// Stones on raked sand, a bowl of water with a flower on it, and leaves before a pale disc.
	std::string Garden()
	{
		return Website::Framed(400, 300, R"svg(<defs><path id="blade" d="M0 0q-17-34 0-76q17 42 0 76z"/><g id="flower"><ellipse rx="7" ry="17" cy="-12"/><ellipse rx="7" ry="17" cy="-12" transform="rotate(42)"/><ellipse rx="7" ry="17" cy="-12" transform="rotate(-42)"/><ellipse rx="6" ry="15" cy="-10" transform="rotate(78)"/><ellipse rx="6" ry="15" cy="-10" transform="rotate(-78)"/></g></defs>
<rect width="400" height="300" fill="[second 26 ground]"/><circle cx="214" cy="112" r="86" fill="[spark 34 ground]"/><path d="M0 200q90-22 200-10t200-8v118H0z" fill="[ground 72 spark]"/>
<g fill="none" stroke="[second 60 ink]" stroke-width="2.5" opacity=".4"><path d="M0 222q70-14 116 4t150 4t134-10M0 238q70-14 116 6t150 6t134-12M0 254q70-12 116 6t150 6t134-10M0 270q70-10 116 6t150 6t134-8M0 286q70-8 116 6t150 6t134-6"/></g>
<ellipse cx="146" cy="216" rx="66" ry="9" fill="[ink]" opacity=".16"/><ellipse cx="146" cy="196" rx="58" ry="22" fill="[ink 62 second]"/><ellipse cx="142" cy="162" rx="43" ry="17" fill="[ink 40 second]"/><ellipse cx="148" cy="134" rx="30" ry="13" fill="[ink 55 second]"/><ellipse cx="145" cy="113" rx="18" ry="9" fill="[ink 34 second]"/><path d="M106 188q18-10 42-9M112 156q14-7 30-6M128 129q9-4 19-4" fill="none" stroke="[ground]" stroke-width="3" stroke-linecap="round" opacity=".5"/>
<g fill="[main]"><use href="#blade" transform="translate(28 214) rotate(-14) scale(1.5)"/><use href="#blade" transform="translate(28 214) rotate(16) scale(1.7)"/></g><g fill="[main 62 second]"><use href="#blade" transform="translate(28 214) rotate(44) scale(1.2)"/><use href="#blade" transform="translate(28 214) rotate(-46) scale(1.1)"/></g>
<g fill="none" stroke="[main 72 second]" stroke-width="8" stroke-linecap="round"><path d="M352 212V14M378 220V0"/></g><path d="M345 74h14M345 134h14M371 52h14M371 116h14M371 176h14" stroke="[ground]" stroke-width="3"/><g fill="[main]"><use href="#blade" transform="translate(352 74) rotate(-72) scale(.8)"/><use href="#blade" transform="translate(352 74) rotate(-112) scale(.7)"/><use href="#blade" transform="translate(378 52) rotate(-100) scale(.8)"/><use href="#blade" transform="translate(352 134) rotate(-78) scale(.6)"/></g>
<ellipse cx="282" cy="234" rx="66" ry="8" fill="[ink]" opacity=".16"/><path d="M216 190h132q-4 46-48 46h-36q-44 0-48-46z" fill="[main]"/><ellipse cx="282" cy="190" rx="66" ry="17" fill="[main 78 ink]"/><ellipse cx="282" cy="191" rx="57" ry="12" fill="[second 60 ground]"/><path d="M242 192q14 7 30 6M296 199q18 0 28-6" fill="none" stroke="[ground]" stroke-width="2.5" stroke-linecap="round"/>
<g fill="[spark]" transform="translate(286 190)"><use href="#flower"/></g><g fill="[ground]" transform="translate(286 190) scale(.5)"><use href="#flower"/></g><path d="M224 214h116" stroke="[ground]" stroke-width="3" opacity=".35"/>)svg");
	}

	// People at a long table in the evening, under a string of paper lanterns.
	std::string Gathering()
	{
		return Website::Framed(400, 300, R"svg(<defs><g id="lantern"><path d="M0-10V-2" stroke="[ground]" stroke-width="2"/><ellipse cy="14" rx="17" ry="16"/><path d="M-6-2h12M-6 30h12" stroke="[ink]" stroke-width="4" stroke-linecap="round" opacity=".55"/><path d="M-7-1q-6 15 0 30M7-1q6 15 0 30" fill="none" stroke="[ink]" stroke-width="1.5" opacity=".3"/></g><path id="person" d="M-27 74q0-48 27-48t27 48z"/><g id="glass"><path d="M-7-22h14l-3 15h-8z" fill="[ground]"/><path d="M-6-15h12l-2 8h-8z" fill="[spark 60 main]"/><path d="M0-7v7M-5 0h10" stroke="[ink 60 main]" stroke-width="2"/></g></defs>
<rect width="400" height="300" fill="[main 62 ink]"/><path d="M0 206q60-60 120-34t130-14t150 20v122H0z" fill="[main 45 ink]"/><g fill="[ground]" opacity=".7"><circle cx="60" cy="116" r="1.8"/><circle cx="142" cy="104" r="1.8"/><circle cx="236" cy="20" r="1.8"/><circle cx="330" cy="112" r="1.8"/><circle cx="20" cy="60" r="1.8"/><circle cx="386" cy="86" r="1.8"/></g>
<path d="M-6 26Q100 96 200 46T406 30" fill="none" stroke="[ground]" stroke-width="2.5"/><g fill="[spark]"><use href="#lantern" x="52" y="68"/><use href="#lantern" x="200" y="56"/><use href="#lantern" x="342" y="42"/></g><g fill="[ground 60 spark]"><use href="#lantern" x="126" y="74"/><use href="#lantern" x="272" y="40"/></g>
<g fill="[second]"><use href="#person" x="58" y="138"/><use href="#person" x="246" y="136"/></g><g fill="[spark]"><use href="#person" x="118" y="132"/><use href="#person" x="352" y="138"/></g><g fill="[main 55 ground]"><use href="#person" x="182" y="138"/><use href="#person" x="300" y="130"/></g>
<g fill="[ground 70 spark]"><circle cx="58" cy="146" r="15"/><circle cx="182" cy="146" r="15"/><circle cx="352" cy="146" r="15"/></g><g fill="[ink 45 spark]"><circle cx="118" cy="140" r="15"/><circle cx="246" cy="144" r="15"/></g><circle cx="300" cy="138" r="15" fill="[ink 22 spark]"/>
<g fill="[ink]" opacity=".8"><path d="M43 144a15 15 0 0 1 30 0q-14-8-30 0zM103 142a15 17 0 1 1 30 0q-4-12-14-13t-16 13zM231 146q-4-20 15-20t15 20q-4-10-15-10t-15 10zM167 142a15 14 0 0 1 30 0q-18-4-30 0zM286 134a15 15 0 0 1 29 0q-8 2-12-4q-6 6-17 4zM337 146a15 16 0 1 1 30 0q-6-10-15-9t-15 9z"/></g>
<path d="M10 200h380v13H10z" fill="[ground]"/><path d="M18 213h364v42q-23 13-45.500 0t-45.500 0t-45.500 0t-45.500 0t-45.500 0t-45.500 0t-45.500 0t-45.500 0z" fill="[ground 84 second]"/>
<use href="#glass" x="92" y="200"/><use href="#glass" x="150" y="200"/><use href="#glass" x="272" y="200"/><use href="#glass" x="328" y="200"/><path d="M196 186h40q-2 14-14 14h-12q-12 0-14-14z" fill="[main]"/><g fill="[spark]"><circle cx="208" cy="183" r="6"/><circle cx="219" cy="180" r="6"/><circle cx="228" cy="184" r="5"/></g><path d="M34 200l-3-10h34l-3 10z" fill="[second 60 ink]"/><path d="M38 190q10-12 20 0z" fill="[spark 70 main]"/><path d="M358 200v-20l5-6v-8h8v8l5 6v20z" fill="[second]"/><path d="M0 268h400v32H0z" fill="[main 34 ink]"/>)svg");
	}

	constexpr auto Trades = std::to_array<Website::FNamedDrawing>({{.Name = "fields", .Pattern = Fields}, {.Name = "counter", .Pattern = Counter}, {.Name = "table", .Pattern = Table}, {.Name = "bench", .Pattern = Bench}, {.Name = "desk", .Pattern = Desk}, {.Name = "garden", .Pattern = Garden}, {.Name = "gathering", .Pattern = Gathering}});
} // namespace

Strata::TListView<const Website::FNamedDrawing> Website::TradeDrawings() noexcept
{
	return Trades;
}
