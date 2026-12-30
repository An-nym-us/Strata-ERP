// Making the changes an assistant names, and refusing all others (PageChanges.h).
#include "PageChanges.h"
#include "Content.h"
#include "Drawings.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"
#include "studio/Grid.h"
#include "website/BroughtKinds.h"
#include "website/Pieces.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <format>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using Studio::FDocument;

namespace
{
	using enum Website::EMember;
	using Website::FMember;
	using Website::FPieceKind;
	using Website::MemberOf;
	using Website::TextIn;

	// Made and changed by people alone: a form asks strangers for what is theirs, and a film is fetched from another website.
	constexpr auto OnlyByPeople = std::to_array<std::string_view>({"form", "film"});

	constexpr TListView<const std::string_view> SpotKeys = TListView<const std::string_view>(Studio::PlaceKeys).subspan(2);     // where a piece stands
	constexpr TListView<const std::string_view> NewPieceKeys = TListView<const std::string_view>(Studio::PlaceKeys).subspan(1); // with its type; ids are given here
	constexpr auto LookKeys = std::to_array<std::string_view>({"background"});
	constexpr auto NewSectionKeys = std::to_array<std::string_view>({"background", "items"});

	// ---- letters ----

	bool IsTurning(std::string_view Letter)
	{
		static constexpr std::array<Studio::FLetterRange, 4> Turning{{
			{"\xD8\x9C", "\xD8\x9C"},         // U+061C
			{"\xE2\x80\x8E", "\xE2\x80\x8F"}, // U+200E and U+200F
			{"\xE2\x80\xAA", "\xE2\x80\xAE"}, // U+202A to U+202E
			{"\xE2\x81\xA6", "\xE2\x81\xA9"}  // U+2066 to U+2069
		}};
		return Studio::IsWithin(Letter, Turning);
	}
	// Letters of which nothing is seen but what they do to their neighbours: U+00AD, where a long German word may be broken, and
	// U+200C and U+200D, which part and join letters of Persian, of Hindi and of some small pictures.
	bool IsJoining(std::string_view Letter)
	{
		static constexpr std::array<Studio::FLetterRange, 2> Joining{{{"\xC2\xAD", "\xC2\xAD"}, {"\xE2\x80\x8C", "\xE2\x80\x8D"}}};
		return Studio::IsWithin(Letter, Joining);
	}
	// U+FE0E and U+FE0F say of the sign before them whether it is drawn as a letter or as a small picture.
	bool IsWayToDraw(std::string_view Letter) noexcept
	{
		return Letter == "\xEF\xB8\x8E" || Letter == "\xEF\xB8\x8F";
	}
	// Whether a sign can be drawn in both ways.
	bool IsDrawnTwoWays(std::string_view Letter)
	{
		static constexpr std::array<Studio::FLetterRange, 9> Signs{{
			{"#", "#"},
			{"*", "*"},
			{"0", "9"},
			{"\xC2\xA9", "\xC2\xA9"},                // U+00A9
			{"\xC2\xAE", "\xC2\xAE"},                // U+00AE
			{"\xE2\x80\xBC", "\xE2\xAF\xBF"},        // U+203C to U+2BFF: arrows, stars, hearts, the weather
			{"\xE3\x80\xB0", "\xE3\x80\xBD"},        // U+3030 to U+303D
			{"\xE3\x8A\x97", "\xE3\x8A\x99"},        // U+3297 to U+3299
			{"\xF0\x9F\x80\x80", "\xF0\x9F\xAB\xBF"} // U+1F000 to U+1FAFF: the small pictures
		}};
		return Studio::IsWithin(Letter, Signs);
	}
	bool IsSpace(std::string_view Letter)
	{
		static constexpr std::array<Studio::FLetterRange, 7> Spaces{{
			{"\t", "\n"},
			{" ", " "},
			{"\xC2\xA0", "\xC2\xA0"},         // U+00A0
			{"\xE2\x80\x80", "\xE2\x80\x8A"}, // U+2000 to U+200A
			{"\xE2\x80\xAF", "\xE2\x80\xAF"}, // U+202F
			{"\xE2\x81\x9F", "\xE2\x81\x9F"}, // U+205F
			{"\xE3\x80\x80", "\xE3\x80\x80"}  // U+3000
		}};
		return Studio::IsWithin(Letter, Spaces);
	}
	// Whether nothing is seen of a letter, a space apart: by Studio's table of such letters (IsSeen), and by those here, which it
	// does not have; most of them are what Unicode calls "default ignorable".
	bool IsUnseen(std::string_view Letter)
	{
		static constexpr std::array<Studio::FLetterRange, 11> More{{
			{"\xCD\x8F", "\xCD\x8F"},                 // U+034F
			{"\xE1\x85\x9F", "\xE1\x85\xA0"},         // U+115F and U+1160: empty Korean letters
			{"\xE1\x9E\xB4", "\xE1\x9E\xB5"},         // U+17B4 and U+17B5: Khmer vowels nobody writes
			{"\xE1\xA0\x8B", "\xE1\xA0\x8F"},         // U+180B to U+180F: how a letter of the old Mongolian script is drawn
			{"\xE2\x81\xA5", "\xE2\x81\xAF"},         // U+2065 to U+206F: signs without a width
			{"\xE2\xA0\x80", "\xE2\xA0\x80"},         // U+2800: the empty one of Braille
			{"\xEF\xB8\x80", "\xEF\xB8\x8F"},         // U+FE00 to U+FE0F: how the letter before them is drawn
			{"\xEF\xBE\xA0", "\xEF\xBE\xA0"},         // U+FFA0: an empty Korean letter
			{"\xEF\xBF\xB0", "\xEF\xBF\xBB"},         // U+FFF0 to U+FFFB: remarks between lines, and what is kept free for such
			{"\xF0\x9D\x85\xB3", "\xF0\x9D\x85\xBA"}, // U+1D173 to U+1D17A: where bows over notes begin and end
			{"\xF3\xA0\x80\x80", "\xF3\xA0\xBF\xBF"}  // U+E0000 to U+E0FFF: a second alphabet that nothing shows
		}};
		return !IsSpace(Letter) && (!Studio::IsSeen(Letter) || Studio::IsWithin(Letter, More));
	}

	// Whether a letter hides behind the one before it ("" for the first). One that joins or says how a sign is drawn is let be
	// where it has something to do: a row of them does nothing, and can spell whatever somebody likes.
	bool IsHidden(std::string_view Letter, std::string_view Before, bool bFromTheRight)
	{
		if (IsTurning(Letter))
		{
			return !bFromTheRight;
		}
		if (IsJoining(Letter))
		{
			return IsJoining(Before);
		}
		if (IsWayToDraw(Letter))
		{
			return !IsDrawnTwoWays(Before);
		}
		return IsUnseen(Letter);
	}

	// Whether some text in a document has a letter like that. The document was read by Studio::Received, so it is not deep.
	bool HasHidden(const FDocument& Document, bool bFromTheRight)
	{
		return Document.is_structured() ? std::ranges::any_of(Document, [&](const FDocument& One)
		{ return HasHidden(One, bFromTheRight); })
		                                : Website::WithoutHidden(TextIn(Document), bFromTheRight).size() != TextIn(Document).size();
	}

	// ---- members ----

	// What a member holds, in the words of the rules (PageTold.cpp); nothing for what an assistant is not told of and cannot say.
	FDocument ToldAs(const FMember& Member)
	{
		static constexpr auto Said = std::to_array<std::pair<Studio::EMember, std::string_view>>({
			{Label, "line"},
			{Long, "text"},
			{Words, "runs"},
			{Link, "link"},
			{Picture, "picture"},
			{Icon, "sign"},
			{Flag, "true or false"},
			{Moment, "day and time, 2027-01-31 18:00"},
		});
		const auto Found = std::ranges::find(Said, Member.Kind, &std::pair<Studio::EMember, std::string_view>::first);
		if (Found != Said.end())
		{
			return Found->second;
		}
		if (Member.Kind == Choice)
		{
			return std::vector<std::string_view>(Member.Choices.begin(), Member.Choices.end());
		}
		if (Member.Kind == Number)
		{
			return std::format("whole number from {} to {}", Member.Least, Member.Most);
		}
		if (Member.Kind == Cells)
		{
			return std::format("list of lines, {} at most", Member.Most);
		}
		if (Member.Kind == Lines)
		{
			return std::format("list of objects with the members of \"each\", {} at most", Member.Most);
		}
		return nullptr; // untested: for people who arrange pages, for scripts and for other apps; no kind of piece that is offered has such a member yet
	}
	FDocument MembersToTell(TListView<const FMember> Members)
	{
		FDocument Out = FDocument::object();
		for (const FMember& Member : Members)
		{
			if (FDocument Said = ToldAs(Member); !Said.is_null()) // untested (always so): as above
			{
				Out[Member.Key] = std::move(Said);
			}
		}
		return Out;
	}

	// ---- what may be done ----

	// Whether an assistant can make one of these, and change one.
	bool IsOffered(const FPieceKind& Kind)
	{
		return std::ranges::find(OnlyByPeople, Kind.Type) == OnlyByPeople.end();
	}

	// What an assistant may do with a piece that stands on the page. A form can be moved, but goes away by a person's hand alone,
	// as what strangers send comes in by it. So does a piece of another app: a shop sells by it, and which records it shows is
	// chosen by people, so it is not changed either. What nobody here knows, as its app is away, is not touched: what it does on
	// the page cannot be said. A piece that is hidden from some is moved and no more, for the reason such a section is (IsSetApart).
	struct FRights
	{
		bool bChange, bMove, bRemove;
	};
	FRights RightsOver(const FDocument& Piece, const Website::FBroughtKinds& Kinds)
	{
		const std::string_view Type = TextIn(MemberOf(Piece, "type"));
		const FPieceKind* const Own = Website::FindPiece(Type);
		const bool bSeenByAll = TextIn(MemberOf(Piece, "hide_on")).empty();
		const bool bOfOurs = bSeenByAll && Own != nullptr;
		return {.bChange = bOfOurs && IsOffered(*Own), .bMove = Own != nullptr || Kinds.Find(Type) != nullptr, .bRemove = bOfOurs && Type != "form"};
	}

	// Whether a section opens as a window or is hidden from some. Who arranges the page hardly looks at what they do not see as
	// visitors do, so nobody would notice what an answer wrote there: such a section is moved as a whole and no more.
	bool IsSetApart(const FDocument& Section)
	{
		return !TextIn(MemberOf(Section, "window")).empty() || !TextIn(MemberOf(Section, "hide_on")).empty();
	}

	// A page while the changes are made to it.
	class FPageChange
	{
	public:
		FPageChange(FDocument&& WasPage, const Website::FOffered& WasOffered, const Website::FBroughtKinds& AllKinds)
			: Page(std::move(WasPage)), Offered(WasOffered), Kinds(AllKinds)
		{
		}
		FPageChange(const FPageChange&) = delete;
		FPageChange& operator=(const FPageChange&) = delete;
		FPageChange(FPageChange&&) = delete;
		FPageChange& operator=(FPageChange&&) = delete;
		~FPageChange() = default;

		void MakeAll(const FDocument& Answer)
		{
			const FDocument& Changes = MemberOf(Answer, "changes");
			if (!Changes.is_array() || Answer.size() != 1)
			{
				throw FValidationError("the answer is one object, {\"changes\": [...]}, and nothing else");
			}
			if (Changes.size() > Website::MostChanges)
			{
				throw FValidationError(std::format("there are more than {} changes", Website::MostChanges));
			}
			if (HasHidden(Changes, Offered.bFromTheRight))
			{
				throw FValidationError("there are letters in the answer that nobody sees, or that turn the direction of writing");
			}
			for (const FDocument& Change : Changes)
			{
				++Nth;
				Make(Change);
			}
		}

		FDocument Take()
		{
			return std::move(Page);
		}

	private:
		FDocument Page;
		const Website::FOffered& Offered;
		const Website::FBroughtKinds& Kinds;
		std::map<std::string, std::string, std::less<>> Behind{}; // which section those that were put somewhere were put behind
		size_t Nth = 0;                                           // which change is made, as people count
		size_t NewSections = 0, NewIds = 0;
		const std::chrono::system_clock::rep Began = std::chrono::system_clock::now().time_since_epoch().count();

		[[noreturn]] void Refuse(std::string_view Why) const
		{
			throw FValidationError(std::format("change {}: {}", Nth, Why));
		}
		// A word of the answer, to be said back to it; not a whole book of it.
		static std::string_view Shown(std::string_view Word)
		{
			return Studio::FirstCharacters(Word, 200);
		}

		void Make(const FDocument& Change)
		{
			struct FKindOfChange
			{
				std::array<std::string_view, 6> Needs; // its members beside "do"
				std::string_view Called;
				void (FPageChange::*Work)(const FDocument& Change);
			};
			static constexpr std::array<FKindOfChange, 8> All{{
				{.Needs = {{"after", "section"}}, .Called = "add_section", .Work = &FPageChange::AddSection},
				{.Needs = {{"section", "set"}}, .Called = "set_section", .Work = &FPageChange::SetSection},
				{.Needs = {{"section", "after"}}, .Called = "move_section", .Work = &FPageChange::MoveSection},
				{.Needs = {{"section"}}, .Called = "remove_section", .Work = &FPageChange::RemoveSection},
				{.Needs = {{"section", "piece"}}, .Called = "add_piece", .Work = &FPageChange::AddPiece},
				{.Needs = {{"piece", "set"}}, .Called = "set_piece", .Work = &FPageChange::SetPiece},
				{.Needs = {{"piece", "section", "col", "span", "row", "rows"}}, .Called = "move_piece", .Work = &FPageChange::MovePiece},
				{.Needs = {{"piece"}}, .Called = "remove_piece", .Work = &FPageChange::RemovePiece},
			}};
			const std::string_view Asked = TextIn(MemberOf(Change, "do"));
			const auto Kind = std::ranges::find(All, Asked, &FKindOfChange::Called);
			if (Kind == All.end())
			{
				Refuse(std::format("there is no change \"{}\"", Shown(Asked)));
			}
			size_t Needed = 1; // "do"
			for (const std::string_view Key : Kind->Needs)
			{
				Needed += Key.empty() ? 0U : 1U;
				if (!Key.empty() && !Change.contains(Key))
				{
					Refuse(std::format("\"{}\" is missing", Key));
				}
			}
			if (Change.size() != Needed)
			{
				Refuse(std::format("\"{}\" has a member too many", Asked));
			}
			(this->*(Kind->Work))(Change);
		}

		// ---- finding ----

		FDocument& Sections()
		{
			return Page["sections"];
		}
		// Where the one of that id stands in a list, or its end.
		static size_t PlaceIn(const FDocument& List, std::string_view Id)
		{
			size_t At = 0;
			while (At < List.size() && TextIn(MemberOf(List[At], "id")) != Id)
			{
				++At;
			}
			return At;
		}
		std::string_view IdUnder(const FDocument& Change, std::string_view Key) const
		{
			const FDocument& Id = MemberOf(Change, Key);
			if (!Id.is_string())
			{
				Refuse(std::format("under \"{}\" stands an id", Key));
			}
			return TextIn(Id);
		}
		size_t SectionCalled(std::string_view Id)
		{
			const size_t At = PlaceIn(Sections(), Id);
			if (At == Sections().size())
			{
				throw FMissingError(std::format("change {}: the page has no section \"{}\"", Nth, Shown(Id)));
			}
			return At;
		}
		struct FSpot
		{
			size_t Section = 0, Item = 0;
		};
		FSpot PieceCalled(std::string_view Id)
		{
			for (size_t At = 0; At < Sections().size(); ++At)
			{
				if (const size_t Item = PlaceIn(Sections()[At]["items"], Id); Item < Sections()[At]["items"].size())
				{
					return {.Section = At, .Item = Item};
				}
			}
			throw FMissingError(std::format("change {}: the page has no piece \"{}\"", Nth, Shown(Id)));
		}
		FDocument& PieceAt(const FSpot& Spot)
		{
			return Sections()[Spot.Section]["items"][Spot.Item];
		}

		// An id that nothing has, nor ever had: it ends with the moment this answer was gone through, as those the editor makes hold
		// theirs (newId in blocks.js). Otherwise a link left over from what was removed would lead to what is new, and what is
		// new would be taken for a change of what was published.
		std::string NewId()
		{
			++NewIds;
			return std::format("n{}-{:x}", NewIds, Began);
		}

		// ---- looking at what is said ----

		void RequireLink(const FDocument& Said) const
		{
			if (const std::string_view To = TextIn(Said); !To.empty() && !Offered.Links.contains(To))
			{
				Refuse(std::format("the link \"{}\" was not offered", Shown(To)));
			}
		}
		void RequirePicture(std::string_view Wanted) const
		{
			if (!Website::StoredPictureKey(Wanted).empty() && !Offered.Pictures.contains(Wanted))
			{
				Refuse(std::format("the picture \"{}\" was not offered", Wanted));
			}
		}
		// Refuses a link or a picture among these members that was not offered, and a member an assistant is not told of. What is
		// not what its member holds is let be: RequireContent refuses it.
		void RequireOffered(const FDocument& Said, TListView<const FMember> Members, TListView<const FMember> Line) const
		{
			for (const FMember& Member : Members)
			{
				const FDocument& Value = MemberOf(Said, Member.Key);
				if (Said.contains(Member.Key) && ToldAs(Member).is_null()) // untested: as there
				{
					Refuse(std::format("\"{}\" cannot be said here", Member.Key)); // untested: as there
				}
				if (Member.Kind == Link)
				{
					RequireLink(Value);
				}
				else if (Member.Kind == Picture)
				{
					RequirePicture(TextIn(Value));
				}
				else if (Member.Kind == Words || Member.Kind == Lines)
				{
					for (const FDocument& One : Value)
					{
						if (Member.Kind == Words)
						{
							RequireLink(MemberOf(One, "to"));
						}
						else
						{
							RequireOffered(One, Line, {});
						}
					}
				}
			}
		}
		// Refuses what is no object, a member that is none of these, and in them what was not offered.
		void RequireSaid(const FDocument& Said, TListView<const std::string_view> Keys, const FPieceKind& Kind, TListView<const FMember> Looks) const
		{
			if (!Said.is_object())
			{
				Refuse("what a section or a piece holds is an object");
			}
			const auto IsOne = [](TListView<const FMember> Members, std::string_view Key)
			{ return std::ranges::find(Members, Key, &FMember::Key) != Members.end(); };
			for (const auto& [Key, Value] : Said.items())
			{
				if (!Website::IsAmong(Keys, Key) && !IsOne(Kind.Members, Key) && !IsOne(Looks, Key))
				{
					Refuse(std::format("\"{}\" cannot be said here", Shown(Key)));
				}
			}
			RequireOffered(Said, Kind.Members, Kind.Line);
			RequireOffered(Said, Looks, {}); // untested: no look is a link or a picture yet
		}
		void RequireSection(const FDocument& Said, TListView<const std::string_view> Keys) const
		{
			RequireSaid(Said, Keys, FPieceKind(), Website::MembersOfSections().Looks);
			if (const std::string_view Background = TextIn(MemberOf(Said, "background")); Background.starts_with(Website::ArtBackground))
			{
				RequirePicture(Background.substr(Website::ArtBackground.size()));
			}
		}
		void RequireSeen(const FDocument& Section) const
		{
			if (IsSetApart(Section))
			{
				Refuse(std::format("not everybody sees the section \"{}\": it is moved as a whole and no more", TextIn(MemberOf(Section, "id"))));
			}
		}
		void RequireRight(bool bMay, const FDocument& Piece) const
		{
			if (!bMay)
			{
				Refuse(std::format("this is not done with the piece \"{}\"", TextIn(MemberOf(Piece, "id"))));
			}
		}

		// ---- the changes ----

		// Puts a section behind another, "" for the top; several that are put behind the same one stand in the order they came.
		void PutBehind(FDocument&& Section, std::string_view After)
		{
			size_t Place = After.empty() ? 0 : SectionCalled(After) + 1;
			const auto CameBefore = [&](const FDocument& Other)
			{
				const auto Found = Behind.find(TextIn(MemberOf(Other, "id")));
				return Found != Behind.end() && Found->second == After;
			};
			while (Place < Sections().size() && CameBefore(Sections()[Place]))
			{
				++Place;
			}
			Behind.insert_or_assign(std::string(TextIn(MemberOf(Section, "id"))), std::string(After));
			Sections().insert(Sections().begin() + NumberAs<std::ptrdiff_t>(Place), std::move(Section));
		}
		// Looks at a new piece, and gives it its id.
		void Finish(FDocument& Piece)
		{
			const std::string_view Type = TextIn(MemberOf(Piece, "type"));
			const FPieceKind* const Kind = Website::FindPiece(Type);
			if (Kind == nullptr || !IsOffered(*Kind))
			{
				Refuse(std::format("there is no kind of piece \"{}\" to be added", Shown(Type)));
			}
			RequireSaid(Piece, NewPieceKeys, *Kind, Website::MembersOfPieces().Looks);
			Piece["id"] = NewId();
		}

		void AddSection(const FDocument& Change)
		{
			++NewSections;
			if (NewSections > Website::MostNewSections)
			{
				Refuse(std::format("there are more than {} new sections", Website::MostNewSections));
			}
			FDocument Section = MemberOf(Change, "section");
			RequireSection(Section, NewSectionKeys);
			if (!MemberOf(Section, "items").is_array()) // the changes that follow look for pieces in it
			{
				Refuse("a new section has a list of pieces, \"items\"");
			}
			Section["id"] = NewId();
			for (FDocument& Piece : Section["items"])
			{
				Finish(Piece);
			}
			PutBehind(std::move(Section), IdUnder(Change, "after"));
		}
		void SetSection(const FDocument& Change)
		{
			const FDocument& Set = MemberOf(Change, "set");
			RequireSection(Set, LookKeys);
			const size_t At = SectionCalled(IdUnder(Change, "section"));
			FDocument& Section = Sections()[At];
			RequireSeen(Section);
			Section.update(Set);
		}
		void MoveSection(const FDocument& Change)
		{
			const size_t From = SectionCalled(IdUnder(Change, "section"));
			FDocument Section = std::move(Sections()[From]);
			Sections().erase(From);
			PutBehind(std::move(Section), IdUnder(Change, "after")); // not behind itself: it is not there now
		}
		void RemoveSection(const FDocument& Change)
		{
			const size_t From = SectionCalled(IdUnder(Change, "section"));
			RequireSeen(Sections()[From]);
			for (const FDocument& Piece : Sections()[From]["items"])
			{
				RequireRight(RightsOver(Piece, Kinds).bRemove, Piece);
			}
			Sections().erase(From);
		}
		void AddPiece(const FDocument& Change)
		{
			const size_t At = SectionCalled(IdUnder(Change, "section"));
			FDocument& Section = Sections()[At];
			RequireSeen(Section);
			FDocument Piece = MemberOf(Change, "piece");
			Finish(Piece);
			Section["items"].push_back(std::move(Piece));
		}
		void SetPiece(const FDocument& Change)
		{
			const FSpot Spot = PieceCalled(IdUnder(Change, "piece"));
			FDocument& Piece = PieceAt(Spot);
			RequireRight(RightsOver(Piece, Kinds).bChange, Piece);
			RequireSeen(Sections()[Spot.Section]);
			const FDocument& Set = MemberOf(Change, "set");
			RequireSaid(Set, {}, *Website::FindPiece(TextIn(MemberOf(Piece, "type"))), Website::MembersOfPieces().Looks);
			Piece.update(Set);
		}
		void MovePiece(const FDocument& Change)
		{
			const FSpot From = PieceCalled(IdUnder(Change, "piece"));
			const size_t To = SectionCalled(IdUnder(Change, "section"));
			RequireRight(RightsOver(PieceAt(From), Kinds).bMove, PieceAt(From));
			RequireSeen(Sections()[From.Section]);
			RequireSeen(Sections()[To]);
			for (const std::string_view Key : SpotKeys)
			{
				PieceAt(From)[Key] = MemberOf(Change, Key);
			}
			if (To != From.Section)
			{
				Sections()[To]["items"].push_back(PieceAt(From));
				Sections()[From.Section]["items"].erase(From.Item);
			}
		}
		void RemovePiece(const FDocument& Change)
		{
			const FSpot From = PieceCalled(IdUnder(Change, "piece"));
			RequireRight(RightsOver(PieceAt(From), Kinds).bRemove, PieceAt(From));
			RequireSeen(Sections()[From.Section]);
			Sections()[From.Section]["items"].erase(From.Item);
		}
	};
} // namespace

std::string Website::WithoutHidden(std::string_view Text, bool bFromTheRight)
{
	std::string Out;
	std::string_view Before;
	ForEachLetter(Text, [&](std::string_view Letter)
	{
		Out += IsHidden(Letter, Before, bFromTheRight) ? std::string_view() : Letter;
		Before = Letter;
	});
	return Out;
}

FDocument Website::PiecesToTell()
{
	FDocument Out{{"kinds", FDocument::array()}, {"every_piece", MembersToTell(MembersOfPieces().Looks)}, {"section", MembersToTell(MembersOfSections().Looks)}};
	Out["section"]["background"] = std::vector<std::string_view>(Backgrounds.begin(), Backgrounds.end());
	Out["section"]["background"].push_back(std::string(ArtBackground) + " and a picture");
	for (const FPieceKind& Kind : AllPieces())
	{
		if (!IsOffered(Kind))
		{
			continue;
		}
		FDocument Told{{"type", Kind.Type}, {"members", MembersToTell(Kind.Members)}};
		if (!Kind.Line.empty())
		{
			Told["each"] = MembersToTell(Kind.Line);
		}
		Out["kinds"].push_back(std::move(Told));
	}
	return Out;
}

FDocument Website::WithChanges(FDocument Page, const FDocument& Answer, const FOffered& Offered, const FBroughtKinds& Kinds)
{
	RequireContent(Page, Kinds); // what is changed leans on its shape
	FPageChange Work(std::move(Page), Offered, Kinds);
	Work.MakeAll(Answer);
	FDocument Out = Work.Take();
	RequireContent(Out, Kinds);
	return Out;
}
