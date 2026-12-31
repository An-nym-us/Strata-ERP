// Checking what the website holds (Content.h). Every level is looked at before the one below it, and nothing is copied: a text
// nested a million deep is refused at its second level.
#include "Content.h"
#include "BroughtKinds.h"
#include "Drawings.h"
#include "FormRules.h"
#include "Icons.h"
#include "Languages.h"
#include "Strata/Sdk.h"
#include "Theme.h"
#include "studio/Documents.h"
#include "studio/Grid.h"
#include "studio/Members.h"
#include "website/Pieces.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#define LOCTEXT_NAMESPACE "Website"

using namespace Strata;
using Studio::FDocument;

namespace
{
	using enum Website::EMember;
	using Website::FMember;

	constexpr size_t LongestOwn = 450;                                     // bytes of a small word the website gives itself: 150 letters of any language (OwnWords.vue)
	constexpr int64_t MostFilledIn = 3;                                    // places in one of them that are filled in
	constexpr size_t LongestLink = 2000;                                   // bytes
	constexpr size_t LongestPath = 200;                                    // characters
	constexpr size_t LongestUnknown = 20000;                               // bytes of a piece whose app is not there
	constexpr size_t MostListedOnPage = 5000;                              // lines and cells of all lists of a page: each is drawn with far more letters than it is written with
	constexpr size_t MostSections = 60, MostItems = 200, MostEntries = 30; // items: of one section; entries: of a menu

	// What every item holds, whatever its kind, beside its id, its type and where it stands. `phone`: its place on a phone;
	// `appear` and the two after it: how it comes into view; then where it stands in its place, and the box behind it, whose keys
	// all begin with "box". The first `ItemShown` say to whom and where it is shown, so one more of those goes before `appear` and
	// is counted: an assistant may set the others (PageChanges.h).
	constexpr size_t ItemShown = 2;
	constexpr auto ItemMembers = std::to_array<FMember>({{.Key = "hide_on", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::HiddenOn}, {.Key = "phone", .Kind = Number, .Least = 1, .Most = Website::MostOnPhone}, {.Key = "appear", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Appearances}, {.Key = "appear_by", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Strengths}, {.Key = "appear_after", .Kind = Number, .Least = 0, .Most = Website::LongestDelay}, {.Key = "stands", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::ItemStands}, {.Key = "box", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::BoxGrounds}, {.Key = "box_line", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::BoxLines}, {.Key = "box_corner", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::BoxCorners}, {.Key = "box_shadow", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::BoxShadows}, {.Key = "box_room", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::BoxRooms}});

	// `still` and `fades` are what `drift` and `mix` were at first: a page that says them is taken and drawn as ever. The first
	// `SectionShown` say to whom and when it is shown, and are counted as above.
	constexpr size_t SectionShown = 5;
	constexpr auto SectionMembers = std::to_array<FMember>({{.Key = "hide_on", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::HiddenOn}, {.Key = "window", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Windows}, {.Key = "wait", .Kind = Number, .Least = 0, .Most = Website::LongestWait}, {.Key = "yes", .Kind = Label}, {.Key = "no", .Kind = Label}, {.Key = "name", .Kind = Label}, {.Key = "room", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Rooms}, {.Key = "edge", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Edges}, {.Key = "appear", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Appearances}, {.Key = "ink", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Inks}, {.Key = "still", .Kind = Flag}, {.Key = "pattern", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Patterns}, {.Key = "fades", .Kind = Flag}, {.Key = "mix", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Tints}, {.Key = "mix_way", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::TintWays}, {.Key = "mix_by", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Strengths}, {.Key = "figure", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::SectionFigures}, {.Key = "figure_in", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::FigureColours}, {.Key = "figure_at", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::FigurePlaces}, {.Key = "drift", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Drifts}, {.Key = "appear_by", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Strengths}, {.Key = "in_turn", .Kind = Flag}, {.Key = "height", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Heights}, {.Key = "stands", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Stands}, {.Key = "width", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Widths}, {.Key = "room_above", .Kind = Number, .Least = 0, .Most = Website::MostRoomStep}, {.Key = "room_below", .Kind = Number, .Least = 0, .Most = Website::MostRoomStep}, {.Key = "apart", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Gaps}, {.Key = "shade", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Shades}, {.Key = "shade_in", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Tints}, {.Key = "focus", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::SectionFocuses}});
	constexpr auto SectionKeys = std::to_array<std::string_view>({"id", "background", "items"});

	// What a line of a form that begins a step can say; the other lines are questions, as Pieces.cpp has them.
	constexpr auto StepMembers = std::to_array<FMember>({{.Key = "kind", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::QuestionKinds}, {.Key = "title", .Kind = Label}, {.Key = "hint", .Kind = Label}});

	constexpr auto HeaderMembers = std::to_array<FMember>({{.Key = "arrangement", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Headers}, {.Key = "sticky", .Kind = Flag}, {.Key = "name", .Kind = Label}, {.Key = "art", .Kind = Picture}, {.Key = "label", .Kind = Label}, {.Key = "to", .Kind = Link}, {.Key = "tab", .Kind = Picture}, {.Key = "fit", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Fits}, {.Key = "logo_size", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::LogoSizes}, {.Key = "logo_alone", .Kind = Flag}}); // tab: the picture a browser shows beside the page's name
	constexpr auto NoticeMembers = std::to_array<FMember>({{.Key = "title", .Kind = Label}, {.Key = "to", .Kind = Link}});
	constexpr auto EntryLine = std::to_array<FMember>({{.Key = "title", .Kind = Label}, {.Key = "to", .Kind = Link}, {.Key = "text", .Kind = Label}, {.Key = "art", .Kind = Picture}, {.Key = "id", .Kind = Code}}); // id: for the editor alone, nothing is drawn from it
	constexpr auto EntryMembers = std::to_array<FMember>({{.Key = "title", .Kind = Label}, {.Key = "to", .Kind = Link}, {.Key = "wide", .Kind = Flag}, {.Key = "list", .Kind = Lines, .Least = 0, .Most = MostEntries}});
	constexpr auto EntryKeys = std::to_array<std::string_view>({"id"});
	// Beside what a page or the website must have; `Languages`: the first is the one the pages are written in.
	constexpr auto PageMembers = std::to_array<FMember>({{.Key = "texts", .Kind = Texts}});
	constexpr auto LanguageLine = std::to_array<FMember>({{.Key = "code", .Kind = Code}, {.Key = "name", .Kind = Label}});
	constexpr auto SiteMembers = std::to_array<FMember>({{.Key = "texts", .Kind = Texts}, {.Key = "own_words", .Kind = Texts}, {.Key = "languages", .Kind = Lines, .Least = 0, .Most = Website::MostLanguages}, {.Key = "first_visit", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::FirstVisits}});
	constexpr auto SiteKeys = std::to_array<std::string_view>({"theme", "header", "notice", "menu", "footer", "copyright"});
	constexpr auto ThemeKeys = std::to_array<std::string_view>({"look", "main", "second", "spark", "ground", "ink", "heading", "text", "corner", "room"});

	// Goes through a page, or what all pages share, with the walk that is shared with everything Studio arranges.
	class FContentCheck : public Studio::TMemberCheck<FContentCheck>
	{
	public:
		explicit FContentCheck(const Website::FBroughtKinds& Kinds)
			: Brought(Kinds)
		{
		}
		FContentCheck(const FContentCheck&) = delete;
		FContentCheck& operator=(const FContentCheck&) = delete;
		FContentCheck(FContentCheck&&) = delete;
		FContentCheck& operator=(FContentCheck&&) = delete;
		~FContentCheck() = default;

		void CheckPage(const FDocument& Content)
		{
			Place = LOCTEXT("ThePage", "The page").ToString();
			static constexpr auto Keys = std::to_array<std::string_view>({"sections"});
			CheckObject(Content, Place, Keys, PageMembers, {});
			CheckSections(Content, "sections", Place);
			CheckTranslated(Content);
		}

		void CheckSite(const FDocument& Site)
		{
			Place = LOCTEXT("TheSite", "The website").ToString();
			CheckObject(Site, Place, SiteKeys, SiteMembers, LanguageLine);
			CountLists(Site, SiteMembers, LanguageLine);
			CheckLanguages(Site);
			CheckOwnWords(Site);
			if (TextAt(Site, "copyright").size() > LongestLine)
			{
				RefuseLong("copyright");
			}
			CheckTheme(Website::MemberOf(Site, "theme"));
			CheckObject(Website::MemberOf(Site, "header"), LOCTEXT("TheHeader", "The header").ToString(), {}, HeaderMembers, {});
			CheckObject(Website::MemberOf(Site, "notice"), LOCTEXT("TheNotice", "The notice").ToString(), {}, NoticeMembers, {});
			Place = LOCTEXT("TheMenu", "The menu").ToString();
			const FDocument& Entries = ListAt(Site, "menu", MostEntries);
			for (size_t Nth = 0; Nth < Entries.size(); ++Nth)
			{
				CheckObject(Entries[Nth], FLocText::Format(LOCTEXT("Entry", "Menu entry {0}"), Nth + 1), EntryKeys, EntryMembers, EntryLine);
				CountLists(Entries[Nth], EntryMembers, EntryLine);
				TakeId(Entries[Nth]);
			}
			CheckSections(Site, "footer", LOCTEXT("TheFooter", "The footer").ToString());
			CheckTranslated(Site);
		}

		// The pictures people added that were met on the way.
		Website::FNamedPictures TakeNamed()
		{
			return std::move(Named);
		}

		void CheckPiece(const FDocument& Item)
		{
			Place = LOCTEXT("ThePiece", "The piece").ToString();
			CheckItem(Item);
		}

		// The kinds of members only a website has (TMemberCheck).
		bool FitsOwn(std::string_view Text, Website::EMember Kind) const
		{
			return (Kind == Link && Website::IsSafeLink(Text)) || (Kind == Picture && TakePicture(Text)) || (Kind == Icon && Website::IsIcon(Text)) || (Kind == Moment && Website::IsMoment(Text));
		}
		void CheckOwn(const FDocument& Object, const FMember& Member)
		{
			if (Member.Kind == Words)
			{
				CheckRuns(Object, Member);
			}
			else if (Member.Kind == Reference)
			{
				CheckRecords(Object, Member);
			}
			else
			{
				CheckTexts(Website::MemberOf(Object, Member.Key), Member.Key);
			}
		}

	private:
		const Website::FBroughtKinds& Brought;
		mutable Website::FNamedPictures Named{};
		int ContentsMet = 0;   // lists of the headings
		size_t BroughtMet = 0; // pieces of other apps
		size_t ListedMet = 0;  // lines and cells of lists

		// Whether this names a picture; one somebody added is remembered with the place it stands at.
		bool TakePicture(std::string_view Name) const
		{
			if (const std::string_view Key = Website::StoredPictureKey(Name); !Key.empty())
			{
				Named.emplace(Key, Place);
			}
			return Website::IsPicture(Name);
		}

		// Counts lines or cells of a list, and refuses them where all lists of the page have too many together.
		void CountListed(size_t More)
		{
			ListedMet += More;
			if (ListedMet > MostListedOnPage)
			{
				throw FValidationError(FLocText::Format(LOCTEXT("TooManyLines", "{0}: the lists, tables and questions of one page have more than {1} lines and cells together."), Place, MostListedOnPage));
			}
		}

		// The same for every list of an object, whose lines have the members `Line`. Each was looked at by itself before.
		void CountLists(const FDocument& Object, TListView<const FMember> Members, TListView<const FMember> Line)
		{
			const std::string Name = Place;
			for (const FMember& Member : Members)
			{
				if (Member.Kind != Lines && Member.Kind != Cells)
				{
					continue;
				}
				const FDocument& List = Website::MemberOf(Object, Member.Key);
				CountListed(List.size());
				for (size_t Nth = 0; Member.Kind == Lines && Nth < List.size(); ++Nth)
				{
					Place = PlaceOfLine(Name, Nth);
					CountCells(List[Nth], Line);
				}
				Place = Name;
			}
		}
		void CountCells(const FDocument& Object, TListView<const FMember> Line)
		{
			for (const FMember& Member : Line)
			{
				CountListed(Member.Kind == Cells ? Website::MemberOf(Object, Member.Key).size() : 0);
			}
		}

		void CheckLanguages(const FDocument& Site) const
		{
			std::set<std::string, std::less<>> Known;
			for (const Website::FLanguage& One : Website::LanguagesOf(Site))
			{
				if (One.Code.empty() || !Known.insert(One.Code).second)
				{
					RefuseValue("languages", One.Code);
				}
				if (One.Name.empty())
				{
					RefuseValue("name", One.Name);
				}
			}
		}

		// {"fr": {"Good morning": "Bonjour"}}: what a language is called, and texts by texts.
		void CheckTexts(const FDocument& ByLanguage, std::string_view Key) const
		{
			if (!ByLanguage.is_object() || ByLanguage.size() > Website::MostLanguages)
			{
				RefuseKind(Key);
			}
			for (const auto& [Language, Found] : ByLanguage.items())
			{
				if (!Website::IsPlainId(Language))
				{
					RefuseValue(Key, Language);
				}
				if (!Found.is_object() || Found.size() > Website::MostTexts)
				{
					RefuseKind(Key);
				}
				for (const auto& [From, To] : Found.items())
				{
					if (!To.is_string() || Strata::HasPart((From + To.get<std::string>()), '\0'))
					{
						RefuseKind(Key);
					}
					if (To.get<std::string>().size() > LongestOfLong)
					{
						RefuseLong(Key);
					}
				}
			}
		}

		// A short text that stands in a thousand places can have a long translation: what counts is how long all of it gets.
		static void CheckTranslated(const FDocument& Document)
		{
			for (const auto& [Language, Found] : Website::MemberOf(Document, "texts").items())
			{
				if (Website::LengthIn(Document, Language) > Studio::LongestContent)
				{
					throw FValidationError(FLocText::Format(LOCTEXT("LongTranslation", "In \"{0}\" there are too many words."), Language));
				}
			}
		}

		// A small word of the website stands wherever a page needs it, "Yes" in every ticked cell of a table, and the name of a
		// question in each of its places: so it stays short, and has few of these.
		static void CheckOwnWords(const FDocument& Site)
		{
			for (const FDocument& Found : Website::MemberOf(Site, "own_words"))
			{
				for (const auto& [English, Said] : Found.items())
				{
					const std::string_view Text = Website::TextIn(Said);
					if (Text.size() > LongestOwn || std::ranges::count(Text, '{') > MostFilledIn)
					{
						throw FValidationError(FLocText::Format(LOCTEXT("LongOwnWord", "What the website says for \"{0}\" is too long."), Shown(English)));
					}
				}
			}
		}

		void CheckTheme(const FDocument& Theme)
		{
			Place = LOCTEXT("TheTheme", "The look").ToString();
			RequireKeys(Theme, ThemeKeys, {});
			if (!Website::IsPlainId(TextAt(Theme, "look")))
			{
				RefuseValue("look", TextAt(Theme, "look"));
			}
			for (const std::string_view Key : {"main", "second", "spark", "ground", "ink"})
			{
				if (!Website::IsColour(TextAt(Theme, Key)))
				{
					RefuseValue(Key, TextAt(Theme, Key));
				}
			}
			for (const std::string_view Key : {"heading", "text"})
			{
				if (!Website::IsFont(TextAt(Theme, Key)))
				{
					RefuseValue(Key, TextAt(Theme, Key));
				}
			}
			NumberAt(Theme, "corner", 0, Website::MostCorner);
			NumberAt(Theme, "room", Website::LeastRoom, Website::MostRoom);
		}

		void CheckSections(const FDocument& Holder, std::string_view Key, const std::string& Name)
		{
			Place = Name;
			const FDocument& Sections = ListAt(Holder, Key, MostSections);
			for (size_t Nth = 0; Nth < Sections.size(); ++Nth)
			{
				CheckSection(Sections[Nth], FLocText::Format(LOCTEXT("Section", "Section {0}"), Nth + 1));
			}
		}

		void CheckSection(const FDocument& Section, const std::string& Name)
		{
			CheckObject(Section, Name, SectionKeys, SectionMembers, {});
			TakeId(Section);
			const std::string_view Background = TextAt(Section, "background");
			const bool bPicture = Background.starts_with(Website::ArtBackground) && TakePicture(Background.substr(Website::ArtBackground.size()));
			if (!bPicture && !Website::IsAmong(Website::Backgrounds, Background))
			{
				RefuseValue("background", Background);
			}
			const FDocument& Items = ListAt(Section, "items", MostItems);
			for (size_t Nth = 0; Nth < Items.size(); ++Nth)
			{
				Place = FLocText::Format(LOCTEXT("Item", "{0}, item {1}"), Name, Nth + 1);
				CheckItem(Items[Nth]);
			}
		}

		void CheckItem(const FDocument& Item)
		{
			const std::string_view Type = Website::TextIn(Website::MemberOf(Item, "type"));
			if (Website::IsBroughtType(Type))
			{
				CheckBrought(Item, Type);
				return;
			}
			const Website::FPieceKind* const Kind = Website::FindPiece(Type);
			if (Kind == nullptr)
			{
				RefuseValue("type", Type);
			}
			RequireKeys(Item, Studio::PlaceKeys, ItemMembers, Kind->Members);
			TakeId(Item);
			CheckPlace(Item);
			CheckMembers(Item, ItemMembers, {});
			CheckMembers(Item, Kind->Members, Kind->Line);
			CountLists(Item, Kind->Members, Kind->Line);
			if (Type == "contents" && ContentsMet++ == Website::MostContents)
			{
				RefuseMany(Website::MostContents, Type);
			}
			if (Type == "form")
			{
				CheckForm(Item);
			}
		}

		// A piece that another app brings.
		void CheckBrought(const FDocument& Item, std::string_view Type)
		{
			if (++BroughtMet > Website::MostBrought)
			{
				throw FValidationError(FLocText::Format(LOCTEXT("ManyBrought", "{0}: a page has {1} pieces that other apps bring at the most, since each of them takes time to draw."), Place, Website::MostBrought));
			}
			RequireSaid(Item, Studio::PlaceKeys);
			TakeId(Item);
			CheckPlace(Item);
			CheckMembers(Item, ItemMembers, {});
			const Website::FBroughtKind* const Kind = Brought.Find(Type);
			TListView<const FMember> Has;
			if (Kind != nullptr)
			{
				Has = Kind->Members();
				RequireKeys(Item, Studio::PlaceKeys, ItemMembers, Kind->Allowed);
				CheckMembers(Item, Has, {});
				CountLists(Item, Has, {});
			}
			for (const auto& [Key, Value] : Item.items())
			{
				if (!Website::IsMemberOfAll(Key) && std::ranges::find(Has, Key, &FMember::Key) == Has.end())
				{
					CheckPlain(Key, Value);
				}
			}
			if (Kind == nullptr && Item.dump(-1, ' ', false, FDocument::error_handler_t::replace).size() > LongestUnknown)
			{
				RefuseLong(Type);
			}
		}

		// What nobody here knows the meaning of, as its app is gone or asks for it no more: a text, a number, a flag, or a list of
		// those. It is kept and never drawn.
		void CheckPlain(const std::string& Key, const FDocument& Value) const
		{
			const auto Check = [&](const FDocument& One)
			{
				if (!Website::IsPlainId(Key) || !(One.is_string() || One.is_number() || One.is_boolean()) || Strata::HasPart(Website::TextIn(One), '\0'))
				{
					RefuseKind(Shown(Key));
				}
				if (Website::TextIn(One).size() > LongestOfLong)
				{
					RefuseLong(Key);
				}
			};
			if (Value.is_array())
			{
				std::ranges::for_each(Value, Check);
				return;
			}
			Check(Value);
		}

		// The number of a record, 0 where none is chosen, or a list of `Most` of them. Whether there is one is for the app to look
		// at when it is drawn: it may be gone by then, or be none of what everybody sees.
		void CheckRecords(const FDocument& Object, const FMember& Member) const
		{
			constexpr int64_t Largest = std::numeric_limits<int64_t>::max();
			if (Member.Most == 0)
			{
				NumberAt(Object, Member.Key, 0, Largest);
				return;
			}
			for (const FDocument& One : ListAt(Object, Member.Key, NumberAs<size_t>(Member.Most)))
			{
				if (Website::NumberWithin(One, 1, Largest, 0) == 0)
				{
					RefuseKind(Member.Key);
				}
			}
		}

		// What holds of a form as a whole: so many steps, which ask nothing, and a name of its own for each question others wait for.
		void CheckForm(const FDocument& Form)
		{
			const std::string Name = Place;
			const FDocument& Lines = Website::LinesOfForm(Form);
			std::set<std::string, std::less<>> Keys;
			for (size_t Nth = 0; Nth < Lines.size(); ++Nth)
			{
				Place = PlaceOfLine(Name, Nth);
				if (Website::IsStep(Lines[Nth]))
				{
					RequireKeys(Lines[Nth], {}, StepMembers);
				}
				const std::string_view Key = Website::TextIn(Website::MemberOf(Lines[Nth], "key"));
				if (!Key.empty() && !Keys.emplace(Key).second)
				{
					RefuseValue("key", Key);
				}
			}
			Place = Name;
			if (std::cmp_greater(std::ranges::count_if(Lines, Website::IsStep), Website::MostSteps))
			{
				RefuseMany(Website::MostSteps, "step");
			}
			std::set<int64_t> People;
			for (const FDocument& One : Website::MemberOf(Form, Website::ToldMember))
			{
				if (!People.insert(One.get<int64_t>()).second) // whole numbers, as CheckRecords found them
				{
					RefuseValue(Website::ToldMember, One.dump());
				}
			}
		}

		// A text in pieces, each with looks of its own or a link (MembersOfRuns). `Most` of the member: bytes of all, 0 for any; its
		// `Choices`: the beginnings of lines it takes, none for a text that has no lists. One of any length has as many runs as the page
		// has room for: pages with more than MostRuns are there, and have to stay open to be changed.
		void CheckRuns(const FDocument& Item, const FMember& Member)
		{
			size_t Length = 0;
			static constexpr auto Needed = std::to_array<std::string_view>({"t"});
			const size_t Most = Member.Most > 0 ? size_t{Website::MostRuns} : Studio::LongestContent;
			for (const FDocument& Run : ListAt(Item, Member.Key, Most))
			{
				RequireKeys(Run, Needed, Website::MembersOfRuns());
				Length += TextAt(Run, "t").size();
				CheckMembers(Run, Website::MembersOfRuns(), {});
				if (Run.contains("to") && TextAt(Run, "to").empty()) // a run without a link says none, and not an empty one
				{
					RefuseValue("to", "");
				}
				if (Run.contains("begins") && !Website::IsAmong(Member.Choices, TextAt(Run, "begins")))
				{
					RefuseValue("begins", TextAt(Run, "begins"));
				}
			}
			if (Member.Most > 0 && std::cmp_greater(Length, Member.Most))
			{
				RefuseLong(Member.Key);
			}
		}
	};
} // namespace

bool Website::IsMoment(std::string_view Text)
{
	constexpr std::string_view Pattern = "0000-00-00 00:00";
	const auto Part = [&](size_t At, size_t Count)
	{
		int Value = 0;
		for (const char Digit : Text.substr(At, Count))
		{
			Value = (Value * 10) + (Digit - '0');
		}
		return Value;
	};
	const bool bShape = std::ranges::equal(Text, Pattern, [](char Letter, char Like) noexcept
	{ return Like == '0' ? Ascii::IsDigit(Letter) : Letter == Like; });
	return bShape && Part(11, 2) < 24 && Part(14, 2) < 60 && (std::chrono::year(Part(0, 4)) / Part(5, 2) / Part(8, 2)).ok();
}

// review: what passes against how browsers read a link, and that no link, picture or language address goes round this
bool Website::IsSafeLink(std::string_view Link)
{
	const bool bPlain = Link.size() <= LongestLink && std::ranges::none_of(Link, [](char Letter) noexcept
	{ return NumberCutTo<unsigned char>(Letter) <= ' ' || Letter == '\x7f' || Strata::HasPart(std::string_view("\\\"<>`"), Letter); });
	if (!bPlain || Link.empty())
	{
		return false;
	}
	if (Link.front() == '/')
	{
		return !Link.starts_with("//");
	}
	if (Link.front() == '#')
	{
		return IsPlainId(Link.substr(1));
	}
	for (const std::string_view Start : {"https://", "http://", "mailto:", "tel:"})
	{
		if (Link.starts_with(Start))
		{ // somebody or some place follows: a host, an address or a number
			const std::string_view Rest = Link.substr(Start.size());
			return !Rest.empty() && (Ascii::IsLetterOrDigit(Rest.front()) || Rest.front() == '+' || Rest.front() == '[' || (NumberCutTo<unsigned char>(Rest.front()) & 0x80U) != 0); // the last: a letter English has not
		}
	}
	return false;
}

std::vector<std::string> Website::ChoicesOf(const FDocument& Question)
{
	std::vector<std::string> Out;
	std::string_view Rest = TextIn(MemberOf(Question, "choices"));
	while (!Rest.empty())
	{
		const size_t End = std::min(Rest.find('\n'), Rest.size());
		std::string Choice;
		bool bSpace = false;
		for (const char Letter : Rest.substr(0, End))
		{
			const bool bBlank = NumberCutTo<unsigned char>(Letter) <= ' ' || Letter == '\x7f';
			if (!bBlank && bSpace && !Choice.empty())
			{
				Choice += ' ';
			}
			if (!bBlank)
			{
				Choice += Letter;
			}
			bSpace = bBlank;
		}
		if (!Choice.empty())
		{
			Out.push_back(std::move(Choice));
		}
		Rest.remove_prefix(std::min(End + 1, Rest.size()));
	}
	return Out;
}

bool Website::IsPagePath(std::string_view Path)
{
	if (Path.empty())
	{
		return true;
	}
	const bool bLetters = Path.size() <= LongestPath && std::ranges::all_of(Path, [](char Letter) noexcept
	{ return Ascii::IsSmallLetter(Letter) || Ascii::IsDigit(Letter) || Letter == '-' || Letter == '/'; });
	const bool bParts = Path.front() != '/' && Path.back() != '/' && !Strata::HasPart(Path, "//");
	return bLetters && bParts && Path.substr(0, Path.find('/')) != "assets";
}

Website::FCommonMembers Website::MembersOfSections()
{
	const TListView<const FMember> All = SectionMembers;
	return {.Shown = All.first(SectionShown), .Looks = All.subspan(SectionShown)};
}

Website::FCommonMembers Website::MembersOfPieces()
{
	const TListView<const FMember> All = ItemMembers;
	return {.Shown = All.first(ItemShown), .Looks = All.subspan(ItemShown)};
}

bool Website::IsMemberOfAll(std::string_view Key)
{
	return IsAmong(Studio::PlaceKeys, Key) || std::ranges::find(ItemMembers, Key, &FMember::Key) != ItemMembers.end();
}

Website::FNamedPictures Website::RequireContent(const FDocument& Content, const FBroughtKinds& Kinds)
{
	FContentCheck Check(Kinds);
	Check.CheckPage(Content);
	return Check.TakeNamed();
}

Website::FNamedPictures Website::RequireSite(const FDocument& Site, const FBroughtKinds& Kinds)
{
	FContentCheck Check(Kinds);
	Check.CheckSite(Site);
	return Check.TakeNamed();
}

void Website::RequirePiece(const FDocument& Item, const FBroughtKinds& Kinds)
{
	FContentCheck(Kinds).CheckPiece(Item);
}

#undef LOCTEXT_NAMESPACE
