// What stands behind the words of a section (Markup.h): its colour and what that runs into, a pattern, a shape, or a picture,
// how it moves while the page does, what of it stays in sight, and where and how much it is shaded for the words on it.
#include "Drawings.h"
#include "Figures.h"
#include "Markup.h"
#include "studio/Documents.h"
#include "website/Content.h"
#include "website/Pieces.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>

using Studio::FDocument;

namespace Website
{
	namespace
	{
		std::string PatternClass(const FDocument& Section)
		{
			const std::string_view Pattern = ChoiceAt(Section, "pattern", Patterns);
			return Pattern.empty() ? std::string() : std::format(" pattern-{}", Pattern);
		}

		// What the colour of a section runs into. `fades` is how a page said it before there was a choice; what was chosen since
		// goes before it.
		std::string TintClasses(const FDocument& Section, bool bPicture)
		{
			const std::string_view Tint = ChoiceAt(Section, "mix", Tints);
			if (Tint.empty())
			{
				return FlagAt(Section, "fades") ? " fades" : "";
			}
			return bPicture ? std::string() : std::format(" mix-{} way-{} mixed-{}", Tint, ChoiceAt(Section, "mix_way", TintWays), ChoiceAt(Section, "mix_by", Strengths));
		}

		// How a picture moves behind its words. `still` is how a page said that it does not, before there was more to choose from.
		std::string DriftClass(const FDocument& Section)
		{
			const std::string_view Drift = ChoiceAt(Section, "drift", Drifts);
			if (Drift == "still" || (Drift.empty() && FlagAt(Section, "still")))
			{
				return " still";
			}
			return Drift.empty() ? std::string() : std::format(" drift-{}", Drift);
		}

		// Whether words of a piece stand on what is behind the section, and not on a ground of their own.
		bool HasWordsOnPicture(const FDocument& Item)
		{
			constexpr auto OnTheirOwn = std::to_array<std::string_view>({"card", "price", "slides", "compare", "film", "map", "line"});
			const std::string_view Type = TextAt(Item, "type");
			if (!ChoiceAt(Item, "box", BoxGrounds).empty())
			{
				return false;
			}
			if (Type == "button")
			{
				return ChoiceAt(Item, "style", ButtonStyles) == "line";
			}
			if (Type == "badge")
			{
				return ChoiceAt(Item, "fill", Fills) == "plain";
			}
			if (Type == "picture")
			{
				return !TextAt(Item, "below").empty();
			}
			if (Type == "wall")
			{
				return std::ranges::any_of(MemberOf(Item, "list"), [](const FDocument& One)
				{ return !TextAt(One, "title").empty(); });
			}
			return !IsAmong(OnTheirOwn, Type);
		}

		// Which columns the words of a section stand on: there its picture is shaded (ShadeStyles in StylesheetSections.h), as much
		// and in the colour somebody chose (PlaceStyles in StylesheetGrounds.h). A shade that was chosen and has no words to go by,
		// and one that is even all over, goes from the first column to the last.
		std::string ShadeClasses(const FDocument& Section)
		{
			const std::string_view Strength = ChoiceAt(Section, "shade", Shades);
			const std::string_view Colour = ChoiceAt(Section, "shade_in", Tints);
			if (Strength == "none")
			{
				return "";
			}
			int64_t First = Columns + 1;
			int64_t Last = 0;
			for (const FDocument& Item : MemberOf(Section, "items"))
			{
				if (HasWordsOnPicture(Item))
				{
					const int64_t Column = NumberAt(Item, "col", Columns);
					First = std::min(First, Column);
					Last = std::max(Last, Column - 1 + NumberAt(Item, "span", Columns + 1 - Column));
				}
			}
			const bool bChosen = Strength != Shades.front() || !Colour.empty();
			if (Strength == "full" || (bChosen && Last == 0))
			{
				First = 1;
				Last = Columns;
			}
			const std::string Look = bChosen ? std::format(" shade-{}{}{}", Strength, Colour.empty() ? "" : " shade-in-", Colour) : std::string();
			return Last == 0 ? std::string() : std::format(" shaded words-from-{} words-to-{}{}", First, Last, Look);
		}
	} // namespace

	std::string_view GroundOf(const FDocument& Section)
	{
		const std::string_view Background = TextAt(Section, "background");
		const bool bPicture = Background.starts_with(ArtBackground) && IsPicture(Background.substr(ArtBackground.size()));
		return bPicture ? "art" : ChoiceAt(Section, "background", Backgrounds);
	}

	FGround DrawGround(const FDocument& Section, const FDrawing& On)
	{
		const bool bPicture = GroundOf(Section) == "art";
		FGround Out{.Classes = PatternClass(Section) + TintClasses(Section, bPicture), .Html = {}};
		if (bPicture)
		{
			const std::string Drift = DriftClass(Section);
			Out.Classes += std::format(" ink-{}{}", ChoiceAt(Section, "ink", Inks), Drift) + ShadeClasses(Section);
			const std::string_view Focus = ChoiceAt(Section, "focus", SectionFocuses);
			Out.Classes += Focus.empty() ? std::string() : std::format(" view-{}", Focus);
			const std::string Picture = std::format(R"(<img class="backdrop" src="{}" alt="">)", PictureAddress(TextAt(Section, "background").substr(ArtBackground.size()), On.Theme));
			Out.Html = Drift.empty() ? Picture : std::format(R"(<div class="sight">{}</div>)", Picture); // one that reaches out of its section is cut off (DriftStyles)
		}
		else if (const std::string_view Figure = ChoiceAt(Section, "figure", SectionFigures); !Figure.empty())
		{
			const std::string_view Place = ChoiceAt(Section, "figure_at", FigurePlaces);
			Out.Classes += std::format(" figure-{}", ChoiceAt(Section, "figure_in", FigureColours));
			Out.Html = (Place == "start" ? std::string() : DrawFigure(Figure, "at-end")) + (Place == "end" ? std::string() : DrawFigure(Figure, "at-start"));
		}
		return Out;
	}
} // namespace Website
