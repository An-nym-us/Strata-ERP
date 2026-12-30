// Checking what the website holds (Content.h). Every level is looked at before the one below it, and nothing is copied: a text
// nested a million deep is refused at its second level.
#include "Content.h"
#include "Drawings.h"
#include "Icons.h"
#include "Languages.h"
#include "Strata/Sdk.h"
#include "Theme.h"
#include "studio/Documents.h"
#include "website/Pieces.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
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

	constexpr size_t LongestLabel = 1000;                                  // bytes of a label or the words for a picture
	constexpr size_t LongestLong = 5000;                                   // bytes of plain text of several lines
	constexpr size_t LongestLink = 2000;                                   // bytes
	constexpr size_t LongestPath = 200;                                    // characters
	constexpr size_t LongestId = 40;                                       // characters
	constexpr size_t MostListedOnPage = 5000;                              // lines and cells of all lists of a page: each is drawn with far more letters than it is written with
	constexpr size_t MostSections = 60, MostItems = 200, MostEntries = 30; // items: of one section; entries: of a menu

	// What every item holds, whatever its kind, beside its id, its type and where it stands. `phone`: its place on a phone.
	constexpr auto ItemMembers = std::to_array<FMember>({{.Key = "hide_on", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::HiddenOn}, {.Key = "phone", .Kind = Number, .Least = 1, .Most = Website::MostOnPhone}});
	constexpr auto PlaceKeys = std::to_array<std::string_view>({"id", "type", "col", "span", "row", "rows"});

	constexpr auto SectionMembers = std::to_array<FMember>({{.Key = "name", .Kind = Label}, {.Key = "room", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Rooms}, {.Key = "edge", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Edges}, {.Key = "appear", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Appearances}, {.Key = "hide_on", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::HiddenOn}, {.Key = "ink", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Inks}, {.Key = "still", .Kind = Flag}, {.Key = "pattern", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Patterns}, {.Key = "fades", .Kind = Flag}, {.Key = "window", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Windows}, {.Key = "wait", .Kind = Number, .Least = 0, .Most = Website::LongestWait}, {.Key = "yes", .Kind = Label}, {.Key = "no", .Kind = Label}});
	constexpr auto SectionKeys = std::to_array<std::string_view>({"id", "background", "items"});

	constexpr auto HeaderMembers = std::to_array<FMember>({{.Key = "arrangement", .Kind = Choice, .Least = 0, .Most = 0, .Choices = Website::Headers}, {.Key = "sticky", .Kind = Flag}, {.Key = "name", .Kind = Label}, {.Key = "art", .Kind = Picture}, {.Key = "label", .Kind = Label}, {.Key = "to", .Kind = Link}});
	constexpr auto NoticeMembers = std::to_array<FMember>({{.Key = "title", .Kind = Label}, {.Key = "to", .Kind = Link}});
	constexpr auto EntryLine = std::to_array<FMember>({{.Key = "title", .Kind = Label}, {.Key = "to", .Kind = Link}, {.Key = "text", .Kind = Label}, {.Key = "art", .Kind = Picture}});
	constexpr auto EntryMembers = std::to_array<FMember>({{.Key = "title", .Kind = Label}, {.Key = "to", .Kind = Link}, {.Key = "wide", .Kind = Flag}, {.Key = "list", .Kind = Lines, .Least = 0, .Most = MostEntries}});
	constexpr auto EntryKeys = std::to_array<std::string_view>({"id"});
	// Beside what a page or the website must have; `Languages`: the first is the one the pages are written in.
	constexpr auto PageMembers = std::to_array<FMember>({{.Key = "texts", .Kind = Texts}});
	constexpr auto LanguageLine = std::to_array<FMember>({{.Key = "code", .Kind = Code}, {.Key = "name", .Kind = Label}});
	constexpr auto SiteMembers = std::to_array<FMember>({{.Key = "texts", .Kind = Texts}, {.Key = "languages", .Kind = Lines, .Least = 0, .Most = Website::MostLanguages}});
	constexpr auto SiteKeys = std::to_array<std::string_view>({"theme", "header", "notice", "menu", "footer", "copyright"});
	constexpr auto ThemeKeys = std::to_array<std::string_view>({"look", "main", "second", "spark", "ground", "ink", "heading", "text", "corner", "room"});

	// A word somebody sent, to be said back to them; not a whole book of it.
	constexpr std::string_view Shown(std::string_view Word) noexcept
	{
		return Word.size() <= LongestId ? Word : std::string_view("...");
	}

	// Goes through a page, or what all pages share, once, knowing where it is and which ids it met.
	class FContentCheck
	{
	public:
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
			CheckLanguages(Site);
			if (TextAt(Site, "copyright").size() > LongestLabel)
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
				TakeId(Entries[Nth]);
			}
			CheckSections(Site, "footer", LOCTEXT("TheFooter", "The footer").ToString());
			CheckTranslated(Site);
		}

	private:
		std::string Place{}; // what is being looked at, as a person counts: "Section 2, item 3"
		std::set<std::string, std::less<>> Ids{};
		int ContentsMet = 0;  // lists of the headings
		size_t ListedMet = 0; // lines and cells of lists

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
					if (To.get<std::string>().size() > LongestLong)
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
			const bool bPicture = Background.starts_with(Website::ArtBackground) && Website::IsPicture(Background.substr(Website::ArtBackground.size()));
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
			const Website::FPieceKind* const Kind = Website::FindPiece(Type);
			if (Kind == nullptr)
			{
				RefuseValue("type", Type);
			}
			RequireKeys(Item, PlaceKeys, ItemMembers, Kind->Members);
			TakeId(Item);
			const int64_t Column = NumberAt(Item, "col", 1, Website::Columns);
			const int64_t Span = NumberAt(Item, "span", 1, Website::Columns);
			NumberAt(Item, "row", 1, Website::LastRow);
			NumberAt(Item, "rows", 1, Website::MostRows);
			if (Column + Span > Website::Columns + 1)
			{
				throw FValidationError(FLocText::Format(LOCTEXT("TooWide", "{0}: it reaches past the last of the twelve columns."), Place));
			}
			CheckMembers(Item, ItemMembers, {});
			CheckMembers(Item, Kind->Members, Kind->Line);
			if (Type == "contents" && ContentsMet++ == Website::MostContents)
			{
				throw FValidationError(FLocText::Format(LOCTEXT("TooMany", "{0}: there are more than {1} of \"{2}\"."), Place, Website::MostContents, Type));
			}
		}

		// An object of these members, which may be missing, and of keys that may not.
		void CheckObject(const FDocument& Object, const std::string& Name, Website::FChoices Needed, TListView<const FMember> Members, TListView<const FMember> Line)
		{
			Place = Name;
			RequireKeys(Object, Needed, Members);
			CheckMembers(Object, Members, Line);
		}

		void CheckMembers(const FDocument& Object, TListView<const FMember> Members, TListView<const FMember> Line)
		{
			for (const FMember& Member : Members)
			{
				if (Object.contains(Member.Key))
				{
					CheckMember(Object, Member, Line);
				}
			}
		}

		void CheckMember(const FDocument& Object, const FMember& Member, TListView<const FMember> Line)
		{
			const FDocument& Value = Website::MemberOf(Object, Member.Key);
			if (Member.Kind == Words)
			{
				CheckRuns(Object, Member);
			}
			else if (Member.Kind == Flag)
			{
				if (!Value.is_boolean())
				{
					RefuseKind(Member.Key);
				}
			}
			else if (Member.Kind == Number)
			{
				NumberAt(Object, Member.Key, Member.Least, Member.Most);
			}
			else if (Member.Kind == Cells)
			{
				CheckCells(ListAt(Object, Member.Key, NumberAs<size_t>(Member.Most)), Member.Key);
			}
			else if (Member.Kind == Texts)
			{
				CheckTexts(Value, Member.Key);
			}
			else if (Member.Kind == Lines)
			{
				CheckLines(ListAt(Object, Member.Key, NumberAs<size_t>(Member.Most)), Line);
			}
			else // every other kind is a text
			{
				CheckText(TextAt(Object, Member.Key), Member);
			}
		}

		// A member that is a text, by what the text has to be.
		void CheckText(std::string_view Text, const FMember& Member) const
		{
			if (Text.size() > (Member.Kind == Long ? LongestLong : LongestLink))
			{
				RefuseLong(Member.Key);
			}
			if (Member.Kind == Label && Text.size() > LongestLabel)
			{
				RefuseLong(Member.Key);
			}
			const bool bFits = Member.Kind == Choice ? Website::IsAmong(Member.Choices, Text)
			                                         : Text.empty() || Member.Kind == Label || Member.Kind == Long || (Member.Kind == Link && Website::IsSafeLink(Text)) || (Member.Kind == Picture && Website::IsPicture(Text)) || (Member.Kind == Icon && Website::IsIcon(Text)) || (Member.Kind == Code && Website::IsPlainId(Text)) || (Member.Kind == Moment && Website::IsMoment(Text));
			if (!bFits)
			{
				RefuseValue(Member.Key, Text);
			}
		}

		void CountListed(size_t More)
		{
			ListedMet += More;
			if (ListedMet > MostListedOnPage)
			{
				throw FValidationError(FLocText::Format(LOCTEXT("TooManyLines", "{0}: the lists, tables and questions of one page have more than {1} lines and cells together."), Place, MostListedOnPage));
			}
		}

		void CheckCells(const FDocument& Labels, std::string_view Key)
		{
			CountListed(Labels.size());
			for (const FDocument& Text : Labels)
			{
				if (!Text.is_string() || Strata::HasPart(Website::TextIn(Text), '\0'))
				{
					RefuseKind(Key);
				}
				if (Website::TextIn(Text).size() > LongestLabel)
				{
					RefuseLong(Key);
				}
			}
		}

		void CheckLines(const FDocument& List, TListView<const FMember> Line)
		{
			CountListed(List.size());
			const std::string Name = Place;
			for (size_t Nth = 0; Nth < List.size(); ++Nth)
			{
				CheckObject(List[Nth], FLocText::Format(LOCTEXT("Line", "{0}, line {1}"), Name, Nth + 1), {}, Line, {});
			}
			Place = Name;
		}

		// A text in pieces, each of which can be bold, slanted, marked or a link. `Most` of the member: bytes of all, 0 for any.
		void CheckRuns(const FDocument& Item, const FMember& Member) const
		{
			size_t Length = 0;
			static constexpr auto Needed = std::to_array<std::string_view>({"t"});
			static constexpr auto Allowed = std::to_array<FMember>({{.Key = "b", .Kind = Flag}, {.Key = "i", .Kind = Flag}, {.Key = "m", .Kind = Flag}, {.Key = "to", .Kind = Link}});
			for (const FDocument& Run : ListAt(Item, "text", Studio::LongestContent))
			{
				RequireKeys(Run, Needed, Allowed);
				Length += TextAt(Run, "t").size();
				for (const std::string_view Key : {Allowed.at(0).Key, Allowed.at(1).Key, Allowed.at(2).Key})
				{
					if (Run.contains(Key) && !Website::MemberOf(Run, Key).is_boolean())
					{
						RefuseKind(Key);
					}
				}
				if (Run.contains("to") && !Website::IsSafeLink(TextAt(Run, "to")))
				{
					RefuseValue("to", TextAt(Run, "to"));
				}
			}
			if (Member.Most > 0 && std::cmp_greater(Length, Member.Most))
			{
				RefuseLong(Member.Key);
			}
		}

		// Refuses what is no object, misses one of the keys it needs, or has one that is in none of the lists.
		void RequireKeys(const FDocument& Object, Website::FChoices Needed, TListView<const FMember> Allowed, TListView<const FMember> AllowedToo = {}) const
		{
			if (!Object.is_object())
			{
				throw FValidationError(FLocText::Format(LOCTEXT("NoObject", "{0} cannot be read."), Place));
			}
			for (const std::string_view Key : Needed)
			{
				if (!Object.contains(Key))
				{
					throw FValidationError(FLocText::Format(LOCTEXT("Missing", "{0}: \"{1}\" is missing."), Place, Key));
				}
			}
			for (const auto& [Key, Value] : Object.items())
			{
				if (!Website::IsAmong(Needed, Key) && std::ranges::find(Allowed, Key, &FMember::Key) == Allowed.end() && std::ranges::find(AllowedToo, Key, &FMember::Key) == AllowedToo.end())
				{
					throw FValidationError(FLocText::Format(LOCTEXT("Unknown", "{0}: \"{1}\" is not known here."), Place, Shown(Key)));
				}
			}
		}

		void TakeId(const FDocument& Object)
		{
			const std::string_view Id = TextAt(Object, "id");
			if (!Website::IsPlainId(Id))
			{
				RefuseValue("id", Id);
			}
			if (!Ids.emplace(Id).second)
			{
				throw FValidationError(FLocText::Format(LOCTEXT("Twice", "{0}: the id \"{1}\" is on this page already."), Place, Id));
			}
		}

		// A text of any length; PostgreSQL keeps no zero byte in one.
		[[nodiscard]] std::string_view TextAt(const FDocument& Object, std::string_view Key) const
		{
			const FDocument& Member = Website::MemberOf(Object, Key);
			const std::string_view Text = Website::TextIn(Member);
			if (!Member.is_string() || Strata::HasPart(Text, '\0'))
			{
				RefuseKind(Key);
			}
			return Text;
		}

		[[nodiscard]] const FDocument& ListAt(const FDocument& Object, std::string_view Key, size_t Most) const
		{
			const FDocument& Member = Website::MemberOf(Object, Key);
			if (!Member.is_array())
			{
				RefuseKind(Key);
			}
			if (Member.size() > Most)
			{
				throw FValidationError(FLocText::Format(LOCTEXT("TooMany", "{0}: there are more than {1} of \"{2}\"."), Place, Most, Key));
			}
			return Member;
		}

		// A whole number from `Least` to `Most`.
		int64_t NumberAt(const FDocument& Object, std::string_view Key, int64_t Least, int64_t Most) const
		{
			const int64_t Number = Website::NumberWithin(Website::MemberOf(Object, Key), Least, Most, Least - 1);
			if (Number < Least)
			{
				throw FValidationError(FLocText::Format(LOCTEXT("Number", "{0}: \"{1}\" is a whole number from {2} to {3}."), Place, Key, Least, Most));
			}
			return Number;
		}

		[[noreturn]] void RefuseLong(std::string_view Key) const
		{
			throw FValidationError(FLocText::Format(LOCTEXT("TooLong", "{0}: \"{1}\" is too long."), Place, Key));
		}
		[[noreturn]] void RefuseValue(std::string_view Key, std::string_view Value) const
		{
			throw FValidationError(FLocText::Format(LOCTEXT("Value", "{0}: \"{1}\" cannot be \"{2}\"."), Place, Key, Shown(Value)));
		}
		[[noreturn]] void RefuseKind(std::string_view Key) const
		{
			throw FValidationError(FLocText::Format(LOCTEXT("Kind", "{0}: \"{1}\" cannot be read."), Place, Key));
		}
	};
} // namespace

const FDocument& Website::MemberOf(const FDocument& Document, std::string_view Key)
{
	// Given for a member that is not there. It owns no memory, so nothing of it is left to end when the library goes.
	alignas(FDocument) static constinit std::array<std::byte, sizeof(FDocument)> Room{};
	static const FDocument& Nothing = *std::construct_at([]
	{
		void* const Place = Room.data();
		return static_cast<FDocument*>(Place);
	}());
	const auto Found = Document.find(Key);
	return Found == Document.end() ? Nothing : *Found;
}

std::string_view Website::TextIn(const FDocument& Document) noexcept
{
	const auto* const Text = Document.get_ptr<const std::string*>();
	return (Text != nullptr) ? std::string_view(*Text) : std::string_view();
}

int64_t Website::NumberWithin(const FDocument& Document, int64_t Least, int64_t Most, int64_t Otherwise)
{
	// One past what a signed number holds is read as another: the document says of itself which it is.
	const int64_t Number = Document.is_number_integer() && !(Document.is_number_unsigned() && std::cmp_greater(Document.get<uint64_t>(), Most)) ? Document.get<int64_t>() : Otherwise;
	return Number >= Least && Number <= Most ? Number : Otherwise;
}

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

bool Website::IsPlainId(std::string_view Text)
{
	return !Text.empty() && Text.size() <= LongestId && std::ranges::all_of(Text, [](char Letter) noexcept
	{ return Ascii::IsLetterOrDigit(Letter) || Letter == '_' || Letter == '-'; });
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

void Website::RequireContent(const FDocument& Content)
{
	FContentCheck().CheckPage(Content);
}

void Website::RequireSite(const FDocument& Site)
{
	FContentCheck().CheckSite(Site);
}

#undef LOCTEXT_NAMESPACE
