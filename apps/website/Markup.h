// Writing a page of the website as HTML: what its pieces (RenderPieces.cpp), its header and footer (RenderFrame.cpp) and the
// page around them (Render.cpp) share. Nothing given is trusted: every text is escaped, and an odd value is as a missing one.
#pragma once

#include "Content.h"
#include "Render.h"
#include "Theme.h"

#include <algorithm>
#include <format>
#include <string>
#include <string_view>

namespace Website
{
	// What everything on one page is drawn with.
	struct FDrawing
	{
		FTheme Theme;
		bool bForEditor = false;                          // whether sections, pieces and words are marked for the editor to find them
		const Studio::FDocument* Page;                    // the content of the page
		std::string_view Path;                            // where the page stands
		Strata::TListView<const FPageLanguage> Languages; // it is to be had in
		std::string_view Front;                           // the address of the front page, in the language of this one
		mutable int Counted = 0;                          // gives names to what needs one of its own on the page
	};

	inline std::string_view TextAt(const Studio::FDocument& Object, std::string_view Key)
	{
		return TextIn(MemberOf(Object, Key));
	}
	inline bool FlagAt(const Studio::FDocument& Object, std::string_view Key)
	{
		return MemberOf(Object, Key) == Studio::FDocument(true);
	}
	// One of a few words, the first of them where the page says none that is known.
	inline std::string_view ChoiceAt(const Studio::FDocument& Object, std::string_view Key, FChoices Choices)
	{
		const std::string_view Word = TextAt(Object, Key);
		return IsAmong(Choices, Word) ? Word : Choices.at(0);
	}
	inline int64_t NumberAt(const Studio::FDocument& Object, std::string_view Key, int64_t Most)
	{
		const Studio::FDocument& Member = MemberOf(Object, Key);
		return std::clamp<int64_t>(Member.is_number_integer() ? Member.get<int64_t>() : 1, 1, Most);
	}

	// ` name="value"`, or nothing for a value that is empty.
	inline std::string Attribute(std::string_view Name, std::string_view Value)
	{
		return Value.empty() ? std::string() : std::format(" {}=\"{}\"", Name, Studio::Escaped(Value));
	}
	inline std::string LinkTo(std::string_view Address)
	{
		return Attribute("href", IsSafeLink(Address) ? Address : std::string_view());
	}
	// `<tag class="...">text</tag>` for a text there is, nothing for an empty one.
	std::string TagAround(std::string_view Tag, std::string_view Text, std::string_view Class = {});

	std::string TextWithBreaks(std::string_view Text);
	// The runs of a text: bold, slanted, marked, links.
	std::string DrawRuns(const Studio::FDocument& Runs);

	// A picture in a frame it fills, whatever its own shape; nothing for a name that is none. `Class`: of the frame. With a
	// link it leads there; `Large`: a click shows it large (Script.cpp).
	struct FFramed
	{
		std::string_view Name, Alt = {}, Class = {}, Link = {};
		bool bLarge = false;
	};
	std::string DrawFramed(const FFramed& Picture, const FDrawing& On);

	// The inside of one piece, empty for a kind there is none of.
	std::string DrawPiece(const Studio::FDocument& Item, const FDrawing& On);

	// Sections below each other. `After`: the background of what follows the last of them, for its lower edge.
	std::string DrawSections(const Studio::FDocument& Sections, std::string_view After, const FDrawing& On);

	// The notice, name, menu and button above every page, and what stands under it.
	std::string DrawHeader(const Studio::FDocument& Site, const FDrawing& On);
	std::string DrawFooter(const Studio::FDocument& Site, const FDrawing& On);
} // namespace Website
