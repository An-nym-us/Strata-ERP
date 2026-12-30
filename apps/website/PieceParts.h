// What the files that draw the pieces of a page share (RenderPieces.cpp, RenderPictures.cpp, RenderControls.cpp): the inside
// of each kind that is drawn beside the table of them (DrawPiece in RenderPieces.cpp), and how all of them read an item.
#pragma once

#include "Markup.h"

#include <studio/Documents.h>

#include <format>
#include <string>
#include <string_view>

namespace Website
{
	inline const Studio::FDocument& LinesOf(const Studio::FDocument& Item)
	{
		return MemberOf(Item, "list");
	}
	inline std::string AlignOf(const Studio::FDocument& Item)
	{
		return std::format("align-{}", ChoiceAt(Item, "align", Aligns));
	}

	// Pictures (RenderPictures.cpp).
	std::string DrawPicture(const Studio::FDocument& Item, const FDrawing& On);
	std::string DrawSlides(const Studio::FDocument& Item, const FDrawing& On);
	std::string DrawWall(const Studio::FDocument& Item, const FDrawing& On);
	std::string DrawCompare(const Studio::FDocument& Item, const FDrawing& On);
	std::string DrawFilm(const Studio::FDocument& Item, const FDrawing& On);
	std::string DrawMap(const Studio::FDocument& Item, const FDrawing& On);

	// Buttons, signs and links (RenderControls.cpp).
	std::string DrawButton(const Studio::FDocument& Item, const FDrawing& On);
	std::string DrawSign(const Studio::FDocument& Item, const FDrawing& On);
	std::string DrawTicks(const Studio::FDocument& Item, const FDrawing& On);
	std::string DrawSocial(const Studio::FDocument& Item, const FDrawing& On);
	std::string DrawShare(const Studio::FDocument& Item, const FDrawing& On);
} // namespace Website
