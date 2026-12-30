// What stands above every page of the website (Markup.h): the notice, the name, the menu, the languages, the signs of other
// apps and a button.
#include "Icons.h"
#include "Languages.h"
#include "Markup.h"
#include "studio/Documents.h"
#include "website/Content.h"
#include "website/OwnWords.h"
#include "website/Pieces.h"
#include "website/Render.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>

using Studio::Escaped;
using Studio::FDocument;

namespace Website
{
	namespace
	{
		// The name of what opens below an entry of the menu. An editor who has just added one types its name where it stands, so its
		// element is there (`Mark`) before it has any.
		std::string DrawNameBelow(std::string_view Name, std::string_view Mark, const FDrawing& On)
		{
			return Mark.empty() ? TagAround("b", Name, On) : std::format("<b{}>{}</b>", Mark, On.Words(Name));
		}

		// An entry of the menu: a link, or what opens to show more of them, wide with words and pictures or narrow.
		std::string DrawEntry(const FDocument& Entry, const FDrawing& On)
		{
			const auto EntryLink = [&](const FDocument& One, const std::string& Inside)
			{
				const std::string_view To = TextAt(One, "to");
				const std::string Here = AddressOf({.Language = {}, .Path = std::string(On.Path)});
				return std::format("<a{}{}>{}</a>", LinkTo(To), To == Here ? " aria-current=\"page\"" : "", Inside);
			};
			const std::string Title = MarkedWords(On, "data-label", "title", TextAt(Entry, "title"));
			const bool bWide = FlagAt(Entry, "wide");
			std::string More;
			for (size_t Nth = 0; const FDocument& One : MemberOf(Entry, "list"))
			{
				const std::string Art = InLine(Nth, "art");
				std::string Inside = bWide ? DrawFramed({.Name = TextAt(One, "art"), .Mark = Art}, On) : std::string();
				Inside += DrawNameBelow(TextAt(One, "title"), EditMark(On, "data-label", InLine(Nth, "title")), On);
				Inside += bWide ? TagAround("small", TextAt(One, "text"), On, {}, EditMark(On, "data-label", InLine(Nth, "text"))) : std::string();
				More += std::format("<li{}>{}</li>", LineMark(On, Nth), EntryLink(One, Inside));
				++Nth;
			}
			const std::string Mark = MarkOf(On, "data-entry", Entry);
			return More.empty() ? std::format("<li{}>{}</li>", Mark, EntryLink(Entry, Title))
			                    : std::format(R"(<li{}><details class="more{}"><summary>{}</summary><ul>{}</ul></details></li>)", Mark, FlagAt(Entry, "wide") ? " wide" : "", Title, More);
		}

		// The other languages the page is to be had in, each by its own name, and which of them the script (Script.cpp) may lead
		// somebody to who comes for the first time.
		std::string DrawLanguages(const FDrawing& On)
		{
			if (On.Languages.empty())
			{
				return "";
			}
			std::string Here;
			std::string Others;
			for (const FPageLanguage& One : On.Languages)
			{
				Here = One.bHere ? Escaped(One.Name) : Here;
				Others += std::format(R"(<li><a href="{}" lang="{}"{}{}>{}</a></li>)", Escaped(One.Address), Escaped(WebLanguage(One.Code)), One.bHere ? " aria-current=\"true\"" : "", One.bWelcomes ? " data-ready" : "", Escaped(One.Name));
			}
			const bool bWelcomes = std::ranges::any_of(On.Languages, &FPageLanguage::bWelcomes);
			return std::format(R"(<details class="more languages"{}><summary>{}</summary><ul>{}</ul></details>)", bWelcomes ? " data-first-visit" : "", Here, Others);
		}

		// The signs of other apps, on a phone too: what is in a basket is to be seen everywhere.
		std::string DrawSigns(const FDrawing& On)
		{
			std::string Out;
			for (const FHeadingSign& Sign : On.Signs)
			{
				const std::string Count = Sign.Counts.empty() ? std::string() : std::format(R"(<span class="count" data-counts="{}" hidden></span>)", Escaped(Sign.Counts));
				Out += std::format(R"(<a class="head-sign" href="{0}" title="{1}"><span class="unseen">{1}</span>{2}{3}</a>)", Escaped(Sign.Address), Escaped(Sign.Label), DrawIcon(Sign.Icon), Count);
			}
			return Out;
		}

		std::string DrawNotice(const FDocument& Notice, const FDrawing& On)
		{
			const std::string_view Said = TextAt(Notice, "title");
			const std::string Link = LinkTo(TextAt(Notice, "to"));
			const std::string Words = MarkedWords(On, "data-label", "title", Said);
			return Said.empty() ? std::string() : std::format(R"(<div class="notice" data-close="{}"{}>{}</div>)", On.Say(EOwnWord::Close), On.bForEditor ? " data-part=\"notice\"" : "", Link.empty() ? std::format("<p>{}</p>", Words) : std::format("<p><a{}>{}</a></p>", Link, Words));
		}

		// The picture and the name of the website. Shown whole, the picture has one of three sizes. The name can be left to those who have
		// the page read to them, but only beside a picture: else nothing would say whose website it is.
		std::string DrawBrand(const FDocument& Header, const FDrawing& On)
		{
			const std::string_view Size = ChoiceAt(Header, "logo_size", LogoSizes);
			std::string Class = ChoiceAt(Header, "fit", Fits) == "whole" ? "whole" : "";
			Class += Class.empty() || Size == LogoSizes.front() ? std::string() : std::format(" logo-{}", Size);
			const std::string Logo = DrawFramed({.Name = TextAt(Header, "art"), .Class = Class, .Mark = "art"}, On);
			const bool bAlone = FlagAt(Header, "logo_alone") && !Logo.empty();
			return std::format(R"(<a class="brand" href="{}">{}<span{}{}>{}</span></a>)", Escaped(On.Front), Logo, bAlone ? R"( class="unseen")" : "", EditMark(On, "data-label", "name"), On.Words(TextAt(Header, "name")));
		}
	} // namespace

	std::string DrawHeader(const FDocument& Site, const FDrawing& On)
	{
		const size_t Before = On.Length;
		const FDocument& Header = MemberOf(Site, "header");
		std::string Entries;
		for (const FDocument& Entry : MemberOf(Site, "menu"))
		{
			On.Join(Entries, DrawEntry(Entry, On)); // untested (always so): as for an item
		}
		const std::string Menu = Entries.empty() ? std::string() : std::format("<ul>{}</ul>", Entries);
		const std::string_view Label = TextAt(Header, "label");
		const std::string Button = Label.empty() ? std::string() : std::format(R"(<a class="button full"{}{}>{}</a>)", LinkTo(TextAt(Header, "to")), EditMark(On, "data-label", "label"), On.Words(Label));
		const std::string Words = On.Say(EOwnWord::Menu);
		const std::string Languages = DrawLanguages(On);
		// The menu is written twice: in a line, and as a sheet that opens on a phone. The stylesheet shows one of the two.
		const std::string Sheet = Menu.empty() && Button.empty() && Languages.empty() ? std::string() : std::format(R"(<details class="sheet"><summary><span class="unseen">{0}</span></summary><nav aria-label="{0}">{1}{2}{3}</nav></details>)", Words, Menu, Languages, Button);
		// untested (always so): as for an item
		return On.Done(std::format(R"({}<header class="head head-{}{}"{}><div>{}{}{}{}{}{}</div></header>)",
		                           DrawNotice(MemberOf(Site, "notice"), On),
		                           ChoiceAt(Header, "arrangement", Headers),
		                           FlagAt(Header, "sticky") ? " sticky" : "",
		                           On.bForEditor ? " data-part=\"header\"" : "",
		                           DrawBrand(Header, On),
		                           Menu.empty() ? std::string() : std::format(R"(<nav class="line" aria-label="{}">{}</nav>)", Words, Menu),
		                           Languages,
		                           DrawSigns(On),
		                           Button,
		                           Sheet),
		               Before);
	}
} // namespace Website
