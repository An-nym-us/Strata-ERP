// A page of the website drawn in one of its languages, with all that apps bring to it: for a visitor, for its editor, and to
// find out before something is published whether every page it is seen on stays short enough to be given out.
#pragma once

#include "Brought.h"
#include "Languages.h"
#include "Render.h"

#include <Strata/Sdk.h>

#include <cstddef>
#include <string>
#include <string_view>

namespace Website
{
	// A page as it was written, what all pages share, and the kinds of pieces both may have. None of them is ever null.
	struct FArranged
	{
		const Studio::FDocument* Content = nullptr;
		const Studio::FDocument* Site = nullptr;
		FKindsAsked* Kinds = nullptr;
	};

	FAsked AskedOf(const Strata::FEnv& Env, const Studio::FDocument& Site, const FPlace& Place, std::string_view Query);

	// What visitors and search engines are told of a page of the website, beside what stands on it.
	FPageFrame FrameOf(const Strata::FRecordset& Page);

	// A page in one of the languages of the website: `Frame` says what the page is called, `Asked` where it stands in the first
	// one, and the language it is drawn in, none for the first. Whoever reads it finds nothing in the menu of a page they may not
	// open (Opening.h). FPageTooLong where it gets longer than `Frame` says.
	FDrawnPage DrawIn(const Strata::FEnv& Env, const FAsked& Asked, const FArranged& Written, FPageFrame Frame);

	// What is said where there is no page, in the language of the address. `Longest`: bytes it may have.
	FDrawnPage MissingPage(const Strata::FEnv& Env, const Studio::FDocument& Site, FAsked Asked, FKindsAsked& Kinds, size_t Longest = LongestShown);

	// Refuses what is to be published where a page gets too long by it, in any of its languages: the content of this page, ...
	void RequireShortPage(const Strata::FEnv& Env, const Strata::FRecordset& Page, const Studio::FDocument& Content);
	// ... and what all pages share.
	void RequireShortPages(const Strata::FEnv& Env, const Studio::FDocument& Site);
} // namespace Website
