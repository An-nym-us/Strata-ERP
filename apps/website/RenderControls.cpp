// The pieces somebody presses or that stand under a sign (PieceParts.h): a button, a list with a sign before each line, links
// to where the owner is elsewhere, and the buttons that share a page.
#include "Icons.h"
#include "Markup.h"
#include "PieceParts.h"
#include "SocialSigns.h"
#include "studio/Documents.h"
#include "website/Content.h"
#include "website/OwnWords.h"
#include "website/Pieces.h"

#include <cstddef>
#include <format>
#include <string>
#include <string_view>

using Studio::FDocument;

namespace Website
{
	namespace
	{
		// The class for what an object says under a key, with a blank before it. None for the first word of the list: that is how it looks
		// without a class.
		std::string ClassOf(const FDocument& Object, std::string_view Key, FChoices Choices, std::string_view Start)
		{
			const std::string_view Word = ChoiceAt(Object, Key, Choices);
			return Word == Choices.at(0) ? std::string() : std::format(" {}-{}", Start, Word);
		}

		// One button. `Classes`: behind those every button has, each with a blank before it; `Marks`: of the line it is said in; `Path`: of
		// its words (EditMark). Words that share the link with a sign get an element of their own to be typed in.
		std::string DrawOneButton(const FDocument& Says, std::string_view Classes, std::string_view Marks, std::string_view Path, const FDrawing& On)
		{
			const std::string Sign = DrawIcon(TextAt(Says, "icon"));
			const std::string_view Label = TextAt(Says, "label");
			std::string Start = std::format(R"(<a class="button {}{}{}"{}{})", ChoiceAt(Says, "style", ButtonStyles), Classes, Sign.empty() ? "" : " with-icon", LinkOf(Says), Marks);
			if (Sign.empty())
			{
				return std::format("{}{}>{}{}</a>", Start, EditMark(On, "data-label", Path), On.Words(Label), NewTabNote(Says, On));
			}
			const std::string Words = MarkedWords(On, "data-label", Path, Label);
			const bool bBehind = FlagAt(Says, "icon_after");
			return std::format("{}>{}{}{}</a>", Start, bBehind ? Words : Sign, bBehind ? Sign : Words, NewTabNote(Says, On));
		}

		// What a link of a list, or a button for sharing, shows: its words, its sign and nothing but words that are read out, or both.
		std::string InLooks(std::string_view Looks, std::string_view Sign, const std::string& Words)
		{
			return Looks == "names" ? Words : std::format("{}<span{}>{}</span>", Sign, Looks == "signs" ? R"( class="unseen")" : "", Words);
		}
		std::string ListClasses(const FDocument& Item)
		{
			return std::format("social {}{}", AlignOf(Item), ClassOf(Item, "looks", SocialLooks, "social"));
		}

		// What a link is called that says nothing of it: whose computer it leads to, or else the address without its beginning.
		std::string_view NameInLink(std::string_view Address)
		{
			if (!IsSafeLink(Address))
			{
				return {};
			}
			if (const size_t Behind = Address.find("://"); Behind != std::string_view::npos && Address.starts_with("http"))
			{
				Address.remove_prefix(Behind + 3);
				Address = Address.substr(0, Address.find_first_of("/?#"));
				Address.remove_prefix(Address.rfind('@') + 1); // who somebody says to be there is not where it leads
				return Address.starts_with("www.") ? Address.substr(4) : Address;
			}
			Address.remove_prefix(Address.starts_with("mailto:") || Address.starts_with("tel:") ? Address.find(':') + 1 : 0);
			return Address.substr(0, Address.find('?'));
		}

		// One link to where the owner is elsewhere, nothing where nobody could say what it is. For the editor it is drawn all the same: the
		// lines of a piece are counted there.
		std::string DrawElsewhere(const FDocument& Line, const FDocument& Item, size_t Nth, const FDrawing& On)
		{
			const std::string_view Place = ChoiceAt(Line, "site", Places);
			const std::string_view Looks = ChoiceAt(Item, "looks", SocialLooks);
			const std::string_view To = TextAt(Line, "to");
			const std::string_view Said = Place == Places.back() ? TextAt(Line, "title") : std::string_view();
			std::string_view Name = Place != Places.back() ? Place : NameInLink(To);
			if (!Said.empty())
			{
				Name = Said;
			}
			if (Name.empty())
			{
				if (!On.bForEditor)
				{
					return "";
				}
				Name = Place;
			}
			// Words nobody sees are not typed on the page.
			const std::string Words = Said.empty() || Looks == "signs" ? On.Words(Name) : MarkedWords(On, "data-label", InLine(Nth, "title"), Name);
			const FDocument Leads{{"to", To}, {"new_tab", FlagAt(Item, "new_tab")}}; // one word of the piece counts for all of its links
			const bool bNewTab = FlagAt(Item, "new_tab") && OpensPage(To);
			return std::format(R"(<li{}><a{}{} rel="me{}">{}{}</a></li>)",
			                   LineMark(On, Nth),
			                   LinkTo(To),
			                   bNewTab ? R"( target="_blank")" : "",
			                   bNewTab ? " noopener" : "",
			                   InLooks(Looks, DrawSocialSign(Place), Words),
			                   NewTabNote(Leads, On));
		}

		// What the button for a way of sharing says, and its sign.
		std::string ShareLabel(std::string_view Way, const FOwnWords& Own)
		{
			if (Way == "copy")
			{
				return Own.TextOf(EOwnWord::CopyLink);
			}
			return Way == "email" ? Own.TextOf(EOwnWord::ByEmail) : std::string(Way);
		}
		std::string ShareSign(std::string_view Way)
		{
			if (Way == "copy")
			{
				return DrawIcon("link");
			}
			return Way == "email" ? DrawIcon("mail") : DrawSocialSign(Way);
		}
	} // namespace

	// A button alone, or with up to two beside it: size, width and side count for all of them then. One beside it without words is
	// drawn for the editor alone, as a place to write them.
	std::string DrawButton(const FDocument& Item, const FDrawing& On)
	{
		const std::string ForAll = std::format("{}{}", ClassOf(Item, "size", ButtonSizes, "button"), FlagAt(Item, "wide") ? " button-wide" : "");
		std::string Beside;
		for (size_t Nth = 0; const FDocument& Line : LinesOf(Item))
		{
			if (On.bForEditor || !TextAt(Line, "label").empty())
			{
				Beside += DrawOneButton(Line, ForAll, LineMark(On, Nth), InLine(Nth, "label"), On);
			}
			++Nth;
		}
		if (Beside.empty())
		{
			return DrawOneButton(Item, std::format(" {}{}", AlignOf(Item), ForAll), {}, "label", On);
		}
		return std::format(R"(<div class="buttons {}">{}{}</div>)", AlignOf(Item), DrawOneButton(Item, ForAll, {}, "label", On), Beside);
	}

	// A sign that stands by itself, with what is behind it and where it leads; nothing where there is no such sign.
	std::string DrawSign(const FDocument& Item, const FDrawing& On)
	{
		const std::string Sign = DrawIcon(TextAt(Item, "icon"));
		if (Sign.empty())
		{
			return "";
		}
		const std::string Ground = ClassOf(Item, "ground", SignGrounds, "sign");
		const std::string Shape = Ground.empty() ? std::string() : std::format(" sign-{}", ChoiceAt(Item, "shape", SignShapes));
		const std::string_view Colour = ChoiceAt(Item, "colour", SignColours);
		const std::string InColour = Colour == SignColours.back() ? std::string() : std::format(" in-{}", Colour); // the words' own needs none
		const std::string Link = LinkOf(Item);
		return std::format(R"(<{0} class="sign-alone{1}{2}{3}{4} {5}"{6}>{7}{8}{9}</{0}>)", Link.empty() ? "span" : "a", ClassOf(Item, "size", SignSizes, "sign"), Ground, Shape, InColour, AlignOf(Item), Link, Sign, TagAround("span", TextAt(Item, "alt"), On, "unseen"), NewTabNote(Item, On));
	}

	// The sign of a line counts before that of the whole list, and that before a tick.
	std::string DrawTicks(const FDocument& Item, const FDrawing& On)
	{
		const std::string Usual = DrawIcon(IsIcon(TextAt(Item, "icon")) ? TextAt(Item, "icon") : "tick");
		std::string Out = R"(<ul class="ticks">)";
		for (size_t Nth = 0; const FDocument& Line : LinesOf(Item))
		{
			const std::string Own = DrawIcon(TextAt(Line, "icon"));
			Out += std::format("<li{}>{}<span{}>{}</span></li>",
			                   LineMark(On, Nth),
			                   Own.empty() ? Usual : Own,
			                   EditMark(On, "data-label", InLine(Nth, "title")),
			                   On.Words(TextAt(Line, "title")));
			++Nth;
		}
		return Out + "</ul>";
	}

	std::string DrawSocial(const FDocument& Item, const FDrawing& On)
	{
		std::string Out = std::format(R"(<ul class="{}">)", ListClasses(Item));
		for (size_t Nth = 0; const FDocument& Line : LinesOf(Item))
		{
			Out += DrawElsewhere(Line, Item, Nth, On);
			++Nth;
		}
		return Out + "</ul>";
	}

	// The script knows where the page stands and does the sharing: nobody else is asked before a visitor wants it.
	std::string DrawShare(const FDocument& Item, const FDrawing& On)
	{
		std::string Out = std::format(R"(<ul class="{}" data-copied="{}">)", ListClasses(Item), On.Say(EOwnWord::Copied));
		for (const FDocument& Line : LinesOf(Item))
		{
			const std::string_view Way = ChoiceAt(Line, "way", ShareWays);
			Out += std::format(R"(<li><button type="button" data-share="{}">{}</button></li>)", Way, InLooks(ChoiceAt(Item, "looks", SocialLooks), ShareSign(Way), On.Words(ShareLabel(Way, *On.Own))));
		}
		return Out + "</ul>";
	}
} // namespace Website
