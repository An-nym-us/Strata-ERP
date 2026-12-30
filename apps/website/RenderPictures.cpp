// The pieces that show a picture, or what a picture stands for (PieceParts.h): one by itself, several that step or stand
// beside each other, two compared, a film and a map.
#include "Figures.h"
#include "Icons.h"
#include "Markup.h"
#include "PieceParts.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"
#include "website/Content.h"
#include "website/OwnWords.h"
#include "website/Pieces.h"

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>

using Studio::Escaped;
using Studio::FDocument;

namespace Website
{
	namespace
	{
		// A text as it stands in an address.
		std::string InAddress(std::string_view Text)
		{
			std::string Out;
			for (const char Letter : Text)
			{
				const auto Byte = Strata::NumberCutTo<unsigned char>(Letter);
				Out += Byte < 0x80 && (std::isalnum(Byte) != 0 || Letter == '-' || Letter == '.') ? std::string(1, Letter) : std::format("%{:02X}", Byte);
			}
			return Out;
		}

		// Whether a picture, or every one of several, is shown whole and does not fill its place.
		bool IsWhole(const FDocument& Item)
		{
			return ChoiceAt(Item, "fit", Fits) == "whole";
		}

		// The class for the shape of a picture's place on a phone, with a blank before it. One that is shown whole has its own there
		// unless something else is said, or a sign would stand in an empty box.
		std::string PhoneClass(const FDocument& Item, bool bWhole)
		{
			const std::string_view Said = ChoiceAt(Item, "phone_shape", PhoneShapes);
			const std::string_view Shape = bWhole && Said == PhoneShapes.front() ? "own" : Said;
			return Shape == PhoneShapes.front() ? std::string() : std::format(" phone-{}", Shape);
		}

		// The attributes of a wall. What is arranged as walls always were has no class for it. One row is pushed along, by the arrows of
		// the keyboard too, so it can be stepped on; and for pictures that open large the script needs the words on its buttons.
		std::string WallAttributes(const FDocument& Item, const FDrawing& On)
		{
			const std::string_view Way = ChoiceAt(Item, "arrangement", WallWays);
			const std::string_view Gap = ChoiceAt(Item, "gap", Gaps);
			const int64_t Beside = NumberWithin(MemberOf(Item, "beside"), 0, MostBeside, 0);
			std::string Class = "wall";
			Class += Way == WallWays.front() ? std::string() : std::format(" wall-{}", Way);
			Class += Beside == 0 ? std::string() : std::format(" beside-{}", Beside);
			Class += Gap == Gaps.front() ? std::string() : std::format(" gap-{}", Gap);
			const std::string Words = FlagAt(Item, "large") ? std::format(R"( data-close="{}" data-back="{}" data-on="{}")", On.Say(EOwnWord::Close), On.Say(EOwnWord::Back), On.Say(EOwnWord::On)) : std::string();
			return std::format(R"( class="{}"{}{})", Class, Way == "row" ? R"( tabindex="0")" : "", Words);
		}
	} // namespace

	std::string DrawPicture(const FDocument& Item, const FDrawing& On)
	{
		const bool bWhole = IsWhole(Item);
		const std::string_view Shape = bWhole ? "plain" : ChoiceAt(Item, "shape", Shapes); // corners would cut what is to be whole
		const std::string_view Hover = ChoiceAt(Item, "hover", Hovers);
		const std::string_view Filter = ChoiceAt(Item, "filter", Filters);
		const std::string_view Focus = ChoiceAt(Item, "focus", Focuses);
		const std::string Behind = DrawFigure(ChoiceAt(Item, "figure", PictureFigures));
		const bool bRound = Shape == "round"; // as large as the room around it lets a circle be
		std::string Class = std::format("shape-{}{}{}{}{}{}", Shape, bWhole ? " whole" : "", Hover.empty() ? "" : " hover-", Hover, Filter.empty() ? "" : " filter-", Filter);
		Class += Focus == Focuses.front() ? std::string() : std::format(" focus-{}", Focus);
		Class += FlagAt(Item, "mirrored") ? " mirrored" : "";
		Class += bRound || !Behind.empty() ? std::string() : PhoneClass(Item, bWhole); // these two have a rule of their own there
		const std::string_view Link = TextAt(Item, "to");
		const bool bLarge = FlagAt(Item, "large");
		std::string Framed = DrawFramed({.Name = TextAt(Item, "art"), .Alt = TextAt(Item, "alt"), .Class = Class, .Link = Link, .bLarge = bLarge, .bNewTab = FlagAt(Item, "new_tab"), .Mark = "art"}, On);
		const std::string Note = Framed.empty() ? Framed : NewTabNote(Item, On);
		if (!Behind.empty() && !Framed.empty())
		{
			Framed = std::format(R"(<span class="mount{} figure-{}">{}{}</span>)", bRound ? " round-room" : "", ChoiceAt(Item, "figure_in", FigureColours), Behind, Framed);
		}
		else if (bRound && !Framed.empty())
		{
			Framed = std::format(R"(<span class="round-room">{}</span>)", Framed);
		}
		return std::format(R"(<figure class="picture"{}>{}{}{}</figure>)",
		                   bLarge && !Framed.empty() && LinkTo(Link).empty() ? Attribute("data-close", On.Own->TextOf(EOwnWord::Close)) : std::string(),
		                   Framed,
		                   Note,
		                   TagAround("figcaption", TextAt(Item, "below"), On, {}, EditMark(On, "data-label", "below")));
	}

	std::string DrawSlides(const FDocument& Item, const FDrawing& On)
	{
		std::string Out = std::format(R"(<div class="slides"{} data-back="{}" data-on="{}"><ul>)", FlagAt(Item, "moves") ? " data-moves" : "", On.Say(EOwnWord::Back), On.Say(EOwnWord::On));
		for (size_t Nth = 0; const FDocument& Line : LinesOf(Item))
		{
			const std::string Art = InLine(Nth, "art");
			Out += std::format("<li{}>{}{}</li>",
			                   LineMark(On, Nth),
			                   DrawFramed({.Name = TextAt(Line, "art"), .Alt = TextAt(Line, "alt"), .Class = IsWhole(Item) ? "whole" : "", .Link = TextAt(Line, "to"), .Mark = Art}, On),
			                   TagAround("h2", TextAt(Line, "title"), On, {}, EditMark(On, "data-label", InLine(Nth, "title"))));
			++Nth;
		}
		return Out + "</ul></div>";
	}

	std::string DrawWall(const FDocument& Item, const FDrawing& On)
	{
		const std::string Class = IsWhole(Item) ? "shape-plain hover-closer whole" : std::format("shape-{} hover-closer", ChoiceAt(Item, "shape", WallShapes)); // corners: see DrawPicture
		std::string Out = std::format("<div{}>", WallAttributes(Item, On));
		for (size_t Nth = 0; const FDocument& Line : LinesOf(Item))
		{
			const std::string Art = InLine(Nth, "art");
			Out += std::format("<figure{}>{}{}</figure>",
			                   LineMark(On, Nth),
			                   DrawFramed({.Name = TextAt(Line, "art"), .Alt = TextAt(Line, "alt"), .Class = Class, .Link = TextAt(Line, "to"), .bLarge = FlagAt(Item, "large"), .Mark = Art}, On),
			                   TagAround("figcaption", TextAt(Line, "title"), On, {}, EditMark(On, "data-label", InLine(Nth, "title"))));
			++Nth;
		}
		return Out + "</div>";
	}

	std::string DrawCompare(const FDocument& Item, const FDrawing& On)
	{
		return std::format(R"(<div class="compare" data-label-of="{}">{}{}</div>)", On.Say(EOwnWord::Compare), DrawFramed({.Name = TextAt(Item, "art"), .Alt = TextAt(Item, "alt"), .Mark = "art"}, On), DrawFramed({.Name = TextAt(Item, "art2"), .Mark = "art2"}, On));
	}

	std::string DrawFilm(const FDocument& Item, const FDrawing& On)
	{
		const bool bVimeo = ChoiceAt(Item, "from", Films) == "vimeo";
		const std::string_view Film = IsPlainId(TextAt(Item, "film")) ? TextAt(Item, "film") : std::string_view();
		const std::string Address = Film.empty() ? std::string() : std::format("{}{}", bVimeo ? "https://vimeo.com/" : "https://www.youtube.com/watch?v=", Film);
		return std::format(R"(<div class="film">{}<a{}{}><span class="play">{}</span><b{}>{}</b><small>{}</small></a></div>)",
		                   DrawFramed({.Name = TextAt(Item, "art"), .Mark = "art"}, On),
		                   LinkTo(Address),
		                   Film.empty() ? std::string_view() : InNewTab,
		                   R"(<svg viewBox="0 0 24 24" width="30" height="30" fill="currentColor" aria-hidden="true"><path d="M7 4l13 8-13 8z"/></svg>)",
		                   EditMark(On, "data-label", "title"),
		                   On.Words(TextAt(Item, "title")),
		                   On.Words(On.Own->With(EOwnWord::PlayedBy, bVimeo ? "Vimeo" : "YouTube")));
	}

	std::string DrawMap(const FDocument& Item, const FDrawing& On)
	{
		const std::string_view Place = TextAt(Item, "place");
		const std::string Asked = InAddress(Place);
		return std::format(R"(<div class="film map">{}<a{}{}><span class="play">{}</span><b{}>{}</b><small>{}</small></a></div>)",
		                   DrawFramed({.Name = TextAt(Item, "art").empty() ? "streets" : TextAt(Item, "art"), .Mark = "art"}, On),
		                   LinkTo("https://www.google.com/maps/search/?api=1&query=" + Asked),
		                   InNewTab,
		                   DrawIcon("place"),
		                   EditMark(On, "data-label", "place"),
		                   On.Words(Place),
		                   On.Say(EOwnWord::MapBy));
	}
} // namespace Website
