// The table of the shapes (Figures.h).
#include "Figures.h"

#include <algorithm>
#include <array>
#include <format>
#include <string>
#include <string_view>

namespace
{
	struct FFigure
	{
		std::string_view Name, Box, Fit, Body;
	};

	// Those behind a section fill its height and are cut at the side the words are on; those behind a picture take the
	// picture's own proportions.
	constexpr std::string_view Tall = "0 0 600 600", ToTheSide = "xMaxYMid slice", Wide = "0 0 400 300", Stretched = "none", InTheCorner = "xMaxYMax meet";

	constexpr auto Figures = std::to_array<FFigure>({
		{.Name = "blobs", .Box = Tall, .Fit = ToTheSide, .Body = R"svg(<path d="M420 40C540 20 620 120 590 240C565 345 450 330 380 270C310 210 300 60 420 40zM500 380C580 370 640 440 600 520C560 600 440 590 420 510C405 440 440 388 500 380z"/>)svg"},
		{.Name = "rings", .Box = Tall, .Fit = ToTheSide, .Body = R"svg(<g fill="none" stroke="currentColor" stroke-width="34"><circle cx="600" cy="300" r="120"/><circle cx="600" cy="300" r="210"/><circle cx="600" cy="300" r="300"/></g>)svg"},
		{.Name = "arcs", .Box = Tall, .Fit = ToTheSide, .Body = R"svg(<circle cx="600" cy="600" r="180"/><g fill="none" stroke="currentColor" stroke-width="40"><circle cx="600" cy="600" r="300"/><circle cx="600" cy="600" r="420"/></g>)svg"},
		{.Name = "leaves", .Box = Tall, .Fit = ToTheSide, .Body = R"svg(<path transform="translate(330 560) rotate(-20)" d="M0 0C40-90 140-120 220-100C200-10 110 50 0 0z"/><path transform="translate(420 400) rotate(10)" d="M0 0C40-90 140-120 220-100C200-10 110 50 0 0z"/><path transform="translate(470 230) rotate(-35)" d="M0 0C40-90 140-120 220-100C200-10 110 50 0 0z"/>)svg"},
		{.Name = "steps", .Box = Tall, .Fit = ToTheSide, .Body = R"svg(<path d="M480 0h120v600H480zM360 200h120v400H360zM240 400h120v200H240z"/>)svg"},
		{.Name = "rays", .Box = Tall, .Fit = ToTheSide, .Body = R"svg(<path d="M600 600L0 480V360zM600 600L60 180L160 80zM600 600L300 0H420zM600 600L540 0H600z"/>)svg"},
		{.Name = "blob", .Box = Wide, .Fit = Stretched, .Body = R"svg(<path d="M205 8C300-4 396 50 394 150C392 250 300 298 200 294C90 290 6 240 8 140C10 50 110 20 205 8z"/>)svg"},
		{.Name = "slab", .Box = Wide, .Fit = Stretched, .Body = R"svg(<path d="M14 40L380 6L392 262L26 294z"/>)svg"},
		{.Name = "offset", .Box = Wide, .Fit = Stretched, .Body = R"svg(<path d="M44 34H400V300H44z"/>)svg"},
		{.Name = "frame", .Box = Wide, .Fit = Stretched, .Body = R"svg(<path d="M34 26H392V292H34z" fill="none" stroke="currentColor" stroke-width="10"/>)svg"},
		// Lines in dashes without length, whose round ends are the dots.
		{.Name = "dots", .Box = Wide, .Fit = InTheCorner, .Body = R"svg(<path d="M13 18h374M13 40h374M13 62h374M13 84h374M13 106h374M13 128h374M13 150h374M13 172h374M13 194h374M13 216h374M13 238h374M13 260h374M13 282h374" stroke="currentColor" stroke-width="8" stroke-linecap="round" stroke-dasharray="0 22"/>)svg"},
	});
} // namespace

std::string Website::DrawFigure(std::string_view Name, std::string_view Place)
{
	const auto Found = std::ranges::find(Figures, Name, &FFigure::Name);
	return Found == Figures.end() ? std::string() : std::format(R"(<svg class="figure{}{}" viewBox="{}" preserveAspectRatio="{}" fill="currentColor" aria-hidden="true">{}</svg>)", Place.empty() ? "" : " ", Place, Found->Box, Found->Fit, Found->Body);
}
