// The kinds of pieces a section can hold, each with what is kept of one. Checking what an editor sends (Content.cpp) goes by
// this table; drawing (RenderPieces.cpp) has a function for each kind.
#pragma once

#include <Strata/sdk/SdkChecks.h>

#include <array>
#include <cstdint>
#include <string_view>

namespace Website
{
	using FChoices = Strata::TListView<const std::string_view>; // the first is what counts where nothing is said

	inline constexpr auto Sizes = std::to_array<std::string_view>({"mid", "big", "small"});
	inline constexpr auto Aligns = std::to_array<std::string_view>({"left", "middle", "right"});
	inline constexpr auto ButtonStyles = std::to_array<std::string_view>({"full", "line", "spark"});
	inline constexpr auto Shapes = std::to_array<std::string_view>({"rounded", "plain", "round", "leaf", "arch"});
	inline constexpr auto Fills = std::to_array<std::string_view>({"plain", "soft", "main", "spark"});
	inline constexpr auto Hovers = std::to_array<std::string_view>({"", "closer", "lift", "tilt"});
	inline constexpr auto Filters = std::to_array<std::string_view>({"", "grey", "warm", "soft", "dark"});
	inline constexpr auto Focuses = std::to_array<std::string_view>({"middle", "top", "bottom", "left", "right"}); // what of a picture is kept in view
	inline constexpr auto ShareWays = std::to_array<std::string_view>({"copy", "email", "WhatsApp", "Facebook", "LinkedIn", "X"});
	inline constexpr auto LineLooks = std::to_array<std::string_view>({"thin", "thick", "dots", "wave"});
	inline constexpr auto Films = std::to_array<std::string_view>({"youtube", "vimeo"});
	inline constexpr auto Places = std::to_array<std::string_view>({"Facebook", "Instagram", "LinkedIn", "Mastodon", "Pinterest", "TikTok", "WhatsApp", "X", "YouTube"});
	inline constexpr auto HiddenOn = std::to_array<std::string_view>({"", "phone", "desktop"});

	// What a question of a form asks for: a line, more of them, somebody's name, ..., one of a few, some of them, a yes.
	inline constexpr auto QuestionKinds = std::to_array<std::string_view>({"line", "long", "name", "email", "phone", "number", "date", "one", "many", "yes"});

	inline constexpr int64_t MostTabs = 12;

	// What a member of a piece is.
	enum class EMember : uint8_t
	{
		Words,   // text in runs, each of which can be bold, slanted, marked or a link
		Label,   // a line of plain text
		Long,    // plain text of several lines
		Link,    // where it leads, or nowhere
		Picture, // the name of a picture, or none
		Icon,    // one of ours, or none
		Choice,  // one of a few words
		Number,  // a whole number from `Least` to `Most`
		Flag,
		Code,   // letters, digits, "_" and "-", as film sites name a film
		Moment, // "2027-01-31 18:00", or none
		Cells,  // a list of labels, `Most` of them at the most
		Texts,  // translations by language: {"fr": {"Good morning": "Bonjour"}}
		Lines,  // a list of objects, each with the members of the kind's Line, `Most` of them at the most
	};
	struct FMember
	{
		std::string_view Key;
		EMember Kind;
		int64_t Least = 0, Most = 0;
		FChoices Choices = {};
	};
	struct FPieceKind
	{
		std::string_view Type;
		Strata::TListView<const FMember> Members, Line = {};
	};

	// Whether some kind of piece has words for visitors under this key.
	bool IsWordsMember(std::string_view Key);

	// The kind of that name, or null.
	const FPieceKind* FindPiece(std::string_view Type);
} // namespace Website
