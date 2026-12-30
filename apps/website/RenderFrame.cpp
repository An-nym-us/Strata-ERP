// The sections of a page, and what stands above and under every page of the website: header, menu, footer (Markup.h).
#include "Drawings.h"
#include "Languages.h"
#include "Markup.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"
#include "website/Content.h"
#include "website/Pieces.h"
#include "website/Render.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <ranges>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#define LOCTEXT_NAMESPACE "Website"

using Studio::Escaped;
using Studio::FDocument;

namespace Website
{

	namespace
	{
		// An item of a section, and where it stands.
		struct FPlaced
		{
			const FDocument* Item;
			int64_t Row, Column, RowBehind, ColumnBehind; // the last two: the first it leaves free again
			int64_t OnPhone;                              // the place somebody gave it on a phone, after all of those where they gave none
			bool bHalfOnPhone = false;                    // stands beside its neighbour on a phone
		};

		constexpr int64_t NotGiven = MostOnPhone + 1;
		constexpr int64_t WidestHalf = 4; // columns of a piece that is small enough to share a line on a phone

		// Sorts the items by where they start, and gives how many of them end before all others start; 0 where they cannot be
		// parted so.
		size_t PartItems(Strata::TListView<FPlaced> Items, int64_t FPlaced::* Start, int64_t FPlaced::* Behind)
		{
			std::ranges::stable_sort(Items, {}, Start);
			int64_t Reached = 0;
			for (size_t At = 0; At < Items.size(); ++At)
			{
				if (At > 0 && Items.at(At).*Start >= Reached)
				{
					return At;
				}
				Reached = std::max(Reached, Items.at(At).*Behind);
			}
			return 0;
		}

		// The order a reader takes: from the top, and what stands beside something higher column by column. A heading and the
		// words below it are read before the picture or the form at their side.
		void PutInReadingOrder(Strata::TListView<FPlaced> Items)
		{
			std::vector<Strata::TListView<FPlaced>> Unsorted{Items}; // parts that already stand in their place among the others
			while (!Unsorted.empty())
			{
				const Strata::TListView<FPlaced> Part = Unsorted.back();
				Unsorted.pop_back();
				size_t First = PartItems(Part, &FPlaced::Row, &FPlaced::RowBehind);
				First = First > 0 ? First : PartItems(Part, &FPlaced::Column, &FPlaced::ColumnBehind);
				if (First > 0)
				{
					Unsorted.push_back(Part.first(First));
					Unsorted.push_back(Part.subspan(First));
					continue;
				}
				std::ranges::stable_sort(Part, [](const FPlaced& One, const FPlaced& Other)
				{ return std::tie(One.Row, One.Column) < std::tie(Other.Row, Other.Column); });
			}
		}

		// On a phone the items stand below each other, in the order they are written: the one somebody gave them, else the one
		// they are read in. A button beside a heading then comes after the words below that heading, and small pictures or
		// numbers that follow each other share a line.
		void PutInPhoneOrder(std::vector<FPlaced>& Items)
		{
			PutInReadingOrder(Items);
			std::ranges::stable_sort(Items, {}, &FPlaced::OnPhone);
			const auto Is = [&](size_t At, std::string_view Type)
			{ return TextAt(*Items.at(At).Item, "type") == Type; };
			for (size_t At = 0; At + 2 < Items.size(); ++At)
			{
				if (Items.at(At).OnPhone == NotGiven && Is(At, "title") && Is(At + 1, "button") && Is(At + 2, "words") && Items.at(At).Column == Items.at(At + 2).Column && Items.at(At + 1).Column > Items.at(At).Column)
				{
					std::swap(Items.at(At + 1), Items.at(At + 2));
				}
			}
			const auto IsSmall = [&](size_t At, std::string_view Type)
			{ return Is(At, Type) && NumberAt(*Items.at(At).Item, "span", Columns) <= WidestHalf && TextAt(*Items.at(At).Item, "hide_on") != "phone"; };
			for (size_t At = 0; At + 1 < Items.size(); ++At)
			{
				const std::string_view Type = Is(At, "number") ? "number" : "picture";
				if (IsSmall(At, Type) && IsSmall(At + 1, Type))
				{
					Items.at(At).bHalfOnPhone = Items.at(At + 1).bHalfOnPhone = true;
					++At;
				}
			}
		}

		// The mark the editor finds a part of the page by.
		std::string MarkOf(const FDrawing& On, std::string_view Name, const FDocument& Object)
		{
			const std::string_view Id = TextAt(Object, "id");
			return On.bForEditor && IsPlainId(Id) ? Attribute(Name, Id) : std::string();
		}

		// The class of what is left out on a phone, or everywhere else.
		std::string_view HiddenClass(const FDocument& Object)
		{
			const std::string_view On = ChoiceAt(Object, "hide_on", HiddenOn);
			if (On == "phone")
			{
				return " not-on-phone";
			}
			return On == "desktop" ? " only-on-phone" : "";
		}

		std::string DrawItem(const FPlaced& Placed, const FDrawing& On)
		{
			const FDocument& Item = *Placed.Item;
			return std::format(R"(<div class="item col-{} span-{} row-{} rows-{}{}{}"{}>{}</div>)",
			                   Placed.Column,
			                   NumberAt(Item, "span", Columns + 1 - Placed.Column),
			                   Placed.Row,
			                   NumberAt(Item, "rows", MostRows),
			                   HiddenClass(Item),
			                   Placed.bHalfOnPhone ? " half-on-phone" : "",
			                   MarkOf(On, "data-item", Item),
			                   DrawPiece(Item, On));
		}

		// The colour a section stands on, as the classes call it.
		std::string_view GroundOf(const FDocument& Section)
		{
			const std::string_view Background = TextAt(Section, "background");
			const bool bPicture = Background.starts_with(ArtBackground) && IsPicture(Background.substr(ArtBackground.size()));
			return bPicture ? "art" : ChoiceAt(Section, "background", Backgrounds);
		}

		// The lower edge of a section, in the colour of what follows it.
		std::string DrawEdge(std::string_view Edge, std::string_view After)
		{
			constexpr auto EdgeLines = std::to_array<std::pair<std::string_view, std::string_view>>({{"wave", "M0 60Q300 0 600 38T1200 20V81H0z"}, {"slant", "M0 70L1200 10V81H0z"}, {"hills", "M0 60Q200 10 420 52T820 40T1200 50V81H0z"}});
			const auto Found = std::ranges::find(EdgeLines, Edge, &std::pair<std::string_view, std::string_view>::first);
			return Found == EdgeLines.end() ? std::string() : std::format(R"(<svg class="edge to-{}" viewBox="0 0 1200 80" preserveAspectRatio="none" aria-hidden="true"><path d="{}" fill="currentColor"/></svg>)", After, Found->second);
		}

		// Whether a section is a window over the page, and stands nowhere on it.
		bool IsWindow(const FDocument& Section)
		{
			return !ChoiceAt(Section, "window", Windows).empty();
		}

		// What the script (Script.cpp) makes a window from. Without it the section stands on the page like any other.
		std::string WindowMarks(const FDocument& Section)
		{
			const std::string_view Yes = TextAt(Section, "yes");
			const std::string_view No = TextAt(Section, "no");
			return std::format(R"( data-window="{}" data-wait="{}" data-close="{}" data-yes="{}" data-no="{}")",
			                   ChoiceAt(Section, "window", Windows),
			                   NumberWithin(MemberOf(Section, "wait"), 0, LongestWait, 0),
			                   Escaped(LOCTEXT("Close", "Close").ToString()),
			                   Escaped(Yes.empty() ? LOCTEXT("OldEnough", "I am old enough").ToString() : std::string(Yes)),
			                   Escaped(No.empty() ? LOCTEXT("Leave", "Leave").ToString() : std::string(No)));
		}

		// When a window opens, in words.
		std::string WhenOpened(std::string_view Opens)
		{
			if (Opens == "wait")
			{
				return LOCTEXT("OpensAfter", "Opens over the page after a while").ToString();
			}
			if (Opens == "end")
			{
				return LOCTEXT("OpensNearEnd", "Opens over the page near its end").ToString();
			}
			if (Opens == "link")
			{
				return LOCTEXT("OpensByLink", "Opens over the page by a link to it").ToString();
			}
			return LOCTEXT("OpensFirst", "Has to be agreed to before the page is seen").ToString();
		}

		// What the editor writes on a section that is no part of the page's flow.
		std::string WindowNote(const FDocument& Section)
		{
			return std::format(R"(<p class="as-window">{}</p>)", Escaped(WhenOpened(ChoiceAt(Section, "window", Windows))));
		}

		std::string DrawSection(const FDocument& Section, std::string_view After, const FDrawing& On)
		{
			const bool bWindow = IsWindow(Section);
			const std::string_view Ground = GroundOf(Section);
			const std::string_view Id = TextAt(Section, "id");
			const std::string_view Edge = bWindow ? std::string_view() : ChoiceAt(Section, "edge", Edges);
			const std::string_view Pattern = ChoiceAt(Section, "pattern", Patterns);
			const std::string_view Appear = bWindow || On.bForEditor ? std::string_view() : ChoiceAt(Section, "appear", Appearances); // what is being arranged stands still
			std::string Classes = std::format("section bg-{} room-{}{}", Ground, ChoiceAt(Section, "room", Rooms), HiddenClass(Section));
			Classes += Edge.empty() ? "" : " with-edge";
			Classes += Appear.empty() ? std::string() : std::format(" appear-{}", Appear);
			Classes += Pattern.empty() ? std::string() : std::format(" pattern-{}", Pattern);
			Classes += FlagAt(Section, "fades") ? " fades" : "";
			std::string Backdrop;
			if (Ground == "art")
			{
				Classes += std::format(" ink-{}{}", ChoiceAt(Section, "ink", Inks), FlagAt(Section, "still") ? " still" : "");
				Backdrop = std::format(R"(<img class="backdrop" src="{}" alt="">)", PictureAddress(TextAt(Section, "background").substr(ArtBackground.size()), On.Theme));
			}
			std::vector<FPlaced> Items;
			for (const FDocument& Item : MemberOf(Section, "items"))
			{
				const int64_t Row = NumberAt(Item, "row", LastRow);
				const int64_t Column = NumberAt(Item, "col", Columns);
				Items.push_back({.Item = &Item, .Row = Row, .Column = Column, .RowBehind = Row + NumberAt(Item, "rows", MostRows), .ColumnBehind = Column + NumberAt(Item, "span", Columns + 1 - Column), .OnPhone = NumberWithin(MemberOf(Item, "phone"), 1, MostOnPhone, NotGiven)});
			}
			PutInPhoneOrder(Items);
			std::string Out = std::format(R"(<section{} class="{}"{}{}>{}<div class="grid">)", Attribute("id", IsPlainId(Id) ? Id : std::string_view()), Classes, MarkOf(On, "data-section", Section), bWindow && !On.bForEditor ? WindowMarks(Section) : std::string(), Backdrop + (bWindow && On.bForEditor ? WindowNote(Section) : std::string()));
			for (const FPlaced& Item : Items)
			{
				Out += DrawItem(Item, On);
			}
			return Out + "</div>" + DrawEdge(Edge, After) + "</section>\n";
		}

		// An entry of the menu: a link, or what opens to show more of them, wide with words and pictures or narrow.
		std::string DrawEntry(const FDocument& Entry, const FDrawing& On)
		{
			const auto LinkOf = [&](const FDocument& One, const std::string& Inside)
			{
				const std::string_view To = TextAt(One, "to");
				const std::string Here = AddressOf({.Language = {}, .Path = std::string(On.Path)});
				return std::format("<a{}{}>{}</a>", LinkTo(To), To == Here ? " aria-current=\"page\"" : "", Inside);
			};
			const std::string Title = Escaped(TextAt(Entry, "title"));
			std::string More;
			for (const FDocument& One : MemberOf(Entry, "list"))
			{
				const bool bWide = FlagAt(Entry, "wide");
				More += "<li>" + LinkOf(One, (bWide ? DrawFramed({.Name = TextAt(One, "art")}, On) : std::string()) + TagAround("b", TextAt(One, "title")) + (bWide ? TagAround("small", TextAt(One, "text")) : std::string())) + "</li>";
			}
			const std::string Mark = MarkOf(On, "data-entry", Entry);
			return More.empty() ? std::format("<li{}>{}</li>", Mark, LinkOf(Entry, Title))
			                    : std::format(R"(<li{}><details class="more{}"><summary>{}</summary><ul>{}</ul></details></li>)", Mark, FlagAt(Entry, "wide") ? " wide" : "", Title, More);
		}

		// The other languages the page is to be had in, each by its own name.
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
				Others += std::format(R"(<li><a href="{}" lang="{}"{}>{}</a></li>)", Escaped(One.Address), Escaped(One.Code), One.bHere ? " aria-current=\"true\"" : "", Escaped(One.Name));
			}
			return std::format(R"(<details class="more languages"><summary>{}</summary><ul>{}</ul></details>)", Here, Others);
		}

		std::string DrawNotice(const FDocument& Notice, const FDrawing& On)
		{
			const std::string_view Said = TextAt(Notice, "title");
			const std::string Link = LinkTo(TextAt(Notice, "to"));
			const std::string Words = Escaped(Said);
			return Said.empty() ? std::string() : std::format(R"(<div class="notice" data-close="{}"{}>{}</div>)", Escaped(LOCTEXT("Close", "Close").ToString()), On.bForEditor ? " data-part=\"notice\"" : "", Link.empty() ? std::format("<p>{}</p>", Words) : std::format("<p><a{}>{}</a></p>", Link, Words));
		}
	} // namespace

	std::string DrawSections(const FDocument& Sections, std::string_view After, const FDrawing& On)
	{
		std::vector<std::string> Drawn;
		std::string_view Below = After; // the ground of the next section that stands on the page
		for (auto Section = Sections.crbegin(); Section != Sections.crend(); ++Section)
		{
			Drawn.push_back(DrawSection(*Section, Below, On));
			Below = IsWindow(*Section) ? Below : GroundOf(*Section);
		}
		std::string Out;
		for (const auto& One : std::views::reverse(Drawn))
		{
			Out += One;
		}
		return Out;
	}

	std::string DrawHeader(const FDocument& Site, const FDrawing& On)
	{
		const FDocument& Header = MemberOf(Site, "header");
		std::string Entries;
		for (const FDocument& Entry : MemberOf(Site, "menu"))
		{
			Entries += DrawEntry(Entry, On);
		}
		const std::string Menu = Entries.empty() ? std::string() : std::format("<ul>{}</ul>", Entries);
		const std::string_view Label = TextAt(Header, "label");
		const std::string Button = Label.empty() ? std::string() : std::format(R"(<a class="button full"{}>{}</a>)", LinkTo(TextAt(Header, "to")), Escaped(Label));
		const std::string Words = Escaped(LOCTEXT("Menu", "Menu").ToString());
		const std::string Languages = DrawLanguages(On);
		// The menu is written twice: in a line, and as a sheet that opens on a phone. The stylesheet shows one of the two.
		const std::string Sheet = Menu.empty() && Button.empty() && Languages.empty() ? std::string() : std::format(R"(<details class="sheet"><summary><span class="unseen">{0}</span></summary><nav aria-label="{0}">{1}{2}{3}</nav></details>)", Words, Menu, Languages, Button);
		return std::format(R"({}<header class="head head-{}{}"{}><div><a class="brand" href="{}">{}<span>{}</span></a>{}{}{}{}</div></header>)",
		                   DrawNotice(MemberOf(Site, "notice"), On),
		                   ChoiceAt(Header, "arrangement", Headers),
		                   FlagAt(Header, "sticky") ? " sticky" : "",
		                   On.bForEditor ? " data-part=\"header\"" : "",
		                   Escaped(On.Front),
		                   DrawFramed({.Name = TextAt(Header, "art")}, On),
		                   Escaped(TextAt(Header, "name")),
		                   Menu.empty() ? std::string() : std::format(R"(<nav class="line" aria-label="{}">{}</nav>)", Words, Menu),
		                   Languages,
		                   Button,
		                   Sheet);
	}

	std::string DrawFooter(const FDocument& Site, const FDrawing& On)
	{
		return std::format("<footer{}>\n{}{}</footer>", On.bForEditor ? " data-part=\"footer\"" : "", DrawSections(MemberOf(Site, "footer"), "ground", On), TagAround("p", TextAt(Site, "copyright"), "copyright"));
	}
} // namespace Website

#undef LOCTEXT_NAMESPACE
