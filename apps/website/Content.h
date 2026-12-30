// What the website may hold: pages made of sections, with pieces (Pieces.h) on their grid of twelve columns; and what every
// page shares, its theme (Theme.h), header, menu and footer. What is written is checked against this, and the renderer
// (Render.h) takes the first choice of a list for one it does not know.
#pragma once

#include "Pieces.h"

#include <studio/Documents.h>

#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace Website
{
	class FBroughtKinds; // BroughtKinds.h

	inline constexpr auto Backgrounds = std::to_array<std::string_view>({"ground", "soft", "main", "spark", "dark"}); // or "art:" and a picture
	inline constexpr auto Rooms = std::to_array<std::string_view>({"normal", "small", "large"});
	inline constexpr auto Edges = std::to_array<std::string_view>({"", "wave", "slant", "hills"});
	// How a section or a piece comes into view, how strongly, and how long after it was first seen, in tenths of a second.
	inline constexpr auto Appearances = std::to_array<std::string_view>({"", "rise", "drop", "side", "far", "grow", "fade"});
	inline constexpr auto Strengths = std::to_array<std::string_view>({"usual", "little", "much"});
	inline constexpr int64_t LongestDelay = 20;
	// The colour of the look a section's own runs into, and which way.
	inline constexpr auto Tints = std::to_array<std::string_view>({"", "main", "second", "spark", "ground"});
	inline constexpr auto TintWays = std::to_array<std::string_view>({"down", "corner", "middle"});
	// The shape behind a section's words (Figures.h), and on which side it stands.
	inline constexpr auto SectionFigures = std::to_array<std::string_view>({"", "blobs", "rings", "arcs", "leaves", "steps", "rays"});
	inline constexpr auto FigurePlaces = std::to_array<std::string_view>({"end", "start", "both"});
	// How the picture behind a section moves while the page does: with it, slower, or not at all.
	inline constexpr auto Drifts = std::to_array<std::string_view>({"", "little", "much", "still"});
	inline constexpr auto Patterns = std::to_array<std::string_view>({"", "dots", "lines", "squares", "zigzag", "rings"});
	// When a section opens as a window over the page: after a while, near the end of the page, by a link to it, or at once,
	// to be agreed to before anything else is seen.
	inline constexpr auto Windows = std::to_array<std::string_view>({"", "wait", "end", "link", "age"});
	inline constexpr int64_t LongestWait = 600;                                      // seconds
	inline constexpr auto Inks = std::to_array<std::string_view>({"light", "dark"}); // of words on a picture
	inline constexpr auto Headers = std::to_array<std::string_view>({"side", "middle", "bare"});

	// Whether who comes for the first time is led to the language of their browser, or sees the one the pages are written in.
	inline constexpr auto FirstVisits = std::to_array<std::string_view>({"browser", "written"});

	// How high a section is at the least, in parts of the screen, where its content stands in it then, and how wide that is.
	inline constexpr auto Heights = std::to_array<std::string_view>({"", "half", "most", "whole"});
	inline constexpr auto Stands = std::to_array<std::string_view>({"middle", "top", "bottom"});
	inline constexpr auto Widths = std::to_array<std::string_view>({"page", "narrow", "wide", "edge"});
	inline constexpr int64_t MostRoomStep = 8; // the steps of the room above and below a section, from none to most
	// The shade between a section's picture and its words, and what of the picture stays in sight.
	inline constexpr auto Shades = std::to_array<std::string_view>({"usual", "none", "little", "much", "full"});
	inline constexpr auto SectionFocuses = std::to_array<std::string_view>({"", "middle", "top", "bottom", "left", "right"});
	// Every piece: where it stands in a place higher than itself, and the box behind it: its ground, line, corners, shadow and room.
	inline constexpr auto ItemStands = std::to_array<std::string_view>({"", "top", "middle", "bottom"});
	inline constexpr auto BoxGrounds = std::to_array<std::string_view>({"", "ground", "soft", "main", "spark", "dark"});
	inline constexpr auto BoxLines = std::to_array<std::string_view>({"", "thin", "thick"});
	inline constexpr auto BoxCorners = std::to_array<std::string_view>({"", "square", "little", "much"});
	inline constexpr auto BoxShadows = std::to_array<std::string_view>({"", "soft", "strong"});
	inline constexpr auto BoxRooms = std::to_array<std::string_view>({"", "none", "small", "large"});
	inline constexpr auto LogoSizes = std::to_array<std::string_view>({"usual", "small", "large"}); // of the header's picture, where it is shown whole

	inline constexpr std::string_view ArtBackground = "art:";
	inline constexpr int64_t MostOnPhone = 200; // the last place an item can have on a phone
	inline constexpr int MostContents = 3;      // lists of headings on a page: each repeats them all

	// A page that holds nothing yet.
	inline constexpr std::string_view EmptyContent = R"({"sections": []})";

	// What pages share with everything else Studio arranges (studio/Members.h and Grid.h).
	using Studio::Columns;
	using Studio::IsAmong;
	using Studio::IsPlainId;
	using Studio::LastRow;
	using Studio::MostRows;
	using Studio::NumberWithin;
	using Studio::TextIn;
	inline const Studio::FDocument& MemberOf(const Studio::FDocument& Document, std::string_view Key)
	{
		return Studio::MemberAt(Document, Key);
	}

	// "2027-01-31 18:00": a day there is, and a time of it.
	bool IsMoment(std::string_view Text);

	// What a question of a form offers to choose from: the lines of its "choices" that say something, their white space as a
	// browser sends it back, one space for each run of it.
	std::vector<std::string> ChoicesOf(const Studio::FDocument& Question);

	// Whether a link goes where one may: "/path" of this server, "#id", http(s)://, mailto: or tel:.
	bool IsSafeLink(std::string_view Link);

	// Whether a page can stand at this address: "" for the front page, else parts of [a-z0-9-] joined by "/", the first of
	// which is not "assets".
	bool IsPagePath(std::string_view Path);

	// What every section can say beside its background and its pieces, and every piece beside its place and what its kind has.
	struct FCommonMembers
	{
		Strata::TListView<const FMember> Shown; // to whom, when and where on a phone it is shown: people alone say that (PageChanges.h)
		Strata::TListView<const FMember> Looks; // how it looks and comes into view
	};
	FCommonMembers MembersOfSections();
	FCommonMembers MembersOfPieces();

	// Whether every piece can have a member of this name, whatever its kind: where it stands, and how it comes into view.
	bool IsMemberOfAll(std::string_view Key);

	// The keys of pictures people added, each with the place that names it first, in words: "Section 1, item 2".
	using FNamedPictures = std::map<std::string, std::string, std::less<>>;

	// Refuses what a page, or what all pages share, cannot hold, saying where and what. `Kinds`: the pieces other apps bring. One
	// whose app is not there any more is taken as it is, so that the page can still be changed; it only has to be plain and small.
	// Gives the pictures people added which it names. Whether they are there is asked where something is kept (RequirePictures).
	FNamedPictures RequireContent(const Studio::FDocument& Content, const FBroughtKinds& Kinds);
	FNamedPictures RequireSite(const Studio::FDocument& Site, const FBroughtKinds& Kinds);
	// The same for one piece by itself.
	void RequirePiece(const Studio::FDocument& Item, const FBroughtKinds& Kinds);
} // namespace Website
