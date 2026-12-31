// The kinds of pieces a section can hold, each with what is kept of one. Checking what an editor sends (Content.cpp) goes by
// this table; drawing (RenderPieces.cpp) has a function for each kind.
#pragma once

#include <Strata/sdk/SdkChecks.h>
#include <studio/Members.h>

#include <array>
#include <cstdint>
#include <string_view>

namespace Website
{
	using Studio::EMember;
	using Studio::FChoices;
	using Studio::FMember;

	inline constexpr auto Sizes = std::to_array<std::string_view>({"mid", "big", "small"});
	inline constexpr auto Aligns = std::to_array<std::string_view>({"left", "middle", "right"});
	inline constexpr auto ButtonStyles = std::to_array<std::string_view>({"full", "line", "spark"});
	inline constexpr auto Shapes = std::to_array<std::string_view>({"rounded", "plain", "round", "leaf", "arch", "blob", "hexagon", "slant"});
	inline constexpr auto PictureFigures = std::to_array<std::string_view>({"", "blob", "slab", "offset", "frame", "dots"}); // what shows behind one (Figures.h)
	inline constexpr auto FigureColours = std::to_array<std::string_view>({"second", "main", "spark", "ground"});            // of a shape, also behind a section
	inline constexpr auto Fills = std::to_array<std::string_view>({"plain", "soft", "main", "spark"});
	inline constexpr auto Hovers = std::to_array<std::string_view>({"", "closer", "lift", "tilt"});
	inline constexpr auto Filters = std::to_array<std::string_view>({"", "grey", "warm", "soft", "dark"});
	inline constexpr auto Focuses = std::to_array<std::string_view>({"middle", "top", "bottom", "left", "right"}); // what of a picture is kept in view
	inline constexpr auto ShareWays = std::to_array<std::string_view>({"copy", "email", "WhatsApp", "Facebook", "LinkedIn", "X"});
	inline constexpr auto LineLooks = std::to_array<std::string_view>({"thin", "thick", "dots", "wave"});
	// Pictures: whether one fills its place or is shown whole, and its shape on a phone.
	inline constexpr auto Fits = std::to_array<std::string_view>({"fill", "whole"});
	inline constexpr auto PhoneShapes = std::to_array<std::string_view>({"usual", "own", "wide", "square", "tall"});
	// A wall of pictures: how they are arranged, the room between them (also between the pieces of a section), and their corners.
	inline constexpr auto WallWays = std::to_array<std::string_view>({"even", "first", "uneven", "row"});
	inline constexpr auto Gaps = std::to_array<std::string_view>({"usual", "none", "small", "large"});
	inline constexpr auto WallShapes = std::to_array<std::string_view>({"rounded", "plain"});
	inline constexpr int64_t MostBeside = 6; // pictures beside each other on a wall; 0: as many as have room
	inline constexpr auto ButtonSizes = std::to_array<std::string_view>({"usual", "small", "large"});
	// A sign that stands by itself: how large, in which colour, and what is behind it.
	inline constexpr auto SignSizes = std::to_array<std::string_view>({"mid", "small", "big", "huge"});
	inline constexpr auto SignColours = std::to_array<std::string_view>({"main", "second", "spark", "ink"});
	inline constexpr auto SignGrounds = std::to_array<std::string_view>({"none", "soft", "line", "full"});
	inline constexpr auto SignShapes = std::to_array<std::string_view>({"round", "rounded", "plain"});
	inline constexpr auto Films = std::to_array<std::string_view>({"youtube", "vimeo"});
	inline constexpr auto Places = std::to_array<std::string_view>({"Facebook", "Instagram", "LinkedIn", "Mastodon", "Pinterest", "TikTok", "WhatsApp", "X", "YouTube", "Bluesky", "Discord", "GitHub", "Reddit", "Snapchat", "Telegram", "Threads", "Vimeo", "Xing", "Other"});
	inline constexpr auto SocialLooks = std::to_array<std::string_view>({"names", "signs", "both"}); // how links to them, and the ways of sharing, are shown
	inline constexpr auto HiddenOn = std::to_array<std::string_view>({"", "phone", "desktop"});

	// What a run of words can say beside bold, slanted, marked and a link: a size beside the words around it, a colour of the look,
	// and whether a new line begins with it: one with a dot, one with a number, or words again behind a list.
	inline constexpr auto WordSteps = std::to_array<std::string_view>({"", "small", "large", "larger", "largest"});
	inline constexpr auto WordColours = std::to_array<std::string_view>({"", "main", "second", "spark"});
	inline constexpr auto LineBeginnings = std::to_array<std::string_view>({"", "dot", "number", "words"});
	inline constexpr int MostRuns = 5000; // of a text that has a limit of bytes, as a title has: one for each of them

	// What a question of a form asks for: a line, more of them, somebody's name, ..., one of a few, some of them, a yes. A line
	// of kind "step" asks nothing: what follows it is another step of the form (FormRules.h).
	inline constexpr auto QuestionKinds = std::to_array<std::string_view>({"line", "long", "name", "email", "phone", "number", "date", "one", "many", "yes", "step"});
	// When a question is asked that waits for an earlier one: its answer is a certain one, is not, is any, or there is none.
	inline constexpr auto AskedWhen = std::to_array<std::string_view>({"is", "not", "any", "none"});

	inline constexpr int64_t MostTabs = 12;

	// The member of a form that names the colleagues who are told when it is sent, by their numbers (MessageNotices.h). For editors
	// alone: neither a visitor's page nor what an assistant is told says it.
	inline constexpr std::string_view ToldMember = "tell";
	inline constexpr int64_t MostPeopleTold = 5;

	struct FPieceKind
	{
		std::string_view Type{};
		Strata::TListView<const FMember> Members{}, Line{};
	};

	// What a run of words can hold beside the words themselves ("t"). Which beginnings a text takes, its own member says
	// (`Choices` of a member of kind Words): a title takes none.
	Strata::TListView<const FMember> MembersOfRuns() noexcept;

	// Every kind there is.
	Strata::TListView<const FPieceKind> AllPieces();
	// Whether some kind of piece has words for visitors under this key.
	bool IsWordsMember(std::string_view Key);

	// The kind of that name, or null.
	const FPieceKind* FindPiece(std::string_view Type);
} // namespace Website
