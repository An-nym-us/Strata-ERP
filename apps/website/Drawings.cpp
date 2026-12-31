// The drawings of the website (Drawings.h), written as patterns whose [colours] a theme fills in (Website::Painted). Those for the
// kinds of website somebody can begin with are in DrawingsOfTrades.cpp.
#include "Drawings.h"
#include "DrawingParts.h"
#include "Strata/Sdk.h"
#include "website/Theme.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

std::string Website::Framed(int Width, int Height, const std::string& Body)
{
	return std::format(R"svg(<svg xmlns="http://www.w3.org/2000/svg" width="{0}" height="{1}" viewBox="0 0 {0} {1}" preserveAspectRatio="xMidYMid slice">{2}</svg>)svg", Width, Height, Body);
}

namespace
{
	using Website::FNamedDrawing;
	using Website::Framed;

	// One bicycle, seen from its side, 200 by 120, put in its place and drawn in two colours of the theme. One to a drawing.
	std::string Bicycle(std::string_view Place, std::string_view Frame, std::string_view Line)
	{
		std::string Spokes;
		for (int Turn = 0; Turn < 180; Turn += 30)
		{
			Spokes += std::format(R"svg(<path d="M-27 0H27" transform="rotate({})"/>)svg", Turn);
		}
		return std::format(R"svg(<g transform="{0}" fill="none" stroke="[{2}]" stroke-linecap="round" stroke-linejoin="round"><defs><g id="wheel"><circle r="32" stroke-width="5"/><g stroke-width="1" opacity=".55"><circle r="27"/>{3}</g></g></defs><use href="#wheel" x="45" y="85"/><use href="#wheel" x="155" y="85"/><path d="M45 85L80 45L139 43M45 85L90 88L142 52M90 88L76 33" stroke="[{1}]" stroke-width="6"/><path d="M137 34L142 52L155 85" stroke="[{1}]" stroke-width="5"/><path d="M137 34L134 27L149 24Q157 24 155 32M66 32Q77 28 90 32" stroke-width="5.5"/><circle cx="90" cy="88" r="9" stroke-width="3"/><path d="M90 88L99 101M94 102h10" stroke-width="4"/><path d="M45 79L90 79M45 91L90 97" stroke-width="1.5"/></g>)svg",
		                   Place, Frame, Line, Spokes);
	}

	// Rolling hills under a low sun, a road, and a bicycle on it.
	std::string Hills()
	{
		std::string Trees;
		for (const auto& [Left, Foot] : {std::pair{70, 300}, std::pair{104, 292}, std::pair{690, 288}, std::pair{728, 294}, std::pair{655, 300}})
		{
			Trees += std::format(R"svg(<path d="M{} {}l19 62h-38zm-2 62h4v12h-4z"/>)svg", Left, Foot - 62);
		}
		return Framed(800, 500, R"svg(<rect width="800" height="500" fill="[second 35 ground]"/><circle cx="610" cy="135" r="68" fill="[spark]"/><path d="M0 270Q130 170 270 235T560 215T800 250V500H0z" fill="[second 65 ground]"/><path d="M0 330Q190 230 390 310T800 290V500H0z" fill="[second]"/><g fill="[main 60 second]">)svg" + Trees + R"svg(</g><path d="M0 400Q260 330 520 395T800 380V500H0z" fill="[main 80 second]"/><path d="M0 452Q300 405 800 446V500H0z" fill="[ink 75 main]"/><path d="M0 462Q300 415 800 456" stroke="[spark]" stroke-width="3" stroke-dasharray="26 20" fill="none"/>)svg" + Bicycle("translate(440 268) scale(1.4)", "spark", "ink"));
	}

	std::string Bike()
	{
		return Framed(400, 300, R"svg(<rect width="400" height="300" fill="[main 16 ground]"/><circle cx="205" cy="140" r="104" fill="[spark 70 ground]"/><ellipse cx="200" cy="246" rx="160" ry="9" fill="[ink]" opacity=".16"/>)svg" + Bicycle("translate(40 58) scale(1.6)", "main", "ink"));
	}

	// A bicycle with a box to carry things in.
	std::string Cargo()
	{
		return Framed(400, 300, R"svg(<rect width="400" height="300" fill="[spark 30 ground]"/><path d="M0 210H400V300H0z" fill="[spark 55 ground]"/><ellipse cx="200" cy="252" rx="170" ry="8" fill="[ink]" opacity=".16"/>)svg" + Bicycle("translate(30 90) scale(1.3)", "second", "ink") + R"svg(<path d="M262 128h100l-14 72h-72z" fill="[main]"/><path d="M262 128h100l-3 14H265z" fill="[main 70 ground]"/><circle cx="326" cy="222" r="29" fill="none" stroke="[ink]" stroke-width="6"/><circle cx="326" cy="222" r="5" fill="[ink]"/>)svg");
	}

	// A small bicycle under a string of flags.
	std::string Kids()
	{
		constexpr std::array<std::string_view, 3> Colours{{"main", "spark", "second"}};
		std::string Flags;
		for (size_t Nth = 0; Nth < 6; ++Nth)
		{
			Flags += std::format(R"svg(<path d="M{} {}h44l-22 36z" fill="[{}]"/>)svg", 18 + (Nth * 70), 34 + (Nth % 2 * 8), Colours.at(Nth % 3));
		}
		return Framed(400, 300, R"svg(<rect width="400" height="300" fill="[second 28 ground]"/>)svg" + Flags + R"svg(<path d="M0 34Q200 60 400 34" fill="none" stroke="[ink]" stroke-width="2"/><ellipse cx="200" cy="246" rx="120" ry="8" fill="[ink]" opacity=".16"/>)svg" + Bicycle("translate(82 110) scale(1.18)", "spark", "ink"));
	}

	// A bicycle on its stand, before a wall of tools.
	std::string Workshop()
	{
		return Framed(800, 500, R"svg(<defs><pattern id="holes" x="25" y="22" width="50" height="48" patternUnits="userSpaceOnUse"><circle cx="25" cy="24" r="3" fill="[ink]" opacity=".22"/></pattern></defs><rect width="800" height="500" fill="[main 86 ink]"/><path d="M25 22H775V262H25z" fill="url(#holes)"/><g stroke="[ground]" stroke-width="13" stroke-linecap="round" fill="none"><path d="M96 70v120M96 70l-16-18M96 70l16-18"/><path d="M160 60v96"/><path d="M160 156v40" stroke="[spark]" stroke-width="20"/><path d="M226 64l22 60-26 66M248 124l14 66"/></g><g fill="none" stroke="[spark]" stroke-width="10"><circle cx="660" cy="122" r="58"/><circle cx="660" cy="122" r="10"/></g><circle cx="560" cy="150" r="32" fill="none" stroke="[ground]" stroke-width="7" stroke-dasharray="8 6"/><path d="M0 410H800V500H0z" fill="[second 60 ink]"/><path d="M392 210V414M340 414H444" stroke="[ground]" stroke-width="14" stroke-linecap="round"/>)svg" + Bicycle("translate(238 168) scale(1.55)", "spark", "ground"));
	}

	// A house of a street, with nine windows, some of them lit.
	std::string House(int Nth, int Left, int Top, int Width)
	{
		constexpr std::array<std::string_view, 3> Colours{{"main", "second", "ink"}};
		std::string Out = std::format(R"svg(<rect x="{}" y="{}" width="{}" height="340" fill="[{} 70 ground]"/>)svg", Left, Top, Width, Colours.at(Strata::NumberAs<size_t>(Nth % 3)));
		for (int Window = 0; Window < 9; ++Window)
		{
			Out += std::format(R"svg(<rect x="{}" y="{}" width="18" height="28" fill="[ground]" opacity="{}"/>)svg", Left + 18 + (Window % 3 * (Width - 40) / 3), Top + 26 + (Window / 3 * 56), (Window + Nth) % 4 == 0 ? ".3" : ".75");
		}
		return Out;
	}

	std::string Street()
	{
		const std::string Houses = House(0, 0, 190, 120) + House(1, 120, 120, 130) + House(2, 250, 170, 110) + House(3, 360, 90, 150) + House(4, 510, 150, 120) + House(5, 630, 110, 170);
		return Framed(800, 500, R"svg(<rect width="800" height="500" fill="[spark 45 ground]"/>)svg" + Houses + R"svg(<path d="M250 330H400V430H250z" fill="[main]"/><path d="M240 330h170l12 30H228z" fill="[spark]"/><path d="M0 428H800V500H0z" fill="[ink 80 main]"/>)svg" + Bicycle("translate(480 288) scale(1.25)", "spark", "ink"));
	}

	// A chainring, a cog and a length of chain.
	std::string Parts()
	{
		std::string Arms;
		for (int Turn = 0; Turn < 360; Turn += 72)
		{
			Arms += std::format(R"svg(<path d="M135 150h50" transform="rotate({} 135 150)"/>)svg", Turn);
		}
		return Framed(400, 300, R"svg(<rect width="400" height="300" fill="[second]"/><g fill="none" stroke="[ground]" stroke-width="9"><circle cx="135" cy="150" r="72" stroke-dasharray="11 8"/><circle cx="135" cy="150" r="52"/><circle cx="135" cy="150" r="14"/></g><g stroke="[ground]" stroke-width="8">)svg" + Arms + R"svg(</g><circle cx="292" cy="112" r="42" fill="none" stroke="[spark]" stroke-width="12" stroke-dasharray="9 6"/><path d="M212 230h140" stroke="[spark]" stroke-width="16" stroke-dasharray="14 7"/>)svg");
	}

	// A map of nowhere in particular, for a place nobody looked up yet.
	std::string Streets()
	{
		return Framed(400, 300, R"svg(<rect width="400" height="300" fill="[second 22 ground]"/><path d="M-10 210Q120 150 210 190T420 120" stroke="[second 75 ground]" stroke-width="26" fill="none"/><g stroke="[ground]" stroke-width="9" fill="none"><path d="M60 -10L120 310M200 -10L230 310M330 -10L300 310M-10 70L410 40M-10 260L410 250M-10 130L410 110"/></g>)svg");
	}

	constexpr auto Drawings = std::to_array<FNamedDrawing>({{.Name = "hills", .Pattern = Hills}, {.Name = "bike", .Pattern = Bike}, {.Name = "cargo", .Pattern = Cargo}, {.Name = "kids", .Pattern = Kids}, {.Name = "workshop", .Pattern = Workshop}, {.Name = "street", .Pattern = Street}, {.Name = "parts", .Pattern = Parts}, {.Name = "streets", .Pattern = Streets}});

	// All there are, the oldest first.
	std::vector<FNamedDrawing> AllDrawings()
	{
		std::vector<FNamedDrawing> All(Drawings.begin(), Drawings.end());
		std::ranges::copy(Website::TradeDrawings(), std::back_inserter(All));
		return All;
	}

	// What gives the drawing of this name, or nothing.
	std::string (*FindPattern(std::string_view Name))()
	{
		const std::vector<FNamedDrawing> All = AllDrawings();
		const auto Found = std::ranges::find(All, Name, &FNamedDrawing::Name);
		return Found == All.end() ? nullptr : Found->Pattern;
	}
} // namespace

std::vector<std::string_view> Website::DrawingNames()
{
	std::vector<std::string_view> Names;
	std::ranges::transform(AllDrawings(), std::back_inserter(Names), &FNamedDrawing::Name);
	return Names;
}

bool Website::IsDrawing(std::string_view Name)
{
	return FindPattern(Name) != nullptr;
}

std::string Website::DrawArt(std::string_view Name, const FTheme& Theme)
{
	std::string (*const Pattern)() = FindPattern(Name);
	return Pattern != nullptr ? Painted(Pattern(), Theme) : std::string();
}

std::string_view Website::StoredPictureKey(std::string_view Name)
{
	return Name.starts_with(StoredPicture) && IsPictureKey(Name.substr(StoredPicture.size())) ? Name.substr(StoredPicture.size()) : std::string_view();
}

bool Website::IsPicture(std::string_view Name)
{
	return IsDrawing(Name) || !StoredPictureKey(Name).empty();
}

std::string Website::PictureAddress(std::string_view Name, const FTheme& Theme, const FPrivatePictures& Private)
{
	if (const std::string_view Key = StoredPictureKey(Name); !Key.empty())
	{
		return std::string(Private.Keys.contains(Key) ? std::string_view(Private.Address) : "/site/assets/picture/").append(Key);
	}
	return IsDrawing(Name) ? std::format("/site/assets/art/{}/{}.svg", ColoursInAddress(Theme), Name) : std::string();
}
