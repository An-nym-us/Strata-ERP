// How the whole website looks: its colours, letters, corners and room, which every page wears; and painting a text with them.
#pragma once

#include <studio/Documents.h>

#include <array>
#include <string>
#include <string_view>

namespace Website
{
	// The letters a website can be written in, all of them on the computer of whoever reads: nothing is fetched for them.
	struct FLetters
	{
		std::string_view Key, Family;
	};
	inline constexpr auto Fonts = std::to_array<FLetters>({
		{.Key = "segoe", .Family = "'Segoe UI', system-ui, sans-serif"},
		{.Key = "georgia", .Family = "Georgia, serif"},
		{.Key = "arial", .Family = "Arial, Helvetica, sans-serif"},
		{.Key = "arialblack", .Family = "'Arial Black', Arial, sans-serif"},
		{.Key = "verdana", .Family = "Verdana, Geneva, sans-serif"},
		{.Key = "trebuchet", .Family = "'Trebuchet MS', sans-serif"},
		{.Key = "palatino", .Family = "'Palatino Linotype', Palatino, serif"},
		{.Key = "times", .Family = "'Times New Roman', Times, serif"},
		{.Key = "cambria", .Family = "Cambria, Georgia, serif"},
		{.Key = "bahnschrift", .Family = "Bahnschrift, 'DIN Alternate', sans-serif"},
		{.Key = "franklin", .Family = "'Franklin Gothic Medium', Arial, sans-serif"},
		{.Key = "century", .Family = "'Century Gothic', 'Segoe UI', sans-serif"},
	});

	inline constexpr int64_t MostCorner = 40, LeastRoom = 16, MostRoom = 96; // pixels

	// Colours are written #rrggbb. As it stands here, the look a website begins with.
	struct FTheme
	{
		std::string Main = "#1f5c4a", Second = "#8fb996", Spark = "#f2b441", Ground = "#fbf7ee", Ink = "#1b2a26";
		std::string Heading = "georgia", Text = "segoe"; // of Fonts
		int64_t Corner = 14, Room = 48;
	};

	// Whether a text is a colour as a theme writes it, with small letters.
	constexpr bool IsColour(std::string_view Text) noexcept
	{
		return Text.size() == 7 && Text.front() == '#' && Text.find_first_not_of("0123456789abcdef", 1) == std::string_view::npos; // untested: the digits of a colour, as one reads them
	}
	bool IsFont(std::string_view Key);

	// The theme a website's content describes. What it says that no theme can have is as in a new one.
	FTheme ThemeFrom(const Studio::FDocument& Written);

	// The part of an address that says the colours of a theme, "1f5c4a-8fb996-f2b441-fbf7ee-1b2a26", and all of it:
	// "1f5c4a-8fb996-f2b441-fbf7ee-1b2a26-georgia-segoe-14-48". So a drawing or a stylesheet is the same for good at its
	// address, and a draft is drawn like what is published.
	std::string ColoursInAddress(const FTheme& Theme);
	std::string ThemeInAddress(const FTheme& Theme);
	// The other way round; false for what is none.
	bool ReadColours(std::string_view Written, FTheme& Theme);
	bool ReadTheme(std::string_view Written, FTheme& Theme);

	// A pattern of ours with every [name] put in as the theme has it (main, second, spark, ground, ink, white, black, heading,
	// text, corner, room), and every [second 35 ground] as that mixture: 35 parts of a hundred of the first, the rest of the
	// other. [on main] is the colour words have on it, light or dark, whichever is read better.
	std::string Painted(std::string_view Pattern, const FTheme& Theme);

	// How well one colour is read on another, from 1 for not at all to 21 (WCAG 2); words need 4.5.
	inline constexpr double Readable = 4.5;
	double ContrastOf(std::string_view One, std::string_view Other);

	// As much of `To` in `From` as lets words of this colour be read on it, and on every step between the two; empty where they
	// can be read on nothing that one would see.
	std::string ReadableMix(std::string_view From, std::string_view To, std::string_view Words);
	// A colour of the look for words on this ground: as near to it as can be read there, at the last the words' own colour.
	std::string ReadableWords(std::string_view Colour, std::string_view Words, std::string_view Ground);
	// A slight shade of `From`, darker or lighter, on which words of this colour are read better.
	std::string ShadeAwayFrom(std::string_view From, std::string_view Words);

	// Whether words are lighter than the page they stand on.
	bool IsDark(const FTheme& Theme);
} // namespace Website
