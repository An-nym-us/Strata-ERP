// The sections of a page, and the footer under every page of the website (Markup.h).
#include "Markup.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"
#include "website/Content.h"
#include "website/OwnWords.h"
#include "website/Pieces.h"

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
			bool bInRow = false;                          // begins at one height with others of its kind
			bool bFillsEdge = false;                      // a picture that goes to the very edge of the screen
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

		void SortByPlace(Strata::TListView<FPlaced> Items)
		{
			std::ranges::stable_sort(Items, [](const FPlaced& One, const FPlaced& Other)
			{ return std::tie(One.Row, One.Column) < std::tie(Other.Row, Other.Column); });
		}

		// How many of the items, sorted by their place, stand in columns from the first on: rows of as many pieces, each row of one
		// kind and each piece below one of the row before, as signs, the headings below them and the words below those do. Where the
		// kind of the first row comes again, the next such columns begin. 0 where there is only one row or one column.
		size_t CountInColumns(Strata::TListView<const FPlaced> Items)
		{
			const auto KindAt = [&](size_t At)
			{ return TextAt(*Items[At].Item, "type"); };
			// How many begin as high as the one at `From`, itself among them; 0 where they are of several kinds.
			const auto CountBeside = [&](size_t From)
			{
				size_t Behind = From;
				bool bAlike = true;
				for (; Behind < Items.size() && Items[Behind].Row == Items[From].Row; ++Behind)
				{
					bAlike = bAlike && KindAt(Behind) == KindAt(From);
				}
				return bAlike ? Behind - From : 0;
			};
			const size_t Across = CountBeside(0);
			const auto IsBelow = [&](size_t At)
			{
				const FPlaced& Above = Items[At - Across];
				return Items[At].Column < Above.ColumnBehind && Above.Column < Items[At].ColumnBehind;
			};
			size_t Count = Across;
			while (Across > 1 && Count < Items.size() && KindAt(Count) != KindAt(0) && CountBeside(Count) == Across && std::ranges::all_of(std::views::iota(Count, Count + Across), IsBelow))
			{
				Count += Across;
			}
			return Count > Across ? Count : 0;
		}

		// The order a reader takes: from the top, and what stands beside something higher column by column. A heading and the
		// words below it are read before the picture or the form at their side, and before the next heading in their row.
		void PutInReadingOrder(Strata::TListView<FPlaced> Items)
		{
			std::vector<Strata::TListView<FPlaced>> Unsorted{Items}; // parts that already stand in their place among the others
			while (!Unsorted.empty())
			{
				const Strata::TListView<FPlaced> Part = Unsorted.back();
				Unsorted.pop_back();
				SortByPlace(Part);
				const size_t InColumns = CountInColumns(Part);
				size_t First = InColumns < Part.size() ? InColumns : PartItems(Part, &FPlaced::Column, &FPlaced::ColumnBehind);
				First = First > 0 ? First : PartItems(Part, &FPlaced::Row, &FPlaced::RowBehind);
				First = First > 0 ? First : PartItems(Part, &FPlaced::Column, &FPlaced::ColumnBehind);
				if (First > 0)
				{
					Unsorted.push_back(Part.first(First));
					Unsorted.push_back(Part.subspan(First));
					continue;
				}
				SortByPlace(Part);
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

		// Cards and numbers beside others of their kind begin as high as those. One that stands alone, beside a picture as it may be,
		// has a place of its own in its room (StylesheetPieces.h).
		void FindRows(std::vector<FPlaced>& Items)
		{
			for (FPlaced& Placed : Items)
			{
				const std::string_view Type = TextAt(*Placed.Item, "type");
				const auto IsBeside = [&](const FPlaced& Other)
				{ return Other.Item != Placed.Item && Other.Row == Placed.Row && TextAt(*Other.Item, "type") == Type; };
				Placed.bInRow = (Type == "card" || Type == "number") && std::ranges::any_of(Items, IsBeside);
			}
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

		// The classes by which a section or a piece comes into view (StylesheetSections.h), none where it says no way. `After`:
		// tenths of a second it waits once it is seen.
		std::string MovementClasses(const FDocument& Says, int64_t After)
		{
			const std::string_view Way = ChoiceAt(Says, "appear", Appearances);
			const std::string_view Strength = ChoiceAt(Says, "appear_by", Strengths);
			if (Way.empty())
			{
				return "";
			}
			return std::format(" appear-{}{}{}", Way, Strength == Strengths.front() ? std::string() : std::format(" moves-{}", Strength), After == 0 ? std::string() : std::format(" after-{}", After));
		}

		// " width-narrow" for a choice, nothing for the first of its list: that is how a page was before there was one to make.
		std::string ClassFor(std::string_view Name, const FDocument& Object, std::string_view Key, FChoices Choices)
		{
			const std::string_view Word = ChoiceAt(Object, Key, Choices);
			return Word == Choices.at(0) ? std::string() : std::format(" {}-{}", Name, Word);
		}

		// How high and wide a section is, where its content stands in it, and its room, which is said in steps from none to most (PlaceStyles
		// in StylesheetGrounds.h). Of what is not said nothing is written: for the room `room` counts then.
		std::string PlaceClasses(const FDocument& Section)
		{
			const std::string High = ClassFor("high", Section, "height", Heights);
			std::string Out = High + (High.empty() ? High : ClassFor("stands", Section, "stands", Stands)) + ClassFor("width", Section, "width", Widths) + ClassFor("apart", Section, "apart", Gaps);
			for (const auto& [Side, Key] : {std::pair{"above", "room_above"}, std::pair{"below", "room_below"}})
			{
				const int64_t Step = NumberWithin(MemberOf(Section, Key), 0, MostRoomStep, -1);
				Out += Step < 0 ? std::string() : std::format(" {}-{}", Side, Step);
			}
			return Out;
		}

		constexpr auto PictureKinds = std::to_array<std::string_view>({"picture", "slides", "wall", "compare", "film", "map"});
		constexpr std::string_view SquareAlone = "box box-corner-square"; // a box that only takes the round corners of what is in it

		// The classes of the box behind a piece (BoxStyles in StylesheetGrounds.h), empty where it has none. Where nothing is said of the
		// room inside there is some, but not around what has a face of its own and gets only a line or a shadow: that lies close to it then.
		std::string BoxClasses(const FDocument& Item)
		{
			const std::string Ground = ClassFor("box", Item, "box", BoxGrounds);
			const std::string Around = ClassFor("box-line", Item, "box_line", BoxLines) + ClassFor("box-shadow", Item, "box_shadow", BoxShadows);
			const std::string Corners = ClassFor("box-corner", Item, "box_corner", BoxCorners);
			if (Ground.empty() && Around.empty())
			{
				return Corners.empty() ? Corners : "box" + Corners;
			}
			const std::string_view Type = TextAt(Item, "type");
			const std::string_view Room = ChoiceAt(Item, "box_room", BoxRooms);
			const bool bClose = Room == "none" || (Room.empty() && Ground.empty() && (Type == "card" || Type == "price" || IsAmong(PictureKinds, Type)));
			return "box" + Ground + Around + Corners + (bClose ? std::string() : std::format(" box-room-{}", Room.empty() ? "usual" : Room));
		}

		// Whether a piece of a section from edge to edge goes to the very edge: a picture does, but for one in a box, which has room around it.
		bool FillsEdge(const FDocument& Item)
		{
			const std::string Box = BoxClasses(Item);
			return IsAmong(PictureKinds, TextAt(Item, "type")) && (Box.empty() || Box == SquareAlone);
		}

		// How the pieces of a section come into view: each its own way, else, one after the other, that of a section which asks for
		// it. When each of those begins is for the script to say, which knows what is seen together. What is being arranged stands
		// still.
		std::string MovementOf(const FDocument& Item, const FDocument* InTurn, const FDrawing& On)
		{
			if (On.bForEditor)
			{
				return "";
			}
			const std::string Own = MovementClasses(Item, NumberWithin(MemberOf(Item, "appear_after"), 0, LongestDelay, 0));
			const std::string OfAll = InTurn != nullptr ? MovementClasses(*InTurn, 0) : std::string();
			return Own.empty() && !OfAll.empty() ? OfAll + " in-turn" : Own;
		}

		std::string DrawItem(const FPlaced& Placed, std::string_view Movement, const FDrawing& On)
		{
			const FDocument& Item = *Placed.Item;
			const size_t Before = On.Length;
			const std::string Box = BoxClasses(Item);
			std::string Piece = DrawPiece(Item, On);
			if (!Box.empty() && !Piece.empty())
			{
				Piece = std::format(R"(<div class="{}">{}</div>)", Box, Piece);
			}
			// untested (always so): a page that is too long is refused at its end all the same, only later
			return On.Done(std::format(R"(<div class="item col-{} span-{} row-{} rows-{}{}{}{}{}{}{}"{}>{}</div>)",
			                           Placed.Column,
			                           NumberAt(Item, "span", Columns + 1 - Placed.Column),
			                           Placed.Row,
			                           NumberAt(Item, "rows", MostRows),
			                           Placed.bInRow ? " in-row" : "",
			                           HiddenClass(Item),
			                           Placed.bHalfOnPhone ? " half-on-phone" : "",
			                           Placed.bFillsEdge ? " bleeds" : "",
			                           ClassFor("stands", Item, "stands", ItemStands),
			                           Movement,
			                           MarkOf(On, "data-item", Item),
			                           Piece),
			               Before);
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
		std::string WindowMarks(const FDocument& Section, const FDrawing& On)
		{
			const std::string_view Yes = TextAt(Section, "yes");
			const std::string_view No = TextAt(Section, "no");
			return std::format(R"( data-window="{}" data-wait="{}" data-close="{}" data-yes="{}" data-no="{}")",
			                   ChoiceAt(Section, "window", Windows),
			                   NumberWithin(MemberOf(Section, "wait"), 0, LongestWait, 0),
			                   On.Say(EOwnWord::Close),
			                   Yes.empty() ? On.Say(EOwnWord::OldEnough) : Escaped(Yes),
			                   No.empty() ? On.Say(EOwnWord::Leave) : Escaped(No));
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
			const size_t Before = On.Length;
			const bool bWindow = IsWindow(Section);
			const std::string_view Ground = GroundOf(Section);
			const std::string_view Id = TextAt(Section, "id");
			const std::string_view Edge = bWindow ? std::string_view() : ChoiceAt(Section, "edge", Edges);
			const bool bInTurn = !bWindow && FlagAt(Section, "in_turn"); // a window comes as a window does
			const FGround Behind = DrawGround(Section, On);
			std::string Classes = std::format("section bg-{} room-{}{}", Ground, ChoiceAt(Section, "room", Rooms), HiddenClass(Section));
			Classes += Edge.empty() ? "" : " with-edge";
			Classes += bWindow || bInTurn || On.bForEditor ? std::string() : MovementClasses(Section, 0);
			Classes += Behind.Classes + (bWindow ? std::string() : PlaceClasses(Section));
			const bool bToEdge = !bWindow && ChoiceAt(Section, "width", Widths) == "edge";
			std::vector<FPlaced> Items;
			for (const FDocument& Item : MemberOf(Section, "items"))
			{
				const int64_t Row = NumberAt(Item, "row", LastRow);
				const int64_t Column = NumberAt(Item, "col", Columns);
				Items.push_back({.Item = &Item, .Row = Row, .Column = Column, .RowBehind = Row + NumberAt(Item, "rows", MostRows), .ColumnBehind = Column + NumberAt(Item, "span", Columns + 1 - Column), .OnPhone = NumberWithin(MemberOf(Item, "phone"), 1, MostOnPhone, NotGiven), .bFillsEdge = bToEdge && FillsEdge(Item)});
			}
			PutInPhoneOrder(Items);
			FindRows(Items);
			std::string Out = std::format(R"(<section{} class="{}"{}{}>{}<div class="grid">)", Attribute("id", IsPlainId(Id) ? Id : std::string_view()), Classes, MarkOf(On, "data-section", Section), bWindow && !On.bForEditor ? WindowMarks(Section, On) : std::string(), Behind.Html + (bWindow && On.bForEditor ? WindowNote(Section) : std::string()));
			for (const FPlaced& Placed : Items)
			{
				Out += DrawItem(Placed, MovementOf(*Placed.Item, bInTurn ? &Section : nullptr, On), On);
			}
			return On.Done(Out + "</div>" + DrawEdge(Edge, After) + "</section>\n", Before); // untested (always so): as for an item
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

	std::string DrawFooter(const FDocument& Site, const FDrawing& On)
	{
		return std::format("<footer{}>\n{}{}</footer>", On.bForEditor ? " data-part=\"footer\"" : "", DrawSections(MemberOf(Site, "footer"), "ground", On), TagAround("p", TextAt(Site, "copyright"), On, "copyright", EditMark(On, "data-label", "copyright")));
	}
} // namespace Website

#undef LOCTEXT_NAMESPACE
