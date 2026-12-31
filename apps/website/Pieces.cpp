// The table of the kinds of pieces (Pieces.h).
#include "Pieces.h"
#include "Strata/Sdk.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>

namespace
{
	using enum Website::EMember;
	using Website::FMember;

	constexpr int64_t MostLines = 40, MostInTitle = 5000; // MostInTitle: bytes

	constexpr FMember Align{.Key = "align", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Aligns}, Fill{.Key = "fill", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Fills};
	constexpr FMember Shape{.Key = "shape", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Shapes}, Style{.Key = "style", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::ButtonStyles};
	constexpr FMember Art{.Key = "art", .Kind = Picture}, Alt{.Key = "alt", .Kind = Label}, Title{.Key = "title", .Kind = Label}, To{.Key = "to", .Kind = Link}, Said{.Key = "text", .Kind = Words, .Least = 0, .Most = 0, .Choices = Website::LineBeginnings}, List{.Key = "list", .Kind = Lines, .Least = 0, .Most = MostLines};
	constexpr FMember Sign{.Key = "icon", .Kind = Icon}, SignBehind{.Key = "icon_after", .Kind = Flag}, NewTab{.Key = "new_tab", .Kind = Flag}, Fit{.Key = "fit", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Fits}, Looks{.Key = "looks", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::SocialLooks};

	constexpr auto RunMembers = std::to_array<FMember>({{.Key = "b", .Kind = Flag}, {.Key = "i", .Kind = Flag}, {.Key = "m", .Kind = Flag}, To, {.Key = "u", .Kind = Flag}, {.Key = "s", .Kind = Flag}, {.Key = "size", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::WordSteps}, {.Key = "colour", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::WordColours}, NewTab, {.Key = "begins", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::LineBeginnings}});

	constexpr auto TitleMembers = std::to_array<FMember>({{.Key = "text", .Kind = Words, .Least = 0, .Most = MostInTitle}, {.Key = "size", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Sizes}, Align, {.Key = "typed", .Kind = Flag}});
	constexpr auto WordsMembers = std::to_array<FMember>({Said, Align});
	constexpr auto ButtonLine = std::to_array<FMember>({{.Key = "label", .Kind = Label}, To, Style, Sign, SignBehind, NewTab});
	constexpr auto ButtonMembers = std::to_array<FMember>({{.Key = "label", .Kind = Label}, To, Style, Align, {.Key = "size", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::ButtonSizes}, {.Key = "wide", .Kind = Flag}, Sign, SignBehind, NewTab, {.Key = "list", .Kind = Lines, .Least = 0, .Most = 2}}); // the list: buttons beside it
	constexpr auto PictureMembers = std::to_array<FMember>({Art, Alt, Shape, {.Key = "hover", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Hovers}, To, {.Key = "below", .Kind = Label}, {.Key = "large", .Kind = Flag}, {.Key = "filter", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Filters}, {.Key = "focus", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Focuses}, {.Key = "mirrored", .Kind = Flag}, {.Key = "figure", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::PictureFigures}, {.Key = "figure_in", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::FigureColours}, Fit, {.Key = "phone_shape", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::PhoneShapes}, NewTab});
	constexpr auto CardMembers = std::to_array<FMember>({Title, Said, Art, Sign, {.Key = "mark", .Kind = Label}, To, Fill, NewTab});
	constexpr auto TicksLine = std::to_array<FMember>({Title, Sign});
	constexpr auto TicksMembers = std::to_array<FMember>({List, Sign});
	constexpr auto NumberMembers = std::to_array<FMember>({{.Key = "value", .Kind = Number, .Least = 0, .Most = 999999999}, {.Key = "before", .Kind = Label}, {.Key = "after", .Kind = Label}, Title, Align});
	constexpr auto BarsLine = std::to_array<FMember>({Title, {.Key = "share", .Kind = Number, .Least = 0, .Most = 100}});
	constexpr auto ListOnly = std::to_array<FMember>({List});
	constexpr auto QuoteMembers = std::to_array<FMember>({Said, {.Key = "who", .Kind = Label}, Art});
	constexpr auto PriceMembers = std::to_array<FMember>({Title, {.Key = "price", .Kind = Label}, {.Key = "per", .Kind = Label}, List, {.Key = "best", .Kind = Flag}, {.Key = "label", .Kind = Label}, To});
	constexpr auto PairLine = std::to_array<FMember>({Title, {.Key = "value", .Kind = Label}});
	constexpr auto PairsMembers = std::to_array<FMember>({{.Key = "heading", .Kind = Label}, List});
	constexpr auto TableLine = std::to_array<FMember>({{.Key = "cells", .Kind = Cells, .Least = 1, .Most = 8}});
	constexpr auto TabsMembers = std::to_array<FMember>({{.Key = "list", .Kind = Lines, .Least = 0, .Most = Website::MostTabs}});
	constexpr auto TextLine = std::to_array<FMember>({Title, {.Key = "text", .Kind = Long}});
	constexpr auto SlideLine = std::to_array<FMember>({Art, Alt, Title, To});
	constexpr auto SlidesMembers = std::to_array<FMember>({List, {.Key = "moves", .Kind = Flag}, Fit});
	constexpr auto WallMembers = std::to_array<FMember>({List, {.Key = "large", .Kind = Flag}, Fit, {.Key = "arrangement", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::WallWays}, {.Key = "beside", .Kind = Number, .Least = 0, .Most = Website::MostBeside}, {.Key = "gap", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Gaps}, {.Key = "shape", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::WallShapes}});
	constexpr auto CompareMembers = std::to_array<FMember>({Art, {.Key = "art2", .Kind = Picture}, Alt});
	constexpr auto FilmMembers = std::to_array<FMember>({{.Key = "from", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Films}, {.Key = "film", .Kind = Code}, Title, Art});
	constexpr auto MapMembers = std::to_array<FMember>({{.Key = "place", .Kind = Label}, Art});
	constexpr auto CountdownMembers = std::to_array<FMember>({{.Key = "until", .Kind = Moment}, {.Key = "over", .Kind = Label}});
	constexpr auto LineMembers = std::to_array<FMember>({{.Key = "style", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::LineLooks}});
	constexpr auto SocialLine = std::to_array<FMember>({{.Key = "site", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Places}, To, Title});
	constexpr auto SocialMembers = std::to_array<FMember>({List, Align, Looks, NewTab});
	constexpr auto ShareLine = std::to_array<FMember>({{.Key = "way", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::ShareWays}});
	constexpr auto ShareMembers = std::to_array<FMember>({List, Align, Looks});
	constexpr auto BadgeMembers = std::to_array<FMember>({Title, Fill, Align});
	constexpr auto RunningMembers = std::to_array<FMember>({Title});
	constexpr auto QuestionLine = std::to_array<FMember>({Title, {.Key = "kind", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::QuestionKinds}, {.Key = "needed", .Kind = Flag}, {.Key = "choices", .Kind = Long}, {.Key = "hint", .Kind = Label}, {.Key = "key", .Kind = Code}, {.Key = "if_key", .Kind = Code}, {.Key = "if_how", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::AskedWhen}, {.Key = "if_what", .Kind = Plain}});
	constexpr auto FormMembers = std::to_array<FMember>({{.Key = "name", .Kind = Label}, List, {.Key = "label", .Kind = Label}, {.Key = "thanks", .Kind = Long}, To, {.Key = "tell", .Kind = Reference, .Least = 0, .Most = Website::MostPeopleTold}});
	constexpr auto ContentsMembers = std::to_array<FMember>({{.Key = "heading", .Kind = Label}});

	constexpr auto SignMembers = std::to_array<FMember>({Sign, {.Key = "size", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::SignSizes}, {.Key = "colour", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::SignColours}, {.Key = "ground", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::SignGrounds}, {.Key = "shape", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::SignShapes}, Align, To, NewTab, Alt});

	constexpr auto Kinds = std::to_array<Website::FPieceKind>({
		{.Type = "title", .Members = TitleMembers},
		{.Type = "words", .Members = WordsMembers},
		{.Type = "button", .Members = ButtonMembers, .Line = ButtonLine},
		{.Type = "picture", .Members = PictureMembers},
		{.Type = "card", .Members = CardMembers},
		{.Type = "ticks", .Members = TicksMembers, .Line = TicksLine},
		{.Type = "number", .Members = NumberMembers},
		{.Type = "bars", .Members = ListOnly, .Line = BarsLine},
		{.Type = "quote", .Members = QuoteMembers},
		{.Type = "price", .Members = PriceMembers, .Line = TicksLine},
		{.Type = "pairs", .Members = PairsMembers, .Line = PairLine},
		{.Type = "table", .Members = ListOnly, .Line = TableLine},
		{.Type = "questions", .Members = ListOnly, .Line = TextLine},
		{.Type = "years", .Members = ListOnly, .Line = TextLine},
		{.Type = "tabs", .Members = TabsMembers, .Line = TextLine},
		{.Type = "slides", .Members = SlidesMembers, .Line = SlideLine},
		{.Type = "wall", .Members = WallMembers, .Line = SlideLine},
		{.Type = "compare", .Members = CompareMembers},
		{.Type = "film", .Members = FilmMembers},
		{.Type = "map", .Members = MapMembers},
		{.Type = "countdown", .Members = CountdownMembers},
		{.Type = "line", .Members = LineMembers},
		{.Type = "social", .Members = SocialMembers, .Line = SocialLine},
		{.Type = "share", .Members = ShareMembers, .Line = ShareLine},
		{.Type = "badge", .Members = BadgeMembers},
		{.Type = "running", .Members = RunningMembers},
		{.Type = "contents", .Members = ContentsMembers},
		{.Type = "form", .Members = FormMembers, .Line = QuestionLine},
		{.Type = "icon", .Members = SignMembers},
	});
} // namespace

Strata::TListView<const FMember> Website::MembersOfRuns() noexcept
{
	return RunMembers;
}

Strata::TListView<const Website::FPieceKind> Website::AllPieces()
{
	return Kinds;
}

bool Website::IsWordsMember(std::string_view Key)
{
	const auto Holds = [&](Strata::TListView<const FMember> Members)
	{ return std::ranges::any_of(Members, [&](const FMember& Member) noexcept
	  { return Member.Key == Key && (Member.Kind == Label || Member.Kind == Long); }); };
	return Key != "name" && std::ranges::any_of(Kinds, [&](const FPieceKind& Kind) // a name is for those who arrange the page
	{ return Holds(Kind.Members) || Holds(Kind.Line); });
}

const Website::FPieceKind* Website::FindPiece(std::string_view Type)
{
	const auto Found = std::ranges::find(Kinds, Type, &FPieceKind::Type);
	return Found == Kinds.end() ? nullptr : &*Found;
}
