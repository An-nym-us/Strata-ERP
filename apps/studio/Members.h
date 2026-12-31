// What the parts of an arrangement can hold, said as tables of members, and the walk that checks a part against its table: the
// pieces of a web page (apps/website/Pieces.h) and the tiles of a dashboard (DashboardContent.h). An app that builds on Studio is
// a library of its own, so all of it is here and nothing in a .cpp.
#pragma once

#include "Documents.h"
#include "FieldKinds.h"
#include "Grid.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace Studio
{
	using FChoices = Strata::TListView<const std::string_view>; // the first is what counts where nothing is said

	// What a member of a part is.
	enum class EMember : uint8_t
	{
		Label,  // a line of plain text
		Long,   // plain text of several lines
		Plain,  // a line that no visitor reads, so nobody translates it
		Choice, // one of a few words
		Number, // a whole number from `Least` to `Most`
		Flag,
		Code,  // letters, digits, "_" and "-", as film sites name a film
		Cells, // a list of labels, `Most` of them at the most
		Lines, // a list of objects, each with the members of the kind's Line, `Most` of them at the most

		// Texts the app that has them checks itself (FitsOwn):
		Link,    // where it leads, or nowhere
		Picture, // the name of a picture, or none
		Icon,    // one of the website's, or none
		Moment,  // "2027-01-31 18:00", or none
		Name,    // of a model or a field, "partner_id"

		// And what is none (CheckOwn):
		Words,     // text in runs, each of which can be bold, slanted, marked or a link
		Texts,     // by language, what is said for a text: {"fr": {"Good morning": "Bonjour"}}
		Names,     // a list of names, from `Least` to `Most` of them
		Rules,     // which records count (Conditions.h), `Most` at the most; an empty list for all
		Reference, // a record by the name its app gave it or by its number, "" for none
	};
	struct FMember
	{
		std::string_view Key;
		EMember Kind;
		int64_t Least = 0, Most = 0; // of a Label or a Long, `Most` counts its characters; 0: as long as any may be
		FChoices Choices = {};
	};

	inline bool IsAmong(FChoices Choices, std::string_view Word)
	{
		return std::ranges::find(Choices, Word) != Choices.end();
	}

	// Given for a member that is not there: a document that is nothing (null). It owns no memory, so nothing of it is left to end when
	// the library goes.
	class FNoMember
	{
	public:
		FNoMember() noexcept
			: Held(std::construct_at(PlaceIn(Room.data())))
		{
		}
		FNoMember(const FNoMember&) = delete;
		FNoMember& operator=(const FNoMember&) = delete;
		FNoMember(FNoMember&&) = delete;
		FNoMember& operator=(FNoMember&&) = delete;
		~FNoMember() = default;
		[[nodiscard]] const FDocument& Document() const noexcept
		{
			return *Held;
		}

	private:
		static FDocument* PlaceIn(void* InRoom) noexcept
		{
			return static_cast<FDocument*>(InRoom);
		}

		alignas(FDocument) std::array<std::byte, sizeof(FDocument)> Room{};
		const FDocument* const Held;
	};

	// The member of a document, or nothing (null) where there is none. It is not copied: what is asked may be nested without end.
	inline const FDocument& MemberAt(const FDocument& Document, std::string_view Key)
	{
		static const FNoMember Nothing;
		const auto Found = Document.find(Key);
		return Found == Document.end() ? Nothing.Document() : *Found;
	}

	// The text a document is, empty where it is none.
	inline std::string_view TextIn(const FDocument& Document) noexcept
	{
		const auto* const Text = Document.get_ptr<const std::string*>();
		return (Text != nullptr) ? std::string_view(*Text) : std::string_view();
	}

	// The whole number a document is, `Otherwise` where it is none from `Least` to `Most`.
	inline int64_t NumberWithin(const FDocument& Document, int64_t Least, int64_t Most, int64_t Otherwise)
	{
		// One past what a signed number holds is read as another: the document says of itself which it is.
		const int64_t Number = Document.is_number_integer() && !(Document.is_number_unsigned() && std::cmp_greater(Document.get<uint64_t>(), Most)) ? Document.get<int64_t>() : Otherwise;
		return Number >= Least && Number <= Most ? Number : Otherwise;
	}

	inline constexpr size_t LongestId = 40; // characters

	// 1 to 40 letters, digits, "_" and "-".
	inline bool IsPlainId(std::string_view Text)
	{
		return !Text.empty() && Text.size() <= LongestId && std::ranges::all_of(Text, [](char Letter) noexcept
		{ return Strata::Ascii::IsLetterOrDigit(Letter) || Letter == '_' || Letter == '-'; });
	}

	// Goes through an arrangement once, knowing where it is and which ids it met, and refuses what a part cannot hold, saying where
	// and what. Every level is looked at before the one below it, and nothing is copied. `FOwn`: the class built on it, which says
	//   bool FitsOwn(std::string_view Text, EMember Kind) const       whether a text of one of the app's own kinds is one
	//   void CheckOwn(const FDocument& Object, const FMember& Member)  refuses a member of its own that is no text
	template <class FOwn>
	class TMemberCheck
	{
	private: // only `FOwn` is built on this one
		TMemberCheck() = default;
		friend FOwn;

	protected:
		static constexpr size_t LongestLine = 1000;   // bytes of a label or the words for a picture
		static constexpr size_t LongestOfLong = 5000; // bytes of plain text of several lines
		static constexpr size_t LongestWord = 2000;   // bytes of a text of any other kind

		std::string Place{}; // what is being looked at, as a person counts: "Section 2, item 3"

		// A word somebody sent, to be said back to them; not a whole book of it.
		static std::string_view Shown(std::string_view Word)
		{
			return Word.size() <= LongestId ? Word : std::string_view("...");
		}

		// ---- an object and its members ----

		// An object of these members, which may be missing, and of keys that may not.
		void CheckObject(const FDocument& Object, const std::string& Name, FChoices Needed, Strata::TListView<const FMember> Members, Strata::TListView<const FMember> Line)
		{
			Place = Name;
			RequireKeys(Object, Needed, Members);
			CheckMembers(Object, Members, Line);
		}

		void CheckMembers(const FDocument& Object, Strata::TListView<const FMember> Members, Strata::TListView<const FMember> Line)
		{
			for (const FMember& Member : Members)
			{
				if (Object.contains(Member.Key))
				{
					CheckMember(Object, Member, Line);
				}
			}
		}

		// Where a part stands on the grid (Grid.h).
		void CheckPlace(const FDocument& Part) const
		{
			const int64_t Column = NumberAt(Part, "col", 1, Columns);
			const int64_t Span = NumberAt(Part, "span", 1, Columns);
			NumberAt(Part, "row", 1, LastRow);
			NumberAt(Part, "rows", 1, MostRows);
			if (Column + Span > Columns + 1)
			{
				throw Strata::FValidationError(Strata::FLocText::Format(NSLOCTEXT("Studio", "TooWide", "{0}: it reaches past the last of the twelve columns."), Place));
			}
		}

		// Refuses what is no object, misses one of the keys it needs, or has one that is in none of the lists.
		void RequireKeys(const FDocument& Object, FChoices Needed, Strata::TListView<const FMember> Allowed, Strata::TListView<const FMember> AllowedToo = {}) const
		{
			if (!Object.is_object())
			{
				throw Strata::FValidationError(Strata::FLocText::Format(NSLOCTEXT("Studio", "NoObject", "{0} cannot be read."), Place));
			}
			RequireSaid(Object, Needed);
			for (const auto& [Key, Value] : Object.items())
			{
				if (!IsAmong(Needed, Key) && std::ranges::find(Allowed, Key, &FMember::Key) == Allowed.end() && std::ranges::find(AllowedToo, Key, &FMember::Key) == AllowedToo.end())
				{
					throw Strata::FValidationError(Strata::FLocText::Format(NSLOCTEXT("Studio", "Unknown", "{0}: \"{1}\" is not known here."), Place, Shown(Key)));
				}
			}
		}
		void RequireSaid(const FDocument& Object, FChoices Needed) const
		{
			for (const std::string_view Key : Needed)
			{
				if (!Object.contains(Key))
				{
					throw Strata::FValidationError(Strata::FLocText::Format(NSLOCTEXT("Studio", "Missing", "{0}: \"{1}\" is missing."), Place, Key));
				}
			}
		}

		void TakeId(const FDocument& Object)
		{
			const std::string_view Id = TextAt(Object, "id");
			if (!IsPlainId(Id))
			{
				RefuseValue("id", Id);
			}
			if (!Ids.emplace(Id).second)
			{
				throw Strata::FValidationError(Strata::FLocText::Format(NSLOCTEXT("Studio", "Twice", "{0}: the id \"{1}\" is on this page already."), Place, Id));
			}
		}

		static std::string PlaceOfLine(const std::string& Name, size_t Nth)
		{
			return Strata::FLocText::Format(NSLOCTEXT("Studio", "Line", "{0}, line {1}"), Name, Nth + 1);
		}

		// ---- one value ----

		// A text of any length; PostgreSQL keeps no zero byte in one.
		std::string_view TextAt(const FDocument& Object, std::string_view Key) const
		{
			const FDocument& Member = MemberAt(Object, Key);
			const std::string_view Text = TextIn(Member);
			if (!Member.is_string() || Strata::HasPart(Text, '\0'))
			{
				RefuseKind(Key);
			}
			return Text;
		}

		const FDocument& ListAt(const FDocument& Object, std::string_view Key, size_t Most) const
		{
			const FDocument& Member = MemberAt(Object, Key);
			if (!Member.is_array())
			{
				RefuseKind(Key);
			}
			if (Member.size() > Most)
			{
				RefuseMany(Most, Key);
			}
			return Member;
		}

		// A whole number from `Least` to `Most`.
		int64_t NumberAt(const FDocument& Object, std::string_view Key, int64_t Least, int64_t Most) const
		{
			const int64_t Number = NumberWithin(MemberAt(Object, Key), Least, Most, Least - 1);
			if (Number < Least)
			{
				throw Strata::FValidationError(Strata::FLocText::Format(NSLOCTEXT("Studio", "Number", "{0}: \"{1}\" is a whole number from {2} to {3}."), Place, Key, Least, Most));
			}
			return Number;
		}

		// ---- refusing ----

		[[noreturn]] void RefuseMany(size_t Most, std::string_view Key) const
		{
			throw Strata::FValidationError(Strata::FLocText::Format(NSLOCTEXT("Studio", "TooMany", "{0}: there are more than {1} of \"{2}\"."), Place, Most, Key));
		}
		[[noreturn]] void RefuseLong(std::string_view Key) const
		{
			throw Strata::FValidationError(Strata::FLocText::Format(NSLOCTEXT("Studio", "TooLong", "{0}: \"{1}\" is too long."), Place, Key));
		}
		[[noreturn]] void RefuseValue(std::string_view Key, std::string_view Value) const
		{
			throw Strata::FValidationError(Strata::FLocText::Format(NSLOCTEXT("Studio", "Value", "{0}: \"{1}\" cannot be \"{2}\"."), Place, Key, Shown(Value)));
		}
		[[noreturn]] void RefuseKind(std::string_view Key) const
		{
			throw Strata::FValidationError(Strata::FLocText::Format(NSLOCTEXT("Studio", "Kind", "{0}: \"{1}\" cannot be read."), Place, Key));
		}

	private:
		std::set<std::string, std::less<>> Ids{};

		void CheckMember(const FDocument& Object, const FMember& Member, Strata::TListView<const FMember> Line)
		{
			if (Member.Kind == EMember::Flag)
			{
				if (!MemberAt(Object, Member.Key).is_boolean())
				{
					RefuseKind(Member.Key);
				}
			}
			else if (Member.Kind == EMember::Number)
			{
				NumberAt(Object, Member.Key, Member.Least, Member.Most);
			}
			else if (Member.Kind == EMember::Cells)
			{
				CheckCells(ListAt(Object, Member.Key, Strata::NumberAs<size_t>(Member.Most)), Member.Key);
			}
			else if (Member.Kind == EMember::Lines)
			{
				CheckLines(ListAt(Object, Member.Key, Strata::NumberAs<size_t>(Member.Most)), Line);
			}
			else if (IsNoText(Member.Kind))
			{
				static_cast<FOwn*>(this)->CheckOwn(Object, Member);
			}
			else
			{
				CheckText(TextAt(Object, Member.Key), Member);
			}
		}

		// Whether it is one of those the app that has them checks itself and that are no text.
		static constexpr bool IsNoText(EMember Kind) noexcept
		{
			using enum EMember;
			return Kind == Words || Kind == Texts || Kind == Names || Kind == Rules || Kind == Reference;
		}

		static constexpr size_t LongestOf(EMember Kind) noexcept
		{
			if (Kind == EMember::Label)
			{
				return LongestLine;
			}
			return Kind == EMember::Long || Kind == EMember::Plain ? LongestOfLong : LongestWord;
		}

		// A member that is a text, by what the text has to be.
		void CheckText(std::string_view Text, const FMember& Member) const
		{
			using enum EMember;
			const bool bFree = Member.Kind == Label || Member.Kind == Long; // any text will do
			if (Text.size() > LongestOf(Member.Kind) || (bFree && Member.Most > 0 && FirstCharacters(Text, Strata::NumberAs<size_t>(Member.Most)).size() < Text.size()))
			{
				RefuseLong(Member.Key);
			}
			const bool bOfAnyKind = Text.empty() || bFree || (Member.Kind == Plain && IsPlainLine(Text)) || (Member.Kind == Code && IsPlainId(Text));
			const bool bFits = Member.Kind == Choice ? IsAmong(Member.Choices, Text) : bOfAnyKind || static_cast<const FOwn*>(this)->FitsOwn(Text, Member.Kind);
			if (!bFits)
			{
				RefuseValue(Member.Key, Text);
			}
		}
		static bool IsPlainLine(std::string_view Text)
		{
			return std::ranges::none_of(Text, [](char Letter) noexcept
			{ return static_cast<unsigned char>(Letter) < ' ' || Letter == '\x7f'; });
		}

		void CheckCells(const FDocument& Labels, std::string_view Key) const
		{
			for (const FDocument& Text : Labels)
			{
				if (!Text.is_string() || Strata::HasPart(TextIn(Text), '\0'))
				{
					RefuseKind(Key);
				}
				if (TextIn(Text).size() > LongestLine)
				{
					RefuseLong(Key);
				}
			}
		}

		void CheckLines(const FDocument& List, Strata::TListView<const FMember> Line)
		{
			const std::string Name = Place;
			for (size_t Nth = 0; Nth < List.size(); ++Nth)
			{
				CheckObject(List.at(Nth), PlaceOfLine(Name, Nth), {}, Line, {});
			}
			Place = Name;
		}
	};
} // namespace Studio
