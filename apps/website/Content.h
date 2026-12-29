// What the website may hold: pages made of sections, with pieces (Pieces.h) on their grid of twelve columns; and what every
// page shares, its theme (Theme.h), header, menu and footer. What is written is checked against this, and the renderer
// (Render.h) takes the first choice of a list for one it does not know.
#pragma once

#include "Pieces.h"

#include <studio/Documents.h>

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace Website
{
	inline constexpr auto Backgrounds = std::to_array<std::string_view>({"ground", "soft", "main", "spark", "dark"}); // or "art:" and a picture
	inline constexpr auto Rooms = std::to_array<std::string_view>({"normal", "small", "large"});
	inline constexpr auto Edges = std::to_array<std::string_view>({"", "wave", "slant", "hills"});
	inline constexpr auto Appearances = std::to_array<std::string_view>({"", "rise", "fade", "side"});
	inline constexpr auto Patterns = std::to_array<std::string_view>({"", "dots", "lines", "squares", "zigzag", "rings"});
	// When a section opens as a window over the page: after a while, near the end of the page, by a link to it, or at once,
	// to be agreed to before anything else is seen.
	inline constexpr auto Windows = std::to_array<std::string_view>({"", "wait", "end", "link", "age"});
	inline constexpr int64_t LongestWait = 600;                                      // seconds
	inline constexpr auto Inks = std::to_array<std::string_view>({"light", "dark"}); // of words on a picture
	inline constexpr auto Headers = std::to_array<std::string_view>({"side", "middle", "bare"});

	inline constexpr std::string_view ArtBackground = "art:";
	inline constexpr int64_t Columns = 12, LastRow = 60, MostRows = 30; // MostRows: of one item
	inline constexpr int64_t MostOnPhone = 200;                         // the last place an item can have on a phone
	inline constexpr int MostContents = 3;                              // lists of headings on a page: each repeats them all

	// A page that holds nothing yet.
	inline constexpr std::string_view EmptyContent = R"({"sections": []})";

	inline bool IsAmong(FChoices Choices, std::string_view Word)
	{
		return std::ranges::find(Choices, Word) != Choices.end();
	}

	// The member of a document, or nothing (null) where there is none. It is not copied: what is asked may be nested without end.
	const Studio::FDocument& MemberOf(const Studio::FDocument& Document, std::string_view Key);

	// The text a document is, empty where it is none.
	std::string_view TextIn(const Studio::FDocument& Document) noexcept;

	// The whole number a document is, `Otherwise` where it is none from `Least` to `Most`.
	int64_t NumberWithin(const Studio::FDocument& Document, int64_t Least, int64_t Most, int64_t Otherwise);

	// "2027-01-31 18:00": a day there is, and a time of it.
	bool IsMoment(std::string_view Text);

	// What a question of a form offers to choose from: the lines of its "choices" that say something, their white space as a
	// browser sends it back, one space for each run of it.
	std::vector<std::string> ChoicesOf(const Studio::FDocument& Question);

	// 1 to 40 letters, digits, "_" and "-".
	bool IsPlainId(std::string_view Text);

	// Whether a link goes where one may: "/path" of this server, "#id", http(s)://, mailto: or tel:.
	bool IsSafeLink(std::string_view Link);

	// Whether a page can stand at this address: "" for the front page, else parts of [a-z0-9-] joined by "/", the first of
	// which is not "assets".
	bool IsPagePath(std::string_view Path);

	// Refuses what a page, or what all pages share, cannot hold, saying where and what.
	void RequireContent(const Studio::FDocument& Content);
	void RequireSite(const Studio::FDocument& Site);
} // namespace Website
